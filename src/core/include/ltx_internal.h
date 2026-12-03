/*
 * This file is part of LiteTX.
 *
 * Copyright (c) 2026 Jerson Carin
 *
 * LiteTX is licensed under the GNU General Public License v2.0 (GPL-2.0).
 * See the LICENSE file in the project root for details.
 */

#ifndef LTX_INTERNAL_H
#define LTX_INTERNAL_H

#include "litetx_core.h"
#include <string.h>

#define LTX_DOUBLE_CLICK_MS     450U  /* switch double-click mode */
#define LTX_BTN_DOUBLE_CLICK_MS 450U  /* M / Power: release to second press (slow double clicks count) */
#define LTX_LED_MODE_SHOW_MS    1000U /* LED_MODE action: all 4 LEDs on this long */
#define LTX_TRIM_BEEP_CENTER_HZ 4000
#define LTX_TRIM_BEEP_SPAN_HZ   1300 /* +-1300 Hz at full trim (2700..5300 Hz) */
#define LTX_TRIM_BEEP_MS        50U
#define LTX_BEEP_MS             100U
#define LTX_BEEP_ERROR_MS       500U /* long error beep (e.g. ELRS action with RF off) */

uint8_t ltx_crc8_d5(const uint8_t *data, uint32_t len);
uint8_t ltx_crc8_ba(const uint8_t *data, uint32_t len);
uint32_t ltx_crc32_ieee(const uint8_t *data, uint32_t len);

static inline int32_t ltx_clamp_i32(int32_t v, int32_t lo, int32_t hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

/* Length of a string that may not be NUL-terminated within avail bytes */
static inline uint16_t ltx_bounded_strlen(const uint8_t *s, uint16_t avail)
{
    uint16_t n = 0;
    while (n < avail && s[n] != 0U) n++;
    return n;
}

/* Copy n bytes into dst, always NUL-terminated, rest zero-filled */
static inline void ltx_copy_str(char *dst, uint16_t dst_size, const uint8_t *src, uint16_t n)
{
    if (dst_size == 0U) return;
    if (n > (uint16_t)(dst_size - 1U)) n = (uint16_t)(dst_size - 1U);
    memset(dst, 0, dst_size);
    if (n > 0U) memcpy(dst, src, n);
}

static inline uint32_t ltx_micros(const ltx_core_t *core)
{
    return core->hal->micros ? core->hal->micros() : core->hal->millis() * 1000U;
}

/* Storage, defaults, validation */
void ltx_calib_defaults(ltx_calib_t *c, int i);
bool ltx_sanitize_global(ltx_global_t *g, bool fix);
bool ltx_sanitize_model(ltx_model_t *m, bool fix);
bool ltx_storage_sanitize_all(ltx_storage_t *s);
void ltx_curve_defaults(int8_t pts[LTX_CURVE_POINTS]);
void ltx_storage_load(ltx_core_t *core);
bool ltx_save_if_changed(ltx_core_t *core);

/* Stick mode and switch configuration */
extern const uint8_t ltx_mode_map[4][4];
uint8_t ltx_stick_mode_idx(const ltx_model_t *m);
uint8_t ltx_trim_func_for_phys(uint8_t mode_idx, uint8_t phys);
uint8_t ltx_effective_sw_cfg(int i, uint8_t cfg);
bool ltx_sw_cfg_is_toggle(uint8_t eff_cfg);

/* Analog, digital inputs, switches, trims */
void ltx_adc_tick(ltx_core_t *core, uint16_t dt_ms);
uint8_t ltx_decode_trim_ladder(uint16_t adc);
void ltx_read_digital_inputs(ltx_core_t *core, uint32_t now_ms);
void ltx_scan_switches(ltx_core_t *core, ltx_model_t *m, uint32_t now_ms);
void ltx_scan_trims(ltx_core_t *core, ltx_model_t *m, uint32_t now_ms, bool allow_trims);
uint16_t ltx_trim_beep_freq(int16_t trim);

/* Buzzer */
void ltx_beep_set_reason(ltx_core_t *core, uint8_t reason);
void ltx_beep_sequence(ltx_core_t *core, uint16_t freq_hz, uint8_t count);
void ltx_beep_repeat(ltx_core_t *core, uint16_t freq_hz, uint8_t count, uint16_t on_ms, uint16_t period_ms);
void ltx_beep_normal(ltx_core_t *core, uint16_t duration_ms);
void ltx_beep_error(ltx_core_t *core);
void ltx_buzzer_tick(ltx_core_t *core, uint32_t now_ms);

/* RF module power */
bool ltx_rf_state(ltx_power_state_t st);
void ltx_int_rf_power(ltx_core_t *core, bool on);
bool ltx_elrs_tx_quiet(ltx_core_t *core, uint32_t now_ms);
void ltx_reset_link(ltx_core_t *core);
void ltx_reset_telem(ltx_core_t *core);
void ltx_reset_crsf_rx(ltx_core_t *core);
void ltx_set_rf(ltx_core_t *core, bool on);
void ltx_apply_rf(ltx_core_t *core);
void ltx_restore_rf(ltx_core_t *core, bool model_id_changed);
void ltx_elrs_send_model_id(ltx_core_t *core);
void ltx_elrs_reload_tx_slot(ltx_core_t *core);

/* Buttons and calibration */
void ltx_rearm_buttons(ltx_core_t *core);
void ltx_button_action(ltx_core_t *core, uint8_t action);
void ltx_buttons_running_tick(ltx_core_t *core, uint32_t now_ms);
void ltx_cal_reset_capture(ltx_core_t *core);
void ltx_calibration_tick(ltx_core_t *core);

/* Mixer */
int16_t ltx_shape_signal(int16_t val, int8_t expo, uint8_t curve_idx, const ltx_model_t *m);
int16_t ltx_apply_slew(ltx_core_t *core, int idx, int32_t target, uint8_t up_01s, uint8_t dn_01s, uint16_t dt_ms);
bool ltx_eval_switch_cond(uint8_t sw_code, const ltx_core_t *core);
void ltx_mixer_reset(ltx_core_t *core);
void ltx_mixer_sources(ltx_core_t *core, const ltx_model_t *m);
void ltx_mixer_logical_switches(ltx_core_t *core, const ltx_model_t *m, uint16_t dt_ms);
void ltx_mixer_special_fn(ltx_core_t *core, const ltx_model_t *m, uint16_t dt_ms, bool ovr_on[LTX_CRSF_CHANNELS],
                          int16_t ovr_val[LTX_CRSF_CHANNELS]);
void ltx_mixer_outputs(ltx_core_t *core, const ltx_model_t *m, const int32_t chans[LTX_CRSF_CHANNELS],
                       const bool ovr_on[LTX_CRSF_CHANNELS], const int16_t ovr_val[LTX_CRSF_CHANNELS]);
void ltx_run_mixer(ltx_core_t *core, uint16_t dt_ms);
void ltx_hid_tick(ltx_core_t *core, uint32_t now_ms);
void ltx_update_leds(ltx_core_t *core);

/* CRSF and ELRS parameters */
void ltx_crsf_radio_id(ltx_core_t *core, const uint8_t *p, uint16_t plen);
void ltx_rc_sync_reset(ltx_core_t *core);
void ltx_rc_sync_tick(ltx_core_t *core, uint32_t now_ms);
uint32_t ltx_rc_period_us(const ltx_core_t *core);
void ltx_crsf_rx_poll(ltx_core_t *core);
void ltx_crsf_link_stats(ltx_core_t *core, const uint8_t *p);
void ltx_crsf_battery(ltx_core_t *core, const uint8_t *p);
void ltx_crsf_device_info(ltx_core_t *core, const uint8_t *p, uint16_t plen);
void ltx_link_timeout_tick(ltx_core_t *core, uint32_t now_ms);
void ltx_elrs_param_entry(ltx_core_t *core, const uint8_t *p, uint16_t plen);
void ltx_elrs_send_ping(ltx_core_t *core);
void ltx_elrs_send_param_read(ltx_core_t *core, uint8_t field_id, uint8_t chunk);
void ltx_elrs_scan_finish(ltx_core_t *core, uint8_t state);
void ltx_elrs_field_done(ltx_core_t *core, uint8_t fid);
void ltx_elrs_discovery_tick(ltx_core_t *core, uint32_t now_ms);
void ltx_elrs_try_pending(ltx_core_t *core, bool final);
void ltx_elrs_write_raw(ltx_core_t *core, uint8_t target_addr, uint8_t field_id, const uint8_t *data, uint8_t len);

/* Passthrough, power, boot */
bool ltx_pt_sniff_exit(ltx_core_t *core, uint8_t byte);
uint32_t ltx_pt_sniff_change_baud(ltx_core_t *core, uint8_t byte);
void ltx_passthrough_tick(ltx_core_t *core, uint32_t now_ms);
void ltx_power_off(ltx_core_t *core);
void ltx_power_tick(ltx_core_t *core, uint32_t now_ms);
void ltx_low_battery_tick(ltx_core_t *core, uint32_t now_ms);

/* Warnings */
void ltx_startup_warnings_arm(ltx_core_t *core);
void ltx_startup_warnings_tick(ltx_core_t *core, const ltx_model_t *m, uint32_t now_ms);
void ltx_rf_alarms_tick(ltx_core_t *core);
bool ltx_finder_set(ltx_core_t *core, bool on);
void ltx_finder_tick(ltx_core_t *core, uint32_t now_ms);
uint8_t ltx_finder_leds(const ltx_core_t *core, uint32_t now_ms);
uint8_t ltx_active_warnings(const ltx_core_t *core);
void ltx_core_boot(ltx_core_t *core, const ltx_hal_t *hal, bool call_hal_init, uint32_t write_count);

#endif /* LTX_INTERNAL_H */
