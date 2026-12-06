/* Independent foreground mode backed by the verified V2.57 UI primitives. */
#define SYNC_REQUEST "/tmp/disc-runtime/sync-mode.request"
#define SYNC_STATE "/tmp/disc-runtime/sync-mode.state"
#define SYNC_STATS "/tmp/disc-runtime/sync-mode.stats"
#define SYNC_LOGIN "/tmp/disc-runtime/sync-mode.login"

enum { SYNC_IDLE, SYNC_ENTERING, SYNC_OPEN, SYNC_EXITING, SYNC_NOTICE };
static LvObj *sync_page, *sync_origin, *sync_wait, *sync_dialog;
enum { SYNC_LABEL_COUNT = 7 };
static LvObj *sync_labels[SYNC_LABEL_COUNT];
static DiscToolbarStatus sync_toolbar;
static int sync_edge_tracking, sync_edge_start[2];
static int sync_worker, sync_stage, sync_answer, sync_back;
static unsigned sync_token, sync_poll_at, sync_wait_at;
static char sync_rendered[SYNC_LABEL_COUNT][128];
static unsigned sync_stats_seq, sync_stats_seen;
static struct { LvObj *part, *container; } sync_shade_hidden[24];
static unsigned sync_shade_hidden_count;

static LvObj *sync_child(LvObj *o, int i)
{
    return FN(0x4f8850, LvObj *(*)(LvObj *, int))(o, i);
}

static void sync_filter_siblings(LvObj *container, LvObj *keep)
{
    unsigned count = FN(0x4f889c, unsigned (*)(LvObj *))(container);
    for (unsigned i = 0; i < count; i++) {
        LvObj *o = sync_child(container, (int)i);
        if (!o || o == keep || (*(unsigned *)((char *)o + 36) & DISC_LV_HIDDEN)) continue;
        unsigned n = 0;
        while (n < sync_shade_hidden_count && sync_shade_hidden[n].part != o) n++;
        if (n == sync_shade_hidden_count) {
            if (n >= sizeof sync_shade_hidden / sizeof sync_shade_hidden[0]) continue;
            sync_shade_hidden[n].part = o;
            sync_shade_hidden[n].container = container;
            sync_shade_hidden_count++;
        }
        lv_add_flag(o, DISC_LV_HIDDEN);
    }
}

static void sync_filter_stock_shade(void)
{
    /* Keep the native top strip, shade animation and brightness slider.
     * Hide siblings on the verified shade -> holder -> brightness path. */
    LvObj *shade = LV_GLOBAL(0x8deee4), *bright = LV_GLOBAL(0x8deeb4);
    if (!lv_valid(shade) || !lv_valid(bright)) return;
    LvObj *holder = parent(bright);
    if (!holder || parent(holder) != shade) return;
    sync_filter_siblings(shade, holder);
    sync_filter_siblings(holder, bright);
}

static void sync_reset_shade(void)
{
    LvObj *shade = LV_GLOBAL(0x8deee4);
    if (!lv_valid(shade)) return;
    FN(0x51b4b8, int (*)(void *, void *))(shade, 0);
    show(shade, 0);
    FN(0x4eb600, void (*)(LvObj *, int))(shade, -360);
}

static void sync_restore_stock_shade(void)
{
    sync_reset_shade();
    for (unsigned i = 0; i < sync_shade_hidden_count; i++) {
        LvObj *o = sync_shade_hidden[i].part;
        if (lv_valid(o) && parent(o) == sync_shade_hidden[i].container) show(o, 1);
    }
    sync_shade_hidden_count = 0;
}

static void sync_wait_close(void)
{
    if (sync_wait && sync_wait == LV_GLOBAL(0x8ddf44) && lv_valid(sync_wait))
        FN(0x4f7e98, void (*)(LvObj **))((LvObj **)0x8ddf44);
    sync_wait = 0;
}

static void sync_wait_open(void)
{
    if (sync_wait || LV_GLOBAL(0x8ddf44)) return;
    /* Stock popup, styled by mode-transition. The worker owns completion. */
    FN(0x46b7a0, void (*)(void))();
    sync_wait = LV_GLOBAL(0x8ddf44);
    void **timer = (void **)0x8ddf48;
    if (*timer) {
        FN(0x5253bc, void (*)(void *))(*timer);
        *timer = 0;
    }
}

static void sync_stop(void)
{
    unlink(SYNC_REQUEST);
    if (sync_worker > 0) kill(sync_worker, 15);
}

static void sync_restore(void)
{
    if (sync_origin && lv_valid(sync_origin)) {
        FN(0x4e2734, void (*)(LvObj *))(sync_origin);
        disc_toolbar_restore(&sync_toolbar);
    }
}

static void sync_deleted(void *e)
{
    if (lv_event_target(e) != sync_page) return;
    sync_page = 0;
    sync_restore_stock_shade();
    sync_stop();
}

static void sync_close(int restore)
{
    LvObj *old = sync_page;
    sync_stage = SYNC_IDLE;
    sync_back = sync_answer = sync_edge_tracking = 0;
    sync_dialog = 0;
    sync_wait_close();
    if (old) sync_restore_stock_shade();
    sync_page = 0;
    if (restore) sync_restore();
    sync_origin = 0;
    if (old && lv_valid(old)) FN(0x4f7e98, void (*)(LvObj **))(&old);
}

static void sync_notice_answer(unsigned yes)
{
    (void)yes;
    if (sync_stage == SYNC_NOTICE) sync_close(1);
}

static void sync_exit_answer(unsigned yes)
{
    if (sync_stage != SYNC_OPEN || !sync_dialog) return;
    /* Native yes/no handlers delete the active popup immediately on return. */
    if (sync_page && lv_valid(sync_page)) FN(0x4e2734, void (*)(LvObj *))(sync_page);
    sync_answer = yes ? 1 : -1;
}

static void sync_native_dialog(void (*answer)(unsigned), unsigned kind, const char *text)
{
    FN(0x483170, void (*)(void (*)(unsigned), unsigned))(answer, kind);
    sync_dialog = LV_GLOBAL(0x8def44);
    if (text && sync_dialog) {
        LvObj *label = sync_child(sync_dialog, 0);
        if (label) lv_text(label, text);
    }
}

static void sync_swipe(void *e)
{
    unsigned code = lv_event_code(e);
    void *input = FN(0x4e42e8, void *(*)(void))();
    if (!input || sync_dialog || sync_stage != SYNC_OPEN) return;
    if (code == 3) { sync_edge_tracking = 0; return; }
    int point[2];
    FN(0x4e45bc, void (*)(void *, int *))(input, point);
    if (code == 1) {
        sync_edge_tracking = point[0] < 60;
        sync_edge_start[0] = point[0];
        sync_edge_start[1] = point[1];
    } else if (code == 8 && sync_edge_tracking) {
        sync_edge_tracking = 0;
        int dx = point[0] - sync_edge_start[0], dy = point[1] - sync_edge_start[1];
        if (dx > 40 && dx * dx > dy * dy) sync_back = 1;
    }
}

static void sync_bind_back(void)
{
    LvObj *area = lv_create(sync_page);
    if (!area) return;
    stylezero(area);
    opa(area, 0, 0);
    lv_size(area, 60, 310);
    lv_align(area, 1, 0, 50);
    lv_add_flag(area, DISC_LV_CLICKABLE | 0x2000);
    lv_add_cb(area, sync_swipe, 1, 0);
    lv_add_cb(area, sync_swipe, 3, 0);
    lv_add_cb(area, sync_swipe, 8, 0);
}

static LvObj *sync_label(int y)
{
    LvObj *label = lv_label(sync_page);
    stylezero(label);
    smallfont(label, font18);
    lv_color(label, 0xffffffff, 0);
    FN(0x4eb75c, void (*)(LvObj *, int))(label, 320);
    textalign(label, 2, 0);
    lv_align(label, 2, 0, y);
    return label;
}

static int sync_open_page(void)
{
    sync_page = lv_create(0);
    if (!sync_page) return 0;
    ensurefonts();
    FN(0x486620, void (*)(LvObj *))(sync_page);
    stylezero(sync_page);
    lv_size(sync_page, 360, 360);
    lv_bg(sync_page, 0xff000000, 0);
    opa(sync_page, 255, 0);
    lv_add_flag(sync_page, DISC_LV_CLICKABLE);
    lv_add_cb(sync_page, sync_deleted, DISC_LV_DELETE, 0);
    FN(0x46d88c, void (*)(LvObj *, const char *, unsigned))(sync_page, "Syncthing", 0xb4fb);
    LvObj *title = sync_child(sync_page, 0);
    if (title) {
        lv_clear_flag(title, 0x40000);
        lv_align(title, 1, 0, 44);
        lv_color(title, 0xff54baff, 0);
    }
    sync_stats_seq = 0;
    for (unsigned i = 0; i < SYNC_LABEL_COUNT; i++) {
        sync_labels[i] = sync_label(94 + (int)i * 34);
        lv_text(sync_labels[i], "");
        sync_rendered[i][0] = 0;
    }
    sync_bind_back();
    sync_reset_shade();
    FN(0x479090, void (*)(void))();
    FN(0x4e2734, void (*)(LvObj *))(sync_page);
    sync_filter_stock_shade();
    sync_stage = SYNC_OPEN;
    return 1;
}

static void sync_mode_enter(void *e)
{
    if (lv_event_code(e) != DISC_LV_CLICKED || sync_stage != SYNC_IDLE || sync_worker) return;
    LvObj *origin = lv_active_screen(lv_disp_default());
    if (!origin || parent(lv_event_target(e)) != origin) return;
    sync_origin = origin;
    sync_toolbar = disc_toolbar_capture();
    sync_token++;
    sync_wait_at = now();
    sync_poll_at = sync_wait_at;
    sync_stage = SYNC_ENTERING;
    char owner[16], token[16], lease[48];
    snprintf(owner, sizeof owner, "%d", getpid());
    snprintf(token, sizeof token, "%u", sync_token);
    int length = snprintf(lease, sizeof lease, "%s %s\n", owner, token);
    int fd = open(SYNC_REQUEST ".new", 1 | 0x100 | 0x200, 0600);
    int written = fd >= 0 && write(fd, lease, length) == length;
    if (fd >= 0) close(fd);
    char *args[] = {"/bin/sh", "/usr/data/disc-runtime/components/disc-bt-meter/releases/"
        DISC_DIRECT_RELEASE "/sync-worker.sh", owner, token, 0};
    if (!written || rename(SYNC_REQUEST ".new", SYNC_REQUEST) ||
        posix_spawn(&sync_worker, "/bin/sh", 0, 0, args, environ)) {
        sync_worker = 0;
        unlink(SYNC_REQUEST ".new");
        sync_stop();
    }
}

static unsigned sync_phase(char ip[16])
{
    char buffer[96];
    unsigned pid, token, phase;
    if (!textread(SYNC_STATE, buffer, sizeof buffer) ||
        sscanf(buffer, "%u %u %u %15s", &pid, &token, &phase, ip) != 4 ||
        pid != (unsigned)getpid() || token != sync_token)
        return sync_worker ? 9 : 7;
    return phase;
}

static void sync_format_rate(char out[24], unsigned bytes)
{
    const unsigned m = 1024 * 1024, k = 1024;
    if (bytes >= m)
        snprintf(out, 24, "%u.%u MiB/s", bytes / m, bytes % m * 10 / m);
    else if (bytes >= k)
        snprintf(out, 24, "%u.%u KiB/s", bytes / k, bytes % k * 10 / k);
    else
        snprintf(out, 24, "%u B/s", bytes);
}

static void sync_render_stats(unsigned t, char connection[64], char scanning[64], char transfer[96])
{
    char line[128];
    unsigned owner, token, seq, paired, connected, scans, recv, send;
    int rate;
    if (!textread(SYNC_STATS, line, sizeof line) ||
        sscanf(line, "%u %u %u %u %u %u %d %u %u", &owner, &token, &seq,
               &paired, &connected, &scans, &rate, &recv, &send) != 9 ||
        owner != (unsigned)getpid() || token != sync_token || seq == 0) {
        snprintf(connection, 64, "连接状态读取中");
        return;
    }
    if (seq != sync_stats_seq) {
        sync_stats_seq = seq;
        sync_stats_seen = t;
    } else if (t - sync_stats_seen >= 10000) {
        snprintf(connection, 64, "状态暂不可用");
        return;
    }
    if (connected) snprintf(connection, 64, "设备已连接 %u/%u", connected, paired);
    else snprintf(connection, 64, paired ? "设备未连接" : "未配对设备");
    if (!scans) snprintf(scanning, 64, "未扫描");
    else if (rate < 0) snprintf(scanning, 64, "扫描中，正在统计");
    else {
        char scan_speed[24];
        sync_format_rate(scan_speed, (unsigned)rate);
        snprintf(scanning, 64, "扫描 %s", scan_speed);
    }
    char rx[24], tx[24];
    sync_format_rate(rx, recv);
    sync_format_rate(tx, send);
    snprintf(transfer, 96, "收 %s   发 %s", rx, tx);
}

static void sync_mode_tick(unsigned t)
{
    if (sync_worker > 0 && waitpid(sync_worker, 0, 1) > 0) sync_worker = 0;
    if (sync_stage == SYNC_IDLE) return;
    LvObj *screen = lv_active_screen(lv_disp_default());
    if (sync_stage == SYNC_NOTICE) {
        if (screen != sync_dialog) sync_close(0);
        return;
    }
    if (sync_stage == SYNC_EXITING) {
        if (!sync_worker) sync_close(1);
        else if (t - sync_wait_at >= 150) sync_wait_open();
        return;
    }

    const char *messages[] = {
        "正在启动 Syncthing", "请插入可写的 TF 卡", "TF 卡上的 Syncthing 缺失或校验失败",
        "请先连接普通 Wi-Fi", "播放中，等待同步", "服务已启动",
        "可用内存不足，等待同步", "服务启动失败，请退出后重试",
        "同步服务已中断，请退出后重试", "正在检查同步条件", "内存不足，同步已停止"
    };
    if (sync_stage == SYNC_ENTERING) {
        if (!active || screen != sync_origin) {
            sync_stop();
            sync_close(0);
            return;
        }
        if (t - sync_poll_at < 120) return;
        sync_poll_at = t;
        char ip[16];
        unsigned phase = sync_phase(ip);
        if (!sync_worker && phase == 9) phase = 7;
        if (phase == 1 || phase == 2 || phase == 3 || phase == 7 || phase == 8 || phase == 10 ||
            t - sync_wait_at > 30000) {
            sync_stop();
            sync_wait_close();
            sync_stage = SYNC_NOTICE;
            sync_native_dialog(sync_notice_answer, 6, messages[phase < 11 && phase != 0 ? phase : 7]);
        } else if (phase == 4 || phase == 5 || phase == 6) {
            sync_wait_close();
            if (!sync_open_page()) { sync_stop(); sync_close(1); }
        } else if (phase == 0 && t - sync_wait_at >= 150) sync_wait_open();
        return;
    }
    if (sync_answer) {
        int yes = sync_answer > 0;
        sync_answer = 0;
        sync_dialog = 0;
        if (yes) {
            sync_reset_shade();
            sync_stage = SYNC_EXITING;
            sync_wait_at = t;
            sync_stop();
        } else if (sync_page) {
            FN(0x479090, void (*)(void))();
        }
        return;
    }
    if (!active || !sync_page || (screen != sync_page && screen != sync_dialog)) {
        sync_stop();
        sync_close(0);
        return;
    }
    if (sync_back && !sync_dialog) {
        sync_back = 0;
        sync_reset_shade();
        sync_native_dialog(sync_exit_answer, 4, 0);
        return;
    }
    if (t - sync_poll_at < 1000) return;
    sync_poll_at = t;
    char ip[16] = "";
    unsigned phase = sync_phase(ip);
    if (!sync_worker && (phase == 0 || phase == 5 || phase == 9)) phase = 8;
    char address[64] = "", user[112] = "", pass[112] = "";
    char connection[64] = "", scanning[64] = "", transfer[96] = "";
    if (phase == 5) {
        sync_render_stats(t, connection, scanning, transfer);
        snprintf(address, sizeof address, "https://%s:8384", ip);
        char login[192];
        if (textread(SYNC_LOGIN, login, sizeof login)) {
            char *separator = login;
            while (*separator && *separator != '\n') separator++;
            if (*separator) {
                *separator++ = 0;
                char *end = separator;
                while (*end && *end != '\n') end++;
                *end = 0;
                snprintf(user, sizeof user, "账号 %.96s", login);
                snprintf(pass, sizeof pass, "密码 %.96s", separator);
            }
        } else snprintf(user, sizeof user, "从网页登录后显示账号密码");
    }
    const char *values[] = {messages[phase < 11 ? phase : 7], address, user, pass, connection, scanning, transfer};
    for (unsigned i = 0; i < SYNC_LABEL_COUNT; i++) {
        if (strcmp(sync_rendered[i], values[i])) {
            snprintf(sync_rendered[i], sizeof sync_rendered[i], "%s", values[i]);
            lv_text(sync_labels[i], values[i]);
        }
    }
}

