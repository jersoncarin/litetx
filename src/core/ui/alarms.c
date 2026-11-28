/*
 * This file is part of LiteTX.
 *
 * Copyright (c) 2026 Jerson Carin
 *
 * LiteTX is licensed under the GNU General Public License v2.0 (GPL-2.0).
 * See the LICENSE file in the project root for details.
 */

#include "../include/ltx_internal.h"

/*
 * Startup warnings: after power-on or a model change, RC frames and HID reports are held
 * until throttle is idle and configured switches match.
 * Link tones: beep on initial connect and when an established link drops.
 */

void ltx_startup_warnings_arm(ltx_core_t *core)
{
    core->startup_warn_pending = true;
    core->startup_warn_flags = 0;
    core->startup_warn_next_ms = core->hal->millis();
}

/* Throttle above its allowed idle ceiling (x10 units: -1000..1000 = -100..100 %) */
static bool throttle_not_idle(const ltx_core_t *core, const ltx_model_t *m)
{
    int32_t v = (m->thr_warn_src == 0U) ? core->sources[LTX_SRC_THR] : core->ch_pct_x10[m->thr_warn_src - 1U];
    int32_t limit = (m->thr_warning == 2U) ? (int32_t)m->thr_warn_pos * 10 : (int32_t)LTX_THR_WARN_DEFAULT_POS * 10;
    return v > limit;
}

static uint8_t startup_conditions(const ltx_core_t *core, const ltx_model_t *m)
{
    uint8_t flags = 0;
    if (m->thr_warning && throttle_not_idle(core, m)) {
        flags |= LTX_WARN_THROTTLE;
    }
    for (int i = 0; i < LTX_NUM_SWITCHES; i++) {
        if (m->sw_warning[i] == 0U) continue;
        uint8_t want = (uint8_t)(m->sw_warning[i] - 1U);
        /* a 2-POS lever only reports 0 (up) or 1 (middle or down) */
        if (want > 1U && ltx_effective_sw_cfg(i, m->switch_cfg[i]) == LTX_SW_CFG_2POS) want = 1U;
        if (core->sw_state[i] != want) flags |= LTX_WARN_SWITCH;
    }
    return flags;
}

/* Runs after the mixer so sources and switch states are fresh */
void ltx_startup_warnings_tick(ltx_core_t *core, const ltx_model_t *m, uint32_t now_ms)
{
    if (!core->startup_warn_pending) {
        core->startup_warn_flags = 0;
        return;
    }
    core->startup_warn_flags = startup_conditions(core, m);
    if (core->startup_warn_flags == 0U) {
        core->startup_warn_pending = false; /* RC frames start on the next service */
        return;
    }
    if ((int32_t)(now_ms - core->startup_warn_next_ms) >= 0) {
        ltx_beep_set_reason(core, LTX_BEEP_SRC_STARTUP_WARN);
        ltx_beep_normal(core, LTX_BEEP_MS);
        core->startup_warn_next_ms = now_ms + LTX_STARTUP_WARN_BEEP_MS;
    }
}

static void rf_link_beeps(ltx_core_t *core)
{
    const ltx_global_t *g = &core->store.global;
    if (g->buzzer.link_tone_beep && !core->finder_active) { /* the finder already reports the link */
        ltx_beep_set_reason(core, LTX_BEEP_SRC_RF_LINK);
        ltx_beep_sequence(core, g->buzzer.default_freq_hz, g->alarms.rf_link_beeps);
    }
}

void ltx_rf_alarms_tick(ltx_core_t *core)
{
    if (!core->int_rf_active || core->startup_warn_pending) {
        core->rf_link_seen = false; /* RF off or held: no link expected */
        core->rf_lost_active = false;
        return;
    }

    if (core->telem.connected) {
        if (core->rf_lost_active || !core->rf_link_seen) rf_link_beeps(core); /* connected / back */
        core->rf_lost_active = false;
        core->rf_link_seen = true;
    } else if (core->rf_link_seen && !core->rf_lost_active) {
        core->rf_lost_active = true;
        rf_link_beeps(core);
    }
}

uint8_t ltx_active_warnings(const ltx_core_t *core)
{
    uint8_t w = core->startup_warn_pending ? core->startup_warn_flags : 0U;
    if (core->lowbat_active) w |= LTX_WARN_LOW_BATTERY;
    if (core->rf_lost_active) w |= LTX_WARN_RF_LOST;
    return w;
}

/* Warns only, never shuts down */
void ltx_low_battery_tick(ltx_core_t *core, uint32_t now_ms)
{
    uint16_t thr = core->store.global.buzzer.low_vbat_mv;
    if (thr == 0U || core->charging) {
        core->lowbat_below = false;
        core->lowbat_active = false;
        return;
    }
    if (core->vbat_mv < thr) {
        if (!core->lowbat_below) {
            core->lowbat_below = true;
            core->lowbat_since_ms = now_ms;
        }
        if (!core->lowbat_active && (now_ms - core->lowbat_since_ms) >= LTX_LOWBAT_CONFIRM_MS) {
            core->lowbat_active = true;
            core->lowbat_start_ms = now_ms;
            core->lowbat_next_beep_ms = now_ms;
        }
    } else if (!core->lowbat_active) {
        core->lowbat_below = false;
    } else if ((uint32_t)core->vbat_mv >= (uint32_t)thr + LTX_LOWBAT_HYST_MV) {
        core->lowbat_below = false;
        core->lowbat_active = false;
    }
    if (core->lowbat_active) {
        if ((int32_t)(now_ms - core->lowbat_next_beep_ms) >= 0) {
            const ltx_alarm_cfg_t *a = &core->store.global.alarms;
            ltx_beep_set_reason(core, LTX_BEEP_SRC_LOW_BATTERY);
            ltx_beep_sequence(core, core->store.global.buzzer.default_freq_hz, a->lowbat_beeps);
            core->lowbat_next_beep_ms = now_ms + (uint32_t)a->lowbat_interval_s * 1000U;
        }
    }
}
