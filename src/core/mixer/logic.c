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

void ltx_mixer_logical_switches(ltx_core_t *core, const ltx_model_t *m)
{
    for (int i = 0; i < LTX_MAX_LOGICAL_SW; i++) {
        const ltx_logical_sw_t *ls = &m->logical_sw[i];
        bool res = false;
        int16_t a = (ls->v1 < LTX_SRC_COUNT) ? core->sources[ls->v1] : 0;
        switch (ls->func) {
        case LTX_LS_A_GT_X:     res = (a > ls->v2); break;
        case LTX_LS_A_LT_X:     res = (a < ls->v2); break;
        case LTX_LS_ABS_A_GT_X: res = ((a < 0 ? -a : a) > ls->v2); break;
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

void ltx_mixer_special_fn(ltx_core_t *core, const ltx_model_t *m, bool ovr_on[LTX_CRSF_CHANNELS],
                          int16_t ovr_val[LTX_CRSF_CHANNELS])
{
    bool any_rf_active = false;
    bool any_finder = false;
    uint8_t pending_action = LTX_BTN_ACT_NONE;

    for (int i = 0; i < LTX_MAX_SPECIAL_FN; i++) {
        const ltx_special_fn_t *sf = &m->special_fn[i];
        if (sf->func == LTX_SF_NONE) {
            core->sf_prev_active[i] = false;
            continue;
        }
        bool active = ltx_eval_switch_cond(sf->sw, core);
        bool rising = active && !core->sf_prev_active[i];
        core->sf_prev_active[i] = active;
        if (sf->func == LTX_SF_OVERRIDE_CH) {
            if (active && sf->param1 >= 0 && sf->param1 < LTX_CRSF_CHANNELS) {
                ovr_on[sf->param1] = true;
                ovr_val[sf->param1] = (int16_t)ltx_clamp_i32((int32_t)sf->param2 * 10, -1250, 1250);
            }
        } else if (sf->func == LTX_SF_PLAY_BEEP) {
            if (rising) special_fn_beep(core, sf->param1);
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
