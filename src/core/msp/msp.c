/*
 * This file is part of LiteTX.
 *
 * Copyright (c) 2026 Jerson Carin
 *
 * LiteTX is licensed under the GNU General Public License v2.0 (GPL-2.0).
 * See the LICENSE file in the project root for details.
 */

#include "ltx_msp_internal.h"

/* Incremental MSP v1/v2 parser. A bad header, length or checksum drops one byte and resyncs on
 * the next '$'. A request whose worst-case reply does not fit tx_max is NACKed without running
 * it; if not even a NACK fits, the bytes stay buffered for the next call. */

typedef char ltx_msp_chk_rxbuf[(sizeof(((ltx_core_t *)0)->msp_rx_buf) <= 0xFFFFU) ? 1 : -1];

typedef enum {
    MSP_PARSE_NEED_MORE = 0, /* all complete frames handled; at most one partial frame left */
    MSP_PARSE_OUT_FULL       /* stopped: no output room left even for a NACK */
} msp_parse_result_t;

static uint32_t reply_frame_max(bool is_v2, uint16_t cmd)
{
    uint32_t p = ltx_msp_reply_payload_max(cmd);
    if (is_v2) return MSP_V2_OVERHEAD + p;
    return MSP_V1_OVERHEAD + ((p > 255U) ? 255U : p);
}

static msp_parse_result_t msp_parse_buffer(ltx_core_t *core, uint8_t *tx_out, uint16_t tx_max, uint16_t *total_tx)
{
    uint8_t *buf = core->msp_rx_buf;
    uint32_t len = core->msp_rx_len;
    uint32_t pos = 0;
    msp_parse_result_t res = MSP_PARSE_NEED_MORE;

    if (len > sizeof(core->msp_rx_buf)) len = sizeof(core->msp_rx_buf);

    while (pos < len) {
        const uint8_t *f = &buf[pos];
        uint32_t avail = len - pos;

        if (f[0] != '$') {
            const uint8_t *d = (const uint8_t *)memchr(f, '$', avail);
            pos = d ? (uint32_t)(d - buf) : len;
            continue;
        }
        if (avail < 2U) break;
        if (f[1] != 'X' && f[1] != 'M') {
            pos++;
            continue;
        }
        if (avail < 3U) break;
        if (f[2] != '<') {
            pos++;
            continue;
        }

        bool is_v2 = (f[1] == 'X');
        uint32_t hdr = is_v2 ? MSP_V2_HDR_LEN : MSP_V1_HDR_LEN;
        if (avail < hdr) break;

        uint32_t plen = is_v2 ? ((uint32_t)f[6] | ((uint32_t)f[7] << 8)) : (uint32_t)f[3];
        uint32_t frame_len = plen + (is_v2 ? MSP_V2_OVERHEAD : MSP_V1_OVERHEAD);
        if (frame_len > sizeof(core->msp_rx_buf)) {
            pos++;
            continue;
        }
        if (avail < frame_len) break;

        uint16_t cmd;
        bool crc_ok;
        const uint8_t *payload;
        if (is_v2) {
            cmd = (uint16_t)((uint32_t)f[4] | ((uint32_t)f[5] << 8));
            payload = &f[8];
            crc_ok = (ltx_crc8_d5(&f[3], 5U + plen) == f[8U + plen]);
        } else {
            uint8_t x = (uint8_t)(f[3] ^ f[4]);
            for (uint32_t k = 0; k < plen; k++) x ^= f[5U + k];
            cmd = f[4];
            payload = &f[5];
            crc_ok = (x == f[5U + plen]);
        }
        if (!crc_ok) {
            pos++;
            continue;
        }

        uint32_t room = (*total_tx < tx_max) ? (uint32_t)(tx_max - *total_tx) : 0U;
        uint32_t nack = is_v2 ? MSP_V2_OVERHEAD : MSP_V1_OVERHEAD;
        if (reply_frame_max(is_v2, cmd) <= room) {
            *total_tx = (uint16_t)(*total_tx + ltx_msp_handle_command(core, is_v2, cmd, payload, (uint16_t)plen,
                                                                      &tx_out[*total_tx]));
            if (core->msp_rx_len != (uint16_t)len) {
                return MSP_PARSE_NEED_MORE; /* a command reset the parser: honour it */
            }
            if (core->power_state == LTX_PWR_PASSTHROUGH) {
                pos += frame_len;
                break; /* leave any trailing esptool bytes untouched */
            }
        } else if (nack <= room) {
            if (is_v2) {
                *total_tx = (uint16_t)(*total_tx + ltx_msp2_build_frame('!', cmd, NULL, 0, &tx_out[*total_tx]));
            } else {
                *total_tx =
                    (uint16_t)(*total_tx + ltx_msp1_build_frame('!', (uint8_t)cmd, NULL, 0, &tx_out[*total_tx]));
            }
        } else {
            res = MSP_PARSE_OUT_FULL;
            break;
        }
        pos += frame_len;
    }

    if (pos > 0) {
        if (pos > len) pos = len;
        memmove(buf, &buf[pos], len - pos);
        core->msp_rx_len = (uint16_t)(len - pos);
    }
    return res;
}

void ltx_msp_reset_parser(ltx_core_t *core)
{
    core->msp_rx_len = 0;
}

uint16_t ltx_msp_process_bytes(ltx_core_t *core, const uint8_t *rx_bytes, uint16_t rx_len, uint8_t *tx_out,
                               uint16_t tx_max)
{
    uint16_t total_tx = 0;
    uint32_t in_pos = 0;
    msp_parse_result_t res;

    if (core->msp_rx_len > sizeof(core->msp_rx_buf)) core->msp_rx_len = 0;
    if (rx_bytes == NULL) rx_len = 0;

    /* Finish complete frames still waiting for output room, then drop a stale partial frame so a
     * new request is not glued onto garbage */
    if (core->hal != NULL && core->hal->millis != NULL) {
        uint32_t now = core->hal->millis();
        if (core->msp_rx_len > 0 && (uint32_t)(now - core->msp_last_rx_ms) > MSP_INTERBYTE_TIMEOUT_MS) {
            if (msp_parse_buffer(core, tx_out, tx_max, &total_tx) == MSP_PARSE_NEED_MORE &&
                core->power_state != LTX_PWR_PASSTHROUGH) {
                ltx_msp_reset_parser(core);
            }
            if (core->power_state == LTX_PWR_PASSTHROUGH) return total_tx;
        }
        if (rx_len > 0) {
            core->msp_last_rx_ms = now;
        }
    }

    for (;;) {
        uint32_t space = (uint32_t)sizeof(core->msp_rx_buf) - core->msp_rx_len;
        uint32_t n = (uint32_t)rx_len - in_pos;
        if (n > space) n = space;
        if (n > 0) {
            memcpy(&core->msp_rx_buf[core->msp_rx_len], &rx_bytes[in_pos], n);
            core->msp_rx_len = (uint16_t)(core->msp_rx_len + n);
            in_pos += n;
        }

        res = msp_parse_buffer(core, tx_out, tx_max, &total_tx);
        if (res == MSP_PARSE_OUT_FULL || core->power_state == LTX_PWR_PASSTHROUGH) break;
        if (in_pos >= rx_len) break;

        /* Should not happen after NEED_MORE, but make sure the loop always consumes */
        if (core->msp_rx_len >= sizeof(core->msp_rx_buf)) {
            memmove(core->msp_rx_buf, &core->msp_rx_buf[1], sizeof(core->msp_rx_buf) - 1U);
            core->msp_rx_len = (uint16_t)(sizeof(core->msp_rx_buf) - 1U);
        }
    }

    return total_tx;
}

/* $X<dir><flags><cmd u16 LE><len u16 LE><payload><crc8 d5 over flags..payload> */
uint16_t ltx_msp2_build_frame(uint8_t direction_char, uint16_t cmd, const uint8_t *payload, uint16_t payload_len,
                              uint8_t *out_buf)
{
    out_buf[0] = '$';
    out_buf[1] = 'X';
    out_buf[2] = direction_char; /* '<', '>' or '!' */
    out_buf[3] = 0;
    out_buf[4] = (uint8_t)(cmd & 0xFFU);
    out_buf[5] = (uint8_t)((cmd >> 8) & 0xFFU);
    out_buf[6] = (uint8_t)(payload_len & 0xFFU);
    out_buf[7] = (uint8_t)((payload_len >> 8) & 0xFFU);
    if (payload_len > 0 && payload != NULL) {
        memcpy(&out_buf[8], payload, payload_len);
    }
    uint8_t crc = ltx_crc8_d5(&out_buf[3], (uint32_t)(5U + payload_len));
    out_buf[8 + payload_len] = crc;
    return (uint16_t)(9U + payload_len);
}

/* $M<dir><len><cmd><payload><xor of len, cmd, payload> */
uint16_t ltx_msp1_build_frame(uint8_t direction_char, uint8_t cmd, const uint8_t *payload, uint8_t payload_len,
                              uint8_t *out_buf)
{
    out_buf[0] = '$';
    out_buf[1] = 'M';
    out_buf[2] = direction_char;
    out_buf[3] = payload_len;
    out_buf[4] = cmd;
    uint8_t xor_sum = (uint8_t)(payload_len ^ cmd);
    for (uint8_t i = 0; i < payload_len; i++) {
        out_buf[5 + i] = payload[i];
        xor_sum ^= payload[i];
    }
    out_buf[5 + payload_len] = xor_sum;
    return (uint16_t)(6U + payload_len);
}

/* Every reply payload must fit the response buffer (C99 has no _Static_assert) */
typedef char ltx_msp_chk_status[(sizeof(ltx_msp_status_payload_t) <= MSP_RESP_BUF_SIZE) ? 1 : -1];
typedef char ltx_msp_chk_global[(sizeof(ltx_global_t) <= MSP_RESP_BUF_SIZE) ? 1 : -1];
typedef char ltx_msp_chk_model[(sizeof(ltx_model_t) <= MSP_RESP_BUF_SIZE) ? 1 : -1];
typedef char ltx_msp_chk_lua[(sizeof(ltx_elrs_lua_state_t) <= MSP_RESP_BUF_SIZE) ? 1 : -1];
typedef char ltx_msp_chk_telem[(sizeof(ltx_telem_state_t) <= MSP_RESP_BUF_SIZE) ? 1 : -1];
typedef char ltx_msp_chk_list[((2U + LTX_MAX_MODELS * 16U) <= MSP_RESP_BUF_SIZE) ? 1 : -1];

/* Worst-case reply size, so the parser knows before running a request whether the reply fits */
uint32_t ltx_msp_reply_payload_max(uint16_t cmd)
{
    switch (cmd) {
    case MSP_NAME:                return 16U;
    case MSP_BOARD_INFO:          return 15U;
    case MSP_RC:                  return LTX_T8L_CHANNELS * 2U;
    case MSP_ANALOG:              return 9U;
    case MSP2_LTX_STATUS:         return (uint32_t)sizeof(ltx_msp_status_payload_t);
    case MSP2_LTX_GET_GLOBAL:     return (uint32_t)sizeof(ltx_global_t);
    case MSP2_LTX_GET_MODEL:      return (uint32_t)sizeof(ltx_model_t);
    case MSP2_LTX_GET_MODEL_LIST: return 2U + LTX_MAX_MODELS * 16U;
    case MSP2_LTX_ELRS_LUA_READ:  return (uint32_t)sizeof(ltx_elrs_lua_state_t);
    case MSP2_LTX_TELEMETRY:      return (uint32_t)sizeof(ltx_telem_state_t);
    default:                      return 4U; /* all other replies are 0..4 bytes */
    }
}

uint16_t ltx_msp_handle_command(ltx_core_t *core, bool is_v2, uint16_t cmd, const uint8_t *payload, uint16_t len,
                                uint8_t *out_buf)
{
    static ltx_msp_scratch_t scratch;
    ltx_msp_req_t r;
    r.core = core;
    r.payload = payload;
    r.len = len;
    r.resp = scratch.b;
    r.scratch = &scratch;
    r.rlen = 0;
    r.ok = true;

    if (!ltx_msp_cmd_info(&r, cmd) && !ltx_msp_cmd_status(&r, cmd) && !ltx_msp_cmd_config(&r, cmd) &&
        !ltx_msp_cmd_system(&r, cmd) && !ltx_msp_cmd_elrs(&r, cmd)) {
        r.ok = false;
    }

    if (is_v2) {
        return ltx_msp2_build_frame(r.ok ? '>' : '!', cmd, r.resp, r.ok ? r.rlen : 0, out_buf);
    } else {
        return ltx_msp1_build_frame(r.ok ? '>' : '!', (uint8_t)cmd, r.resp, (uint8_t)(r.ok ? r.rlen : 0), out_buf);
    }
}
