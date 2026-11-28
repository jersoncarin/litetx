/*
 * This file is part of LiteTX.
 *
 * Copyright (c) 2026 Jerson Carin
 *
 * LiteTX is licensed under the GNU General Public License v2.0 (GPL-2.0).
 * See the LICENSE file in the project root for details.
 */

#include "../include/ltx_internal.h"

/* Moving-average ring filter (optionally trimmed of min/max) with output hysteresis. */
static uint16_t adc_ring_push(ltx_adc_ring_t *r, uint16_t sample, const ltx_adc_filter_cfg_t *cfg)
{
    uint8_t win = cfg->window_size;
    if (win > 10) win = 10;
    if (r->win != win || r->count > 10U || r->head >= 10U) {
        /* window changed or ring corrupt: start over */
        r->win = win;
        r->count = 0;
        r->head = 0;
    }
    if (win <= 1) {
        r->output = sample;
        r->count = 0;
        r->head = 0;
        return sample;
    }

    r->ring[r->head] = sample;
    r->head = (uint8_t)((r->head + 1U) % win);
    if (r->count < win) r->count++;

    uint32_t sum = 0;
    uint16_t mn = 0xFFFFU, mx = 0;
    for (uint8_t i = 0; i < r->count; i++) {
        uint16_t v = r->ring[i];
        sum += v;
        if (v < mn) mn = v;
        if (v > mx) mx = v;
    }

    uint16_t avg;
    if (cfg->trim_extremes && r->count >= 4) {
        avg = (uint16_t)((sum - mn - mx) / (uint32_t)(r->count - 2U));
    } else {
        avg = (uint16_t)(sum / r->count);
    }

    int32_t diff = (int32_t)avg - (int32_t)r->output;
    if (diff < 0) diff = -diff;
    if (r->count == 1 || diff > (int32_t)cfg->hysteresis) {
        r->output = avg;
    }
    return r->output;
}

/* Slow ~1 s low-pass + output deadband on VBAT so RF bursts, buzzer dips and USB charger
 * ripple do not make the displayed voltage / percentage jitter. Bypassed when adc_filter is off. */
static void update_battery_from_adc(ltx_core_t *core, uint16_t dt_ms)
{
    uint16_t raw = core->adc_raw[LTX_ADC_VBAT];
    bool filter_on = core->store.global.adc_filter.window_size > 1U;
    bool snap = !filter_on || !core->vbat_primed;

    if (snap) {
        core->vbat_avg_x65536 = (uint32_t)raw << 16;
        core->vbat_primed = true;
    } else if (dt_ms > 0U) {
        uint32_t dt = (dt_ms > LTX_VBAT_TAU_MS) ? LTX_VBAT_TAU_MS : dt_ms;
        int32_t err = (int32_t)((uint32_t)raw << 16) - (int32_t)core->vbat_avg_x65536;
        int32_t delta = (err >= 0) ? (int32_t)(((uint64_t)(uint32_t)err * dt) >> LTX_VBAT_TAU_SHIFT)
                                   : -(int32_t)(((uint64_t)(uint32_t)(-err) * dt) >> LTX_VBAT_TAU_SHIFT);
        if (delta == 0 && err != 0) delta = (err > 0) ? 1 : -1;
        core->vbat_avg_x65536 = (uint32_t)((int32_t)core->vbat_avg_x65536 + delta);
    }

    core->adc_filtered[LTX_ADC_VBAT] = (uint16_t)((core->vbat_avg_x65536 + 32768UL) >> 16);

    /* 2S voltage anchor scaling with 1/64-count precision (~0.08 mV) */
    uint32_t avg_x64 = (core->vbat_avg_x65536 + 512UL) >> 10;
    int32_t diff_x64 = (int32_t)avg_x64 - (int32_t)(LTX_VBAT_ADC_0PCT * 64U);
    int32_t den = (int32_t)((LTX_VBAT_ADC_100PCT - LTX_VBAT_ADC_0PCT) * 64U);
    int32_t num = diff_x64 * 1000;
    int32_t pct_x10 = ltx_clamp_i32((num + (num >= 0 ? den / 2 : -den / 2)) / den, 0, 1000);

    uint32_t scale = core->store.global.vbat_scale_mv;
    if (scale < 500U || scale > 2000U) scale = 1000U;
    uint32_t mv = (avg_x64 * LTX_VBAT_MV_100PCT + (LTX_VBAT_ADC_100PCT * 32UL)) / (LTX_VBAT_ADC_100PCT * 64UL);
    mv = (mv * scale + 500U) / 1000U;
    if (mv > 65535U) mv = 65535U;

    int32_t mv_diff = (int32_t)mv - (int32_t)core->vbat_mv;
    if (mv_diff < 0) mv_diff = -mv_diff;
    if (snap || mv_diff >= (int32_t)LTX_VBAT_HYST_MV) {
        core->vbat_mv = (uint16_t)mv;
    }

    int32_t pct_diff = pct_x10 - (int32_t)core->vbat_pct * 10;
    if (pct_diff < 0) pct_diff = -pct_diff;
    if (snap || pct_diff >= LTX_VBAT_HYST_PCT_X10) {
        core->vbat_pct = (uint8_t)((pct_x10 + 5) / 10);
    }

    core->charging = core->hal->gpio_read(LTX_PIN_CHG_DET);
}

void ltx_adc_tick(ltx_core_t *core, uint16_t dt_ms)
{
    core->hal->adc_read_all(core->adc_raw);
    for (int i = 0; i < LTX_ADC_COUNT; i++) {
        /* No ring filter on trim ladders (averaging hits wrong keys) or VBAT (has its own slow filter) */
        if (i == LTX_ADC_LADDER_A || i == LTX_ADC_LADDER_B) {
            core->adc_filtered[i] = core->adc_raw[i];
        } else if (i != LTX_ADC_VBAT) {
            core->adc_filtered[i] =
                adc_ring_push(&core->adc_rings[i], core->adc_raw[i], &core->store.global.adc_filter);
        }
    }
    update_battery_from_adc(core, dt_ms);
}

void ltx_cal_reset_capture(ltx_core_t *core)
{
    for (int i = 0; i < 5; i++) {
        core->cal_min[i] = 4095;
        core->cal_max[i] = 0;
        core->cal_center_sum[i] = 0;
        core->cal_center[i] = 0;
    }
    core->cal_center_samples = 0;
    core->cal_center_valid = false;
    core->cal_sampling = false;
    core->cal_commit_pending = false;
}

static bool cal_center_ok(uint16_t mn, uint16_t c, uint16_t mx)
{
    return (uint32_t)mn + LTX_CAL_MIN_MARGIN <= c && (uint32_t)c + LTX_CAL_MIN_MARGIN <= mx;
}

static bool cal_commit(ltx_core_t *core)
{
    ltx_global_t *g = &core->store.global;
    if (core->power_state != LTX_PWR_CALIBRATING || core->cal_sampling || !core->cal_center_valid) {
        return false;
    }
    /* Inset endpoints slightly inside captured extremes so full travel reaches 100%. */
    uint16_t mn[5], mx[5];
    for (int i = 0; i < 5; i++) {
        mn[i] = (uint16_t)(core->cal_min[i] + LTX_CAL_END_INSET);
        mx[i] = (uint16_t)(core->cal_max[i] - LTX_CAL_END_INSET);
    }
    for (int i = 0; i < 4; i++) {
        if (core->cal_max[i] < core->cal_min[i] + 2U * LTX_CAL_END_INSET) return false;
        if (!cal_center_ok(mn[i], core->cal_center[i], mx[i])) return false;
    }
    for (int i = 0; i < 4; i++) {
        g->calib[i].min_adc = mn[i];
        g->calib[i].mid_adc = core->cal_center[i];
        g->calib[i].max_adc = mx[i];
    }
    /* Pot has no spring centre; capture endpoints only when moved to both sides. */
    if ((uint32_t)mn[4] + LTX_CAL_MIN_MARGIN <= LTX_CAL_POT_CENTER &&
        (uint32_t)LTX_CAL_POT_CENTER + LTX_CAL_MIN_MARGIN <= mx[4] &&
        core->cal_max[4] >= core->cal_min[4] + 2U * LTX_CAL_END_INSET) {
        g->calib[4].min_adc = mn[4];
        g->calib[4].mid_adc = LTX_CAL_POT_CENTER;
        g->calib[4].max_adc = mx[4];
    }
    core->ram_state_dirty = true;
    core->power_state = LTX_PWR_RUNNING;
    ltx_cal_reset_capture(core);
    ltx_rearm_buttons(core);
    ltx_beep_set_reason(core, LTX_BEEP_SRC_CALIB);
    ltx_beep_normal(core, LTX_BEEP_MS);
    return true;
}

bool ltx_core_calibration(ltx_core_t *core, uint8_t op)
{
    ltx_global_t *g = &core->store.global;
    switch (op) {
    case 0:
        if (core->power_state != LTX_PWR_RUNNING) return false;
        core->power_state = LTX_PWR_CALIBRATING;
        ltx_cal_reset_capture(core);
        ltx_rearm_buttons(core);
        ltx_beep_set_reason(core, LTX_BEEP_SRC_CALIB);
        ltx_beep_normal(core, LTX_BEEP_MS);
        return true;

    case 1: /* average LTX_CAL_CENTER_SAMPLES filtered samples over the next ticks */
        if (core->power_state != LTX_PWR_CALIBRATING) return false;
        for (int i = 0; i < 5; i++) core->cal_center_sum[i] = 0;
        core->cal_center_samples = 0;
        core->cal_center_valid = false;
        core->cal_sampling = true;
        core->cal_commit_pending = false;
        return true;

    case 2: return cal_commit(core);

    case 3: /* cancel: keep the previous calibration */
        if (core->power_state != LTX_PWR_CALIBRATING) return false;
        ltx_cal_reset_capture(core);
        core->power_state = LTX_PWR_RUNNING;
        ltx_rearm_buttons(core);
        ltx_beep_set_reason(core, LTX_BEEP_SRC_CALIB);
        ltx_beep_normal(core, LTX_BEEP_MS);
        return true;

    case 4:
        if (core->power_state != LTX_PWR_RUNNING) return false;
        for (int i = 0; i < 5; i++) ltx_calib_defaults(&g->calib[i], i);
        core->ram_state_dirty = true;
        ltx_beep_set_reason(core, LTX_BEEP_SRC_CALIB);
        ltx_beep_normal(core, LTX_BEEP_MS);
        return true;

    default: return false;
    }
}

void ltx_calibration_tick(ltx_core_t *core)
{
    for (int i = 0; i < 5; i++) {
        uint16_t v = core->adc_filtered[i];
        if (v < core->cal_min[i]) core->cal_min[i] = v;
        if (v > core->cal_max[i]) core->cal_max[i] = v;
    }
    if (core->cal_sampling) {
        for (int i = 0; i < 5; i++) core->cal_center_sum[i] += core->adc_filtered[i];
        core->cal_center_samples++;
        if (core->cal_center_samples >= LTX_CAL_CENTER_SAMPLES) {
            for (int i = 0; i < 5; i++) {
                core->cal_center[i] = (uint16_t)(core->cal_center_sum[i] / core->cal_center_samples);
            }
            core->cal_center_valid = true;
            core->cal_sampling = false;
            ltx_beep_set_reason(core, LTX_BEEP_SRC_CALIB);
            ltx_beep_normal(core, LTX_BEEP_MS);
            if (core->cal_commit_pending) {
                core->cal_commit_pending = false;
                if (!ltx_core_calibration(core, 2)) {
                    ltx_beep_set_reason(core, LTX_BEEP_SRC_CALIB);
                    ltx_beep_error(core); /* stay in calibration */
                }
            }
        }
    }
}

/* ltx_mode_map[mode-1][function] = physical axis
 * (functions 0=Ail 1=Ele 2=Thr 3=Rud; physical 0=RH 1=RV 2=LV 3=LH) */
const uint8_t ltx_mode_map[4][4] = { { 0, 2, 1, 3 }, { 0, 1, 2, 3 }, { 3, 2, 1, 0 }, { 3, 1, 2, 0 } };

uint8_t ltx_stick_mode_idx(const ltx_model_t *m)
{
    return (m->stick_mode >= 1 && m->stick_mode <= 4) ? (uint8_t)(m->stick_mode - 1U) : 1U;
}

uint8_t ltx_trim_func_for_phys(uint8_t mode_idx, uint8_t phys)
{
    for (uint8_t f = 0; f < 4; f++) {
        if (ltx_mode_map[mode_idx][f] == phys) return f;
    }
    return phys;
}
