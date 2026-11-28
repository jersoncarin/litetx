/*
 * This file is part of LiteTX.
 *
 * Copyright (c) 2026 Jerson Carin
 *
 * LiteTX is licensed under the GNU General Public License v2.0 (GPL-2.0).
 * See the LICENSE file in the project root for details.
 */

#include "../include/ltx_internal.h"

/* Default stick and S1 pot ADC calibration (AIL, ELE, THR, RUD, S1). */
static const uint16_t k_default_cal[5][3] = {
    { 528, 2080, 3620 }, { 400, 2112, 3781 }, { 453, 2143, 3741 }, { 538, 2115, 3670 }, { 0, 2048, 4095 },
};

void ltx_calib_defaults(ltx_calib_t *c, int i)
{
    if (i < 0 || i > 4) i = 4;
    c->min_adc = k_default_cal[i][0];
    c->mid_adc = k_default_cal[i][1];
    c->max_adc = k_default_cal[i][2];
    c->deadband = (i < 4) ? 2 : 0;
    c->inverted = 0;
}

/* Straight line */
void ltx_curve_defaults(int8_t pts[LTX_CURVE_POINTS])
{
    static const int8_t k_line[LTX_CURVE_POINTS] = { -100, -50, 0, 50, 100 };
    memcpy(pts, k_line, sizeof(k_line));
}

void ltx_storage_init_defaults(ltx_storage_t *s)
{
    memset(s, 0, sizeof(*s));
    s->magic = LTX_STORAGE_MAGIC;
    s->version = LTX_STORAGE_VERSION;

    ltx_global_t *g = &s->global;
    g->active_model_idx = 0;
    g->dfu_boot_flag = LTX_DFU_FLAG_NORMAL;
    g->led_mode = LTX_LED_MODE_BATTERY;
    g->vbat_scale_mv = 1000;

    for (int i = 0; i < 5; i++) {
        ltx_calib_defaults(&g->calib[i], i);
    }

    g->adc_filter.window_size = 8;
    g->adc_filter.hysteresis = 3;
    g->adc_filter.trim_extremes = 0;

    g->buzzer.enabled = 1;
    g->buzzer.volume = 60;
    g->buzzer.key_beep = 1;
    g->buzzer.switch_beep = 1;
    g->buzzer.mix_midtone_beep = 1;
    g->buzzer.link_tone_beep = 1;
    g->buzzer.default_freq_hz = 2700;
    g->buzzer.low_vbat_mv = 6800;

    g->buttons.m_short_click = LTX_BTN_ACT_ELRS_FINDER;
    g->buttons.m_double_click = LTX_BTN_ACT_NONE;
    g->buttons.m_long_hold = LTX_BTN_ACT_ELRS_BIND;
    g->buttons.pwr_short_click = LTX_BTN_ACT_NONE;
    g->buttons.pwr_double_click = LTX_BTN_ACT_MUTE_BUZZER;
    g->buttons.combo_m_plus_pwr = LTX_BTN_ACT_TOGGLE_RF;
    g->buttons.power_hold_ms = LTX_POWER_ON_HOLD_MS;
    g->buttons.m_hold_ms = 2000U;

    g->alarms.lowbat_beeps = 3;
    g->alarms.lowbat_interval_s = 10;
    g->alarms.rf_link_beeps = 1;
    g->alarms.finder_far_dbm = -110;
    g->alarms.finder_near_dbm = -40;

    for (uint8_t i = 0; i < LTX_MAX_MODELS; i++) {
        ltx_model_init_defaults(&s->models[i], i);
    }

    ltx_storage_seal(s);
}

static const char *k_default_model_names[LTX_MAX_MODELS] = { "MODEL 01 QUAD",  "MODEL 02 WING", "MODEL 03 PLANE",
                                                             "MODEL 04LR 915", "MODEL 05 SIM",  "MODEL 06 VTAIL",
                                                             "MODEL 07 MICRO", "MODEL 08 CINE", "MODEL 09 RACER",
                                                             "MODEL 10 TEST" };

void ltx_model_init_defaults(ltx_model_t *m, uint8_t idx)
{
    memset(m, 0, sizeof(*m));
    m->model_id = (idx < LTX_MAX_MODELS) ? idx : 0;
    const char *def_name = k_default_model_names[m->model_id];
    strncpy(m->name, def_name, sizeof(m->name) - 1);
    m->stick_mode = 2;

    m->switch_cfg[0] = LTX_SW_CFG_TOGGLE_CLICK;
    m->switch_cfg[1] = LTX_SW_CFG_3POS;
    m->switch_cfg[2] = LTX_SW_CFG_3POS;
    m->switch_cfg[3] = LTX_SW_CFG_TOGGLE_CLICK;
    m->switch_cfg[4] = LTX_SW_CFG_2POS; /* SE latches physically (push-to-lock) */

    m->saved_sw_state[0] = 0;
    m->saved_sw_state[1] = 1;
    m->saved_sw_state[2] = 1;
    m->saved_sw_state[3] = 0;
    m->saved_sw_state[4] = 0;

    for (int c = 0; c < LTX_MAX_CURVES; c++) ltx_curve_defaults(m->curves[c]);

    static const uint8_t def_in_src[5] = { LTX_SRC_AIL, LTX_SRC_ELE, LTX_SRC_THR, LTX_SRC_RUD, LTX_SRC_POT };
    for (int i = 0; i < 5; i++) {
        m->inputs[i].dest_input = (uint8_t)i;
        m->inputs[i].src = def_in_src[i];
        m->inputs[i].weight = 100;
        m->inputs[i].offset = 0;
        m->inputs[i].expo = 0;
        m->inputs[i].curve_idx = 0;
        m->inputs[i].sw = LTX_SW_ALWAYS;
        m->inputs[i].trim_en = (i < 4) ? 1 : 0;
    }

    /* CH1..CH4 = I1..I4 (AETR), CH5 = SE, CH6 = SA, CH7 = SB, CH8 = SC, CH9 = SD, CH10 = I5 (pot) */
    static const uint8_t def_mix_src[10] = { LTX_SRC_IN1, LTX_SRC_IN2, LTX_SRC_IN3, LTX_SRC_IN4, LTX_SRC_SE,
                                             LTX_SRC_SA,  LTX_SRC_SB,  LTX_SRC_SC,  LTX_SRC_SD,  LTX_SRC_IN5 };
    for (int i = 0; i < 10; i++) {
        m->mixes[i].dest_ch = (uint8_t)i;
        m->mixes[i].src = def_mix_src[i];
        m->mixes[i].weight = 100;
        m->mixes[i].offset = 0;
        m->mixes[i].expo = 0;
        m->mixes[i].curve_idx = 0;
        m->mixes[i].sw = LTX_SW_ALWAYS;
        m->mixes[i].mltpx = LTX_MLTPX_ADD;
        m->mixes[i].slow_up = 0;
        m->mixes[i].slow_down = 0;
        m->mixes[i].midtone_beep = (i == 9) ? 1 : 0;
    }

    /* Model 2 (flying wing): elevon mix on CH1/CH2 */
    if (m->model_id == 1) {
        m->mixes[0].dest_ch = 0;
        m->mixes[0].src = LTX_SRC_IN1;
        m->mixes[0].weight = 50;
        m->mixes[1].dest_ch = 0;
        m->mixes[1].src = LTX_SRC_IN2;
        m->mixes[1].weight = 50;
        m->mixes[2].dest_ch = 1;
        m->mixes[2].src = LTX_SRC_IN2;
        m->mixes[2].weight = 50;
        m->mixes[3].dest_ch = 1;
        m->mixes[3].src = LTX_SRC_IN1;
        m->mixes[3].weight = -50;
        for (int ch = 2; ch < 10; ch++) {
            int mi = ch + 2;
            m->mixes[mi].dest_ch = (uint8_t)ch;
            m->mixes[mi].src = def_mix_src[ch];
            m->mixes[mi].weight = 100;
            m->mixes[mi].sw = LTX_SW_ALWAYS;
            m->mixes[mi].mltpx = LTX_MLTPX_ADD;
            m->mixes[mi].midtone_beep = (ch == 9) ? 1 : 0;
        }
    }

    for (int ch = 0; ch < LTX_T8L_CHANNELS; ch++) {
        m->outputs[ch].subtrim = 0;
        m->outputs[ch].min_pct = -100;
        m->outputs[ch].max_pct = 100;
        m->outputs[ch].inverted = 0;
        m->outputs[ch].failsafe_pct = (ch == 2) ? -100 : 0;
    }

    m->thr_warning = 1;
    m->thr_warn_src = 0;
    m->thr_warn_pos = LTX_THR_WARN_DEFAULT_POS;
    memset(m->sw_warning, 0, sizeof(m->sw_warning));
}
