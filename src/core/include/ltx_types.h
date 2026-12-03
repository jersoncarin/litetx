/*
 * This file is part of LiteTX.
 *
 * Copyright (c) 2026 Jerson Carin
 *
 * LiteTX is licensed under the GNU General Public License v2.0 (GPL-2.0).
 * See the LICENSE file in the project root for details.
 */

#ifndef LTX_TYPES_H
#define LTX_TYPES_H

#include "litetx_hal.h"

#define LTX_NAME          "LiteTX"
#define LTX_SLOGAN        "Keep it simple!"
#define LTX_VERSION_STR   "v1.0.8"
#define LTX_AUTHOR_STR    "Jerson Carin"
#define LTX_VERSION_MAJOR 1
#define LTX_VERSION_MINOR 0
#define LTX_VERSION_PATCH 8

#define LTX_STORAGE_MAGIC   0x4C545831UL /* "LTX1" */
#define LTX_STORAGE_VERSION 7 /* v7: saved_gps in global. v4 / v5 / v6 images are upgraded, older use defaults. */
#define LTX_DFU_FLAG_NORMAL 0xA5
#define LTX_DFU_FLAG_ENTER  0x5A

#define LTX_MAX_MODELS     10
#define LTX_T8L_CHANNELS   16 /* 10 physical + 6 overflow mixable channels */
#define LTX_CRSF_CHANNELS  16
#define LTX_MAX_INPUTS     16
#define LTX_MAX_MIXES      24
#define LTX_MAX_LOGICAL_SW 8
#define LTX_MAX_SPECIAL_FN 8
#define LTX_MAX_CURVES     8
#define LTX_CURVE_POINTS   5
#define LTX_NUM_SWITCHES   5    /* SA, SB, SC, SD, SE */
#define LTX_SW_IDX_SE      4    /* push-to-lock: latches physically, always 2-position */
#define LTX_RESX           1000 /* -1000..+1000 = -100.0%..+100.0% */

#define LTX_POWER_ON_HOLD_MS  1500U
#define LTX_POWER_OFF_HOLD_MS 1500U

#define LTX_ELRS_MAX_FIELDS   20
#define LTX_ELRS_MAX_MODEL_ID 63U /* CRSF Receiver / Model ID 0..63 (64 ELRS module slots) */

#define LTX_ELRS_SCAN_IDLE   0
#define LTX_ELRS_SCAN_PING   1
#define LTX_ELRS_SCAN_READ   2
#define LTX_ELRS_SCAN_READY  3
#define LTX_ELRS_SCAN_FAILED 4 /* module did not answer after LTX_ELRS_MAX_RETRIES */

#define LTX_DEBOUNCE_MS        20U
#define LTX_LINK_TIMEOUT_MS    1000U  /* link stats expire without a 0x14 frame */
#define LTX_ELRS_BOOT_GRACE_MS 10000U /* wait for ELRS 3.x/4.x boot + baud auto-cycle before counting retries */
#define LTX_ELRS_TX_QUIET_MS   200U   /* hold UART TX briefly after cold RF power-on while ESP ROM boots */
#define LTX_ELRS_ALIVE_MS      2000U  /* module heard within this long: alive, never auto-shutoff */
#define LTX_ELRS_RETRY_MS      500U   /* re-send 0x28 / 0x2C after this long without answer */
#define LTX_ELRS_MAX_RETRIES   5U
#define LTX_ELRS_QUIET_MS      1000U /* module silent or RC frames paused this long: ELRS wants the Receiver ID again */
#define LTX_ELRS_WRITE_MAX_LEN 33U   /* max CRSF 0x2D value payload (up to 32-char string + NUL) */
#define LTX_CRSF_RX_BUF_SIZE   512U
#define LTX_CRSF_MAX_FRAME_LEN 253U /* largest accepted CRSF length byte (frame <= 255 bytes) */
#define LTX_ELRS_CHUNK_BUF_SIZE  512U
#define LTX_CAL_CENTER_SAMPLES   100U
#define LTX_CAL_MIN_MARGIN       200U  /* ADC counts required between min / centre / max */
#define LTX_CAL_END_INSET        10U   /* inset inside captured stick extents */
#define LTX_CAL_POT_CENTER       2048U /* pot S1 centre (not captured) */
#define LTX_VBAT_ADC_0PCT        1120U /* 2S voltage anchor: 0% (5.765 V) */
#define LTX_VBAT_ADC_100PCT      1632U /* 2S voltage anchor: 100% (8.400 V) */
#define LTX_VBAT_MV_0PCT         5765U
#define LTX_VBAT_MV_100PCT       8400U
#define LTX_VBAT_TAU_SHIFT       10U /* ~1.024 s low-pass time constant on VBAT */
#define LTX_VBAT_TAU_MS          (1U << LTX_VBAT_TAU_SHIFT)
#define LTX_VBAT_HYST_MV         20U /* +/-20 mV output deadband so displayed volts stay steady */
#define LTX_VBAT_HYST_PCT_X10    8   /* +/-0.8 % deadband (in tenths) on displayed percentage */
#define LTX_LOWBAT_CONFIRM_MS    2000U
#define LTX_LOWBAT_HYST_MV       100U
#define LTX_STARTUP_WARN_BEEP_MS 1000U /* startup warning: one beep per second until clear */
#define LTX_CHG_ANIM_STEP_MS     400U  /* charging sweep: one LED step */
#define LTX_CHG_FULL_HOLD_MS     300U  /* off-mode delay before showing full-charge LEDs on USB */
/* ELRS Finder (rf/finder.c) */
#define LTX_FINDER_SAMPLE_MS     100U  /* signal smoothing step */
#define LTX_FINDER_PERIOD_MAX_MS 1200U /* beep interval at strength 0 (far / no link) */
#define LTX_FINDER_PERIOD_MIN_MS 100U  /* beep interval at strength 100 (very close) */
#define LTX_FINDER_BEEP_MS       40U
#define LTX_FINDER_SRC_NONE      0U /* finder signal source */
#define LTX_FINDER_SRC_RSSI      1U
#define LTX_FINDER_SRC_SNR       2U
#define LTX_FINDER_SRC_LQ        3U
/* 0 is about -121 %, so the top is clamped the same distance above 992 to keep mixes symmetric */
#define LTX_CRSF_CH_MIN          0
#define LTX_CRSF_CH_MAX          1984
#define LTX_THR_WARN_DEFAULT_POS (-90) /* default max throttle % allowed at startup */

/* Active warning bits (MSP status `warnings`) */
#define LTX_WARN_THROTTLE    0x01U
#define LTX_WARN_SWITCH      0x02U
#define LTX_WARN_LOW_BATTERY 0x04U
#define LTX_WARN_RF_LOST     0x08U

/* Telemetry sensor presence bits (ltx_telem_state_t.seen_mask) */
#define LTX_TELEM_SEEN_LINK     0x01U /* 0x14 LINK_STATISTICS */
#define LTX_TELEM_SEEN_BATT     0x02U /* 0x08 BATTERY_SENSOR */
#define LTX_TELEM_SEEN_GPS      0x04U /* 0x02 GPS */
#define LTX_TELEM_SEEN_VARIO    0x08U /* 0x07 VARIO / 0x09 BARO_ALTITUDE */
#define LTX_TELEM_SEEN_BARO     0x10U /* 0x09 BARO_ALTITUDE */
#define LTX_TELEM_SEEN_ATTITUDE 0x20U /* 0x1E ATTITUDE */
#define LTX_TELEM_SEEN_FM       0x40U /* 0x21 FLIGHT_MODE */

/* Last buzzer trigger source (MSP status `last_beep_reason`) */
#define LTX_BEEP_SRC_NONE         0U
#define LTX_BEEP_SRC_SYSTEM       1U
#define LTX_BEEP_SRC_STARTUP_WARN 2U
#define LTX_BEEP_SRC_LOW_BATTERY  3U
#define LTX_BEEP_SRC_RF_LINK      4U
#define LTX_BEEP_SRC_FINDER       5U
#define LTX_BEEP_SRC_MIX_MIDTONE  6U
#define LTX_BEEP_SRC_TRIM         7U
#define LTX_BEEP_SRC_SWITCH       8U
#define LTX_BEEP_SRC_BUTTON       9U
#define LTX_BEEP_SRC_SPECIAL_FN   10U
#define LTX_BEEP_SRC_ELRS         11U
#define LTX_BEEP_SRC_ELRS_ERROR   12U
#define LTX_BEEP_SRC_CALIB        13U

/* Last hardware reset cause (MSP status `reset_reason`) */
#define LTX_RESET_UNKNOWN            0U
#define LTX_RESET_POR                1U /* Normal power-on */
#define LTX_RESET_BOR                2U /* Brownout (supply rail dipped) */
#define LTX_RESET_PIN                3U /* External NRST pin */
#define LTX_RESET_SOFT               4U /* Software reboot / DFU exit */
#define LTX_RESET_IWDG               5U /* Independent watchdog (hang / stall) */
#define LTX_RESET_WWDG               6U /* Window watchdog */
#define LTX_RESET_LPWR               7U /* Low-power reset */
#define LTX_RESET_FAULT              8U /* CPU HardFault / BusFault / UsageFault / unexpected IRQ */
#define LTX_PASSTHROUGH_EXIT_HOLD_MS 3000U
#define LTX_PT_BAUD_DEFAULT          115200U /* ESP32 ROM bootloader baud when passthrough starts */
#define LTX_PT_BAUD_SWITCH_DELAY_MS  20U /* re-clock after esptool CHANGE_BAUDRATE (ESP answers at old baud first) */
#define LTX_PT_BAUD_MIN              9600U
#define LTX_PT_BAUD_MAX              3000000U
#define LTX_INT_CRSF_BAUD            921600U
#define LTX_RF_RESTART_DELAY_MS      100U    /* module power-cycle off time when no exit_bootloader hook */
#define LTX_RC_DEFAULT_PERIOD_US     4000U   /* 250 Hz RC frames until the module sends 0x3A sync */
#define LTX_RC_MIN_PERIOD_US         1000U   /* 1 kHz */
#define LTX_RC_MAX_PERIOD_US         50000U  /* 20 Hz */
#define LTX_RC_SYNC_TIMEOUT_MS       1500U   /* no 0x3A for this long: back to the default rate */
#define LTX_RC_SYNC_VALID_MAX_US     1000000 /* 0x3A interval / |offset| beyond this is garbage, ignored */
/* ELRS sends offset = RF slot - arrival - margin; positive delays the next frame. */
#define LTX_RC_SYNC_PHASE_SIGN       1

/* usb_hid_send_report buttons_mask */
#define LTX_HID_BTN_SA      (1U << 0)
#define LTX_HID_BTN_SB_HIGH (1U << 1)
#define LTX_HID_BTN_SC_HIGH (1U << 2)
#define LTX_HID_BTN_SD      (1U << 3)
#define LTX_HID_BTN_SE      (1U << 4)
#define LTX_HID_BTN_M       (1U << 5)
#define LTX_HID_BTN_SB_MID  (1U << 6)
#define LTX_HID_BTN_SC_MID  (1U << 7)

#define CRSF_PARAM_UINT8     0x00
#define CRSF_PARAM_INT8      0x01
#define CRSF_PARAM_UINT16    0x02
#define CRSF_PARAM_INT16     0x03
#define CRSF_PARAM_SELECTION 0x09
#define CRSF_PARAM_STRING    0x0A
#define CRSF_PARAM_FOLDER    0x0B
#define CRSF_PARAM_INFO      0x0C
#define CRSF_PARAM_COMMAND   0x0D

typedef enum {
    LTX_PWR_OFF = 0,
    LTX_PWR_TURNING_ON,
    LTX_PWR_RUNNING,
    LTX_PWR_TURNING_OFF,
    LTX_PWR_CALIBRATING,
    LTX_PWR_PASSTHROUGH
} ltx_power_state_t;

typedef enum {
    LTX_SW_CFG_2POS = 0,
    LTX_SW_CFG_3POS = 1,
    LTX_SW_CFG_MOMENTARY = 2,
    LTX_SW_CFG_TOGGLE_CLICK = 3, /* latched state persisted on clean power-off */
    LTX_SW_CFG_TOGGLE_HOLD = 4,  /* toggles on a >= 1 s hold */
    LTX_SW_CFG_DOUBLE_CLICK = 5
} ltx_switch_cfg_t;

typedef enum {
    LTX_LED_MODE_BATTERY = 0,
    LTX_LED_MODE_SIGNAL = 1,
    LTX_LED_MODE_MODEL = 2,
    LTX_LED_MODE_COUNT
} ltx_led_mode_t;

typedef enum {
    LTX_BTN_ACT_NONE = 0,
    LTX_BTN_ACT_NEXT_MODEL,
    LTX_BTN_ACT_PREV_MODEL,
    LTX_BTN_ACT_ELRS_BIND,
    LTX_BTN_ACT_ELRS_WIFI,
    LTX_BTN_ACT_CALIB_START, /* RUNNING: start calibration; CALIBRATING: sample centre + save */
    LTX_BTN_ACT_MUTE_BUZZER,
    LTX_BTN_ACT_TOGGLE_BTN_CH,
    LTX_BTN_ACT_LED_MODE,     /* cycle the 4-LED bar mode */
    LTX_BTN_ACT_CALIB_CANCEL, /* CALIBRATING: discard, keep the old calibration */
    LTX_BTN_ACT_ELRS_FINDER,
    LTX_BTN_ACT_CALIB_RESET, /* reset stick calibration to defaults */
    LTX_BTN_ACT_PASSTHROUGH, /* RUNNING in USB VCP mode: enter ELRS passthrough; PASSTHROUGH: exit */
    LTX_BTN_ACT_DFU,         /* save, then reset into the bootloader for a firmware update */
    LTX_BTN_ACT_TOGGLE_RF,   /* toggle internal ELRS RF power on / off */
    LTX_BTN_ACT_SAVE_GPS,    /* capture last valid GPS coordinates (persisted on power-off) */
    LTX_BTN_ACT_COUNT
} ltx_btn_action_t;

typedef enum {
    LTX_SRC_NONE = 0,
    LTX_SRC_AIL,
    LTX_SRC_ELE,
    LTX_SRC_THR,
    LTX_SRC_RUD,
    LTX_SRC_POT,
    LTX_SRC_SA,
    LTX_SRC_SB,
    LTX_SRC_SC,
    LTX_SRC_SD,
    LTX_SRC_SE,
    LTX_SRC_BTN_M,
    LTX_SRC_BTN_PWR,
    LTX_SRC_MAX, /* constant +100% */
    LTX_SRC_IN1,
    LTX_SRC_IN2,
    LTX_SRC_IN3,
    LTX_SRC_IN4,
    LTX_SRC_IN5,
    LTX_SRC_IN6,
    LTX_SRC_IN7,
    LTX_SRC_IN8,
    LTX_SRC_LS1,
    LTX_SRC_LS2,
    LTX_SRC_LS3,
    LTX_SRC_LS4,
    LTX_SRC_LS5,
    LTX_SRC_LS6,
    LTX_SRC_LS7,
    LTX_SRC_LS8,
    LTX_SRC_VBAT_MV,
    LTX_SRC_CH1, /* CH1..CH10: previous tick's mix sums (overflow channel mixing) */
    LTX_SRC_CH2,
    LTX_SRC_CH3,
    LTX_SRC_CH4,
    LTX_SRC_CH5,
    LTX_SRC_CH6,
    LTX_SRC_CH7,
    LTX_SRC_CH8,
    LTX_SRC_CH9,
    LTX_SRC_CH10,
    LTX_SRC_MIX_COUNT,
    /* Telemetry sensors (Logical Switches only; read live from core->telem) */
    LTX_SRC_TLM_RSSI = LTX_SRC_MIX_COUNT, /* uplink RSSI, dBm */
    LTX_SRC_TLM_LQ,                       /* uplink LQ, 0..100 % */
    LTX_SRC_TLM_SNR,                      /* uplink SNR, dB */
    LTX_SRC_TLM_TX_PWR,                   /* TX RF power, mW */
    LTX_SRC_TLM_DL_RSSI,                  /* downlink RSSI, dBm */
    LTX_SRC_TLM_DL_LQ,                    /* downlink LQ, 0..100 % */
    LTX_SRC_TLM_RX_VBAT,                  /* craft battery, 0.1 V */
    LTX_SRC_TLM_RX_CURR,                  /* craft current, 0.1 A */
    LTX_SRC_TLM_RX_FUEL,                  /* capacity drawn, mAh (capped 32767) */
    LTX_SRC_TLM_RX_BATT_PCT,              /* craft battery remaining, 0..100 % */
    LTX_SRC_TLM_GPS_SATS,                 /* GPS satellites */
    LTX_SRC_TLM_GPS_SPD,                  /* GPS ground speed, 0.1 km/h */
    LTX_SRC_TLM_GPS_ALT,                  /* GPS altitude, m */
    LTX_SRC_TLM_BARO_ALT,                 /* barometric altitude, 0.1 m */
    LTX_SRC_TLM_VSPD,                     /* vertical speed, 0.1 m/s */
    LTX_SRC_TLM_PITCH,                    /* pitch, deg (-180..180) */
    LTX_SRC_TLM_ROLL,                     /* roll, deg (-180..180) */
    LTX_SRC_TLM_YAW,                      /* yaw, deg (-180..180) */
    LTX_SRC_COUNT
} ltx_source_t;

/* Switch condition codes: 0 = always on, bit 7 inverts */
typedef enum {
    LTX_SW_ALWAYS = 0,
    LTX_SW_SA_LOW,
    LTX_SW_SA_HIGH,
    LTX_SW_SB_LOW,
    LTX_SW_SB_MID,
    LTX_SW_SB_HIGH,
    LTX_SW_SC_LOW,
    LTX_SW_SC_MID,
    LTX_SW_SC_HIGH,
    LTX_SW_SD_LOW,
    LTX_SW_SD_HIGH,
    LTX_SW_SE_LOW,
    LTX_SW_SE_HIGH,
    LTX_SW_BTN_M_ON,
    LTX_SW_BTN_PWR_ON,
    LTX_SW_LS1,
    LTX_SW_LS2,
    LTX_SW_LS3,
    LTX_SW_LS4,
    LTX_SW_LS5,
    LTX_SW_LS6,
    LTX_SW_LS7,
    LTX_SW_LS8,
    LTX_SW_NOT_FLAG = 0x80
} ltx_switch_cond_t;

typedef enum {
    LTX_MLTPX_ADD = 0,
    LTX_MLTPX_MUL = 1,
    LTX_MLTPX_REP = 2
} ltx_mltpx_t;

typedef enum {
    LTX_LS_NONE = 0,
    LTX_LS_A_GT_X,
    LTX_LS_A_LT_X,
    LTX_LS_ABS_A_GT_X,
    LTX_LS_AND,
    LTX_LS_OR,
    LTX_LS_XOR,
    LTX_LS_STICKY,
    LTX_LS_A_EQ_X, /* a ~ x: +-1 % on sticks/channels, +-50 mV on VBAT, exact on telemetry */
    LTX_LS_A_NEQ_X /* a !~ x */
} ltx_ls_func_t;

typedef enum {
    LTX_SF_NONE = 0,
    LTX_SF_OVERRIDE_CH, /* param1=ch, param2=value -125..125 % */
    LTX_SF_PLAY_BEEP,   /* param1: 1=short, 2=midtone, 3=double, 4=alarm; param2: repeat_s (0=once, 1..60) */
    LTX_SF_SET_RF_CTRL, /* param1: 0=RF off, 1=RF on */
    LTX_SF_RESET_TRIMS,
    LTX_SF_ELRS_FINDER, /* ELRS Finder runs while the switch is on */
    LTX_SF_RUN_ACTION   /* param1: ltx_btn_action_t, runs once when switch turns on */
} ltx_sf_func_t;

#endif /* LTX_TYPES_H */
