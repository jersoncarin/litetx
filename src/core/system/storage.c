/*
 * This file is part of LiteTX.
 *
 * Copyright (c) 2026 Jerson Carin
 *
 * LiteTX is licensed under the GNU General Public License v2.0 (GPL-2.0).
 * See the LICENSE file in the project root for details.
 */

#include "../include/ltx_internal.h"

/* v4..v6 had no saved_gps (12 B) at the end of ltx_global_t; v4 also had 4 curves per model */
#define V6_GLOBAL_GROWTH sizeof(ltx_saved_gps_t)
#define V6_MODELS_OFF    (offsetof(ltx_storage_t, models) - V6_GLOBAL_GROWTH)
#define V6_CRC_OFFSET    (V6_MODELS_OFF + LTX_MAX_MODELS * sizeof(ltx_model_t))
#define V4_CURVES        4U
#define V4_CURVES_END    (offsetof(ltx_model_t, curves) + V4_CURVES * LTX_CURVE_POINTS)
#define V4_GROWTH        ((LTX_MAX_CURVES - V4_CURVES) * LTX_CURVE_POINTS)
#define V4_MODEL_SIZE    (sizeof(ltx_model_t) - V4_GROWTH)
#define V4_CRC_OFFSET    (V6_MODELS_OFF + LTX_MAX_MODELS * V4_MODEL_SIZE) /* packed, no padding */

static uint32_t storage_crc(const ltx_storage_t *s)
{
    return ltx_crc32_ieee((const uint8_t *)s, (uint32_t)offsetof(ltx_storage_t, crc32));
}

void ltx_storage_seal(ltx_storage_t *s)
{
    s->magic = LTX_STORAGE_MAGIC;
    s->version = LTX_STORAGE_VERSION;
    s->crc32 = storage_crc(s);
}

bool ltx_storage_validate(const ltx_storage_t *s)
{
    if (s->magic != LTX_STORAGE_MAGIC || s->version != LTX_STORAGE_VERSION) {
        return false; /* v1 (CRC8) images and foreign data fall back to defaults */
    }
    return storage_crc(s) == s->crc32;
}

/* Toggle-switch latches live in RAM; copy them into the model before sealing */
static void store_capture_switches(ltx_core_t *core)
{
    if (core->store.global.active_model_idx >= LTX_MAX_MODELS) return;
    ltx_model_t *m = &core->store.models[core->store.global.active_model_idx];
    for (int i = 0; i < LTX_NUM_SWITCHES; i++) {
        if (ltx_sw_cfg_is_toggle(ltx_effective_sw_cfg(i, m->switch_cfg[i]))) {
            m->saved_sw_state[i] = core->sw_state[i];
        }
    }
}

bool ltx_core_save_to_flash(ltx_core_t *core)
{
    store_capture_switches(core);
    ltx_storage_seal(&core->store);
    bool ok = core->hal->flash_save(&core->store, sizeof(core->store));
    if (ok) {
        core->ram_state_dirty = false;
        core->flash_write_count++;
        core->flash_crc = core->store.crc32;
    }
    return ok;
}

/* Clean power-off / reboot: write only if the image differs from what flash holds */
bool ltx_save_if_changed(ltx_core_t *core)
{
    store_capture_switches(core);
    ltx_storage_seal(&core->store);
    if (core->store.crc32 == core->flash_crc) {
        core->ram_state_dirty = false;
        return true;
    }
    return ltx_core_save_to_flash(core);
}

/* Grows a valid v4 image in place to the v7 layout. New curves get the default line. */
static bool storage_grow_v4(ltx_storage_t *s)
{
    uint8_t *b = (uint8_t *)s;
    uint32_t crc;
    memcpy(&crc, b + V4_CRC_OFFSET, sizeof(crc));
    if (ltx_crc32_ieee(b, (uint32_t)V4_CRC_OFFSET) != crc) return false;

    /* last model first, so no model is overwritten before it has moved */
    uint8_t *src_base = b + V6_MODELS_OFF;
    uint8_t *dst_base = b + offsetof(ltx_storage_t, models);
    for (int i = LTX_MAX_MODELS - 1; i >= 0; i--) {
        uint8_t *src = src_base + (size_t)i * V4_MODEL_SIZE;
        uint8_t *dst = dst_base + (size_t)i * sizeof(ltx_model_t);
        memmove(dst + V4_CURVES_END + V4_GROWTH, src + V4_CURVES_END, V4_MODEL_SIZE - V4_CURVES_END);
        memmove(dst, src, V4_CURVES_END);
        for (unsigned c = V4_CURVES; c < LTX_MAX_CURVES; c++) ltx_curve_defaults(s->models[i].curves[c]);
    }
    memset(&s->global.saved_gps, 0, sizeof(s->global.saved_gps));
    return true;
}

/* Upgrades a valid v4 / v5 / v6 image in place to v7. */
static bool storage_upgrade(ltx_storage_t *s)
{
    if (s->magic != LTX_STORAGE_MAGIC) return false;
    uint8_t ver = s->version;
    if (ver == 4U) {
        if (!storage_grow_v4(s)) return false;
    } else if (ver == 5U || ver == 6U) {
        uint8_t *b = (uint8_t *)s;
        uint32_t crc;
        memcpy(&crc, b + V6_CRC_OFFSET, sizeof(crc));
        if (ltx_crc32_ieee(b, (uint32_t)V6_CRC_OFFSET) != crc) return false;
        memmove(b + offsetof(ltx_storage_t, models), b + V6_MODELS_OFF, LTX_MAX_MODELS * sizeof(ltx_model_t));
        memset(&s->global.saved_gps, 0, sizeof(s->global.saved_gps));
    } else {
        return false;
    }
    if (ver == 4U || ver == 5U) {
        for (int i = 0; i < LTX_MAX_MODELS; i++) {
            s->models[i].crsf_model_id = 0;
            memset(s->models[i].rf_reserved, 0, sizeof(s->models[i].rf_reserved));
        }
    }
    ltx_storage_seal(s);
    return true;
}

void ltx_storage_load(ltx_core_t *core)
{
    const ltx_hal_t *hal = core->hal;
    bool loaded = hal->flash_load(&core->store, sizeof(core->store));
    if (loaded && ltx_storage_validate(&core->store)) {
        core->flash_crc = core->store.crc32;
    } else if (loaded && storage_upgrade(&core->store)) {
        core->flash_crc = hal->flash_save(&core->store, sizeof(core->store)) ? core->store.crc32 : ~core->store.crc32;
    } else {
        ltx_storage_init_defaults(&core->store);
        core->flash_crc = hal->flash_save(&core->store, sizeof(core->store)) ? core->store.crc32 : ~core->store.crc32;
    }

    /* Consume the DFU marker when the bootloader returned to the app */
    if (core->store.global.dfu_boot_flag == LTX_DFU_FLAG_ENTER) {
        core->store.global.dfu_boot_flag = LTX_DFU_FLAG_NORMAL;
        ltx_storage_seal(&core->store);
        if (hal->flash_save(&core->store, sizeof(core->store))) core->flash_crc = core->store.crc32;
    }

    /* A CRC-valid image can still hold out-of-range fields. The fix stays in RAM until the
     * next clean power-off */
    if (ltx_storage_sanitize_all(&core->store)) {
        ltx_storage_seal(&core->store);
    }
}

bool ltx_core_select_model(ltx_core_t *core, uint8_t model_idx)
{
    if (model_idx >= LTX_MAX_MODELS) return false;
    uint8_t prev_idx = core->store.global.active_model_idx;
    uint8_t prev_mid = (prev_idx < LTX_MAX_MODELS) ? core->store.models[prev_idx].crsf_model_id : 0;
    core->store.global.active_model_idx = model_idx;
    core->ram_state_dirty = true;

    ltx_model_t *m = &core->store.models[model_idx];
    for (int i = 0; i < LTX_NUM_SWITCHES; i++) {
        core->sw_state[i] = m->saved_sw_state[i];
    }
    core->sw_prime = true; /* level switches re-read, toggles need a fresh press */
    memset(core->mix_slow_state, 0, sizeof(core->mix_slow_state));
    memset(core->mix_slow_q, 0, sizeof(core->mix_slow_q));
    memset(core->mix_prev_val, 0, sizeof(core->mix_prev_val));
    memset(core->ch_mix_prev, 0, sizeof(core->ch_mix_prev));
    memset(core->ls_state, 0, sizeof(core->ls_state));
    memset(core->ls_sticky_prev_set, 0, sizeof(core->ls_sticky_prev_set));
    memset(core->ls_sticky_prev_rst, 0, sizeof(core->ls_sticky_prev_rst));
    memset(core->sf_prev_active, 0, sizeof(core->sf_prev_active));

    if (ltx_rf_state(core->power_state)) {
        ltx_restore_rf(core, m->crsf_model_id != prev_mid);
        ltx_startup_warnings_arm(core);
        ltx_beep_set_reason(core, LTX_BEEP_SRC_SYSTEM);
        ltx_beep_normal(core, LTX_BEEP_MS);
    }
    return true;
}

/* CRC8 DVB-S2 (poly 0xD5): CRSF frames and MSPv2 */
uint8_t ltx_crc8_d5(const uint8_t *data, uint32_t len)
{
    uint8_t crc = 0;
    for (uint32_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (uint8_t b = 0; b < 8; b++) {
            crc = (crc & 0x80U) ? (uint8_t)((crc << 1) ^ 0xD5U) : (uint8_t)(crc << 1);
        }
    }
    return crc;
}

/* CRC8 poly 0xBA: inner CRC of CRSF command frames (0x32) */
uint8_t ltx_crc8_ba(const uint8_t *data, uint32_t len)
{
    uint8_t crc = 0;
    for (uint32_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (uint8_t b = 0; b < 8; b++) {
            crc = (crc & 0x80U) ? (uint8_t)((crc << 1) ^ 0xBAU) : (uint8_t)(crc << 1);
        }
    }
    return crc;
}

/* CRC-32 IEEE (reflected), flash image trailer */
uint32_t ltx_crc32_ieee(const uint8_t *data, uint32_t len)
{
    uint32_t crc = 0xFFFFFFFFUL;
    for (uint32_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (uint8_t b = 0; b < 8; b++) {
            crc = (crc >> 1) ^ (0xEDB88320UL & (0UL - (crc & 1UL)));
        }
    }
    return ~crc;
}
