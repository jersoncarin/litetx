/*
 * This file is part of LiteTX.
 *
 * Copyright (c) 2026 Jerson Carin
 *
 * LiteTX is licensed under the GNU General Public License v2.0 (GPL-2.0).
 * See the LICENSE file in the project root for details.
 */

#include "../include/ltx_internal.h"

/* Only the internal module is wired for passthrough (USART1 PA9/PA10, EN PB13, BOOT PB14) */
bool ltx_core_enter_passthrough(ltx_core_t *core)
{
    if (core->power_state != LTX_PWR_RUNNING || core->usb_mode != LTX_USB_MODE_VCP || !core->int_rf_active) {
        return false;
    }
    core->power_state = LTX_PWR_PASSTHROUGH;
    core->int_rf_active = false; /* no RC frames / discovery while bridged */
    core->sf_rf_override = false;
    core->rf_restore_pending = false;
    core->elrs_pending_cmd = 0;
    core->elrs_lua.scan_state = LTX_ELRS_SCAN_IDLE;
    ltx_reset_link(core);
    ltx_reset_crsf_rx(core);
    core->pt_exit_len = 0;
    core->pt_pwr_held = false;
    core->pwr_btn_released_since_boot = !core->btn_pwr_down;
    core->pt_slip_len = 0;
    core->pt_slip_in = false;
    core->pt_slip_esc = false;
    core->pt_baud_pending = 0;
    core->pt_baud = LTX_PT_BAUD_DEFAULT;

    ltx_int_rf_power(core, true);
    core->elrs_tx_quiet_active = false;
    core->hal->int_rf_set_baud(LTX_PT_BAUD_DEFAULT);
    if (core->hal->int_rf_enter_bootloader) core->hal->int_rf_enter_bootloader();
    ltx_beep_set_reason(core, LTX_BEEP_SRC_ELRS);
    ltx_beep_normal(core, LTX_BEEP_MS);
    return true;
}

void ltx_core_exit_passthrough(ltx_core_t *core)
{
    if (core->power_state != LTX_PWR_PASSTHROUGH) return;
    core->power_state = LTX_PWR_RUNNING;
    core->pt_baud_pending = 0;
    core->hal->int_rf_set_baud(LTX_INT_CRSF_BAUD);
    ltx_reset_link(core);
    ltx_reset_crsf_rx(core);
    if (core->hal->int_rf_exit_bootloader) {
        core->hal->int_rf_exit_bootloader();
        core->int_rf_powered = true;
        core->elrs_tx_quiet_active = true;
        core->elrs_tx_ready_ms = core->hal->millis() + LTX_ELRS_TX_QUIET_MS;
        ltx_apply_rf(core);
    } else {
        /* no HAL hook: release BOOT (GPIO0 high), power-cycle and re-power later */
        core->hal->gpio_write(LTX_PIN_INT_ELRS_BOOT, true);
        ltx_int_rf_power(core, false);
        core->int_rf_active = false;
        core->elrs_lua.scan_state = LTX_ELRS_SCAN_IDLE;
        core->rf_restore_pending = true;
        core->rf_restore_ms = core->hal->millis() + LTX_RF_RESTART_DELAY_MS;
    }
    ltx_rearm_buttons(core);
    ltx_beep_set_reason(core, LTX_BEEP_SRC_ELRS);
    ltx_beep_normal(core, LTX_BEEP_MS);
}

void ltx_passthrough_tick(ltx_core_t *core, uint32_t now_ms)
{
    uint8_t buf[256];
    bool exit_req = false;

    uint16_t n = core->hal->usb_vcp_recv(buf, sizeof(buf));
    if (n > sizeof(buf)) n = sizeof(buf);
    if (n > 0) {
        core->hal->int_rf_send(buf, n);
        for (uint16_t i = 0; i < n; i++) {
            if (ltx_pt_sniff_exit(core, buf[i])) exit_req = true;
            uint32_t nb = ltx_pt_sniff_change_baud(core, buf[i]);
            if (nb != 0) {
                /* Defer baud switch so the ESP reply finishes at the old baud. */
                core->pt_baud_pending = nb;
                core->pt_baud_at_ms = now_ms + LTX_PT_BAUD_SWITCH_DELAY_MS;
            }
        }
    }
    if (core->pt_baud_pending != 0 && (int32_t)(now_ms - core->pt_baud_at_ms) >= 0) {
        core->pt_baud = core->pt_baud_pending;
        core->pt_baud_pending = 0;
        core->hal->int_rf_set_baud(core->pt_baud);
    }
    n = core->hal->int_rf_recv(buf, sizeof(buf));
    if (n > sizeof(buf)) n = sizeof(buf);
    if (n > 0) core->hal->usb_vcp_send(buf, n);

    if (exit_req) {
        ltx_core_exit_passthrough(core);
        uint8_t resp = 0;
        uint8_t out[16];
        uint16_t olen = ltx_msp2_build_frame('>', MSP2_LTX_PASSTHROUGH, &resp, 1, out);
        core->hal->usb_vcp_send(out, olen);
        return;
    }

    /* Power long-press also leaves passthrough */
    if (!core->btn_pwr_down) {
        core->pwr_btn_released_since_boot = true;
        core->pt_pwr_held = false;
    } else if (core->pwr_btn_released_since_boot) {
        if (!core->pt_pwr_held) {
            core->pt_pwr_held = true;
            core->pt_pwr_start_ms = now_ms;
        } else if (now_ms - core->pt_pwr_start_ms >= LTX_PASSTHROUGH_EXIT_HOLD_MS) {
            core->pt_pwr_held = false;
            ltx_core_exit_passthrough(core);
        }
    }
}

/* Spots the MSPv2 "passthrough off" request ($X< 0x4C0B, len 1/2, payload[0] = 0) in the
 * raw stream */
bool ltx_pt_sniff_exit(ltx_core_t *core, uint8_t byte)
{
    if (core->pt_exit_len >= sizeof(core->pt_exit_win)) {
        memmove(core->pt_exit_win, &core->pt_exit_win[1], sizeof(core->pt_exit_win) - 1U);
        core->pt_exit_len = (uint8_t)(sizeof(core->pt_exit_win) - 1U);
    }
    core->pt_exit_win[core->pt_exit_len++] = byte;
    for (uint8_t flen = 10; flen <= 11; flen++) {
        if (core->pt_exit_len < flen) continue;
        const uint8_t *f = &core->pt_exit_win[core->pt_exit_len - flen];
        uint8_t plen = (uint8_t)(flen - 9U);
        uint16_t cmd = (uint16_t)(f[4] | (f[5] << 8));
        if (f[0] == '$' && f[1] == 'X' && f[2] == '<' && cmd == MSP2_LTX_PASSTHROUGH && f[6] == plen && f[7] == 0 &&
            f[8] == 0 && ltx_crc8_d5(&f[3], (uint32_t)(5U + plen)) == f[flen - 1U]) {
            core->pt_exit_len = 0;
            return true;
        }
    }
    return false;
}

/* Watches the esptool SLIP stream for CHANGE_BAUDRATE and returns the new baud, or 0:
 *   C0 | 00 | 0F | size u16 | checksum u32 | new_baud u32 | old_baud u32 | C0
 * (DB DC = C0, DB DD = DB) */
uint32_t ltx_pt_sniff_change_baud(ltx_core_t *core, uint8_t byte)
{
    if (byte == 0xC0) {
        uint32_t baud = 0;
        if (core->pt_slip_in && core->pt_slip_len >= 12 && core->pt_slip_buf[0] == 0x00 &&
            core->pt_slip_buf[1] == 0x0F && (uint16_t)(core->pt_slip_buf[2] | (core->pt_slip_buf[3] << 8)) >= 4U) {
            baud = (uint32_t)core->pt_slip_buf[8] | ((uint32_t)core->pt_slip_buf[9] << 8) |
                   ((uint32_t)core->pt_slip_buf[10] << 16) | ((uint32_t)core->pt_slip_buf[11] << 24);
            if (baud < LTX_PT_BAUD_MIN || baud > LTX_PT_BAUD_MAX) baud = 0;
        }
        /* a 0xC0 ends one packet and may start the next one */
        core->pt_slip_in = true;
        core->pt_slip_len = 0;
        core->pt_slip_esc = false;
        return baud;
    }
    if (!core->pt_slip_in) return 0;
    if (core->pt_slip_esc) {
        core->pt_slip_esc = false;
        if (byte == 0xDC)
            byte = 0xC0;
        else if (byte == 0xDD)
            byte = 0xDB;
        else {
            core->pt_slip_in = false;
            return 0;
        } /* invalid escape: resync on next 0xC0 */
    } else if (byte == 0xDB) {
        core->pt_slip_esc = true;
        return 0;
    }
    if (core->pt_slip_len < sizeof(core->pt_slip_buf)) {
        core->pt_slip_buf[core->pt_slip_len] = byte;
    }
    if (core->pt_slip_len < 0xFFU) core->pt_slip_len++;
    return 0;
}
