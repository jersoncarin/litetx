/*
 * This file is part of LiteTX.
 *
 * Copyright (c) 2026 Jerson Carin
 *
 * LiteTX is licensed under the GNU General Public License v2.0 (GPL-2.0).
 * See the LICENSE file in the project root for details.
 */

#include "../include/ltx_internal.h"

/* States in which the mixer, RC frames, telemetry and HID run */
bool ltx_rf_state(ltx_power_state_t st)
{
    return st == LTX_PWR_RUNNING || st == LTX_PWR_TURNING_OFF || st == LTX_PWR_CALIBRATING;
}

void ltx_reset_link(ltx_core_t *core)
{
    core->telem.connected = 0;
    core->telem.signal_bars = 0;
    core->telem.active_antenna = 0;
    core->telem.uplink_lq = 0;
    core->telem.downlink_lq = 0;
    core->telem.uplink_rssi_dbm = 0;
    core->telem.uplink_rssi1_dbm = 0;
    core->telem.uplink_rssi2_dbm = 0;
    core->telem.downlink_rssi_dbm = 0;
    core->telem.uplink_snr = 0;
    core->telem.downlink_snr = 0;
}

/* Clears discovered telemetry sensors while preserving device names */
void ltx_reset_telem(ltx_core_t *core)
{
    char tx_name[sizeof(core->telem.tx_module_name)];
    char rx_name[sizeof(core->telem.rx_name)];
    memcpy(tx_name, core->telem.tx_module_name, sizeof(tx_name));
    memcpy(rx_name, core->telem.rx_name, sizeof(rx_name));
    memset(&core->telem, 0, sizeof(core->telem));
    memcpy(core->telem.tx_module_name, tx_name, sizeof(tx_name));
    memcpy(core->telem.rx_name, rx_name, sizeof(rx_name));
}

void ltx_reset_crsf_rx(ltx_core_t *core)
{
    core->crsf_rx_len = 0;
    core->elrs_rd_active = false;
    core->elrs_rd_len = 0;
}

/* Tracks cold OFF -> ON transitions so UART TX stays quiet while the ESP ROM boots */
void ltx_int_rf_power(ltx_core_t *core, bool on)
{
    bool cold_on = on && !core->int_rf_powered;
    core->int_rf_powered = on;
    core->hal->int_rf_set_power(on);
    if (cold_on) {
        core->elrs_tx_quiet_active = true;
        core->elrs_tx_ready_ms = core->hal->millis() + LTX_ELRS_TX_QUIET_MS;
    } else if (!on) {
        core->elrs_tx_quiet_active = false;
    }
}

bool ltx_elrs_tx_quiet(ltx_core_t *core, uint32_t now_ms)
{
    if (!core->elrs_tx_quiet_active) return false;
    if ((int32_t)(now_ms - core->elrs_tx_ready_ms) >= 0) {
        core->elrs_tx_quiet_active = false;
        return false;
    }
    return true;
}

void ltx_set_rf(ltx_core_t *core, bool on)
{
    core->rf_restore_pending = false;
    core->int_rf_active = on;
    ltx_int_rf_power(core, on);
    ltx_reset_link(core);
    ltx_reset_crsf_rx(core);
    ltx_rc_sync_reset(core);
    core->rf_link_seen = false;
    core->rf_lost_active = false;
    if (!on) {
        core->finder_on = false;
        core->finder_active = false;
    }
    /* the module may still be booting, so give it a grace window and send the ID once heard */
    uint32_t now = core->hal->millis();
    core->elrs_id_pending = on;
    core->elrs_rx_seen = false;
    core->elrs_ready_beeped = false;
    core->elrs_boot_until_ms = on ? (now + LTX_ELRS_BOOT_GRACE_MS) : 0U;
    core->int_rf_last_rx_ms = now;
    core->last_crsf_tx_ms = now;
    ltx_elrs_start_discovery(core, 0xEE);
}

void ltx_apply_rf(ltx_core_t *core)
{
    core->sf_rf_override = false;
    ltx_set_rf(core, core->rf_force_on || core->store.global.rf_off == 0U);
}

/* After a model change or reset: re-apply RF if overridden, otherwise send the model's Receiver ID */
void ltx_restore_rf(ltx_core_t *core, bool model_id_changed)
{
    bool want_rf = core->rf_force_on || core->store.global.rf_off == 0U;
    if (core->sf_rf_override || core->int_rf_active != want_rf) {
        ltx_apply_rf(core);
    } else if (core->int_rf_active) {
        ltx_elrs_send_model_id(core);
        if (model_id_changed) ltx_elrs_reload_tx_slot(core);
    }
}

uint32_t ltx_rc_period_us(const ltx_core_t *core)
{
    uint32_t p = core->rc_sched.period_us;
    return p ? p : LTX_RC_DEFAULT_PERIOD_US;
}

void ltx_core_rc_service(ltx_core_t *core)
{
    ltx_rc_sched_t *s = &core->rc_sched;
    if (!ltx_rf_state(core->power_state) || !core->int_rf_active || core->startup_warn_pending ||
        ltx_elrs_tx_quiet(core, core->hal->millis())) {
        s->armed = false;
        return;
    }

    uint32_t now = ltx_micros(core);
    uint32_t period = ltx_rc_period_us(core);
    int32_t late = (int32_t)(now - s->next_due_us);
    /* due further ahead than any legal shift: stale schedule (micros wrapped) */
    if (!s->armed || late < -2 * (int32_t)LTX_RC_MAX_PERIOD_US) {
        s->next_due_us = now;
        s->armed = true;
        late = 0;
    }
    if (late < 0) return;

    /* fixed-rate grid; after a stall longer than a period, restart it instead of bursting */
    s->next_due_us = ((uint32_t)late >= period) ? now + period : s->next_due_us + period;

    /* ELRS treats RC frames after a pause as a new handset and waits for the Receiver ID */
    if (core->hal->millis() - core->last_crsf_tx_ms >= LTX_ELRS_QUIET_MS) core->elrs_id_pending = true;
    uint8_t frame[26];
    ltx_crsf_pack_channels(core->ch_crsf, frame);
    core->hal->int_rf_send(frame, 26);
    core->last_crsf_tx_ms = core->hal->millis();
}
