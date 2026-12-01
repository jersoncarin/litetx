/*
 * This file is part of LiteTX.
 *
 * Copyright (c) 2026 Jerson Carin
 *
 * LiteTX is licensed under the GNU General Public License v2.0 (GPL-2.0).
 * See the LICENSE file in the project root for details.
 */

#include "../include/ltx_internal.h"

void ltx_core_boot(ltx_core_t *core, const ltx_hal_t *hal, bool call_hal_init, uint32_t write_count)
{
    memset(core, 0, sizeof(*core));
    core->hal = hal;
    core->flash_write_count = write_count;
    if (call_hal_init && hal->init) hal->init();
    core->reset_reason = hal->reset_reason ? hal->reset_reason() : LTX_RESET_POR;

    ltx_storage_load(core);

    ltx_model_t *m = &core->store.models[core->store.global.active_model_idx];
    for (int i = 0; i < LTX_NUM_SWITCHES; i++) {
        core->sw_state[i] = m->saved_sw_state[i];
    }

    strncpy(core->telem.tx_module_name, "T8L Int ELRS 2.4G", sizeof(core->telem.tx_module_name) - 1);
    strncpy(core->telem.rx_name, "ELRS 2.4G RX", sizeof(core->telem.rx_name) - 1);
    core->elrs_lua.target_addr = 0xEE;

    core->power_state = LTX_PWR_OFF;
    core->usb_mode = LTX_USB_MODE_OFF;
    core->chg_anim_start_ms = hal->millis();
    core->off_idle_start_ms = hal->millis();
    hal->gpio_write(LTX_PIN_PWR_HOLD, false);
    ltx_int_rf_power(core, false);
    ltx_update_leds(core);
}

void ltx_core_init(ltx_core_t *core, const ltx_hal_t *hal)
{
    ltx_core_boot(core, hal, true, 0);
}

/* RUNNING, TURNING_OFF and CALIBRATING keep the link alive */
static void rf_and_outputs(ltx_core_t *core, uint32_t now_ms, uint16_t dt_ms)
{
    if (core->rf_restore_pending && (int32_t)(now_ms - core->rf_restore_ms) >= 0) {
        core->rf_restore_pending = false;
        ltx_apply_rf(core);
    }

    ltx_model_t *m = &core->store.models[core->store.global.active_model_idx];
    ltx_scan_switches(core, m, now_ms);
    ltx_scan_trims(core, m, now_ms, core->power_state != LTX_PWR_CALIBRATING);
    ltx_run_mixer(core, dt_ms);
    ltx_startup_warnings_tick(core, m, now_ms); /* holds RC frames until throttle/switches are safe */

    ltx_core_rc_service(core);
    if (core->int_rf_active) ltx_crsf_rx_poll(core);
    ltx_link_timeout_tick(core, now_ms);
    ltx_rf_alarms_tick(core);
    ltx_finder_tick(core, now_ms);
    ltx_rc_sync_tick(core, now_ms);
    ltx_elrs_discovery_tick(core, now_ms);
    ltx_hid_tick(core, now_ms);
}

static void msp_vcp_tick(ltx_core_t *core)
{
    static uint8_t vcp_in[256];
    static uint8_t vcp_out[3072];
    uint16_t vn = core->hal->usb_vcp_recv(vcp_in, sizeof(vcp_in));
    if (vn > sizeof(vcp_in)) vn = sizeof(vcp_in);
    /* Run even with no new bytes: frames held back by a full reply buffer still need
     * handling, and the parser's inter-byte timeout needs ticks */
    if (vn > 0 || core->msp_rx_len > 0) {
        uint16_t out_len = ltx_msp_process_bytes(core, vcp_in, vn, vcp_out, sizeof(vcp_out));
        if (out_len > 0) {
            core->hal->usb_vcp_send(vcp_out, out_len);
        }
    }
}

void ltx_core_tick(ltx_core_t *core, uint16_t dt_ms)
{
    uint32_t now_ms = core->hal->millis();

    ltx_buzzer_tick(core, now_ms);
    ltx_adc_tick(core, dt_ms);
    ltx_read_digital_inputs(core, now_ms);
    ltx_power_tick(core, now_ms);

    if (ltx_rf_state(core->power_state)) {
        rf_and_outputs(core, now_ms, dt_ms);
        ltx_low_battery_tick(core, now_ms);
    }

    if (core->power_state != LTX_PWR_PASSTHROUGH) {
        msp_vcp_tick(core);
    }

    ltx_update_leds(core);
}

/* Factory bootloader protocol: 0x5A in dfu_boot_flag (flash), then reset */
void ltx_core_enter_dfu(ltx_core_t *core)
{
    core->store.global.dfu_boot_flag = LTX_DFU_FLAG_ENTER;
    ltx_core_save_to_flash(core);
    ltx_int_rf_power(core, false);
    core->hal->system_reset(true);
}

void ltx_core_reboot(ltx_core_t *core)
{
    if (core->ram_state_dirty || ltx_rf_state(core->power_state)) {
        ltx_save_if_changed(core);
    }
    ltx_int_rf_power(core, false);
    core->hal->system_reset(false);
}

/* Battery pulled: RAM state is lost, restart like a cold power-up from flash */
void ltx_core_unplug_battery_reset(ltx_core_t *core)
{
    const ltx_hal_t *hal = core->hal;
    hal->gpio_write(LTX_PIN_PWR_HOLD, false);
    ltx_int_rf_power(core, false);
    hal->buzzer_stop();
    hal->usb_set_mode(LTX_USB_MODE_OFF);
    ltx_core_boot(core, hal, false, core->flash_write_count);
}
