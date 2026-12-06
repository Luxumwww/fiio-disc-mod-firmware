/* V2.57 mq_player owns the idle shutdown counter. Refresh that counter
 * only while a live sync UI/worker lease exists. No sleep or power setting
 * is changed, and the normal playback worker already polls every 100 ms. */
static unsigned sync_idle_at, sync_idle_resets;
static int sync_idle_held;

static int sync_idle_read(const char *path, char *buf, unsigned size)
{
    int fd = open(path, 0);
    if (fd < 0) return 0;
    int n = read(fd, buf, size - 1);
    close(fd);
    if (n <= 0) return 0;
    buf[n] = 0;
    return n;
}

static int sync_idle_lease(void)
{
    char data[512], path[48], *end;
    if (!sync_idle_read("/tmp/disc-runtime/sync-mode.request", data, sizeof data)) return 0;
    long owner = strtol(data, &end, 10);
    if (owner <= 1 || *end != ' ') return 0;
    snprintf(path, sizeof path, "/proc/%ld/exe", owner);
    int length = readlink(path, data, sizeof data - 1);
    if (length <= 0) return 0;
    data[length] = 0;
    if (strcmp(data, "/usr/bin/mq_ui")) return 0;

    if (!sync_idle_read("/tmp/disc-runtime/sync-mode.hold", data, sizeof data)) return 0;
    long worker = strtol(data, &end, 10);
    if (worker <= 1 || *end != ' ') return 0;
    unsigned long long birth = strtoull(end + 1, &end, 10);
    if (!birth || *end != '\n') return 0;

    snprintf(path, sizeof path, "/proc/%ld/stat", worker);
    if (!sync_idle_read(path, data, sizeof data)) return 0;
    const char *comm_end = 0;
    for (const char *p = data; *p; p++) if (*p == ')') comm_end = p;
    if (!comm_end || comm_end[1] != ' ' || !comm_end[2] || comm_end[2] == 'Z' || comm_end[2] == 'X')
        return 0;
    /* starttime is field 22; state (field 3) follows the comm field. */
    const char *p = comm_end + 2;
    for (unsigned field = 3; field < 22; field++) {
        while (*p && *p != ' ') p++;
        if (!*p) return 0;
        while (*p == ' ') p++;
    }
    return strtoull(p, &end, 10) == birth && end != p && *end == ' ';
}

static void sync_idle_poll(unsigned now)
{
    if (sync_idle_at == now) return;
    sync_idle_at = now;
    sync_idle_held = 0;
    if (!pc_enabled() || !sync_idle_lease()) return;

    /* Exact native idle-counter reset: lui v0,0x8a; jr ra;
     * sh zero,-0x6ec0(v0). Sleep and battery use different paths. */
    if (PC_WORD(0x4f47a4) != 0x3c02008a ||
        PC_WORD(0x4f47a8) != 0x03e00008 ||
        PC_WORD(0x4f47ac) != 0xa4409140) return;
    PC_FN(0x4f47a4, void (*)(void))();
    sync_idle_held = 1;
    sync_idle_resets++;
}
