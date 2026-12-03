/*
 * This file is part of LiteTX.
 *
 * Copyright (c) 2026 Jerson Carin
 *
 * LiteTX is licensed under the GNU General Public License v2.0 (GPL-2.0).
 * See the LICENSE file in the project root for details.
 */

#include "../include/ltx_internal.h"

/* Used for both validating (fix=false, never writes) and sanitizing (fix=true).
 * Both macros expect locals `bool ch` and `bool fix`. */
#define FIX_DEF(lv, lo, hi, def)                     \
    do {                                             \
        if (ltx_out_of((int32_t)(lv), (lo), (hi))) { \
            ch = true;                               \
            if (fix) {                               \
                (lv) = (def);                        \
            }                                        \
        }                                            \
    } while (0)
#define FIX_CLAMP(lv, lo, hi, T)                                    \
    do {                                                            \
        if (ltx_out_of((int32_t)(lv), (lo), (hi))) {                \
            ch = true;                                              \
            if (fix) {                                              \
                (lv) = (T)ltx_clamp_i32((int32_t)(lv), (lo), (hi)); \
            }                                                       \
        }                                                           \
    } while (0)

static inline bool ltx_out_of(int32_t v, int32_t lo, int32_t hi)
{
    return (v < lo) || (v > hi);
}

bool ltx_sanitize_global(ltx_global_t *g, bool fix)
{
    bool ch = false;
    FIX_DEF(g->active_model_idx, 0, LTX_MAX_MODELS - 1, 0);
    if (g->dfu_boot_flag != LTX_DFU_FLAG_NORMAL && g->dfu_boot_flag != LTX_DFU_FLAG_ENTER) {
        ch = true;
        if (fix) g->dfu_boot_flag = LTX_DFU_FLAG_NORMAL;
    }
    FIX_DEF(g->led_mode, 0, LTX_LED_MODE_COUNT - 1, LTX_LED_MODE_BATTERY);
    FIX_DEF(g->rf_off, 0, 1, 0);
    for (int i = 0; i < 5; i++) {
        ltx_calib_t *c = &g->calib[i];
        uint16_t mn = c->min_adc, md = c->mid_adc, mx = c->max_adc;
        if (!(mn < md && md < mx && mx <= 4095U && (uint32_t)(md - mn) >= 50U && (uint32_t)(mx - md) >= 50U)) {
            ch = true;
            if (fix) {
                uint8_t db = c->deadband, inv = c->inverted;
                ltx_calib_defaults(c, i);
                c->deadband = db;
                c->inverted = inv;
            }
        }
        FIX_CLAMP(c->deadband, 0, 20, uint8_t);
        FIX_DEF(c->inverted, 0, 1, 1);
    }
    FIX_CLAMP(g->adc_filter.window_size, 0, 10, uint8_t);
    FIX_CLAMP(g->adc_filter.hysteresis, 0, 16, uint8_t);
    FIX_DEF(g->adc_filter.trim_extremes, 0, 1, 1);

    ltx_buzzer_cfg_t *b = &g->buzzer;
    FIX_DEF(b->enabled, 0, 1, 1);
    FIX_CLAMP(b->volume, 1, 100, uint8_t);
    FIX_DEF(b->key_beep, 0, 1, 1);
    FIX_DEF(b->switch_beep, 0, 1, 1);
    FIX_DEF(b->mix_midtone_beep, 0, 1, 1);
    FIX_DEF(b->link_tone_beep, 0, 1, 1);
    FIX_DEF(b->default_freq_hz, 100, 10000, 2700);
    if (b->low_vbat_mv != 0U) FIX_DEF(b->low_vbat_mv, 2500, 12000, 6800);

    ltx_button_cfg_t *bt = &g->buttons;
    FIX_DEF(bt->m_short_click, 0, LTX_BTN_ACT_COUNT - 1, LTX_BTN_ACT_NONE);
    FIX_DEF(bt->m_double_click, 0, LTX_BTN_ACT_COUNT - 1, LTX_BTN_ACT_NONE);
    FIX_DEF(bt->m_long_hold, 0, LTX_BTN_ACT_COUNT - 1, LTX_BTN_ACT_NONE);
    FIX_DEF(bt->pwr_short_click, 0, LTX_BTN_ACT_COUNT - 1, LTX_BTN_ACT_NONE);
    FIX_DEF(bt->pwr_double_click, 0, LTX_BTN_ACT_COUNT - 1, LTX_BTN_ACT_NONE);
    FIX_DEF(bt->combo_m_plus_pwr, 0, LTX_BTN_ACT_COUNT - 1, LTX_BTN_ACT_NONE);
    FIX_DEF(bt->power_hold_ms, 1500, 5000, LTX_POWER_ON_HOLD_MS);
    FIX_DEF(bt->m_hold_ms, 500, 15000, 2000);
    FIX_DEF(g->vbat_scale_mv, 500, 2000, 1000);

    ltx_alarm_cfg_t *a = &g->alarms;
    FIX_DEF(a->lowbat_beeps, 1, 10, 3);
    FIX_DEF(a->lowbat_interval_s, 1, 60, 10);
    FIX_DEF(a->rf_link_beeps, 1, 10, 1);
    FIX_DEF(a->finder_far_dbm, -120, -50, -110);
    FIX_DEF(a->finder_near_dbm, -90, -20, -40);
    if (a->finder_near_dbm < a->finder_far_dbm + 20) {
        ch = true;
        if (fix) {
            a->finder_far_dbm = -110;
            a->finder_near_dbm = -40;
        }
    }

    ltx_saved_gps_t *sg = &g->saved_gps;
    FIX_DEF(sg->valid, 0, 1, 0);
    if (sg->valid != 0U) {
        bool bad_gps = (sg->lat_e7 == 0 && sg->lon_e7 == 0) || sg->lat_e7 < -900000000 || sg->lat_e7 > 900000000 ||
                       sg->lon_e7 < -1800000000 || sg->lon_e7 > 1800000000;
        if (bad_gps) {
            ch = true;
            if (fix) memset(sg, 0, sizeof(*sg));
        }
    }
    return ch;
}

bool ltx_global_is_valid(const ltx_global_t *g)
{
    if (g == NULL) return false;
    return !ltx_sanitize_global((ltx_global_t *)(uintptr_t)g, false);
}

bool ltx_storage_sanitize_all(ltx_storage_t *s)
{
    bool ch = ltx_sanitize_global(&s->global, true);
    for (uint8_t i = 0; i < LTX_MAX_MODELS; i++) {
        ltx_model_t *m = &s->models[i];
        if (ltx_sanitize_model(m, true)) ch = true;
        if (m->name[sizeof(m->name) - 1] != '\0') {
            m->name[sizeof(m->name) - 1] = '\0';
            ch = true;
        }
        if (m->model_id != i) {
            m->model_id = i;
            ch = true;
        }
    }
    return ch;
}

void ltx_storage_sanitize(ltx_storage_t *s)
{
    if (s != NULL) (void)ltx_storage_sanitize_all(s);
}

static bool sw_code_ok(uint8_t code)
{
    return (code & 0x7FU) <= (uint8_t)LTX_SW_LS8;
}

static bool sanitize_mixer_lines(ltx_model_t *m, bool fix)
{
    bool ch = false;
    for (int i = 0; i < LTX_MAX_INPUTS; i++) {
        ltx_input_t *in = &m->inputs[i];
        if (in->src != LTX_SRC_NONE && (in->src >= LTX_SRC_MIX_COUNT || in->dest_input >= 8U || !sw_code_ok(in->sw))) {
            ch = true;
            if (fix) in->src = LTX_SRC_NONE;
        }
        FIX_DEF(in->src, 0, LTX_SRC_MIX_COUNT - 1, LTX_SRC_NONE);
        FIX_CLAMP(in->weight, -100, 100, int8_t);
        FIX_CLAMP(in->offset, -100, 100, int8_t);
        FIX_CLAMP(in->expo, -100, 100, int8_t);
        FIX_DEF(in->curve_idx, 0, LTX_MAX_CURVES, 0);
        FIX_DEF(in->trim_en, 0, 1, 1);
    }
    for (int i = 0; i < LTX_MAX_MIXES; i++) {
        ltx_mix_t *mx = &m->mixes[i];
        if (mx->src != LTX_SRC_NONE &&
            (mx->src >= LTX_SRC_MIX_COUNT || mx->dest_ch >= LTX_CRSF_CHANNELS || !sw_code_ok(mx->sw))) {
            ch = true;
            if (fix) mx->src = LTX_SRC_NONE;
        }
        FIX_DEF(mx->src, 0, LTX_SRC_MIX_COUNT - 1, LTX_SRC_NONE);
        FIX_CLAMP(mx->weight, -125, 125, int8_t);
        FIX_CLAMP(mx->offset, -100, 100, int8_t);
        FIX_CLAMP(mx->expo, -100, 100, int8_t);
        FIX_DEF(mx->curve_idx, 0, LTX_MAX_CURVES, 0);
        FIX_DEF(mx->mltpx, 0, LTX_MLTPX_REP, LTX_MLTPX_ADD);
        FIX_CLAMP(mx->slow_up, 0, 100, uint8_t);
        FIX_CLAMP(mx->slow_down, 0, 100, uint8_t);
        FIX_DEF(mx->midtone_beep, 0, 1, 1);
    }
    for (int c = 0; c < LTX_T8L_CHANNELS; c++) {
        ltx_output_t *o = &m->outputs[c];
        FIX_CLAMP(o->subtrim, -500, 500, int16_t);
        FIX_CLAMP(o->min_pct, -125, 0, int8_t);
        FIX_CLAMP(o->max_pct, 0, 125, int8_t);
        FIX_DEF(o->inverted, 0, 1, 1);
        FIX_CLAMP(o->failsafe_pct, -100, 100, int8_t);
    }
    return ch;
}

static bool sanitize_logic(ltx_model_t *m, bool fix)
{
    bool ch = false;
    for (int i = 0; i < LTX_MAX_LOGICAL_SW; i++) {
        ltx_logical_sw_t *ls = &m->logical_sw[i];
        bool bad = false;
        if (ls->func > LTX_LS_A_NEQ_X) {
            bad = true;
        } else if ((ls->func >= LTX_LS_A_GT_X && ls->func <= LTX_LS_ABS_A_GT_X) || ls->func == LTX_LS_A_EQ_X ||
                   ls->func == LTX_LS_A_NEQ_X) {
            bad = (ls->v1 >= LTX_SRC_COUNT);
        } else if (ls->func >= LTX_LS_AND && ls->func <= LTX_LS_STICKY) {
            bad = !sw_code_ok(ls->v1) || ltx_out_of(ls->v2, 0, 255) || !sw_code_ok((uint8_t)ls->v2);
        }
        if (ls->func != LTX_LS_NONE && !sw_code_ok(ls->and_sw)) bad = true;
        if (bad) {
            ch = true;
            if (fix) ls->func = LTX_LS_NONE;
        }
    }
    for (int i = 0; i < LTX_MAX_SPECIAL_FN; i++) {
        ltx_special_fn_t *sf = &m->special_fn[i];
        bool bad = (sf->func > LTX_SF_RUN_ACTION) || (sf->func != LTX_SF_NONE && !sw_code_ok(sf->sw));
        if (!bad && sf->func == LTX_SF_OVERRIDE_CH) {
            bad = ltx_out_of(sf->param1, 0, LTX_CRSF_CHANNELS - 1);
            FIX_CLAMP(sf->param2, -125, 125, int16_t);
        } else if (!bad && sf->func == LTX_SF_PLAY_BEEP) {
            FIX_CLAMP(sf->param1, 1, 4, int16_t);
            FIX_CLAMP(sf->param2, 0, 60, int16_t);
        } else if (!bad && sf->func == LTX_SF_SET_RF_CTRL) {
            bad = ltx_out_of(sf->param1, 0, 1);
        } else if (!bad && sf->func == LTX_SF_RUN_ACTION) {
            bad = ltx_out_of(sf->param1, 0, LTX_BTN_ACT_COUNT - 1);
        }
        if (bad) {
            ch = true;
            if (fix) sf->func = LTX_SF_NONE;
        }
    }
    return ch;
}

bool ltx_sanitize_model(ltx_model_t *m, bool fix)
{
    bool ch = false;
    FIX_DEF(m->stick_mode, 1, 4, 2);
    FIX_DEF(m->crsf_model_id, 0, LTX_ELRS_MAX_MODEL_ID, 0);
    for (int i = 0; i < LTX_NUM_SWITCHES; i++) {
        bool lever = (i == 1 || i == 2);
        FIX_DEF(m->switch_cfg[i], 0, LTX_SW_CFG_DOUBLE_CLICK, lever ? LTX_SW_CFG_3POS : LTX_SW_CFG_TOGGLE_CLICK);
        FIX_DEF(m->saved_sw_state[i], 0, lever ? 2 : 1, lever ? 1 : 0);
    }
    for (int i = 0; i < 4; i++) FIX_CLAMP(m->trims[i], -300, 300, int16_t);
    FIX_DEF(m->thr_warning, 0, 2, 1);
    FIX_DEF(m->thr_warn_src, 0, LTX_T8L_CHANNELS, 0);
    FIX_DEF(m->thr_warn_pos, -100, 100, LTX_THR_WARN_DEFAULT_POS);
    for (int i = 0; i < LTX_NUM_SWITCHES; i++) {
        bool lever = (i == 1 || i == 2);
        FIX_DEF(m->sw_warning[i], 0, lever ? 3 : 2, 0); /* off, or required position + 1 */
    }

    for (int c = 0; c < LTX_MAX_CURVES; c++) {
        for (int p = 0; p < LTX_CURVE_POINTS; p++) FIX_CLAMP(m->curves[c][p], -100, 100, int8_t);
    }
    if (sanitize_mixer_lines(m, fix)) ch = true;
    if (sanitize_logic(m, fix)) ch = true;
    return ch;
}

bool ltx_model_is_valid(const ltx_model_t *m)
{
    if (m == NULL || m->model_id >= LTX_MAX_MODELS) return false;
    /* fix=false never writes, the cast is safe */
    return !ltx_sanitize_model((ltx_model_t *)(uintptr_t)m, false);
}
