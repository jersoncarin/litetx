/* Headless mock T8L HAL for the host test suite. The fake ELRS module and the RX at 0xEC
 * answer CRSF ping (0x28 -> 0x29) and parameter read/write (0x2C/0x2D -> 0x2B). */

#include "test_hal.h"
#include <string.h>
#include <stdio.h>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

static ltx_virtual_hw_t g_vhw;

/* ELRS parameter tables for the fake modules */
typedef struct {
    uint8_t field_id;
    uint8_t parent_id;
    uint8_t data_type;
    const char *name;
    const char *options;
    uint8_t value;
    uint8_t min_val;
    uint8_t max_val;
    uint8_t default_val;
    const char *unit;
} sim_elrs_param_t;

static const sim_elrs_param_t k_sim_int_tx_defaults[12] = {
    { 1, 0, CRSF_PARAM_SELECTION, "Packet Rate", "50Hz;100Hz Full;150Hz;250Hz;333Hz Full;500Hz;D250;D500;F500;F1000", 3,
      0, 9, 3, "" },
    { 2, 0, CRSF_PARAM_SELECTION, "Telem Ratio", "Std;Off;1:128;1:64;1:32;1:16;1:8;1:4;1:2;Race", 6, 0, 9, 0, "" },
    { 3, 0, CRSF_PARAM_SELECTION, "Switch Mode", "Wide;Hybrid", 1, 0, 1, 1, "" },
    { 4, 0, CRSF_PARAM_SELECTION, "Model Match", "Off;On", 0, 0, 1, 0, "" },
    { 5, 0, CRSF_PARAM_FOLDER, "TX Power", "", 0, 0, 0, 0, "" },
    { 6, 5, CRSF_PARAM_SELECTION, "Max Power", "10;25;50;100;250", 3, 0, 4, 3, "mW" },
    { 7, 5, CRSF_PARAM_SELECTION, "Dynamic", "Off;Dyn;AUX9;AUX10;AUX11;AUX12", 1, 0, 5, 1, "" },
    { 8, 0, CRSF_PARAM_FOLDER, "WiFi Connectivity", "", 0, 0, 0, 0, "" },
    { 9, 8, CRSF_PARAM_COMMAND, "Enable WiFi", "Start WiFi", 0, 0, 0, 0, "" },
    { 10, 8, CRSF_PARAM_COMMAND, "Enable Rx WiFi", "Start RX WiFi", 0, 0, 0, 0, "" },
    { 11, 0, CRSF_PARAM_COMMAND, "Bind", "Enter Bind", 0, 0, 0, 0, "" },
    { 12, 0, CRSF_PARAM_INFO, "3.4.3 ISM2G4", "0/250  Good", 0, 0, 0, 0, "" }
};

static const sim_elrs_param_t k_sim_rx_defaults[6] = {
    { 1, 0, CRSF_PARAM_SELECTION, "Protocol", "CRSF;Inverted CRSF;SBUS;Inverted SBUS;SUMD;DJI RS2 Pro", 0, 0, 5, 0,
      "" },
    { 2, 0, CRSF_PARAM_SELECTION, "SBUS Failsafe", "No Pulses;Last Pos", 0, 0, 1, 0, "" },
    { 3, 0, CRSF_PARAM_SELECTION, "Init Rate", "50Hz;150Hz;250Hz;500Hz", 2, 0, 3, 2, "" },
    { 4, 0, CRSF_PARAM_SELECTION, "BindStorage", "Persistent;Volatile;Returnable", 0, 0, 2, 0, "" },
    { 5, 0, CRSF_PARAM_COMMAND, "Set Failsafe Pos", "Confirm Failsafe", 0, 0, 0, 0, "" },
    { 6, 0, CRSF_PARAM_INFO, "3.4.3 RX", "9d4e2a", 0, 0, 0, 0, "" }
};

static sim_elrs_param_t g_sim_int_tx_params[12];
static sim_elrs_param_t g_sim_rx_params[6];
/* Per-receiver TX parameter values (Rate, Telem, Switch, Model Match, Max Power, Dynamic), 64 slots */
static uint8_t g_sim_tx_model_vals[LTX_ELRS_MAX_MODEL_ID + 1U][12];

static void sim_apply_tx_slot(uint8_t mid)
{
    if (mid > LTX_ELRS_MAX_MODEL_ID) return;
    for (int i = 0; i < 12; i++) {
        if (g_sim_int_tx_params[i].data_type == CRSF_PARAM_SELECTION) {
            g_sim_int_tx_params[i].value = g_sim_tx_model_vals[mid][i];
        }
    }
}

/* replies waiting to be read back by the handset */
static uint8_t g_sim_crsf_resp_q[8][240];
static uint16_t g_sim_crsf_resp_len[8];
static uint8_t g_sim_crsf_q_head = 0;
static uint8_t g_sim_crsf_q_tail = 0;

static void sim_crsf_queue_clear(void)
{
    g_sim_crsf_q_head = 0;
    g_sim_crsf_q_tail = 0;
}

static void queue_sim_crsf_frame(const uint8_t *frame, uint16_t len)
{
    uint8_t next = (uint8_t)((g_sim_crsf_q_head + 1U) % 8U);
    if (next == g_sim_crsf_q_tail || len > 240) return;
    memcpy(g_sim_crsf_resp_q[g_sim_crsf_q_head], frame, len);
    g_sim_crsf_resp_len[g_sim_crsf_q_head] = len;
    g_sim_crsf_q_head = next;
}

static void build_and_queue_device_info_0x29(uint8_t orig_addr)
{
    uint8_t f[96];
    const char *dev_name = (orig_addr == 0xEC) ? "ELRS Diversity RX" : "RM T8L Int 2.4G";
    uint8_t fcnt = (orig_addr == 0xEC) ? 6 : 12;

    uint8_t idx = 0;
    f[idx++] = 0xEA;
    f[idx++] = 0; /* length, filled in below */
    f[idx++] = 0x29;
    f[idx++] = 0xEA;
    f[idx++] = orig_addr;

    size_t nlen = strlen(dev_name);
    memcpy(&f[idx], dev_name, nlen + 1);
    idx = (uint8_t)(idx + nlen + 1U);

    /* serial, hw and sw version (ELRS 0x00MMmmpp = v3.4.3) */
    memcpy(&f[idx], "ELRS\x00\x01\x00\x00\x00\x03\x04\x03", 12);
    idx += 12;
    f[idx++] = fcnt;
    f[idx++] = 1; /* parameter protocol version */

    f[1] = (uint8_t)(idx - 1U); /* type..payload + crc */
    f[idx] = ltx_crc8_d5(&f[2], (uint32_t)(idx - 2U));
    idx++;

    queue_sim_crsf_frame(f, idx);
}

static void build_and_queue_param_entry_0x2B(uint8_t orig_addr, uint8_t field_id)
{
    sim_elrs_param_t *table = (orig_addr == 0xEC) ? g_sim_rx_params : g_sim_int_tx_params;
    uint8_t count = (orig_addr == 0xEC) ? 6 : 12;
    if (field_id < 1 || field_id > count) return;

    const sim_elrs_param_t *p = &table[field_id - 1];
    uint8_t f[240];
    uint8_t idx = 0;
    f[idx++] = 0xEA;
    f[idx++] = 0; /* length, filled in below */
    f[idx++] = 0x2B;
    f[idx++] = 0xEA;
    f[idx++] = orig_addr;
    f[idx++] = p->field_id;
    f[idx++] = 0; /* chunks remaining */
    f[idx++] = p->parent_id;
    f[idx++] = p->data_type;

    size_t nlen = strlen(p->name);
    memcpy(&f[idx], p->name, nlen + 1);
    idx = (uint8_t)(idx + nlen + 1U);

    if (p->data_type == CRSF_PARAM_SELECTION) {
        size_t olen = strlen(p->options);
        memcpy(&f[idx], p->options, olen + 1);
        idx = (uint8_t)(idx + olen + 1U);
        f[idx++] = p->value;
        f[idx++] = p->min_val;
        f[idx++] = p->max_val;
        f[idx++] = p->default_val;
        size_t ulen = strlen(p->unit);
        memcpy(&f[idx], p->unit, ulen + 1);
        idx = (uint8_t)(idx + ulen + 1U);
    } else if (p->data_type == CRSF_PARAM_FOLDER) {
        f[idx++] = 0xFF; /* end of children list */
    } else if (p->data_type == CRSF_PARAM_INFO) {
        size_t ilen = strlen(p->options);
        memcpy(&f[idx], p->options, ilen + 1);
        idx = (uint8_t)(idx + ilen + 1U);
    } else if (p->data_type == CRSF_PARAM_COMMAND) {
        f[idx++] = p->value; /* status */
        f[idx++] = 100;      /* timeout */
        size_t clen = strlen(p->options);
        memcpy(&f[idx], p->options, clen + 1);
        idx = (uint8_t)(idx + clen + 1U);
    }

    f[1] = (uint8_t)(idx - 1U);
    f[idx] = ltx_crc8_d5(&f[2], (uint32_t)(idx - 2U));
    idx++;

    queue_sim_crsf_frame(f, idx);
}

static void handle_outgoing_crsf_to_sim_module(const uint8_t *data, uint16_t len)
{
    if (len < 6) return;
    uint8_t ftype = data[2];
    uint8_t dest = data[3];
    if (dest != 0xEE && dest != 0xEC && dest != 0x00) return;
    if (dest == 0xEC && !g_vhw.sim_rx_connected) return;
    uint8_t target = (dest == 0xEC) ? 0xEC : 0xEE;

    if (ftype == 0x32 && len >= 10 && data[1] == 8 && data[5] == 0x10 && data[6] == 0x05 &&
        data[8] == ltx_crc8_ba(&data[2], 6) && data[9] == ltx_crc8_d5(&data[2], 7)) {
        g_vhw.sim_model_id = data[7]; /* model select command */
        g_vhw.sim_model_id_frames++;
        sim_apply_tx_slot(g_vhw.sim_model_id);
        return;
    }
    if (ftype == 0x28) { /* ping */
        build_and_queue_device_info_0x29(target);
    } else if (ftype == 0x2C && len >= 7) { /* parameter read */
        uint8_t field_id = data[5];
        build_and_queue_param_entry_0x2B(target, field_id);
    } else if (ftype == 0x2D && len >= 7) { /* parameter write */
        uint8_t field_id = data[5];
        uint8_t val = data[6];
        sim_elrs_param_t *table = (target == 0xEC) ? g_sim_rx_params : g_sim_int_tx_params;
        uint8_t count = (target == 0xEC) ? 6 : 12;
        if (field_id >= 1 && field_id <= count) {
            sim_elrs_param_t *p = &table[field_id - 1];
            if (p->data_type == CRSF_PARAM_SELECTION) {
                if (val <= p->max_val) {
                    p->value = val;
                    if (target == 0xEE && g_vhw.sim_model_id <= LTX_ELRS_MAX_MODEL_ID) {
                        g_sim_tx_model_vals[g_vhw.sim_model_id][field_id - 1] = val;
                    }
                }
            } else if (p->data_type == CRSF_PARAM_COMMAND) {
                p->value = 0; /* command done, back to ready */
            }
            build_and_queue_param_entry_0x2B(target, field_id);
        }
    }
}

static void virt_set_pin_in(ltx_pin_t pin, bool high)
{
    if (pin.port > 3 || pin.pin > 15) return;
    if (high) {
        g_vhw.gpio_in[pin.port] |= (uint16_t)(1U << pin.pin);
    } else {
        g_vhw.gpio_in[pin.port] &= (uint16_t)~(1U << pin.pin);
    }
}

static void virt_init(void)
{
    for (int p = 0; p < 4; p++) {
        g_vhw.gpio_in[p] = 0xFFFFU;
        g_vhw.gpio_out[p] = 0x0000U;
    }
    /* ESP32 GPIO0 strap (PB14) idles high; low at power-on means ROM bootloader */
    g_vhw.gpio_out[LTX_PIN_INT_ELRS_BOOT.port] |= (uint16_t)(1U << LTX_PIN_INT_ELRS_BOOT.pin);
    virt_set_pin_in(LTX_PIN_CHG_DET, false);

    virt_set_pin_in(LTX_PIN_SW_SB_A, true);
    virt_set_pin_in(LTX_PIN_SW_SB_B, true);
    virt_set_pin_in(LTX_PIN_SW_SC_A, true);
    virt_set_pin_in(LTX_PIN_SW_SC_B, true);

    for (uint8_t a = 0; a < 4; a++) g_vhw.adc_raw[a] = ltx_virt_axis_center(a);
    g_vhw.adc_raw[LTX_ADC_GIMBAL_LV] =
        ltx_virt_axis_adc(LTX_ADC_GIMBAL_LV, -1000); /* throttle doesn't centre, start it low */
    g_vhw.adc_raw[LTX_ADC_AUX_POT] = 2048;
    g_vhw.adc_raw[LTX_ADC_LADDER_A] = 4095;
    g_vhw.adc_raw[LTX_ADC_VBAT] = 1530; /* ~80% */
    g_vhw.adc_raw[LTX_ADC_LADDER_B] = 4095;

    memcpy(g_sim_int_tx_params, k_sim_int_tx_defaults, sizeof(g_sim_int_tx_params));
    memcpy(g_sim_rx_params, k_sim_rx_defaults, sizeof(g_sim_rx_params));
    for (uint8_t m = 0; m <= LTX_ELRS_MAX_MODEL_ID; m++) {
        for (int i = 0; i < 12; i++) g_sim_tx_model_vals[m][i] = k_sim_int_tx_defaults[i].value;
    }
    g_vhw.sim_model_id = 0;
    g_vhw.sim_model_id_frames = 0;

    g_vhw.int_rf_baud = 921600;
    g_vhw.sim_rx_connected = true;
    g_vhw.sim_rx_rssi_abs = 52;
    g_vhw.sim_rx_lq = 100;
    g_vhw.sim_rx_snr = 9;
    sim_crsf_queue_clear();
    g_vhw.int_rf_powered = false; /* MCU reset releases the module enable and BOOT strap */
    g_vhw.int_rf_in_bootloader = false;
    g_vhw.buzzer_on = false;
    g_vhw.buzzer_freq_hz = 0;
}

static uint32_t virt_millis(void)
{
    return g_vhw.sim_time_ms;
}

static uint32_t virt_micros(void)
{
    return g_vhw.sim_time_ms * 1000U + g_vhw.sim_time_us;
}

static void virt_system_reset(bool enter_dfu)
{
    /* The caller (e.g. the MSP handler) is still on the stack, so only latch the request;
     * ltx_virt_service_reset() does the actual reset later. */
    g_vhw.dfu_entered = enter_dfu;
    g_vhw.reset_pending = true;
    g_vhw.reset_pending_dfu = g_vhw.reset_pending_dfu || enter_dfu;
    g_vhw.reset_count++;
}

static bool virt_gpio_read(ltx_pin_t pin)
{
    if (pin.port > 3 || pin.pin > 15) return false;
    return ((g_vhw.gpio_in[pin.port] >> pin.pin) & 1U) != 0;
}

static void virt_gpio_write(ltx_pin_t pin, bool high)
{
    if (pin.port > 3 || pin.pin > 15) return;
    if (high) {
        g_vhw.gpio_out[pin.port] |= (uint16_t)(1U << pin.pin);
    } else {
        g_vhw.gpio_out[pin.port] &= (uint16_t)~(1U << pin.pin);
        if (pin.port == LTX_PIN_PWR_HOLD.port && pin.pin == LTX_PIN_PWR_HOLD.pin) {
            /* power latch dropped, so the ESP32 GPIO0 strap is released too */
            g_vhw.gpio_out[LTX_PIN_INT_ELRS_BOOT.port] |= (uint16_t)(1U << LTX_PIN_INT_ELRS_BOOT.pin);
        }
    }
}

static void virt_adc_read_all(uint16_t out_raw[LTX_ADC_COUNT])
{
    memcpy(out_raw, g_vhw.adc_raw, sizeof(g_vhw.adc_raw));
}

static void virt_buzzer_tone(uint16_t freq_hz, uint8_t volume_pct)
{
    g_vhw.buzzer_on = true;
    g_vhw.buzzer_freq_hz = freq_hz;
    g_vhw.buzzer_vol_pct = volume_pct;
    g_vhw.buzzer_last_freq_hz = freq_hz;
    g_vhw.buzzer_tone_seq++;
}

static void virt_buzzer_stop(void)
{
    g_vhw.buzzer_on = false;
    g_vhw.buzzer_freq_hz = 0;
}

static void virt_int_rf_set_power(bool enabled)
{
    if (!enabled) {
        g_vhw.int_rf_in_bootloader = false;
        sim_crsf_queue_clear();
    } else if (!g_vhw.int_rf_powered) {
        /* the ESP32 samples GPIO0 (PB14) at power-on, low = ROM bootloader */
        g_vhw.int_rf_in_bootloader = (((g_vhw.gpio_out[LTX_PORT_B] >> 14) & 1U) == 0U);
        g_vhw.int_rf_power_on_ms = g_vhw.sim_time_ms;
        g_vhw.sim_model_id = 0; /* a rebooted module has forgotten the Receiver ID */
        sim_apply_tx_slot(0);
    }
    g_vhw.int_rf_powered = enabled;
    virt_gpio_write(LTX_PIN_INT_ELRS_EN, enabled);
}

static void virt_int_rf_set_baud(uint32_t baud)
{
    g_vhw.int_rf_baud = baud;
}

static void virt_int_rf_enter_bootloader(void)
{
    g_vhw.int_rf_in_bootloader = true;
    virt_gpio_write(LTX_PIN_INT_ELRS_BOOT, false);
    sim_crsf_queue_clear();
}

static void virt_int_rf_exit_bootloader(void)
{
    /* release GPIO0 and power-cycle so the module boots back into ELRS */
    g_vhw.int_rf_boot_exits++;
    virt_gpio_write(LTX_PIN_INT_ELRS_BOOT, true);
    virt_int_rf_set_power(false);
    virt_int_rf_set_power(true);
    g_vhw.int_rf_power_cycles++;
}

static void virt_int_rf_send(const uint8_t *data, uint16_t len)
{
    if (!g_vhw.int_rf_powered) return;
    uint16_t n = (len < sizeof(g_vhw.int_rf_last_tx)) ? len : (uint16_t)sizeof(g_vhw.int_rf_last_tx);
    memcpy(g_vhw.int_rf_last_tx, data, n);
    g_vhw.int_rf_last_tx_len = n;
    g_vhw.int_rf_frame_count++;
    if (g_vhw.int_rf_in_bootloader) return; /* ROM bootloader does not speak CRSF */
    if (g_vhw.sim_time_ms - g_vhw.int_rf_power_on_ms < g_vhw.sim_module_boot_ms) return; /* still booting */
    handle_outgoing_crsf_to_sim_module(data, len);
}

static uint16_t build_sim_link_stats_frame(uint8_t *buf, uint16_t max_len)
{
    if (max_len < 14) return 0;
    const sim_elrs_param_t *txp = g_sim_int_tx_params;
    buf[0] = 0xEA;
    buf[1] = 12;
    buf[2] = 0x14;
    /* ExpressLRS sends signed negative int8_t dBm (e.g. -55 dBm = 0xC9) */
    uint8_t rssi_b = (uint8_t)(-(int8_t)(g_vhw.sim_rx_connected ? g_vhw.sim_rx_rssi_abs : 120U));
    buf[3] = rssi_b;
    buf[4] = rssi_b;
    buf[5] = g_vhw.sim_rx_connected ? g_vhw.sim_rx_lq : 0;
    buf[6] = (uint8_t)g_vhw.sim_rx_snr;
    buf[7] = 0;
    buf[8] = txp[0].value;
    buf[9] = txp[5].value;
    buf[10] = rssi_b;
    buf[11] = g_vhw.sim_rx_connected ? g_vhw.sim_rx_lq : 0;
    buf[12] = (uint8_t)g_vhw.sim_rx_snr;
    buf[13] = ltx_crc8_d5(&buf[2], 11);
    return 14;
}

static uint16_t pop_sim_crsf_or_link_stats(uint8_t *buf, uint16_t max_len)
{
    while (g_sim_crsf_q_tail != g_sim_crsf_q_head) {
        uint8_t idx = g_sim_crsf_q_tail;
        uint16_t flen = g_sim_crsf_resp_len[idx];
        g_sim_crsf_q_tail = (uint8_t)((g_sim_crsf_q_tail + 1U) % 8U);
        if (flen <= max_len) {
            memcpy(buf, g_sim_crsf_resp_q[idx], flen);
            return flen;
        }
    }
    return build_sim_link_stats_frame(buf, max_len);
}

static uint16_t virt_int_rf_recv(uint8_t *buf, uint16_t max_len)
{
    if (!g_vhw.int_rf_powered || g_vhw.int_rf_in_bootloader) return 0;
    if (g_vhw.sim_time_ms - g_vhw.int_rf_power_on_ms < g_vhw.sim_module_boot_ms) return 0; /* still booting */
    return pop_sim_crsf_or_link_stats(buf, max_len);
}

static void virt_usb_set_mode(ltx_usb_mode_t mode)
{
    g_vhw.usb_mode = mode;
}

static void virt_usb_hid_send_report(uint8_t buttons_mask, const uint16_t ch_us[8])
{
    g_vhw.hid_buttons = buttons_mask;
    memcpy(g_vhw.hid_ch_us, ch_us, sizeof(g_vhw.hid_ch_us));
    g_vhw.hid_report_count++;
}

static void virt_usb_vcp_send(const uint8_t *data, uint16_t len)
{
    if (g_vhw.vcp_tx_len + len <= sizeof(g_vhw.vcp_tx_buf)) {
        memcpy(&g_vhw.vcp_tx_buf[g_vhw.vcp_tx_len], data, len);
        g_vhw.vcp_tx_len += len;
    }
}

static uint16_t virt_usb_vcp_recv(uint8_t *buf, uint16_t max_len)
{
    if (g_vhw.vcp_rx_len == 0) return 0;
    uint16_t n = (g_vhw.vcp_rx_len < max_len) ? g_vhw.vcp_rx_len : max_len;
    memcpy(buf, g_vhw.vcp_rx_buf, n);
    memmove(g_vhw.vcp_rx_buf, &g_vhw.vcp_rx_buf[n], g_vhw.vcp_rx_len - n);
    g_vhw.vcp_rx_len -= n;
    return n;
}

static bool virt_flash_load(void *blob, uint32_t size)
{
    if (size > sizeof(g_vhw.flash_mem)) return false;
    if (g_vhw.flash_file_path[0] != '\0') {
        FILE *fp = fopen(g_vhw.flash_file_path, "rb");
        if (fp) {
            size_t nr = fread(blob, 1, size, fp);
            fclose(fp);
            if (nr >= 8U && nr < size) memset((uint8_t *)blob + nr, 0xFF, size - nr); /* older, smaller image */
            if (nr >= 8U) {
                memcpy(g_vhw.flash_mem, blob, size);
                g_vhw.flash_initialized = true;
                return true;
            }
        }
    }
    if (g_vhw.flash_initialized) {
        memcpy(blob, g_vhw.flash_mem, size);
        return true;
    }
    return false;
}

/* Write <path>.tmp and rename it over <path>, so a failed save leaves the old file intact. */
static bool flash_file_write_atomic(const char *path, const void *blob, uint32_t size)
{
    char tmp[sizeof(g_vhw.flash_file_path) + 8];
    int n = snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    if (n <= 0 || (size_t)n >= sizeof(tmp)) return false;

    FILE *fp = fopen(tmp, "wb");
    if (!fp) return false;
    bool ok = (fwrite(blob, 1, size, fp) == size);
    if (fflush(fp) != 0) ok = false;
    if (fclose(fp) != 0) ok = false;
    if (!ok) {
        remove(tmp);
        return false;
    }
#ifdef _WIN32
    if (!MoveFileExA(tmp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        remove(tmp);
        return false;
    }
#else
    if (rename(tmp, path) != 0) {
        remove(tmp);
        return false;
    }
#endif
    return true;
}

static bool virt_flash_save(const void *blob, uint32_t size)
{
    bool ok;
    if (size > sizeof(g_vhw.flash_mem)) {
        ok = false;
    } else if (g_vhw.flash_file_path[0] != '\0') {
        ok = flash_file_write_atomic(g_vhw.flash_file_path, blob, size);
    } else {
        ok = true; /* RAM-only flash, used by the tests */
    }
    if (ok) {
        /* only mirror what was really saved, so a failed write isn't read back later */
        memcpy(g_vhw.flash_mem, blob, size);
        g_vhw.flash_initialized = true;
    }
    g_vhw.flash_last_save_ok = ok;
    g_vhw.flash_save_attempts++;
    return ok;
}

static const ltx_hal_t k_virtual_t8l_hal = { .target_name = "T8L-VIRTUAL",
                                             .init = virt_init,
                                             .millis = virt_millis,
                                             .micros = virt_micros,
                                             .system_reset = virt_system_reset,
                                             .gpio_read = virt_gpio_read,
                                             .gpio_write = virt_gpio_write,
                                             .adc_read_all = virt_adc_read_all,
                                             .buzzer_tone = virt_buzzer_tone,
                                             .buzzer_stop = virt_buzzer_stop,
                                             .int_rf_set_power = virt_int_rf_set_power,
                                             .int_rf_set_baud = virt_int_rf_set_baud,
                                             .int_rf_enter_bootloader = virt_int_rf_enter_bootloader,
                                             .int_rf_exit_bootloader = virt_int_rf_exit_bootloader,
                                             .int_rf_send = virt_int_rf_send,
                                             .int_rf_recv = virt_int_rf_recv,
                                             .usb_set_mode = virt_usb_set_mode,
                                             .usb_hid_send_report = virt_usb_hid_send_report,
                                             .usb_vcp_send = virt_usb_vcp_send,
                                             .usb_vcp_recv = virt_usb_vcp_recv,
                                             .flash_load = virt_flash_load,
                                             .flash_save = virt_flash_save };

const ltx_hal_t *ltx_target_virtual_t8l_get_hal(void)
{
    return &k_virtual_t8l_hal;
}

ltx_virtual_hw_t *ltx_virtual_get_hw(void)
{
    return &g_vhw;
}

void ltx_virt_set_flash_path(const char *path)
{
    size_t n = path ? strlen(path) : 0;
    if (path && n < sizeof(g_vhw.flash_file_path)) {
        memcpy(g_vhw.flash_file_path, path, n + 1);
    } else {
        g_vhw.flash_file_path[0] = '\0';
    }
}

bool ltx_virt_flash_last_save_ok(void)
{
    return g_vhw.flash_last_save_ok;
}

void ltx_virt_set_power_button(bool pressed)
{
    virt_set_pin_in(LTX_PIN_BTN_PWR, !pressed);
}

void ltx_virt_set_m_button(bool pressed)
{
    virt_set_pin_in(LTX_PIN_BTN_M, !pressed);
}

void ltx_virt_set_charger_plugged(bool plugged)
{
    virt_set_pin_in(LTX_PIN_CHG_DET, plugged);
}

void ltx_virt_set_stick_adc(uint8_t axis_0_to_3, uint16_t adc_val)
{
    if (axis_0_to_3 < 4) {
        g_vhw.adc_raw[axis_0_to_3] = adc_val;
    }
}

/* {min, centre, max} per axis, taken from the factory v1.6 default calibration */
static const uint16_t k_axis_range[4][3] = {
    { 528, 2080, 3620 },
    { 400, 2112, 3781 },
    { 453, 2143, 3741 },
    { 538, 2115, 3670 },
};

uint16_t ltx_virt_axis_center(uint8_t axis_0_to_3)
{
    return (axis_0_to_3 < 4) ? k_axis_range[axis_0_to_3][1] : 2048;
}

uint16_t ltx_virt_axis_adc(uint8_t axis_0_to_3, int32_t pos)
{
    if (axis_0_to_3 >= 4) return 2048;
    const uint16_t *r = k_axis_range[axis_0_to_3];
    if (pos > 1000) pos = 1000;
    if (pos < -1000) pos = -1000;
    int32_t span = (pos >= 0) ? (int32_t)r[2] - r[1] : (int32_t)r[1] - r[0];
    return (uint16_t)((int32_t)r[1] + (pos * span) / 1000);
}

int32_t ltx_virt_axis_pos(uint8_t axis_0_to_3, uint16_t adc_val)
{
    if (axis_0_to_3 >= 4) return 0;
    const uint16_t *r = k_axis_range[axis_0_to_3];
    int32_t d = (int32_t)adc_val - r[1];
    int32_t span = (d >= 0) ? (int32_t)r[2] - r[1] : (int32_t)r[1] - r[0];
    return (span > 0) ? (d * 1000) / span : 0;
}

void ltx_virt_set_pot_adc(uint16_t adc_val)
{
    g_vhw.adc_raw[LTX_ADC_AUX_POT] = adc_val;
}

void ltx_virt_set_battery_percent(uint8_t pct)
{
    if (pct > 100) pct = 100;
    g_vhw.adc_raw[LTX_ADC_VBAT] = (uint16_t)(1120U + ((uint32_t)pct * 512U + 99U) / 100U);
}

void ltx_virt_set_switch_pos(uint8_t sw_idx_0_to_4, uint8_t pos)
{
    switch (sw_idx_0_to_4) {
    case 0: virt_set_pin_in(LTX_PIN_SW_SA, pos == 0); break;
    case 1:
        virt_set_pin_in(LTX_PIN_SW_SB_A, pos != 0);
        virt_set_pin_in(LTX_PIN_SW_SB_B, pos != 2);
        break;
    case 2:
        virt_set_pin_in(LTX_PIN_SW_SC_A, pos != 0);
        virt_set_pin_in(LTX_PIN_SW_SC_B, pos != 2);
        break;
    case 3:  virt_set_pin_in(LTX_PIN_SW_SD, pos == 0); break;
    case 4:  virt_set_pin_in(LTX_PIN_SW_SE, pos == 0); break;
    default: break;
    }
}

void ltx_virt_set_trim_key(uint8_t ladder_0_or_1, uint8_t key_0_to_5)
{
    static const uint16_t k_ladder_adc[6] = { 4095, 0x0C80, 0x0A80, 0x07A0, 0x0520, 0x0010 };
    uint16_t adc = (key_0_to_5 < 6) ? k_ladder_adc[key_0_to_5] : 4095;
    if (ladder_0_or_1 == 0) {
        g_vhw.adc_raw[LTX_ADC_LADDER_A] = adc;
    } else {
        g_vhw.adc_raw[LTX_ADC_LADDER_B] = adc;
    }
}

void ltx_virt_set_elrs_link(bool connected, uint8_t rssi_abs, uint8_t lq, int8_t snr)
{
    g_vhw.sim_rx_connected = connected;
    g_vhw.sim_rx_rssi_abs = rssi_abs;
    g_vhw.sim_rx_lq = lq;
    g_vhw.sim_rx_snr = snr;
}

static void virt_reinit_core_keep_inputs(ltx_core_t *core)
{
    /* A reset only restarts the MCU: keep the physical inputs (pins, ADCs, link sim) and
     * re-run the core from flash like main() would. */
    uint16_t gpio_in[4];
    uint16_t adc_raw[LTX_ADC_COUNT];
    bool rx_conn = g_vhw.sim_rx_connected;
    uint8_t rx_rssi = g_vhw.sim_rx_rssi_abs;
    uint8_t rx_lq = g_vhw.sim_rx_lq;
    int8_t rx_snr = g_vhw.sim_rx_snr;
    const ltx_hal_t *hal = core->hal ? core->hal : &k_virtual_t8l_hal;
    memcpy(gpio_in, g_vhw.gpio_in, sizeof(gpio_in));
    memcpy(adc_raw, g_vhw.adc_raw, sizeof(adc_raw));

    g_vhw.vcp_rx_len = 0;
    g_vhw.vcp_tx_len = 0;
    ltx_core_init(core, hal);

    memcpy(g_vhw.gpio_in, gpio_in, sizeof(gpio_in));
    memcpy(g_vhw.adc_raw, adc_raw, sizeof(adc_raw));
    g_vhw.sim_rx_connected = rx_conn;
    g_vhw.sim_rx_rssi_abs = rx_rssi;
    g_vhw.sim_rx_lq = rx_lq;
    g_vhw.sim_rx_snr = rx_snr;
    g_vhw.resets_emulated++;
}

bool ltx_virt_service_reset(ltx_core_t *core)
{
    if (!g_vhw.reset_pending || core == NULL) return false;
    bool to_dfu = g_vhw.reset_pending_dfu;
    g_vhw.reset_pending = false;
    g_vhw.reset_pending_dfu = false;

    if (to_dfu) {
        /* the factory bootloader runs now: outputs back to reset state, core halted */
        for (int p = 0; p < 4; p++) g_vhw.gpio_out[p] = 0x0000U;
        g_vhw.int_rf_powered = false;
        g_vhw.int_rf_in_bootloader = false;
        g_vhw.buzzer_on = false;
        g_vhw.buzzer_freq_hz = 0;
        g_vhw.vcp_rx_len = 0;
        g_vhw.vcp_tx_len = 0;
        sim_crsf_queue_clear();
        g_vhw.in_dfu_bootloader = true;
    } else {
        g_vhw.in_dfu_bootloader = false;
        virt_reinit_core_keep_inputs(core);
    }
    return true;
}

void ltx_virt_exit_dfu(ltx_core_t *core)
{
    if (!g_vhw.in_dfu_bootloader || core == NULL) return;
    g_vhw.in_dfu_bootloader = false;
    g_vhw.dfu_entered = false;
    virt_reinit_core_keep_inputs(core); /* ltx_core_init() consumes the 0x5A marker */
}

uint16_t ltx_virt_vcp_exchange(ltx_core_t *core, const uint8_t *in, uint16_t len, uint8_t *out, uint16_t max_out)
{
    uint16_t off = 0;
    /* 256 bytes are read per tick, so 64 ticks cover a full 8 KB request; the cap stops a radio that quit reading */
    for (int guard = 0; guard < 64 && (off < len || g_vhw.vcp_rx_len > 0); guard++) {
        uint16_t room = (uint16_t)(sizeof(g_vhw.vcp_rx_buf) - g_vhw.vcp_rx_len);
        uint16_t n = (uint16_t)(len - off) < room ? (uint16_t)(len - off) : room;
        memcpy(&g_vhw.vcp_rx_buf[g_vhw.vcp_rx_len], &in[off], n);
        g_vhw.vcp_rx_len += n;
        off += n;
        ltx_core_tick(core, 0);
    }
    uint16_t n = g_vhw.vcp_tx_len < max_out ? g_vhw.vcp_tx_len : max_out;
    memcpy(out, g_vhw.vcp_tx_buf, n);
    memmove(g_vhw.vcp_tx_buf, &g_vhw.vcp_tx_buf[n], g_vhw.vcp_tx_len - n);
    g_vhw.vcp_tx_len -= n;
    return n;
}

void ltx_virt_advance_us(uint32_t us)
{
    uint32_t t = g_vhw.sim_time_us + us;
    g_vhw.sim_time_ms += t / 1000U;
    g_vhw.sim_time_us = (uint16_t)(t % 1000U);
}

void ltx_virt_step_ms(ltx_core_t *core, uint32_t total_ms, uint16_t step_ms)
{
    if (step_ms == 0) step_ms = 10;
    uint32_t elapsed = 0;
    while (elapsed < total_ms) {
        uint16_t dt = (total_ms - elapsed >= step_ms) ? step_ms : (uint16_t)(total_ms - elapsed);
        elapsed += dt;
        for (uint16_t i = 0; i < dt; i++) {
            ltx_virt_advance_us(1000U);
            /* the tick below covers the last sub-step; a pending reset means the MCU is gone */
            if (i + 1U < dt && !g_vhw.in_dfu_bootloader && !g_vhw.reset_pending) {
                ltx_core_rc_service(core);
            }
        }
        ltx_virt_service_reset(core);
        if (g_vhw.in_dfu_bootloader) continue;
        ltx_core_tick(core, dt);
    }
    ltx_virt_service_reset(core);
}
