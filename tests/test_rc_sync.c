/* test_rc_sync.c - RC frame scheduler and CRSF 0x3A handset sync (EdgeTX style). Run: tests/run.sh */
#include "ltx_internal.h"
#include "test_hal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static ltx_core_t C;
static ltx_virtual_hw_t *VH;
static const ltx_hal_t *V;
static ltx_hal_t H;
static int g_pass, g_fail;
static const char *g_id = "";

#define CHECK(cond, ...)                                     \
    do {                                                     \
        if (cond) {                                          \
            g_pass++;                                        \
        } else {                                             \
            g_fail++;                                        \
            printf("  FAIL [%s] line %d: ", g_id, __LINE__); \
            printf(__VA_ARGS__);                             \
            printf("\n");                                    \
        }                                                    \
    } while (0)
#define MAXF          200000 /* RC frame recorder size per port */
#define UART_FRAME_US 282    /* 26 bytes at 921600 baud: our frame is complete this long after send */

static uint32_t now_us(void)
{
    return V->micros();
}

/* RC frame recorder (per port) */
static uint32_t ts[2][MAXF];
static int nts[2];
static void rec(int port)
{
    if (nts[port] < MAXF) ts[port][nts[port]++] = now_us();
}

/* Injected module -> handset bytes, per port */
static uint8_t inj[2][2048];
static uint16_t inj_len[2];
static void inject(int port, const uint8_t *d, uint16_t n)
{
    memcpy(inj[port] + inj_len[port], d, n);
    inj_len[port] += n;
}
static uint16_t pop_inj(int port, uint8_t *buf, uint16_t max)
{
    uint16_t n = inj_len[port];
    if (n > max) n = max;
    memcpy(buf, inj[port], n);
    memmove(inj[port], inj[port] + n, inj_len[port] - n);
    inj_len[port] -= n;
    return n;
}

/* Simulated ExpressLRS TX module (handset sync side, after CRSFHandset::JustSentRFpacket) */
static struct {
    bool on;
    uint32_t period, next_slot, next_sync, margin;
    uint32_t pending_arrival, last_arrival;
    bool have_pending, have_arrival;
    int32_t avg10, window, window_size;
    int32_t delta_log[4096];
    int ndelta;
} M;

static void be32(uint8_t *b, int32_t v)
{
    uint32_t u = (uint32_t)v;
    b[0] = (uint8_t)(u >> 24);
    b[1] = (uint8_t)(u >> 16);
    b[2] = (uint8_t)(u >> 8);
    b[3] = (uint8_t)u;
}
static uint16_t mk_sync(uint8_t *f, int32_t interval_raw, int32_t offset_raw, uint8_t dest, uint8_t sub)
{
    f[0] = 0xEA;
    f[1] = 13;
    f[2] = 0x3A;
    f[3] = dest;
    f[4] = 0xEE;
    f[5] = sub;
    be32(&f[6], interval_raw);
    be32(&f[10], offset_raw);
    f[14] = ltx_crc8_d5(&f[2], 12);
    return 15;
}
static void inject_sync(int port, int32_t interval_us, int32_t offset_us)
{
    uint8_t f[16];
    uint16_t n = mk_sync(f, interval_us * 10, offset_us * 10, 0xEA, 0x10);
    inject(port, f, n);
}

static void module_on_rc(void)
{
    if (!M.on) return;
    M.pending_arrival = now_us() + UART_FRAME_US;
    M.have_pending = true;
}
static void module_poll(void)
{
    if (!M.on) return;
    uint32_t t = now_us();
    if (M.have_pending && (int32_t)(t - M.pending_arrival) >= 0) {
        M.last_arrival = M.pending_arrival;
        M.have_arrival = true;
        M.have_pending = false;
    }
    if ((int32_t)(t - M.next_slot) >= 0) {
        uint32_t slot = M.next_slot;
        M.next_slot += M.period;
        if (M.have_arrival) {
            int32_t delta = (int32_t)(slot - M.last_arrival);
            if (M.ndelta < 4096) M.delta_log[M.ndelta++] = delta;
            if (delta >= (int32_t)M.period) {
                M.avg10 = -(delta % (int32_t)M.period) * 10;
                M.window = 0;
            } else {
                int32_t wmax = 40000 / (int32_t)M.period;
                M.window_size = (M.window_size + 1 < wmax) ? M.window_size + 1 : wmax;
                M.avg10 = (M.avg10 * M.window + delta * 10) / (M.window + 1);
                if (M.window < M.window_size) M.window++;
            }
        }
    }
    if ((int32_t)(t - M.next_sync) >= 0) {
        M.next_sync += 200000; /* OpenTXsyncPacketInterval 200 ms */
        uint8_t f[16];
        uint16_t n = mk_sync(f, (int32_t)M.period * 10, M.avg10 - (int32_t)M.margin * 10, 0xEA, 0x10);
        inject(0, f, n);
    }
}

/* HAL wrappers */
static void w_int_send(const uint8_t *d, uint16_t n)
{
    if (n == 26 && d[2] == 0x16 && VH->int_rf_powered) {
        rec(0);
        module_on_rc();
    }
    V->int_rf_send(d, n);
}
static uint16_t w_int_recv(uint8_t *b, uint16_t m)
{
    return inj_len[0] ? pop_inj(0, b, m) : V->int_rf_recv(b, m);
}

/* Main-loop emulation: service every poll_us, tick on each ms edge */
static uint32_t g_poll_us = 20;
static bool g_call_service = true;
static uint32_t g_sync_seen, g_sync_at_us;
static void run_us(uint32_t dur)
{
    for (uint32_t t = 0; t < dur; t += g_poll_us) {
        uint32_t ms0 = VH->sim_time_ms;
        ltx_virt_advance_us(g_poll_us);
        module_poll();
        if (g_call_service) ltx_core_rc_service(&C);
        if (VH->sim_time_ms != ms0) ltx_core_tick(&C, (uint16_t)(VH->sim_time_ms - ms0));
        if (C.rc_sched.sync_count != g_sync_seen) {
            g_sync_seen = C.rc_sched.sync_count;
            g_sync_at_us = now_us();
        }
    }
}
static void run_ms(uint32_t ms)
{
    run_us(ms * 1000U);
}
/* keep a sync alive (every 200 ms, like ELRS) while running */
static void run_synced(uint32_t ms, int port, int32_t interval_us)
{
    for (uint32_t t = 0; t < ms; t += 200) {
        inject_sync(port, interval_us, 0);
        run_ms(ms - t < 200 ? ms - t : 200);
    }
}

typedef struct {
    int n;
    double mean;
    int32_t min, max, maxdev;
} stats_t;
static stats_t stats(int port, int from, int to, uint32_t period)
{
    stats_t s = { 0, 0, 0x7FFFFFFF, -0x7FFFFFFF, 0 };
    double sum = 0;
    for (int i = from + 1; i < to; i++) {
        int32_t d = (int32_t)(ts[port][i] - ts[port][i - 1]);
        sum += d;
        s.n++;
        if (d < s.min) s.min = d;
        if (d > s.max) s.max = d;
        int32_t dev = d - (int32_t)period;
        if (dev < 0) dev = -dev;
        if (dev > s.maxdev) s.maxdev = dev;
    }
    s.mean = s.n ? sum / s.n : 0;
    return s;
}
static int frames_in(int port, uint32_t ms)
{
    int a = nts[port];
    run_ms(ms);
    return nts[port] - a;
}

static void boot(bool vcp)
{
    V = ltx_target_virtual_t8l_get_hal();
    VH = ltx_virtual_get_hw();
    H = *V;
    H.int_rf_send = w_int_send;
    H.int_rf_recv = w_int_recv;
    ltx_virt_set_flash_path(NULL);
    VH->flash_initialized = false;
    memset(VH->flash_mem, 0, sizeof(VH->flash_mem));
    VH->sim_time_ms = 1000;
    VH->sim_time_us = 0;
    memset(&M, 0, sizeof(M));
    inj_len[0] = inj_len[1] = 0;
    ltx_core_init(&C, &H);
    g_sync_seen = 0;
    ltx_virt_set_m_button(vcp);
    ltx_virt_set_power_button(true);
    run_ms(3100);
    ltx_virt_set_power_button(false);
    ltx_virt_set_m_button(false);
    run_ms(200);
}

/* Tests */
static void t_default(void)
{
    g_id = "default";
    boot(false);
    CHECK(C.power_state == LTX_PWR_RUNNING && C.int_rf_active, "not running with internal RF");
    int a = nts[0];
    run_ms(1000);
    int n = nts[0] - a;
    stats_t s = stats(0, a, nts[0], 4000);
    printf("  default (no sync): %d frames/s, interval mean %.1f min %d max %d us\n", n, s.mean, s.min, s.max);
    CHECK(n >= 249 && n <= 251, "default rate %d/s", n);
    CHECK(s.maxdev <= (int32_t)g_poll_us, "default jitter %d us", s.maxdev);
    CHECK(!C.rc_sched.synced && ltx_rc_period_us(&C) == 4000, "synced without 0x3A");
}

static void t_rates(void)
{
    g_id = "rates";
    static const int hz[] = { 50, 150, 250, 500, 1000, 250 };
    printf("  rate  period  frames/1s  mean_us    min    max  jitter(maxdev)  first_frame_after_sync  1st_interval\n");
    for (unsigned k = 0; k < sizeof(hz) / sizeof(hz[0]); k++) {
        uint32_t period = 1000000U / (uint32_t)hz[k];
        uint32_t prev_period = ltx_rc_period_us(&C);
        uint32_t sc = C.rc_sched.sync_count;
        inject_sync(0, (int32_t)period, 0);
        int a = nts[0];
        run_ms(5);
        CHECK(C.rc_sched.sync_count == sc + 1 && C.rc_sched.period_us == period, "%d Hz sync not accepted", hz[k]);
        run_ms(195 + period / 1000U * 3U);
        /* first two frames sent after the core accepted the sync */
        int i0 = a;
        while (i0 < nts[0] && (int32_t)(ts[0][i0] - g_sync_at_us) <= 0) i0++;
        int32_t first = (int32_t)(ts[0][i0] - g_sync_at_us);
        int32_t iv1 = (int32_t)(ts[0][i0 + 1] - ts[0][i0]);
        uint32_t bound = (period > prev_period ? prev_period : period) + g_poll_us;
        CHECK(first <= (int32_t)bound, "%d Hz: first frame %d us after sync (bound %u)", hz[k], first, bound);
        CHECK(abs(iv1 - (int32_t)period) <= (int32_t)g_poll_us, "%d Hz: first interval %d", hz[k], iv1);
        int b = nts[0];
        run_synced(1000, 0, (int32_t)period);
        int n = nts[0] - b;
        stats_t s = stats(0, b, nts[0], period);
        printf("  %4d  %6u  %9d  %7.1f  %5d  %5d  %14d  %22d  %12d\n", hz[k], period, n, s.mean, s.min, s.max, s.maxdev,
               first, iv1);
        CHECK(abs(n - hz[k]) <= 1, "%d Hz: %d frames/s", hz[k], n);
        CHECK(s.maxdev <= (int32_t)g_poll_us, "%d Hz: jitter %d us", hz[k], s.maxdev);
    }
}

/* one sync with an offset: exactly one interval changes, by the bounded offset */
static void one_offset(uint32_t period, int32_t offset_us, int32_t expect_shift)
{
    run_synced(400, 0, (int32_t)period);
    inject_sync(0, (int32_t)period, offset_us);
    int a = nts[0];
    run_ms(300);
    int b = nts[0];
    int changed = 0;
    int32_t got = 0;
    for (int i = a; i < b; i++) { /* from the last frame before the sync */
        int32_t d = (int32_t)(ts[0][i] - ts[0][i - 1]) - (int32_t)period;
        if (abs(d) > (int32_t)g_poll_us) {
            changed++;
            got += d;
        }
    }
    printf("  period %5u offset %+6d us -> net phase shift %+6d us over %d interval(s) (expected %+d)\n", period,
           offset_us, got, changed, LTX_RC_SYNC_PHASE_SIGN * expect_shift);
    /* a shift landing in the past is sent at once, so it may spread over two intervals */
    CHECK(changed >= 1 && changed <= 2, "offset %d: %d intervals changed", offset_us, changed);
    CHECK(abs(got - LTX_RC_SYNC_PHASE_SIGN * expect_shift) <= (int32_t)g_poll_us, "offset %d: shift %d exp %d",
          offset_us, got, expect_shift);
    CHECK(C.rc_sched.offset_us == offset_us, "offset not stored");
}
static void t_offset(void)
{
    g_id = "offset";
    one_offset(4000, 1000, 1000);
    one_offset(4000, -1000, -1000);
    one_offset(4000, 10000, 2000);   /* bounded to +period/2 */
    one_offset(4000, -10000, -2000); /* bounded to -period/2 */
    one_offset(1000, 300, 300);
    one_offset(1000, -900, -500);
    one_offset(20000, 7000, 7000);
}

/* closed loop against the simulated ELRS module: our frames must settle just before its RF slot */
static void t_closed_loop(uint32_t period, uint32_t slot_phase)
{
    g_id = "closed_loop";
    memset(&M, 0, sizeof(M));
    M.period = period;
    M.margin = 100;
    M.next_slot = now_us() + slot_phase;
    M.next_sync = now_us() + 50000;
    M.on = true;
    run_ms(2000);
    int from = M.ndelta - (int)(1000000U / period);
    if (from < 0) from = 0;
    int32_t mn = 0x7FFFFFFF, mx = -0x7FFFFFFF;
    for (int i = from; i < M.ndelta; i++) {
        if (M.delta_log[i] < mn) mn = M.delta_log[i];
        if (M.delta_log[i] > mx) mx = M.delta_log[i];
    }
    printf("  module %4u us, slot phase %4u: initial slot-arrival %5d us -> settled %d..%d us (target margin %u)\n",
           period, slot_phase, M.ndelta ? M.delta_log[0] : -1, mn, mx, M.margin);
    CHECK(mn >= (int32_t)M.margin - 2 * (int32_t)g_poll_us && mx <= (int32_t)M.margin + 2 * (int32_t)g_poll_us,
          "period %u: did not settle at margin (%d..%d)", period, mn, mx);
    M.on = false;
}

static void t_timeout(void)
{
    g_id = "timeout";
    run_synced(400, 0, 1000);
    inject_sync(0, 1000, 0);
    run_ms(2);
    uint32_t last = g_sync_at_us;
    run_ms(1298);
    int n_late = frames_in(0, 100);
    CHECK(C.rc_sched.synced && n_late >= 99 && n_late <= 101, "sync dropped early (%d frames in 100 ms at 1.4 s)",
          n_late);
    run_ms(150);
    uint32_t gone = now_us() - last;
    CHECK(!C.rc_sched.synced && ltx_rc_period_us(&C) == 4000 && C.rc_sched.offset_us == 0,
          "still synced %u us after last 0x3A", gone);
    int a = nts[0];
    run_ms(1000);
    stats_t s = stats(0, a, nts[0], 4000);
    printf("  timeout: 1000 Hz at 1.3-1.4 s (%d frames/100 ms), default after %u ms: %d frames/s, jitter %d us\n",
           n_late, gone / 1000U, nts[0] - a, s.maxdev);
    CHECK(nts[0] - a >= 249 && nts[0] - a <= 251 && s.maxdev <= (int32_t)g_poll_us, "not back to 250 Hz: %d",
          nts[0] - a);
}

static void t_invalid(void)
{
    g_id = "invalid";
    uint8_t f[32];
    uint16_t n;
    struct {
        const char *what;
        int len_adj;
        int32_t iv;
        int32_t off;
        uint8_t dest;
        uint8_t sub;
        int bad_crc;
    } cases[] = {
        { "bad CRC", 0, 20000, 0, 0xEA, 0x10, 1 },         { "short (10B payload)", -1, 20000, 0, 0xEA, 0x10, 0 },
        { "dest 0xEE", 0, 20000, 0, 0xEE, 0x10, 0 },       { "subtype 0x11", 0, 20000, 0, 0xEA, 0x11, 0 },
        { "interval 0", 0, 0, 0, 0xEA, 0x10, 0 },          { "interval < 0", 0, -40000, 0, 0xEA, 0x10, 0 },
        { "interval 2 s", 0, 20000000, 0, 0xEA, 0x10, 0 }, { "offset 1.5 s", 0, 20000, 15000000, 0xEA, 0x10, 0 },
    };
    int a_ok = 0;
    for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        n = mk_sync(f, cases[i].iv, cases[i].off, cases[i].dest, cases[i].sub);
        if (cases[i].len_adj) {
            f[1] = 12;
            n = 14;
            f[13] = ltx_crc8_d5(&f[2], 11);
        }
        if (cases[i].bad_crc) f[14] ^= 0x5A;
        uint32_t sc = C.rc_sched.sync_count;
        inject(0, f, n);
        run_ms(20);
        bool ignored = C.rc_sched.sync_count == sc && !C.rc_sched.synced && ltx_rc_period_us(&C) == 4000;
        CHECK(ignored, "%s accepted", cases[i].what);
        a_ok += ignored;
    }
    /* garbage + a valid frame split across reads still parses (stream path) */
    uint8_t g[] = { 0x00, 0xEA, 0xFF, 0x3A };
    inject(0, g, sizeof g);
    n = mk_sync(f, 20000, 0, 0xEA, 0x10);
    inject(0, f, n);
    run_ms(20);
    CHECK(C.rc_sched.synced && C.rc_sched.period_us == 2000, "valid frame after garbage not accepted");
    /* clamps */
    inject_sync(0, 500, 0);
    run_ms(20);
    CHECK(C.rc_sched.period_us == 1000, "500 us not clamped to 1000 (%u)", C.rc_sched.period_us);
    inject_sync(0, 60000, 0);
    run_ms(20);
    CHECK(C.rc_sched.period_us == 50000, "60000 us not clamped to 50000 (%u)", C.rc_sched.period_us);
    printf("  invalid: %d/8 malformed or out-of-range 0x3A ignored; inactive port ignored; 500->1000 and 60000->50000 "
           "us clamped\n",
           a_ok);
    run_synced(200, 0, 4000);
}

static void t_passthrough(void)
{
    g_id = "passthrough";
    boot(true);
    CHECK(C.usb_mode == LTX_USB_MODE_VCP, "no VCP boot");
    run_synced(600, 0, 2000);
    CHECK(C.rc_sched.synced && C.rc_sched.period_us == 2000, "not synced at 500 Hz");
    CHECK(ltx_core_enter_passthrough(&C), "enter passthrough refused");
    int n_pt = frames_in(0, 1000);
    ltx_core_exit_passthrough(&C);
    run_ms(10);
    int a = nts[0];
    run_ms(1000);
    stats_t s = stats(0, a, nts[0], 4000);
    printf("  passthrough: %d RC frames in 1 s bridged, %d frames/s after exit (unsynced, jitter %d us)\n", n_pt,
           nts[0] - a, s.maxdev);
    CHECK(n_pt == 0, "%d RC frames during passthrough", n_pt);
    CHECK(C.power_state == LTX_PWR_RUNNING && nts[0] - a >= 249 && nts[0] - a <= 251 && !C.rc_sched.synced,
          "after exit: state %d, %d frames/s, synced %d", C.power_state, nts[0] - a, C.rc_sched.synced);
}

static void t_power_off_and_cal(void)
{
    g_id = "poweroff_cal";
    C.store.global.buttons.power_hold_ms = 3000;
    run_synced(400, 0, 2000);
    ltx_virt_set_power_button(true);
    run_synced(800, 0, 2000);
    int a = nts[0];
    run_synced(1000, 0, 2000);
    int n_off = nts[0] - a;
    bool was_turning_off = C.power_state == LTX_PWR_TURNING_OFF;
    ltx_virt_set_power_button(false);
    run_synced(200, 0, 2000);
    CHECK(was_turning_off && n_off >= 499 && n_off <= 501, "power-off countdown: turning_off %d, %d frames/s",
          was_turning_off, n_off);
    CHECK(C.power_state == LTX_PWR_RUNNING, "countdown not cancelled (%d)", C.power_state);
    CHECK(ltx_core_calibration(&C, 0), "calibration start refused");
    a = nts[0];
    run_synced(1000, 0, 2000);
    int n_cal = nts[0] - a;
    CHECK(C.power_state == LTX_PWR_CALIBRATING && n_cal >= 499 && n_cal <= 501, "calibration: %d frames/s", n_cal);
    ltx_core_calibration(&C, 3);
    printf("  power-off countdown: %d frames/s at 500 Hz sync; calibration: %d frames/s\n", n_off, n_cal);
}

/* targets that only call ltx_core_tick (1 ms) or ltx_virt_step_ms, and a HAL without micros */
static void t_drivers(void)
{
    g_id = "drivers";
    g_call_service = false;
    g_poll_us = 1000;
    ltx_apply_rf(&C); /* start unsynced, at the default rate */
    int a = nts[0];
    run_ms(1000);
    int n_def = nts[0] - a;
    run_synced(200, 0, 1000);
    a = nts[0];
    run_synced(1000, 0, 1000);
    int n_1k = nts[0] - a;
    run_synced(200, 0, 6666);
    a = nts[0];
    run_synced(1000, 0, 6666);
    stats_t s150 = stats(0, a, nts[0], 6666);
    int n_150 = nts[0] - a;
    CHECK(n_def >= 249 && n_def <= 251 && n_1k >= 999 && n_1k <= 1001 && n_150 >= 149 && n_150 <= 151,
          "tick-only: %d / %d / %d", n_def, n_1k, n_150);
    CHECK(s150.maxdev <= 1000, "tick-only 150 Hz jitter %d", s150.maxdev);
    g_call_service = true;
    g_poll_us = 20;

    inject_sync(0, 1000, 0);
    run_ms(5);
    a = nts[0];
    ltx_virt_step_ms(&C, 1000, 10);
    int n_step = nts[0] - a;
    CHECK(n_step >= 999 && n_step <= 1001, "ltx_virt_step_ms(10): %d frames/s at 1 kHz", n_step);

    H.micros = NULL;
    inject_sync(0, 2000, 0);
    run_ms(5);
    a = nts[0];
    run_synced(1000, 0, 2000);
    stats_t sm = stats(0, a, nts[0], 2000);
    int n_ms = nts[0] - a;
    CHECK(n_ms >= 499 && n_ms <= 501 && sm.maxdev <= 1000, "micros=NULL: %d/s jitter %d", n_ms, sm.maxdev);
    H.micros = V->micros;
    printf("  tick-only @1 ms: default %d/s, 1 kHz %d/s, 150 Hz %d/s (jitter %d us); step_ms(10) at 1 kHz: %d/s; "
           "micros=NULL 500 Hz: %d/s (jitter %d us)\n",
           n_def, n_1k, n_150, s150.maxdev, n_step, n_ms, sm.maxdev);
}

int main(void)
{
    printf("== RC scheduler / CRSF 0x3A sync (service polled every %u us, tick every 1 ms)\n", g_poll_us);
    t_default();
    t_rates();
    t_offset();
    t_closed_loop(4000, 1234);
    t_closed_loop(2000, 300);
    t_closed_loop(1000, 777);
    t_closed_loop(6666, 5000);
    t_timeout();
    t_invalid();
    t_power_off_and_cal();
    t_drivers();
    t_passthrough();
    printf("RESULT: %d pass, %d fail\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
