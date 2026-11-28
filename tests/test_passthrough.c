/* Passthrough auto-baud: enter at 115200, follow esptool CHANGE_BAUDRATE, restore 921600 on exit. */
#include <stdio.h>
#include <string.h>
#include "litetx_core.h"
#include "test_hal.h"

static int fails = 0, passes = 0;
#define CHECK(c, msg)                                                       \
    do {                                                                    \
        if (c) {                                                            \
            passes++;                                                       \
            printf("PASS %s\n", msg);                                       \
        } else {                                                            \
            fails++;                                                        \
            printf("FAIL %s (baud=%u)\n", msg, (unsigned)vhw->int_rf_baud); \
        }                                                                   \
    } while (0)
static ltx_virtual_hw_t *vhw;

static void vcp_inject(const uint8_t *d, uint16_t n)
{
    memcpy(&vhw->vcp_rx_buf[vhw->vcp_rx_len], d, n);
    vhw->vcp_rx_len += n;
}

/* SLIP-encode an esptool request: dir 00, cmd, size, chk(4), data */
static uint16_t slip_req(uint8_t cmd, const uint8_t *data, uint16_t dlen, uint8_t *out)
{
    uint8_t raw[64];
    uint16_t r = 0, o = 0;
    raw[r++] = 0x00;
    raw[r++] = cmd;
    raw[r++] = (uint8_t)dlen;
    raw[r++] = (uint8_t)(dlen >> 8);
    raw[r++] = 0;
    raw[r++] = 0;
    raw[r++] = 0;
    raw[r++] = 0;
    memcpy(&raw[r], data, dlen);
    r += dlen;
    out[o++] = 0xC0;
    for (uint16_t i = 0; i < r; i++) {
        if (raw[i] == 0xC0) {
            out[o++] = 0xDB;
            out[o++] = 0xDC;
        } else if (raw[i] == 0xDB) {
            out[o++] = 0xDB;
            out[o++] = 0xDD;
        } else
            out[o++] = raw[i];
    }
    out[o++] = 0xC0;
    return o;
}
static uint16_t change_baud(uint32_t nb, uint8_t *out)
{
    uint8_t d[8] = { (uint8_t)nb, (uint8_t)(nb >> 8), (uint8_t)(nb >> 16), (uint8_t)(nb >> 24), 0, 0, 0, 0 };
    return slip_req(0x0F, d, 8, out);
}

int main(void)
{
    ltx_core_t core;
    vhw = ltx_virtual_get_hw();
    ltx_virt_set_flash_path("test_passthrough_flash.bin");
    remove("test_passthrough_flash.bin");
    ltx_core_init(&core, ltx_target_virtual_t8l_get_hal());
    ltx_virt_set_m_button(true);
    ltx_virt_set_power_button(true);
    ltx_virt_step_ms(&core, 3100, 50);
    ltx_virt_set_power_button(false);
    ltx_virt_set_m_button(false);
    ltx_virt_step_ms(&core, 100, 10);
    CHECK(core.power_state == LTX_PWR_RUNNING && core.usb_mode == LTX_USB_MODE_VCP, "running in VCP");
    CHECK(vhw->int_rf_baud == 921600, "normal CRSF baud 921600");

    CHECK(ltx_core_enter_passthrough(&core), "enter passthrough");
    CHECK(vhw->int_rf_baud == 115200, "passthrough starts at 115200");

    uint8_t pkt[64];
    uint16_t n;
    uint8_t sync[36] = { 0x07, 0x07, 0x12, 0x20 };
    memset(&sync[4], 0x55, 32);
    n = slip_req(0x08, sync, 36, pkt);
    vcp_inject(pkt, n);
    ltx_virt_step_ms(&core, 100, 10);
    CHECK(vhw->int_rf_baud == 115200, "SYNC packet does not change baud");

    n = change_baud(460800, pkt);
    vcp_inject(pkt, n);
    ltx_virt_step_ms(&core, 10, 10);
    CHECK(vhw->int_rf_baud == 115200, "still old baud right after CHANGE_BAUDRATE (ESP replies at old baud)");
    ltx_virt_step_ms(&core, 30, 10);
    CHECK(vhw->int_rf_baud == 460800, "switched to 460800 after ~20 ms");

    /* packet split across two USB reads */
    n = change_baud(921600, pkt);
    vcp_inject(pkt, 5);
    ltx_virt_step_ms(&core, 10, 10);
    vcp_inject(&pkt[5], (uint16_t)(n - 5));
    ltx_virt_step_ms(&core, 40, 10);
    CHECK(vhw->int_rf_baud == 921600, "split packet -> 921600");

    /* SLIP escapes inside the baud value: 0x0001C0DB = 114907 */
    n = change_baud(0x0001C0DBu, pkt);
    vcp_inject(pkt, n);
    ltx_virt_step_ms(&core, 40, 10);
    CHECK(vhw->int_rf_baud == 0x0001C0DBu, "escaped bytes (C0/DB) decoded in baud value");

    /* out-of-range and garbage are ignored */
    n = change_baud(5000000, pkt);
    vcp_inject(pkt, n);
    ltx_virt_step_ms(&core, 40, 10);
    CHECK(vhw->int_rf_baud == 0x0001C0DBu, "out-of-range baud ignored");
    uint8_t junk[40];
    for (int i = 0; i < 40; i++) junk[i] = (uint8_t)(i * 37 + 0x0F);
    vcp_inject(junk, 40);
    ltx_virt_step_ms(&core, 40, 10);
    CHECK(vhw->int_rf_baud == 0x0001C0DBu, "garbage ignored");

    n = change_baud(230400, pkt);
    vcp_inject(pkt, n);
    n = change_baud(1500000, pkt);
    vcp_inject(pkt, n);
    ltx_virt_step_ms(&core, 40, 10);
    CHECK(vhw->int_rf_baud == 1500000, "two requests in one read -> last one applied");

    ltx_core_exit_passthrough(&core);
    ltx_virt_step_ms(&core, 50, 10);
    CHECK(vhw->int_rf_baud == 921600, "exit restores CRSF 921600");

    CHECK(ltx_core_enter_passthrough(&core) || core.power_state != LTX_PWR_RUNNING, "re-enter");
    if (core.power_state == LTX_PWR_PASSTHROUGH) CHECK(vhw->int_rf_baud == 115200, "re-enter starts at 115200");

    /* the virtual USB port in passthrough: MSP requests go to the module unanswered, only exit reaches the radio */
    CHECK(core.power_state == LTX_PWR_PASSTHROUGH, "in passthrough for the VCP exchange");
    uint8_t req[16], rep[512];
    uint16_t rl = ltx_msp2_build_frame('<', MSP2_LTX_STATUS, NULL, 0, req);
    uint32_t frames0 = vhw->int_rf_frame_count;
    n = ltx_virt_vcp_exchange(&core, req, rl, rep, sizeof(rep));
    CHECK(n == 0 && core.power_state == LTX_PWR_PASSTHROUGH, "STATUS in passthrough gets no reply");
    CHECK(vhw->int_rf_frame_count > frames0 && vhw->int_rf_last_tx_len == rl &&
              memcmp(vhw->int_rf_last_tx, req, rl) == 0,
          "STATUS bytes forwarded to the module");
    uint8_t off[2] = { 0, 0 };
    rl = ltx_msp2_build_frame('<', MSP2_LTX_PASSTHROUGH, off, 2, req);
    n = ltx_virt_vcp_exchange(&core, req, rl, rep, sizeof(rep));
    CHECK(core.power_state == LTX_PWR_RUNNING && n == 10 && rep[2] == '>' && rep[8] == 0,
          "exit request answered, passthrough left");
    rl = ltx_msp2_build_frame('<', MSP2_LTX_STATUS, NULL, 0, req);
    n = ltx_virt_vcp_exchange(&core, req, rl, rep, sizeof(rep));
    CHECK(n > 9 && rep[2] == '>', "STATUS answered again after exit");
    printf("RESULT: %d pass, %d fail\n", passes, fails);
    return fails ? 1 : 0;
}
