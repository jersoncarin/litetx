/*
 * This file is part of LiteTX.
 *
 * Copyright (c) 2026 Jerson Carin
 *
 * LiteTX is licensed under the GNU General Public License v2.0 (GPL-2.0).
 * See the LICENSE file in the project root for details.
 */

#include "../include/ltx_internal.h"

void ltx_beep_set_reason(ltx_core_t *core, uint8_t reason)
{
    core->last_beep_reason = reason;
}

void ltx_core_beep(ltx_core_t *core, uint16_t freq_hz, uint16_t duration_ms)
{
    if (!core->store.global.buzzer.enabled || freq_hz == 0 || duration_ms == 0) {
        return;
    }
    uint32_t now = core->hal->millis();
    core->buzzer_active_freq = freq_hz;
    core->last_beep_freq = freq_hz;
    core->buzzer_stop_ms = now + duration_ms;
    core->hal->buzzer_tone(freq_hz, core->store.global.buzzer.volume);
}

/* `count` beeps of on_ms, one every period_ms, starting now */
void ltx_beep_repeat(ltx_core_t *core, uint16_t freq_hz, uint8_t count, uint16_t on_ms, uint16_t period_ms)
{
    core->beep_seq_freq = freq_hz;
    core->beep_seq_reason = core->last_beep_reason;
    core->beep_seq_left = count;
    core->beep_seq_on_ms = on_ms;
    core->beep_seq_period_ms = period_ms;
    core->beep_seq_next_ms = core->hal->millis();
}

void ltx_beep_sequence(ltx_core_t *core, uint16_t freq_hz, uint8_t count)
{
    ltx_beep_repeat(core, freq_hz, count, LTX_BEEP_MS, 2U * LTX_BEEP_MS);
}

void ltx_beep_normal(ltx_core_t *core, uint16_t duration_ms)
{
    ltx_core_beep(core, core->store.global.buzzer.default_freq_hz, duration_ms);
}

/* Distinct long beep for rejected actions (e.g. ELRS action while RF is off) */
void ltx_beep_error(ltx_core_t *core)
{
    ltx_beep_normal(core, LTX_BEEP_ERROR_MS);
}

void ltx_buzzer_tick(ltx_core_t *core, uint32_t now_ms)
{
    if (core->buzzer_active_freq != 0 && (int32_t)(now_ms - core->buzzer_stop_ms) >= 0) {
        core->buzzer_active_freq = 0;
        core->hal->buzzer_stop();
    }
    if (core->beep_seq_left > 0 && (int32_t)(now_ms - core->beep_seq_next_ms) >= 0) {
        core->beep_seq_left--;
        core->beep_seq_next_ms = now_ms + core->beep_seq_period_ms;
        core->last_beep_reason = core->beep_seq_reason;
        ltx_core_beep(core, core->beep_seq_freq, core->beep_seq_on_ms);
    }
}

static void bar(ltx_core_t *core, int32_t lit)
{
    for (int i = 0; i < 4; i++) core->leds[i] = (i < lit) ? 1 : 0;
}

static void led_bar_mode(ltx_core_t *core)
{
    uint8_t mode = core->store.global.led_mode;
    /* all 4 on for a moment right after the mode changes */
    if (core->led_mode_show_until_ms != 0U) {
        if ((int32_t)(core->led_mode_show_until_ms - core->hal->millis()) > 0) {
            bar(core, 4);
            return;
        }
        core->led_mode_show_until_ms = 0U;
    }
    if (mode == LTX_LED_MODE_SIGNAL) {
        bar(core, core->telem.connected ? core->telem.signal_bars : 0);
    } else if (mode == LTX_LED_MODE_MODEL) {
        /* model N lights N LEDs; model 4..10 lights all 4 */
        bar(core, ltx_clamp_i32((int32_t)core->store.global.active_model_idx + 1, 1, 4));
    } else {
        uint8_t pct = core->vbat_pct;
        bar(core, (pct >= 75) ? 4 : ((pct >= 50) ? 3 : ((pct >= 25) ? 2 : 1)));
    }
}

/* Charging while off: pct / 25 LEDs stay on, the rest fill up one at a time and drop back.
 * E.g. 30 %: 1, 2, 3, 4, back to 1. */
static void charging_sweep(ltx_core_t *core)
{
    uint32_t base = core->vbat_pct / 25U; /* 0..4 */
    if (base >= 4U) {
        bar(core, 4);
        return;
    }
    uint32_t steps = 5U - base; /* base only, base+1 .. 4 */
    uint32_t phase = ((core->hal->millis() - core->chg_anim_start_ms) / LTX_CHG_ANIM_STEP_MS) % steps;
    bar(core, (int32_t)((phase == steps - 1U) ? base : base + 1U + phase));
}

/* The power-on (+) / power-off (-) countdown overrides every bar mode */
void ltx_update_leds(ltx_core_t *core)
{
    uint32_t now_ms = core->hal->millis();
    if (core->power_state == LTX_PWR_OFF) {
        if (core->charging) {
            core->chg_seen = true;
            charging_sweep(core);
            core->leds[4] = 0;
            core->leds[5] = 0;
        } else {
            core->chg_anim_start_ms = now_ms; /* plugging in starts the sweep at once */
            if (core->btn_pwr_down || core->pwr_btn_wait_release) {
                core->chg_seen = false;
                core->off_idle_start_ms = now_ms;
                for (int i = 0; i < 6; i++) core->leds[i] = 0;
            } else if (core->chg_seen || (uint32_t)(now_ms - core->off_idle_start_ms) >= LTX_CHG_FULL_HOLD_MS) {
                /* Still powered off on USB after charging ends or when already full: hold 4 bar LEDs. */
                bar(core, 4);
                core->leds[4] = 0;
                core->leds[5] = 0;
            } else {
                for (int i = 0; i < 6; i++) core->leds[i] = 0;
            }
        }
    } else {
        core->chg_seen = false;
        core->off_idle_start_ms = now_ms;
        if (core->power_state == LTX_PWR_TURNING_ON || core->power_state == LTX_PWR_TURNING_OFF) {
            bar(core, core->power_led_countdown);
            core->leds[4] = 0;
            core->leds[5] = 0;
        } else if (core->power_state == LTX_PWR_CALIBRATING) {
            uint8_t blink = (uint8_t)((now_ms / 200U) & 1U);
            for (int i = 0; i < 6; i++) core->leds[i] = blink;
        } else if (core->power_state == LTX_PWR_PASSTHROUGH) {
            led_bar_mode(core);
            core->leds[4] = 0;
            core->leds[5] = 0;
        } else if (core->startup_warn_pending) {
            bar(core, ((now_ms / 250U) & 1U) ? 4 : 0);
        } else if (core->finder_active) {
            bar(core, ltx_finder_leds(core, now_ms)); /* flash with each finder beep */
        } else {
            led_bar_mode(core);
        }
    }

    static const ltx_pin_t k_led_pins[6] = { LTX_PIN_LED0, LTX_PIN_LED1,       LTX_PIN_LED2,
                                             LTX_PIN_LED3, LTX_PIN_LED_TRIM_A, LTX_PIN_LED_TRIM_B };
    for (int i = 0; i < 6; i++) {
        core->hal->gpio_write(k_led_pins[i], core->leds[i] != 0);
    }
}
