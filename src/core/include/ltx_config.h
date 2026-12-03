/*
 * This file is part of LiteTX.
 *
 * Copyright (c) 2026 Jerson Carin
 *
 * LiteTX is licensed under the GNU General Public License v2.0 (GPL-2.0).
 * See the LICENSE file in the project root for details.
 */

#ifndef LTX_CONFIG_H
#define LTX_CONFIG_H

#include "ltx_types.h"

/* Packed: these layouts are the flash image and the MSP / WebUI wire format. */
#pragma pack(push, 1)

typedef struct {
    uint16_t min_adc;
    uint16_t mid_adc;
    uint16_t max_adc;
    uint8_t deadband; /* 0..20 % */
    uint8_t inverted;
} ltx_calib_t;

typedef struct {
    uint8_t window_size;   /* averaging window in 1 ms samples (default 8), <= 1 = filter off */
    uint8_t hysteresis;    /* 0..16: output moves only when the mean changes by more than this */
    uint8_t trim_extremes; /* 1 = drop min/max samples */
    uint8_t reserved;
} ltx_adc_filter_cfg_t;

typedef struct {
    uint8_t enabled;
    uint8_t volume; /* 1..100 % */
    uint8_t key_beep;
    uint8_t switch_beep;
    uint8_t mix_midtone_beep;
    uint8_t link_tone_beep;
    uint16_t default_freq_hz;
    uint16_t reserved_freq; /* unused, was midtone_freq_hz */
    uint16_t low_vbat_mv;   /* 0 = low-battery alarm disabled */
    uint8_t reserved_rssi;  /* unused, was weak_rssi_dbm */
    uint8_t reserved;
} ltx_buzzer_cfg_t;

/* Low battery repeats while below buzzer.low_vbat_mv. Link lost / back beeps once each, only if
 * buzzer.link_tone_beep is on. */
typedef struct {
    uint8_t lowbat_beeps;      /* 1..10 */
    uint8_t lowbat_interval_s; /* 1..60 */
    uint8_t rf_link_beeps;     /* 1..10, same count for lost and back */
    /* ELRS Finder: signal mapped 0..100 % between far and near (dBm) */
    int8_t finder_far_dbm;  /* -120..-50, default -110 */
    int8_t finder_near_dbm; /* -90..-20, default -40, at least 20 above far */
    uint8_t reserved[3];
} ltx_alarm_cfg_t;

/* ltx_btn_action_t per gesture; a >= power_hold_ms Power hold always powers off */
typedef struct {
    uint8_t m_short_click;
    uint8_t m_double_click;
    uint8_t m_long_hold;
    uint8_t pwr_short_click;
    uint8_t pwr_double_click;
    uint8_t combo_m_plus_pwr;
    uint16_t power_hold_ms; /* 1500..5000 */
    uint16_t m_hold_ms;     /* 500..15000 */
} ltx_button_cfg_t;

typedef struct {
    uint8_t dest_input; /* 0..7 = IN1..IN8 */
    uint8_t src;        /* ltx_source_t */
    int8_t weight;      /* % */
    int8_t offset;      /* % */
    int8_t expo;        /* % */
    uint8_t curve_idx;  /* 0 = expo, 1..8 = CV1..CV8 */
    uint8_t sw;         /* ltx_switch_cond_t */
    uint8_t trim_en;
} ltx_input_t;

typedef struct {
    uint8_t dest_ch;
    uint8_t src;       /* ltx_source_t */
    int8_t weight;     /* -125..+125 % */
    int8_t offset;     /* % */
    int8_t expo;       /* % */
    uint8_t curve_idx; /* 0 = expo, 1..8 = CV1..CV8 */
    uint8_t sw;        /* ltx_switch_cond_t */
    uint8_t mltpx;     /* ltx_mltpx_t */
    uint8_t slow_up;   /* 0.1 s for full travel */
    uint8_t slow_down;
    uint8_t midtone_beep;
    uint8_t reserved;
} ltx_mix_t;

typedef struct {
    int16_t subtrim; /* -500..+500 = -50.0..+50.0 % */
    int8_t min_pct;  /* -125..0 */
    int8_t max_pct;  /* 0..+125 */
    uint8_t inverted;
    int8_t failsafe_pct;
} ltx_output_t;

typedef struct {
    uint8_t func;     /* ltx_ls_func_t */
    uint8_t v1;       /* source or switch code */
    int16_t v2;       /* threshold or switch code */
    uint8_t and_sw;   /* ltx_switch_cond_t */
    uint8_t delay_ds; /* 0.1 s hold before turning on (0 = instant, ignored by Sticky) */
} ltx_logical_sw_t;

typedef struct {
    uint8_t sw;   /* ltx_switch_cond_t */
    uint8_t func; /* ltx_sf_func_t */
    int16_t param1;
    int16_t param2;
} ltx_special_fn_t;

typedef struct {
    char name[16];
    uint8_t model_id;
    uint8_t stick_mode;                       /* 1..4 */
    uint8_t switch_cfg[LTX_NUM_SWITCHES];     /* ltx_switch_cfg_t */
    uint8_t saved_sw_state[LTX_NUM_SWITCHES]; /* written on power-off only */
    int16_t trims[4];                         /* -300..+300 */
    uint8_t crsf_model_id;                    /* 0..63: CRSF Receiver / Model ID sent via 0x32 */
    uint8_t rf_reserved[15];                  /* unused, kept for layout */
    int8_t curves[LTX_MAX_CURVES][LTX_CURVE_POINTS];
    ltx_input_t inputs[LTX_MAX_INPUTS];
    ltx_mix_t mixes[LTX_MAX_MIXES];
    ltx_output_t outputs[LTX_T8L_CHANNELS];
    ltx_logical_sw_t logical_sw[LTX_MAX_LOGICAL_SW];
    ltx_special_fn_t special_fn[LTX_MAX_SPECIAL_FN];
    /* Startup warnings, checked at power-on and model change. RF is held until they clear. */
    uint8_t thr_warning;                  /* 0 = off, 1 = <= -90 %, 2 = <= thr_warn_pos */
    uint8_t sw_warning[LTX_NUM_SWITCHES]; /* 0 = off, else required sw_state + 1 */
    uint8_t thr_warn_src;                 /* 0 = THR stick, 1..16 = CH1..CH16 output */
    int8_t thr_warn_pos;                  /* max allowed % (-100..100), thr_warning 2 */
} ltx_model_t;

/* Last captured GPS coordinates (persisted on power-off like other settings) */
typedef struct {
    uint8_t valid;  /* 0 = none, 1 = captured */
    int32_t lat_e7; /* deg * 1e7 */
    int32_t lon_e7; /* deg * 1e7 */
    int16_t alt_m;  /* meters */
    uint8_t sats;   /* satellite count */
} ltx_saved_gps_t;

typedef struct {
    uint8_t active_model_idx;
    uint8_t dfu_boot_flag; /* LTX_DFU_FLAG_NORMAL / LTX_DFU_FLAG_ENTER */
    uint8_t led_mode;      /* ltx_led_mode_t */
    uint8_t rf_off;        /* 0 = internal ELRS on (default), 1 = off. ELRS is global, not per model. */
    ltx_calib_t calib[5];  /* 4 gimbals + pot */
    ltx_adc_filter_cfg_t adc_filter;
    ltx_buzzer_cfg_t buzzer;
    ltx_button_cfg_t buttons;
    uint16_t vbat_scale_mv; /* 1000 = x1.000 */
    ltx_alarm_cfg_t alarms;
    ltx_saved_gps_t saved_gps;
} ltx_global_t;

typedef struct {
    uint32_t magic;
    uint8_t version;
    uint8_t reserved[3];
    ltx_global_t global;
    ltx_model_t models[LTX_MAX_MODELS];
    uint32_t crc32; /* CRC-32 (IEEE, reflected) over all preceding bytes */
} ltx_storage_t;

#pragma pack(pop)

#endif /* LTX_CONFIG_H */
