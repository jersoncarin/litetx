/*
 * This file is part of LiteTX.
 *
 * Copyright (c) 2026 Jerson Carin
 *
 * LiteTX is licensed under the GNU General Public License v2.0 (GPL-2.0).
 * See the LICENSE file in the project root for details.
 */

#ifndef LITETX_CORE_H
#define LITETX_CORE_H

#include "litetx_hal.h"
#include "ltx_types.h"
#include "ltx_config.h"
#include "ltx_state.h"
#include "ltx_msp_ids.h"

#ifdef __cplusplus
extern "C" {
#endif

uint8_t ltx_crc8_d5(const uint8_t *data, uint32_t len);
uint8_t ltx_crc8_ba(const uint8_t *data, uint32_t len);
void ltx_model_init_defaults(ltx_model_t *m, uint8_t idx);
void ltx_storage_init_defaults(ltx_storage_t *s);
void ltx_storage_seal(ltx_storage_t *s);
bool ltx_storage_validate(const ltx_storage_t *s);

void ltx_core_init(ltx_core_t *core, const ltx_hal_t *hal);
void ltx_core_tick(ltx_core_t *core, uint16_t dt_ms);
/* Sends the RC frame when due (timing from the module's 0x3A sync). Call it every loop spin. */
void ltx_core_rc_service(ltx_core_t *core);

void ltx_core_beep(ltx_core_t *core, uint16_t freq_hz, uint16_t duration_ms);
bool ltx_core_select_model(ltx_core_t *core, uint8_t model_idx);
bool ltx_core_enter_passthrough(ltx_core_t *core);
void ltx_core_exit_passthrough(ltx_core_t *core);
void ltx_core_enter_dfu(ltx_core_t *core);
bool ltx_core_save_to_flash(ltx_core_t *core);
void ltx_core_unplug_battery_reset(ltx_core_t *core);

/* op: 0=start, 4=reset to defaults (from RUNNING); 1=sample centre, 2=commit (needs
 * min<centre<max), 3=cancel (while CALIBRATING). False if not allowed now or data invalid. */
bool ltx_core_calibration(ltx_core_t *core, uint8_t op);

/* Saves if dirty, then resets */
void ltx_core_reboot(ltx_core_t *core);

/* cmd: 0=Bind, 1=WiFi. The field is looked up by name, not a fixed id, running discovery first
 * if needed. False if the module is off or cmd is unknown. */
bool ltx_elrs_command(ltx_core_t *core, uint8_t cmd);

bool ltx_model_is_valid(const ltx_model_t *m);
bool ltx_global_is_valid(const ltx_global_t *g);
void ltx_storage_sanitize(ltx_storage_t *s);

void ltx_crsf_pack_channels(const uint16_t ch_crsf[LTX_CRSF_CHANNELS], uint8_t out_frame[26]);
void ltx_crsf_parse_frame(ltx_core_t *core, const uint8_t *frame, uint8_t len);
void ltx_elrs_start_discovery(ltx_core_t *core, uint8_t target_addr);
void ltx_elrs_write_param(ltx_core_t *core, uint8_t target_addr, uint8_t field_id, uint8_t value);

uint16_t ltx_msp_process_bytes(ltx_core_t *core, const uint8_t *rx_bytes, uint16_t rx_len, uint8_t *tx_out,
                               uint16_t tx_max);
/* The virtual VCP server calls this per HTTP request */
void ltx_msp_reset_parser(ltx_core_t *core);
uint16_t ltx_msp2_build_frame(uint8_t direction_char, uint16_t cmd, const uint8_t *payload, uint16_t payload_len,
                              uint8_t *out_buf);

#ifdef __cplusplus
}
#endif

#endif /* LITETX_CORE_H */
