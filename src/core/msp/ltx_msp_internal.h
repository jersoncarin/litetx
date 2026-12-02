/*
 * This file is part of LiteTX.
 *
 * Copyright (c) 2026 Jerson Carin
 *
 * LiteTX is licensed under the GNU General Public License v2.0 (GPL-2.0).
 * See the LICENSE file in the project root for details.
 */

#ifndef LTX_MSP_INTERNAL_H
#define LTX_MSP_INTERNAL_H

#include "../include/litetx_core.h"
#include <string.h>

#define MSP_V1_OVERHEAD          6U /* '$' 'M' dir len cmd ... xor */
#define MSP_V1_HDR_LEN           5U
#define MSP_V2_OVERHEAD          9U /* '$' 'X' dir flags cmd16 len16 ... crc8 */
#define MSP_V2_HDR_LEN           8U
#define MSP_RESP_BUF_SIZE        3072U
#define MSP_INTERBYTE_TIMEOUT_MS 100U /* stale partial frame is dropped after this gap */

/* MSP2_LTX_STATUS reply, sent as-is */
#pragma pack(push, 1)
typedef struct {
    uint8_t power_state;
    uint8_t usb_mode;
    uint8_t power_led_countdown;
    uint8_t active_model_idx;
    char active_model_name[16];
    uint16_t vbat_mv;
    uint8_t vbat_pct;
    uint8_t charging;
    uint8_t signal_connected;
    uint8_t signal_bars;
    int8_t uplink_rssi_dbm;
    uint8_t uplink_lq;
    int8_t uplink_snr;
    uint16_t tx_power_mw;
    uint8_t int_rf_active;
    uint8_t rf_force_on; /* RAM-only recovery override (resets on power-off) */
    uint8_t leds[6];
    uint8_t sw_state[LTX_NUM_SWITCHES];
    uint8_t btn_m_down;
    uint8_t btn_pwr_down;
    int16_t trims[4];
    uint16_t adc_filtered[5];
    uint16_t ch_pwm_us[LTX_T8L_CHANNELS];
    int16_t ch_pct_x10[LTX_T8L_CHANNELS];
    uint16_t buzzer_freq_hz;
    uint8_t ram_state_dirty;
    uint32_t flash_write_count;
    uint8_t warnings;         /* LTX_WARN_* bits */
    uint8_t finder_active;    /* ELRS Finder running */
    uint8_t finder_strength;  /* 0..100 */
    uint8_t finder_kind;      /* LTX_FINDER_SRC_* */
    int8_t finder_avg_dbm;    /* smoothed signal */
    uint8_t last_beep_reason; /* LTX_BEEP_SRC_* */
    uint8_t reset_reason;     /* LTX_RESET_* captured at boot */
} ltx_msp_status_payload_t;
#pragma pack(pop)

/* SET_MODEL / SET_GLOBAL validate in a temp that shares the reply buffer to save stack. The
 * temp is done with before the reply is written. */
typedef union {
    uint8_t b[MSP_RESP_BUF_SIZE];
    ltx_model_t model;
    ltx_global_t global;
    ltx_msp_status_payload_t status;
} ltx_msp_scratch_t;

typedef struct {
    ltx_core_t *core;
    const uint8_t *payload;
    uint16_t len;
    uint8_t *resp;
    ltx_msp_scratch_t *scratch;
    uint16_t rlen;
    bool ok;
} ltx_msp_req_t;

/* Guards models[] against a corrupt active index */
static inline uint8_t ltx_msp_active_idx(const ltx_core_t *core)
{
    uint8_t idx = core->store.global.active_model_idx;
    return (idx < LTX_MAX_MODELS) ? idx : 0U;
}

uint16_t ltx_msp1_build_frame(uint8_t direction_char, uint8_t cmd, const uint8_t *payload, uint8_t payload_len,
                              uint8_t *out_buf);
uint32_t ltx_msp_reply_payload_max(uint16_t cmd);
uint16_t ltx_msp_handle_command(ltx_core_t *core, bool is_v2, uint16_t cmd, const uint8_t *payload, uint16_t len,
                                uint8_t *out_buf);

/* Command groups: return false when cmd is not theirs */
bool ltx_msp_cmd_info(ltx_msp_req_t *r, uint16_t cmd);
bool ltx_msp_cmd_status(ltx_msp_req_t *r, uint16_t cmd);
bool ltx_msp_cmd_config(ltx_msp_req_t *r, uint16_t cmd);
bool ltx_msp_cmd_system(ltx_msp_req_t *r, uint16_t cmd);
bool ltx_msp_cmd_elrs(ltx_msp_req_t *r, uint16_t cmd);

#endif /* LTX_MSP_INTERNAL_H */
