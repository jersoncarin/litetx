/*
 * This file is part of LiteTX.
 *
 * Copyright (c) 2026 Jerson Carin
 *
 * LiteTX is licensed under the GNU General Public License v2.0 (GPL-2.0).
 * See the LICENSE file in the project root for details.
 */

#ifndef LTX_STATE_H
#define LTX_STATE_H

#include "ltx_config.h"

/* Packed: sent as-is by MSP2_LTX_ELRS_LUA_READ */
#pragma pack(push, 1)
typedef struct {
    uint8_t field_id;
    uint8_t parent_id; /* 0 = root */
    uint8_t data_type; /* CRSF_PARAM_* */
    uint8_t value;     /* selected option index or command state */
    uint8_t min_val;
    uint8_t max_val;
    uint8_t default_val;
    char name[24];
    char options[112]; /* ';'-separated options, or info string */
    char unit[8];
} ltx_elrs_field_t; /* 151 bytes */

typedef struct {
    uint8_t target_addr;  /* 0xEE = TX module, 0xEC = receiver */
    uint8_t scan_state;   /* LTX_ELRS_SCAN_* */
    uint8_t total_fields; /* capped at LTX_ELRS_MAX_FIELDS */
    uint8_t loaded_fields;
    char device_name[24];
    uint32_t hw_ver;
    uint32_t sw_ver;
    ltx_elrs_field_t fields[LTX_ELRS_MAX_FIELDS];
} ltx_elrs_lua_state_t;
#pragma pack(pop)

/* Packed: sent as-is by MSP2_LTX_TELEMETRY */
#pragma pack(push, 1)
typedef struct {
    uint8_t connected;
    uint8_t seen_mask;   /* LTX_TELEM_SEEN_* */
    uint8_t signal_bars; /* 0..4 */
    uint8_t active_antenna;
    int8_t uplink_rssi_dbm;
    int8_t uplink_rssi1_dbm;
    int8_t uplink_rssi2_dbm;
    uint8_t uplink_lq;
    int8_t uplink_snr;
    uint8_t rf_mode;
    uint16_t tx_power_mw;
    int8_t downlink_rssi_dbm;
    uint8_t downlink_lq;
    int8_t downlink_snr;
    uint16_t rx_vbat_mv;    /* 0.1 V steps scaled to mV */
    uint16_t rx_curr_da;    /* 0.1 A */
    uint32_t rx_fuel_mah;   /* mAh drawn */
    uint8_t rx_batt_pct;    /* 0..100 % */
    int32_t gps_lat_e7;     /* deg * 1e7 */
    int32_t gps_lon_e7;     /* deg * 1e7 */
    uint16_t gps_gspd_dkmh; /* 0.1 km/h */
    uint16_t gps_hdg_cdeg;  /* 0.01 deg */
    int16_t gps_alt_m;      /* m */
    uint8_t gps_sats;
    int16_t baro_alt_dm;  /* 0.1 m */
    int16_t vspd_cms;     /* cm/s */
    int16_t pitch_mrad10; /* rad * 10000 */
    int16_t roll_mrad10;  /* rad * 10000 */
    int16_t yaw_mrad10;   /* rad * 10000 */
    char flight_mode[16];
    char tx_module_name[20];
    char rx_name[20];
    uint32_t rx_frames;
} ltx_telem_state_t;
#pragma pack(pop)

typedef struct {
    uint16_t ring[10];
    uint8_t head;
    uint8_t count;
    uint16_t output;
    uint8_t win; /* window the ring was filled with; a change resets the ring */
} ltx_adc_ring_t;

typedef struct {
    uint8_t stable;
    uint8_t raw;
    uint32_t change_ms;
} ltx_debounce_t;

typedef struct {
    bool prev_down;
    bool long_fired;
    bool waiting_second_click;
    uint32_t press_start_ms;
    uint32_t release_ms;
    uint32_t hold_elapsed_ms;
    bool combo; /* press overlapped the other button: no single/long/power-off */
} ltx_btn_tracker_t;

/* RC frame schedule, rate- and phase-locked via CRSF 0x3A sync */
typedef struct {
    uint32_t period_us; /* frame interval in use, 0 = LTX_RC_DEFAULT_PERIOD_US */
    int32_t offset_us;  /* phase offset of the last accepted sync, 0 when unsynced */
    uint32_t next_due_us;
    uint32_t last_sync_ms;
    uint32_t sync_count; /* accepted 0x3A sync frames since boot */
    bool armed;          /* next_due_us is valid */
    bool synced;
} ltx_rc_sched_t;

/* Tests access these fields by name, so keep names and types stable */
typedef struct {
    const ltx_hal_t *hal;
    ltx_storage_t store;

    ltx_power_state_t power_state;
    ltx_usb_mode_t usb_mode;
    uint8_t reset_reason; /* LTX_RESET_* captured at boot */
    uint32_t power_hold_start_ms;
    uint8_t power_led_countdown;
    uint32_t chg_anim_start_ms; /* charging sweep on the LED bar while off */
    uint32_t off_idle_start_ms; /* time spent off with Power released (USB full-charge detect) */
    bool chg_seen;              /* active charging was observed while off */
    bool pwr_btn_released_since_boot;
    bool m_btn_released_since_boot;
    bool pwr_btn_wait_release; /* Power must be released after shutdown before re-booting */

    /* RAM state goes to flash only on power-off or explicit save */
    bool ram_state_dirty;
    uint32_t flash_write_count;

    uint16_t adc_raw[LTX_ADC_COUNT];
    uint16_t adc_filtered[LTX_ADC_COUNT];
    ltx_adc_ring_t adc_rings[LTX_ADC_COUNT];
    uint32_t vbat_avg_x65536;
    uint16_t vbat_mv;
    uint8_t vbat_pct;
    bool vbat_primed;
    bool charging;

    uint8_t sw_phys[LTX_NUM_SWITCHES];  /* debounced lever position 0..1 / 0..2 */
    uint8_t sw_state[LTX_NUM_SWITCHES]; /* resolved state incl. RAM toggle latches */
    ltx_btn_tracker_t sw_trackers[LTX_NUM_SWITCHES];
    ltx_btn_tracker_t btn_m_tracker;
    ltx_btn_tracker_t btn_pwr_tracker;
    bool btn_m_down;
    bool btn_pwr_down;
    uint8_t btn_m_toggle_state;
    uint8_t btn_pwr_toggle_state;
    ltx_debounce_t db_btn_m;
    ltx_debounce_t db_btn_pwr;
    ltx_debounce_t db_sw[LTX_NUM_SWITCHES];
    bool inputs_primed;
    bool sw_prime; /* re-seed switch edge trackers (no toggle for a switch held at boot) */
    uint32_t pt_pwr_start_ms;
    bool pt_pwr_held;

    uint8_t trim_key_a; /* PA6 ladder key, 0 = idle */
    uint8_t trim_key_b; /* PB0 ladder key, 0 = idle */
    uint32_t last_trim_step_ms;

    uint16_t cal_min[5];
    uint16_t cal_max[5];
    uint32_t cal_center_sum[5];
    uint16_t cal_center_samples;
    uint16_t cal_center[5];
    bool cal_center_valid;
    bool cal_sampling;
    bool cal_commit_pending; /* M-button flow: commit as soon as centre sampling ends */

    int16_t sources[LTX_SRC_MIX_COUNT];
    int16_t mix_slow_state[LTX_MAX_MIXES];
    int16_t mix_prev_val[LTX_MAX_MIXES];
    int32_t mix_slow_q[LTX_MAX_MIXES];      /* slew state in 1/1000 RESX units */
    int16_t ch_mix_prev[LTX_CRSF_CHANNELS]; /* previous tick pre-limit mix sums */
    bool sf_rf_override;
    bool ls_state[LTX_MAX_LOGICAL_SW];
    bool ls_sticky_prev_set[LTX_MAX_LOGICAL_SW];
    bool ls_sticky_prev_rst[LTX_MAX_LOGICAL_SW];
    uint16_t ls_delay_ms[LTX_MAX_LOGICAL_SW];
    bool sf_prev_active[LTX_MAX_SPECIAL_FN];
    uint16_t sf_repeat_ms[LTX_MAX_SPECIAL_FN];
    int16_t ch_pct_x10[LTX_CRSF_CHANNELS]; /* -1250..+1250 */
    uint16_t ch_pwm_us[LTX_CRSF_CHANNELS];
    uint16_t ch_crsf[LTX_CRSF_CHANNELS]; /* 11-bit CRSF */

    uint8_t leds[6]; /* 0..3 = bar (PB5,PB4,PB3,PA15), 4..5 = trim LEDs (PD15,PD14) */
    uint16_t buzzer_active_freq;
    uint32_t buzzer_stop_ms;
    uint16_t last_beep_freq;
    uint8_t last_beep_reason; /* LTX_BEEP_SRC_* */
    uint8_t beep_seq_reason;
    uint8_t beep_seq_left;
    uint16_t beep_seq_freq;
    uint32_t beep_seq_next_ms;
    uint16_t beep_seq_on_ms;
    uint16_t beep_seq_period_ms;

    bool lowbat_below;
    bool lowbat_active;
    uint32_t lowbat_since_ms;
    uint32_t lowbat_start_ms;
    uint32_t lowbat_next_beep_ms;
    bool startup_warn_pending;  /* armed at power-on / model change, RF frames held */
    uint8_t startup_warn_flags; /* LTX_WARN_THROTTLE | LTX_WARN_SWITCH */
    uint32_t startup_warn_next_ms;
    bool rf_link_seen; /* connected since RF started */
    bool rf_lost_active;
    bool finder_on;          /* toggled by button action / MSP */
    bool finder_sf;          /* an ELRS Finder special function is on */
    bool finder_active;      /* running now */
    uint8_t finder_kind;     /* LTX_FINDER_SRC_* */
    uint8_t finder_strength; /* 0..100 */
    uint8_t finder_leds;     /* bar LEDs lit on the current beep */
    int32_t finder_avg_x10;  /* smoothed signal, dBm x10 */
    uint32_t finder_sample_ms;
    uint32_t finder_next_beep_ms;
    uint32_t finder_led_until_ms;

    /* CRC of the image flash holds: power-off saves only when it differs */
    uint32_t flash_crc;

    bool int_rf_active;
    bool int_rf_powered;
    bool rf_force_on;            /* RAM-only recovery override: keeps RF powered, resets on power-off */
    bool elrs_tx_quiet_active;   /* suppress UART TX right after cold power-on */
    bool elrs_id_pending;        /* send the Receiver ID right after the next frame from the module */
    bool elrs_rx_seen;           /* at least one valid CRSF frame heard since RF started */
    bool elrs_ready_beeped;      /* 2x ready beep already played for this RF power-on */
    bool elrs_in_place;          /* in-place reload active; compact hidden fields on finish */
    uint32_t elrs_tx_ready_ms;   /* end of the cold power-on TX quiet window */
    uint32_t elrs_boot_until_ms; /* grace window after power-on before discovery counts retries */
    uint32_t int_rf_last_rx_ms;
    uint32_t last_crsf_tx_ms;
    uint32_t last_hid_tx_ms;
    uint32_t last_elrs_req_ms;
    ltx_telem_state_t telem;
    ltx_elrs_lua_state_t elrs_lua;
    uint32_t link_last_rx_ms;
    uint8_t elrs_retries;
    uint8_t elrs_field_count;   /* real count from 0x29 (may exceed LTX_ELRS_MAX_FIELDS) */
    uint8_t elrs_visible_count; /* visible fields currently stored in elrs_lua.fields[] */
    uint8_t elrs_next_field;
    uint32_t elrs_reload_seen_mask;   /* slots seen during an in-place reload */
    uint8_t elrs_bind_field_id;       /* 0 = unknown */
    uint8_t elrs_wifi_field_id;       /* 0 = unknown */
    uint8_t elrs_pending_cmd;         /* ltx_elrs_command() cmd + 1 waiting for discovery, 0 = none */
    uint32_t led_mode_show_until_ms;  /* LED_MODE action: show the new mode number until then */
    uint8_t elrs_pending_write_field; /* field we wrote, its 0x2B echo is read back */
    bool elrs_rd_active;
    uint8_t elrs_rd_field;
    uint8_t elrs_rd_chunk;
    uint8_t elrs_rd_rem_expected;
    uint16_t elrs_rd_len;
    uint8_t elrs_rd_buf[LTX_ELRS_CHUNK_BUF_SIZE];
    uint8_t crsf_rx_buf[LTX_CRSF_RX_BUF_SIZE];
    uint16_t crsf_rx_len;
    bool rf_restore_pending;
    uint32_t rf_restore_ms;
    uint8_t pt_exit_win[12];
    uint8_t pt_exit_len;
    uint8_t pt_slip_buf[12];
    uint8_t pt_slip_len;
    bool pt_slip_in;
    bool pt_slip_esc;
    uint32_t pt_baud;
    uint32_t pt_baud_pending; /* 0 = none */
    uint32_t pt_baud_at_ms;

    uint8_t msp_rx_buf[2048];
    uint16_t msp_rx_len;
    uint32_t msp_last_rx_ms;

    ltx_rc_sched_t rc_sched;
} ltx_core_t;

#endif /* LTX_STATE_H */
