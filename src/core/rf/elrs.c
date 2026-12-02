/*
 * This file is part of LiteTX.
 *
 * Copyright (c) 2026 Jerson Carin
 *
 * LiteTX is licensed under the GNU General Public License v2.0 (GPL-2.0).
 * See the LICENSE file in the project root for details.
 */

#include "../include/ltx_internal.h"

/* Wait briefly after 0x2D before re-reading fields so ELRS applies dependent changes (e.g. Telem Ratio) */
#define LTX_ELRS_WRITE_READBACK_MS 100U

/* Requests are addressed [sync 0xEE][len][type][dest][origin 0xEA (handset)]... */
static void elrs_send_to_active_rf(ltx_core_t *core, const uint8_t *frame, uint16_t len)
{
    if (core->int_rf_active) core->hal->int_rf_send(frame, len);
}

static int elrs_find_field(const ltx_core_t *core, uint8_t fid)
{
    if (fid == 0U) return -1;
    for (int i = 0; i < LTX_ELRS_MAX_FIELDS; i++) {
        if (core->elrs_lua.fields[i].field_id == fid) return i;
    }
    return -1;
}

static int elrs_alloc_field(const ltx_core_t *core, uint8_t fid)
{
    int slot = elrs_find_field(core, fid);
    if (slot >= 0) return slot;
    for (int i = 0; i < LTX_ELRS_MAX_FIELDS; i++) {
        if (core->elrs_lua.fields[i].field_id == 0U) return i;
    }
    return -1;
}

static uint16_t elrs_be_u16(const uint8_t *b)
{
    return (uint16_t)(((uint16_t)b[0] << 8) | b[1]);
}

/* Appends a signed 32-bit integer in decimal; returns new offset */
static uint16_t elrs_append_i32(char *dst, uint16_t cap, uint16_t pos, int32_t v)
{
    if (pos + 1U >= cap) return pos;
    uint32_t u;
    if (v < 0) {
        dst[pos++] = '-';
        u = (uint32_t)(-(v + 1)) + 1U;
    } else {
        u = (uint32_t)v;
    }
    char rev[12];
    uint8_t n = 0;
    do {
        rev[n++] = (char)('0' + (u % 10U));
        u /= 10U;
    } while (u > 0U && n < sizeof(rev));
    while (n > 0U && pos + 1U < cap) {
        dst[pos++] = rev[--n];
    }
    dst[pos] = '\0';
    return pos;
}

/* CRSF 0x32 COMMAND -> 0x10 SUBCMD_RX -> 0x01 COMMAND_SUBCMD_RX_BIND (ELRS 4.x standard bind) */
static void elrs_send_bind_cmd(ltx_core_t *core)
{
    uint8_t f[9];
    f[0] = 0xEE;
    f[1] = 7;
    f[2] = 0x32;
    f[3] = 0xEE;
    f[4] = 0xEA;
    f[5] = 0x10;
    f[6] = 0x01;
    f[7] = ltx_crc8_ba(&f[2], 5);
    f[8] = ltx_crc8_d5(&f[2], 6);
    elrs_send_to_active_rf(core, f, 9);
}

/* CRSF 0x32 COMMAND -> 0x10 SUBCMD_RX -> 0x05 COMMAND_MODEL_SELECT_ID (inner crc8_ba + outer crc8_d5) */
void ltx_elrs_send_model_id(ltx_core_t *core)
{
    uint8_t idx = core->store.global.active_model_idx;
    if (idx >= LTX_MAX_MODELS) idx = 0;
    uint8_t mid = core->store.models[idx].crsf_model_id;
    if (mid > LTX_ELRS_MAX_MODEL_ID) mid = 0;

    uint8_t f[10];
    f[0] = 0xEE;
    f[1] = 8;
    f[2] = 0x32;
    f[3] = 0xEE;
    f[4] = 0xEA;
    f[5] = 0x10;
    f[6] = 0x05;
    f[7] = mid;
    f[8] = ltx_crc8_ba(&f[2], 6);
    f[9] = ltx_crc8_d5(&f[2], 7);
    elrs_send_to_active_rf(core, f, 10);
}

void ltx_elrs_send_ping(ltx_core_t *core)
{
    uint8_t ping[6];
    ping[0] = 0xEE;
    ping[1] = 4;
    ping[2] = 0x28; /* DEVICE_PING */
    ping[3] = core->elrs_lua.target_addr;
    ping[4] = 0xEA;
    ping[5] = ltx_crc8_d5(&ping[2], 3);
    elrs_send_to_active_rf(core, ping, 6);
    core->last_elrs_req_ms = core->hal->millis();
}

/* PARAMETER_READ for (field, chunk); chunk 0 starts a fresh reassembly */
void ltx_elrs_send_param_read(ltx_core_t *core, uint8_t field_id, uint8_t chunk)
{
    if (chunk == 0) {
        core->elrs_rd_len = 0;
        core->elrs_rd_rem_expected = 0xFF; /* unknown until the first chunk arrives */
    }
    core->elrs_rd_active = true;
    core->elrs_rd_field = field_id;
    core->elrs_rd_chunk = chunk;

    uint8_t f[8];
    f[0] = 0xEE;
    f[1] = 6;
    f[2] = 0x2C; /* PARAMETER_READ */
    f[3] = core->elrs_lua.target_addr;
    f[4] = 0xEA;
    f[5] = field_id;
    f[6] = chunk;
    f[7] = ltx_crc8_d5(&f[2], 5);
    elrs_send_to_active_rf(core, f, 8);
    core->last_elrs_req_ms = core->hal->millis();
}

void ltx_elrs_start_discovery(ltx_core_t *core, uint8_t target_addr)
{
    if (target_addr == 0) target_addr = 0xEE;
    memset(&core->elrs_lua, 0, sizeof(core->elrs_lua));
    core->elrs_lua.target_addr = target_addr;
    core->elrs_retries = 0;
    core->elrs_field_count = 0;
    core->elrs_visible_count = 0;
    core->elrs_next_field = 0;
    core->elrs_in_place = false;
    core->elrs_reload_seen_mask = 0;
    core->elrs_rd_active = false;
    core->elrs_rd_len = 0;
    core->elrs_pending_write_field = 0;
    if (target_addr == 0xEE) {
        core->elrs_bind_field_id = 0;
        core->elrs_wifi_field_id = 0;
    }
    if (!core->int_rf_active) {
        core->elrs_lua.scan_state = LTX_ELRS_SCAN_IDLE;
        strncpy(core->elrs_lua.device_name, "RF Module OFF", sizeof(core->elrs_lua.device_name) - 1);
        core->elrs_pending_cmd = 0;
        return;
    }
    core->elrs_lua.scan_state = LTX_ELRS_SCAN_PING;
    if (ltx_elrs_tx_quiet(core, core->hal->millis())) {
        core->last_elrs_req_ms = core->elrs_tx_ready_ms - LTX_ELRS_RETRY_MS;
    } else {
        ltx_elrs_send_ping(core);
    }
}

/* Re-reads the active target's fields in place without blanking the UI */
static void elrs_reload_in_place(ltx_core_t *core)
{
    if (!core->int_rf_active) return;
    if (core->elrs_field_count == 0 || core->elrs_lua.total_fields == 0) {
        ltx_elrs_start_discovery(core, core->elrs_lua.target_addr);
        return;
    }
    core->elrs_retries = 0;
    core->elrs_next_field = 1;
    core->elrs_in_place = true;
    core->elrs_reload_seen_mask = 0;
    core->elrs_lua.scan_state = LTX_ELRS_SCAN_READ;
    ltx_elrs_send_param_read(core, 1, 0);
}

/* Re-reads TX fields in place after a 0x32 model-id switch so the WebUI does not blank out */
void ltx_elrs_reload_tx_slot(ltx_core_t *core)
{
    if (!core->int_rf_active || core->elrs_lua.target_addr != 0xEE) return;
    elrs_reload_in_place(core);
}

static bool elrs_field_is_cmd(const ltx_core_t *core, uint8_t field_id)
{
    int slot = elrs_find_field(core, field_id);
    return slot >= 0 && core->elrs_lua.fields[slot].data_type == CRSF_PARAM_COMMAND;
}

void ltx_elrs_write_raw(ltx_core_t *core, uint8_t target_addr, uint8_t field_id, const uint8_t *data, uint8_t len)
{
    if (data == NULL || len == 0U) return;
    if (len > LTX_ELRS_WRITE_MAX_LEN) len = LTX_ELRS_WRITE_MAX_LEN;
    if (target_addr == 0) target_addr = core->elrs_lua.target_addr ? core->elrs_lua.target_addr : 0xEE;
    uint8_t f[7U + LTX_ELRS_WRITE_MAX_LEN];
    f[0] = 0xEE;
    f[1] = (uint8_t)(5U + len);
    f[2] = 0x2D; /* PARAMETER_WRITE */
    f[3] = target_addr;
    f[4] = 0xEA;
    f[5] = field_id;
    memcpy(&f[6], data, len);
    f[6U + len] = ltx_crc8_d5(&f[2], (uint32_t)(4U + len));
    elrs_send_to_active_rf(core, f, (uint16_t)(7U + len));
    if (target_addr == core->elrs_lua.target_addr) {
        core->elrs_pending_write_field = field_id;
        /* Update 1-byte non-command value immediately to avoid UI bounce before readback */
        int slot = elrs_find_field(core, field_id);
        if (len == 1U && slot >= 0 && core->elrs_lua.fields[slot].data_type != CRSF_PARAM_COMMAND) {
            core->elrs_lua.fields[slot].value = data[0];
        }
    } else {
        core->elrs_pending_write_field = 0;
    }
    core->last_elrs_req_ms = core->hal->millis();
    ltx_beep_set_reason(core, LTX_BEEP_SRC_ELRS);
    ltx_beep_normal(core, LTX_BEEP_MS);
}

void ltx_elrs_write_param(ltx_core_t *core, uint8_t target_addr, uint8_t field_id, uint8_t value)
{
    ltx_elrs_write_raw(core, target_addr, field_id, &value, 1U);
}

static void elrs_compact_reloaded(ltx_core_t *core)
{
    uint8_t dst = 0;
    for (uint8_t i = 0; i < LTX_ELRS_MAX_FIELDS; i++) {
        if (core->elrs_lua.fields[i].field_id != 0U && (core->elrs_reload_seen_mask & (1UL << i)) != 0UL) {
            if (dst != i) core->elrs_lua.fields[dst] = core->elrs_lua.fields[i];
            dst++;
        }
    }
    for (uint8_t i = dst; i < LTX_ELRS_MAX_FIELDS; i++) {
        memset(&core->elrs_lua.fields[i], 0, sizeof(core->elrs_lua.fields[i]));
    }
    core->elrs_visible_count = dst;
}

void ltx_elrs_scan_finish(ltx_core_t *core, uint8_t state)
{
    if (state == LTX_ELRS_SCAN_READY) {
        if (core->elrs_in_place) elrs_compact_reloaded(core);
        core->elrs_lua.total_fields = core->elrs_visible_count;
        core->elrs_lua.loaded_fields = core->elrs_visible_count;
    }
    core->elrs_in_place = false;
    core->elrs_lua.scan_state = state;
    core->elrs_rd_active = false;
    if (state == LTX_ELRS_SCAN_READY && core->int_rf_active && ltx_rf_state(core->power_state) &&
        core->elrs_lua.target_addr == 0xEE && !core->elrs_ready_beeped) {
        core->elrs_ready_beeped = true;
        ltx_beep_set_reason(core, LTX_BEEP_SRC_ELRS);
        ltx_beep_sequence(core, core->store.global.buzzer.default_freq_hz, 2);
        if (core->buzzer_active_freq != 0) {
            uint32_t after = core->buzzer_stop_ms + LTX_BEEP_MS;
            if ((int32_t)(after - core->beep_seq_next_ms) > 0) {
                core->beep_seq_next_ms = after;
            }
        }
    }
    ltx_elrs_try_pending(core, true);
}

/* Fields are read strictly in order; out-of-order ids never advance the scan */
void ltx_elrs_field_done(ltx_core_t *core, uint8_t fid)
{
    if (core->elrs_lua.scan_state != LTX_ELRS_SCAN_READ || fid != core->elrs_next_field) return;
    core->elrs_retries = 0;
    uint8_t loaded = core->elrs_visible_count;
    if (loaded > core->elrs_lua.total_fields) core->elrs_lua.total_fields = loaded;
    if (loaded > core->elrs_lua.loaded_fields) core->elrs_lua.loaded_fields = loaded;
    if (fid >= core->elrs_field_count) {
        ltx_elrs_scan_finish(core, LTX_ELRS_SCAN_READY);
    } else {
        core->elrs_next_field = (uint8_t)(fid + 1U);
        ltx_elrs_send_param_read(core, core->elrs_next_field, 0);
    }
}

/* Retry a silent module, then give up */
void ltx_elrs_discovery_tick(ltx_core_t *core, uint32_t now_ms)
{
    uint8_t st = core->elrs_lua.scan_state;
    if (st == LTX_ELRS_SCAN_READY) {
        if (core->elrs_rd_active) {
            if ((now_ms - core->last_elrs_req_ms) >= LTX_ELRS_RETRY_MS * 2U) {
                core->elrs_rd_active = false;
                core->elrs_rd_len = 0;
            }
            return;
        }
        /* Real ELRS modules do not echo 0x2B after a non-command 0x2D write, and changing one
         * setting (like Packet Rate) can change others: re-read fields in place after a short pause. */
        if (core->int_rf_active && core->elrs_pending_write_field != 0 &&
            !elrs_field_is_cmd(core, core->elrs_pending_write_field) &&
            (now_ms - core->last_elrs_req_ms) >= LTX_ELRS_WRITE_READBACK_MS) {
            core->elrs_pending_write_field = 0;
            elrs_reload_in_place(core);
        }
        return;
    }
    if ((st != LTX_ELRS_SCAN_PING && st != LTX_ELRS_SCAN_READ) || ltx_elrs_tx_quiet(core, now_ms) ||
        (now_ms - core->last_elrs_req_ms) < LTX_ELRS_RETRY_MS) {
        return;
    }
    if (!core->int_rf_active) {
        core->elrs_lua.scan_state = LTX_ELRS_SCAN_IDLE;
    } else if (core->elrs_lua.target_addr == 0xEE && !core->elrs_rx_seen &&
               (int32_t)(now_ms - core->elrs_boot_until_ms) < 0) {
        /* Still inside the cold-boot grace period: keep pinging without counting failures */
        if (st == LTX_ELRS_SCAN_PING) {
            ltx_elrs_send_ping(core);
        } else if (core->elrs_rd_active) {
            ltx_elrs_send_param_read(core, core->elrs_rd_field, core->elrs_rd_chunk);
        } else {
            ltx_elrs_send_param_read(core, core->elrs_next_field, 0);
        }
    } else if (core->elrs_retries >= LTX_ELRS_MAX_RETRIES) {
        bool tx_failed = (core->elrs_lua.target_addr == 0xEE);
        bool tx_alive = core->elrs_rx_seen && (now_ms - core->int_rf_last_rx_ms) < LTX_ELRS_ALIVE_MS;
        ltx_elrs_scan_finish(core, LTX_ELRS_SCAN_FAILED);
        /* Only auto-shutoff if the TX module is genuinely silent and recovery force-on is off */
        if (tx_failed && !tx_alive && !core->rf_force_on) {
            core->store.global.rf_off = 1U;
            core->sf_rf_override = false;
            ltx_set_rf(core, false);
            core->elrs_lua.scan_state = LTX_ELRS_SCAN_FAILED;
            strncpy(core->elrs_lua.device_name, "ELRS Error (RF OFF)", sizeof(core->elrs_lua.device_name) - 1);
            ltx_beep_set_reason(core, LTX_BEEP_SRC_ELRS_ERROR);
            ltx_beep_error(core);
        }
    } else {
        core->elrs_retries++;
        if (st == LTX_ELRS_SCAN_PING) {
            ltx_elrs_send_ping(core);
        } else if (core->elrs_rd_active) {
            ltx_elrs_send_param_read(core, core->elrs_rd_field, core->elrs_rd_chunk);
        } else {
            ltx_elrs_send_param_read(core, core->elrs_next_field, 0);
        }
    }
}

/* PARAMETER_SETTINGS_ENTRY payload: [parent][type][name\0][type data]. Returns false when hidden. */
static bool parse_entry(ltx_elrs_field_t *ef, uint8_t fid, const uint8_t *d, uint16_t n)
{
    if ((d[1] & 0x80U) != 0U) return false; /* bit 7 = hidden */
    memset(ef, 0, sizeof(*ef));
    ef->field_id = fid;
    ef->parent_id = d[0];
    ef->data_type = (uint8_t)(d[1] & 0x7FU);
    uint16_t off = 2;
    uint16_t len = ltx_bounded_strlen(&d[off], (uint16_t)(n - off));
    ltx_copy_str(ef->name, sizeof(ef->name), &d[off], len);
    off = (uint16_t)(off + len + 1U);

    if (ef->data_type == CRSF_PARAM_SELECTION || ef->data_type == CRSF_PARAM_UINT8 ||
        ef->data_type == CRSF_PARAM_INT8) {
        if (ef->data_type == CRSF_PARAM_SELECTION && off < n) {
            len = ltx_bounded_strlen(&d[off], (uint16_t)(n - off));
            ltx_copy_str(ef->options, sizeof(ef->options), &d[off], len);
            off = (uint16_t)(off + len + 1U);
        } else if (ef->data_type == CRSF_PARAM_SELECTION) {
            off = (uint16_t)(n + 1U);
        }
        if ((uint32_t)off + 4U <= n) {
            ef->value = d[off];
            ef->min_val = d[off + 1U];
            ef->max_val = d[off + 2U];
            ef->default_val = d[off + 3U];
            off = (uint16_t)(off + 4U);
            if (off < n) {
                len = ltx_bounded_strlen(&d[off], (uint16_t)(n - off));
                ltx_copy_str(ef->unit, sizeof(ef->unit), &d[off], len);
            }
        }
    } else if (ef->data_type == CRSF_PARAM_UINT16 || ef->data_type == CRSF_PARAM_INT16) {
        if ((uint32_t)off + 8U <= n) {
            bool is_signed = (ef->data_type == CRSF_PARAM_INT16);
            int32_t vals[4];
            for (int k = 0; k < 4; k++) {
                uint16_t raw = elrs_be_u16(&d[off + (uint16_t)(k * 2)]);
                vals[k] = is_signed ? (int32_t)(int16_t)raw : (int32_t)raw;
            }
            uint16_t pos = 0;
            for (int k = 0; k < 4; k++) {
                if (k > 0 && pos + 1U < sizeof(ef->options)) ef->options[pos++] = ';';
                pos = elrs_append_i32(ef->options, (uint16_t)sizeof(ef->options), pos, vals[k]);
            }
            off = (uint16_t)(off + 8U);
            if (off < n) {
                len = ltx_bounded_strlen(&d[off], (uint16_t)(n - off));
                ltx_copy_str(ef->unit, sizeof(ef->unit), &d[off], len);
            }
        }
    } else if (ef->data_type == CRSF_PARAM_INFO || ef->data_type == CRSF_PARAM_STRING) {
        if (off < n) {
            len = ltx_bounded_strlen(&d[off], (uint16_t)(n - off));
            ltx_copy_str(ef->options, sizeof(ef->options), &d[off], len);
            off = (uint16_t)(off + len + 1U);
            if (ef->data_type == CRSF_PARAM_STRING && off < n) {
                ef->max_val = d[off];
            }
        }
    } else if (ef->data_type == CRSF_PARAM_COMMAND) {
        if (off < n) {
            ef->value = d[off];         /* command status */
            off = (uint16_t)(off + 2U); /* status + timeout */
            if (off < n) {
                len = ltx_bounded_strlen(&d[off], (uint16_t)(n - off));
                ltx_copy_str(ef->options, sizeof(ef->options), &d[off], len);
            }
        }
    }
    return true;
}

static void process_entry(ltx_core_t *core, uint8_t orig_addr, uint8_t fid, const uint8_t *d, uint16_t n)
{
    if (n < 3U || orig_addr != core->elrs_lua.target_addr) return;
    ltx_elrs_field_t ef;
    if (!parse_entry(&ef, fid, d, n)) return;

    int slot = elrs_alloc_field(core, fid);
    if (slot >= 0) {
        core->elrs_lua.fields[slot] = ef;
        if ((uint8_t)(slot + 1) > core->elrs_visible_count) {
            core->elrs_visible_count = (uint8_t)(slot + 1);
        }
        if (core->elrs_in_place) {
            core->elrs_reload_seen_mask |= (1UL << slot);
        }
        if (core->elrs_lua.scan_state == LTX_ELRS_SCAN_READY &&
            core->elrs_visible_count > core->elrs_lua.total_fields) {
            core->elrs_lua.total_fields = core->elrs_visible_count;
            core->elrs_lua.loaded_fields = core->elrs_visible_count;
        }
    }

    if (orig_addr == 0xEE && ef.data_type == CRSF_PARAM_COMMAND) {
        if (strcmp(ef.name, "Bind") == 0)
            core->elrs_bind_field_id = fid;
        else if (strcmp(ef.name, "Enable WiFi") == 0)
            core->elrs_wifi_field_id = fid;
        ltx_elrs_try_pending(core, false);
    }

    if (fid == core->elrs_pending_write_field && ef.data_type == CRSF_PARAM_COMMAND) {
        core->elrs_pending_write_field = 0;
    }
}

/* 0x2B: [dest][orig][field][chunks_remaining][chunk data...] */
void ltx_elrs_param_entry(ltx_core_t *core, const uint8_t *p, uint16_t plen)
{
    if (plen < 4U) return;
    uint8_t orig = p[1];
    uint8_t fid = p[2];
    uint8_t rem = p[3];
    const uint8_t *data = &p[4];
    uint16_t dlen = (uint16_t)(plen - 4U);
    if (orig != core->elrs_lua.target_addr || fid == 0) return;

    if (core->elrs_rd_active && fid == core->elrs_rd_field) {
        if (core->elrs_rd_rem_expected != 0xFF && rem != core->elrs_rd_rem_expected) {
            return; /* duplicate / stale chunk (e.g. answer to a retried read) */
        }
        if ((uint32_t)core->elrs_rd_len + dlen > LTX_ELRS_CHUNK_BUF_SIZE) {
            core->elrs_rd_active = false; /* entry too large: skip this field */
            ltx_elrs_field_done(core, fid);
            return;
        }
        memcpy(&core->elrs_rd_buf[core->elrs_rd_len], data, dlen);
        core->elrs_rd_len = (uint16_t)(core->elrs_rd_len + dlen);
        core->elrs_retries = 0;
        if (rem > 0) {
            core->elrs_rd_rem_expected = (uint8_t)(rem - 1U);
            ltx_elrs_send_param_read(core, fid, (uint8_t)(core->elrs_rd_chunk + 1U));
            return;
        }
        core->elrs_rd_active = false;
        process_entry(core, orig, fid, core->elrs_rd_buf, core->elrs_rd_len);
        ltx_elrs_field_done(core, fid);
        return;
    }

    /* Unsolicited entry (e.g. echo after a parameter write) */
    if (rem == 0) {
        bool known = (core->elrs_lua.scan_state == LTX_ELRS_SCAN_READY) || (fid < core->elrs_next_field) ||
                     (fid == core->elrs_pending_write_field);
        if (known) process_entry(core, orig, fid, data, dlen);
    } else if (!core->elrs_rd_active && fid == core->elrs_pending_write_field && dlen <= LTX_ELRS_CHUNK_BUF_SIZE) {
        core->elrs_rd_active = true;
        core->elrs_rd_field = fid;
        core->elrs_rd_chunk = 0;
        memcpy(core->elrs_rd_buf, data, dlen);
        core->elrs_rd_len = dlen;
        core->elrs_rd_rem_expected = (uint8_t)(rem - 1U);
        ltx_elrs_send_param_read(core, fid, 1);
    }
}

/* Field ids are found by name during discovery, never hardcoded. ELRS 4.x also supports 0x32 Bind. */
static bool elrs_exec_cmd(ltx_core_t *core, uint8_t cmd)
{
    uint8_t fid = cmd ? core->elrs_wifi_field_id : core->elrs_bind_field_id;
    if (fid == 0) {
        if (cmd == 0 && ((core->elrs_lua.sw_ver >> 16) & 0xFFU) >= 4U) {
            elrs_send_bind_cmd(core);
            return true;
        }
        return false;
    }
    uint8_t f[8];
    f[0] = 0xEE;
    f[1] = 6;
    f[2] = 0x2D;
    f[3] = 0xEE;
    f[4] = 0xEA;
    f[5] = fid;
    f[6] = 1;
    f[7] = ltx_crc8_d5(&f[2], 5);
    elrs_send_to_active_rf(core, f, 8);
    return true;
}

void ltx_elrs_try_pending(ltx_core_t *core, bool final)
{
    if (core->elrs_pending_cmd == 0) return;
    uint8_t cmd = (uint8_t)(core->elrs_pending_cmd - 1U);
    if (elrs_exec_cmd(core, cmd)) {
        core->elrs_pending_cmd = 0;
    } else if (final) {
        core->elrs_pending_cmd = 0;
        if (cmd == 0 && core->elrs_lua.scan_state == LTX_ELRS_SCAN_READY) {
            elrs_send_bind_cmd(core); /* fallback for modules without a "Bind" Lua command field */
        } else {
            ltx_beep_set_reason(core, LTX_BEEP_SRC_ELRS_ERROR);
            ltx_beep_error(core);
        }
    }
}

bool ltx_elrs_command(ltx_core_t *core, uint8_t cmd)
{
    if (cmd > 1U || !core->int_rf_active) return false;
    ltx_beep_set_reason(core, LTX_BEEP_SRC_ELRS);
    ltx_beep_normal(core, LTX_BEEP_MS);
    if (elrs_exec_cmd(core, cmd)) { /* ids are cleared whenever the TX module may have changed */
        return true;
    }
    core->elrs_pending_cmd = (uint8_t)(cmd + 1U);
    bool scanning_tx = core->elrs_lua.target_addr == 0xEE && (core->elrs_lua.scan_state == LTX_ELRS_SCAN_PING ||
                                                              core->elrs_lua.scan_state == LTX_ELRS_SCAN_READ);
    if (!scanning_tx) ltx_elrs_start_discovery(core, 0xEE);
    return true;
}
