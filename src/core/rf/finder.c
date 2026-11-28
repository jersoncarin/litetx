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
 * Lost-model finder, Geiger-counter style. Uplink 1RSS (else downlink, SNR, or LQ, like finder.lua)
 * is smoothed and mapped to 0..100 between the far and near dBm settings. A stronger signal gives
 * faster beeps and 1..4 LEDs flashing with each beep; no link blinks all 4 LEDs slowly until link
 * returns or the finder is turned off.
 */

static bool finder_can_run(const ltx_core_t *core)
{
    return core->power_state == LTX_PWR_RUNNING && core->int_rf_active && !core->startup_warn_pending;
}

/* Raw signal in dBm-like units and which telemetry value it came from */
static int32_t finder_signal(const ltx_core_t *core, uint8_t *kind)
{
    const ltx_telem_state_t *t = &core->telem;
    if (t->connected) {
        if (t->uplink_rssi_dbm != 0) {
            *kind = LTX_FINDER_SRC_RSSI;
            return t->uplink_rssi_dbm;
        }
        if (t->downlink_rssi_dbm != 0) {
            *kind = LTX_FINDER_SRC_RSSI;
            return t->downlink_rssi_dbm;
        }
        if (t->uplink_snr != 0) {
            *kind = LTX_FINDER_SRC_SNR;
            return (int32_t)t->uplink_snr * 2 - 120;
        }
        if (t->uplink_lq != 0) {
            *kind = LTX_FINDER_SRC_LQ;
            return (int32_t)t->uplink_lq - 120;
        }
    }
    *kind = LTX_FINDER_SRC_NONE;
    return -120;
}

bool ltx_finder_set(ltx_core_t *core, bool on)
{
    if (on && !core->int_rf_active) {
        core->finder_on = false;
        return false;
    }
    if (core->finder_on == on) return true;
    core->finder_on = on;
    if (!on && !core->finder_sf) {
        ltx_beep_set_reason(core, LTX_BEEP_SRC_FINDER);
        ltx_beep_normal(core, LTX_BEEP_MS);
    }
    return true;
}

void ltx_finder_tick(ltx_core_t *core, uint32_t now_ms)
{
    bool want = (core->finder_on || core->finder_sf) && finder_can_run(core);
    if (!want) {
        core->finder_active = false;
        return;
    }
    const ltx_alarm_cfg_t *cfg = &core->store.global.alarms;

    if (!core->finder_active) {
        core->finder_active = true;
        core->finder_kind = LTX_FINDER_SRC_NONE;
        core->finder_avg_x10 = -1200;
        core->finder_strength = 0;
        core->finder_next_beep_ms = now_ms;
        core->finder_sample_ms = now_ms;
        core->finder_led_until_ms = now_ms;
    }

    if ((int32_t)(now_ms - core->finder_sample_ms) >= 0) {
        core->finder_sample_ms = now_ms + LTX_FINDER_SAMPLE_MS;
        uint8_t prev_kind = core->finder_kind;
        uint8_t kind;
        int32_t raw = finder_signal(core, &kind);
        core->finder_kind = kind;
        if (kind == LTX_FINDER_SRC_NONE) {
            core->finder_avg_x10 = -1200;
            core->finder_strength = 0;
            core->finder_leds = 4U;
        } else {
            if (prev_kind == LTX_FINDER_SRC_NONE) {
                core->finder_avg_x10 = raw * 10;
            } else {
                core->finder_avg_x10 = (core->finder_avg_x10 * 8 + raw * 10 * 2) / 10; /* avg = 0.8 avg + 0.2 raw */
            }
            int32_t far_x10 = (int32_t)cfg->finder_far_dbm * 10;
            int32_t span_x10 = ((int32_t)cfg->finder_near_dbm - cfg->finder_far_dbm) * 10;
            if (span_x10 < 10) span_x10 = 10;
            core->finder_strength = (uint8_t)ltx_clamp_i32(((core->finder_avg_x10 - far_x10) * 100) / span_x10, 0, 100);
            if (prev_kind == LTX_FINDER_SRC_NONE) {
                core->finder_leds = (uint8_t)(1U + (core->finder_strength * 3U) / 100U);
            }
        }
    }

    if ((int32_t)(now_ms - core->finder_next_beep_ms) >= 0) {
        uint32_t s = core->finder_strength;
        uint32_t period = LTX_FINDER_PERIOD_MAX_MS - (s * (LTX_FINDER_PERIOD_MAX_MS - LTX_FINDER_PERIOD_MIN_MS)) / 100U;
        ltx_beep_set_reason(core, LTX_BEEP_SRC_FINDER);
        ltx_beep_normal(core, LTX_FINDER_BEEP_MS);
        core->finder_next_beep_ms = now_ms + period;
        core->finder_led_until_ms = now_ms + period / 2U;
        core->finder_leds = (core->finder_kind == LTX_FINDER_SRC_NONE) ? 4U : (uint8_t)(1U + (s * 3U) / 100U);
    }
}

uint8_t ltx_finder_leds(const ltx_core_t *core, uint32_t now_ms)
{
    return ((int32_t)(core->finder_led_until_ms - now_ms) > 0) ? core->finder_leds : 0U;
}
