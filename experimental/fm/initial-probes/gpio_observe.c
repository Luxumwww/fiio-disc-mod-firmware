/* DISC X2000 only. Default sampling and register snapshots are read-only.
 * pcm-listen, weak-pull and scope briefly change input pad settings and restore them.
 * A missing signal is not proof of missing PCB traces. */
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

enum { BANKS = 5, STRIDE = 0x100 / sizeof(uint32_t), N = 120000 };

static volatile sig_atomic_t cancelled;
static void stop(int signo) { (void)signo; cancelled = 1; }

static int check_baic1_pad(int pin)
{
    enum { INT = 0x10/4, MASK = 0x20/4, PAT1 = 0x30/4, PAT0 = 0x40/4,
           PULL_UP = 0x80/4, PULL_DOWN = 0x90/4, SET = 1, CLEAR = 2 };
    int fd = open("/dev/mem", pin < 0 ? O_RDONLY | O_SYNC : O_RDWR | O_SYNC);
    if (fd < 0) {
        perror("open /dev/mem");
        return 1;
    }
    int prot = pin < 0 ? PROT_READ : PROT_READ | PROT_WRITE;
    void *map = mmap(NULL, 4096, prot, MAP_SHARED, fd, 0x10010000);
    close(fd);
    if (map == MAP_FAILED) {
        perror("map GPIO bank C");
        return 1;
    }

    volatile uint32_t *c = (volatile uint32_t *)map + 2 * STRIDE;
    uint32_t bit = pin < 0 ? 0x1c : 1u << pin;
    printf("PC INT=%02x MASK=%02x PAT1=%02x PAT0=%02x PU=%02x PD=%02x PIN=%02x\n",
           c[INT] & bit, c[MASK] & bit, c[PAT1] & bit, c[PAT0] & bit,
           c[PULL_UP] & bit, c[PULL_DOWN] & bit, c[0] & bit);
    if (pin < 0) {
        munmap(map, 4096);
        return 0;
    }
    if ((c[INT] & bit) || !(c[MASK] & bit) || !(c[PAT1] & bit)) {
        fprintf(stderr, "PC%02d is not a GPIO input\n", pin);
        munmap(map, 4096);
        return 1;
    }

    uint32_t old_up = c[PULL_UP] & bit;
    uint32_t old_down = c[PULL_DOWN] & bit;
    signal(SIGTERM, stop);
    signal(SIGINT, stop);
    signal(SIGHUP, stop);
    int applied = 1;
    for (unsigned phase = 0; phase < 4 && !cancelled; ++phase) {
        unsigned up = phase % 2;
        c[(up ? PULL_DOWN : PULL_UP) + CLEAR] = bit;
        c[(up ? PULL_UP : PULL_DOWN) + SET] = bit;
        usleep(50000);
        unsigned read_up = !!(c[PULL_UP] & bit);
        unsigned read_down = !!(c[PULL_DOWN] & bit);
        printf("PC%02d pull=%s PU=%u PD=%u level=%u\n",
               pin, up ? "up" : "down", read_up, read_down, !!(c[0] & bit));
        fflush(stdout);
        if (read_up != up || read_down == up) {
            applied = 0;
            break;
        }
        for (unsigned elapsed = 0; elapsed < 15 && !cancelled; ++elapsed)
            usleep(100000);
    }

    if (!old_up) c[PULL_UP + CLEAR] = bit;
    if (!old_down) c[PULL_DOWN + CLEAR] = bit;
    if (old_up) c[PULL_UP + SET] = bit;
    if (old_down) c[PULL_DOWN + SET] = bit;
    int restored = (c[PULL_UP] & bit) == old_up && (c[PULL_DOWN] & bit) == old_down;
    printf("PC%02d %s\n", pin, restored ? "PULL_RESTORED" : "PULL_RESTORE_FAILED");
    munmap(map, 4096);
    return applied && restored && !cancelled ? 0 : 1;
}

static const struct scope_pad {
    unsigned bank;
    unsigned pin;
    unsigned hz;
} scope_pads[] = {
    {2, 2, 90}, {2, 3, 105}, {2, 4, 120}, {2, 5, 135}, {2, 6, 150},
    // PA12 is claimed by the DISC DAC reset driver.
    {0, 9, 170}, {0, 10, 190}, {0, 11, 210}, {0, 13, 230}, {0, 17, 250},
    // Leave more time for passive discharge on port D.
    {3, 4, 55},
};

static const struct scope_pad clock_pads[] = {{3, 2, 40}, {3, 5, 75}};
enum { CLOCK_PAD_COUNT = sizeof(clock_pads) / sizeof(clock_pads[0]),
       SCOPE_PAD_COUNT = sizeof(scope_pads) / sizeof(scope_pads[0]) };

static const uint64_t ns_per_second = 1000000000;

static uint64_t monotonic_ns(void)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * ns_per_second + now.tv_nsec;
}

static int scope_signals(unsigned seconds, int clocks_only)
{
    enum { INT = 0x10/4, MASK = 0x20/4, PAT1 = 0x30/4, PAT0 = 0x40/4,
           PULL_UP = 0x80/4, PULL_DOWN = 0x90/4, SET = 1, CLEAR = 2,
           MAX_PADS = SCOPE_PAD_COUNT + CLOCK_PAD_COUNT };
    struct scope_pad test_pads[MAX_PADS];
    unsigned pad_count = CLOCK_PAD_COUNT;
    memcpy(test_pads, clock_pads, sizeof(clock_pads));
    if (!clocks_only) {
        memcpy(test_pads + pad_count, scope_pads, sizeof(scope_pads));
        pad_count += SCOPE_PAD_COUNT;
    }
    uint32_t pads[BANKS] = {0};
    for (unsigned i = 0; i < pad_count; ++i)
        pads[test_pads[i].bank] |= 1u << test_pads[i].pin;

    int fd = open("/dev/mem", O_RDWR | O_SYNC);
    if (fd < 0) {
        perror("open /dev/mem");
        return 1;
    }
    void *map = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0x10010000);
    close(fd);
    if (map == MAP_FAILED) {
        perror("map GPIO");
        return 1;
    }
    volatile uint32_t *gpio = map;
    uint32_t old_up[BANKS] = {0}, old_down[BANKS] = {0}, alt[BANKS] = {0};
    for (unsigned bank = 0; bank < BANKS; ++bank) {
        if (!pads[bank]) continue;
        volatile uint32_t *r = gpio + bank * STRIDE;
        uint32_t bits = pads[bank];
        alt[bank] = bits & ~r[MASK];
        // On DISC PD02/PD04 may be left as JTAG inputs (function 3).
        uint32_t jtag = bank == 3 ? (1u << 2) | (1u << 4) : 0;
        if ((r[INT] & bits) || (r[PAT1] & bits) != bits ||
            (alt[bank] & ~jtag) || (r[PAT0] & alt[bank]) != alt[bank]) {
            fprintf(stderr, "Unexpected mode on port %c: INT=%x MASK=%x PAT1=%x PAT0=%x\n",
                    'A' + bank, r[INT] & bits, r[MASK] & bits, r[PAT1] & bits, r[PAT0] & bits);
            munmap(map, 4096);
            return 1;
        }
        old_up[bank] = r[PULL_UP] & bits;
        if (bank != 3)
            old_down[bank] = r[PULL_DOWN] & bits;
    }

    signal(SIGTERM, stop);
    signal(SIGINT, stop);
    signal(SIGHUP, stop);
    for (unsigned bank = 0; bank < BANKS; ++bank) {
        if (alt[bank])
            gpio[bank * STRIDE + MASK + SET] = alt[bank];
    }
    if (seconds)
        printf("SCOPE_READY %u seconds\n", seconds);
    else
        puts("SCOPE_READY continuous");
    fflush(stdout);

    uint32_t prev_up[BANKS] = {0}, prev_level[BANKS] = {0};
    unsigned long long edges[MAX_PADS] = {0};
    int applied = 1;
    int first = 1;
    uint64_t start = monotonic_ns();
    uint64_t duration = seconds ? seconds * ns_per_second : UINT64_MAX;
    uint64_t elapsed = 0;
    while (!cancelled && elapsed < duration) {
        uint32_t up[BANKS] = {0}, changed[BANKS] = {0};
        uint64_t within_second = elapsed % ns_per_second;
        uint64_t next_edge = ns_per_second;
        for (unsigned i = 0; i < pad_count; ++i) {
            const struct scope_pad *pad = &test_pads[i];
            unsigned phases = 2 * pad->hz;
            unsigned phase = within_second * phases / ns_per_second;
            if (phase & 1)
                up[pad->bank] |= 1u << pad->pin;
            uint64_t next = ((phase + 1) * ns_per_second + phases - 1) / phases;
            if (next < next_edge)
                next_edge = next;
        }
        for (unsigned bank = 0; bank < BANKS; ++bank) {
            if (!pads[bank]) continue;
            volatile uint32_t *r = gpio + bank * STRIDE;
            uint32_t bits = pads[bank];
            uint32_t level = r[0] & bits;
            changed[bank] = level ^ prev_level[bank];
            prev_level[bank] = level;
            uint32_t down = bits ^ up[bank];
            if (first || up[bank] != prev_up[bank]) {
                // Port D only supports weak pull-up. The probe input provides
                // a path to ground while the internal pull-up is disabled.
                r[PULL_UP + CLEAR] = down;
                if (bank != 3) {
                    r[PULL_DOWN + CLEAR] = up[bank];
                    r[PULL_DOWN + SET] = down;
                }
                r[PULL_UP + SET] = up[bank];
                if ((r[PULL_UP] & bits) != up[bank] ||
                    (bank != 3 && (r[PULL_DOWN] & bits) != down))
                    applied = 0;
                prev_up[bank] = up[bank];
            }
        }
        for (unsigned i = 0; i < pad_count && !first; ++i)
            edges[i] += !!(changed[test_pads[i].bank] & (1u << test_pads[i].pin));
        if (!applied || cancelled) break;
        first = 0;
        uint64_t next = elapsed - within_second + next_edge;
        uint64_t wake = start + (next < duration ? next : duration);
        struct timespec deadline = {
            .tv_sec = wake / ns_per_second,
            .tv_nsec = wake % ns_per_second,
        };
        int error = clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &deadline, NULL);
        if (error && !cancelled) {
            fprintf(stderr, "Waiting for the next edge: %s\n", strerror(error));
            applied = 0;
            break;
        }
        elapsed = monotonic_ns() - start;
    }

    int restored = 1;
    for (unsigned bank = 0; bank < BANKS; ++bank) {
        if (!pads[bank]) continue;
        volatile uint32_t *r = gpio + bank * STRIDE;
        uint32_t bits = pads[bank];
        r[PULL_UP + CLEAR] = bits & ~old_up[bank];
        if (bank != 3) r[PULL_DOWN + CLEAR] = bits & ~old_down[bank];
        if (bank != 3) r[PULL_DOWN + SET] = old_down[bank];
        r[PULL_UP + SET] = old_up[bank];
        if (alt[bank]) r[MASK + CLEAR] = alt[bank];
        if ((r[PULL_UP] & bits) != old_up[bank] ||
            (bank != 3 && (r[PULL_DOWN] & bits) != old_down[bank]) ||
            (r[MASK] & bits) != (bits & ~alt[bank]))
            restored = 0;
    }
    for (unsigned i = 0; i < pad_count; ++i)
        printf("P%c%02u %u Hz local_edges=%llu\n", 'A' + test_pads[i].bank,
               test_pads[i].pin, test_pads[i].hz, edges[i]);
    printf("SCOPE_APPLY_%s SCOPE_%s\n", applied ? "OK" : "FAILED",
           restored ? "RESTORED" : "RESTORE_FAILED");
    munmap(map, 4096);
    return applied && restored && !cancelled ? 0 : 1;
}

enum baic4_test { BAIC4_LISTEN, BAIC4_INTERNAL_CLOCK, BAIC4_HOST_CLOCK,
                  BAIC4_HOST_WITHOUT_DATA_PULL };

static int listen_baic4(enum baic4_test test)
{
    // Function 2 on PD02 (clock), PD04 (input), PD05 (sync). PD03 is
    // deliberately excluded. A running slave receiver must exist first.
    static const uint32_t pads = (1u << 2) | (1u << 4) | (1u << 5);
    static const uint32_t data_pad = 1u << 4;
    enum { INT = 0x10/4, MASK = 0x20/4, PAT1 = 0x30/4, PAT0 = 0x40/4,
           PULL_UP = 0x80/4, SET = 1, CLEAR = 2 };
    int fd = open("/dev/mem", O_RDWR | O_SYNC);
    if (fd < 0) return 1;
    void *gpio = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0x10010000);
    const int provide_clock = test != BAIC4_LISTEN;
    const int mux_pads = test != BAIC4_INTERNAL_CLOCK;
    int audio_prot = provide_clock ? PROT_READ | PROT_WRITE : PROT_READ;
    void *baic = mmap(NULL, 4096, audio_prot, MAP_SHARED, fd, 0x134d9000);
    close(fd);
    if (gpio == MAP_FAILED || baic == MAP_FAILED) {
        perror("map pins / BAIC4");
        return 1;
    }
    volatile uint32_t *d = (volatile uint32_t *)gpio + 3 * STRIDE;
    volatile uint32_t *r = baic;
    uint32_t mask = d[MASK] & pads;
    uint32_t pat0 = d[PAT0] & pads;
    printf("PD preflight INT=%x MASK=%x PAT1=%x PAT0=%x; RCFG=%x TCFG=%x CCR=%x\n",
           d[INT] & pads, d[MASK] & pads, d[PAT1] & pads, pat0, r[1], r[5], r[9]);
    // DISC leaves PD02/PD04 in function 3 (JTAG TDI/TMS inputs);
    // PD05 is a GPIO input. Reject any other alternative function.
    const uint32_t alternate = pads & ~mask;
    const uint32_t jtag_inputs = (1u << 2) | (1u << 4);
    if ((d[INT] & pads) || (alternate & ~jtag_inputs) || (pat0 & alternate) != alternate ||
        (d[PAT1] & pads) != pads || (r[9] & 12) != 4 || ((r[1] | r[5]) & 1)) {
        fprintf(stderr, "Input pads / BAIC4 slave capture guard failed\n");
        return 1;
    }
    signal(SIGTERM, stop);
    signal(SIGINT, stop);
    signal(SIGHUP, stop);
    uint32_t config = r[5], divider = r[6];
    uint32_t test_divider = 0;
    if (provide_clock) {
        // mux_pcm is 3.072 MHz. Divide by two for 32 bits per 48 kHz frame.
        if (config == 0x00020312 && r[8] == 0)
            test_divider = (2u << 16) | 1u; // I2S: divider units of 16 bits
        else if (config == 0x0100030a && r[8] == 0)
            test_divider = (2u << 16) | 3u; // DSPA: units of 8 bits, one-bit sync
        else {
            fprintf(stderr, "Unexpected BAIC4 format for shared host clock\n");
            munmap(gpio, 4096);
            munmap(baic, 4096);
            return 1;
        }
    }
    const uint32_t old_data_pull = d[PULL_UP] & data_pad;
    const int disable_data_pull = test == BAIC4_HOST_WITHOUT_DATA_PULL;
    if (disable_data_pull)
        d[PULL_UP + CLEAR] = data_pad;
    int enabled = !disable_data_pull || !(d[PULL_UP] & data_pad);
    printf("PCM_DATA_PULL_UP=%u\n", !!(d[PULL_UP] & data_pad));
    if (mux_pads) {
        // Route standard input pins with the BAIC clock still in slave mode.
        d[MASK + SET] = pads;
        d[PAT0 + CLEAR] = pads;
        d[MASK + CLEAR] = pads;
        enabled = enabled && !(d[INT] & pads) && !(d[MASK] & pads) &&
                  (d[PAT1] & pads) == pads && !(d[PAT0] & pads);
        printf("PCM_PINS_%s\n", enabled ? "ON" : "NOT_ENABLED");
    }
    const int start_clock = enabled && provide_clock && !cancelled;
    if (start_clock) {
        r[6] = test_divider;
        r[5] = config | 1u;
        enabled = r[5] == (config | 1u) && r[6] == test_divider;
        printf("PCM_CLOCK_%s TCFG=%08x TDIV=%08x\n",
               enabled ? "ON" : "FAILED", r[5], r[6]);
    }
    fflush(stdout);
    for (unsigned n = 0; n < 30 && enabled && !cancelled && (r[9] & 12) == 4 &&
         ((r[1] | r[5]) & 1) == (unsigned)provide_clock; ++n)
        usleep(100000);
    int clock_restored = 1;
    if (start_clock) {
        r[5] = config;
        r[6] = divider;
        clock_restored = r[5] == config && r[6] == divider;
        printf("PCM_CLOCK_%s\n", clock_restored ? "RESTORED" : "RESTORE_FAILED");
    }
    if (mux_pads) {
        d[MASK + SET] = pads;
        if (pat0) d[PAT0 + SET] = pat0;
        if (mask != pads) d[MASK + CLEAR] = pads & ~mask;
    }
    if (disable_data_pull) {
        d[PULL_UP + (old_data_pull ? SET : CLEAR)] = data_pad;
        printf("PCM_DATA_PULL_UP_RESTORED=%u\n", !!(d[PULL_UP] & data_pad));
    }
    const int restored = (d[MASK] & pads) == mask && (d[PAT0] & pads) == pat0 &&
                         !(d[INT] & pads) && (d[PAT1] & pads) == pads &&
                         (d[PULL_UP] & data_pad) == old_data_pull;
    printf("PCM_PINS_%s\n", restored ? "RESTORED" : "RESTORE_FAILED");
    munmap(gpio, 4096);
    munmap(baic, 4096);
    return enabled && restored && clock_restored && !cancelled ? 0 : 1;
}

static int show_baic4(int fd)
{
    void *map = mmap(NULL, 4096, PROT_READ, MAP_SHARED, fd, 0x134d9000);
    if (map == MAP_FAILED) {
        perror("map BAIC4");
        return 1;
    }
    const volatile uint32_t *r = map;
    printf("RCTL=%08x RCFG=%08x RDIV=%08x TCTL=%08x TCFG=%08x TDIV=%08x TLCR=%08x CCR=%08x\n",
           r[0], r[1], r[2], r[4], r[5], r[6], r[8], r[9]);
    munmap(map, 4096);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[1], "scope")) {
        if (argc == 2)
            return scope_signals(90, 0);
        if (argc == 3 && !strcmp(argv[2], "continuous"))
            return scope_signals(0, 0);
        if (argc == 3 && !strcmp(argv[2], "clocks"))
            return scope_signals(0, 1);
        if (argc == 3) {
            char *end;
            unsigned long seconds = strtoul(argv[2], &end, 10);
            if (end != argv[2] && !*end && seconds >= 1 && seconds <= 180)
                return scope_signals(seconds, 0);
        }
        fprintf(stderr, "Usage: %s scope [continuous | clocks | 1-180 seconds]\n", argv[0]);
        return 1;
    }
    if (argc == 2 && !strcmp(argv[1], "baic1"))
        return check_baic1_pad(-1);
    if (argc > 1 && !strcmp(argv[1], "weak-pull")) {
        if (argc != 3 || strlen(argv[2]) != 1 || argv[2][0] < '2' || argv[2][0] > '4') {
            fprintf(stderr, "Usage: %s weak-pull 2|3|4\n", argv[0]);
            return 1;
        }
        return check_baic1_pad(argv[2][0] - '0');
    }
    if (argc == 2 && !strcmp(argv[1], "pcm-listen"))
        return listen_baic4(BAIC4_LISTEN);
    if (argc == 2 && !strcmp(argv[1], "pcm-clock-check"))
        return listen_baic4(BAIC4_INTERNAL_CLOCK);
    if (argc == 2 && !strcmp(argv[1], "pcm-host-clock"))
        return listen_baic4(BAIC4_HOST_CLOCK);
    if (argc == 2 && !strcmp(argv[1], "pcm-host-no-data-pull"))
        return listen_baic4(BAIC4_HOST_WITHOUT_DATA_PULL);
    int fd = open("/dev/mem", O_RDONLY | O_SYNC);
    if (fd < 0) {
        perror("open /dev/mem");
        return 1;
    }
    if (argc == 2 && !strcmp(argv[1], "baic4")) {
        int rc = show_baic4(fd);
        close(fd);
        return rc;
    }
    void *map = mmap(NULL, 4096, PROT_READ, MAP_SHARED, fd, 0x10010000);
    close(fd);
    if (map == MAP_FAILED) {
        perror("map GPIO PIN");
        return 1;
    }
    const volatile uint32_t *gpio = map;
    unsigned edges[BANKS][32] = {{0}};
    uint32_t last[BANKS];
    struct timespec start, end;
    for (unsigned g = 0; g < BANKS; ++g)
        last[g] = gpio[g * STRIDE];
    clock_gettime(CLOCK_MONOTONIC, &start);
    for (unsigned i = 0; i < N; ++i) {
        for (unsigned g = 0; g < BANKS; ++g) {
            uint32_t val = gpio[g * STRIDE];
            uint32_t toggled = val ^ last[g];
            last[g] = val;
            while (toggled) {
                ++edges[g][__builtin_ctz(toggled)];
                toggled &= toggled - 1;
            }
        }
    }
    clock_gettime(CLOCK_MONOTONIC, &end);
    printf("samples=%u elapsed_us=%lld\n", N,
           (long long)(end.tv_sec - start.tv_sec) * 1000000 +
           (end.tv_nsec - start.tv_nsec) / 1000);
    for (unsigned g = 0; g < BANKS; ++g) {
        printf("P%c last=%08x", 'A' + g, last[g]);
        for (unsigned bit = 0; bit < 32; ++bit)
            if (edges[g][bit])
                printf(" %u:%u", bit, edges[g][bit]);
        putchar('\n');
    }
    munmap(map, 4096);
    return 0;
}
