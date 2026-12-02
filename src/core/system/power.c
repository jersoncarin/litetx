/*
 * This file is part of LiteTX.
 *
 * Copyright (c) 2026 Jerson Carin
 *
 * LiteTX is licensed under the GNU General Public License v2.0 (GPL-2.0).
 * See the LICENSE file in the project root for details.
 */

#include "../include/ltx_internal.h"

void ltx_power_off(ltx_core_t *core)
{
    ltx_save_if_changed(core);

    core->power_state = LTX_PWR_OFF;
    core->usb_mode = LTX_USB_MODE_OFF;
    core->power_led_countdown = 0;
    core->chg_seen = false;
    core->off_idle_start_ms = core->hal->millis();
    core->int_rf_active = false;
    core->rf_force_on = false;
    core->sf_rf_override = false;
    core->rf_restore_pending = false;
    core->pwr_btn_wait_release = true;
    core->lowbat_below = false;
    core->lowbat_active = false;
    core->beep_seq_left = 0;
    core->startup_warn_pending = false;
    core->rf_link_seen = false;
    core->rf_lost_active = false;
    core->finder_on = false;
    core->finder_sf = false;
    core->finder_active = false;
    core->elrs_pending_cmd = 0;
    core->elrs_ready_beeped = false;
    core->elrs_lua.scan_state = LTX_ELRS_SCAN_IDLE;
    ltx_cal_reset_capture(core);
    ltx_reset_link(core);
    ltx_reset_crsf_rx(core);
    ltx_rc_sync_reset(core);

    ltx_int_rf_power(core, false);
    core->hal->usb_set_mode(LTX_USB_MODE_OFF);
    core->hal->gpio_write(LTX_PIN_PWR_HOLD, false);
    /* Power is still held, so the MCU stays up long enough to play this */
    ltx_beep_set_reason(core, LTX_BEEP_SRC_SYSTEM);
    ltx_beep_normal(core, LTX_BEEP_MS);
}

static void enter_running_from_boot(ltx_core_t *core)
{
    core->power_state = LTX_PWR_RUNNING;
    core->power_led_countdown = 4;
    core->btn_m_toggle_state = 0;
    core->btn_pwr_toggle_state = 0;
    ltx_rearm_buttons(core); /* the Power button is still held: must be released first */
    core->sw_prime = true;
    memset(core->mix_slow_state, 0, sizeof(core->mix_slow_state));
    memset(core->mix_slow_q, 0, sizeof(core->mix_slow_q));
    memset(core->mix_prev_val, 0, sizeof(core->mix_prev_val));
    memset(core->ch_mix_prev, 0, sizeof(core->ch_mix_prev));
    memset(core->ls_state, 0, sizeof(core->ls_state));
    memset(core->ls_sticky_prev_set, 0, sizeof(core->ls_sticky_prev_set));
    memset(core->ls_sticky_prev_rst, 0, sizeof(core->ls_sticky_prev_rst));
    memset(core->sf_prev_active, 0, sizeof(core->sf_prev_active));

    core->hal->gpio_write(LTX_PIN_PWR_HOLD, true);
    core->hal->usb_set_mode(core->usb_mode);
    ltx_apply_rf(core);
    ltx_startup_warnings_arm(core);
    ltx_beep_set_reason(core, LTX_BEEP_SRC_SYSTEM);
    ltx_beep_normal(core, LTX_BEEP_MS);
}

/* Holding Power: 4 LEDs count up 1..4 to power on */
static void turning_on(ltx_core_t *core, uint32_t now_ms, uint16_t hold_ms)
{
    if (!core->btn_pwr_down) {
        core->power_state = LTX_PWR_OFF;
        core->power_led_countdown = 0;
        core->usb_mode = LTX_USB_MODE_OFF;
        core->chg_seen = false;
        core->off_idle_start_ms = now_ms;
        ltx_int_rf_power(core, false);
        core->hal->gpio_write(LTX_PIN_PWR_HOLD, false);
        return;
    }
    uint32_t elapsed = now_ms - core->power_hold_start_ms;
    uint32_t quarter = hold_ms / 4U;
    uint8_t leds_lit = (uint8_t)ltx_clamp_i32((int32_t)(elapsed / quarter) + 1, 1, 4);
    if (leds_lit != core->power_led_countdown) {
        core->power_led_countdown = leds_lit;
    }

    /* Hold M during power-on for USB VCP; otherwise HID joystick. */
    core->usb_mode = core->btn_m_down ? LTX_USB_MODE_VCP : LTX_USB_MODE_HID;

    if (elapsed >= hold_ms) {
        enter_running_from_boot(core);
    }
}

/* Holding Power: 4 LEDs count down 4..0 to power off; releasing early cancels */
static void turning_off(ltx_core_t *core, uint32_t now_ms, uint16_t hold_ms)
{
    if (!core->btn_pwr_down) {
        core->power_state = LTX_PWR_RUNNING;
        ltx_rearm_buttons(core);
        return;
    }
    uint32_t elapsed = now_ms - core->power_hold_start_ms;
    uint32_t quarter = hold_ms / 4U;
    int32_t rem_leds = 4 - (int32_t)(elapsed / quarter);
    uint8_t leds_lit = (uint8_t)ltx_clamp_i32(rem_leds, 0, 4);
    if (leds_lit != core->power_led_countdown) {
        core->power_led_countdown = leds_lit;
    }
    if (elapsed >= hold_ms) {
        ltx_power_off(core);
    }
}

void ltx_power_tick(ltx_core_t *core, uint32_t now_ms)
{
    uint16_t pwr_hold_target = core->store.global.buttons.power_hold_ms;
    if (pwr_hold_target < 1500U || pwr_hold_target > 5000U) {
        pwr_hold_target = LTX_POWER_ON_HOLD_MS;
    }

    switch (core->power_state) {
    case LTX_PWR_OFF:
        if (!core->btn_pwr_down) {
            core->pwr_btn_wait_release = false;
        } else if (!core->pwr_btn_wait_release) {
            core->power_state = LTX_PWR_TURNING_ON;
            core->power_hold_start_ms = now_ms;
            core->power_led_countdown = 1;
            core->usb_mode = core->btn_m_down ? LTX_USB_MODE_VCP : LTX_USB_MODE_HID;
            /* Power the ELRS module early so it boots while Power is being held */
            if (core->store.global.rf_off == 0U) ltx_int_rf_power(core, true);
        }
        break;
    case LTX_PWR_TURNING_ON:  turning_on(core, now_ms, pwr_hold_target); break;
    case LTX_PWR_TURNING_OFF: turning_off(core, now_ms, pwr_hold_target); break;
    case LTX_PWR_CALIBRATING:
        ltx_calibration_tick(core);
        if (core->power_state == LTX_PWR_CALIBRATING) {
            ltx_buttons_running_tick(core, now_ms); /* only the calibration actions run here */
        }
        break;
    case LTX_PWR_PASSTHROUGH:
        ltx_passthrough_tick(core, now_ms);
        if (core->power_state == LTX_PWR_PASSTHROUGH) {
            ltx_buttons_running_tick(core, now_ms); /* only the passthrough action runs here */
        }
        break;
    case LTX_PWR_RUNNING: ltx_buttons_running_tick(core, now_ms); break;
    default:              break;
    }
}
