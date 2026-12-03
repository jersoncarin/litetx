/*
 * This file is part of LiteTX.
 *
 * Copyright (c) 2026 Jerson Carin
 *
 * LiteTX is licensed under the GNU General Public License v2.0 (GPL-2.0).
 * See the LICENSE file in the project root for details.
 */

#include "../include/ltx_internal.h"

bool ltx_eval_switch_cond(uint8_t sw_code, const ltx_core_t *core)
{
    bool invert = (sw_code & LTX_SW_NOT_FLAG) != 0;
    uint8_t id = sw_code & 0x7FU;
    bool res = false;

    switch (id) {
    case LTX_SW_ALWAYS:     res = true; break;
    case LTX_SW_SA_LOW:     res = (core->sw_state[0] == 0); break;
    case LTX_SW_SA_HIGH:    res = (core->sw_state[0] != 0); break;
    case LTX_SW_SB_LOW:     res = (core->sw_state[1] == 0); break;
    case LTX_SW_SB_MID:     res = (core->sw_state[1] == 1); break;
    case LTX_SW_SB_HIGH:    res = (core->sw_state[1] == 2); break;
    case LTX_SW_SC_LOW:     res = (core->sw_state[2] == 0); break;
    case LTX_SW_SC_MID:     res = (core->sw_state[2] == 1); break;
    case LTX_SW_SC_HIGH:    res = (core->sw_state[2] == 2); break;
    case LTX_SW_SD_LOW:     res = (core->sw_state[3] == 0); break;
    case LTX_SW_SD_HIGH:    res = (core->sw_state[3] != 0); break;
    case LTX_SW_SE_LOW:     res = (core->sw_state[4] == 0); break;
    case LTX_SW_SE_HIGH:    res = (core->sw_state[4] != 0); break;
    case LTX_SW_BTN_M_ON:   res = core->btn_m_down || (core->btn_m_toggle_state != 0); break;
    case LTX_SW_BTN_PWR_ON: res = (core->btn_pwr_toggle_state != 0); break;
    default:
        if (id >= LTX_SW_LS1 && id <= LTX_SW_LS8) {
            res = core->ls_state[id - LTX_SW_LS1];
        }
        break;
    }
    return invert ? !res : res;
}

/* rad * 10000 -> integer degrees (-180..180), avoiding float */
static int16_t mrad10_to_deg(int16_t v)
{
    int32_t num = (int32_t)v * 573;
    return (int16_t)((num >= 0 ? (num + 50000) : (num - 50000)) / 100000);
}

/* Reads a comparison source; returns false when a telemetry sensor is disconnected or unseen */
static bool read_ls_source(const ltx_core_t *core, uint8_t src, int16_t *out)
{
    if (src < LTX_SRC_MIX_COUNT) {
        *out = core->sources[src];
        return true;
    }
    const ltx_telem_state_t *t = &core->telem;
    if (!t->connected) return false;
    uint8_t need = 0;
    int32_t val = 0;
    switch (src) {
    case LTX_SRC_TLM_RSSI:
        need = LTX_TELEM_SEEN_LINK;
        val = t->uplink_rssi_dbm;
        break;
    case LTX_SRC_TLM_LQ:
        need = LTX_TELEM_SEEN_LINK;
        val = t->uplink_lq;
        break;
    case LTX_SRC_TLM_SNR:
        need = LTX_TELEM_SEEN_LINK;
        val = t->uplink_snr;
        break;
    case LTX_SRC_TLM_TX_PWR:
        need = LTX_TELEM_SEEN_LINK;
        val = t->tx_power_mw;
        break;
    case LTX_SRC_TLM_DL_RSSI:
        need = LTX_TELEM_SEEN_LINK;
        val = t->downlink_rssi_dbm;
        break;
    case LTX_SRC_TLM_DL_LQ:
        need = LTX_TELEM_SEEN_LINK;
        val = t->downlink_lq;
        break;
    case LTX_SRC_TLM_RX_VBAT:
        need = LTX_TELEM_SEEN_BATT;
        val = (int32_t)(t->rx_vbat_mv / 100U);
        break;
    case LTX_SRC_TLM_RX_CURR:
        need = LTX_TELEM_SEEN_BATT;
        val = t->rx_curr_da;
        break;
    case LTX_SRC_TLM_RX_FUEL:
        need = LTX_TELEM_SEEN_BATT;
        val = (t->rx_fuel_mah > 32767U) ? 32767 : (int32_t)t->rx_fuel_mah;
        break;
    case LTX_SRC_TLM_RX_BATT_PCT:
        need = LTX_TELEM_SEEN_BATT;
        val = t->rx_batt_pct;
        break;
    case LTX_SRC_TLM_GPS_SATS:
        need = LTX_TELEM_SEEN_GPS;
        val = t->gps_sats;
        break;
    case LTX_SRC_TLM_GPS_SPD:
        need = LTX_TELEM_SEEN_GPS;
        val = t->gps_gspd_dkmh;
        break;
    case LTX_SRC_TLM_GPS_ALT:
        need = LTX_TELEM_SEEN_GPS;
        val = t->gps_alt_m;
        break;
    case LTX_SRC_TLM_BARO_ALT:
        need = LTX_TELEM_SEEN_BARO;
        val = t->baro_alt_dm;
        break;
    case LTX_SRC_TLM_VSPD:
        need = LTX_TELEM_SEEN_VARIO;
        val = t->vspd_cms / 10;
        break;
    case LTX_SRC_TLM_PITCH:
        need = LTX_TELEM_SEEN_ATTITUDE;
        val = mrad10_to_deg(t->pitch_mrad10);
        break;
    case LTX_SRC_TLM_ROLL:
        need = LTX_TELEM_SEEN_ATTITUDE;
        val = mrad10_to_deg(t->roll_mrad10);
        break;
    case LTX_SRC_TLM_YAW:
        need = LTX_TELEM_SEEN_ATTITUDE;
        val = mrad10_to_deg(t->yaw_mrad10);
        break;
    default: return false;
    }
    if ((t->seen_mask & need) == 0U) return false;
    *out = (int16_t)ltx_clamp_i32(val, -32768, 32767);
    return true;
}

static bool ls_approx_eq(uint8_t src, int16_t a, int16_t x)
{
    int32_t diff = (int32_t)a - (int32_t)x;
    if (diff < 0) diff = -diff;
    int32_t tol = (src >= LTX_SRC_MIX_COUNT) ? 0 : (src == LTX_SRC_VBAT_MV ? 50 : 10);
    return diff <= tol;
}

void ltx_mixer_logical_switches(ltx_core_t *core, const ltx_model_t *m, uint16_t dt_ms)
{
    for (int i = 0; i < LTX_MAX_LOGICAL_SW; i++) {
        const ltx_logical_sw_t *ls = &m->logical_sw[i];
        bool res = false;
        int16_t a = 0;
        switch (ls->func) {
        case LTX_LS_A_GT_X:     res = read_ls_source(core, ls->v1, &a) && (a > ls->v2); break;
        case LTX_LS_A_LT_X:     res = read_ls_source(core, ls->v1, &a) && (a < ls->v2); break;
        case LTX_LS_ABS_A_GT_X: res = read_ls_source(core, ls->v1, &a) && ((a < 0 ? -a : a) > ls->v2); break;
        case LTX_LS_A_EQ_X:     res = read_ls_source(core, ls->v1, &a) && ls_approx_eq(ls->v1, a, ls->v2); break;
        case LTX_LS_A_NEQ_X:    res = read_ls_source(core, ls->v1, &a) && !ls_approx_eq(ls->v1, a, ls->v2); break;
        case LTX_LS_AND: res = ltx_eval_switch_cond(ls->v1, core) && ltx_eval_switch_cond((uint8_t)ls->v2, core); break;
        case LTX_LS_OR:  res = ltx_eval_switch_cond(ls->v1, core) || ltx_eval_switch_cond((uint8_t)ls->v2, core); break;
        case LTX_LS_XOR: res = ltx_eval_switch_cond(ls->v1, core) != ltx_eval_switch_cond((uint8_t)ls->v2, core); break;
        case LTX_LS_STICKY: {
            bool set_now = ltx_eval_switch_cond(ls->v1, core);
            bool rst_now = ltx_eval_switch_cond((uint8_t)ls->v2, core);
            bool next = core->ls_state[i];
            if (set_now && !core->ls_sticky_prev_set[i]) next = true;
            if (rst_now && !core->ls_sticky_prev_rst[i]) next = false;
            core->ls_sticky_prev_set[i] = set_now;
            core->ls_sticky_prev_rst[i] = rst_now;
            res = next;
            break;
        }
        default: break;
        }
        if (ls->and_sw != LTX_SW_ALWAYS && ls->func != LTX_LS_STICKY) {
            res = res && ltx_eval_switch_cond(ls->and_sw, core);
        }
        if (ls->func != LTX_LS_STICKY && ls->delay_ds > 0U) {
            uint16_t need_ms = (uint16_t)ls->delay_ds * 100U;
            if (!res) {
                core->ls_delay_ms[i] = 0;
            } else {
                uint32_t acc = (uint32_t)core->ls_delay_ms[i] + dt_ms;
                core->ls_delay_ms[i] = (acc >= need_ms) ? need_ms : (uint16_t)acc;
                res = (core->ls_delay_ms[i] >= need_ms);
            }
        } else {
            core->ls_delay_ms[i] = 0;
        }
        core->ls_state[i] = res;
        core->sources[LTX_SRC_LS1 + i] = res ? LTX_RESX : -LTX_RESX;
    }
}

static void special_fn_rf_ctrl(ltx_core_t *core, int16_t param, bool activate)
{
    if (activate) {
        ltx_set_rf(core, param == 1);
        core->sf_rf_override = true;
    } else if (core->sf_rf_override) {
        ltx_apply_rf(core);
    }
}

static void special_fn_beep(ltx_core_t *core, int16_t pattern)
{
    /* pattern only sets the count: 3 = double, 4 = alarm (4x) */
    uint8_t count = (pattern == 3) ? 2U : (pattern == 4) ? 4U : 1U;
    ltx_beep_set_reason(core, LTX_BEEP_SRC_SPECIAL_FN);
    ltx_beep_sequence(core, core->store.global.buzzer.default_freq_hz, count);
}

void ltx_mixer_special_fn(ltx_core_t *core, const ltx_model_t *m, uint16_t dt_ms, bool ovr_on[LTX_CRSF_CHANNELS],
                          int16_t ovr_val[LTX_CRSF_CHANNELS])
{
    bool any_rf_active = false;
    bool any_finder = false;
    uint8_t pending_action = LTX_BTN_ACT_NONE;

    for (int i = 0; i < LTX_MAX_SPECIAL_FN; i++) {
        const ltx_special_fn_t *sf = &m->special_fn[i];
        if (sf->func == LTX_SF_NONE) {
            core->sf_prev_active[i] = false;
            core->sf_repeat_ms[i] = 0;
            continue;
        }
        bool active = ltx_eval_switch_cond(sf->sw, core);
        bool rising = active && !core->sf_prev_active[i];
        core->sf_prev_active[i] = active;
        if (sf->func != LTX_SF_PLAY_BEEP) core->sf_repeat_ms[i] = 0;
        if (sf->func == LTX_SF_OVERRIDE_CH) {
            if (active && sf->param1 >= 0 && sf->param1 < LTX_CRSF_CHANNELS) {
                ovr_on[sf->param1] = true;
                ovr_val[sf->param1] = (int16_t)ltx_clamp_i32((int32_t)sf->param2 * 10, -1250, 1250);
            }
        } else if (sf->func == LTX_SF_PLAY_BEEP) {
            if (!active) {
                core->sf_repeat_ms[i] = 0;
            } else if (rising) {
                special_fn_beep(core, sf->param1);
                core->sf_repeat_ms[i] = 0;
            } else if (sf->param2 > 0) {
                uint32_t period_ms = (uint32_t)sf->param2 * 1000U;
                uint32_t acc = (uint32_t)core->sf_repeat_ms[i] + dt_ms;
                if (acc >= period_ms) {
                    special_fn_beep(core, sf->param1);
                    core->sf_repeat_ms[i] = 0;
                } else {
                    core->sf_repeat_ms[i] = (uint16_t)acc;
                }
            }
        } else if (sf->func == LTX_SF_SET_RF_CTRL) {
            if (active) any_rf_active = true;
            if (rising) special_fn_rf_ctrl(core, sf->param1, true);
        } else if (sf->func == LTX_SF_ELRS_FINDER) {
            if (active) {
                if (core->int_rf_active) {
                    any_finder = true;
                } else if (rising) {
                    ltx_beep_set_reason(core, LTX_BEEP_SRC_ELRS_ERROR);
                    ltx_beep_error(core);
                }
            }
        } else if (sf->func == LTX_SF_RESET_TRIMS && rising) {
            ltx_model_t *am = &core->store.models[core->store.global.active_model_idx];
            memset(am->trims, 0, sizeof(am->trims));
            core->ram_state_dirty = true;
            ltx_beep_set_reason(core, LTX_BEEP_SRC_SPECIAL_FN);
            ltx_beep_normal(core, LTX_BEEP_MS);
        } else if (sf->func == LTX_SF_RUN_ACTION && rising && sf->sw != LTX_SW_ALWAYS &&
                   core->power_state == LTX_PWR_RUNNING && !core->startup_warn_pending) {
            if (pending_action == LTX_BTN_ACT_NONE && sf->param1 > 0 && sf->param1 < LTX_BTN_ACT_COUNT) {
                pending_action = (uint8_t)sf->param1;
            }
        }
    }

    core->finder_sf = any_finder;

    /* back to the global RF setting once no RF Power override is active */
    if (core->sf_rf_override && !any_rf_active) {
        special_fn_rf_ctrl(core, 0, false);
    }

    /* Run after the loop so actions that switch model or mode do not race with `m` */
    if (pending_action != LTX_BTN_ACT_NONE) {
        ltx_button_action(core, pending_action);
    }
}
