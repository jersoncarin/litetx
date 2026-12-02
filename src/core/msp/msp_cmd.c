/*
 * This file is part of LiteTX.
 *
 * Copyright (c) 2026 Jerson Carin
 *
 * LiteTX is licensed under the GNU General Public License v2.0 (GPL-2.0).
 * See the LICENSE file in the project root for details.
 */

#include "../include/ltx_internal.h"
#include "ltx_msp_internal.h"

bool ltx_msp_cmd_info(ltx_msp_req_t *r, uint16_t cmd)
{
    ltx_core_t *core = r->core;
    uint8_t *resp = r->resp;
    ltx_model_t *active_m = &core->store.models[ltx_msp_active_idx(core)];

    switch (cmd) {
    case MSP_API_VERSION:
        resp[0] = 0; /* MSP protocol version */
        resp[1] = 2; /* API major */
        resp[2] = 0; /* API minor */
        r->rlen = 3;
        break;

    case MSP_FC_VARIANT:
        memcpy(resp, "LTTX", 4);
        r->rlen = 4;
        break;

    case MSP_FC_VERSION:
        resp[0] = LTX_VERSION_MAJOR;
        resp[1] = LTX_VERSION_MINOR;
        resp[2] = LTX_VERSION_PATCH;
        r->rlen = 3;
        break;

    case MSP_BOARD_INFO:
        memcpy(resp, "T8L ", 4);
        resp[4] = 1;
        resp[5] = 0; /* HW rev */
        resp[6] = 0;
        resp[7] = 0; /* target capabilities, none */
        resp[8] = 6; /* target name length */
        memcpy(&resp[9], "LiteTX", 6);
        r->rlen = 15;
        break;

    case MSP_NAME: {
        /* The stored name may lack a NUL, and strnlen is not C99 */
        const char *nul = (const char *)memchr(active_m->name, 0, sizeof(active_m->name));
        r->rlen = (uint16_t)(nul ? (size_t)(nul - active_m->name) : sizeof(active_m->name));
        memcpy(resp, active_m->name, r->rlen);
        break;
    }

    case MSP_SET_NAME:
        if (r->len > 0) {
            uint16_t n = (r->len < 15) ? r->len : 15;
            memset(active_m->name, 0, sizeof(active_m->name));
            memcpy(active_m->name, r->payload, n);
            core->ram_state_dirty = true;
        }
        r->rlen = 0;
        break;

    case MSP_RC:
        for (int i = 0; i < LTX_T8L_CHANNELS; i++) {
            uint16_t us = core->ch_pwm_us[i];
            resp[i * 2] = (uint8_t)(us & 0xFFU);
            resp[i * 2 + 1] = (uint8_t)((us >> 8) & 0xFFU);
        }
        r->rlen = LTX_T8L_CHANNELS * 2;
        break;

    case MSP_ANALOG: {
        resp[0] = (uint8_t)(core->vbat_mv / 100U); /* 0.1 V */
        resp[1] = 0;
        resp[2] = 0; /* mAh drawn */
        uint16_t rssi1023 = (uint16_t)((core->telem.uplink_lq * 1023U) / 100U);
        resp[3] = (uint8_t)(rssi1023 & 0xFFU);
        resp[4] = (uint8_t)((rssi1023 >> 8) & 0xFFU);
        resp[5] = 0;
        resp[6] = 0; /* amperage */
        resp[7] = (uint8_t)((core->vbat_mv / 10U) & 0xFFU);
        resp[8] = (uint8_t)(((core->vbat_mv / 10U) >> 8) & 0xFFU);
        r->rlen = 9;
        break;
    }

    default: return false;
    }
    return true;
}

static void build_status(const ltx_core_t *core, ltx_msp_status_payload_t *st)
{
    uint8_t active_idx = ltx_msp_active_idx(core);
    const ltx_model_t *active_m = &core->store.models[active_idx];

    memset(st, 0, sizeof(*st));
    st->power_state = (uint8_t)core->power_state;
    st->usb_mode = (uint8_t)core->usb_mode;
    st->power_led_countdown = core->power_led_countdown;
    st->active_model_idx = active_idx;
    memcpy(st->active_model_name, active_m->name, 16);
    st->vbat_mv = core->vbat_mv;
    st->vbat_pct = core->vbat_pct;
    st->charging = core->charging ? 1 : 0;
    st->signal_connected = core->telem.connected;
    st->signal_bars = core->telem.signal_bars;
    st->uplink_rssi_dbm = core->telem.uplink_rssi_dbm;
    st->uplink_lq = core->telem.uplink_lq;
    st->uplink_snr = core->telem.uplink_snr;
    st->tx_power_mw = core->telem.tx_power_mw;
    st->int_rf_active = core->int_rf_active ? 1 : 0;
    st->rf_force_on = core->rf_force_on ? 1 : 0;
    memcpy(st->leds, core->leds, 6);
    memcpy(st->sw_state, core->sw_state, LTX_NUM_SWITCHES);
    st->btn_m_down = core->btn_m_down ? 1 : 0;
    st->btn_pwr_down = core->btn_pwr_down ? 1 : 0;
    memcpy(st->trims, active_m->trims, sizeof(st->trims));
    for (int i = 0; i < 5; i++) st->adc_filtered[i] = core->adc_filtered[i];
    memcpy(st->ch_pwm_us, core->ch_pwm_us, sizeof(st->ch_pwm_us));
    memcpy(st->ch_pct_x10, core->ch_pct_x10, sizeof(st->ch_pct_x10));
    st->buzzer_freq_hz = core->buzzer_active_freq;
    st->ram_state_dirty = core->ram_state_dirty ? 1 : 0;
    st->flash_write_count = core->flash_write_count;
    st->warnings = ltx_active_warnings(core);
    st->finder_active = core->finder_active ? 1 : 0;
    st->finder_strength = core->finder_strength;
    st->finder_kind = core->finder_kind;
    st->finder_avg_dbm = (int8_t)ltx_clamp_i32(core->finder_avg_x10 / 10, -128, 0);
    st->last_beep_reason = core->last_beep_reason;
    st->reset_reason = core->reset_reason;
}

bool ltx_msp_cmd_status(ltx_msp_req_t *r, uint16_t cmd)
{
    if (cmd != MSP2_LTX_STATUS) return false;
    if (r->len >= 1 && r->payload[0] == 1U && r->core->power_state != LTX_PWR_OFF) {
        ltx_beep_set_reason(r->core, LTX_BEEP_SRC_SYSTEM);
        ltx_beep_normal(r->core, LTX_BEEP_MS); /* WebUI initial connect handshake */
    }
    build_status(r->core, &r->scratch->status);
    r->rlen = (uint16_t)sizeof(ltx_msp_status_payload_t);
    return true;
}

/* 0..9 = that model, 0xFF = active model (only if allow_active), anything else is invalid */
static bool resolve_model_idx(const ltx_core_t *core, uint8_t req_idx, bool allow_active, uint8_t *out_idx)
{
    if (req_idx < LTX_MAX_MODELS) {
        *out_idx = req_idx;
        return true;
    }
    if (allow_active && req_idx == 0xFFU && core->store.global.active_model_idx < LTX_MAX_MODELS) {
        *out_idx = core->store.global.active_model_idx;
        return true;
    }
    return false;
}

static void set_global(ltx_msp_req_t *r)
{
    ltx_core_t *core = r->core;
    ltx_global_t *g = &core->store.global;
    if (r->len < sizeof(*g)) {
        r->ok = false;
        return;
    }
    ltx_global_t *tmp = &r->scratch->global;
    memcpy(tmp, r->payload, sizeof(*tmp));
    if (tmp->active_model_idx < LTX_MAX_MODELS && ltx_global_is_valid(tmp)) {
        uint8_t prev_active = g->active_model_idx;
        uint8_t prev_dfu = g->dfu_boot_flag;
        uint8_t prev_rf_off = g->rf_off;
        uint8_t next_active = tmp->active_model_idx;
        memcpy(g, tmp, sizeof(*g));
        g->dfu_boot_flag = prev_dfu; /* DFU is armed only via MSP2_LTX_ENTER_DFU */
        if (next_active != prev_active) {
            ltx_core_select_model(core, next_active);
        }
        if (g->rf_off != prev_rf_off && ltx_rf_state(core->power_state) && !core->rf_restore_pending) {
            ltx_apply_rf(core);
        }
        core->ram_state_dirty = true;
        r->resp[0] = 1;
        r->rlen = 1;
    } else {
        r->ok = false;
    }
}

static void set_model(ltx_msp_req_t *r)
{
    ltx_core_t *core = r->core;
    if (r->len < sizeof(ltx_model_t)) {
        r->ok = false;
        return;
    }
    /* Work on an aligned copy, the payload may be unaligned */
    ltx_model_t *tmp = &r->scratch->model;
    memcpy(tmp, r->payload, sizeof(*tmp));
    uint8_t idx = 0;
    if (!resolve_model_idx(core, tmp->model_id, false, &idx)) {
        r->ok = false; /* never fall back to overwriting the active model */
        return;
    }
    tmp->model_id = idx;
    tmp->name[sizeof(tmp->name) - 1U] = '\0';
    if (!ltx_model_is_valid(tmp)) {
        r->ok = false;
        return;
    }
    const ltx_model_t *old = &core->store.models[idx];
    bool sw_cfg_changed = (memcmp(old->switch_cfg, tmp->switch_cfg, sizeof(tmp->switch_cfg)) != 0);
    bool mid_changed = (old->crsf_model_id != tmp->crsf_model_id);
    memcpy(&core->store.models[idx], tmp, sizeof(ltx_model_t));
    if (idx == core->store.global.active_model_idx) {
        if (sw_cfg_changed) core->sw_prime = true;
        if (mid_changed && ltx_rf_state(core->power_state) && core->int_rf_active && !core->rf_restore_pending) {
            ltx_elrs_send_model_id(core);
            ltx_elrs_reload_tx_slot(core);
        }
    }
    core->ram_state_dirty = true;
    r->resp[0] = 1;
    r->rlen = 1;
}

/* payload[0] = 0..9, no payload = active model (legacy) */
static void reset_model(ltx_msp_req_t *r)
{
    ltx_core_t *core = r->core;
    uint8_t idx = ltx_msp_active_idx(core);
    if (r->len >= 1 && !resolve_model_idx(core, r->payload[0], false, &idx)) {
        r->ok = false;
        return;
    }
    uint8_t prev_mid = core->store.models[idx].crsf_model_id;
    ltx_model_init_defaults(&core->store.models[idx], idx);
    if (idx == core->store.global.active_model_idx) {
        for (int i = 0; i < LTX_NUM_SWITCHES; i++) {
            core->sw_state[i] = core->store.models[idx].saved_sw_state[i];
        }
        core->sw_prime = true;
        memset(core->mix_slow_state, 0, sizeof(core->mix_slow_state));
        memset(core->mix_slow_q, 0, sizeof(core->mix_slow_q));
        memset(core->mix_prev_val, 0, sizeof(core->mix_prev_val));
        memset(core->ch_mix_prev, 0, sizeof(core->ch_mix_prev));
        memset(core->ls_state, 0, sizeof(core->ls_state));
        memset(core->ls_sticky_prev_set, 0, sizeof(core->ls_sticky_prev_set));
        memset(core->ls_sticky_prev_rst, 0, sizeof(core->ls_sticky_prev_rst));
        memset(core->sf_prev_active, 0, sizeof(core->sf_prev_active));
        if (ltx_rf_state(core->power_state) && !core->rf_restore_pending) {
            ltx_restore_rf(core, core->store.models[idx].crsf_model_id != prev_mid);
        }
    }
    core->ram_state_dirty = true;
    r->resp[0] = 1;
    r->rlen = 1;
}

bool ltx_msp_cmd_config(ltx_msp_req_t *r, uint16_t cmd)
{
    ltx_core_t *core = r->core;
    ltx_global_t *g = &core->store.global;
    uint8_t *resp = r->resp;

    switch (cmd) {
    case MSP2_LTX_GET_GLOBAL:
        memcpy(resp, g, sizeof(*g));
        r->rlen = (uint16_t)sizeof(*g);
        break;

    case MSP2_LTX_SET_GLOBAL: set_global(r); break;

    case MSP2_LTX_GET_MODEL: {
        uint8_t idx = ltx_msp_active_idx(core);
        if (r->len >= 1 && !resolve_model_idx(core, r->payload[0], true, &idx)) {
            r->ok = false;
            break;
        }
        memcpy(resp, &core->store.models[idx], sizeof(ltx_model_t));
        r->rlen = (uint16_t)sizeof(ltx_model_t);
        break;
    }

    case MSP2_LTX_SET_MODEL: set_model(r); break;

    case MSP2_LTX_GET_MODEL_LIST:
        resp[0] = g->active_model_idx;
        resp[1] = LTX_MAX_MODELS;
        for (int i = 0; i < LTX_MAX_MODELS; i++) {
            memcpy(&resp[2 + i * 16], core->store.models[i].name, 16);
        }
        r->rlen = (uint16_t)(2 + LTX_MAX_MODELS * 16);
        break;

    case MSP2_LTX_SELECT_MODEL:
        if (r->len >= 1 && ltx_core_select_model(core, r->payload[0])) {
            resp[0] = g->active_model_idx;
            r->rlen = 1;
        } else {
            r->ok = false;
        }
        break;

    case MSP2_LTX_RESET_MODEL: reset_model(r); break;

    case MSP2_LTX_SAVE_FLASH: {
        uint32_t w0 = core->flash_write_count;
        resp[0] = ltx_save_if_changed(core) ? 1 : 0; /* no erase when flash already matches */
        if (core->flash_write_count != w0 && core->power_state != LTX_PWR_OFF) {
            ltx_beep_set_reason(core, LTX_BEEP_SRC_SYSTEM);
            ltx_beep_normal(core, LTX_BEEP_MS);
        }
        r->rlen = 1;
        break;
    }

    default: return false;
    }
    return true;
}

static void passthrough(ltx_msp_req_t *r)
{
    if (r->len < 1) {
        r->ok = false;
        return;
    }
    uint8_t enable = r->payload[0];
    uint8_t module = (r->len >= 2) ? r->payload[1] : 0; /* only 0 (internal) exists */
    if (enable) {
        if (module != 0 || !ltx_core_enter_passthrough(r->core)) {
            if (module == 0 && r->core->power_state == LTX_PWR_RUNNING && !r->core->int_rf_active) {
                ltx_beep_set_reason(r->core, LTX_BEEP_SRC_ELRS_ERROR);
                ltx_beep_error(r->core);
            }
            r->ok = false; /* not RUNNING in VCP mode or RF is off */
        } else {
            r->resp[0] = 1;
            r->rlen = 1;
        }
    } else {
        ltx_core_exit_passthrough(r->core);
        r->resp[0] = 0;
        r->rlen = 1;
    }
}

bool ltx_msp_cmd_system(ltx_msp_req_t *r, uint16_t cmd)
{
    ltx_core_t *core = r->core;
    uint8_t *resp = r->resp;

    switch (cmd) {
    case MSP_SET_REBOOT:
        /* Plain reset, never DFU */
        resp[0] = 1;
        r->rlen = 1;
        ltx_core_reboot(core);
        break;

    case MSP2_LTX_ENTER_DFU:
        if (core->power_state != LTX_PWR_OFF) {
            resp[0] = 1;
            r->rlen = 1;
            ltx_core_enter_dfu(core);
        } else {
            r->ok = false;
        }
        break;

    case MSP2_LTX_CALIBRATE:
        /* ltx_core_calibration() does the state checks */
        if (r->len >= 1 && r->payload[0] <= 4U && ltx_core_calibration(core, r->payload[0])) {
            resp[0] = 1;
            r->rlen = 1;
        } else {
            r->ok = false;
        }
        break;

    case MSP2_LTX_SIM_CONTROL:
        r->ok = false; /* the virtual server handles it before the core */
        break;

    case MSP2_LTX_PASSTHROUGH: passthrough(r); break;

    case MSP2_LTX_FINDER:
        if (r->len < 1 || core->power_state != LTX_PWR_RUNNING || !ltx_finder_set(core, r->payload[0] != 0)) {
            if (r->len >= 1 && r->payload[0] != 0 && core->power_state == LTX_PWR_RUNNING && !core->int_rf_active) {
                ltx_beep_set_reason(core, LTX_BEEP_SRC_ELRS_ERROR);
                ltx_beep_error(core);
            }
            r->ok = false;
            break;
        }
        resp[0] = core->finder_on ? 1 : 0;
        r->rlen = 1;
        break;

    case MSP2_LTX_FORCE_RF:
        if (r->len < 1 || !ltx_rf_state(core->power_state)) {
            r->ok = false;
            break;
        }
        core->rf_force_on = (r->payload[0] != 0U);
        if (core->rf_force_on) {
            if (!core->int_rf_active) ltx_set_rf(core, true);
        } else {
            ltx_apply_rf(core);
        }
        resp[0] = core->rf_force_on ? 1 : 0;
        r->rlen = 1;
        break;

    default: return false;
    }
    return true;
}

bool ltx_msp_cmd_elrs(ltx_msp_req_t *r, uint16_t cmd)
{
    ltx_core_t *core = r->core;
    uint8_t *resp = r->resp;

    switch (cmd) {
    case MSP2_LTX_ELRS_CMD:
        /* See ltx_elrs_command(). Anything else is NACKed. */
        if (r->len >= 1 && r->payload[0] <= 1U && ltx_elrs_command(core, r->payload[0])) {
            resp[0] = 1;
            r->rlen = 1;
        } else {
            if (r->len >= 1 && r->payload[0] <= 1U && !core->int_rf_active) {
                ltx_beep_set_reason(core, LTX_BEEP_SRC_ELRS_ERROR);
                ltx_beep_error(core);
            }
            r->ok = false;
        }
        break;

    case MSP2_LTX_ELRS_LUA_RELOAD: {
        uint8_t target_addr = (r->len >= 1 && r->payload[0] != 0) ? r->payload[0] : 0xEE;
        ltx_elrs_start_discovery(core, target_addr);
        resp[0] = core->elrs_lua.scan_state;
        r->rlen = 1;
        break;
    }

    case MSP2_LTX_ELRS_LUA_READ:
        memcpy(resp, &core->elrs_lua, sizeof(core->elrs_lua));
        r->rlen = (uint16_t)sizeof(core->elrs_lua);
        break;

    case MSP2_LTX_ELRS_LUA_WRITE:
        if (r->len >= 3 && core->int_rf_active) {
            uint16_t raw_len = (uint16_t)(r->len - 2U);
            uint8_t dlen = (raw_len > LTX_ELRS_WRITE_MAX_LEN) ? (uint8_t)LTX_ELRS_WRITE_MAX_LEN : (uint8_t)raw_len;
            ltx_elrs_write_raw(core, r->payload[0], r->payload[1], &r->payload[2], dlen);
            resp[0] = 1;
            r->rlen = 1;
        } else {
            if (r->len >= 3 && !core->int_rf_active) {
                ltx_beep_set_reason(core, LTX_BEEP_SRC_ELRS_ERROR);
                ltx_beep_error(core);
            }
            r->ok = false;
        }
        break;

    case MSP2_LTX_TELEMETRY:
        if (r->len >= 1 && r->payload[0] == 1U) {
            ltx_reset_telem(core);
        }
        memcpy(resp, &core->telem, sizeof(core->telem));
        r->rlen = (uint16_t)sizeof(core->telem);
        break;

    default: return false;
    }
    return true;
}
