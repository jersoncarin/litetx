/*
 * This file is part of LiteTX.
 *
 * Copyright (c) 2026 Jerson Carin
 *
 * LiteTX is licensed under the GNU General Public License v2.0 (GPL-2.0).
 * See the LICENSE file in the project root for details.
 */

#include "../include/ltx_internal.h"

#define LTX_PWR_OFF_START_MS 500U

/* Trackers restart; a button still held must be released before it acts again */
void ltx_rearm_buttons(ltx_core_t *core)
{
    memset(&core->btn_pwr_tracker, 0, sizeof(core->btn_pwr_tracker));
    memset(&core->btn_m_tracker, 0, sizeof(core->btn_m_tracker));
    core->pwr_btn_released_since_boot = !core->btn_pwr_down;
    core->m_btn_released_since_boot = !core->btn_m_down;
}

/* Returns true when a Power hold started the power-off countdown */
static bool power_button(ltx_core_t *core, const ltx_button_cfg_t *bc, uint8_t st0, uint32_t now_ms)
{
    ltx_btn_tracker_t *pt = &core->btn_pwr_tracker;
    ltx_btn_tracker_t *mt = &core->btn_m_tracker;

    if (core->btn_pwr_down && !pt->prev_down) {
        pt->press_start_ms = now_ms;
        pt->long_fired = false;
        pt->combo = core->btn_m_down;
        if (pt->combo) {
            pt->waiting_second_click = false;
            mt->waiting_second_click = false;
        }
    } else if (core->btn_pwr_down && pt->prev_down) {
        if (core->btn_m_down) {
            pt->combo = true;
            pt->waiting_second_click = false;
            mt->waiting_second_click = false;
        }
        uint32_t held = now_ms - pt->press_start_ms;
        if (!pt->combo && held >= LTX_PWR_OFF_START_MS && core->power_state == LTX_PWR_RUNNING) {
            /* the power-off countdown is timed from the press start */
            pt->waiting_second_click = false;
            pt->prev_down = true;
            core->power_state = LTX_PWR_TURNING_OFF;
            core->power_hold_start_ms = pt->press_start_ms;
            core->power_led_countdown = 4;
            return true;
        }
    } else if (!core->btn_pwr_down && pt->prev_down) {
        uint32_t held = now_ms - pt->press_start_ms;
        if (pt->combo) {
            mt->combo = true;
            pt->waiting_second_click = false;
            mt->waiting_second_click = false;
            if (held < LTX_PWR_OFF_START_MS) {
                ltx_button_action(core, bc->combo_m_plus_pwr);
            }
        } else if (held < LTX_PWR_OFF_START_MS) {
            if (pt->waiting_second_click) {
                pt->waiting_second_click = false;
                ltx_button_action(core, bc->pwr_double_click);
            } else if (bc->pwr_double_click == LTX_BTN_ACT_NONE) {
                core->btn_pwr_toggle_state = core->btn_pwr_toggle_state ? 0 : 1;
                ltx_button_action(core, bc->pwr_short_click);
            } else {
                pt->waiting_second_click = true;
                pt->release_ms = now_ms;
            }
        }
    }
    if (core->power_state != st0) return true;
    pt->prev_down = core->btn_pwr_down;
    if (pt->waiting_second_click && !core->btn_pwr_down && (now_ms - pt->release_ms) > LTX_BTN_DOUBLE_CLICK_MS) {
        pt->waiting_second_click = false;
        core->btn_pwr_toggle_state = core->btn_pwr_toggle_state ? 0 : 1;
        ltx_button_action(core, bc->pwr_short_click);
    }
    return false;
}

static void m_button(ltx_core_t *core, const ltx_button_cfg_t *bc, bool both, uint8_t st0, uint32_t now_ms)
{
    ltx_btn_tracker_t *mt = &core->btn_m_tracker;
    ltx_btn_tracker_t *pt = &core->btn_pwr_tracker;
    uint16_t m_hold_target = bc->m_hold_ms;
    if (m_hold_target < 500U || m_hold_target > 15000U) m_hold_target = 2000U;

    if (core->btn_m_down && !mt->prev_down) {
        mt->press_start_ms = now_ms;
        mt->long_fired = false;
        mt->combo = core->btn_pwr_down;
        if (mt->combo) {
            mt->waiting_second_click = false;
            pt->waiting_second_click = false;
        }
    } else if (core->btn_m_down && mt->prev_down) {
        if (both) {
            mt->combo = true;
            mt->waiting_second_click = false;
            pt->waiting_second_click = false;
        }
        if (!mt->long_fired && !mt->combo && (now_ms - mt->press_start_ms >= m_hold_target)) {
            mt->long_fired = true;
            mt->waiting_second_click = false;
            ltx_button_action(core, bc->m_long_hold);
            if (core->power_state != st0) return;
        }
    } else if (!core->btn_m_down && mt->prev_down) {
        if (!mt->long_fired && !mt->combo) {
            if (mt->waiting_second_click) {
                mt->waiting_second_click = false;
                ltx_button_action(core, bc->m_double_click);
                if (core->power_state != st0) return;
            } else if (bc->m_double_click == LTX_BTN_ACT_NONE) {
                ltx_button_action(core, bc->m_short_click);
                if (core->power_state != st0) return;
            } else {
                mt->waiting_second_click = true;
                mt->release_ms = now_ms;
            }
        }
    }
    if (core->power_state != st0) return;
    mt->prev_down = core->btn_m_down;
    if (mt->waiting_second_click && !core->btn_m_down && (now_ms - mt->release_ms) > LTX_BTN_DOUBLE_CLICK_MS) {
        mt->waiting_second_click = false;
        ltx_button_action(core, bc->m_short_click);
    }
}

/* A single click waits out the double-click window, unless no double-click action is set.
 * A press overlapping the other button is a combo: no single, long or power-off, just one
 * combo action on release. */
void ltx_buttons_running_tick(ltx_core_t *core, uint32_t now_ms)
{
    const ltx_button_cfg_t *bc = &core->store.global.buttons;
    uint8_t st0 = (uint8_t)core->power_state; /* an action that changes state ends this tick */

    if (!core->btn_pwr_down) core->pwr_btn_released_since_boot = true;
    if (!core->btn_m_down) core->m_btn_released_since_boot = true;

    bool both = core->btn_pwr_down && core->btn_m_down;

    if (core->pwr_btn_released_since_boot) {
        if (power_button(core, bc, st0, now_ms)) return;
    }
    if (core->power_state != st0) return;

    if (core->m_btn_released_since_boot) {
        m_button(core, bc, both, st0, now_ms);
    }
}

static void elrs_action(ltx_core_t *core, bool wifi)
{
    if (!ltx_elrs_command(core, wifi ? 1U : 0U)) {
        ltx_beep_set_reason(core, LTX_BEEP_SRC_ELRS_ERROR);
        ltx_beep_error(core);
    }
}

void ltx_button_action(ltx_core_t *core, uint8_t action)
{
    if (core->power_state == LTX_PWR_CALIBRATING) {
        if (action == LTX_BTN_ACT_CALIB_START && !core->cal_sampling) {
            ltx_core_calibration(core, 1); /* sample the centred sticks, then save */
            core->cal_commit_pending = true;
        } else if (action == LTX_BTN_ACT_CALIB_CANCEL) {
            ltx_core_calibration(core, 3);
        }
        return;
    }
    if (core->power_state == LTX_PWR_PASSTHROUGH) {
        if (action == LTX_BTN_ACT_PASSTHROUGH) ltx_core_exit_passthrough(core); /* the only action while bridged */
        return;
    }
    switch (action) {
    case LTX_BTN_ACT_PASSTHROUGH:
        if (ltx_core_enter_passthrough(core)) {
            ltx_rearm_buttons(core); /* the press that entered must not also exit */
        } else {
            ltx_beep_set_reason(core, LTX_BEEP_SRC_ELRS_ERROR);
            ltx_beep_error(core); /* needs USB VCP mode (M held at power-on) */
        }
        break;
    case LTX_BTN_ACT_DFU:        ltx_core_enter_dfu(core); break;
    case LTX_BTN_ACT_NEXT_MODEL: {
        uint8_t next = (uint8_t)((core->store.global.active_model_idx + 1U) % LTX_MAX_MODELS);
        ltx_core_select_model(core, next);
        break;
    }
    case LTX_BTN_ACT_PREV_MODEL: {
        uint8_t prev = (uint8_t)((core->store.global.active_model_idx + LTX_MAX_MODELS - 1U) % LTX_MAX_MODELS);
        ltx_core_select_model(core, prev);
        break;
    }
    case LTX_BTN_ACT_ELRS_BIND:   elrs_action(core, false); break;
    case LTX_BTN_ACT_ELRS_WIFI:   elrs_action(core, true); break;
    case LTX_BTN_ACT_CALIB_START: ltx_core_calibration(core, 0); break;
    case LTX_BTN_ACT_MUTE_BUZZER:
        core->store.global.buzzer.enabled = core->store.global.buzzer.enabled ? 0 : 1;
        core->ram_state_dirty = true;
        if (core->store.global.buzzer.enabled) {
            ltx_beep_set_reason(core, LTX_BEEP_SRC_BUTTON);
            ltx_beep_normal(core, LTX_BEEP_MS);
        } else {
            core->hal->buzzer_stop();
            core->buzzer_active_freq = 0;
        }
        break;
    case LTX_BTN_ACT_TOGGLE_BTN_CH:
        core->btn_m_toggle_state = core->btn_m_toggle_state ? 0 : 1;
        ltx_beep_set_reason(core, LTX_BEEP_SRC_BUTTON);
        ltx_beep_normal(core, LTX_BEEP_MS);
        break;
    case LTX_BTN_ACT_CALIB_RESET: ltx_core_calibration(core, 4); break;
    case LTX_BTN_ACT_ELRS_FINDER:
        if (!ltx_finder_set(core, !core->finder_on)) {
            ltx_beep_set_reason(core, LTX_BEEP_SRC_ELRS_ERROR);
            ltx_beep_error(core);
        }
        break;
    case LTX_BTN_ACT_TOGGLE_RF:
        core->store.global.rf_off = core->store.global.rf_off ? 0 : 1;
        core->ram_state_dirty = true;
        ltx_apply_rf(core);
        ltx_beep_set_reason(core, LTX_BEEP_SRC_BUTTON);
        ltx_beep_normal(core, LTX_BEEP_MS);
        break;
    case LTX_BTN_ACT_SAVE_GPS: {
        bool gps_ok = ((core->telem.seen_mask & LTX_TELEM_SEEN_GPS) != 0U) &&
                      (core->telem.gps_lat_e7 != 0 || core->telem.gps_lon_e7 != 0) &&
                      core->telem.gps_lat_e7 >= -900000000 && core->telem.gps_lat_e7 <= 900000000 &&
                      core->telem.gps_lon_e7 >= -1800000000 && core->telem.gps_lon_e7 <= 1800000000;
        if (gps_ok) {
            ltx_saved_gps_t *sg = &core->store.global.saved_gps;
            sg->valid = 1U;
            sg->lat_e7 = core->telem.gps_lat_e7;
            sg->lon_e7 = core->telem.gps_lon_e7;
            sg->alt_m = core->telem.gps_alt_m;
            sg->sats = core->telem.gps_sats;
            core->ram_state_dirty = true;
            ltx_beep_set_reason(core, LTX_BEEP_SRC_BUTTON);
            ltx_beep_sequence(core, core->store.global.buzzer.default_freq_hz, 2U);
        } else {
            ltx_beep_set_reason(core, LTX_BEEP_SRC_ELRS_ERROR);
            ltx_beep_error(core);
        }
        break;
    }
    case LTX_BTN_ACT_LED_MODE: {
        uint8_t mode = (uint8_t)((core->store.global.led_mode + 1U) % LTX_LED_MODE_COUNT);
        core->store.global.led_mode = mode;
        core->ram_state_dirty = true;
        core->led_mode_show_until_ms = core->hal->millis() + LTX_LED_MODE_SHOW_MS;
        if (core->led_mode_show_until_ms == 0U) core->led_mode_show_until_ms = 1U; /* 0 = off */
        ltx_beep_set_reason(core, LTX_BEEP_SRC_BUTTON);
        ltx_beep_normal(core, LTX_BEEP_MS);
        break;
    }
    default: break;
    }
}
