/* HAL for the real RadioMaster T8L (N32G435). */

#ifndef TARGET_T8L_N32G435_H
#define TARGET_T8L_N32G435_H

#include "../../core/include/litetx_core.h"

#ifdef __cplusplus
extern "C" {
#endif

#define N32_APP_BASE            0x08006000UL
#define N32_FLASH_STORAGE_BASE  0x0801C000UL /* 14 KB for global settings + 10 models */
#define N32_FLASH_DFU_FLAG_PAGE 0x0801F800UL /* 2 KB; factory bootloader checks byte 1 == 0x5A */
#define N32_FLASH_PAGE_SIZE     0x00000800UL
#define N32_RESET_DELAY_MS      50U /* let the MSP reply leave over USB before resetting */
#define N32_FAULT_MAGIC         0xFA17B007UL

extern volatile uint32_t g_n32_fault_magic;
extern volatile uint32_t g_n32_fault_code;

const ltx_hal_t *ltx_target_t8l_n32g435_get_hal(void);
void n32_service(void); /* call from the main loop: kicks IWDG and runs pending resets */
void n32_reset_service(void);
void n32_systick_inc_1ms(void);
void n32_delay_ms(uint32_t ms);

/* Dual-personality USB driver (CDC VCP + HID joystick) in usb_t8l.c */
void n32_usb_init_off(void);
void n32_usb_set_mode(ltx_usb_mode_t mode);
void n32_usb_hid_send_report(uint8_t buttons_mask, const uint16_t ch_us[8]);
void n32_usb_vcp_send(const uint8_t *data, uint16_t len);
uint16_t n32_usb_vcp_recv(uint8_t *buf, uint16_t max_len);

#ifdef __cplusplus
}
#endif

#endif /* TARGET_T8L_N32G435_H */
