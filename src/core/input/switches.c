/*
 * This file is part of LiteTX.
 *
 * Copyright (c) 2026 Jerson Carin
 *
 * LiteTX is licensed under the GNU General Public License v2.0 (GPL-2.0).
 * See the LICENSE file in the project root for details.
 */

#include "../include/ltx_internal.h"

/* SB/SC are 3-position levers (3POS unless set to 2POS). SE latches physically, so always
 * 2POS. SA/SD are push buttons: lever or invalid configs act as momentary. */
uint8_t ltx_effective_sw_cfg(int i, uint8_t cfg)
{
    bool lever = (i == 1 || i == 2);
    if (lever) {
        return (cfg == LTX_SW_CFG_2POS) ? (uint8_t)LTX_SW_CFG_2POS : (uint8_t)LTX_SW_CFG_3POS;
    }
    if (i == LTX_SW_IDX_SE) {
        return LTX_SW_CFG_2POS;
    }
    if (cfg == LTX_SW_CFG_2POS || cfg == LTX_SW_CFG_3POS || cfg > LTX_SW_CFG_DOUBLE_CLICK) {
        return LTX_SW_CFG_MOMENTARY;
    }
    return cfg;
}

bool ltx_sw_cfg_is_toggle(uint8_t eff_cfg)
{
    return eff_cfg == LTX_SW_CFG_TOGGLE_CLICK || eff_cfg == LTX_SW_CFG_TOGGLE_HOLD ||
           eff_cfg == LTX_SW_CFG_DOUBLE_CLICK;
}

/* Toggle latches change RAM only; they reach flash on clean power-off */
static void toggle_latch(ltx_core_t *core, ltx_model_t *m, int i)
{
    core->sw_state[i] = core->sw_state[i] ? 0 : 1;
    m->saved_sw_state[i] = core->sw_state[i];
    core->ram_state_dirty = true;
}

/* Latching switch beep: twice when turning on, once when turning off. */
static void toggle_beep(ltx_core_t *core, bool on, bool beep_on)
{
    if (!beep_on) return;
    ltx_beep_set_reason(core, LTX_BEEP_SRC_SWITCH);
    ltx_beep_sequence(core, core->store.global.buzzer.default_freq_hz, on ? 2 : 1);
}

void ltx_scan_switches(ltx_core_t *core, ltx_model_t *m, uint32_t now_ms)
{
    bool beep_on = core->store.global.buzzer.switch_beep != 0;
    bool prime = core->sw_prime;
    core->sw_prime = false;

    for (int i = 0; i < LTX_NUM_SWITCHES; i++) {
        uint8_t cfg = ltx_effective_sw_cfg(i, m->switch_cfg[i]);
        uint8_t phys = core->sw_phys[i];
        ltx_btn_tracker_t *tr = &core->sw_trackers[i];
        bool pressed = (phys != 0);

        if (prime) {
            /* Power-on or model change: levers just follow, and a toggle already held only
             * acts after it is released and pressed again */
            tr->prev_down = pressed;
            tr->long_fired = pressed;
            tr->waiting_second_click = false;
            if (cfg == LTX_SW_CFG_3POS)
                core->sw_state[i] = phys;
            else if (!ltx_sw_cfg_is_toggle(cfg))
                core->sw_state[i] = pressed ? 1 : 0;
            continue;
        }

        if (cfg == LTX_SW_CFG_3POS) {
            core->sw_state[i] = phys;
        } else if (cfg == LTX_SW_CFG_2POS || cfg == LTX_SW_CFG_MOMENTARY) {
            /* 2POS lever: up = 0, mid/down = 1. Momentary: one beep per press */
            uint8_t next = pressed ? 1 : 0;
            if (core->sw_state[i] != next) {
                core->sw_state[i] = next;
                if (cfg == LTX_SW_CFG_MOMENTARY && next && beep_on) {
                    ltx_beep_set_reason(core, LTX_BEEP_SRC_SWITCH);
                    ltx_beep_normal(core, LTX_BEEP_MS);
                }
            }
        } else if (cfg == LTX_SW_CFG_TOGGLE_CLICK) {
            if (pressed && !tr->prev_down) {
                toggle_latch(core, m, i);
                toggle_beep(core, core->sw_state[i] != 0, beep_on);
            }
        } else if (cfg == LTX_SW_CFG_TOGGLE_HOLD) {
            if (pressed && !tr->prev_down) {
                tr->press_start_ms = now_ms;
                tr->long_fired = false;
            } else if (pressed && !tr->long_fired && (now_ms - tr->press_start_ms >= 1000U)) {
                tr->long_fired = true;
                toggle_latch(core, m, i);
                toggle_beep(core, core->sw_state[i] != 0, beep_on);
            }
        } else if (cfg == LTX_SW_CFG_DOUBLE_CLICK) {
            if (pressed && !tr->prev_down) {
                tr->press_start_ms = now_ms;
                if (tr->waiting_second_click && (now_ms - tr->release_ms <= 500U)) {
                    tr->waiting_second_click = false;
                    toggle_latch(core, m, i);
                    toggle_beep(core, core->sw_state[i] != 0, beep_on);
                } else {
                    tr->waiting_second_click = true;
                    tr->release_ms = now_ms;
                }
            } else if (!pressed && tr->prev_down) {
                if (tr->waiting_second_click && (now_ms - tr->press_start_ms) < LTX_DOUBLE_CLICK_MS) {
                    tr->release_ms = now_ms;
                } else {
                    tr->waiting_second_click = false;
                }
            }
        }
        tr->prev_down = pressed;
    }
}

static uint8_t debounce(ltx_debounce_t *d, uint8_t raw, uint32_t now_ms, bool prime)
{
    if (prime) {
        d->stable = raw;
        d->raw = raw;
        d->change_ms = now_ms;
        return raw;
    }
    if (raw != d->raw) {
        d->raw = raw;
        d->change_ms = now_ms;
    } else if (raw != d->stable && (now_ms - d->change_ms) >= LTX_DEBOUNCE_MS) {
        d->stable = raw;
    }
    return d->stable;
}

/* Buttons and switches are active-low (pull-ups on the T8L) */
void ltx_read_digital_inputs(ltx_core_t *core, uint32_t now_ms)
{
    const ltx_hal_t *h = core->hal;
    bool prime = !core->inputs_primed;
    core->inputs_primed = true;

    core->btn_m_down = debounce(&core->db_btn_m, h->gpio_read(LTX_PIN_BTN_M) ? 0U : 1U, now_ms, prime) != 0U;
    core->btn_pwr_down = debounce(&core->db_btn_pwr, h->gpio_read(LTX_PIN_BTN_PWR) ? 0U : 1U, now_ms, prime) != 0U;

    bool sa_low = !h->gpio_read(LTX_PIN_SW_SA);
    bool sb_a_low = !h->gpio_read(LTX_PIN_SW_SB_A);
    bool sb_b_low = !h->gpio_read(LTX_PIN_SW_SB_B);
    bool sc_a_low = !h->gpio_read(LTX_PIN_SW_SC_A);
    bool sc_b_low = !h->gpio_read(LTX_PIN_SW_SC_B);
    bool sd_low = !h->gpio_read(LTX_PIN_SW_SD);
    bool se_low = !h->gpio_read(LTX_PIN_SW_SE);
    uint8_t raw[LTX_NUM_SWITCHES];
    raw[0] = sa_low ? 1 : 0;
    raw[1] = sb_a_low ? 0 : (sb_b_low ? 2 : 1);
    raw[2] = sc_a_low ? 0 : (sc_b_low ? 2 : 1);
    raw[3] = sd_low ? 1 : 0;
    raw[4] = se_low ? 1 : 0;
    for (int i = 0; i < LTX_NUM_SWITCHES; i++) {
        core->sw_phys[i] = debounce(&core->db_sw[i], raw[i], now_ms, prime);
    }
}
