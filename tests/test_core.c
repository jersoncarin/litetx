/* Core tests: storage, power state machine, buttons, calibration, mixer and switches, LEDs, model RF.
 * Run: tests/run.sh core */
#define _GNU_SOURCE
#include "litetx_core.h"
#include "test_hal.h"
#include "ltx_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static ltx_core_t *C;
static ltx_virtual_hw_t *VH;
static const ltx_hal_t *V;
static ltx_hal_t H;
static int g_pass, g_fail;
static const char *g_id = "";

#define CHECK(cond, ...)                                             \
    do {                                                             \
        if (cond) {                                                  \
            g_pass++;                                                \
        } else {                                                     \
            g_fail++;                                                \
            printf("  FAIL [%s] %s:%d: ", g_id, __func__, __LINE__); \
            printf(__VA_ARGS__);                                     \
            printf("\n");                                            \
        }                                                            \
    } while (0)

/* HAL wrappers */
static int n_save, n_exit_hook, n_set_power_on, n_set_power_off;
static int w2d_n;
static uint8_t w2d_field[64], w2d_val[64]; /* 0x2D writes seen on the int UART */
static uint8_t raw_tx[4096];
static uint16_t raw_tx_len; /* passthrough bytes */
static int rf_mute;         /* int_rf_recv returns nothing */
static uint8_t inj[4096];
static uint16_t inj_len, inj_chunk; /* injected UART bytes */
static int pass_virtual_rx = 1;

static bool w_flash_save(const void *b, uint32_t s)
{
    n_save++;
    return V->flash_save(b, s);
}
static void w_exit_hook(void)
{
    n_exit_hook++;
    V->int_rf_exit_bootloader();
}
static void w_int_power(bool on)
{
    if (on)
        n_set_power_on++;
    else
        n_set_power_off++;
    V->int_rf_set_power(on);
}
static void w_int_send(const uint8_t *d, uint16_t n)
{
    if (n == 8 && d[0] == 0xEE && d[2] == 0x2D && w2d_n < 64) {
        w2d_field[w2d_n] = d[5];
        w2d_val[w2d_n] = d[6];
        w2d_n++;
    }
    if (C && C->power_state == LTX_PWR_PASSTHROUGH && raw_tx_len + n <= sizeof(raw_tx)) {
        memcpy(&raw_tx[raw_tx_len], d, n);
        raw_tx_len += n;
    }
    V->int_rf_send(d, n);
}
static uint16_t w_int_recv(uint8_t *buf, uint16_t max)
{
    if (inj_len) {
        uint16_t n = inj_len;
        if (inj_chunk && n > inj_chunk) n = inj_chunk;
        if (n > max) n = max;
        memcpy(buf, inj, n);
        memmove(inj, inj + n, inj_len - n);
        inj_len -= n;
        return n;
    }
    if (rf_mute || !pass_virtual_rx) return 0;
    return V->int_rf_recv(buf, max);
}
static void inject(const uint8_t *d, uint16_t n)
{
    memcpy(inj + inj_len, d, n);
    inj_len += n;
}

static void world(bool with_hook)
{
    V = ltx_target_virtual_t8l_get_hal();
    VH = ltx_virtual_get_hw();
    H = *V;
    H.flash_save = w_flash_save;
    H.int_rf_send = w_int_send;
    H.int_rf_recv = w_int_recv;
    H.int_rf_set_power = w_int_power;
    H.int_rf_exit_bootloader = with_hook ? w_exit_hook : NULL;
    ltx_virt_set_flash_path(NULL);
    VH->flash_initialized = false;
    memset(VH->flash_mem, 0, sizeof(VH->flash_mem));
    VH->sim_time_ms = 1000;
    VH->vcp_rx_len = 0;
    VH->vcp_tx_len = 0;
    VH->in_dfu_bootloader = false;
    VH->reset_pending = false;
    rf_mute = 0;
    inj_len = 0;
    inj_chunk = 0;
    pass_virtual_rx = 1;
    w2d_n = 0;
    raw_tx_len = 0;
    if (!C) C = calloc(1, sizeof(*C));
    ltx_core_init(C, &H);
    n_save = n_exit_hook = n_set_power_on = n_set_power_off = 0;
}
static void step(uint32_t ms)
{
    ltx_virt_step_ms(C, ms, 10);
}
static void power_on(bool vcp)
{
    ltx_virt_set_m_button(vcp);
    ltx_virt_set_power_button(true);
    step(3100);
    ltx_virt_set_power_button(false);
    ltx_virt_set_m_button(false);
    step(100);
}
static ltx_model_t *AM(void)
{
    return &C->store.models[C->store.global.active_model_idx];
}
static bool latch(void)
{
    return ((VH->gpio_out[LTX_PORT_B] >> 9) & 1U) != 0;
}
static uint8_t crsf_fin(uint8_t *f, unsigned n)
{
    f[1] = (uint8_t)(n - 2);
    f[n - 1] = ltx_crc8_d5(&f[2], n - 3);
    return (uint8_t)n;
}
__attribute__((unused)) static void msp_send(uint16_t cmd, const uint8_t *pl, uint16_t len)
{
    uint8_t f[64];
    uint16_t n = ltx_msp2_build_frame('<', cmd, pl, len, f);
    memcpy(VH->vcp_rx_buf + VH->vcp_rx_len, f, n);
    VH->vcp_rx_len += n;
}

/* CRSF 0x29 / 0x2B bounded copies */
static void t_h2(void)
{
    g_id = "H2";
    world(true);
    power_on(false);
    step(500);
    /* 0x29, 16-byte name, no NUL, frame ends right after (heap buffer of exact size) */
    unsigned n = 3 + 2 + 16 + 1;
    uint8_t *f = malloc(n);
    f[0] = 0xEA;
    f[2] = 0x29;
    f[3] = 0xEA;
    f[4] = 0xEE;
    memset(f + 5, 'N', 16);
    crsf_fin(f, n);
    char before[20];
    memcpy(before, C->telem.tx_module_name, 20);
    ltx_crsf_parse_frame(C, f, (uint8_t)n);
    free(f);
    CHECK(memcmp(before, C->telem.tx_module_name, 20) == 0, "unterminated 0x29 name accepted");
    /* 0x29 with terminated 30-char name: truncated to 19 + NUL */
    n = 3 + 2 + 31 + 14 + 1;
    f = malloc(n);
    memset(f, 0, n);
    f[0] = 0xEA;
    f[2] = 0x29;
    f[3] = 0xEA;
    f[4] = 0xEE;
    memset(f + 5, 'L', 30);
    crsf_fin(f, n);
    ltx_crsf_parse_frame(C, f, (uint8_t)n);
    free(f);
    CHECK(strnlen(C->telem.tx_module_name, 20) == 19 && C->telem.tx_module_name[19] == 0, "long name not truncated");
    /* 0x2B selection with options/unit running to the frame end (CRC must not leak into strings) */
    C->elrs_lua.target_addr = 0xEE;
    C->elrs_lua.scan_state = LTX_ELRS_SCAN_READY;
    n = 3 + 4 + 2 + 2 + 40 + 1;
    f = malloc(n);
    f[0] = 0xEA;
    f[2] = 0x2B;
    f[3] = 0xEA;
    f[4] = 0xEE;
    f[5] = 1;
    f[6] = 0;
    f[7] = 0;
    f[8] = CRSF_PARAM_SELECTION;
    f[9] = 'A';
    f[10] = 0;
    memset(f + 11, 'x', 40);
    crsf_fin(f, n);
    ltx_crsf_parse_frame(C, f, (uint8_t)n);
    free(f);
    ltx_elrs_field_t *ef = &C->elrs_lua.fields[0];
    CHECK(strcmp(ef->name, "A") == 0, "name '%s'", ef->name);
    CHECK(strlen(ef->options) == 40 && strspn(ef->options, "x") == 40, "options len %zu (CRC leaked?)",
          strlen(ef->options));
    /* 0x2B info string longer than options[112], unterminated */
    n = 3 + 4 + 2 + 2 + 200 + 1;
    f = malloc(n);
    f[0] = 0xEA;
    f[2] = 0x2B;
    f[3] = 0xEA;
    f[4] = 0xEE;
    f[5] = 2;
    f[6] = 0;
    f[7] = 0;
    f[8] = CRSF_PARAM_INFO;
    f[9] = 'I';
    f[10] = 0;
    memset(f + 11, 'i', 200);
    crsf_fin(f, n);
    ltx_crsf_parse_frame(C, f, (uint8_t)n);
    free(f);
    CHECK(strlen(C->elrs_lua.fields[1].options) == 111, "info len %zu", strlen(C->elrs_lua.fields[1].options));
}

/* Stale button trackers */
static void t_h3(void)
{
    g_id = "H3";
    world(true);
    power_on(false);
    step(1000);
    ltx_button_cfg_t *bc = &C->store.global.buttons;
    bc->pwr_short_click = LTX_BTN_ACT_NONE;
    bc->pwr_double_click = LTX_BTN_ACT_NONE;
    bc->m_short_click = LTX_BTN_ACT_NEXT_MODEL;
    bc->m_double_click = LTX_BTN_ACT_NONE;
    CHECK(ltx_core_calibration(C, 0), "cal start");
    step(300);
    n_save = 0;
    /* in calibration non-calibration actions do nothing and Power is not a fixed cancel */
    uint8_t mi0 = C->store.global.active_model_idx;
    ltx_virt_set_m_button(true);
    step(100);
    ltx_virt_set_m_button(false);
    step(300);
    ltx_virt_set_power_button(true);
    step(150);
    ltx_virt_set_power_button(false);
    step(300);
    CHECK(C->power_state == LTX_PWR_CALIBRATING && C->store.global.active_model_idx == mi0 && !C->cal_commit_pending,
          "unbound buttons acted in calibration: state %d model %u", C->power_state, C->store.global.active_model_idx);
    ltx_virt_set_power_button(true);
    step(2000);
    ltx_virt_set_power_button(false);
    step(300);
    CHECK(C->power_state == LTX_PWR_CALIBRATING && latch(), "Power hold in calibration -> state %d", C->power_state);
    /* configured Calibration Cancel */
    bc->pwr_short_click = LTX_BTN_ACT_CALIB_CANCEL;
    ltx_virt_set_power_button(true);
    step(150);
    ltx_virt_set_power_button(false);
    step(300);
    CHECK(C->power_state == LTX_PWR_RUNNING && n_save == 0 && latch(), "Calib Cancel click -> state %d saves %d",
          C->power_state, n_save);
    step(4000);
    CHECK(C->power_state == LTX_PWR_RUNNING, "later state %d", C->power_state);
    /* configured Calibration Start / Save click saves; no stale M action afterwards */
    bc->m_short_click = LTX_BTN_ACT_CALIB_START;
    bc->m_long_hold = LTX_BTN_ACT_ELRS_BIND;
    uint8_t model0 = C->store.global.active_model_idx;
    ltx_core_calibration(C, 0);
    for (int a = 0; a < 4; a++) ltx_virt_set_stick_adc((uint8_t)a, 300);
    step(300);
    for (int a = 0; a < 4; a++) ltx_virt_set_stick_adc((uint8_t)a, 3800);
    step(300);
    for (int a = 0; a < 4; a++) ltx_virt_set_stick_adc((uint8_t)a, 2050);
    step(300);
    int w0 = w2d_n;
    ltx_virt_set_m_button(true);
    step(100);
    ltx_virt_set_m_button(false);
    step(1500);
    CHECK(C->power_state == LTX_PWR_RUNNING, "M commit -> state %d", C->power_state);
    CHECK(C->store.global.calib[0].min_adc < 400 && C->store.global.calib[0].max_adc > 3700 &&
              C->store.global.calib[0].mid_adc > 1950 && C->store.global.calib[0].mid_adc < 2150,
          "calib0 %u/%u/%u", C->store.global.calib[0].min_adc, C->store.global.calib[0].mid_adc,
          C->store.global.calib[0].max_adc);
    CHECK(C->store.global.active_model_idx == model0 && w2d_n == w0,
          "stale M action after commit (model %u, writes %d)", C->store.global.active_model_idx, w2d_n - w0);
    /* M+Power hold 4 s, release M first: must not power off */
    ltx_virt_set_m_button(true);
    step(100);
    ltx_virt_set_power_button(true);
    step(4000);
    ltx_virt_set_m_button(false);
    step(300);
    CHECK(C->power_state == LTX_PWR_RUNNING, "release M after 4s M+Pwr -> state %d", C->power_state);
    ltx_virt_set_power_button(false);
    step(300);
    CHECK(C->power_state == LTX_PWR_RUNNING && latch(), "after Pwr release state %d", C->power_state);
}

/* Outputs keep running */
static void t_h4(void)
{
    g_id = "H4";
    world(true);
    power_on(false);
    step(500);
    C->store.global.buttons.power_hold_ms = 3000;
    uint32_t f0 = VH->hid_report_count, r0 = VH->int_rf_frame_count;
    ltx_virt_set_power_button(true);
    step(2900);
    ltx_virt_set_power_button(false);
    step(100);
    uint32_t hid = VH->hid_report_count - f0, rc = VH->int_rf_frame_count - r0;
    CHECK(C->power_state == LTX_PWR_RUNNING, "cancelled power-off state %d", C->power_state);
    CHECK(hid >= 295 && rc >= 295, "frames during 3s hold: HID %u RF %u (one per 10ms tick expected)", hid, rc);
    ltx_core_calibration(C, 0);
    f0 = VH->hid_report_count;
    r0 = VH->int_rf_frame_count;
    step(1000);
    CHECK(VH->hid_report_count - f0 >= 99 && VH->int_rf_frame_count - r0 >= 99,
          "frames during calibration HID %u RF %u", VH->hid_report_count - f0, VH->int_rf_frame_count - r0);
    ltx_core_calibration(C, 3);
}

/* Passthrough */
static uint16_t pt_exit_frame(uint8_t *f)
{
    uint8_t p = 0;
    return ltx_msp2_build_frame('<', MSP2_LTX_PASSTHROUGH, &p, 1, f);
}
static void t_h5(void)
{
    g_id = "H5";
    world(true);
    /* not allowed during TURNING_ON or in HID mode */
    ltx_virt_set_m_button(true);
    ltx_virt_set_power_button(true);
    step(500);
    CHECK(C->power_state == LTX_PWR_TURNING_ON && !ltx_core_enter_passthrough(C), "entry during TURNING_ON");
    step(2700);
    ltx_virt_set_power_button(false);
    ltx_virt_set_m_button(false);
    step(100);
    CHECK(C->usb_mode == LTX_USB_MODE_VCP, "vcp");
    CHECK(ltx_core_enter_passthrough(C) && C->power_state == LTX_PWR_PASSTHROUGH && VH->int_rf_in_bootloader, "enter");
    /* PC -> module */
    uint8_t esp[] = { 0xC0, 0x00, 0x08, 0x24, 0x00, 0x00, 0x00, 0x00, 0x00, 0x07, 0x07, 0x12, 0x20, 0xC0 };
    raw_tx_len = 0;
    memcpy(VH->vcp_rx_buf, esp, sizeof esp);
    VH->vcp_rx_len = sizeof esp;
    step(30);
    CHECK(raw_tx_len == sizeof esp && memcmp(raw_tx, esp, sizeof esp) == 0, "USB->UART forwarded %u bytes", raw_tx_len);
    /* module -> PC */
    uint8_t resp[] = { 0xC0, 0x01, 0x08, 0x04, 0x00, 0x07, 0x07, 0x12, 0x20, 0xC0 };
    VH->vcp_tx_len = 0;
    inject(resp, sizeof resp);
    step(30);
    CHECK(VH->vcp_tx_len == sizeof resp && memcmp(VH->vcp_tx_buf, resp, sizeof resp) == 0, "UART->USB %u bytes",
          VH->vcp_tx_len);
    /* no RC frames while bridged */
    CHECK(!C->int_rf_active && !C->telem.connected, "rf active/link in passthrough");
    /* exit via MSP frame sniffed in the stream (split over 2 reads) */
    uint8_t ef[16];
    uint16_t en = pt_exit_frame(ef);
    VH->vcp_tx_len = 0;
    memcpy(VH->vcp_rx_buf, ef, 4);
    VH->vcp_rx_len = 4;
    step(10);
    CHECK(C->power_state == LTX_PWR_PASSTHROUGH, "left early");
    memcpy(VH->vcp_rx_buf, ef + 4, en - 4);
    VH->vcp_rx_len = (uint16_t)(en - 4);
    step(10);
    CHECK(C->power_state == LTX_PWR_RUNNING && n_exit_hook == 1, "MSP exit: state %d hook %d", C->power_state,
          n_exit_hook);
    CHECK(VH->vcp_tx_len >= 10 && VH->vcp_tx_buf[0] == '$' && VH->vcp_tx_buf[2] == '>', "exit reply");
    CHECK(!VH->int_rf_in_bootloader && VH->int_rf_baud == 921600 && C->int_rf_active,
          "module restored (boot=%d baud=%u)", VH->int_rf_in_bootloader, VH->int_rf_baud);
    step(400);
    CHECK(C->elrs_lua.scan_state == LTX_ELRS_SCAN_READY && C->telem.connected, "rediscovery %d link %d",
          C->elrs_lua.scan_state, C->telem.connected);
    /* exit via Power long-press (3 s), no power-off afterwards */
    CHECK(ltx_core_enter_passthrough(C), "re-enter");
    ltx_virt_set_power_button(true);
    step(2800);
    CHECK(C->power_state == LTX_PWR_PASSTHROUGH, "left before 3s");
    step(400);
    CHECK(C->power_state == LTX_PWR_RUNNING, "Power long-press exit state %d", C->power_state);
    step(3000);
    ltx_virt_set_power_button(false);
    step(200);
    CHECK(C->power_state == LTX_PWR_RUNNING && latch(), "held after exit -> state %d", C->power_state);
    /* fallback without exit hook: BOOT released, power-cycled, re-powered after the off time */
    world(false);
    power_on(true);
    CHECK(ltx_core_enter_passthrough(C), "enter (no hook)");
    n_set_power_off = n_set_power_on = 0;
    ltx_core_exit_passthrough(C);
    CHECK(((VH->gpio_out[LTX_PORT_B] >> 14) & 1U) == 1U && n_set_power_off >= 1 && !VH->int_rf_powered,
          "fallback release/off");
    VH->int_rf_in_bootloader = false; /* virtual: the power cycle restarts the module */
    step(200);
    CHECK(VH->int_rf_powered && C->int_rf_active && n_set_power_on >= 1, "fallback re-power");
    step(300);
    CHECK(C->elrs_lua.scan_state == LTX_ELRS_SCAN_READY, "fallback rediscovery %d", C->elrs_lua.scan_state);
}

/* ELRS commands by name */
static void t_h6(void)
{
    g_id = "H6";
    world(true);
    power_on(false);
    step(500);
    CHECK(C->elrs_lua.scan_state == LTX_ELRS_SCAN_READY, "discovery %d", C->elrs_lua.scan_state);
    uint8_t mp = C->elrs_lua.fields[5].value;
    w2d_n = 0;
    CHECK(ltx_elrs_command(C, 1), "wifi");
    CHECK(w2d_n == 1 && w2d_field[0] == 9 && w2d_val[0] == 1, "WiFi wrote field %u val %u (expect 9 'Enable WiFi')",
          w2d_field[0], w2d_val[0]);
    CHECK(ltx_elrs_command(C, 0), "bind");
    CHECK(w2d_n == 2 && w2d_field[1] == 11 && w2d_val[1] == 1, "Bind wrote field %u (expect 11 'Bind')", w2d_field[1]);
    step(100);
    CHECK(C->elrs_lua.fields[5].value == mp, "Max Power changed %u -> %u", mp, C->elrs_lua.fields[5].value);
    CHECK(!ltx_elrs_command(C, 2), "unknown command 2 accepted");
    /* button actions route through ltx_elrs_command */
    w2d_n = 0;
    C->store.global.buttons.m_short_click = LTX_BTN_ACT_ELRS_WIFI;
    C->store.global.buttons.m_double_click = LTX_BTN_ACT_NONE;
    ltx_virt_set_m_button(true);
    step(100);
    ltx_virt_set_m_button(false);
    step(50);
    CHECK(w2d_n == 1 && w2d_field[0] == 9, "button WiFi field %u", w2d_field[0]);
    /* unknown ids -> discovery first, executed once found */
    ltx_elrs_start_discovery(C, 0xEC);
    step(300); /* receiver tree: no Bind there */
    C->elrs_bind_field_id = 0;
    w2d_n = 0;
    CHECK(ltx_elrs_command(C, 0), "deferred bind");
    CHECK(w2d_n == 0 && C->elrs_lua.target_addr == 0xEE && C->elrs_lua.scan_state == LTX_ELRS_SCAN_PING,
          "discovery started");
    step(400);
    CHECK(w2d_n == 1 && w2d_field[0] == 11, "deferred bind executed (n=%d field %u)", w2d_n, w2d_field[0]);
}

/* CRSF stream parser */
static void t_h7(void)
{
    g_id = "H7";
    world(true);
    power_on(false);
    step(500);
    pass_virtual_rx = 0; /* only injected bytes from now */
    ltx_elrs_start_discovery(C, 0xEE);
    /* link stats + device info in one read */
    uint8_t ls[14] = { 0xEA, 12, 0x14, 50, 50, 77, 9, 0, 3, 3, 50, 77, 9, 0 };
    ls[13] = ltx_crc8_d5(&ls[2], 11);
    uint8_t di[64];
    unsigned i = 0;
    di[i++] = 0xEA;
    di[i++] = 0;
    di[i++] = 0x29;
    di[i++] = 0xEA;
    di[i++] = 0xEE;
    memcpy(&di[i], "MOD", 4);
    i += 4;
    memset(&di[i], 0, 12);
    i += 12;
    di[i++] = 2;
    di[i++] = 1;
    i++;
    crsf_fin(di, i);
    uint8_t buf[200];
    memcpy(buf, ls, 14);
    memcpy(buf + 14, di, i);
    inject(buf, (uint16_t)(14 + i));
    step(10);
    CHECK(C->telem.uplink_lq == 77 && C->telem.uplink_rssi_dbm == -50 && C->elrs_lua.scan_state == LTX_ELRS_SCAN_READ &&
              C->elrs_lua.total_fields == 2,
          "concatenated: lq %u rssi %d scan %u total %u", C->telem.uplink_lq, C->telem.uplink_rssi_dbm,
          C->elrs_lua.scan_state, C->elrs_lua.total_fields);
    /* ExpressLRS signed int8_t dBm (-45 = 0xD3, ant 2 = -80 = 0xB0) must NOT clamp to -128 */
    uint8_t ls_elrs[14] = { 0xEA, 12, 0x14, 0xD3, 0xB0, 99, 8, 0, 3, 8, 0xC4, 98, 7, 0 };
    ls_elrs[13] = ltx_crc8_d5(&ls_elrs[2], 11);
    inject(ls_elrs, 14);
    step(10);
    CHECK(C->telem.uplink_rssi_dbm == -45 && C->telem.downlink_rssi_dbm == -60 && C->telem.uplink_lq == 99 &&
              C->telem.tx_power_mw == 50,
          "ELRS signed RSSI: up %d dn %d lq %u pwr %u", C->telem.uplink_rssi_dbm, C->telem.downlink_rssi_dbm,
          C->telem.uplink_lq, C->telem.tx_power_mw);
    /* Active antenna 1 selects rssi2 (-80 dBm) */
    ls_elrs[7] = 1;
    ls_elrs[13] = ltx_crc8_d5(&ls_elrs[2], 11);
    inject(ls_elrs, 14);
    step(10);
    CHECK(C->telem.uplink_rssi_dbm == -80, "diversity ant 2 RSSI: %d", C->telem.uplink_rssi_dbm);
    /* field 1 split byte-by-byte with garbage in front, field 2 split across reads */
    uint8_t e1[64];
    i = 0;
    e1[i++] = 0xEA;
    e1[i++] = 0;
    e1[i++] = 0x2B;
    e1[i++] = 0xEA;
    e1[i++] = 0xEE;
    e1[i++] = 1;
    e1[i++] = 0;
    e1[i++] = 0;
    e1[i++] = CRSF_PARAM_SELECTION;
    memcpy(&e1[i], "Packet Rate", 12);
    i += 12;
    memcpy(&e1[i], "a;b;c", 6);
    i += 6;
    e1[i++] = 2;
    e1[i++] = 0;
    e1[i++] = 2;
    e1[i++] = 0;
    e1[i++] = 0;
    i++;
    crsf_fin(e1, i);
    uint8_t garbage[] = { 0x13, 0xEA, 0xFF, 0x00, 0xEE, 0x05, 0x99 };
    inject(garbage, sizeof garbage);
    inject(e1, (uint16_t)i);
    inj_chunk = 1;
    step(800);
    inj_chunk = 0;
    CHECK(C->elrs_lua.loaded_fields == 1 && strcmp(C->elrs_lua.fields[0].name, "Packet Rate") == 0,
          "byte-split field 1: loaded %u", C->elrs_lua.loaded_fields);
    uint8_t e2[64];
    i = 0;
    e2[i++] = 0xEA;
    e2[i++] = 0;
    e2[i++] = 0x2B;
    e2[i++] = 0xEA;
    e2[i++] = 0xEE;
    e2[i++] = 2;
    e2[i++] = 0;
    e2[i++] = 0;
    e2[i++] = CRSF_PARAM_COMMAND;
    memcpy(&e2[i], "Bind", 5);
    i += 5;
    e2[i++] = 0;
    e2[i++] = 100;
    memcpy(&e2[i], "go", 3);
    i += 3;
    i++;
    crsf_fin(e2, i);
    inject(e2, 7);
    step(10);
    inject(e2 + 7, (uint16_t)(i - 7));
    step(10);
    CHECK(C->elrs_lua.scan_state == LTX_ELRS_SCAN_READY && C->elrs_bind_field_id == 2, "split field 2: scan %u bind %u",
          C->elrs_lua.scan_state, C->elrs_bind_field_id);
}

/* Calibration API */
static void t_h8(void)
{
    g_id = "H8";
    world(true);
    CHECK(!ltx_core_calibration(C, 0) && !ltx_core_calibration(C, 1) && !ltx_core_calibration(C, 2) &&
              !ltx_core_calibration(C, 3) && !ltx_core_calibration(C, 4),
          "ops accepted while OFF");
    CHECK(C->power_state == LTX_PWR_OFF && !latch(), "state changed while OFF");
    power_on(false);
    step(200);
    CHECK(!ltx_core_calibration(C, 2) && !ltx_core_calibration(C, 1) && !ltx_core_calibration(C, 3),
          "cal ops without session");
    ltx_calib_t old = C->store.global.calib[2];
    /* start, cancel, commit -> rejected, calibration untouched */
    CHECK(ltx_core_calibration(C, 0) && ltx_core_calibration(C, 3), "start/cancel");
    CHECK(!ltx_core_calibration(C, 2), "commit after cancel accepted");
    /* throttle resting at bottom when the centre is sampled -> commit rejected */
    ltx_core_calibration(C, 0);
    for (int a = 0; a < 4; a++) {
        ltx_virt_set_stick_adc((uint8_t)a, 300);
    }
    step(300);
    for (int a = 0; a < 4; a++) {
        ltx_virt_set_stick_adc((uint8_t)a, 3800);
    }
    step(300);
    for (int a = 0; a < 4; a++) {
        ltx_virt_set_stick_adc((uint8_t)a, 2048);
    }
    ltx_virt_set_stick_adc(2, 300);
    step(300);
    CHECK(ltx_core_calibration(C, 1), "sample");
    CHECK(!ltx_core_calibration(C, 2), "commit while sampling");
    step(1100);
    CHECK(C->cal_center_valid && C->cal_center[0] == 2048, "centre avg %u", C->cal_center[0]);
    CHECK(!ltx_core_calibration(C, 2) && C->power_state == LTX_PWR_CALIBRATING, "throttle-at-bottom centre accepted");
    CHECK(memcmp(&old, &C->store.global.calib[2], sizeof old) == 0, "calib changed");
    ltx_virt_set_stick_adc(2, 2048);
    step(100);
    ltx_core_calibration(C, 1);
    step(1100);
    CHECK(ltx_core_calibration(C, 2) && C->power_state == LTX_PWR_RUNNING, "valid commit");
    /* stored ends sit 10 counts inside the captured 300 / 3800 (factory behaviour) */
    CHECK(C->store.global.calib[2].min_adc == 310 && C->store.global.calib[2].mid_adc == 2048 &&
              C->store.global.calib[2].max_adc == 3790,
          "calib2 %u/%u/%u", C->store.global.calib[2].min_adc, C->store.global.calib[2].mid_adc,
          C->store.global.calib[2].max_adc);
    /* reset = factory default calibration (THR 453 / 2143 / 3741, pot 0 / 2048 / 4095) */
    CHECK(ltx_core_calibration(C, 4) && C->store.global.calib[2].min_adc == 453 &&
              C->store.global.calib[2].mid_adc == 2143 && C->store.global.calib[2].max_adc == 3741 &&
              C->store.global.calib[4].min_adc == 0 && C->store.global.calib[4].mid_adc == 2048 &&
              C->store.global.calib[4].max_adc == 4095,
          "reset to factory calib: THR %u/%u/%u", C->store.global.calib[2].min_adc, C->store.global.calib[2].mid_adc,
          C->store.global.calib[2].max_adc);
}

/* Pot (S1): ends captured, centre fixed at 2048 (factory) */
static void t_cal_pot(void)
{
    g_id = "CAL_POT";
    world(true);
    power_on(false);
    step(300);
    for (uint8_t a = 0; a < 4; a++) ltx_virt_set_stick_adc(a, ltx_virt_axis_center(a));
    step(100);
    /* default (factory) calibration: simulated sticks resting at centre give exactly 0 % */
    CHECK(C->ch_pct_x10[0] == 0 && C->ch_pct_x10[1] == 0 && C->ch_pct_x10[2] == 0 && C->ch_pct_x10[3] == 0,
          "centred sticks: CH1..4 = %d %d %d %d", C->ch_pct_x10[0], C->ch_pct_x10[1], C->ch_pct_x10[2],
          C->ch_pct_x10[3]);
    CHECK(ltx_core_calibration(C, 0), "start");
    for (int a = 0; a < 4; a++) ltx_virt_set_stick_adc((uint8_t)a, 300);
    ltx_virt_set_pot_adc(100);
    step(300);
    for (int a = 0; a < 4; a++) ltx_virt_set_stick_adc((uint8_t)a, 3800);
    ltx_virt_set_pot_adc(3900);
    step(300);
    for (int a = 0; a < 4; a++) ltx_virt_set_stick_adc((uint8_t)a, 2048);
    ltx_virt_set_pot_adc(3000);
    step(300); /* pot left off-centre at save: must not matter */
    ltx_core_calibration(C, 1);
    step(1100);
    CHECK(ltx_core_calibration(C, 2), "commit");
    const ltx_calib_t *pc = &C->store.global.calib[4];
    CHECK(pc->min_adc == 110 && pc->max_adc == 3890 && pc->mid_adc == 2048, "pot %u/%u/%u (expect 110/2048/3890)",
          pc->min_adc, pc->mid_adc, pc->max_adc);
    /* pot only turned to one side of 2048: pot calibration left unchanged */
    ltx_calib_t before = *pc;
    CHECK(ltx_core_calibration(C, 0), "start 2");
    for (int a = 0; a < 4; a++) ltx_virt_set_stick_adc((uint8_t)a, 300);
    ltx_virt_set_pot_adc(2500);
    step(300);
    for (int a = 0; a < 4; a++) ltx_virt_set_stick_adc((uint8_t)a, 3800);
    ltx_virt_set_pot_adc(3900);
    step(300);
    for (int a = 0; a < 4; a++) ltx_virt_set_stick_adc((uint8_t)a, 2048);
    step(300);
    ltx_core_calibration(C, 1);
    step(1100);
    CHECK(ltx_core_calibration(C, 2), "commit 2");
    CHECK(memcmp(&before, pc, sizeof before) == 0, "one-sided pot travel changed pot calib to %u/%u/%u", pc->min_adc,
          pc->mid_adc, pc->max_adc);
}

/* Link expiry + discovery retry */
static void t_h9(void)
{
    g_id = "H9";
    world(true);
    power_on(false);
    step(500);
    CHECK(C->telem.connected, "link");
    rf_mute = 1;
    step(900);
    CHECK(C->telem.connected, "expired too early");
    step(300);
    CHECK(!C->telem.connected && C->telem.signal_bars == 0 && C->telem.uplink_lq == 0, "link not expired");
    int p0 = 0;
    for (int k = 0; k < 1; k++) p0 = (int)VH->int_rf_frame_count;
    uint32_t bs0 = VH->buzzer_tone_seq;
    ltx_elrs_start_discovery(C, 0xEE);
    step(1100);
    CHECK(C->elrs_lua.scan_state == LTX_ELRS_SCAN_PING && C->elrs_retries == 2, "retry every 500ms: retries %u",
          C->elrs_retries);
    step(5000);
    CHECK(C->elrs_lua.scan_state == LTX_ELRS_SCAN_FAILED && C->store.global.rf_off == 1 && !C->int_rf_active &&
              !VH->int_rf_powered && VH->buzzer_tone_seq > bs0,
          "TX silent 5 retries did not auto-off: state %u rf_off %u active %d pwr %d", C->elrs_lua.scan_state,
          C->store.global.rf_off, C->int_rf_active, VH->int_rf_powered);
    (void)p0;
    /* Turning RF back on while still silent holds UART TX quiet during ESP ROM boot, then waits through grace */
    uint32_t tx_before = VH->int_rf_frame_count;
    ltx_button_action(C, LTX_BTN_ACT_TOGGLE_RF);
    CHECK(C->store.global.rf_off == 0 && C->int_rf_active && C->elrs_lua.scan_state == LTX_ELRS_SCAN_PING,
          "re-enable RF did not retry");
    step(150);
    CHECK(VH->int_rf_frame_count == tx_before, "UART TX not held quiet during cold RF boot (%u frames)",
          (unsigned)(VH->int_rf_frame_count - tx_before));
    step(9000);
    CHECK(VH->int_rf_frame_count > tx_before && C->store.global.rf_off == 0 && C->int_rf_active && C->elrs_retries == 0,
          "boot grace counted failures too early: tx %u rf_off %u active %d retries %u",
          (unsigned)(VH->int_rf_frame_count - tx_before), C->store.global.rf_off, C->int_rf_active, C->elrs_retries);
    step(5000);
    CHECK(C->store.global.rf_off == 1 && !C->int_rf_active && C->elrs_lua.scan_state == LTX_ELRS_SCAN_FAILED,
          "re-enabled silent TX did not auto-off after grace + retries");
    /* A slow-booting ELRS 4.x module (~8.2 s baud-cycle to 921600) succeeds cleanly inside the grace window */
    rf_mute = 0;
    VH->sim_module_boot_ms = 8200;
    ltx_button_action(C, LTX_BTN_ACT_TOGGLE_RF);
    step(9500);
    CHECK(C->elrs_lua.scan_state == LTX_ELRS_SCAN_READY && C->telem.connected && C->int_rf_active,
          "slow-booting module failed: state %u conn %u active %d", C->elrs_lua.scan_state, C->telem.connected,
          C->int_rf_active);
    VH->sim_module_boot_ms = 0;
    /* RX (0xEC) scan timeout must NOT turn TX RF off */
    rf_mute = 1;
    ltx_elrs_start_discovery(C, 0xEC);
    step(5000);
    CHECK(C->elrs_lua.scan_state == LTX_ELRS_SCAN_FAILED && C->int_rf_active && C->store.global.rf_off == 0,
          "RX scan failure: state %u active %d rf_off %u", C->elrs_lua.scan_state, C->int_rf_active,
          C->store.global.rf_off);
    rf_mute = 0;
}

/* ADC window change */
static void t_h10(void)
{
    g_id = "H10";
    world(true);
    power_on(false);
    ltx_virt_set_stick_adc(0, 2048);
    step(300);
    C->store.global.adc_filter.window_size = 4;
    ltx_virt_set_stick_adc(0, 3700);
    step(200);
    CHECK(C->adc_filtered[0] == 3700 && C->ch_pwm_us[0] == 2012, "filtered %u CH1 %u", C->adc_filtered[0],
          C->ch_pwm_us[0]);
}

/* Storage sanitize, CRC32, unplug */
static void t_m1(void)
{
    g_id = "M1";
    world(true);
    power_on(false);
    static ltx_storage_t s;
    ltx_storage_init_defaults(&s);
    s.global.active_model_idx = 255;
    memset(s.models[3].name, 'Z', 16);
    s.models[2].stick_mode = 77;
    s.global.buzzer.volume = 0;
    s.models[1].mixes[0].weight = 127;
    ltx_storage_seal(&s);
    V->flash_save(&s, sizeof s);
    C->usb_mode = LTX_USB_MODE_VCP;
    C->power_led_countdown = 3;
    C->btn_m_toggle_state = 1;
    C->btn_pwr_toggle_state = 1;
    ltx_core_unplug_battery_reset(C);
    CHECK(C->store.global.active_model_idx == 0, "idx %u", C->store.global.active_model_idx);
    CHECK(C->store.models[3].name[15] == 0 && C->store.models[2].stick_mode == 2 &&
              C->store.global.buzzer.volume == 1 && C->store.models[1].mixes[0].weight == 125,
          "sanitize");
    CHECK(C->usb_mode == LTX_USB_MODE_OFF && VH->usb_mode == LTX_USB_MODE_OFF && C->power_led_countdown == 0 &&
              C->btn_m_toggle_state == 0 && C->btn_pwr_toggle_state == 0,
          "L13 stale runtime state after unplug");
    /* CRC32 detects every 1-3 bit flip in 20000 random tries; v1 image falls back to defaults */
    ltx_storage_init_defaults(&s);
    int undetected = 0;
    srand(7);
    for (int t = 0; t < 20000; t++) {
        ltx_storage_t c = s;
        int flips = 1 + rand() % 3;
        for (int k = 0; k < flips; k++) {
            size_t pos = 8 + (size_t)rand() % (sizeof c - 12);
            ((uint8_t *)&c)[pos] ^= (uint8_t)(1u << (rand() % 8));
        }
        if (ltx_storage_validate(&c)) undetected++;
    }
    CHECK(undetected == 0, "CRC32 missed %d corruptions", undetected);
    ltx_storage_init_defaults(&s);
    s.version = 1;
    strcpy(s.models[0].name, "OLDV1");
    V->flash_save(&s, sizeof s);
    world(true);
    CHECK(strcmp(C->store.models[0].name, "MODEL 01 QUAD") == 0 && C->store.version == LTX_STORAGE_VERSION,
          "v1 image not replaced by defaults");
    CHECK(ltx_model_is_valid(&C->store.models[0]) && ltx_global_is_valid(&C->store.global), "defaults valid");
    ltx_model_t m = C->store.models[0];
    m.trims[0] = 32000;
    CHECK(!ltx_model_is_valid(&m), "trim 32000 valid");
    m = C->store.models[0];
    m.switch_cfg[0] = 99;
    CHECK(!ltx_model_is_valid(&m), "switch_cfg 99 valid");
    m = C->store.models[0];
    m.special_fn[0] = (ltx_special_fn_t){ LTX_SW_SA_HIGH, LTX_SF_SET_RF_CTRL, 2, 0 };
    CHECK(!ltx_model_is_valid(&m), "SF Set RF 2 valid");
    m.special_fn[0].param1 = 1;
    CHECK(ltx_model_is_valid(&m), "SF Set RF on rejected");
    ltx_global_t g = C->store.global;
    g.calib[0].min_adc = g.calib[0].max_adc = 0;
    CHECK(!ltx_global_is_valid(&g), "zero calibration valid");
}

/* Mixer */
static void clean(ltx_model_t *m)
{
    memset(m->inputs, 0, sizeof m->inputs);
    memset(m->mixes, 0, sizeof m->mixes);
    memset(m->logical_sw, 0, sizeof m->logical_sw);
    memset(m->special_fn, 0, sizeof m->special_fn);
    for (int ch = 0; ch < 16; ch++) m->outputs[ch] = (ltx_output_t){ 0, -100, 100, 0, 0 };
    memset(m->trims, 0, sizeof m->trims);
    for (int i = 0; i < 5; i++) C->store.global.calib[i] = (ltx_calib_t){ 0, 2000, 4000, 0, 0 };
    C->store.global.adc_filter.window_size = 0;
}
static void sticks(uint16_t a0, uint16_t a1, uint16_t a2, uint16_t a3)
{
    ltx_virt_set_stick_adc(0, a0);
    ltx_virt_set_stick_adc(1, a1);
    ltx_virt_set_stick_adc(2, a2);
    ltx_virt_set_stick_adc(3, a3);
}
static void t_mixer(void)
{
    world(true);
    power_on(false);
    ltx_model_t *m = AM();
    clean(m);
    /* CHx source = previous tick mix (order independent) */
    g_id = "M2";
    m->mixes[0] = (ltx_mix_t){ 10, LTX_SRC_CH1, 100, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
    m->mixes[1] = (ltx_mix_t){ 0, LTX_SRC_AIL, 100, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
    m->mixes[2] = (ltx_mix_t){ 11, LTX_SRC_CH1, 100, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
    m->logical_sw[0] = (ltx_logical_sw_t){ LTX_LS_A_GT_X, LTX_SRC_CH1, 500, 0, 0 };
    m->mixes[3] = (ltx_mix_t){ 12, LTX_SRC_MAX, 100, 0, 0, 0, LTX_SW_LS1, 0, 0, 0, 0, 0 };
    sticks(4000, 2000, 2000, 2000);
    step(50);
    CHECK(C->ch_pct_x10[10] == 1000 && C->ch_pct_x10[11] == 1000 && C->ch_pct_x10[12] == 1000,
          "CH11 %d CH12 %d CH13 %d", C->ch_pct_x10[10], C->ch_pct_x10[11], C->ch_pct_x10[12]);
    /* inactive MUL/REP with slow */
    g_id = "M3";
    clean(m);
    m->mixes[0] = (ltx_mix_t){ 0, LTX_SRC_AIL, 100, 0, 0, 0, 0, LTX_MLTPX_ADD, 0, 0, 0, 0 };
    m->mixes[1] = (ltx_mix_t){ 0, LTX_SRC_MAX, 50, 0, 0, 0, LTX_SW_SD_HIGH, LTX_MLTPX_MUL, 5, 5, 0, 0 };
    step(1500);
    CHECK(C->ch_pct_x10[0] == 1000, "inactive MUL: %d", C->ch_pct_x10[0]);
    m->mixes[1].mltpx = LTX_MLTPX_REP;
    step(1500);
    CHECK(C->ch_pct_x10[0] == 1000, "inactive REP: %d", C->ch_pct_x10[0]);
    ltx_virt_set_switch_pos(3, 1);
    step(1500);
    CHECK(C->ch_pct_x10[0] == 500, "active REP 50%%: %d", C->ch_pct_x10[0]);
    ltx_virt_set_switch_pos(3, 0);
    step(100);
    /* trim follows source; ladder follows stick mode */
    g_id = "M4";
    clean(m);
    m->inputs[0] = (ltx_input_t){ 0, LTX_SRC_THR, 100, 0, 0, 0, 0, 1 };
    m->mixes[0] = (ltx_mix_t){ 0, LTX_SRC_IN1, 100, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
    sticks(2000, 2000, 2000, 2000);
    m->trims[0] = 200;
    m->trims[2] = 0;
    step(50);
    CHECK(C->ch_pct_x10[0] == 0, "ail trim leaked into THR input: %d", C->ch_pct_x10[0]);
    m->trims[2] = 100;
    step(50);
    CHECK(C->ch_pct_x10[0] == 100, "thr trim not applied: %d", C->ch_pct_x10[0]);
    memset(m->trims, 0, sizeof m->trims);
    m->stick_mode = 1; /* mode 1: left vertical = Ele */
    ltx_virt_set_trim_key(0, 1);
    step(250);
    ltx_virt_set_trim_key(0, 0);
    step(50);
    CHECK(m->trims[1] > 0 && m->trims[2] == 0, "mode1 ladder A up: ele %d thr %d", m->trims[1], m->trims[2]);
    m->stick_mode = 2;
    memset(m->trims, 0, sizeof m->trims);
    /* both ladders at once */
    g_id = "L2";
    ltx_virt_set_trim_key(0, 1);
    ltx_virt_set_trim_key(1, 2);
    step(1000);
    ltx_virt_set_trim_key(0, 0);
    ltx_virt_set_trim_key(1, 0);
    step(50);
    CHECK(m->trims[2] > 0 && m->trims[0] > 0, "both ladders thr %d ail %d", m->trims[2], m->trims[0]);
    memset(m->trims, 0, sizeof m->trims);
    /* EdgeTX expo */
    g_id = "M5";
    clean(m);
    m->mixes[0] = (ltx_mix_t){ 0, LTX_SRC_AIL, 100, 0, -100, 0, 0, 0, 0, 0, 0, 0 };
    int prev = -2000, nm = 0, at1000 = -1;
    for (int x = 0; x <= 2000; x += 2) {
        sticks((uint16_t)(2000 + x), 2000, 2000, 2000);
        step(10);
        int y = C->ch_pct_x10[0];
        if (y < prev) nm++;
        prev = y;
        if (y >= 1000 && at1000 < 0) at1000 = x / 2;
    }
    CHECK(nm == 0 && at1000 == 1000, "expo -100: non-mono %d, reaches 100%% at %d", nm, at1000);
    sticks(3000, 2000, 2000, 2000);
    step(10);
    CHECK(C->ch_pct_x10[0] == 875, "expo -100 y(500)=%d (EdgeTX 875)", C->ch_pct_x10[0]);
    m->mixes[0].expo = 100;
    step(10);
    CHECK(C->ch_pct_x10[0] == 125, "expo +100 y(500)=%d", C->ch_pct_x10[0]);
    /* output stage */
    g_id = "L5";
    clean(m);
    m->mixes[0] = (ltx_mix_t){ 0, LTX_SRC_AIL, 100, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
    sticks(4000, 2000, 2000, 2000);
    step(10);
    uint16_t pu = C->ch_pwm_us[0], pc = C->ch_crsf[0];
    sticks(0, 2000, 2000, 2000);
    step(10);
    uint16_t nu = C->ch_pwm_us[0], nc = C->ch_crsf[0];
    CHECK(pu == 2012 && nu == 988 && pc == 1811 && nc == 173 && pc + nc == 1984, "ends %u/%u us, %u/%u crsf", nu, pu,
          nc, pc);
    g_id = "L4";
    m->mixes[0].weight = 125;
    m->outputs[0].min_pct = -125;
    m->outputs[0].max_pct = 125;
    sticks(4000, 2000, 2000, 2000);
    step(10);
    CHECK(C->ch_pct_x10[0] == 1250 && C->ch_pwm_us[0] == 2140 && C->ch_crsf[0] == LTX_CRSF_CH_MAX, "125%%: %d %u %u",
          C->ch_pct_x10[0], C->ch_pwm_us[0], C->ch_crsf[0]);
    sticks(0, 2000, 2000, 2000);
    step(10);
    CHECK(C->ch_pct_x10[0] == -1250 && C->ch_crsf[0] == LTX_CRSF_CH_MIN && LTX_CRSF_CH_MIN + LTX_CRSF_CH_MAX == 2 * 992,
          "-125%% crsf %u: range not symmetric around 992", C->ch_crsf[0]);
    sticks(4000, 2000, 2000, 2000);
    step(10);
    CHECK(VH->hid_ch_us[0] == 2012, "HID not clamped to logical range: %u", VH->hid_ch_us[0]);
    g_id = "L6";
    m->mixes[0].weight = 100;
    m->outputs[0] = (ltx_output_t){ 200, -100, 100, 0, 0 };
    sticks(3000, 2000, 2000, 2000);
    step(10);
    int nrm = C->ch_pct_x10[0];
    m->outputs[0].inverted = 1;
    step(10);
    CHECK(nrm == 700 && C->ch_pct_x10[0] == -700, "reverse not mirrored: %d / %d", nrm, C->ch_pct_x10[0]);
    m->outputs[0] = (ltx_output_t){ 0, -50, 50, 0, 0 };
    sticks(4000, 2000, 2000, 2000);
    step(10);
    CHECK(C->ch_pct_x10[0] == 500, "limit 50%% scales end point: %d", C->ch_pct_x10[0]);
    /* dt=0 gives no slew movement; SF SET_RF_CTRL */
    g_id = "L8";
    clean(m);
    m->mixes[0] = (ltx_mix_t){ 0, LTX_SRC_AIL, 100, 0, 0, 0, 0, 0, 10, 10, 0, 0 };
    sticks(2000, 2000, 2000, 2000);
    step(2000);
    sticks(4000, 2000, 2000, 2000);
    int16_t s0 = C->mix_slow_state[0];
    VH->sim_time_ms += 0;
    ltx_core_tick(C, 0);
    CHECK(C->mix_slow_state[0] == s0, "dt=0 jumped %d -> %d", s0, C->mix_slow_state[0]);
    int ticks = 0;
    while (C->ch_pct_x10[0] < 1000 && ticks < 300) {
        step(10);
        ticks++;
    }
    CHECK(ticks >= 48 && ticks <= 52, "slow_up 1.0s full range: 0->100%% in %d ms (expect 500)", ticks * 10);
    m->switch_cfg[3] = LTX_SW_CFG_MOMENTARY;
    m->special_fn[0] = (ltx_special_fn_t){ LTX_SW_SD_HIGH, LTX_SF_SET_RF_CTRL, 0, 0 };
    ltx_virt_set_switch_pos(3, 1);
    step(50);
    CHECK(!C->int_rf_active && !VH->int_rf_powered, "SF RF off");
    ltx_virt_set_switch_pos(3, 0);
    step(50);
    CHECK(C->int_rf_active && VH->int_rf_powered, "SF release restores model RF");
    ltx_virt_set_switch_pos(3, 0);
    m->special_fn[0].func = LTX_SF_NONE;
    /* SF RUN_ACTION: runs button actions on rising edge, ignores LTX_SW_ALWAYS, does not fire on model change */
    m->special_fn[0] = (ltx_special_fn_t){ LTX_SW_ALWAYS, LTX_SF_RUN_ACTION, LTX_BTN_ACT_TOGGLE_RF, 0 };
    step(50);
    CHECK(C->int_rf_active && C->store.global.rf_off == 0, "SF RUN_ACTION fired on Always");
    m->special_fn[0] = (ltx_special_fn_t){ LTX_SW_SD_HIGH, LTX_SF_RUN_ACTION, LTX_BTN_ACT_TOGGLE_RF, 0 };
    ltx_virt_set_switch_pos(3, 1);
    step(50);
    CHECK(!C->int_rf_active && C->store.global.rf_off == 1, "SF RUN_ACTION TOGGLE_RF off failed");
    ltx_virt_set_switch_pos(3, 0);
    step(50);
    ltx_virt_set_switch_pos(3, 1);
    step(50);
    CHECK(C->int_rf_active && C->store.global.rf_off == 0, "SF RUN_ACTION TOGGLE_RF back on failed");
    /* Validation accepts valid action IDs and rejects out-of-range */
    CHECK(ltx_model_is_valid(m), "SF RUN_ACTION valid rejected");
    m->special_fn[0].param1 = LTX_BTN_ACT_COUNT;
    CHECK(!ltx_model_is_valid(m), "SF RUN_ACTION out-of-range accepted");
    /* Switch already on during model select must not fire RUN_ACTION */
    m->special_fn[0] = (ltx_special_fn_t){ LTX_SW_SD_HIGH, LTX_SF_RUN_ACTION, LTX_BTN_ACT_TOGGLE_RF, 0 };
    ltx_core_select_model(C, 0);
    step(100);
    CHECK(C->int_rf_active && C->store.global.rf_off == 0, "SF RUN_ACTION fired while switch already on at model load");
    ltx_virt_set_switch_pos(3, 0);
    step(50);
    m->special_fn[0].func = LTX_SF_NONE;
    /* failsafe during calibration */
    g_id = "L3";
    clean(m);
    m->mixes[2] = (ltx_mix_t){ 2, LTX_SRC_THR, 100, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
    m->outputs[2].failsafe_pct = -100;
    sticks(2000, 2000, 4000, 2000);
    step(50);
    ltx_core_calibration(C, 0);
    step(50);
    CHECK(C->ch_pwm_us[2] == 988 && C->ch_pwm_us[0] == 1500, "cal output CH3 %u CH1 %u", C->ch_pwm_us[2],
          C->ch_pwm_us[0]);
    ltx_core_calibration(C, 3);
    step(50);
    CHECK(C->ch_pwm_us[2] == 2012, "after cancel CH3 %u", C->ch_pwm_us[2]);
}

/* Switches */
static void t_switches(void)
{
    world(true);
    power_on(false);
    ltx_model_t *m = AM();
    g_id = "L1";
    m->switch_cfg[0] = LTX_SW_CFG_3POS;
    ltx_virt_set_switch_pos(0, 1);
    step(50);
    uint16_t a1 = C->ch_pwm_us[5];
    ltx_virt_set_switch_pos(0, 0);
    step(50);
    CHECK(a1 == 2012 && C->ch_pwm_us[5] == 988, "SA 3POS %u/%u", a1, C->ch_pwm_us[5]);
    m->switch_cfg[1] = LTX_SW_CFG_MOMENTARY;
    ltx_virt_set_switch_pos(1, 1);
    step(50);
    uint16_t bm = C->ch_pwm_us[6];
    ltx_virt_set_switch_pos(1, 2);
    step(50);
    CHECK(bm == 1500 && C->ch_pwm_us[6] == 2012, "SB MOMENTARY mid %u high %u", bm, C->ch_pwm_us[6]);
    m->switch_cfg[0] = 9;
    ltx_virt_set_switch_pos(0, 1);
    step(50);
    CHECK(C->sw_state[0] == 1 && C->ch_pwm_us[5] == 2012, "cfg 9 dead");
    ltx_virt_set_switch_pos(0, 0);
    step(50);
    g_id = "L7";
    m->switch_cfg[1] = LTX_SW_CFG_3POS;
    ltx_virt_set_switch_pos(1, 1);
    step(50);
    uint8_t hm = VH->hid_buttons;
    ltx_virt_set_switch_pos(1, 2);
    step(50);
    uint8_t hh = VH->hid_buttons;
    CHECK(hm != hh && (hm & LTX_HID_BTN_SB_MID) && (hh & LTX_HID_BTN_SB_HIGH), "HID SB mid 0x%02X high 0x%02X", hm, hh);
}

/* Debounce and button semantics */
static int n_next_model(uint8_t before)
{
    return (C->store.global.active_model_idx + 10 - before) % 10;
}
static void t_buttons(void)
{
    world(true);
    power_on(false);
    step(300);
    g_id = "M7";
    C->store.global.buttons.m_short_click = LTX_BTN_ACT_TOGGLE_BTN_CH;
    C->store.global.buttons.m_double_click = LTX_BTN_ACT_NEXT_MODEL;
    uint8_t mi = C->store.global.active_model_idx;
    /* one press with 5 ms contact bounce at both edges (1 ms ticks) */
    for (int k = 0; k < 5; k++) {
        ltx_virt_set_m_button(k % 2 == 0);
        ltx_virt_step_ms(C, 1, 1);
    }
    ltx_virt_set_m_button(true);
    ltx_virt_step_ms(C, 100, 1);
    for (int k = 0; k < 5; k++) {
        ltx_virt_set_m_button(k % 2 == 1);
        ltx_virt_step_ms(C, 1, 1);
    }
    ltx_virt_set_m_button(false);
    ltx_virt_step_ms(C, LTX_BTN_DOUBLE_CLICK_MS + 100, 1); /* single fires after the window */
    CHECK(n_next_model(mi) == 0 && C->btn_m_toggle_state == 1, "bounced single click -> double? model +%d toggle %u",
          n_next_model(mi), C->btn_m_toggle_state);
    /* switch bounce: SA click-toggle must flip once (SE latches physically, it never toggles) */
    AM()->switch_cfg[0] = LTX_SW_CFG_TOGGLE_CLICK;
    uint8_t se = C->sw_state[0];
    for (int k = 0; k < 6; k++) {
        ltx_virt_set_switch_pos(0, (uint8_t)(k % 2 == 0));
        ltx_virt_step_ms(C, 1, 1);
    }
    ltx_virt_set_switch_pos(0, 1);
    ltx_virt_step_ms(C, 100, 1);
    ltx_virt_set_switch_pos(0, 0);
    ltx_virt_step_ms(C, 100, 1);
    CHECK(C->sw_state[0] == !se, "SA bounce toggled %u -> %u", se, C->sw_state[0]);
    g_id = "L14";
    /* double click: only the double action */
    C->btn_m_toggle_state = 0;
    mi = C->store.global.active_model_idx;
    ltx_virt_set_m_button(true);
    step(80);
    ltx_virt_set_m_button(false);
    step(100);
    ltx_virt_set_m_button(true);
    step(80);
    ltx_virt_set_m_button(false);
    step(700);
    CHECK(n_next_model(mi) == 1 && C->btn_m_toggle_state == 0, "double click: model +%d, single ran=%u",
          n_next_model(mi), C->btn_m_toggle_state);
    /* simultaneous M+Power press/release: exactly one combo, no singles */
    C->store.global.buttons.combo_m_plus_pwr = LTX_BTN_ACT_NEXT_MODEL;
    C->store.global.buttons.pwr_short_click = LTX_BTN_ACT_TOGGLE_BTN_CH;
    C->btn_m_toggle_state = 0;
    mi = C->store.global.active_model_idx;
    ltx_virt_set_m_button(true);
    ltx_virt_set_power_button(true);
    step(150);
    ltx_virt_set_m_button(false);
    ltx_virt_set_power_button(false);
    step(700);
    CHECK(n_next_model(mi) == 1 && C->btn_m_toggle_state == 0 && C->power_state == LTX_PWR_RUNNING,
          "combo: model +%d toggles %u", n_next_model(mi), C->btn_m_toggle_state);
    /* Verify factory button, power hold, LED mode, and SA/SD switch defaults */
    world(true);
    {
        const ltx_button_cfg_t *bt = &C->store.global.buttons;
        CHECK(bt->m_short_click == LTX_BTN_ACT_ELRS_FINDER && bt->m_double_click == LTX_BTN_ACT_NONE &&
                  bt->m_long_hold == LTX_BTN_ACT_ELRS_BIND && bt->m_hold_ms == 2000U &&
                  bt->pwr_short_click == LTX_BTN_ACT_NONE && bt->pwr_double_click == LTX_BTN_ACT_MUTE_BUZZER &&
                  bt->combo_m_plus_pwr == LTX_BTN_ACT_TOGGLE_RF && bt->power_hold_ms == 1500U &&
                  C->store.global.led_mode == LTX_LED_MODE_BATTERY && AM()->switch_cfg[0] == LTX_SW_CFG_TOGGLE_CLICK &&
                  AM()->switch_cfg[3] == LTX_SW_CFG_TOGGLE_CLICK,
              "default buttons / LED / SA+SD mismatch");
    }
    /* SA held during boot does not toggle; M released before 3 s -> HID */
    world(true);
    AM()->switch_cfg[0] = LTX_SW_CFG_TOGGLE_CLICK;
    uint8_t se0 = C->sw_state[0];
    ltx_virt_set_switch_pos(0, 1);
    ltx_virt_set_m_button(true);
    ltx_virt_set_power_button(true);
    step(1000);
    ltx_virt_set_m_button(false);
    step(2100);
    ltx_virt_set_power_button(false);
    step(100);
    CHECK(C->power_state == LTX_PWR_RUNNING && C->usb_mode == LTX_USB_MODE_HID, "usb mode %d", C->usb_mode);
    CHECK(C->sw_state[0] == se0, "SA held at boot toggled");
    ltx_virt_set_switch_pos(0, 0);
    step(100);
    ltx_virt_set_switch_pos(0, 1);
    step(100);
    CHECK(C->sw_state[0] != se0, "SA fresh press after boot ignored");
    ltx_virt_set_switch_pos(0, 0);
    step(100);
}

/* Chunks, range checks, order */
static uint16_t mk_entry(uint8_t *f, uint8_t fid, uint8_t rem, const uint8_t *d, uint16_t n)
{
    unsigned i = 0;
    f[i++] = 0xEA;
    f[i++] = 0;
    f[i++] = 0x2B;
    f[i++] = 0xEA;
    f[i++] = 0xEE;
    f[i++] = fid;
    f[i++] = rem;
    memcpy(&f[i], d, n);
    i += n;
    i++;
    return crsf_fin(f, i);
}
static void t_m6(void)
{
    g_id = "M6";
    world(true);
    power_on(false);
    step(500);
    pass_virtual_rx = 0;
    ltx_elrs_start_discovery(C, 0xEE);
    uint8_t di[64];
    unsigned i = 0;
    di[i++] = 0xEA;
    di[i++] = 0;
    di[i++] = 0x29;
    di[i++] = 0xEA;
    di[i++] = 0xEE;
    memcpy(&di[i], "M", 2);
    i += 2;
    memset(&di[i], 0, 12);
    i += 12;
    di[i++] = 3;
    di[i++] = 1;
    i++;
    crsf_fin(di, i);
    inject(di, (uint16_t)i);
    step(10);
    /* field 1 "Packet Rate" in two chunks; first chunk ends inside the option string */
    uint8_t body[80];
    uint16_t bl = 0;
    body[bl++] = 0;
    body[bl++] = CRSF_PARAM_SELECTION;
    memcpy(&body[bl], "Packet Rate", 12);
    bl += 12;
    memcpy(&body[bl], "50Hz;100Hz;150Hz;250Hz;333Hz", 29);
    bl += 29;
    body[bl++] = 2;
    body[bl++] = 0;
    body[bl++] = 5;
    body[bl++] = 3;
    body[bl++] = 0;
    uint8_t f[128];
    uint16_t n = mk_entry(f, 1, 1, body, 20);
    inject(f, n);
    step(10);
    CHECK(C->elrs_lua.loaded_fields == 0, "chunk 0 treated as complete");
    CHECK(C->elrs_rd_chunk == 1, "chunk 1 not requested");
    n = mk_entry(f, 1, 1, body, 20);
    inject(f, n);
    step(10); /* duplicate chunk 0 ignored */
    n = mk_entry(f, 1, 0, body + 20, (uint16_t)(bl - 20));
    inject(f, n);
    step(10);
    CHECK(C->elrs_lua.loaded_fields == 1 && C->elrs_lua.fields[0].value == 2 &&
              strcmp(C->elrs_lua.fields[0].options, "50Hz;100Hz;150Hz;250Hz;333Hz") == 0,
          "reassembled: loaded %u val %u opts '%s'", C->elrs_lua.loaded_fields, C->elrs_lua.fields[0].value,
          C->elrs_lua.fields[0].options);
    /* out-of-order field 3 arrives instead of 2: must not end discovery */
    uint8_t b3[40];
    uint16_t l3 = 0;
    b3[l3++] = 0;
    b3[l3++] = CRSF_PARAM_INFO;
    memcpy(&b3[l3], "Info", 5);
    l3 += 5;
    memcpy(&b3[l3], "x", 2);
    l3 += 2;
    n = mk_entry(f, 3, 0, b3, l3);
    inject(f, n);
    step(10);
    CHECK(C->elrs_lua.scan_state == LTX_ELRS_SCAN_READ && C->elrs_lua.loaded_fields == 1,
          "out-of-order ended scan: state %u loaded %u", C->elrs_lua.scan_state, C->elrs_lua.loaded_fields);
}

/* Low battery */
static void t_m8(void)
{
    g_id = "M8";
    world(true);
    power_on(false);
    step(500);
    CHECK(C->vbat_mv > 7800 && C->vbat_mv < 7950, "80%% -> %u mV", C->vbat_mv);
    C->store.global.vbat_scale_mv = 1100;
    step(300);
    CHECK(C->vbat_mv > 8600 && C->vbat_mv < 8740, "scale 1.1 -> %u mV", C->vbat_mv);
    C->store.global.vbat_scale_mv = 1000;
    ltx_virt_set_battery_percent(10);
    step(3000);
    CHECK(C->lowbat_active && C->vbat_mv < C->store.global.buzzer.low_vbat_mv, "alarm not active (%u mV)", C->vbat_mv);
    int beeps = 0;
    uint16_t lastf = 0;
    for (int t = 0; t < 1000; t++) {
        step(10);
        if (VH->buzzer_on && VH->buzzer_freq_hz == 2700 && lastf != 2700) beeps++;
        lastf = VH->buzzer_on ? VH->buzzer_freq_hz : 0;
    }
    CHECK(beeps >= 3 && beeps <= 6, "low-battery beeps in 10 s: %d", beeps);
    /* low battery never shuts the TX down, and the beeps keep going */
    n_save = 0;
    step(195000);
    CHECK(C->power_state == LTX_PWR_RUNNING && latch() && C->lowbat_active,
          "low-battery shut down TX after 200+ s (state %d latch %d lowbat %d)", C->power_state, (int)latch(),
          (int)C->lowbat_active);
    int post_beeps = 0;
    lastf = VH->buzzer_on ? VH->buzzer_freq_hz : 0;
    for (int t = 0; t < 1000; t++) {
        step(10);
        if (VH->buzzer_on && VH->buzzer_freq_hz == 2700 && lastf != 2700) post_beeps++;
        lastf = VH->buzzer_on ? VH->buzzer_freq_hz : 0;
    }
    CHECK(post_beeps >= 3 && post_beeps <= 6, "low-battery beeps after 200+ s: %d", post_beeps);
    /* recovery above low_vbat_mv + LTX_LOWBAT_HYST_MV clears it */
    ltx_virt_set_battery_percent(80);
    step(2000);
    CHECK((uint32_t)C->vbat_mv >= (uint32_t)C->store.global.buzzer.low_vbat_mv + LTX_LOWBAT_HYST_MV &&
              !C->lowbat_active,
          "lowbat did not clear on recovery (%u mV, active %d)", C->vbat_mv, (int)C->lowbat_active);
    /* fast +/-40 mV ripple on VBAT (RF bursts / USB charger) must not jitter vbat_mv or vbat_pct */
    step(5000);
    uint16_t base_adc = VH->adc_raw[LTX_ADC_VBAT];
    uint16_t stable_mv = C->vbat_mv;
    uint8_t stable_pct = C->vbat_pct;
    int vbat_jumps = 0;
    for (int t = 0; t < 200; t++) {
        VH->adc_raw[LTX_ADC_VBAT] = (t & 1) ? (uint16_t)(base_adc + 8U) : (uint16_t)(base_adc - 8U);
        step(10);
        if (C->vbat_mv != stable_mv || C->vbat_pct != stable_pct) vbat_jumps++;
    }
    VH->adc_raw[LTX_ADC_VBAT] = base_adc;
    CHECK(vbat_jumps == 0, "VBAT jittered %d times under +/-40 mV ripple (%u mV %u%% vs %u mV %u%%)", vbat_jumps,
          C->vbat_mv, C->vbat_pct, stable_mv, stable_pct);
    /* two single-tick dips with 3 s in the dead-band between them must not trigger */
    world(true);
    power_on(false);
    step(200);
    C->store.global.adc_filter.window_size = 0;
    uint16_t thr = C->store.global.buzzer.low_vbat_mv;
    VH->adc_raw[LTX_ADC_VBAT] = 1300; /* 6691 mV (< 6800 mV) */
    step(10);
    CHECK(C->vbat_mv < thr && !C->lowbat_active, "initial single-tick dip triggered lowbat (%u mV)", C->vbat_mv);
    VH->adc_raw[LTX_ADC_VBAT] = 1331; /* 6850 mV, inside the dead-band */
    step(3000);
    CHECK(C->vbat_mv >= thr && (uint32_t)C->vbat_mv < (uint32_t)thr + LTX_LOWBAT_HYST_MV && !C->lowbat_active,
          "dead-band hold (%u mV, active %d)", C->vbat_mv, (int)C->lowbat_active);
    VH->adc_raw[LTX_ADC_VBAT] = 1300; /* second single-tick dip < thr */
    step(10);
    CHECK(C->vbat_mv < thr && !C->lowbat_active,
          "dead-band timer not reset: single-tick dip triggered lowbat immediately (%u mV)", C->vbat_mv);
    /* charging suppresses */
    world(true);
    power_on(false);
    ltx_virt_set_charger_plugged(true);
    ltx_virt_set_battery_percent(10);
    step(250000);
    CHECK(C->power_state == LTX_PWR_RUNNING && !C->lowbat_active, "alarm while charging");
    ltx_virt_set_charger_plugged(false);
    ltx_virt_set_battery_percent(80);
}

/* Short frames */
static void t_l9(void)
{
    g_id = "L9";
    world(true);
    power_on(false);
    step(300);
    rf_mute = 1;
    uint8_t ls[13] = { 0xEA, 11, 0x14, 50, 50, 33, 9, 0, 3, 3, 50, 33, 9 };
    crsf_fin(ls, 13); /* 9-byte payload */
    uint8_t lq = C->telem.uplink_lq;
    ltx_crsf_parse_frame(C, ls, 13);
    CHECK(C->telem.uplink_lq == lq, "short 0x14 accepted");
    uint8_t bt[11] = { 0xEA, 9, 0x08, 0, 84, 0, 0, 0, 0, 77 };
    crsf_fin(bt, 11); /* 7-byte payload */
    ltx_crsf_parse_frame(C, bt, 11);
    CHECK(C->telem.rx_vbat_mv == 0, "short 0x08 accepted");
    uint8_t ok[12] = { 0xEA, 10, 0x08, 0, 84, 0, 0, 0, 0, 0, 77 };
    crsf_fin(ok, 12);
    ltx_crsf_parse_frame(C, ok, 12);
    CHECK(C->telem.rx_vbat_mv == 8400 && C->telem.rx_batt_pct == 77, "valid 0x08: %u mV %u%%", C->telem.rx_vbat_mv,
          C->telem.rx_batt_pct);
}

/* Flash only when changed */
static void t_l11(void)
{
    g_id = "L11";
    world(true);
    AM()->switch_cfg[0] = LTX_SW_CFG_TOGGLE_CLICK;
    power_on(false);
    step(300);
    ltx_virt_set_power_button(true);
    step(3200);
    ltx_virt_set_power_button(false);
    step(100); /* persist the SA toggle config */
    power_on(false);
    step(300);
    n_save = 0;
    ltx_virt_set_power_button(true);
    step(3200);
    ltx_virt_set_power_button(false);
    step(100);
    CHECK(C->power_state == LTX_PWR_OFF && n_save == 0, "unchanged power-off wrote flash %d", n_save);
    power_on(false);
    ltx_virt_set_switch_pos(0, 1);
    step(100);
    ltx_virt_set_switch_pos(0, 0);
    step(100);
    ltx_virt_set_switch_pos(0, 1);
    step(100);
    ltx_virt_set_switch_pos(0, 0);
    step(100); /* toggled back */
    n_save = 0;
    ltx_virt_set_power_button(true);
    step(3200);
    ltx_virt_set_power_button(false);
    step(100);
    CHECK(n_save == 0, "toggle+untoggle wrote flash %d", n_save);
    power_on(false);
    ltx_virt_set_switch_pos(0, 1);
    step(100);
    ltx_virt_set_switch_pos(0, 0);
    step(100);
    n_save = 0;
    ltx_virt_set_power_button(true);
    step(3200);
    ltx_virt_set_power_button(false);
    step(100);
    CHECK(n_save == 1, "changed power-off writes %d", n_save);
}

/* ELRS is global: a model change leaves the module alone, unless a Set RF function had overridden it */
static void t_l12(void)
{
    g_id = "L12";
    world(true);
    power_on(false);
    step(500);
    CHECK(C->elrs_lua.scan_state == LTX_ELRS_SCAN_READY, "discovery %u", C->elrs_lua.scan_state);
    n_set_power_on = 0;
    n_set_power_off = 0;
    ltx_core_select_model(C, 5);
    CHECK(C->int_rf_active && VH->int_rf_powered && n_set_power_off == 0, "RF touched by model change (off=%d)",
          n_set_power_off);
    CHECK(C->elrs_lua.scan_state == LTX_ELRS_SCAN_READY, "rediscovery on model change (state %u)",
          C->elrs_lua.scan_state);
    ltx_set_rf(C, false); /* as a Set RF Off function would */
    C->sf_rf_override = true;
    ltx_core_select_model(C, 4);
    CHECK(C->int_rf_active && !C->sf_rf_override, "override not cleared on model change");
}

/* Reboot + MSP backlog drain */
static void t_misc(void)
{
    g_id = "REBOOT";
    world(true);
    power_on(true);
    step(300);
    AM()->trims[0] = 40;
    n_save = 0;
    uint32_t r0 = VH->reset_count;
    ltx_core_reboot(C);
    CHECK(VH->reset_count == r0 + 1 && !VH->dfu_entered && n_save == 1, "reboot: resets +%u dfu %d saves %d",
          VH->reset_count - r0, VH->dfu_entered, n_save);
    g_id = "MSPDRAIN";
    world(true);
    power_on(true);
    step(200);
    /* a request already sitting in msp_rx_buf is answered on the next tick, with no new VCP bytes */
    uint16_t n = ltx_msp2_build_frame('<', MSP_API_VERSION, NULL, 0, C->msp_rx_buf);
    C->msp_rx_len = n;
    VH->vcp_rx_len = 0;
    VH->vcp_tx_len = 0;
    step(10);
    CHECK(VH->vcp_tx_len == 12 && VH->vcp_tx_buf[2] == '>' && C->msp_rx_len == 0,
          "buffered frame not drained: tx %u rx_len %u", VH->vcp_tx_len, C->msp_rx_len);
}

/* Off-state charging LEDs */
static void t_chg_leds(void)
{
    g_id = "CHG_LEDS";
    world(true);
    ltx_virt_set_battery_percent(50);
    ltx_virt_set_charger_plugged(false);
    step(50);
    int off_lit = 0;
    for (int i = 0; i < 6; i++)
        if (C->leds[i] != 0) off_lit++;
    CHECK(C->power_state == LTX_PWR_OFF && !C->charging && off_lit == 0, "OFF !charging LEDs lit=%d (state %d chg %d)",
          off_lit, C->power_state, (int)C->charging);

    ltx_virt_set_charger_plugged(true);
    step(50);
    CHECK(C->power_state == LTX_PWR_OFF && C->charging, "charger not detected while OFF");
    /* charged LEDs stay on, the rest fill to 4 and drop back (step LTX_CHG_ANIM_STEP_MS):
     * 50 %: 3, 4, 2, 3, 4, 2 */
    int seq[6];
    bool trim_lit = false;
    step(LTX_CHG_ANIM_STEP_MS / 2U); /* sample mid-step */
    for (int t = 0; t < 6; t++) {
        seq[t] = 0;
        for (int l = 0; l < 4; l++) seq[t] += C->leds[l] ? 1 : 0;
        if (C->leds[4] != 0 || C->leds[5] != 0) trim_lit = true;
        step(LTX_CHG_ANIM_STEP_MS);
    }
    CHECK(seq[0] == 3 && seq[1] == 4 && seq[2] == 2 && seq[3] == 3 && seq[4] == 4 && seq[5] == 2,
          "50%% sweep %d %d %d %d %d %d (want 3 4 2 3 4 2)", seq[0], seq[1], seq[2], seq[3], seq[4], seq[5]);
    /* 80 %: 3 on, LED 4 blinks */
    ltx_virt_set_charger_plugged(false);
    step(50);
    ltx_virt_set_battery_percent(80);
    step(4000);
    ltx_virt_set_charger_plugged(true);
    step(LTX_CHG_ANIM_STEP_MS / 2U);
    for (int t = 0; t < 4; t++) {
        seq[t] = 0;
        for (int l = 0; l < 4; l++) seq[t] += C->leds[l] ? 1 : 0;
        step(LTX_CHG_ANIM_STEP_MS);
    }
    CHECK(seq[0] == 4 && seq[1] == 3 && seq[2] == 4 && seq[3] == 3 && C->leds[0] && C->leds[1] && C->leds[2],
          "80%% sweep %d %d %d %d (want 4 3 4 3)", seq[0], seq[1], seq[2], seq[3]);
    /* full: all 4 steady */
    ltx_virt_set_battery_percent(100);
    step(6000);
    CHECK(C->leds[0] && C->leds[1] && C->leds[2] && C->leds[3], "full: not all 4 on");
    ltx_virt_set_battery_percent(50);
    step(4000);
    CHECK(!trim_lit, "trim LEDs lit while OFF+charging");

    ltx_virt_set_charger_plugged(false);
    step(50);
    CHECK(!C->charging && C->leds[0] && C->leds[1] && C->leds[2] && C->leds[3] && !C->leds[4] && !C->leds[5],
          "charge-done while OFF on USB should hold 4 bar LEDs only (%u%u%u%u %u%u)", C->leds[0], C->leds[1],
          C->leds[2], C->leds[3], C->leds[4], C->leds[5]);

    /* Already full at boot on USB (no CHG_DET pulse, Power released) holds 4 bar LEDs after hold delay */
    world(true);
    ltx_virt_set_charger_plugged(false);
    step(LTX_CHG_FULL_HOLD_MS + 20U);
    CHECK(C->power_state == LTX_PWR_OFF && !C->charging && C->leds[0] && C->leds[1] && C->leds[2] && C->leds[3] &&
              !C->leds[4] && !C->leds[5],
          "already-full on USB should hold 4 bar LEDs only (%u%u%u%u %u%u)", C->leds[0], C->leds[1], C->leds[2],
          C->leds[3], C->leds[4], C->leds[5]);

    /* Normal power-off keeps all LEDs off while Power is held and right after release */
    power_on(true);
    ltx_virt_set_power_button(true);
    step(1600);
    int shut_lit = 0;
    for (int i = 0; i < 6; i++)
        if (C->leds[i] != 0) shut_lit++;
    CHECK(C->power_state == LTX_PWR_OFF && shut_lit == 0, "LEDs lit while holding Power after shutdown (%d)", shut_lit);
    ltx_virt_set_power_button(false);
    step(50);
    shut_lit = 0;
    for (int i = 0; i < 6; i++)
        if (C->leds[i] != 0) shut_lit++;
    CHECK(C->power_state == LTX_PWR_OFF && shut_lit == 0, "LEDs flashed immediately after Power release (%d)",
          shut_lit);
    ltx_virt_set_battery_percent(80);
}

/* SET_MODEL no RF power glitch */
static void t_set_model_rf(void)
{
    g_id = "SETMODEL_RF";
    world(true);
    power_on(true);
    step(500);
    CHECK(C->int_rf_active && VH->int_rf_powered, "int RF not active initially");

    ltx_model_t m = *AM();
    strncpy(m.name, "RENAMED QUAD", sizeof(m.name) - 1);
    m.name[sizeof(m.name) - 1] = '\0';
    m.mixes[0].weight = 90;

    uint8_t frame[sizeof(ltx_model_t) + 16];
    uint8_t resp[64];
    n_set_power_on = 0;
    n_set_power_off = 0;
    uint16_t flen = ltx_msp2_build_frame('<', MSP2_LTX_SET_MODEL, (const uint8_t *)&m, (uint16_t)sizeof(m), frame);
    uint16_t rlen = ltx_msp_process_bytes(C, frame, flen, resp, (uint16_t)sizeof(resp));
    CHECK(rlen >= 10 && resp[2] == '>', "SET_MODEL reply invalid (len %u dir 0x%02X)", rlen, rlen >= 3 ? resp[2] : 0U);
    CHECK(strcmp(AM()->name, "RENAMED QUAD") == 0 && AM()->mixes[0].weight == 90, "SET_MODEL did not apply name/mix");
    CHECK(n_set_power_on == 0 && n_set_power_off == 0,
          "SET_MODEL with unchanged RF glitched int_rf_set_power (on=%d off=%d)", n_set_power_on, n_set_power_off);
    CHECK(C->int_rf_active && VH->int_rf_powered, "int RF not still powered");

    /* RF on / off is a global setting */
    ltx_global_t g = C->store.global;
    g.rf_off = 1;
    uint8_t gframe[sizeof(ltx_global_t) + 16];
    n_set_power_on = 0;
    n_set_power_off = 0;
    flen = ltx_msp2_build_frame('<', MSP2_LTX_SET_GLOBAL, (const uint8_t *)&g, (uint16_t)sizeof(g), gframe);
    rlen = ltx_msp_process_bytes(C, gframe, flen, resp, (uint16_t)sizeof(resp));
    CHECK(rlen >= 10 && resp[2] == '>', "SET_GLOBAL RF off reply invalid");
    CHECK(n_set_power_off >= 1 && n_set_power_on == 0 && !C->int_rf_active && !VH->int_rf_powered,
          "SET_GLOBAL RF off: off=%d on=%d active=%d powered=%d", n_set_power_off, n_set_power_on,
          (int)C->int_rf_active, (int)VH->int_rf_powered);
    ltx_core_select_model(C, 2);
    CHECK(!C->int_rf_active && !VH->int_rf_powered, "model change turned RF back on");
    g.rf_off = 0;
    g.active_model_idx = 2;
    flen = ltx_msp2_build_frame('<', MSP2_LTX_SET_GLOBAL, (const uint8_t *)&g, (uint16_t)sizeof(g), gframe);
    rlen = ltx_msp_process_bytes(C, gframe, flen, resp, (uint16_t)sizeof(resp));
    CHECK(rlen >= 10 && resp[2] == '>' && C->int_rf_active && VH->int_rf_powered, "SET_GLOBAL RF on failed");
}

/* M_long_hold calibration no premature commit */
static void t_cal_long_hold(void)
{
    g_id = "CAL_LHOLD";
    world(true);
    power_on(false);
    step(300);
    C->store.global.buttons.m_long_hold = LTX_BTN_ACT_CALIB_START;
    C->store.global.buttons.m_hold_ms = 2000;
    ltx_virt_set_m_button(true);
    step(2200);
    CHECK(C->power_state == LTX_PWR_CALIBRATING, "m_long_hold did not enter calibration (state %d)", C->power_state);
    ltx_virt_set_m_button(false);
    step(200);
    CHECK(C->power_state == LTX_PWR_CALIBRATING && !C->cal_commit_pending && C->cal_center_samples == 0,
          "M release after m_long_hold triggered premature commit (state %d pending %d samples %u)", C->power_state,
          (int)C->cal_commit_pending, C->cal_center_samples);
}

/* !ALWAYS switch condition */
static void t_sw_not_always(void)
{
    g_id = "SW_NOT_ALWAYS";
    world(true);
    power_on(false);
    ltx_model_t *m = AM();
    clean(m);
    m->mixes[0] = (ltx_mix_t){ 0, LTX_SRC_MAX, 100, 0, 0, 0, (uint8_t)(LTX_SW_ALWAYS | LTX_SW_NOT_FLAG), LTX_MLTPX_ADD,
                               0, 0,           0,   0 };
    m->mixes[1] = (ltx_mix_t){ 1, LTX_SRC_MAX, 100, 0, 0, 0, LTX_SW_ALWAYS, LTX_MLTPX_ADD, 0, 0, 0, 0 };
    step(50);
    CHECK(C->ch_pct_x10[0] == 0, "!ALWAYS (0x80) mix activated: CH1=%d", C->ch_pct_x10[0]);
    CHECK(C->ch_pct_x10[1] == 1000, "ALWAYS (0x00) mix did not activate: CH2=%d", C->ch_pct_x10[1]);
}

/* Programmable button actions */
static void click_m(void)
{
    ltx_virt_set_m_button(true);
    step(100);
    ltx_virt_set_m_button(false);
    step(50);
}
static void t_btn_actions(void)
{
    g_id = "BTN_ACT";
    world(true);
    power_on(false);
    step(500);
    ltx_button_cfg_t *b = &C->store.global.buttons;
    b->m_double_click = LTX_BTN_ACT_NONE;
    /* LED mode: each click cycles battery -> signal -> model -> battery */
    b->m_short_click = LTX_BTN_ACT_LED_MODE;
    C->store.global.led_mode = LTX_LED_MODE_BATTERY;
    click_m();
    CHECK(C->store.global.led_mode == LTX_LED_MODE_SIGNAL, "led_mode %u after 1 click", C->store.global.led_mode);
    CHECK(C->leds[0] && C->leds[1] && C->leds[2] && C->leds[3], "switch not shown as all 4 LEDs: %u%u%u%u", C->leds[0],
          C->leds[1], C->leds[2], C->leds[3]);
    step(1100);
    CHECK(C->led_mode_show_until_ms == 0, "mode display did not time out");
    click_m();
    step(1100);
    CHECK(C->store.global.led_mode == LTX_LED_MODE_MODEL, "led_mode %u after 2 clicks", C->store.global.led_mode);
    CHECK(ltx_core_select_model(C, 2), "select model 3");
    step(50);
    CHECK(C->leds[0] && C->leds[1] && C->leds[2] && !C->leds[3], "model 3 -> 3 LEDs: %u%u%u%u", C->leds[0], C->leds[1],
          C->leds[2], C->leds[3]);
    CHECK(ltx_core_select_model(C, 6), "select model 7");
    step(50);
    CHECK(C->leds[0] && C->leds[1] && C->leds[2] && C->leds[3], "model 7 -> all 4: %u%u%u%u", C->leds[0], C->leds[1],
          C->leds[2], C->leds[3]);
    click_m();
    CHECK(C->store.global.led_mode == LTX_LED_MODE_BATTERY, "wraps to battery: %u", C->store.global.led_mode);
    /* action ids: 0..LED_MODE valid, anything above rejected */
    ltx_global_t g = C->store.global;
    g.buttons.combo_m_plus_pwr = LTX_BTN_ACT_CALIB_CANCEL;
    CHECK(ltx_global_is_valid(&g), "CALIB_CANCEL action rejected");
    /* Calibration reset from a button: factory calibration, marked unsaved */
    C->store.global.calib[0].min_adc = 900;
    C->ram_state_dirty = false;
    uint32_t bs = VH->buzzer_tone_seq;
    ltx_button_action(C, LTX_BTN_ACT_CALIB_RESET);
    step(50);
    ltx_calib_t fac;
    ltx_calib_defaults(&fac, 0);
    CHECK(C->store.global.calib[0].min_adc == fac.min_adc && C->ram_state_dirty && VH->buzzer_tone_seq == bs + 1,
          "calib reset action: min %u dirty %d beeps %u", C->store.global.calib[0].min_adc, C->ram_state_dirty,
          (unsigned)(VH->buzzer_tone_seq - bs));
    g.buttons.combo_m_plus_pwr = LTX_BTN_ACT_COUNT;
    CHECK(!ltx_global_is_valid(&g), "action id %u accepted", (unsigned)LTX_BTN_ACT_COUNT);
}

/* Trim beep pitch follows the trim like the factory firmware: low trim = low pitch */
static void t_trim_beep(void)
{
    g_id = "TRIM_BEEP";
    world(true);
    power_on(false);
    step(500);
    CHECK(ltx_trim_beep_freq(-300) == 2700 && ltx_trim_beep_freq(0) == 4000 && ltx_trim_beep_freq(300) == 5300,
          "pitch ends %u/%u/%u", ltx_trim_beep_freq(-300), ltx_trim_beep_freq(0), ltx_trim_beep_freq(300));
    ltx_model_t *m = AM();
    memset(m->trims, 0, sizeof m->trims);
    m->stick_mode = 2; /* ladder A up/down = throttle (func 2) */
    uint16_t prev = 0;
    bool rising = true;
    int presses = 0;
    for (int i = 0; i < 5; i++) {
        ltx_virt_set_trim_key(0, 1);
        step(60);
        uint16_t f = C->last_beep_freq;
        if (f != ltx_trim_beep_freq(m->trims[2]) || (prev != 0 && f <= prev)) rising = false;
        prev = f;
        presses++;
        ltx_virt_set_trim_key(0, 0);
        step(250);
    }
    CHECK(m->trims[2] > 0 && rising, "up trim pitch not rising: trim %d last %u (%d presses)", m->trims[2], prev,
          presses);
    CHECK(prev > 4000, "up trim pitch %u not above centre", prev);
    for (int i = 0; i < 10; i++) {
        ltx_virt_set_trim_key(0, 5);
        step(60);
        ltx_virt_set_trim_key(0, 0);
        step(250);
    }
    CHECK(m->trims[2] < 0 && C->last_beep_freq < 4000, "down trim pitch %u at trim %d", C->last_beep_freq, m->trims[2]);
    memset(m->trims, 0, sizeof m->trims);
}

/* Factory beeps: one at power-on, one at power-off, none during the hold; levers silent,
 * push-button toggles beep twice for ON and once for OFF */
static void t_beeps(void)
{
    g_id = "BEEPS";
    world(true);
    ltx_virt_set_elrs_link(false, 52, 0, 0); /* no receiver: no connect beep */
    C->store.global.rf_off = 1;              /* RF off: only power-on beep, no ELRS ready beep */
    uint32_t s0 = VH->buzzer_tone_seq;
    ltx_virt_set_power_button(true);
    step(3100);
    CHECK(VH->buzzer_tone_seq - s0 == 1 && C->last_beep_freq == 2700, "RF-off power-on beeps %u (freq %u)",
          (unsigned)(VH->buzzer_tone_seq - s0), C->last_beep_freq);
    ltx_virt_set_power_button(false);
    step(600);
    /* Enabling RF plays 2 normal beeps once ELRS finishes discovery (after the 1 button beep); reload does not re-beep
     */
    ltx_button_action(C, LTX_BTN_ACT_TOGGLE_RF);
    s0 = VH->buzzer_tone_seq;
    step(1200);
    CHECK(C->elrs_lua.scan_state == LTX_ELRS_SCAN_READY && VH->buzzer_tone_seq - s0 == 2,
          "ELRS ready beeps %u (scan %u)", (unsigned)(VH->buzzer_tone_seq - s0), C->elrs_lua.scan_state);
    s0 = VH->buzzer_tone_seq;
    ltx_elrs_start_discovery(C, 0xEE);
    step(600);
    CHECK(C->elrs_lua.scan_state == LTX_ELRS_SCAN_READY && VH->buzzer_tone_seq == s0, "ELRS reload re-beeped (%u)",
          (unsigned)(VH->buzzer_tone_seq - s0));

    ltx_model_t *m = AM();
    m->switch_cfg[1] = LTX_SW_CFG_3POS;
    m->switch_cfg[0] = LTX_SW_CFG_TOGGLE_CLICK;
    s0 = VH->buzzer_tone_seq;
    ltx_virt_set_switch_pos(1, 1);
    step(100);
    ltx_virt_set_switch_pos(1, 2);
    step(100);
    ltx_virt_set_switch_pos(1, 0);
    step(100);
    CHECK(VH->buzzer_tone_seq == s0, "lever beeped %u times", (unsigned)(VH->buzzer_tone_seq - s0));
    /* SE push-to-lock: follows the latch even with an old toggle config, never beeps */
    m->switch_cfg[4] = LTX_SW_CFG_TOGGLE_CLICK;
    ltx_virt_set_switch_pos(4, 1);
    step(100);
    uint8_t se_in = C->sw_state[4];
    ltx_virt_set_switch_pos(4, 0);
    step(100);
    CHECK(se_in == 1 && C->sw_state[4] == 0 && VH->buzzer_tone_seq == s0, "SE latch in %u out %u beeps %u", se_in,
          C->sw_state[4], (unsigned)(VH->buzzer_tone_seq - s0));
    ltx_virt_set_switch_pos(0, 1);
    step(60);
    ltx_virt_set_switch_pos(0, 0);
    step(600);
    CHECK(C->sw_state[0] == 1 && VH->buzzer_tone_seq - s0 == 2, "toggle ON beeps %u",
          (unsigned)(VH->buzzer_tone_seq - s0));
    s0 = VH->buzzer_tone_seq;
    ltx_virt_set_switch_pos(0, 1);
    step(60);
    ltx_virt_set_switch_pos(0, 0);
    step(600);
    CHECK(C->sw_state[0] == 0 && VH->buzzer_tone_seq - s0 == 1, "toggle OFF beeps %u",
          (unsigned)(VH->buzzer_tone_seq - s0));
    m->switch_cfg[0] = LTX_SW_CFG_MOMENTARY;
    step(100);
    s0 = VH->buzzer_tone_seq;
    ltx_virt_set_switch_pos(0, 1);
    step(100);
    ltx_virt_set_switch_pos(0, 0);
    step(200);
    CHECK(VH->buzzer_tone_seq - s0 == 1, "momentary press beeps %u", (unsigned)(VH->buzzer_tone_seq - s0));

    s0 = VH->buzzer_tone_seq;
    ltx_virt_set_power_button(true);
    step(4000);
    CHECK(C->power_state == LTX_PWR_OFF && VH->buzzer_tone_seq - s0 == 1, "power-off state %u beeps %u", C->power_state,
          (unsigned)(VH->buzzer_tone_seq - s0));
    ltx_virt_set_power_button(false);
    step(100);
}

/* Startup warnings (throttle / switches) hold RC frames; RF lost / weak alarms repeat */
static void t_warnings(void)
{
    g_id = "WARN";
    world(true);
    const uint8_t LV = 2; /* mode 2: left vertical = throttle */
    ltx_virt_set_stick_adc(LV, ltx_virt_axis_center(LV));
    uint32_t s0 = VH->buzzer_tone_seq;
    power_on(true);
    step(2000);
    CHECK(C->startup_warn_pending && (ltx_active_warnings(C) & LTX_WARN_THROTTLE), "throttle up: no warning (flags %u)",
          ltx_active_warnings(C));
    uint32_t f0 = VH->int_rf_frame_count;
    step(500);
    CHECK(VH->int_rf_frame_count - f0 < 10, "RC frames sent during throttle warning: %u",
          (unsigned)(VH->int_rf_frame_count - f0));
    CHECK(VH->buzzer_tone_seq - s0 >= 3, "warning beeps %u", (unsigned)(VH->buzzer_tone_seq - s0));
    bool on = false, off = false;
    for (int t = 0; t < 20; t++) {
        step(50);
        if (C->leds[0])
            on = true;
        else
            off = true;
    }
    CHECK(on && off, "bar LEDs not blinking");
    ltx_virt_set_stick_adc(LV, ltx_virt_axis_adc(LV, -1000));
    step(100);
    f0 = VH->int_rf_frame_count;
    step(500);
    CHECK(!C->startup_warn_pending && VH->int_rf_frame_count - f0 > 50, "throttle low: pending %d frames %u",
          C->startup_warn_pending, (unsigned)(VH->int_rf_frame_count - f0));

    /* switch warning on model change: SB must be up (state 0) */
    ltx_model_t *m1 = &C->store.models[1];
    m1->sw_warning[1] = 1;
    ltx_virt_set_switch_pos(1, 2);
    step(100);
    CHECK(ltx_core_select_model(C, 1), "select model 2");
    step(300);
    CHECK(C->startup_warn_pending && (ltx_active_warnings(C) & LTX_WARN_SWITCH), "SB down: no switch warning (%u)",
          ltx_active_warnings(C));
    ltx_virt_set_switch_pos(1, 0);
    step(200);
    CHECK(!C->startup_warn_pending, "SB up: warning still on");
    m1->sw_warning[1] = 0;
    CHECK(ltx_core_select_model(C, 0), "back to model 1");
    step(300);

    /* default throttle ceiling is -90 %: -95 % and -90 % clear it, -80 % still warns */
    ltx_model_t *m0 = &C->store.models[0];
    CHECK(m0->thr_warning == 1 && m0->thr_warn_pos == -90, "default thr_warning %u pos %d", m0->thr_warning,
          m0->thr_warn_pos);
    ltx_virt_set_stick_adc(LV, ltx_virt_axis_adc(LV, -800));
    step(200);
    CHECK(ltx_core_select_model(C, 0), "re-arm default -90");
    step(300);
    CHECK(C->startup_warn_pending && (ltx_active_warnings(C) & LTX_WARN_THROTTLE), "default -90: -80%% passed");
    ltx_virt_set_stick_adc(LV, ltx_virt_axis_adc(LV, -950));
    step(200);
    CHECK(!C->startup_warn_pending, "default -90: -95%% still warns");

    /* custom ceiling: -50 % accepts anything at or below -50 % (including -100 %), rejects -30 % */
    m0->thr_warning = 2;
    m0->thr_warn_pos = -50;
    ltx_virt_set_stick_adc(LV, ltx_virt_axis_adc(LV, -300));
    step(200);
    CHECK(ltx_core_select_model(C, 0), "re-arm limit -50");
    step(300);
    CHECK(C->startup_warn_pending && (ltx_active_warnings(C) & LTX_WARN_THROTTLE), "limit -50: -30%% passed");
    ltx_virt_set_stick_adc(LV, ltx_virt_axis_adc(LV, -1000));
    step(200);
    CHECK(!C->startup_warn_pending, "limit -50: -100%% still warns");
    m0->thr_warning = 1;
    m0->thr_warn_pos = -90;

    /* channel source: the output channel that carries throttle */
    ltx_virt_set_stick_adc(LV, ltx_virt_axis_adc(LV, -1000));
    step(200);
    int thr_ch = -1;
    for (int i = 0; i < LTX_T8L_CHANNELS && thr_ch < 0; i++)
        if (C->ch_pct_x10[i] <= -950) thr_ch = i;
    CHECK(thr_ch >= 0, "no channel follows the throttle");
    if (thr_ch >= 0) {
        m0->thr_warn_src = (uint8_t)(thr_ch + 1);
        ltx_virt_set_stick_adc(LV, ltx_virt_axis_center(LV));
        step(200); /* let the ADC filter settle */
        CHECK(ltx_core_select_model(C, 0), "re-arm CH");
        step(300);
        CHECK(C->startup_warn_pending && (ltx_active_warnings(C) & LTX_WARN_THROTTLE),
              "CH%d source: centred throttle passed", thr_ch + 1);
        ltx_virt_set_stick_adc(LV, ltx_virt_axis_adc(LV, -1000));
        step(200);
        CHECK(!C->startup_warn_pending, "CH%d source: low throttle still warns", thr_ch + 1);
        m0->thr_warn_src = 0;
    }

    /* RF lost / back: rf_link_beeps each (here 2), never repeating */
    C->store.global.alarms.rf_link_beeps = 2;
    ltx_virt_set_elrs_link(true, 52, 100, 9);
    step(1000);
    CHECK(C->telem.connected && C->rf_link_seen && !C->rf_lost_active, "link not up");
    s0 = VH->buzzer_tone_seq;
    ltx_virt_set_elrs_link(false, 52, 0, 0);
    step(10000);
    CHECK(C->rf_lost_active && (ltx_active_warnings(C) & LTX_WARN_RF_LOST), "RF lost not flagged");
    CHECK(VH->buzzer_tone_seq - s0 == 2, "RF lost beeps in 10 s: %u (want 2)", (unsigned)(VH->buzzer_tone_seq - s0));
    s0 = VH->buzzer_tone_seq;
    ltx_virt_set_elrs_link(true, 52, 100, 9);
    step(3000);
    CHECK(!C->rf_lost_active && VH->buzzer_tone_seq - s0 == 2, "back: lost %d beeps %u (want 2)", C->rf_lost_active,
          (unsigned)(VH->buzzer_tone_seq - s0));
    /* no receiver after RF start (radio just on, receiver still off): 2 ELRS-ready beeps, then never "lost" */
    ltx_virt_set_elrs_link(false, 52, 0, 0);
    s0 = VH->buzzer_tone_seq;
    ltx_apply_rf(C); /* restart RF */
    step(1000);
    CHECK(C->elrs_lua.scan_state == LTX_ELRS_SCAN_READY && VH->buzzer_tone_seq - s0 == 2,
          "ELRS ready after restart: state %u beeps %u", C->elrs_lua.scan_state, (unsigned)(VH->buzzer_tone_seq - s0));
    s0 = VH->buzzer_tone_seq;
    step(10000);
    CHECK(!C->rf_lost_active && !(ltx_active_warnings(C) & LTX_WARN_RF_LOST) && VH->buzzer_tone_seq == s0,
          "no link yet counted as lost: %d beeps %u", C->rf_lost_active, (unsigned)(VH->buzzer_tone_seq - s0));
    s0 = VH->buzzer_tone_seq;
    ltx_virt_set_elrs_link(true, 52, 100, 9);
    step(2000);
    CHECK(!C->rf_lost_active && VH->buzzer_tone_seq - s0 == 2, "first connect: beeps %u",
          (unsigned)(VH->buzzer_tone_seq - s0));
    /* off: silent */
    C->store.global.buzzer.link_tone_beep = 0;
    s0 = VH->buzzer_tone_seq;
    ltx_virt_set_elrs_link(false, 52, 0, 0);
    step(3000);
    CHECK(C->rf_lost_active && VH->buzzer_tone_seq == s0, "RF lost beeped while off");
    ltx_virt_set_elrs_link(true, 52, 100, 9);
    step(1000);
    C->store.global.buzzer.link_tone_beep = 1;

    /* normal power-on (HID mode) runs RF too: checked the same; RC frames and joystick both held */
    ltx_virt_set_power_button(true);
    step(4000);
    ltx_virt_set_power_button(false);
    step(200);
    ltx_virt_set_stick_adc(LV, ltx_virt_axis_center(LV));
    power_on(false);
    step(500);
    CHECK(C->usb_mode == LTX_USB_MODE_HID && C->startup_warn_pending && (ltx_active_warnings(C) & LTX_WARN_THROTTLE),
          "HID mode: no throttle warning");
    f0 = VH->int_rf_frame_count;
    uint32_t h0 = VH->hid_report_count;
    step(500);
    CHECK(VH->int_rf_frame_count - f0 < 10 && VH->hid_report_count == h0, "HID warning: RF %u HID %u",
          (unsigned)(VH->int_rf_frame_count - f0), (unsigned)(VH->hid_report_count - h0));
    ltx_virt_set_stick_adc(LV, ltx_virt_axis_adc(LV, -1000));
    step(200);
    f0 = VH->int_rf_frame_count;
    step(500);
    CHECK(!C->startup_warn_pending && VH->int_rf_frame_count - f0 > 50, "HID throttle low: pending %d RF %u",
          C->startup_warn_pending, (unsigned)(VH->int_rf_frame_count - f0));

    /* the joystick gets exactly the channels the receiver gets (CRSF 0x16 decoded to us) */
    ltx_virt_set_stick_adc(LV, ltx_virt_axis_adc(LV, 400));
    AM()->outputs[0].inverted = 1;
    AM()->outputs[1].max_pct = 80;
    step(300);
    const uint8_t *rc = VH->int_rf_last_tx;
    bool same = (rc[2] == 0x16);
    for (int i = 0; i < 8 && same; i++) {
        uint32_t bit = (uint32_t)i * 11U, v = 0;
        for (int k = 0; k < 11; k++, bit++) v |= (uint32_t)((rc[3 + bit / 8] >> (bit % 8)) & 1U) << k;
        int us = 1500 + (((int)v - 992) * 5) / 8;
        if (abs(us - (int)VH->hid_ch_us[i]) > 1) {
            same = false;
            printf("    CH%d: CRSF %d us, HID %u us\n", i + 1, us, VH->hid_ch_us[i]);
        }
    }
    CHECK(same, "HID channels differ from the CRSF frame (type 0x%02X)", rc[2]);
    AM()->outputs[0].inverted = 0;
    AM()->outputs[1].max_pct = 100;
    ltx_virt_set_stick_adc(LV, ltx_virt_axis_adc(LV, -1000));
    step(100);
}

/* ELRS Finder: faster beeps and more LEDs as the receiver signal gets stronger */
static int lit_bar(void)
{
    int n = 0;
    for (int l = 0; l < 4; l++) n += C->leds[l] ? 1 : 0;
    return n;
}
static void t_finder(void)
{
    g_id = "FINDER";
    world(true);
    ltx_virt_set_elrs_link(true, 100, 100, 5); /* -100 dBm: far */
    power_on(true);
    step(1000);
    CHECK(C->power_state == LTX_PWR_RUNNING && !C->startup_warn_pending && C->telem.connected,
          "not running with a link");

    /* button action toggles it on */
    ltx_button_action(C, LTX_BTN_ACT_ELRS_FINDER);
    step(4000);
    CHECK(C->finder_on && C->finder_active && C->finder_kind == LTX_FINDER_SRC_RSSI,
          "finder not active on RSSI (%d %d kind %u)", C->finder_on, C->finder_active, C->finder_kind);
    CHECK(C->finder_strength <= 25, "far strength %u", C->finder_strength);
    uint32_t s0 = VH->buzzer_tone_seq;
    step(3000);
    uint32_t far_beeps = VH->buzzer_tone_seq - s0;
    CHECK(far_beeps >= 2 && far_beeps <= 4, "far: %u beeps in 3 s (want ~3)", (unsigned)far_beeps);

    /* close: -45 dBm */
    ltx_virt_set_elrs_link(true, 45, 100, 5);
    step(3000);
    CHECK(C->finder_strength >= 85, "close strength %u", C->finder_strength);
    s0 = VH->buzzer_tone_seq;
    int max_lit = 0, on = 0, off = 0;
    for (int t = 0; t < 300; t++) {
        step(10);
        int n = lit_bar();
        if (n > max_lit) max_lit = n;
        if (n)
            on++;
        else
            off++;
    }
    uint32_t near_beeps = VH->buzzer_tone_seq - s0;
    CHECK(near_beeps >= 12, "close: %u beeps in 3 s (want >= 12)", (unsigned)near_beeps);
    CHECK(max_lit >= 3 && on > 0 && off > 0, "close LEDs: max %d on %d off %d (want 3+ LEDs flashing)", max_lit, on,
          off);

    /* link lost: slowest beep, all 4 LEDs blink to indicate no link */
    ltx_virt_set_elrs_link(false, 0, 0, 0);
    step(2000);
    CHECK(C->finder_kind == LTX_FINDER_SRC_NONE && C->finder_strength == 0, "no link: kind %u strength %u",
          C->finder_kind, C->finder_strength);
    int nl_on4 = 0, nl_off = 0, nl_other = 0;
    for (int t = 0; t < 200; t++) {
        step(10);
        int n = lit_bar();
        if (n == 4)
            nl_on4++;
        else if (n == 0)
            nl_off++;
        else
            nl_other++;
    }
    CHECK(nl_on4 > 0 && nl_off > 0 && nl_other == 0, "no-link LEDs: on4 %d off %d other %d (want all 4 blinking)",
          nl_on4, nl_off, nl_other);

    /* MSP stops it */
    uint8_t off_pl = 0, f[32], resp[32];
    uint16_t n = ltx_msp2_build_frame('<', MSP2_LTX_FINDER, &off_pl, 1, f);
    uint16_t r = ltx_msp_process_bytes(C, f, n, resp, sizeof resp);
    step(100);
    CHECK(r > 8 && resp[2] == '>' && !C->finder_on && !C->finder_active, "MSP stop: len %u on %d active %d", r,
          C->finder_on, C->finder_active);

    /* special function: runs while SE is on */
    ltx_model_t *m = AM();
    m->special_fn[0].func = LTX_SF_ELRS_FINDER;
    m->special_fn[0].sw = LTX_SW_SE_HIGH;
    ltx_virt_set_switch_pos(4, 1);
    step(300);
    CHECK(C->finder_sf && C->finder_active, "SF finder not active with SE on");
    ltx_virt_set_switch_pos(4, 0);
    step(300);
    CHECK(!C->finder_sf && !C->finder_active, "SF finder still active with SE off");
    m->special_fn[0].func = LTX_SF_NONE;

    /* Toggle RF button action: RF off stops active finder and blocks all ELRS actions with a long error beep */
    ltx_button_action(C, LTX_BTN_ACT_ELRS_FINDER);
    step(200);
    CHECK(C->finder_on && C->finder_active, "finder not active before RF toggle");
    ltx_button_action(C, LTX_BTN_ACT_TOGGLE_RF);
    step(200);
    CHECK(C->store.global.rf_off == 1 && !C->int_rf_active && !C->finder_on && !C->finder_active,
          "TOGGLE_RF off: rf_off %u active %d finder %d/%d", C->store.global.rf_off, C->int_rf_active, C->finder_on,
          C->finder_active);

    /* With RF off, Finder / Bind / WiFi / Passthrough button actions and SF/MSP finder all fail with long beep */
    s0 = VH->buzzer_tone_seq;
    ltx_button_action(C, LTX_BTN_ACT_ELRS_FINDER);
    CHECK(!C->finder_on && VH->buzzer_tone_seq == s0 + 1 && C->buzzer_active_freq != 0,
          "finder allowed with RF off or no error beep");
    step(250);
    CHECK(C->buzzer_active_freq != 0, "error beep ended too early (< 250 ms)");
    step(350);
    CHECK(C->buzzer_active_freq == 0, "error beep did not stop");

    s0 = VH->buzzer_tone_seq;
    ltx_button_action(C, LTX_BTN_ACT_ELRS_BIND);
    CHECK(C->elrs_pending_cmd == 0 && VH->buzzer_tone_seq == s0 + 1, "bind allowed with RF off");
    step(600);
    s0 = VH->buzzer_tone_seq;
    ltx_button_action(C, LTX_BTN_ACT_ELRS_WIFI);
    CHECK(C->elrs_pending_cmd == 0 && VH->buzzer_tone_seq == s0 + 1, "wifi allowed with RF off");
    step(600);
    s0 = VH->buzzer_tone_seq;
    ltx_button_action(C, LTX_BTN_ACT_PASSTHROUGH);
    CHECK(C->power_state == LTX_PWR_RUNNING && VH->buzzer_tone_seq == s0 + 1, "passthrough allowed with RF off");
    step(600);

    uint8_t on_pl = 1;
    n = ltx_msp2_build_frame('<', MSP2_LTX_FINDER, &on_pl, 1, f);
    r = ltx_msp_process_bytes(C, f, n, resp, sizeof resp);
    CHECK(r > 8 && resp[2] == '!' && !C->finder_on && !C->finder_active, "MSP finder accepted with RF off");
    step(600);

    m->special_fn[0].func = LTX_SF_ELRS_FINDER;
    m->special_fn[0].sw = LTX_SW_SE_HIGH;
    s0 = VH->buzzer_tone_seq;
    ltx_virt_set_switch_pos(4, 1);
    step(100);
    CHECK(!C->finder_sf && !C->finder_active && VH->buzzer_tone_seq == s0 + 1,
          "SF finder ran with RF off or missed error beep");
    ltx_virt_set_switch_pos(4, 0);
    step(600);
    m->special_fn[0].func = LTX_SF_NONE;

    /* Toggle RF back on: RF + Finder work again */
    ltx_button_action(C, LTX_BTN_ACT_TOGGLE_RF);
    step(200);
    CHECK(C->store.global.rf_off == 0 && C->int_rf_active, "TOGGLE_RF back on failed");

    /* power off clears it */
    ltx_button_action(C, LTX_BTN_ACT_ELRS_FINDER);
    step(200);
    ltx_virt_set_power_button(true);
    step(7000);
    ltx_virt_set_power_button(false);
    step(300);
    CHECK(C->power_state == LTX_PWR_OFF && !C->finder_on && !C->finder_active, "finder survived power off");
    ltx_virt_set_elrs_link(true, 52, 100, 9);
}

/* Per-model CRSF Receiver / Model ID (0..63, default 0) and 2-POS switch warnings */
static void t_gaps(void)
{
    g_id = "MODELID";
    world(true);
    for (int i = 0; i < LTX_MAX_MODELS; i++) {
        CHECK(C->store.models[i].crsf_model_id == 0, "M%d default crsf_model_id %u", i + 1,
              C->store.models[i].crsf_model_id);
    }
    power_on(true);
    step(500);
    CHECK(VH->sim_model_id_frames == 1 && VH->sim_model_id == 0, "power-on 0x32: frames %u id %u",
          (unsigned)VH->sim_model_id_frames, VH->sim_model_id);
    /* Write Packet Rate = 5 (500Hz) on Receiver ID 0: updates immediately and re-reads all fields via 0x2C */
    ltx_elrs_write_param(C, 0xEE, 1, 5);
    CHECK(C->elrs_lua.fields[0].value == 5, "immediate write value %u", C->elrs_lua.fields[0].value);
    /* Corrupt local cache before the 60 ms readback to verify 0x2C actually refreshes from the module */
    C->elrs_lua.fields[0].value = 0;
    step(300);
    CHECK(C->elrs_lua.scan_state == LTX_ELRS_SCAN_READY && C->elrs_lua.fields[0].value == 5,
          "readback slot 0 rate %u (scan %u)", C->elrs_lua.fields[0].value, C->elrs_lua.scan_state);
    /* Model 2 uses Receiver ID 7: selecting it sends 0x32 and loads slot 7's default rate (3 = 250Hz) */
    C->store.models[1].crsf_model_id = 7;
    ltx_core_select_model(C, 1);
    step(400);
    CHECK(VH->sim_model_id_frames == 2 && VH->sim_model_id == 7, "select M2 0x32: frames %u id %u",
          (unsigned)VH->sim_model_id_frames, VH->sim_model_id);
    CHECK(C->elrs_lua.scan_state == LTX_ELRS_SCAN_READY && C->elrs_lua.fields[0].value == 3, "slot 7 rate %u (scan %u)",
          C->elrs_lua.fields[0].value, C->elrs_lua.scan_state);
    /* SET_MODEL changing active model's crsf_model_id back to 0 reloads slot 0's saved rate (5) */
    ltx_model_t m1 = C->store.models[1];
    uint8_t frame[sizeof(ltx_model_t) + 16], resp[64];
    m1.crsf_model_id = 64; /* > 63 rejected */
    uint16_t flen = ltx_msp2_build_frame('<', MSP2_LTX_SET_MODEL, (const uint8_t *)&m1, (uint16_t)sizeof(m1), frame);
    uint16_t rlen = ltx_msp_process_bytes(C, frame, flen, resp, sizeof(resp));
    CHECK(rlen == 9 && resp[2] == '!' && C->store.models[1].crsf_model_id == 7, "crsf_model_id 64 accepted");
    m1.crsf_model_id = 0;
    flen = ltx_msp2_build_frame('<', MSP2_LTX_SET_MODEL, (const uint8_t *)&m1, (uint16_t)sizeof(m1), frame);
    rlen = ltx_msp_process_bytes(C, frame, flen, resp, sizeof(resp));
    step(400);
    CHECK(rlen >= 10 && resp[2] == '>' && VH->sim_model_id == 0 && C->elrs_lua.fields[0].value == 5,
          "SET_MODEL slot 0 restored: id %u rate %u", VH->sim_model_id, C->elrs_lua.fields[0].value);
    /* A module still booting misses frames: the ID goes out once it answers the ping */
    VH->sim_module_boot_ms = 700;
    C->store.models[1].crsf_model_id = 9;
    uint32_t f0 = VH->sim_model_id_frames;
    ltx_set_rf(C, false);
    ltx_set_rf(C, true);
    step(2000);
    CHECK(VH->sim_model_id == 9 && VH->sim_model_id_frames == f0 + 1 && C->elrs_lua.scan_state == LTX_ELRS_SCAN_READY &&
              C->elrs_lua.fields[0].value == 3,
          "ID after module boot: id %u frames %u scan %u rate %u", VH->sim_model_id,
          (unsigned)(VH->sim_model_id_frames - f0), C->elrs_lua.scan_state, C->elrs_lua.fields[0].value);
    /* The module reboots by itself (WiFi exit) while RX params are shown: silent, then the ID goes out again */
    ltx_elrs_start_discovery(C, 0xEC);
    step(500);
    f0 = VH->sim_model_id_frames;
    VH->sim_module_boot_ms = 1500;
    H.int_rf_set_power(false);
    H.int_rf_set_power(true);
    step(3000);
    CHECK(VH->sim_model_id == 9 && VH->sim_model_id_frames == f0 + 1 && C->elrs_lua.target_addr == 0xEC,
          "ID after module reboot: id %u frames %u", VH->sim_model_id, (unsigned)(VH->sim_model_id_frames - f0));
    VH->sim_module_boot_ms = 0;
    C->store.models[1].crsf_model_id = 0;

    /* Startup warning "SB down" on a 2-POS SB is met with the lever in middle or down */
    g_id = "WARN2POS";
    ltx_core_select_model(C, 0);
    step(500);
    ltx_model_t *m = AM();
    m->thr_warning = 0;
    m->switch_cfg[1] = LTX_SW_CFG_2POS;
    m->sw_warning[1] = 3; /* down */
    ltx_virt_set_switch_pos(1, 2);
    step(100);
    ltx_startup_warnings_arm(C);
    step(100);
    CHECK(!C->startup_warn_pending, "2-POS SB down never satisfied (state %u)", C->sw_state[1]);
    ltx_virt_set_switch_pos(1, 0);
    step(100);
    ltx_startup_warnings_arm(C);
    step(100);
    CHECK(C->startup_warn_pending, "2-POS SB up passed a 'down' warning");
    /* RC frames held 1.5 s: ELRS sees a new handset and waits for the ID, so it is sent once they resume */
    step(1500);
    AM()->crsf_model_id = 4; /* not sent yet, the resend must carry it */
    uint32_t f1 = VH->sim_model_id_frames;
    ltx_virt_set_switch_pos(1, 2);
    step(300);
    CHECK(!C->startup_warn_pending && VH->sim_model_id == 4 && VH->sim_model_id_frames == f1 + 1,
          "ID after RC pause: pending %d id %u frames %u", C->startup_warn_pending, VH->sim_model_id,
          (unsigned)(VH->sim_model_id_frames - f1));
    AM()->crsf_model_id = 0;
    ltx_virt_set_switch_pos(1, 1);
    step(100);
    m->sw_warning[1] = 0;
    m->switch_cfg[1] = LTX_SW_CFG_3POS;
}

/* Passthrough toggle and DFU from a button */
static void t_btn_pt_dfu(void)
{
    g_id = "BTN_PT_DFU";
    world(true);
    power_on(true); /* USB VCP */
    C->store.global.buttons.m_short_click = LTX_BTN_ACT_PASSTHROUGH;
    C->store.global.buttons.m_double_click = LTX_BTN_ACT_NONE;
    click_m();
    CHECK(C->power_state == LTX_PWR_PASSTHROUGH && VH->int_rf_in_bootloader, "button did not enter passthrough (%d)",
          C->power_state);
    step(500);
    CHECK(C->power_state == LTX_PWR_PASSTHROUGH, "entering press also exited (%d)", C->power_state);
    C->store.global.buttons.pwr_short_click = LTX_BTN_ACT_MUTE_BUZZER;
    uint8_t buz = C->store.global.buzzer.enabled;
    ltx_virt_set_power_button(true);
    step(100);
    ltx_virt_set_power_button(false);
    step(500);
    CHECK(C->power_state == LTX_PWR_PASSTHROUGH && C->store.global.buzzer.enabled == buz,
          "other action ran while bridged");
    click_m();
    CHECK(C->power_state == LTX_PWR_RUNNING, "button did not exit passthrough (%d)", C->power_state);
    step(500);
    CHECK(C->power_state == LTX_PWR_RUNNING, "exiting press re-entered (%d)", C->power_state);

    /* HID mode: refused with the error beep */
    world(true);
    power_on(false);
    C->store.global.buttons.m_short_click = LTX_BTN_ACT_PASSTHROUGH;
    C->store.global.buttons.m_double_click = LTX_BTN_ACT_NONE;
    uint32_t b0 = VH->buzzer_tone_seq;
    click_m();
    step(300);
    CHECK(C->power_state == LTX_PWR_RUNNING && VH->buzzer_tone_seq > b0, "HID mode: state %d beeps %u", C->power_state,
          (unsigned)(VH->buzzer_tone_seq - b0));

    C->store.global.buttons.m_short_click = LTX_BTN_ACT_DFU;
    click_m();
    step(200);
    CHECK(VH->in_dfu_bootloader && C->store.global.dfu_boot_flag == LTX_DFU_FLAG_ENTER,
          "DFU: bootloader %d flag 0x%02X", VH->in_dfu_bootloader, C->store.global.dfu_boot_flag);
    VH->in_dfu_bootloader = false;
}

/* 8 curves; a v4 image (4 curves per model) is upgraded without losing anything */
static void t_curves8(void)
{
    g_id = "CURVES8";
    world(true);
    ltx_model_t m = C->store.models[0];
    memset(m.curves[7], 0, LTX_CURVE_POINTS);
    CHECK(ltx_shape_signal(700, 0, 8, &m) == 0 && ltx_shape_signal(700, 0, 1, &m) == 700, "CV8 not applied");
    m.inputs[0].curve_idx = 8;
    m.mixes[0].curve_idx = 8;
    CHECK(ltx_model_is_valid(&m), "CV8 rejected");
    m.mixes[0].curve_idx = 9;
    CHECK(!ltx_model_is_valid(&m), "CV9 accepted");

    static ltx_storage_t s;
    static uint8_t v4[sizeof(ltx_storage_t)];
    ltx_storage_init_defaults(&s);
    strcpy(s.models[9].name, "LAST V4");
    s.models[9].curves[3][1] = -77;
    s.models[9].thr_warn_pos = 33;
    s.models[4].mixes[23].weight = 42;
    s.global.alarms.lowbat_beeps = 3;
    s.models[2].crsf_model_id = 1; /* old RF settings still sit in these bytes */
    s.models[2].rf_reserved[5] = 3;
    const size_t grow = 4U * LTX_CURVE_POINTS;
    const size_t cend = offsetof(ltx_model_t, curves) + grow;
    const size_t msz = sizeof(ltx_model_t) - grow;
    const size_t base = offsetof(ltx_storage_t, models) - sizeof(ltx_saved_gps_t);
    const size_t crc_off = base + LTX_MAX_MODELS * msz;
    memset(v4, 0xFF, sizeof v4);
    memcpy(v4, &s, base);
    v4[offsetof(ltx_storage_t, version)] = 4;
    for (int i = 0; i < LTX_MAX_MODELS; i++) {
        uint8_t *dst = v4 + base + (size_t)i * msz;
        memcpy(dst, &s.models[i], cend);
        memcpy(dst + cend, (const uint8_t *)&s.models[i] + cend + grow, msz - cend);
    }
    uint32_t crc = ltx_crc32_ieee(v4, (uint32_t)crc_off);
    memcpy(v4 + crc_off, &crc, sizeof crc);
    memcpy(VH->flash_mem, v4, sizeof v4);
    VH->flash_initialized = true;
    ltx_core_init(C, &H);
    const ltx_model_t *m9 = &C->store.models[9];
    CHECK(C->store.version == LTX_STORAGE_VERSION && strcmp(m9->name, "LAST V4") == 0 && m9->curves[3][1] == -77 &&
              m9->thr_warn_pos == 33 && C->store.models[4].mixes[23].weight == 42 &&
              C->store.global.alarms.lowbat_beeps == 3 && C->store.global.saved_gps.valid == 0,
          "v4 upgrade lost data: ver %u name '%s' cv4 %d pos %d w %d", C->store.version, m9->name, m9->curves[3][1],
          m9->thr_warn_pos, C->store.models[4].mixes[23].weight);
    int8_t line[LTX_CURVE_POINTS];
    ltx_curve_defaults(line);
    CHECK(memcmp(m9->curves[4], line, sizeof line) == 0 && memcmp(m9->curves[7], line, sizeof line) == 0,
          "new curves not the default line");
    CHECK(VH->flash_mem[offsetof(ltx_storage_t, version)] == LTX_STORAGE_VERSION, "upgraded image not saved");
    CHECK(C->store.models[2].crsf_model_id == 0 && C->store.models[2].rf_reserved[5] == 0,
          "v4 old RF bytes kept: id %u", C->store.models[2].crsf_model_id);

    /* v5: pre-saved_gps layout, and the Receiver ID byte still holds an old RF setting */
    ltx_storage_init_defaults(&s);
    strcpy(s.models[0].name, "KEEP V5");
    s.models[6].mixes[2].weight = -55;
    for (int i = 0; i < LTX_MAX_MODELS; i++) {
        s.models[i].crsf_model_id = 1;
        s.models[i].rf_reserved[5] = (uint8_t)(i + 1);
    }
    const size_t v6_crc_off = base + LTX_MAX_MODELS * sizeof(ltx_model_t);
    memset(v4, 0xFF, sizeof v4);
    memcpy(v4, &s, base);
    v4[offsetof(ltx_storage_t, version)] = 5;
    memcpy(v4 + base, &s.models[0], LTX_MAX_MODELS * sizeof(ltx_model_t));
    crc = ltx_crc32_ieee(v4, (uint32_t)v6_crc_off);
    memcpy(v4 + v6_crc_off, &crc, sizeof crc);
    memcpy(VH->flash_mem, v4, sizeof v4);
    ltx_core_init(C, &H);
    int stale = 0;
    for (int i = 0; i < LTX_MAX_MODELS; i++) {
        stale += C->store.models[i].crsf_model_id != 0 || C->store.models[i].rf_reserved[5] != 0;
    }
    CHECK(C->store.version == LTX_STORAGE_VERSION && stale == 0 && strcmp(C->store.models[0].name, "KEEP V5") == 0 &&
              C->store.models[6].mixes[2].weight == -55 && C->store.global.saved_gps.valid == 0 &&
              VH->flash_mem[offsetof(ltx_storage_t, version)] == LTX_STORAGE_VERSION,
          "v5 upgrade: ver %u stale %d name '%s'", C->store.version, stale, C->store.models[0].name);

    /* v6: pre-saved_gps layout, keeps Receiver ID intact while growing global by saved_gps */
    ltx_storage_init_defaults(&s);
    strcpy(s.models[2].name, "KEEP V6");
    s.models[2].crsf_model_id = 19;
    memset(v4, 0xFF, sizeof v4);
    memcpy(v4, &s, base);
    v4[offsetof(ltx_storage_t, version)] = 6;
    memcpy(v4 + base, &s.models[0], LTX_MAX_MODELS * sizeof(ltx_model_t));
    crc = ltx_crc32_ieee(v4, (uint32_t)v6_crc_off);
    memcpy(v4 + v6_crc_off, &crc, sizeof crc);
    memcpy(VH->flash_mem, v4, sizeof v4);
    ltx_core_init(C, &H);
    CHECK(C->store.version == LTX_STORAGE_VERSION && strcmp(C->store.models[2].name, "KEEP V6") == 0 &&
              C->store.models[2].crsf_model_id == 19 && C->store.global.saved_gps.valid == 0,
          "v6 upgrade: ver %u name '%s' id %u", C->store.version, C->store.models[2].name,
          C->store.models[2].crsf_model_id);

    /* Save Last GPS action: rejects missing/zero fix with error beep, captures valid fix and saves on power-off */
    g_id = "SAVEGPS";
    power_on(false);
    step(200);
    ltx_button_action(C, LTX_BTN_ACT_SAVE_GPS);
    CHECK(C->store.global.saved_gps.valid == 0 && C->last_beep_reason == LTX_BEEP_SRC_ELRS_ERROR,
          "no GPS fix did not error: valid=%u reason=%u", C->store.global.saved_gps.valid, C->last_beep_reason);
    /* Zero lat/lon with GPS seen still counts as no fix */
    C->telem.seen_mask |= LTX_TELEM_SEEN_GPS;
    C->telem.gps_lat_e7 = 0;
    C->telem.gps_lon_e7 = 0;
    ltx_button_action(C, LTX_BTN_ACT_SAVE_GPS);
    CHECK(C->store.global.saved_gps.valid == 0 && C->last_beep_reason == LTX_BEEP_SRC_ELRS_ERROR,
          "0,0 GPS fix accepted");
    /* Valid fix captured via action and persisted across power-off */
    C->telem.gps_lat_e7 = 145995000;
    C->telem.gps_lon_e7 = 1209842000;
    C->telem.gps_alt_m = 88;
    C->telem.gps_sats = 12;
    C->ram_state_dirty = false;
    ltx_button_action(C, LTX_BTN_ACT_SAVE_GPS);
    CHECK(C->store.global.saved_gps.valid == 1 && C->store.global.saved_gps.lat_e7 == 145995000 &&
              C->store.global.saved_gps.lon_e7 == 1209842000 && C->store.global.saved_gps.alt_m == 88 &&
              C->store.global.saved_gps.sats == 12 && C->ram_state_dirty && C->last_beep_reason == LTX_BEEP_SRC_BUTTON,
          "valid GPS not captured");
    /* A later capture attempt without valid GPS errors without erasing previously saved coordinates */
    C->telem.seen_mask = 0;
    ltx_button_action(C, LTX_BTN_ACT_SAVE_GPS);
    CHECK(C->store.global.saved_gps.valid == 1 && C->store.global.saved_gps.lat_e7 == 145995000 &&
              C->last_beep_reason == LTX_BEEP_SRC_ELRS_ERROR,
          "failed capture overwrote saved GPS");
    /* Power off persists saved_gps to flash and survives cold reboot */
    ltx_power_off(C);
    ltx_core_init(C, &H);
    CHECK(C->store.global.saved_gps.valid == 1 && C->store.global.saved_gps.lat_e7 == 145995000 &&
              C->store.global.saved_gps.lon_e7 == 1209842000 && C->store.global.saved_gps.alt_m == 88 &&
              C->store.global.saved_gps.sats == 12,
          "saved GPS lost after power-off/reboot");

    /* a current image keeps its Receiver ID */
    C->store.models[3].crsf_model_id = 12;
    ltx_core_save_to_flash(C);
    ltx_core_init(C, &H);
    CHECK(C->store.models[3].crsf_model_id == 12, "saved Receiver ID lost: %u", C->store.models[3].crsf_model_id);
}

/* ELRS 4.x compatibility: hidden fields skipped, dense storage past fid 20, UINT16/INT16/STRING, 0x32 Bind */
static void t_elrs_v4(void)
{
    g_id = "ELRS4";
    world(true);
    power_on(false);
    step(500);
    rf_mute = 1;

    ltx_elrs_start_discovery(C, 0xEE);
    /* Inject ELRS 4.0.0 DEVICE_INFO with 4 fields (including hidden + UINT16 + INT16 + STRING) */
    uint8_t di[32];
    int o = 0;
    di[o++] = 0xC8;
    di[o++] = 0;
    di[o++] = 0x29;
    di[o++] = 0xEA;
    di[o++] = 0xEE;
    memcpy(&di[o], "ELRS4 TX", 9);
    o += 9;
    di[o++] = 0x45;
    di[o++] = 0x4C;
    di[o++] = 0x52;
    di[o++] = 0x53; /* ELRS serial */
    di[o++] = 0;
    di[o++] = 0;
    di[o++] = 0;
    di[o++] = 1; /* hw_ver */
    di[o++] = 0;
    di[o++] = 4;
    di[o++] = 0;
    di[o++] = 0; /* sw_ver = 4.0.0 */
    di[o++] = 4; /* field_count */
    di[o++] = 0; /* param_ver */
    di[o++] = 0; /* CRC placeholder */
    crsf_fin(di, o);
    ltx_crsf_parse_frame(C, di, (uint8_t)o);
    CHECK(C->elrs_lua.scan_state == LTX_ELRS_SCAN_READ && C->elrs_field_count == 4, "4.x DEVICE_INFO state %u fcnt %u",
          C->elrs_lua.scan_state, C->elrs_field_count);

    /* fid 1: hidden field (bit 7 set) -> must be skipped */
    uint8_t e1[24] = { 0xC8, 0,   0x2B, 0xEA, 0xEE, 1, 0,  0, (uint8_t)(CRSF_PARAM_UINT8 | 0x80),
                       'H',  'i', 'd',  0,    1,    0, 10, 0, 0 };
    crsf_fin(e1, 18);
    ltx_crsf_parse_frame(C, e1, 18);
    CHECK(C->elrs_visible_count == 0 && C->elrs_next_field == 2, "hidden field not skipped (vis %u next %u)",
          C->elrs_visible_count, C->elrs_next_field);

    /* fid 2: UINT16 (val=5800, min=5000, max=6000, def=5800, unit="MHz") */
    uint8_t e2[32] = { 0xC8, 0,    0x2B, 0xEA, 0xEE, 2,    0,    0,    CRSF_PARAM_UINT16,
                       'F',  'r',  'e',  'q',  0,    0x16, 0xA8, 0x13, 0x88,
                       0x17, 0x70, 0x16, 0xA8, 'M',  'H',  'z',  0,    0 };
    crsf_fin(e2, 27);
    ltx_crsf_parse_frame(C, e2, 27);

    /* fid 3: INT16 (val=-250, min=-500, max=500, def=0) */
    uint8_t e3[32] = { 0xC8, 0,    0x2B, 0xEA, 0xEE, 3,    0, 0, CRSF_PARAM_INT16, 'O', 'f', 's', 0, 0xFF, 0x06,
                       0xFE, 0x0C, 0x01, 0xF4, 0x00, 0x00, 0, 0 };
    crsf_fin(e3, 23);
    ltx_crsf_parse_frame(C, e3, 23);

    /* fid 4: STRING ("myphrase", maxlen=16) */
    uint8_t e4[32] = {
        0xC8, 0, 0x2B, 0xEA, 0xEE, 4, 0, 0, CRSF_PARAM_STRING, 'P', 'h', 'r', 0, 'a', 'b', 'c', 0, 16, 0
    };
    crsf_fin(e4, 19);
    ltx_crsf_parse_frame(C, e4, 19);

    CHECK(C->elrs_lua.scan_state == LTX_ELRS_SCAN_READY && C->elrs_lua.total_fields == 3 &&
              C->elrs_lua.loaded_fields == 3,
          "4.x dense finish: state %u tot %u load %u", C->elrs_lua.scan_state, C->elrs_lua.total_fields,
          C->elrs_lua.loaded_fields);
    CHECK(C->elrs_lua.fields[0].field_id == 2 && strcmp(C->elrs_lua.fields[0].options, "5800;5000;6000;5800") == 0 &&
              strcmp(C->elrs_lua.fields[0].unit, "MHz") == 0,
          "UINT16: fid %u opts '%s' unit '%s'", C->elrs_lua.fields[0].field_id, C->elrs_lua.fields[0].options,
          C->elrs_lua.fields[0].unit);
    CHECK(C->elrs_lua.fields[1].field_id == 3 && strcmp(C->elrs_lua.fields[1].options, "-250;-500;500;0") == 0,
          "INT16: fid %u opts '%s'", C->elrs_lua.fields[1].field_id, C->elrs_lua.fields[1].options);
    CHECK(C->elrs_lua.fields[2].field_id == 4 && strcmp(C->elrs_lua.fields[2].options, "abc") == 0 &&
              C->elrs_lua.fields[2].max_val == 16,
          "STRING: fid %u opts '%s' max %u", C->elrs_lua.fields[2].field_id, C->elrs_lua.fields[2].options,
          C->elrs_lua.fields[2].max_val);

    /* Multi-byte 0x2D write (UINT16 BE) */
    uint8_t u16_bytes[2] = { 0x16, 0xDC };
    ltx_elrs_write_raw(C, 0xEE, 2, u16_bytes, 2);
    CHECK(VH->int_rf_last_tx_len == 9 && VH->int_rf_last_tx[2] == 0x2D && VH->int_rf_last_tx[5] == 2 &&
              VH->int_rf_last_tx[6] == 0x16 && VH->int_rf_last_tx[7] == 0xDC,
          "UINT16 0x2D write len %u type 0x%02X", VH->int_rf_last_tx_len, VH->int_rf_last_tx[2]);

    /* ELRS 4.x Bind falls back to CRSF 0x32 (0x10 / 0x01) when no Bind Lua field exists */
    CHECK(ltx_elrs_command(C, 0) && VH->int_rf_last_tx_len == 9 && VH->int_rf_last_tx[2] == 0x32 &&
              VH->int_rf_last_tx[5] == 0x10 && VH->int_rf_last_tx[6] == 0x01,
          "ELRS 4.x 0x32 Bind len %u type 0x%02X", VH->int_rf_last_tx_len, VH->int_rf_last_tx[2]);

    /* Emergency Force RF Power (RAM-only): powers on even with rf_off=1, blocks auto-shutoff, resets on power-off */
    C->store.global.rf_off = 1;
    ltx_apply_rf(C);
    C->ram_state_dirty = false;
    CHECK(!C->int_rf_active && !VH->int_rf_powered && !C->rf_force_on, "pre-force RF should be off");
    uint8_t req[16], resp[64];
    uint8_t on_b = 1, off_b = 0;
    uint16_t rql = ltx_msp2_build_frame('<', MSP2_LTX_FORCE_RF, &on_b, 1, req);
    uint16_t rsl = ltx_msp_process_bytes(C, req, rql, resp, sizeof(resp));
    CHECK(rsl >= 10 && resp[2] == '>' && resp[8] == 1 && C->rf_force_on && C->int_rf_active && VH->int_rf_powered &&
              C->store.global.rf_off == 1 && !C->ram_state_dirty,
          "FORCE_RF ON failed: force %d active %d pwr %d rf_off %u dirty %d", C->rf_force_on, C->int_rf_active,
          VH->int_rf_powered, C->store.global.rf_off, C->ram_state_dirty);
    /* Silent module stays powered well past boot grace + 5 retries (never auto-shutoff) */
    step(15000);
    CHECK(C->rf_force_on && C->int_rf_active && VH->int_rf_powered && C->elrs_lua.scan_state == LTX_ELRS_SCAN_FAILED,
          "FORCE_RF auto-shutoff triggered: force %d active %d pwr %d state %u", C->rf_force_on, C->int_rf_active,
          VH->int_rf_powered, C->elrs_lua.scan_state);
    /* Turning FORCE_RF OFF restores global rf_off=1 */
    rql = ltx_msp2_build_frame('<', MSP2_LTX_FORCE_RF, &off_b, 1, req);
    rsl = ltx_msp_process_bytes(C, req, rql, resp, sizeof(resp));
    CHECK(rsl >= 10 && resp[2] == '>' && resp[8] == 0 && !C->rf_force_on && !C->int_rf_active && !VH->int_rf_powered,
          "FORCE_RF OFF did not restore rf_off: force %d active %d pwr %d", C->rf_force_on, C->int_rf_active,
          VH->int_rf_powered);
    /* Power-off clears FORCE_RF automatically */
    rql = ltx_msp2_build_frame('<', MSP2_LTX_FORCE_RF, &on_b, 1, req);
    (void)ltx_msp_process_bytes(C, req, rql, resp, sizeof(resp));
    CHECK(C->rf_force_on, "FORCE_RF not re-enabled");
    ltx_power_off(C);
    CHECK(!C->rf_force_on && !C->int_rf_active && !VH->int_rf_powered, "power-off did not clear FORCE_RF");
    rf_mute = 0;
}

/* Telemetry Logical Switch sources, LS Delay, and Special Function Play Beep repeat */
static void t_telem_logic(void)
{
    g_id = "TLM_LS";
    world(true);
    power_on(false);
    step(300);
    rf_mute = 1;
    C->telem.connected = 0;
    C->telem.seen_mask = 0;
    C->telem.rx_vbat_mv = 0;

    ltx_model_t *m = AM();
    /* L1: RxBt < 14.0 V (140 in 0.1 V), Delay 1.0 s (10 ds) */
    m->logical_sw[0] = (ltx_logical_sw_t){ LTX_LS_A_LT_X, LTX_SRC_TLM_RX_VBAT, 140, LTX_SW_ALWAYS, 10 };
    /* L2: |Pitch| > 45 deg */
    m->logical_sw[1] = (ltx_logical_sw_t){ LTX_LS_ABS_A_GT_X, LTX_SRC_TLM_PITCH, 45, LTX_SW_ALWAYS, 0 };
    /* L3: DL LQ < 70 % */
    m->logical_sw[2] = (ltx_logical_sw_t){ LTX_LS_A_LT_X, LTX_SRC_TLM_DL_LQ, 70, LTX_SW_ALWAYS, 0 };
    /* L4: RSSI < -90 dBm */
    m->logical_sw[3] = (ltx_logical_sw_t){ LTX_LS_A_LT_X, LTX_SRC_TLM_RSSI, -90, LTX_SW_ALWAYS, 0 };
    /* SF1: L1 -> Play Beep (1 beep), Repeat every 2 s */
    m->special_fn[0] = (ltx_special_fn_t){ LTX_SW_LS1, LTX_SF_PLAY_BEEP, 1, 2 };

    /* Disconnected: all telemetry LS must stay false even though raw values are 0 */
    step(1500);
    CHECK(!C->ls_state[0] && !C->ls_state[1] && !C->ls_state[2] && !C->ls_state[3],
          "disconnected telem triggered LS: %d %d %d %d", C->ls_state[0], C->ls_state[1], C->ls_state[2],
          C->ls_state[3]);

    /* Connected with LINK only: BATT and ATTITUDE still unseen, LINK works */
    uint8_t ls_bad[14] = { 0xEA, 12, 0x14, 95, 95, 80, 5, 0, 3, 3, 92, 60, 4 };
    crsf_fin(ls_bad, 14);
    ltx_crsf_parse_frame(C, ls_bad, 14);
    step(50);
    CHECK(!C->ls_state[0] && !C->ls_state[1] && C->ls_state[2] && C->ls_state[3], "link-only LS state: %d %d %d %d",
          C->ls_state[0], C->ls_state[1], C->ls_state[2], C->ls_state[3]);

    /* Attitude: -60 deg (-1.0472 rad = -10472) -> |a| > 45 true; +30 deg (+5236) -> false */
    uint8_t att1[10] = { 0xEA, 8, 0x1E, 0xD7, 0x18, 0, 0, 0, 0 }; /* -10472 = 0xD718 */
    crsf_fin(att1, 10);
    ltx_crsf_parse_frame(C, att1, 10);
    step(20);
    CHECK(C->ls_state[1], "pitch -60 deg should trigger |a|>45");
    uint8_t att2[10] = { 0xEA, 8, 0x1E, 0x14, 0x74, 0, 0, 0, 0 }; /* +5236 = 0x1474 */
    crsf_fin(att2, 10);
    ltx_crsf_parse_frame(C, att2, 10);
    step(20);
    CHECK(!C->ls_state[1], "pitch +30 deg should not trigger |a|>45");

    /* Battery low (13.5 V = 135 dV): must wait 1.0 s delay; sag < 1 s cancels */
    uint8_t bat_lo[12] = { 0xEA, 10, 0x08, 0, 135, 0, 0, 0, 0, 0, 20 };
    crsf_fin(bat_lo, 12);
    uint8_t bat_ok[12] = { 0xEA, 10, 0x08, 0, 150, 0, 0, 0, 0, 0, 60 };
    crsf_fin(bat_ok, 12);
    ltx_crsf_parse_frame(C, ls_bad, 14);
    ltx_crsf_parse_frame(C, bat_lo, 12);
    step(600);
    CHECK(!C->ls_state[0], "L1 fired before 1.0 s delay");
    ltx_crsf_parse_frame(C, ls_bad, 14);
    ltx_crsf_parse_frame(C, bat_ok, 12);
    step(100);
    ltx_crsf_parse_frame(C, ls_bad, 14);
    ltx_crsf_parse_frame(C, bat_lo, 12);
    step(600);
    CHECK(!C->ls_state[0], "L1 delay did not reset on recovery");

    /* Keep link fresh and hold low battery past 1.0 s: L1 turns on and SF1 beeps, then repeats every 2 s */
    C->store.global.buzzer.link_tone_beep = 0;
    ltx_crsf_parse_frame(C, ls_bad, 14);
    uint32_t b0 = VH->buzzer_tone_seq;
    step(450); /* 600 + 450 = 1050 ms -> L1 activates, rising-edge beep fires */
    CHECK(C->ls_state[0] && VH->buzzer_tone_seq == b0 + 1U, "L1 delay activation: state %d beeps %u", C->ls_state[0],
          (unsigned)(VH->buzzer_tone_seq - b0));
    ltx_crsf_parse_frame(C, ls_bad, 14);
    step(800);
    ltx_crsf_parse_frame(C, ls_bad, 14);
    step(700);
    CHECK(VH->buzzer_tone_seq == b0 + 1U, "SF1 repeated too early: %u", (unsigned)(VH->buzzer_tone_seq - b0));
    ltx_crsf_parse_frame(C, ls_bad, 14);
    step(600); /* 2100 ms since rising -> 2nd beep */
    CHECK(VH->buzzer_tone_seq == b0 + 2U, "SF1 did not repeat at 2 s: %u", (unsigned)(VH->buzzer_tone_seq - b0));
    ltx_crsf_parse_frame(C, ls_bad, 14);
    step(900);
    ltx_crsf_parse_frame(C, ls_bad, 14);
    step(900);
    ltx_crsf_parse_frame(C, ls_bad, 14);
    step(300); /* 3rd beep */
    CHECK(VH->buzzer_tone_seq == b0 + 3U, "SF1 did not repeat at 4 s: %u", (unsigned)(VH->buzzer_tone_seq - b0));

    /* Disconnect clears all telemetry LS and stops repeats */
    C->telem.connected = 0;
    step(2500);
    CHECK(!C->ls_state[0] && !C->ls_state[2] && !C->ls_state[3] && VH->buzzer_tone_seq == b0 + 3U,
          "disconnect did not stop telemetry LS/SF: states %d %d %d beeps %u", C->ls_state[0], C->ls_state[2],
          C->ls_state[3], (unsigned)(VH->buzzer_tone_seq - b0));

    /* a ~ x and a !~ x: exact on telemetry (false when disconnected), +-1% on sticks, +-50 mV on VBAT */
    m->logical_sw[4] = (ltx_logical_sw_t){ LTX_LS_A_EQ_X, LTX_SRC_TLM_TX_PWR, 100, LTX_SW_ALWAYS, 0 };
    m->logical_sw[5] = (ltx_logical_sw_t){ LTX_LS_A_NEQ_X, LTX_SRC_TLM_TX_PWR, 25, LTX_SW_ALWAYS, 0 };
    m->logical_sw[6] = (ltx_logical_sw_t){ LTX_LS_A_EQ_X, LTX_SRC_AIL, 0, LTX_SW_ALWAYS, 0 };
    m->logical_sw[7] = (ltx_logical_sw_t){ LTX_LS_A_NEQ_X, LTX_SRC_AIL, 0, LTX_SW_ALWAYS, 0 };
    step(20);
    /* Still disconnected: telemetry ~ and !~ must both be false; AIL centered -> L7 true, L8 false */
    CHECK(!C->ls_state[4] && !C->ls_state[5] && C->ls_state[6] && !C->ls_state[7],
          "approx eq disconnected/stick: %d %d %d %d", C->ls_state[4], C->ls_state[5], C->ls_state[6], C->ls_state[7]);
    /* Connected with TX power = 100 mW (pwr_lut[3]): L5 (==100) true, L6 (!=25) true */
    ltx_crsf_parse_frame(C, ls_bad, 14);
    step(20);
    CHECK(C->ls_state[4] && C->ls_state[5], "telem ~ / !~ connected: %d %d", C->ls_state[4], C->ls_state[5]);
    /* TX power = 25 mW (pwr_lut[2]): L5 (==100) false, L6 (!=25) false */
    uint8_t ls_25mw[14] = { 0xEA, 12, 0x14, 70, 70, 100, 9, 0, 3, 2, 70, 100, 9 };
    crsf_fin(ls_25mw, 14);
    ltx_crsf_parse_frame(C, ls_25mw, 14);
    step(20);
    CHECK(!C->ls_state[4] && !C->ls_state[5], "telem ~ / !~ at 25 mW: %d %d", C->ls_state[4], C->ls_state[5]);

    /* Validation: telemetry source allowed in LS, rejected in mixes/inputs; SF beep repeat clamped 0..60 */
    ltx_model_t mv = *m;
    CHECK(ltx_model_is_valid(&mv), "model with telemetry LS should be valid");
    mv.mixes[0].src = LTX_SRC_TLM_RX_VBAT;
    CHECK(!ltx_model_is_valid(&mv), "telemetry source in mix must be rejected");
    mv = *m;
    mv.special_fn[0].param2 = 120;
    CHECK(!ltx_model_is_valid(&mv), "SF beep repeat > 60 must fail validation");
    rf_mute = 0;
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    setvbuf(stdout, NULL, _IONBF, 0);
    t_h2();
    t_h3();
    t_h4();
    t_h5();
    t_h6();
    t_h7();
    t_h8();
    t_h9();
    t_h10();
    t_m1();
    t_mixer();
    t_switches();
    t_buttons();
    t_m6();
    t_m8();
    t_l9();
    t_l11();
    t_l12();
    t_misc();
    t_chg_leds();
    t_set_model_rf();
    t_cal_long_hold();
    t_sw_not_always();
    t_btn_actions();
    t_cal_pot();
    t_trim_beep();
    t_beeps();
    t_warnings();
    t_finder();
    t_gaps();
    t_curves8();
    t_btn_pt_dfu();
    t_elrs_v4();
    t_telem_logic();
    printf("RESULT: %d pass, %d fail\n", g_pass, g_fail);
    free(C);
    return g_fail ? 1 : 0;
}
