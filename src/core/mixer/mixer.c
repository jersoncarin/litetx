/*
 * This file is part of LiteTX.
 *
 * Copyright (c) 2026 Jerson Carin
 *
 * LiteTX is licensed under the GNU General Public License v2.0 (GPL-2.0).
 * See the LICENSE file in the project root for details.
 */

#include "../include/ltx_internal.h"

/* First active line per destination input wins. */
static void mixer_inputs(ltx_core_t *core, const ltx_model_t *m)
{
    for (int i = 0; i < 8; i++) core->sources[LTX_SRC_IN1 + i] = 0;
    bool input_taken[8] = { false };
    for (int i = 0; i < LTX_MAX_INPUTS; i++) {
        const ltx_input_t *in = &m->inputs[i];
        if (in->src == LTX_SRC_NONE || in->dest_input >= 8U || input_taken[in->dest_input]) {
            continue;
        }
        if (!ltx_eval_switch_cond(in->sw, core)) continue;
        int32_t v = (in->src < LTX_SRC_MIX_COUNT) ? core->sources[in->src] : 0;
        v = ltx_shape_signal((int16_t)v, in->expo, in->curve_idx, m);
        v = (v * in->weight) / 100 + ((int32_t)in->offset * 10);
        /* trim follows the source stick, not the destination slot */
        if (in->trim_en && in->src >= LTX_SRC_AIL && in->src <= LTX_SRC_RUD) {
            v += ltx_clamp_i32(m->trims[in->src - LTX_SRC_AIL], -300, 300);
        }
        core->sources[LTX_SRC_IN1 + in->dest_input] = (int16_t)ltx_clamp_i32(v, -1250, 1250);
        input_taken[in->dest_input] = true;
    }
}

static void mixer_lines(ltx_core_t *core, const ltx_model_t *m, uint16_t dt_ms, int32_t chans[LTX_CRSF_CHANNELS])
{
    const ltx_global_t *g = &core->store.global;
    for (int i = 0; i < LTX_MAX_MIXES; i++) {
        const ltx_mix_t *mx = &m->mixes[i];
        if (mx->src == LTX_SRC_NONE || mx->dest_ch >= LTX_CRSF_CHANNELS) {
            continue;
        }
        bool active = ltx_eval_switch_cond(mx->sw, core);
        bool has_slow = (mx->slow_up != 0 || mx->slow_down != 0);
        int32_t target;
        if (active) {
            int32_t v = (mx->src < LTX_SRC_MIX_COUNT) ? core->sources[mx->src] : 0;
            v = ltx_shape_signal((int16_t)v, mx->expo, mx->curve_idx, m);
            v = (v * mx->weight) / 100 + ((int32_t)mx->offset * 10);
            target = ltx_clamp_i32(v, -1250, 1250);
        } else if (has_slow && mx->mltpx != LTX_MLTPX_REP) {
            /* Inactive slowed mixes fade toward neutral (ADD: 0, MUL: 100%). */
            target = (mx->mltpx == LTX_MLTPX_MUL) ? LTX_RESX : 0;
        } else {
            continue;
        }
        int16_t val = ltx_apply_slew(core, i, target, mx->slow_up, mx->slow_down, dt_ms);

        if (active && mx->midtone_beep && g->buzzer.mix_midtone_beep) {
            int16_t prev = core->mix_prev_val[i];
            if (val >= -15 && val <= 15) {
                if (prev < -15 || prev > 15) {
                    ltx_beep_set_reason(core, LTX_BEEP_SRC_MIX_MIDTONE);
                    ltx_beep_normal(core, LTX_BEEP_MS);
                    core->mix_prev_val[i] = 0;
                }
            } else if (val < -40 || val > 40) {
                /* Must move >4% away from center to re-arm so ADC jitter never re-beeps */
                core->mix_prev_val[i] = val;
            }
        } else {
            core->mix_prev_val[i] = val;
        }

        if (mx->mltpx == LTX_MLTPX_REP) {
            chans[mx->dest_ch] = val;
        } else if (mx->mltpx == LTX_MLTPX_MUL) {
            chans[mx->dest_ch] = (chans[mx->dest_ch] * val) / LTX_RESX;
        } else {
            chans[mx->dest_ch] += val;
        }
    }
}

void ltx_mixer_reset(ltx_core_t *core)
{
    memset(core->mix_slow_state, 0, sizeof(core->mix_slow_state));
    memset(core->mix_slow_q, 0, sizeof(core->mix_slow_q));
    memset(core->mix_prev_val, 0, sizeof(core->mix_prev_val));
    memset(core->ch_mix_prev, 0, sizeof(core->ch_mix_prev));
    memset(core->ls_state, 0, sizeof(core->ls_state));
    memset(core->ls_sticky_prev_set, 0, sizeof(core->ls_sticky_prev_set));
    memset(core->ls_sticky_prev_rst, 0, sizeof(core->ls_sticky_prev_rst));
    memset(core->ls_delay_ms, 0, sizeof(core->ls_delay_ms));
    memset(core->sf_prev_active, 0, sizeof(core->sf_prev_active));
    memset(core->sf_repeat_ms, 0, sizeof(core->sf_repeat_ms));
}

void ltx_run_mixer(ltx_core_t *core, uint16_t dt_ms)
{
    const ltx_model_t *m = &core->store.models[core->store.global.active_model_idx];

    ltx_mixer_sources(core, m);

    /* Inputs run twice so they may use logical switches evaluated in between */
    for (int pass = 0; pass < 2; pass++) {
        mixer_inputs(core, m);
        if (pass == 0) ltx_mixer_logical_switches(core, m, dt_ms);
    }

    int32_t chans[LTX_CRSF_CHANNELS] = { 0 };
    mixer_lines(core, m, dt_ms, chans);

    bool ovr_on[LTX_CRSF_CHANNELS] = { false };
    int16_t ovr_val[LTX_CRSF_CHANNELS] = { 0 };
    ltx_mixer_special_fn(core, m, dt_ms, ovr_on, ovr_val);

    ltx_mixer_outputs(core, m, chans, ovr_on, ovr_val);
}

static int16_t calibrate_axis(uint16_t raw, const ltx_calib_t *c)
{
    int32_t val;
    if (raw >= c->mid_adc) {
        int32_t span = (int32_t)c->max_adc - (int32_t)c->mid_adc;
        val = (span > 10) ? (((int32_t)raw - (int32_t)c->mid_adc) * LTX_RESX) / span : 0;
    } else {
        int32_t span = (int32_t)c->mid_adc - (int32_t)c->min_adc;
        val = (span > 10) ? (((int32_t)raw - (int32_t)c->mid_adc) * LTX_RESX) / span : 0;
    }
    val = ltx_clamp_i32(val, -LTX_RESX, LTX_RESX);

    int32_t db = (int32_t)c->deadband * 10;
    if (db > 0 && db < LTX_RESX) {
        if (val > -db && val < db) {
            val = 0;
        } else if (val >= db) {
            val = ((val - db) * LTX_RESX) / (LTX_RESX - db);
        } else {
            val = ((val + db) * LTX_RESX) / (LTX_RESX - db);
        }
    }
    if (c->inverted) val = -val;
    return (int16_t)ltx_clamp_i32(val, -LTX_RESX, LTX_RESX);
}

void ltx_mixer_sources(ltx_core_t *core, const ltx_model_t *m)
{
    const ltx_global_t *g = &core->store.global;

    memset(core->sources, 0, sizeof(core->sources));
    int16_t raw_axes[4];
    for (int i = 0; i < 4; i++) {
        raw_axes[i] = calibrate_axis(core->adc_filtered[i], &g->calib[i]);
    }
    uint8_t mode_idx = ltx_stick_mode_idx(m);
    core->sources[LTX_SRC_AIL] = raw_axes[ltx_mode_map[mode_idx][0]];
    core->sources[LTX_SRC_ELE] = raw_axes[ltx_mode_map[mode_idx][1]];
    core->sources[LTX_SRC_THR] = raw_axes[ltx_mode_map[mode_idx][2]];
    core->sources[LTX_SRC_RUD] = raw_axes[ltx_mode_map[mode_idx][3]];
    core->sources[LTX_SRC_POT] = calibrate_axis(core->adc_filtered[LTX_ADC_AUX_POT], &g->calib[4]);

    for (int i = 0; i < LTX_NUM_SWITCHES; i++) {
        int16_t sv;
        if (ltx_effective_sw_cfg(i, m->switch_cfg[i]) == LTX_SW_CFG_3POS) {
            sv = (core->sw_state[i] == 0) ? -LTX_RESX : ((core->sw_state[i] == 1) ? 0 : LTX_RESX);
        } else {
            sv = core->sw_state[i] ? LTX_RESX : -LTX_RESX;
        }
        core->sources[LTX_SRC_SA + i] = sv;
    }
    core->sources[LTX_SRC_BTN_M] = (core->btn_m_down || core->btn_m_toggle_state) ? LTX_RESX : -LTX_RESX;
    core->sources[LTX_SRC_BTN_PWR] = core->btn_pwr_toggle_state ? LTX_RESX : -LTX_RESX;
    core->sources[LTX_SRC_MAX] = LTX_RESX;
    core->sources[LTX_SRC_VBAT_MV] = (int16_t)ltx_clamp_i32(core->vbat_mv, 0, 30000);
    /* Previous tick's pre-limit mixer sums. */
    for (int i = 0; i < 10; i++) {
        core->sources[LTX_SRC_CH1 + i] = core->ch_mix_prev[i];
    }
}

/* EdgeTX expou(): (k*x^3/RESX^2 + (100-k)*x) / 100, for x and k >= 0. ceil_div is for the
 * mirrored negative-expo case, so the output only reaches 100 % at full stick. */
static int32_t expou(int32_t x, int32_t k, bool ceil_div)
{
    uint64_t ux = (uint64_t)(uint32_t)x;
    uint64_t den = 100ULL * (uint64_t)LTX_RESX * (uint64_t)LTX_RESX;
    uint64_t num = (uint64_t)(uint32_t)k * ux * ux * ux +
                   (uint64_t)(uint32_t)(100 - k) * ux * (uint64_t)LTX_RESX * (uint64_t)LTX_RESX;
    num += ceil_div ? (den - 1ULL) : (den / 2ULL);
    return (int32_t)(num / den);
}

/* EdgeTX expo(): input clamped to +-RESX, negative expo mirrored */
static int16_t apply_expo(int16_t x, int8_t expo_pct)
{
    if (expo_pct == 0) return x;
    int32_t k = ltx_clamp_i32(expo_pct, -100, 100);
    bool neg = (x < 0);
    int32_t ax = neg ? -(int32_t)x : (int32_t)x;
    if (ax > LTX_RESX) ax = LTX_RESX;
    int32_t y = (k >= 0) ? expou(ax, k, false) : (LTX_RESX - expou(LTX_RESX - ax, -k, true));
    return (int16_t)(neg ? -y : y);
}

/* 5-point curve, points at -100/-50/0/+50/+100 % input */
static int16_t apply_curve(int16_t x, const int8_t pts[LTX_CURVE_POINTS])
{
    int32_t scaled = ltx_clamp_i32((int32_t)x + LTX_RESX, 0, 2 * LTX_RESX);
    int32_t seg = scaled / 500;
    if (seg >= LTX_CURVE_POINTS - 1) {
        return (int16_t)((int32_t)pts[LTX_CURVE_POINTS - 1] * 10);
    }
    int32_t rem = scaled - (seg * 500);
    int32_t y0 = (int32_t)pts[seg] * 10;
    int32_t y1 = (int32_t)pts[seg + 1] * 10;
    return (int16_t)(y0 + ((y1 - y0) * rem) / 500);
}

int16_t ltx_shape_signal(int16_t val, int8_t expo, uint8_t curve_idx, const ltx_model_t *m)
{
    if (curve_idx >= 1 && curve_idx <= LTX_MAX_CURVES) {
        return apply_curve(val, m->curves[curve_idx - 1]);
    }
    return apply_expo(val, expo);
}

/* up/dn are 0.1 s units for full -100..+100% travel, tracked in 1/1000 RESX for slow rates. */
int16_t ltx_apply_slew(ltx_core_t *core, int idx, int32_t target, uint8_t up_01s, uint8_t dn_01s, uint16_t dt_ms)
{
    int32_t *q = &core->mix_slow_q[idx];
    if ((int16_t)(*q / 1000) != core->mix_slow_state[idx]) {
        *q = (int32_t)core->mix_slow_state[idx] * 1000; /* state was reset externally */
    }
    int32_t tq = target * 1000;
    int32_t diff = tq - *q;
    if (diff > 0) {
        if (up_01s == 0) {
            *q = tq;
        } else {
            int32_t step = ((int32_t)dt_ms * 20000) / (int32_t)up_01s;
            *q = (diff > step) ? (*q + step) : tq;
        }
    } else if (diff < 0) {
        if (dn_01s == 0) {
            *q = tq;
        } else {
            int32_t step = ((int32_t)dt_ms * 20000) / (int32_t)dn_01s;
            *q = (-diff > step) ? (*q - step) : tq;
        }
    }
    core->mix_slow_state[idx] = (int16_t)(*q / 1000);
    return core->mix_slow_state[idx];
}

/* Scale by min/max, add subtrim, clamp, then apply inversion.
 * 100% = 1500 +- 512 us = CRSF 992 +- 819; 125% reaches 860..2140 us. */
void ltx_mixer_outputs(ltx_core_t *core, const ltx_model_t *m, const int32_t chans[LTX_CRSF_CHANNELS],
                       const bool ovr_on[LTX_CRSF_CHANNELS], const int16_t ovr_val[LTX_CRSF_CHANNELS])
{
    bool calibrating = (core->power_state == LTX_PWR_CALIBRATING);
    for (int ch = 0; ch < LTX_CRSF_CHANNELS; ch++) {
        int32_t v = ltx_clamp_i32(chans[ch], -1250, 1250);
        core->ch_mix_prev[ch] = (int16_t)v;
        const ltx_output_t *out = &m->outputs[ch];
        int32_t lim_n = ltx_clamp_i32((int32_t)out->min_pct * 10, -1250, 0);
        int32_t lim_p = ltx_clamp_i32((int32_t)out->max_pct * 10, 0, 1250);
        int32_t ofs = ltx_clamp_i32(out->subtrim, lim_n, lim_p);
        if (v > 0) {
            v = (v * lim_p) / LTX_RESX;
        } else if (v < 0) {
            v = (v * -lim_n) / LTX_RESX;
        }
        v = ltx_clamp_i32(v + ofs, lim_n, lim_p);
        if (out->inverted) v = -v;
        if (ovr_on[ch]) v = ovr_val[ch];
        if (calibrating) {
            /* hold failsafe so the model doesn't follow the calibration sweep */
            v = ltx_clamp_i32((int32_t)out->failsafe_pct * 10, -1000, 1000);
        }
        core->ch_pct_x10[ch] = (int16_t)v;
        core->ch_pwm_us[ch] = (uint16_t)ltx_clamp_i32(1500 + (v * 512) / LTX_RESX, 860, 2140);
        core->ch_crsf[ch] = (uint16_t)ltx_clamp_i32(992 + (v * 4096) / 5000, LTX_CRSF_CH_MIN, LTX_CRSF_CH_MAX);
    }
}

/* Joystick report every 4 ms with the same final channels the receiver gets. Held back
 * during a startup warning, like RF. */
void ltx_hid_tick(ltx_core_t *core, uint32_t now_ms)
{
    if (core->usb_mode != LTX_USB_MODE_HID || core->startup_warn_pending || (now_ms - core->last_hid_tx_ms < 4U))
        return;
    core->last_hid_tx_ms = now_ms;
    const ltx_model_t *m = &core->store.models[core->store.global.active_model_idx];
    uint8_t btn_mask = 0;
    static const uint8_t k_bit[LTX_NUM_SWITCHES] = { LTX_HID_BTN_SA, LTX_HID_BTN_SB_HIGH, LTX_HID_BTN_SC_HIGH,
                                                     LTX_HID_BTN_SD, LTX_HID_BTN_SE };
    for (int i = 0; i < LTX_NUM_SWITCHES; i++) {
        uint8_t s = core->sw_state[i];
        if (ltx_effective_sw_cfg(i, m->switch_cfg[i]) == LTX_SW_CFG_3POS) {
            if (s == 1)
                btn_mask |= (uint8_t)((i == 1) ? LTX_HID_BTN_SB_MID : LTX_HID_BTN_SC_MID);
            else if (s >= 2)
                btn_mask |= k_bit[i];
        } else if (s != 0) {
            btn_mask |= k_bit[i];
        }
    }
    if (core->btn_m_down) btn_mask |= LTX_HID_BTN_M;
    uint16_t hid_us[8];
    for (int i = 0; i < 8; i++) {
        hid_us[i] = (uint16_t)ltx_clamp_i32(core->ch_pwm_us[i], 988, 2012); /* HID logical range */
    }
    core->hal->usb_hid_send_report(btn_mask, hid_us);
}
