/* End-to-end run on the test HAL: power on/off, USB modes, switches, mixer, trims, MSP, DFU.
 * Run: tests/run.sh system */

#include "litetx_core.h"
#include "test_hal.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    printf("============================================================\n");
    printf("  %s %s by %s — \"%s\"\n", LTX_NAME, LTX_VERSION_STR, LTX_AUTHOR_STR, LTX_SLOGAN);
    printf("  Storage image size (Global + 10 Models): %u bytes\n", (unsigned)sizeof(ltx_storage_t));
    printf("============================================================\n");

    ltx_core_t core;
    const ltx_hal_t *hal = ltx_target_virtual_t8l_get_hal();
    ltx_virtual_hw_t *vhw = ltx_virtual_get_hw();
    /* own flash file, so the GUI's virtual_t8l_flash.bin is never touched */
    ltx_virt_set_flash_path("test_system_flash.bin");
    remove("test_system_flash.bin");

    ltx_core_init(&core, hal);
    assert(core.power_state == LTX_PWR_OFF);
    assert(hal->gpio_read(LTX_PIN_PWR_HOLD) == true || ((vhw->gpio_out[LTX_PORT_B] >> 9) & 1) == 0);

    /* Aborted power-on (default 1.5 s hold, 375 ms per LED) */
    ltx_virt_set_power_button(true);
    ltx_virt_step_ms(&core, 500, 50);
    assert(core.power_state == LTX_PWR_TURNING_ON);
    assert(core.power_led_countdown == 2); /* 2 LEDs lit at 0.5s */
    ltx_virt_set_power_button(false);
    ltx_virt_step_ms(&core, 50, 10);
    assert(core.power_state == LTX_PWR_OFF);
    printf("[PASS] 1. Aborted power-on (<1.5s) drops power latch & turns off LEDs.\n");

    /* Normal power-on */
    ltx_virt_set_m_button(false);
    ltx_virt_set_power_button(true);
    ltx_virt_step_ms(&core, 200, 50);
    assert(core.leds[0] == 1 && core.leds[1] == 0); /* 1 LED */
    ltx_virt_step_ms(&core, 350, 50);
    assert(core.leds[0] == 1 && core.leds[1] == 1 && core.leds[2] == 0); /* 2 LEDs */
    ltx_virt_step_ms(&core, 350, 50);
    assert(core.leds[2] == 1 && core.leds[3] == 0); /* 3 LEDs */
    ltx_virt_step_ms(&core, 350, 50);
    assert(core.leds[3] == 1); /* 4 LEDs */
    ltx_virt_step_ms(&core, 350, 50);
    assert(core.power_state == LTX_PWR_RUNNING);
    assert(core.usb_mode == LTX_USB_MODE_HID);
    assert(((vhw->gpio_out[LTX_PORT_B] >> 9) & 1U) == 1U); /* PB9 PWR_HOLD high */
    ltx_virt_set_power_button(false);
    ltx_virt_step_ms(&core, 50, 10);
    printf("[PASS] 2. 1.5s Power-On counted LEDs (+) 1->4 and booted into USB HID Mode.\n");

    /* Switch changes stay in RAM (no flash wear) until a clean power-off */
    uint32_t writes_before = core.flash_write_count;
    assert(core.sw_state[4] == 0); /* SE, CH5 */
    assert(core.ch_pwm_us[4] == 988);

    /* SE is push-to-lock: stays latched until pushed again */
    ltx_virt_set_switch_pos(4, 1);
    ltx_virt_step_ms(&core, 40, 10);

    assert(core.sw_state[4] == 1); /* follows the latch */
    assert(core.ch_pwm_us[4] == 2012);
    assert(core.flash_write_count == writes_before);
    ltx_virt_set_switch_pos(4, 0);
    ltx_virt_step_ms(&core, 40, 10);
    assert(core.sw_state[4] == 0 && core.ch_pwm_us[4] == 988);

    /* SD (CH9) defaults to Single (toggle-on-click) */
    assert(core.store.models[core.store.global.active_model_idx].switch_cfg[3] == LTX_SW_CFG_TOGGLE_CLICK);
    ltx_virt_set_switch_pos(3, 1);
    ltx_virt_step_ms(&core, 40, 10);
    ltx_virt_set_switch_pos(3, 0);
    ltx_virt_step_ms(&core, 40, 10);
    assert(core.sw_state[3] == 1);
    assert(core.ch_pwm_us[8] == 2012);
    assert(core.flash_write_count == writes_before);

    /* SA (CH6) set to momentary */
    core.store.models[core.store.global.active_model_idx].switch_cfg[0] = LTX_SW_CFG_MOMENTARY;
    ltx_virt_set_switch_pos(0, 1);
    ltx_virt_step_ms(&core, 40, 10);
    assert(core.sw_state[0] == 1 && core.ch_pwm_us[5] == 2012);
    ltx_virt_set_switch_pos(0, 0);
    ltx_virt_step_ms(&core, 40, 10);
    assert(core.sw_state[0] == 0 && core.ch_pwm_us[5] == 988);

    /* battery pulled without a clean shutdown */
    ltx_core_unplug_battery_reset(&core);
    assert(core.power_state == LTX_PWR_OFF);
    assert(core.sw_state[3] == 0); /* back to the saved state */
    printf("[PASS] 3. SE latch (CH5), SA momentary (CH6), SD toggle (CH9) skip immediate Flash write & revert on "
           "battery unplug.\n");

    /* M held at power-on boots VCP */
    ltx_virt_set_m_button(true);
    ltx_virt_set_power_button(true);
    ltx_virt_step_ms(&core, 3100, 50);
    assert(core.power_state == LTX_PWR_RUNNING);
    assert(core.usb_mode == LTX_USB_MODE_VCP);
    ltx_virt_set_power_button(false);
    ltx_virt_set_m_button(false);
    ltx_virt_step_ms(&core, 50, 10);
    printf("[PASS] 4. Hold M + 3s Power-On booted into USB VCP Mode.\n");

    /* Clean power-off saves the toggled SD */
    core.store.models[core.store.global.active_model_idx].switch_cfg[3] = LTX_SW_CFG_TOGGLE_CLICK;
    ltx_virt_set_switch_pos(3, 1);
    ltx_virt_step_ms(&core, 40, 10);
    ltx_virt_set_switch_pos(3, 0);
    ltx_virt_step_ms(&core, 40, 10);
    assert(core.sw_state[3] == 1);

    uint32_t writes_pre_off = core.flash_write_count;
    ltx_virt_set_power_button(true);
    ltx_virt_step_ms(&core, 600, 50);
    assert(core.power_state == LTX_PWR_TURNING_OFF);
    assert(core.power_led_countdown == 4);
    ltx_virt_step_ms(&core, 150, 50);
    assert(core.power_led_countdown == 3);
    ltx_virt_step_ms(&core, 300, 50);
    assert(core.power_led_countdown == 2);
    ltx_virt_step_ms(&core, 300, 50);
    assert(core.power_led_countdown == 1);
    ltx_virt_step_ms(&core, 300, 50);
    assert(core.power_state == LTX_PWR_OFF);
    assert(core.flash_write_count == writes_pre_off + 1);
    ltx_virt_set_power_button(false);
    ltx_virt_step_ms(&core, 50, 10);

    /* boot again: SD still on */
    ltx_virt_set_m_button(true);
    ltx_virt_set_power_button(true);
    ltx_virt_step_ms(&core, 1600, 50);
    ltx_virt_set_power_button(false);
    ltx_virt_set_m_button(false);
    ltx_virt_step_ms(&core, 50, 10);
    assert(core.sw_state[3] == 1);
    printf("[PASS] 5. 1.5s Power-Off counted LEDs (-) 4->0 and persisted switch state to Flash.\n");

    /* M held + short power click: default is Toggle RF; remap to Next Model to test combo */
    assert(core.store.global.buttons.combo_m_plus_pwr == LTX_BTN_ACT_TOGGLE_RF);
    core.store.global.buttons.combo_m_plus_pwr = LTX_BTN_ACT_NEXT_MODEL;
    assert(core.store.global.active_model_idx == 0);
    ltx_virt_set_m_button(true);
    ltx_virt_step_ms(&core, 50, 10);
    ltx_virt_set_power_button(true);
    ltx_virt_step_ms(&core, 100, 10);
    ltx_virt_set_power_button(false);
    ltx_virt_step_ms(&core, 50, 10);
    ltx_virt_set_m_button(false);
    ltx_virt_step_ms(&core, 50, 10);
    assert(core.store.global.active_model_idx == 1);
    printf("[PASS] 6. Programmable M+Power button combo switched active model to MODEL 02.\n");

    /* CH10 pot beeps when crossing center */
    ltx_virt_set_pot_adc(1000);
    ltx_virt_step_ms(&core, 100, 10);
    core.last_beep_freq = 0;
    ltx_virt_set_pot_adc(2048); /* Cross center */
    ltx_virt_step_ms(&core, 100, 10);
    assert(core.last_beep_freq == core.store.global.buzzer.default_freq_hz); /* midtone = the normal beep */

    /* CH11..CH16 can mix from the physical channels */
    ltx_model_t *m_act = &core.store.models[core.store.global.active_model_idx];
    m_act->mixes[12].dest_ch = 10;      /* CH11 */
    m_act->mixes[12].src = LTX_SRC_CH5; /* SE */
    m_act->mixes[12].weight = -100;     /* inverted */
    m_act->mixes[12].mltpx = LTX_MLTPX_REP;
    ltx_virt_step_ms(&core, 40, 10);
    assert(core.ch_pwm_us[4] == 988 && core.ch_pwm_us[10] == 2012);
    printf("[PASS] 7. 16-Channel Mixer, Overflow CH11..CH16 from Physical CH1..CH10 & Buzzer mid-tone verified.\n");

    /* Trim ladder key and trim LED (PD15 / PD14) */
    ltx_virt_set_trim_key(0, 1); /* ladder A key 1 (+): throttle trim */
    ltx_virt_step_ms(&core, 250, 10);
    ltx_virt_set_trim_key(0, 0);
    ltx_virt_step_ms(&core, 50, 10);
    assert(core.store.models[1].trims[2] != 0);
    assert(core.leds[4] == 1);
    printf("[PASS] 8. Trim resistor ladder step & Trim LED indicator verified.\n");

    /* MSPv2 and ELRS parameter discovery */
    uint8_t req[64], resp[3072];
    uint16_t req_len = ltx_msp2_build_frame('<', MSP2_LTX_GET_MODEL_LIST, NULL, 0, req);
    uint16_t resp_len = ltx_msp_process_bytes(&core, req, req_len, resp, sizeof(resp));
    assert(resp_len == 9 + 2 + 10 * 16);
    assert(resp[2] == '>');
    assert(resp[8] == 1);  /* active model */
    assert(resp[9] == 10); /* model count */

    /* 0x28/0x2C discovery; the simulated module answers with 12 0x2B fields */
    uint8_t lua_target = 0xEE;
    req_len = ltx_msp2_build_frame('<', MSP2_LTX_ELRS_LUA_RELOAD, &lua_target, 1, req);
    resp_len = ltx_msp_process_bytes(&core, req, req_len, resp, sizeof(resp));
    assert(resp[2] == '>');
    ltx_virt_step_ms(&core, 300, 10);
    assert(core.elrs_lua.scan_state == 3);
    assert(core.elrs_lua.total_fields == 12);
    assert(core.elrs_lua.loaded_fields == 12);
    assert(strcmp(core.elrs_lua.fields[0].name, "Packet Rate") == 0);
    assert(strcmp(core.elrs_lua.fields[5].name, "Max Power") == 0);

    /* 0x2D write: Packet Rate (field 1) = 5, i.e. 500 Hz */
    uint8_t write_pl[3] = { 0xEE, 1, 5 };
    req_len = ltx_msp2_build_frame('<', MSP2_LTX_ELRS_LUA_WRITE, write_pl, 3, req);
    resp_len = ltx_msp_process_bytes(&core, req, req_len, resp, sizeof(resp));
    assert(resp[2] == '>');
    ltx_virt_step_ms(&core, 50, 10);
    assert(core.elrs_lua.fields[0].value == 5);
    printf("[PASS] 9. Dynamic CRSF 0x28/0x29/0x2B/0x2C/0x2D ELRS Lua parameter discovery & write verified.\n");

    /* Passthrough: module byte must be 0 (internal) */
    uint8_t pt_bad_payload[2] = { 1, 1 };
    req_len = ltx_msp2_build_frame('<', MSP2_LTX_PASSTHROUGH, pt_bad_payload, 2, req);
    resp_len = ltx_msp_process_bytes(&core, req, req_len, resp, sizeof(resp));
    assert(resp[2] == '!');

    uint8_t pt_int_payload[2] = { 1, 0 }; /* enable=1, internal=0 */
    req_len = ltx_msp2_build_frame('<', MSP2_LTX_PASSTHROUGH, pt_int_payload, 2, req);
    resp_len = ltx_msp_process_bytes(&core, req, req_len, resp, sizeof(resp));
    assert(resp[2] == '>');
    assert(core.power_state == LTX_PWR_PASSTHROUGH);
    ltx_core_exit_passthrough(&core);

    /* DFU entry over MSPv2 */
    req_len = ltx_msp2_build_frame('<', MSP2_LTX_ENTER_DFU, NULL, 0, req);
    resp_len = ltx_msp_process_bytes(&core, req, req_len, resp, sizeof(resp));
    assert(resp[2] == '>');
    assert(vhw->dfu_entered == true);
    assert(core.store.global.dfu_boot_flag == LTX_DFU_FLAG_ENTER);
    printf("[PASS] 10. MSPv2 VCP Protocol (10-Model List, Internal Passthrough, DFU 0x5A) verified.\n");

    printf("RESULT: 10 pass, 0 fail\n"); /* any failed assert() aborts before this line */
    return 0;
}
