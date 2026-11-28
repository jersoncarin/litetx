/*
 * This file is part of LiteTX.
 *
 * Copyright (c) 2026 Jerson Carin
 *
 * LiteTX is licensed under the GNU General Public License v2.0 (GPL-2.0).
 * See the LICENSE file in the project root for details.
 */

#include "../include/ltx_internal.h"

/* Trim beep pitch: 2700 Hz at -300, 4000 Hz at 0, 5300 Hz at +300. */
uint16_t ltx_trim_beep_freq(int16_t trim)
{
    int32_t t = ltx_clamp_i32(trim, -300, 300);
    return (uint16_t)(LTX_TRIM_BEEP_CENTER_HZ + t * LTX_TRIM_BEEP_SPAN_HZ / 300);
}

static void trim_step(ltx_core_t *core, ltx_model_t *m, uint8_t func, int delta)
{
    int16_t prev = m->trims[func];
    int16_t next = (int16_t)ltx_clamp_i32((int32_t)ltx_clamp_i32(prev, -300, 300) + delta, -300, 300);
    if ((prev < 0 && next >= 0) || (prev > 0 && next <= 0)) {
        next = 0; /* stop at centre when crossing it */
        ltx_beep_set_reason(core, LTX_BEEP_SRC_TRIM);
        ltx_core_beep(core, LTX_TRIM_BEEP_CENTER_HZ, LTX_TRIM_BEEP_MS);
    } else if (core->store.global.buzzer.key_beep) {
        ltx_beep_set_reason(core, LTX_BEEP_SRC_TRIM);
        ltx_core_beep(core, ltx_trim_beep_freq(next), LTX_TRIM_BEEP_MS);
    }
    if (next != prev) {
        m->trims[func] = next;
        core->ram_state_dirty = true;
    }
}

/* Keys belong to a physical stick; which function they trim depends on the stick mode */
static void trim_ladder(ltx_core_t *core, ltx_model_t *m, uint8_t key, bool ladder_a)
{
    uint8_t mi = ltx_stick_mode_idx(m);
    uint8_t phys_ud = ladder_a ? 2U : 1U; /* LV : RV */
    uint8_t phys_lr = ladder_a ? 3U : 0U; /* LH : RH */
    uint8_t f_ud = ltx_trim_func_for_phys(mi, phys_ud);
    uint8_t f_lr = ltx_trim_func_for_phys(mi, phys_lr);
    if (key == 4) {
        if (m->trims[f_ud] != 0 || m->trims[f_lr] != 0) core->ram_state_dirty = true;
        m->trims[f_ud] = 0;
        m->trims[f_lr] = 0;
        ltx_beep_set_reason(core, LTX_BEEP_SRC_TRIM);
        ltx_beep_normal(core, LTX_BEEP_MS);
        return;
    }
    if (ladder_a) {
        if (key == 1)
            trim_step(core, m, f_ud, +4);
        else if (key == 5)
            trim_step(core, m, f_ud, -4);
        else if (key == 2)
            trim_step(core, m, f_lr, +4);
        else if (key == 3)
            trim_step(core, m, f_lr, -4);
    } else {
        if (key == 2)
            trim_step(core, m, f_lr, +4);
        else if (key == 3)
            trim_step(core, m, f_lr, -4);
        else if (key == 1)
            trim_step(core, m, f_ud, +4);
        else if (key == 5)
            trim_step(core, m, f_ud, -4);
    }
}

void ltx_scan_trims(ltx_core_t *core, ltx_model_t *m, uint32_t now_ms, bool allow_trims)
{
    core->trim_key_a = ltx_decode_trim_ladder(core->adc_filtered[LTX_ADC_LADDER_A]);
    core->trim_key_b = ltx_decode_trim_ladder(core->adc_filtered[LTX_ADC_LADDER_B]);
    if (allow_trims && (core->trim_key_a != 0 || core->trim_key_b != 0) && (now_ms - core->last_trim_step_ms >= 200U)) {
        core->last_trim_step_ms = now_ms;
        if (core->trim_key_a != 0) trim_ladder(core, m, core->trim_key_a, true);
        if (core->trim_key_b != 0) trim_ladder(core, m, core->trim_key_b, false);
    }

    /* Trim LEDs: PD15 = left-stick (ladder A) trims, PD14 = right-stick (ladder B) */
    uint8_t mi = ltx_stick_mode_idx(m);
    core->leds[4] =
        (m->trims[ltx_trim_func_for_phys(mi, 2)] != 0 || m->trims[ltx_trim_func_for_phys(mi, 3)] != 0) ? 1 : 0;
    core->leds[5] =
        (m->trims[ltx_trim_func_for_phys(mi, 0)] != 0 || m->trims[ltx_trim_func_for_phys(mi, 1)] != 0) ? 1 : 0;
}

/* Resistor-ladder ADC windows: 0 = idle, 1..5 = key. */
uint8_t ltx_decode_trim_ladder(uint16_t adc)
{
    if (adc >= 0x0F50U) return 0;
    if (adc >= 0x0C30U && adc <= 0x0D00U) return 1;
    if (adc >= 0x0A00U && adc <= 0x0B00U) return 2;
    if (adc >= 0x0730U && adc <= 0x0830U) return 3;
    if (adc >= 0x04D0U && adc <= 0x0580U) return 4; /* both keys: reset */
    if (adc <= 0x0060U) return 5;
    return 0;
}
