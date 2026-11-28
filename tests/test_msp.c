/* MSP / MSPv2 parser and command tests: framing, resync, timeouts, reboot / DFU, validation.
 * Run: tests/run.sh msp */
#include "litetx_core.h"
#include "test_hal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>

static int g_fail, g_pass;
#define CHECK(cond, ...)                                  \
    do {                                                  \
        if (cond)                                         \
            g_pass++;                                     \
        else {                                            \
            g_fail++;                                     \
            printf("  FAIL %s:%d: ", __FILE__, __LINE__); \
            printf(__VA_ARGS__);                          \
            printf("\n");                                 \
        }                                                 \
    } while (0)

static ltx_core_t *C;
static uint8_t req[70000], resp[70000];

static void on_alarm(int s)
{
    (void)s;
    printf("*** HANG in ltx_msp_process_bytes\n");
    fflush(stdout);
    _exit(77);
}
static uint16_t proc(const uint8_t *in, uint32_t n, uint16_t txmax)
{
    alarm(5);
    uint16_t r = ltx_msp_process_bytes(C, in, (uint16_t)n, resp, txmax);
    alarm(0);
    return r;
}
static uint16_t v2(uint8_t *o, uint16_t cmd, const void *p, uint16_t n)
{
    return ltx_msp2_build_frame('<', cmd, (const uint8_t *)p, n, o);
}
static uint16_t v1(uint8_t *o, uint8_t cmd, const void *pv, uint8_t n)
{
    const uint8_t *p = (const uint8_t *)pv;
    o[0] = '$';
    o[1] = 'M';
    o[2] = '<';
    o[3] = n;
    o[4] = cmd;
    uint8_t x = n ^ cmd;
    for (uint8_t i = 0; i < n; i++) {
        o[5 + i] = p[i];
        x ^= p[i];
    }
    o[5 + n] = x;
    return (uint16_t)(6 + n);
}
/* send one v2 request, return reply length; direction char in resp[2] */
static uint16_t rq2(uint16_t cmd, const void *p, uint16_t n)
{
    uint16_t l = v2(req, cmd, p, n);
    return proc(req, l, 3072);
}
static uint16_t v2_plen(const uint8_t *f)
{
    return (uint16_t)(f[6] | (f[7] << 8));
}
/* count v2/v1 reply frames in buf, validating framing; returns -1 on malformed */
static int count_frames(const uint8_t *o, uint32_t n, int *nacks)
{
    uint32_t i = 0;
    int cnt = 0;
    if (nacks) *nacks = 0;
    while (i < n) {
        if (o[i] != '$') return -1;
        if (o[i + 1] == 'X') {
            uint32_t pl = o[i + 6] | (o[i + 7] << 8);
            if (i + 9 + pl > n || ltx_crc8_d5(&o[i + 3], 5 + pl) != o[i + 8 + pl]) return -1;
            if (o[i + 2] == '!' && nacks) (*nacks)++;
            i += 9 + pl;
        } else if (o[i + 1] == 'M') {
            uint32_t pl = o[i + 3];
            if (i + 6 + pl > n) return -1;
            if (o[i + 2] == '!' && nacks) (*nacks)++;
            i += 6 + pl;
        } else
            return -1;
        cnt++;
    }
    return cnt;
}
static void power_on_vcp(ltx_core_t *c)
{
    ltx_virt_set_power_button(false);
    ltx_virt_set_m_button(false);
    ltx_virt_step_ms(c, 50, 10);
    ltx_virt_set_m_button(true);
    ltx_virt_set_power_button(true);
    ltx_virt_step_ms(c, 3100, 50);
    ltx_virt_set_power_button(false);
    ltx_virt_set_m_button(false);
    ltx_virt_step_ms(c, 300, 10);
}
static void fresh(void)
{
    static int inited;
    if (inited) ltx_virt_service_reset(C); /* consume a reset requested by the previous test */
    if (inited) ltx_virt_exit_dfu(C);
    inited = 1;
    ltx_virtual_get_hw()->dfu_entered = false; /* previous test may have entered DFU */
    ltx_virt_set_flash_path(NULL);
    ltx_core_init(C, ltx_target_virtual_t8l_get_hal());
    power_on_vcp(C);
    if (C->power_state != LTX_PWR_RUNNING || C->usb_mode != LTX_USB_MODE_VCP)
        printf("  WARN fresh(): power_state=%d usb=%d\n", C->power_state, C->usb_mode);
}

static void t_c1(void)
{
    printf("[C1] MSPv2 plen wrap (hang / OOB CRC read)\n");
    static const uint16_t pls[] = { 0xFFF7, 0xFFF8, 0xFFFF, 0x07F8, 0x8000 };
    for (unsigned k = 0; k < 5; k++) {
        fresh();
        uint8_t f[9] = { '$', 'X', '<', 0, 1, 0, (uint8_t)pls[k], (uint8_t)(pls[k] >> 8), 0 };
        memcpy(req, f, 9);
        uint16_t a = v2(req + 9, MSP_API_VERSION, NULL, 0);
        uint16_t r = proc(req, 9 + a, 3072); /* returns (alarm guards hang) */
        CHECK(r == 12 && resp[2] == '>' && resp[4] == 1,
              "plen=0x%04X: oversize header rejected and following request answered (r=%u)", pls[k], r);
        CHECK(C->msp_rx_len == 0, "plen=0x%04X: nothing left buffered (%u)", pls[k], C->msp_rx_len);
    }
    /* the original hang bytes alone, then a request in a later call */
    fresh();
    const uint8_t hang[9] = { 0x24, 0x58, 0x3C, 0x00, 0x01, 0x00, 0xF7, 0xFF, 0x00 };
    uint16_t r = proc(hang, 9, 3072);
    CHECK(r == 0, "QA repro (hang) returns with no reply");
    r = rq2(MSP_API_VERSION, NULL, 0);
    CHECK(r == 12 && resp[2] == '>', "next request answered after QA hang repro");
    r = rq2(MSP_BOARD_INFO, NULL, 0);
    CHECK(r == 24 && resp[8 + 7] == 0, "BOARD_INFO caps: len %u caps 0x%02X (want none)", r, resp[8 + 7]);
    fresh();
    static uint8_t big[2039];
    memset(big, 'A', sizeof big);
    uint16_t l = v2(req, MSP_SET_NAME, big, sizeof big);
    CHECK(l == 2048, "max frame is 2048 bytes");
    r = proc(req, l, 3072);
    CHECK(r == 9 && resp[2] == '>' &&
              strcmp(C->store.models[C->store.global.active_model_idx].name, "AAAAAAAAAAAAAAA") == 0,
          "plen 2039 frame accepted (r=%u)", r);
}

static void t_h1(void)
{
    printf("[H1] MSP_NAME bounded, SET_MODEL name NUL-terminated\n");
    fresh();
    uint8_t a = C->store.global.active_model_idx;
    memset(C->store.models[a].name, 'Z', 16); /* unterminated (e.g. corrupt flash image) */
    uint16_t r = rq2(MSP_NAME, NULL, 0);
    CHECK(r == 9 + 16 && v2_plen(resp) == 16, "unterminated name -> 16 bytes, no over-read (r=%u)", r);
    /* erased flash image: active index and names all 0xFF */
    memset(&C->store, 0xFF, sizeof C->store);
    r = rq2(MSP_NAME, NULL, 0);
    CHECK(r == 9 + 16, "all-0xFF store: MSP_NAME 16 bytes, no stack overflow (r=%u)", r);
    r = rq2(MSP2_LTX_STATUS, NULL, 0);
    CHECK(r > 9 && resp[2] == '>', "all-0xFF store: STATUS answered without OOB");
    r = v1(req, MSP_NAME, NULL, 0);
    r = proc(req, r, 3072);
    CHECK(r == 6 + 16, "v1 MSP_NAME bounded (r=%u)", r);

    fresh();
    a = C->store.global.active_model_idx;
    ltx_model_t m = C->store.models[a];
    memcpy(m.name, "ABCDEFGHIJKLMNOP", 16);
    r = rq2(MSP2_LTX_SET_MODEL, &m, sizeof m);
    CHECK(r == 10 && resp[2] == '>', "SET_MODEL with 16-char name accepted");
    CHECK(C->store.models[a].name[15] == 0 && memcmp(C->store.models[a].name, "ABCDEFGHIJKLMNO", 15) == 0,
          "stored name forced NUL at [15]");
    r = rq2(MSP_NAME, NULL, 0);
    CHECK(r == 9 + 15 && memcmp(resp + 8, "ABCDEFGHIJKLMNO", 15) == 0,
          "MSP_NAME returns 15 chars, no adjacent-field leak");
}

static void t_h11(void)
{
    printf("[H11] parser resync / incremental / budget / timeout\n");
    uint8_t one[16];
    uint16_t ol = v2(one, MSP_API_VERSION, NULL, 0);

    fresh();
    uint16_t l = v2(req, MSP_FC_VARIANT, NULL, 0);
    req[l - 1] ^= 0x55;
    memcpy(req + l, one, ol);
    uint16_t r = proc(req, l + ol, 3072);
    CHECK(r == 12 && resp[4] == 1, "bad-CRC frame dropped, following request answered (r=%u)", r);

    /* bad frame with a valid one inside: drop one byte and resync into it */
    fresh();
    uint8_t inner[16];
    uint16_t il = v2(inner, MSP_API_VERSION, NULL, 0);
    l = v2(req, MSP_SET_NAME, inner, il);
    req[l - 1] ^= 0x01; /* corrupt outer CRC */
    r = proc(req, l, 3072);
    CHECK(r == 12 && resp[4] == 1, "resync finds frame inside a bad-CRC frame (r=%u)", r);

    /* partial header, then normal requests with no time passing */
    fresh();
    const uint8_t part[8] = { '$', 'X', '<', 0, 0x01, 0x4C, 0x58, 0x02 }; /* plen 600 */
    r = proc(part, 8, 3072);
    CHECK(r == 0, "partial header buffered");
    int sent = 0, answered = 0;
    for (int i = 0; i < 80; i++) {
        r = proc(one, ol, 3072);
        sent++;
        int n = count_frames(resp, r, NULL);
        if (n > 0) answered += n;
    }
    CHECK(answered == sent, "QA repro: all %d requests answered once the garbage frame fails CRC (got %d)", sent,
          answered);
    CHECK(C->msp_rx_len == 0, "buffer empty afterwards (%u)", C->msp_rx_len);

    /* inter-byte timeout is 100 ms on hal->millis */
    fresh();
    r = proc(part, 8, 3072);
    ltx_virt_step_ms(C, 150, 10);
    r = proc(one, ol, 3072);
    CHECK(r == 12 && resp[4] == 1,
          "after 150 ms gap the stale partial frame is dropped; request answered at once (r=%u)", r);
    fresh();
    l = v2(req, MSP_FC_VARIANT, NULL, 0);
    proc(req, 5, 3072);
    ltx_virt_step_ms(C, 50, 10);
    r = proc(req + 5, l - 5, 3072);
    CHECK(r == 13 && memcmp(resp + 8, "LTTX", 4) == 0, "split frame with 50 ms gap still parsed (r=%u)", r);

    fresh();
    uint32_t n = 0;
    int k;
    for (k = 0; k < 400; k++) n += v2(req + n, MSP_API_VERSION, NULL, 0);
    r = proc(req, n, 8000);
    CHECK(count_frames(resp, r, NULL) == 400,
          "400 requests (3600 B > 2048 B buffer) in one call -> 400 replies (got %d)", count_frames(resp, r, NULL));
    fresh();
    memset(req, 0x00, 5000);
    static uint8_t big[1500];
    memset(big, 'q', sizeof big);
    l = v2(req + 5000, MSP_SET_NAME, big, sizeof big);
    l += v2(req + 5000 + l, MSP_FC_VARIANT, NULL, 0);
    r = proc(req, 5000 + l, 3072);
    CHECK(count_frames(resp, r, NULL) == 2 && resp[2] == '>',
          "1500 B frame after 5000 B of junk in one call parsed (r=%u)", r);

    fresh();
    n = 0;
    n += v2(req + n, MSP2_LTX_STATUS, NULL, 0);
    n += v1(req + n, MSP_FC_VERSION, NULL, 0);
    n += v2(req + n, MSP2_LTX_GET_MODEL_LIST, NULL, 0);
    n += v1(req + n, MSP_RC, NULL, 0);
    static uint8_t whole[8192], bytes[8192];
    uint16_t rw = proc(req, n, 8192);
    memcpy(whole, resp, rw);
    uint32_t rb = 0;
    for (uint32_t i = 0; i < n; i++) {
        uint16_t q = proc(&req[i], 1, 8192);
        memcpy(bytes + rb, resp, q);
        rb += q;
    }
    /* STATUS content can change between calls only via time; nothing ticks here */
    CHECK(rw == rb && memcmp(whole, bytes, rw) == 0, "byte-by-byte == whole-frame replies (%u vs %u)", rw, rb);

    /* GET_MODEL replies are 689 B, so only 4 fit in 3072; the 5th must get a NACK */
    fresh();
    uint8_t idx0 = 0;
    n = 0;
    for (k = 0; k < 5; k++) n += v2(req + n, MSP2_LTX_GET_MODEL, &idx0, 1);
    r = proc(req, n, 3072);
    int nacks = 0, fr = count_frames(resp, r, &nacks);
    CHECK(fr == 5 && nacks == 1, "5 GET_MODEL with 3072 B budget -> 5 frames (4 ok + 1 NACK), got %d frames %d NACK",
          fr, nacks);
    fresh();
    l = v2(req, MSP_FC_VARIANT, NULL, 0);
    r = proc(req, l, 8);
    CHECK(r == 0 && C->msp_rx_len == l, "tx_max 8: nothing written, frame kept (%u buffered)", C->msp_rx_len);
    r = proc(NULL, 0, 3072);
    CHECK(r == 13 && resp[2] == '>' && memcmp(resp + 8, "LTTX", 4) == 0, "kept frame answered on next call (r=%u)", r);
    fresh();
    l = v2(req, MSP_FC_VARIANT, NULL, 0);
    r = ltx_msp_process_bytes(C, req, l, NULL, 0);
    CHECK(r == 0, "tx_max 0 / NULL out: no write");
    ltx_msp_reset_parser(C);
    CHECK(C->msp_rx_len == 0, "ltx_msp_reset_parser clears pending bytes");
    r = rq2(MSP_API_VERSION, NULL, 0);
    CHECK(r == 12, "answers after reset");
}

static void t_cmds(void)
{
    ltx_virtual_hw_t *vhw = ltx_virtual_get_hw();
    printf("[M9] MSP_SET_REBOOT plain reboot, DFU only when not OFF\n");
    fresh();
    uint32_t rc0 = vhw->reset_count;
    vhw->dfu_entered = false;
    uint8_t flag0 = C->store.global.dfu_boot_flag;
    uint16_t r = rq2(MSP_SET_REBOOT, NULL, 0);
    CHECK(r == 10 && resp[2] == '>' && resp[8] == 1, "v2 SET_REBOOT acked (same 1-byte reply)");
    CHECK(vhw->reset_count == rc0 + 1 && !vhw->dfu_entered && C->store.global.dfu_boot_flag == flag0,
          "plain reset, no DFU flag (reset_count %u->%u dfu=%d flag=%02X)", rc0, vhw->reset_count, vhw->dfu_entered,
          C->store.global.dfu_boot_flag);
    r = v1(req, MSP_SET_REBOOT, NULL, 0);
    r = proc(req, r, 3072);
    CHECK(r == 7 && resp[2] == '>' && !vhw->dfu_entered && C->store.global.dfu_boot_flag == flag0,
          "v1 SET_REBOOT plain reset");
    C->power_state = LTX_PWR_OFF;
    r = rq2(MSP2_LTX_ENTER_DFU, NULL, 0);
    CHECK(r == 9 && resp[2] == '!' && !vhw->dfu_entered && C->store.global.dfu_boot_flag == flag0,
          "ENTER_DFU while OFF -> NACK, nothing written");
    C->power_state = LTX_PWR_RUNNING;
    r = rq2(MSP2_LTX_ENTER_DFU, NULL, 0);
    CHECK(r == 10 && resp[2] == '>' && vhw->dfu_entered && C->store.global.dfu_boot_flag == LTX_DFU_FLAG_ENTER,
          "ENTER_DFU while RUNNING -> ACK + 0x5A");

    printf("[M10] SAVE_FLASH writes only when the settings changed\n");
    fresh();
    ltx_model_t *sm = &C->store.models[C->store.global.active_model_idx];
    sm->name[0] ^= 1;
    C->ram_state_dirty = true;
    uint32_t sa0 = vhw->flash_save_attempts;
    uint32_t bs0 = vhw->buzzer_tone_seq;
    r = rq2(MSP2_LTX_SAVE_FLASH, NULL, 0);
    CHECK(r == 10 && resp[8] == 1 && vhw->flash_save_attempts == sa0 + 1 && !C->ram_state_dirty &&
              vhw->buzzer_tone_seq == bs0 + 1,
          "changed -> written once + beep (attempts %u->%u beeps +%u)", sa0, vhw->flash_save_attempts,
          vhw->buzzer_tone_seq - bs0);
    r = rq2(MSP2_LTX_SAVE_FLASH, NULL, 0);
    CHECK(r == 10 && resp[8] == 1 && vhw->flash_save_attempts == sa0 + 1 && vhw->buzzer_tone_seq == bs0 + 1,
          "unchanged -> ok, no write, no beep");
    sm->name[0] ^= 1;
    sm->name[0] ^= 1;
    C->ram_state_dirty = true;
    r = rq2(MSP2_LTX_SAVE_FLASH, NULL, 0);
    CHECK(r == 10 && resp[8] == 1 && vhw->flash_save_attempts == sa0 + 1 && !C->ram_state_dirty &&
              vhw->buzzer_tone_seq == bs0 + 1,
          "changed back -> no write, no beep, unsaved flag cleared");
    uint8_t conn = 1;
    bs0 = vhw->buzzer_tone_seq;
    r = rq2(MSP2_LTX_STATUS, NULL, 0);
    CHECK(r > 9 && vhw->buzzer_tone_seq == bs0, "normal STATUS poll silent");
    r = rq2(MSP2_LTX_STATUS, &conn, 1);
    CHECK(r > 9 && vhw->buzzer_tone_seq == bs0 + 1, "initial connect STATUS([1]) beeps");

    printf("[H8] CALIBRATE via ltx_core_calibration, gated\n");
    fresh();
    uint8_t op;
    op = 2;
    r = rq2(MSP2_LTX_CALIBRATE, &op, 1);
    CHECK(resp[2] == '!' && C->power_state == LTX_PWR_RUNNING, "commit without session -> NACK");
    op = 3;
    r = rq2(MSP2_LTX_CALIBRATE, &op, 1);
    CHECK(resp[2] == '!', "cancel without session -> NACK");
    op = 5;
    r = rq2(MSP2_LTX_CALIBRATE, &op, 1);
    CHECK(resp[2] == '!', "op 5 -> NACK");
    r = rq2(MSP2_LTX_CALIBRATE, NULL, 0);
    CHECK(resp[2] == '!', "no payload -> NACK");
    C->power_state = LTX_PWR_OFF;
    op = 0;
    r = rq2(MSP2_LTX_CALIBRATE, &op, 1);
    CHECK(resp[2] == '!' && C->power_state == LTX_PWR_OFF, "start while OFF -> NACK, stays OFF");
    op = 2;
    r = rq2(MSP2_LTX_CALIBRATE, &op, 1);
    CHECK(resp[2] == '!' && C->power_state == LTX_PWR_OFF,
          "commit while OFF -> NACK, stays OFF (no RUNNING without latch)");
    C->power_state = LTX_PWR_RUNNING;
    op = 0;
    r = rq2(MSP2_LTX_CALIBRATE, &op, 1);
    CHECK(r == 10 && resp[2] == '>' && resp[8] == 1 && C->power_state == LTX_PWR_CALIBRATING,
          "start from RUNNING -> ACK (same reply), CALIBRATING");
    op = 3;
    r = rq2(MSP2_LTX_CALIBRATE, &op, 1);
    CHECK(r == 10 && resp[2] == '>' && C->power_state == LTX_PWR_RUNNING, "cancel during session -> ACK, RUNNING");

    printf("[L8] ELRS_CMD / SIM_CONTROL no fake ACK\n");
    fresh();
    for (unsigned c = 2; c < 12; c++) {
        op = (uint8_t)c;
        r = rq2(MSP2_LTX_ELRS_CMD, &op, 1);
        CHECK(r == 9 && resp[2] == '!', "ELRS_CMD %u -> NACK", c);
    }
    op = 255;
    r = rq2(MSP2_LTX_ELRS_CMD, &op, 1);
    CHECK(resp[2] == '!', "ELRS_CMD 255 -> NACK");
    r = rq2(MSP2_LTX_ELRS_CMD, NULL, 0);
    CHECK(resp[2] == '!', "ELRS_CMD empty -> NACK");
    if (C->int_rf_active) {
        op = 0;
        r = rq2(MSP2_LTX_ELRS_CMD, &op, 1);
        CHECK(r == 10 && resp[2] == '>' && resp[8] == 1, "int bind with internal RF active -> ACK (same reply)");
    }
    uint8_t sim[4] = { 0, 1, 2, 3 };
    r = rq2(MSP2_LTX_SIM_CONTROL, sim, 4);
    CHECK(r == 9 && resp[2] == '!', "SIM_CONTROL -> NACK in the core");
}

static void t_models(void)
{
    printf("[M10] SET_MODEL / SET_GLOBAL validation, index >= 10 NACK\n");
    fresh();
    uint8_t a = C->store.global.active_model_idx;
    ltx_storage_t before = C->store;
    ltx_model_t m = C->store.models[3];
    m.model_id = 10;
    uint16_t r = rq2(MSP2_LTX_SET_MODEL, &m, sizeof m);
    CHECK(r == 9 && resp[2] == '!' && memcmp(&before, &C->store, sizeof before) == 0,
          "SET_MODEL model_id 10 -> NACK, store untouched (active not overwritten)");
    m.model_id = 0xFF;
    r = rq2(MSP2_LTX_SET_MODEL, &m, sizeof m);
    CHECK(resp[2] == '!' && memcmp(&before, &C->store, sizeof before) == 0, "SET_MODEL model_id 0xFF -> NACK");
    m = C->store.models[3];
    m.trims[0] = 32000;
    r = rq2(MSP2_LTX_SET_MODEL, &m, sizeof m);
    CHECK(resp[2] == '!' && C->store.models[3].trims[0] != 32000, "SET_MODEL trim 32000 -> NACK");
    m = C->store.models[3];
    m.switch_cfg[0] = 99;
    r = rq2(MSP2_LTX_SET_MODEL, &m, sizeof m);
    CHECK(resp[2] == '!' && C->store.models[3].switch_cfg[0] != 99, "SET_MODEL switch_cfg 99 -> NACK");
    m = C->store.models[3];
    r = rq2(MSP2_LTX_SET_MODEL, &m, sizeof m - 1);
    CHECK(resp[2] == '!', "SET_MODEL short payload -> NACK");
    m = C->store.models[3];
    m.trims[1] = 120;
    strcpy(m.name, "Plane3");
    r = rq2(MSP2_LTX_SET_MODEL, &m, sizeof m);
    CHECK(r == 10 && resp[2] == '>' && resp[8] == 1 && memcmp(&C->store.models[3], &m, sizeof m) == 0,
          "valid SET_MODEL -> ACK, stored byte-identical");
    /* v2 header is 8 bytes, so one junk byte in front leaves the payload unaligned */
    req[0] = 0x00;
    uint16_t l = v2(req + 1, MSP2_LTX_SET_MODEL, &m, sizeof m);
    r = proc(req, l + 1, 3072);
    CHECK(r == 10 && resp[2] == '>', "SET_MODEL from unaligned buffer offset OK (UBSan clean)");

    ltx_global_t g = C->store.global;
    r = rq2(MSP2_LTX_SET_GLOBAL, &g, sizeof g);
    CHECK(r == 10 && resp[2] == '>' && memcmp(&g, &C->store.global, sizeof g) == 0,
          "SET_GLOBAL round-trip -> ACK, identical");
    before = C->store;
    g.active_model_idx = 99;
    r = rq2(MSP2_LTX_SET_GLOBAL, &g, sizeof g);
    CHECK(resp[2] == '!' && memcmp(&before, &C->store, sizeof before) == 0, "SET_GLOBAL active 99 -> NACK, untouched");
    g = C->store.global;
    memset(g.calib, 0, sizeof g.calib);
    r = rq2(MSP2_LTX_SET_GLOBAL, &g, sizeof g);
    CHECK(resp[2] == '!' && memcmp(&before, &C->store, sizeof before) == 0, "SET_GLOBAL zero calibration -> NACK");
    r = rq2(MSP2_LTX_SET_GLOBAL, &g, sizeof g - 1);
    CHECK(resp[2] == '!', "SET_GLOBAL short -> NACK");

    uint8_t idx = 10;
    r = rq2(MSP2_LTX_GET_MODEL, &idx, 1);
    CHECK(r == 9 && resp[2] == '!', "GET_MODEL 10 -> NACK");
    idx = 0xFF;
    r = rq2(MSP2_LTX_GET_MODEL, &idx, 1);
    CHECK(r == 9 + sizeof(ltx_model_t) && memcmp(resp + 8, &C->store.models[a], sizeof(ltx_model_t)) == 0,
          "GET_MODEL 0xFF -> active (documented)");
    r = rq2(MSP2_LTX_GET_MODEL, NULL, 0);
    CHECK(r == 9 + sizeof(ltx_model_t) && memcmp(resp + 8, &C->store.models[a], sizeof(ltx_model_t)) == 0,
          "GET_MODEL no payload -> active (legacy)");

    printf("[M10/L10] RESET_MODEL\n");
    before = C->store;
    idx = 99;
    r = rq2(MSP2_LTX_RESET_MODEL, &idx, 1);
    CHECK(r == 9 && resp[2] == '!' && memcmp(&before, &C->store, sizeof before) == 0,
          "RESET_MODEL(99) -> NACK, active model NOT wiped");
    idx = 0xFF;
    r = rq2(MSP2_LTX_RESET_MODEL, &idx, 1);
    CHECK(resp[2] == '!' && memcmp(&before, &C->store, sizeof before) == 0, "RESET_MODEL(0xFF) -> NACK");
    uint8_t other = (uint8_t)((a + 1) % LTX_MAX_MODELS);
    C->store.models[other].saved_sw_state[0] = 1;
    uint8_t sw[LTX_NUM_SWITCHES];
    for (int i = 0; i < LTX_NUM_SWITCHES; i++) C->sw_state[i] = (uint8_t)(i % 2 ? 2 : 1);
    memcpy(sw, C->sw_state, sizeof sw);
    r = rq2(MSP2_LTX_RESET_MODEL, &other, 1);
    CHECK(r == 10 && resp[2] == '>' && memcmp(sw, C->sw_state, sizeof sw) == 0,
          "RESET_MODEL(other) leaves live switch state alone");
    r = rq2(MSP2_LTX_RESET_MODEL, &a, 1);
    int same = 1;
    for (int i = 0; i < LTX_NUM_SWITCHES; i++)
        if (C->sw_state[i] != C->store.models[a].saved_sw_state[i]) same = 0;
    CHECK(r == 10 && resp[2] == '>' && same, "RESET_MODEL(active) reloads live switch state from defaults");
}

static void feed_crsf(uint8_t type, const uint8_t *pl, uint8_t plen)
{
    uint8_t f[64];
    f[0] = 0xEA;
    f[1] = (uint8_t)(plen + 2U);
    f[2] = type;
    if (plen > 0) memcpy(&f[3], pl, plen);
    f[3 + plen] = ltx_crc8_d5(&f[2], (uint32_t)(plen + 1U));
    ltx_crsf_parse_frame(C, f, (uint8_t)(plen + 4U));
}

static void t_telem(void)
{
    printf("[M14] CRSF telemetry sensors & MSP2_LTX_TELEMETRY\n");
    fresh();
    uint8_t clear = 1;
    uint16_t r = rq2(MSP2_LTX_TELEMETRY, &clear, 1);
    CHECK(r == 9 + sizeof(ltx_telem_state_t) && resp[2] == '>', "clear telemetry len=%u", r);

    /* 0x14 LINK_STATISTICS */
    uint8_t link[10] = { 55, 62, 99, 8, 1, 7, 3, 58, 98, 7 };
    feed_crsf(0x14, link, 10);
    /* 0x08 BATTERY_SENSOR: 15.8 V, 12.4 A, 420 mAh, 78% */
    uint8_t batt[8] = { 0x00, 158, 0x00, 124, 0x00, 0x01, 0xA4, 78 };
    feed_crsf(0x08, batt, 8);
    /* 0x02 GPS: 14.5995000, 120.9842000, 45.2 km/h, 180.50 deg, 125 m (raw 1125), 11 sats */
    uint8_t gps[15] = { 0x08, 0xB3, 0xC6, 0xA8, 0x48, 0x1C, 0xD3, 0x50, 0x01, 0xC4, 0x46, 0x82, 0x04, 0x65, 11 };
    feed_crsf(0x02, gps, 15);
    /* 0x09 BARO_ALTITUDE: 123.4 m (raw 11234 = 0x2BE2), vario -150 cm/s (0xFF6A) */
    uint8_t baro[4] = { 0x2B, 0xE2, 0xFF, 0x6A };
    feed_crsf(0x09, baro, 4);
    /* 0x1E ATTITUDE: pitch +0.1000 rad, roll -0.2500 rad, yaw +1.5708 rad */
    uint8_t att[6] = { 0x03, 0xE8, 0xF6, 0x3C, 0x3D, 0x5C };
    feed_crsf(0x1E, att, 6);
    /* 0x21 FLIGHT_MODE: "ACRO" */
    const uint8_t fm[5] = { 'A', 'C', 'R', 'O', 0 };
    feed_crsf(0x21, fm, 5);

    r = rq2(MSP2_LTX_TELEMETRY, NULL, 0);
    ltx_telem_state_t t;
    memcpy(&t, resp + 8, sizeof(t));
    uint8_t all_seen = LTX_TELEM_SEEN_LINK | LTX_TELEM_SEEN_BATT | LTX_TELEM_SEEN_GPS | LTX_TELEM_SEEN_VARIO |
                       LTX_TELEM_SEEN_BARO | LTX_TELEM_SEEN_ATTITUDE | LTX_TELEM_SEEN_FM;
    CHECK(r == 9 + sizeof(t) && resp[2] == '>' && t.seen_mask == all_seen && t.rx_frames == 6,
          "all CRSF sensors seen (mask=0x%02X frames=%u)", t.seen_mask, (unsigned)t.rx_frames);
    CHECK(t.uplink_rssi1_dbm == -55 && t.uplink_rssi2_dbm == -62 && t.active_antenna == 1 && t.tx_power_mw == 100,
          "link stats r1=%d r2=%d ant=%u pwr=%u", t.uplink_rssi1_dbm, t.uplink_rssi2_dbm, t.active_antenna,
          t.tx_power_mw);
    CHECK(t.rx_vbat_mv == 15800 && t.rx_curr_da == 124 && t.rx_fuel_mah == 420 && t.rx_batt_pct == 78,
          "battery %u mV %u dA %u mAh %u%%", t.rx_vbat_mv, t.rx_curr_da, (unsigned)t.rx_fuel_mah, t.rx_batt_pct);
    CHECK(t.gps_lat_e7 == 145999528 && t.gps_lon_e7 == 1209848656 && t.gps_gspd_dkmh == 452 &&
              t.gps_hdg_cdeg == 18050 && t.gps_alt_m == 125 && t.gps_sats == 11,
          "gps alt=%d sats=%u", t.gps_alt_m, t.gps_sats);
    CHECK(t.baro_alt_dm == 1234 && t.vspd_cms == -150, "baro=%d vspd=%d", t.baro_alt_dm, t.vspd_cms);
    CHECK(t.pitch_mrad10 == 1000 && t.roll_mrad10 == -2500 && t.yaw_mrad10 == 15708 &&
              strcmp(t.flight_mode, "ACRO") == 0,
          "attitude/fm %d %d %d '%s'", t.pitch_mrad10, t.roll_mrad10, t.yaw_mrad10, t.flight_mode);

    /* Clear resets sensor mask & values while preserving TX/RX names */
    r = rq2(MSP2_LTX_TELEMETRY, &clear, 1);
    memcpy(&t, resp + 8, sizeof(t));
    CHECK(r == 9 + sizeof(t) && t.seen_mask == 0 && t.rx_frames == 0 && t.tx_module_name[0] != '\0',
          "clear resets sensors and keeps device names");
}

int main(void)
{
    signal(SIGALRM, on_alarm);
    C = (ltx_core_t *)malloc(sizeof(ltx_core_t)); /* exact-size heap object for ASan */
    if (!getenv("SKIP_C1")) t_c1();
    t_h1();
    t_h11();
    t_cmds();
    t_models();
    t_telem();
    free(C);
    printf("RESULT: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
