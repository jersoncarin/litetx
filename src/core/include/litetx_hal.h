/*
 * This file is part of LiteTX.
 *
 * Copyright (c) 2026 Jerson Carin
 *
 * LiteTX is licensed under the GNU General Public License v2.0 (GPL-2.0).
 * See the LICENSE file in the project root for details.
 */

#ifndef LITETX_HAL_H
#define LITETX_HAL_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    LTX_PORT_A = 0,
    LTX_PORT_B = 1,
    LTX_PORT_C = 2,
    LTX_PORT_D = 3
} ltx_gpio_port_t;

typedef struct {
    uint8_t port; /* ltx_gpio_port_t */
    uint8_t pin;  /* 0..15 */
} ltx_pin_t;

/* RadioMaster T8L (N32G435) pinout. Analog inputs in DMA scan order. */
#define LTX_PIN_GIMBAL_RV     ((ltx_pin_t){ LTX_PORT_A, 0 }) /* ADC_CH1 Ele */
#define LTX_PIN_GIMBAL_RH     ((ltx_pin_t){ LTX_PORT_A, 1 }) /* ADC_CH2 Ail (inverted on PCB) */
#define LTX_PIN_GIMBAL_LV     ((ltx_pin_t){ LTX_PORT_A, 2 }) /* ADC_CH3 Thr (inverted on PCB) */
#define LTX_PIN_GIMBAL_LH     ((ltx_pin_t){ LTX_PORT_A, 3 }) /* ADC_CH4 Rud */
#define LTX_PIN_AUX_POT       ((ltx_pin_t){ LTX_PORT_A, 4 }) /* ADC_CH5 CH10 wheel (inverted on PCB) */
#define LTX_PIN_TRIM_LADDER_A ((ltx_pin_t){ LTX_PORT_A, 6 }) /* ADC_CH7 */
#define LTX_PIN_VBAT_ADC      ((ltx_pin_t){ LTX_PORT_A, 7 }) /* ADC_CH8 */
#define LTX_PIN_TRIM_LADDER_B ((ltx_pin_t){ LTX_PORT_B, 0 }) /* ADC_CH9 */

#define LTX_PIN_SW_SA   ((ltx_pin_t){ LTX_PORT_B, 11 })
#define LTX_PIN_SW_SB_A ((ltx_pin_t){ LTX_PORT_B, 2 })
#define LTX_PIN_SW_SB_B ((ltx_pin_t){ LTX_PORT_B, 10 })
#define LTX_PIN_SW_SC_A ((ltx_pin_t){ LTX_PORT_B, 8 })
#define LTX_PIN_SW_SC_B ((ltx_pin_t){ LTX_PORT_B, 7 })
#define LTX_PIN_SW_SD   ((ltx_pin_t){ LTX_PORT_B, 6 })
#define LTX_PIN_SW_SE   ((ltx_pin_t){ LTX_PORT_B, 12 })
#define LTX_PIN_BTN_M   ((ltx_pin_t){ LTX_PORT_A, 5 })

#define LTX_PIN_PWR_HOLD ((ltx_pin_t){ LTX_PORT_B, 9 })  /* soft-power latch, 1 = on */
#define LTX_PIN_BTN_PWR  ((ltx_pin_t){ LTX_PORT_C, 15 }) /* active-low */
#define LTX_PIN_CHG_DET  ((ltx_pin_t){ LTX_PORT_C, 14 })

#define LTX_PIN_LED0       ((ltx_pin_t){ LTX_PORT_B, 5 })
#define LTX_PIN_LED1       ((ltx_pin_t){ LTX_PORT_B, 4 })
#define LTX_PIN_LED2       ((ltx_pin_t){ LTX_PORT_B, 3 })
#define LTX_PIN_LED3       ((ltx_pin_t){ LTX_PORT_A, 15 })
#define LTX_PIN_LED_TRIM_A ((ltx_pin_t){ LTX_PORT_D, 15 })
#define LTX_PIN_LED_TRIM_B ((ltx_pin_t){ LTX_PORT_D, 14 })

#define LTX_PIN_BUZZER ((ltx_pin_t){ LTX_PORT_B, 1 }) /* TIM3_CH4 PWM */

#define LTX_PIN_INT_ELRS_TX   ((ltx_pin_t){ LTX_PORT_A, 9 })  /* USART1_TX */
#define LTX_PIN_INT_ELRS_RX   ((ltx_pin_t){ LTX_PORT_A, 10 }) /* USART1_RX */
#define LTX_PIN_INT_ELRS_EN   ((ltx_pin_t){ LTX_PORT_B, 13 })
#define LTX_PIN_INT_ELRS_BOOT ((ltx_pin_t){ LTX_PORT_B, 14 }) /* ESP32 GPIO0 strap */

#define LTX_PIN_USB_DM ((ltx_pin_t){ LTX_PORT_A, 11 })
#define LTX_PIN_USB_DP ((ltx_pin_t){ LTX_PORT_A, 12 })

typedef enum {
    LTX_ADC_GIMBAL_RH = 0,
    LTX_ADC_GIMBAL_RV = 1,
    LTX_ADC_GIMBAL_LV = 2,
    LTX_ADC_GIMBAL_LH = 3,
    LTX_ADC_AUX_POT = 4,
    LTX_ADC_LADDER_A = 5,
    LTX_ADC_VBAT = 6,
    LTX_ADC_LADDER_B = 7,
    LTX_ADC_COUNT = 8
} ltx_adc_ch_t;

typedef enum {
    LTX_USB_MODE_OFF = 0,
    LTX_USB_MODE_HID = 1, /* normal power-on */
    LTX_USB_MODE_VCP = 2  /* M held at power-on: MSP + passthrough */
} ltx_usb_mode_t;

typedef struct {
    const char *target_name;

    void (*init)(void);
    uint32_t (*millis)(void);
    /* Optional. Without it the RC frame schedule falls back to 1 ms steps. */
    uint32_t (*micros)(void);
    /* Optional. Last hardware reset cause (LTX_RESET_*). */
    uint8_t (*reset_reason)(void);
    void (*system_reset)(bool enter_dfu);

    bool (*gpio_read)(ltx_pin_t pin);
    void (*gpio_write)(ltx_pin_t pin, bool high);
    void (*adc_read_all)(uint16_t out_raw[LTX_ADC_COUNT]);

    void (*buzzer_tone)(uint16_t freq_hz, uint8_t volume_pct);
    void (*buzzer_stop)(void);

    void (*int_rf_set_power)(bool enabled);
    void (*int_rf_set_baud)(uint32_t baud);
    void (*int_rf_enter_bootloader)(void);
    /* Releases GPIO0 and power-cycles the module. Optional (core then only power-cycles). */
    void (*int_rf_exit_bootloader)(void);
    void (*int_rf_send)(const uint8_t *data, uint16_t len);
    uint16_t (*int_rf_recv)(uint8_t *buf, uint16_t max_len);

    void (*usb_set_mode)(ltx_usb_mode_t mode);
    void (*usb_hid_send_report)(uint8_t buttons_mask, const uint16_t ch_us[8]);
    void (*usb_vcp_send)(const uint8_t *data, uint16_t len);
    uint16_t (*usb_vcp_recv)(uint8_t *buf, uint16_t max_len);

    /* Saved only on power-off or explicit save, to spare the flash */
    bool (*flash_load)(void *blob, uint32_t size);
    bool (*flash_save)(const void *blob, uint32_t size);
} ltx_hal_t;

#ifdef __cplusplus
}
#endif

#endif /* LITETX_HAL_H */
