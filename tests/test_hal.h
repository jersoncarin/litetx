/* Headless mock T8L HAL for the host test suite. Uses the same pins and ADC map as the
 * real radio and fakes the ELRS modules, USB (VCP/HID) and flash storage. */

#ifndef TEST_HAL_H
#define TEST_HAL_H

#include "litetx_core.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t sim_time_ms;
    uint16_t gpio_in[4]; /* ports A..D; inputs are pulled up, so 1 = idle */
    uint16_t gpio_out[4];
    uint16_t adc_raw[LTX_ADC_COUNT];

    bool buzzer_on;
    uint16_t buzzer_freq_hz;
    uint8_t buzzer_vol_pct;
    uint16_t buzzer_last_freq_hz; /* kept after stop */
    uint32_t buzzer_tone_seq;     /* bumped on every tone so audio catches very short beeps */

    bool int_rf_powered;
    uint32_t int_rf_baud;
    bool int_rf_in_bootloader;
    uint8_t int_rf_last_tx[64];
    uint16_t int_rf_last_tx_len;
    uint32_t int_rf_frame_count;

    uint8_t sim_model_id; /* last CRSF model-select ID the fake module accepted */
    uint32_t sim_model_id_frames;
    uint32_t int_rf_power_on_ms;
    uint16_t sim_module_boot_ms; /* frames sent this soon after power-on are lost; 0 = answers at once */

    bool sim_rx_connected;
    uint8_t sim_rx_rssi_abs; /* 55 means -55 dBm */
    uint8_t sim_rx_lq;
    int8_t sim_rx_snr;

    ltx_usb_mode_t usb_mode;
    uint8_t hid_buttons;
    uint16_t hid_ch_us[8];
    uint32_t hid_report_count;

    uint8_t vcp_tx_buf[4096];
    uint16_t vcp_tx_len;
    uint8_t vcp_rx_buf[4096];
    uint16_t vcp_rx_len;

    uint32_t int_rf_boot_exits;
    uint32_t int_rf_power_cycles; /* module power off -> on */

    bool dfu_entered;     /* last system_reset() asked for DFU */
    uint32_t reset_count; /* system_reset() calls */
    bool reset_pending;   /* requested but not emulated yet */
    bool reset_pending_dfu;
    bool in_dfu_bootloader;   /* sitting in the factory DFU bootloader, core halted */
    uint32_t resets_emulated; /* core re-inits done (reboot or DFU exit) */
    char flash_file_path[1024];
    uint8_t flash_mem[sizeof(ltx_storage_t)];
    bool flash_initialized;
    bool flash_last_save_ok;
    uint32_t flash_save_attempts;

    uint16_t sim_time_us; /* sub-ms part of the clock, 0..999 */
} ltx_virtual_hw_t;

const ltx_hal_t *ltx_target_virtual_t8l_get_hal(void);
ltx_virtual_hw_t *ltx_virtual_get_hw(void);

/* helpers the GUI and tests use to drive the simulated pins and ADCs */
void ltx_virt_set_flash_path(const char *path);
void ltx_virt_set_power_button(bool pressed);
void ltx_virt_set_m_button(bool pressed);
void ltx_virt_set_charger_plugged(bool plugged);
void ltx_virt_set_stick_adc(uint8_t axis_0_to_3, uint16_t adc_val);
void ltx_virt_set_pot_adc(uint16_t adc_val);
/* Stick axes rest at the factory centre and move between the factory min/max (same as the
 * default calibration). pos is -1000..0..+1000. */
uint16_t ltx_virt_axis_adc(uint8_t axis_0_to_3, int32_t pos);
int32_t ltx_virt_axis_pos(uint8_t axis_0_to_3, uint16_t adc_val);
uint16_t ltx_virt_axis_center(uint8_t axis_0_to_3);
void ltx_virt_set_battery_percent(uint8_t pct);
void ltx_virt_set_switch_pos(uint8_t sw_idx_0_to_4, uint8_t pos);
void ltx_virt_set_trim_key(uint8_t ladder_0_or_1, uint8_t key_0_to_5);
void ltx_virt_set_elrs_link(bool connected, uint8_t rssi_abs, uint8_t lq, int8_t snr);
/* Calls ltx_core_tick() every step_ms and ltx_core_rc_service() every 1 ms in between,
 * like the main loop, so RC rates up to 1 kHz work. */
void ltx_virt_step_ms(ltx_core_t *core, uint32_t total_ms, uint16_t step_ms);
/* moves the clock only, no core calls */
void ltx_virt_advance_us(uint32_t us);

/* hal->system_reset() only requests a reset (the MSP handler is still writing its reply);
 * this carries it out. A plain reset keeps the physical inputs and re-inits the core from
 * flash, so the radio comes back off like a real reboot. A DFU reset halts the core until
 * ltx_virt_exit_dfu(). Called by ltx_virt_step_ms(); returns true if it reset. */
bool ltx_virt_service_reset(ltx_core_t *core);
/* re-inits the core from flash, which clears the 0x5A DFU marker; no-op outside DFU */
void ltx_virt_exit_dfu(ltx_core_t *core);
/* Raw USB VCP bytes in, as on the real port: queues them, ticks the core (no time passes)
 * until it has read them, and returns what the radio sent back. Used in passthrough,
 * where the bytes go to the ELRS module and only the exit request reaches the radio. */
uint16_t ltx_virt_vcp_exchange(ltx_core_t *core, const uint8_t *in, uint16_t len, uint8_t *out, uint16_t max_out);
bool ltx_virt_flash_last_save_ok(void);

#ifdef __cplusplus
}
#endif

#endif /* TEST_HAL_H */
