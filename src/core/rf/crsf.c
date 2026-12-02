/*
 * This file is part of LiteTX.
 *
 * Copyright (c) 2026 Jerson Carin
 *
 * LiteTX is licensed under the GNU General Public License v2.0 (GPL-2.0).
 * See the LICENSE file in the project root for details.
 */

#include "../include/ltx_internal.h"

static uint16_t be_u16(const uint8_t *b)
{
    return (uint16_t)(((uint16_t)b[0] << 8) | b[1]);
}

static int16_t be_i16(const uint8_t *b)
{
    return (int16_t)be_u16(b);
}

static int32_t be_i32(const uint8_t *b)
{
    return (int32_t)(((uint32_t)b[0] << 24) | ((uint32_t)b[1] << 16) | ((uint32_t)b[2] << 8) | b[3]);
}

/* 0x02 GPS: [lat i32][lon i32][gspd u16 0.1km/h][hdg u16 0.01deg][alt u16 m+1000][sats u8] */
static void crsf_gps(ltx_core_t *core, const uint8_t *p)
{
    core->telem.gps_lat_e7 = be_i32(&p[0]);
    core->telem.gps_lon_e7 = be_i32(&p[4]);
    core->telem.gps_gspd_dkmh = be_u16(&p[8]);
    core->telem.gps_hdg_cdeg = be_u16(&p[10]);
    int32_t alt = (int32_t)be_u16(&p[12]) - 1000;
    core->telem.gps_alt_m = (int16_t)ltx_clamp_i32(alt, -32768, 32767);
    core->telem.gps_sats = p[14];
    core->telem.seen_mask |= LTX_TELEM_SEEN_GPS;
    core->telem.rx_frames++;
}

/* 0x07 VARIO: [vspd i16 BE cm/s] */
static void crsf_vario(ltx_core_t *core, const uint8_t *p)
{
    core->telem.vspd_cms = be_i16(p);
    core->telem.seen_mask |= LTX_TELEM_SEEN_VARIO;
    core->telem.rx_frames++;
}

/* 0x09 BARO_ALTITUDE: [alt u16 BE packed][vspd i16 BE cm/s (optional)] */
static void crsf_baro_alt(ltx_core_t *core, const uint8_t *p, uint16_t plen)
{
    uint16_t raw = be_u16(p);
    int32_t dm = (raw & 0x8000U) ? ((int32_t)(raw & 0x7FFFU) * 10) : ((int32_t)raw - 10000);
    core->telem.baro_alt_dm = (int16_t)ltx_clamp_i32(dm, -32768, 32767);
    core->telem.seen_mask |= LTX_TELEM_SEEN_BARO;
    if (plen >= 4U) {
        core->telem.vspd_cms = be_i16(&p[2]);
        core->telem.seen_mask |= LTX_TELEM_SEEN_VARIO;
    }
    core->telem.rx_frames++;
}

/* 0x1E ATTITUDE: [pitch i16][roll i16][yaw i16] in rad * 10000 */
static void crsf_attitude(ltx_core_t *core, const uint8_t *p)
{
    core->telem.pitch_mrad10 = be_i16(&p[0]);
    core->telem.roll_mrad10 = be_i16(&p[2]);
    core->telem.yaw_mrad10 = be_i16(&p[4]);
    core->telem.seen_mask |= LTX_TELEM_SEEN_ATTITUDE;
    core->telem.rx_frames++;
}

/* 0x21 FLIGHT_MODE: NUL-terminated ASCII mode name */
static void crsf_flight_mode(ltx_core_t *core, const uint8_t *p, uint16_t plen)
{
    uint16_t n = ltx_bounded_strlen(p, plen);
    ltx_copy_str(core->telem.flight_mode, sizeof(core->telem.flight_mode), p, n);
    core->telem.seen_mask |= LTX_TELEM_SEEN_FM;
    core->telem.rx_frames++;
}

/* One complete, CRC-checked frame (len = frame[1] + 2) */
static void crsf_handle_frame(ltx_core_t *core, const uint8_t *frame, uint16_t len)
{
    (void)len;
    uint8_t flen = frame[1];
    uint8_t ftype = frame[2];
    const uint8_t *p = &frame[3];
    uint16_t plen = (uint16_t)(flen - 2U); /* payload without type and CRC */

    core->int_rf_last_rx_ms = core->hal->millis();
    core->elrs_rx_seen = true;
    core->elrs_tx_quiet_active = false;
    if (core->elrs_id_pending) {
        core->elrs_id_pending = false;
        ltx_elrs_send_model_id(core);
    }

    if (ftype == 0x14 && plen >= 10U) {
        ltx_crsf_link_stats(core, p);
    } else if (ftype == 0x08 && plen >= 8U) {
        ltx_crsf_battery(core, p);
    } else if (ftype == 0x02 && plen >= 15U) {
        crsf_gps(core, p);
    } else if (ftype == 0x07 && plen >= 2U) {
        crsf_vario(core, p);
    } else if (ftype == 0x09 && plen >= 2U) {
        crsf_baro_alt(core, p, plen);
    } else if (ftype == 0x1E && plen >= 6U) {
        crsf_attitude(core, p);
    } else if (ftype == 0x21 && plen >= 1U) {
        crsf_flight_mode(core, p, plen);
    } else if (ftype == 0x29) {
        ltx_crsf_device_info(core, p, plen);
    } else if (ftype == 0x2B) {
        ltx_elrs_param_entry(core, p, plen);
    } else if (ftype == 0x3A) {
        ltx_crsf_radio_id(core, p, plen);
    }
}

void ltx_crsf_parse_frame(ltx_core_t *core, const uint8_t *frame, uint8_t len)
{
    if (frame == NULL || len < 4) return;
    uint8_t flen = frame[1];
    if (flen < 2 || (uint16_t)(flen + 2U) > len) return;
    uint8_t crc = ltx_crc8_d5(&frame[2], (uint32_t)(flen - 1U));
    if (crc != frame[flen + 1]) return;
    crsf_handle_frame(core, frame, (uint16_t)(flen + 2U));
}

static bool crsf_is_sync(uint8_t b)
{
    return b == 0xEA || b == 0xEE || b == 0xEC || b == 0xC8;
}

/* Reads can hold partial or several frames. On garbage, resync one byte at a time. */
static void crsf_stream_parse(ltx_core_t *core)
{
    uint8_t *b = core->crsf_rx_buf;
    uint16_t len = core->crsf_rx_len;
    uint16_t pos = 0;
    while ((uint16_t)(len - pos) >= 2U) {
        if (!crsf_is_sync(b[pos])) {
            pos++;
            continue;
        }
        uint8_t flen = b[pos + 1U];
        if (flen < 2U || flen > LTX_CRSF_MAX_FRAME_LEN) {
            pos++;
            continue;
        }
        uint16_t total = (uint16_t)(flen + 2U);
        if ((uint16_t)(len - pos) < total) break;
        if (ltx_crc8_d5(&b[pos + 2U], (uint32_t)(flen - 1U)) == b[pos + flen + 1U]) {
            crsf_handle_frame(core, &b[pos], total);
            pos = (uint16_t)(pos + total);
        } else {
            pos++;
        }
    }
    if (pos > 0) {
        memmove(b, &b[pos], (size_t)(len - pos));
        len = (uint16_t)(len - pos);
    }
    core->crsf_rx_len = len;
}

void ltx_crsf_rx_poll(ltx_core_t *core)
{
    for (int burst = 0; burst < 4; burst++) {
        uint16_t len = core->crsf_rx_len;
        if (len >= LTX_CRSF_RX_BUF_SIZE) {
            len = 0; /* shouldn't happen, but never stall */
            core->crsf_rx_len = 0;
        }
        uint16_t space = (uint16_t)(LTX_CRSF_RX_BUF_SIZE - len);
        uint8_t *dst = &core->crsf_rx_buf[len];
        uint16_t n = core->hal->int_rf_recv(dst, space);
        if (n == 0) break;
        if (n > space) n = space;
        core->crsf_rx_len = (uint16_t)(len + n);
        crsf_stream_parse(core);
    }
}

/* RC_CHANNELS_PACKED (0x16): 16 x 11-bit channels, LSB first, 22-byte payload */
void ltx_crsf_pack_channels(const uint16_t ch[LTX_CRSF_CHANNELS], uint8_t out_frame[26])
{
    out_frame[0] = 0xEE;
    out_frame[1] = 24; /* type + 22 payload + crc */
    out_frame[2] = 0x16;

    uint32_t bitbuf = 0;
    uint8_t bitcnt = 0;
    uint8_t out_idx = 3;
    for (int i = 0; i < LTX_CRSF_CHANNELS; i++) {
        bitbuf |= ((uint32_t)(ch[i] & 0x07FFU)) << bitcnt;
        bitcnt += 11;
        while (bitcnt >= 8) {
            out_frame[out_idx++] = (uint8_t)(bitbuf & 0xFFU);
            bitbuf >>= 8;
            bitcnt -= 8;
        }
    }
    out_frame[25] = ltx_crc8_d5(&out_frame[2], 23);
}

/* A shorter period must take effect within one new period, not after the old one */
static void rc_set_period(ltx_core_t *core, uint32_t period_us, uint32_t now_us)
{
    ltx_rc_sched_t *s = &core->rc_sched;
    s->period_us = period_us;
    if (s->armed && (int32_t)(s->next_due_us - now_us) > (int32_t)period_us) {
        s->next_due_us = now_us + period_us;
    }
}

void ltx_rc_sync_reset(ltx_core_t *core)
{
    ltx_rc_sched_t *s = &core->rc_sched;
    s->synced = false;
    s->offset_us = 0;
    rc_set_period(core, LTX_RC_DEFAULT_PERIOD_US, ltx_micros(core));
}

/* Module rebooted, passthrough or RF off: the module no longer drives our timing */
void ltx_rc_sync_tick(ltx_core_t *core, uint32_t now_ms)
{
    if (core->rc_sched.synced && (now_ms - core->rc_sched.last_sync_ms) > LTX_RC_SYNC_TIMEOUT_MS) {
        ltx_rc_sync_reset(core);
    }
}

/* 0x3A RADIO_ID: [dest 0xEA][orig][0x10 OpenTX sync][interval i32 BE][offset i32 BE], 0.1 us.
 * Only the module we send RC frames to may steer our timing. */
void ltx_crsf_radio_id(ltx_core_t *core, const uint8_t *p, uint16_t plen)
{
    if (plen < 11U || p[0] != 0xEA || p[2] != 0x10 || !core->int_rf_active) return;

    int32_t interval_us = be_i32(&p[3]) / 10;
    int32_t offset_us = be_i32(&p[7]) / 10;
    if (interval_us <= 0 || interval_us > LTX_RC_SYNC_VALID_MAX_US) return;
    if (offset_us < -LTX_RC_SYNC_VALID_MAX_US || offset_us > LTX_RC_SYNC_VALID_MAX_US) return;

    ltx_rc_sched_t *s = &core->rc_sched;
    uint32_t period =
        (uint32_t)ltx_clamp_i32(interval_us, (int32_t)LTX_RC_MIN_PERIOD_US, (int32_t)LTX_RC_MAX_PERIOD_US);
    uint32_t now_us = ltx_micros(core);
    rc_set_period(core, period, now_us);
    s->offset_us = offset_us;
    s->synced = true;
    s->last_sync_ms = core->hal->millis();
    s->sync_count++;

    /* one phase correction per report, at most half a period */
    if (s->armed) {
        int32_t half = (int32_t)(period / 2U);
        int32_t shift = ltx_clamp_i32(LTX_RC_SYNC_PHASE_SIGN * offset_us, -half, half);
        s->next_due_us += (uint32_t)shift;
    }
}

/* ExpressLRS sends signed int8_t dBm (e.g. -55 = 0xC9); TBS CRSF sends positive magnitude
 * 1..127 (e.g. 55 -> -55 dBm). Both decode cleanly from the sign bit. */
static int8_t crsf_rssi_to_dbm(uint8_t raw)
{
    int8_t s = (int8_t)raw;
    return (s <= 0) ? s : (int8_t)(-s);
}

/* 0x14 LINK_STATISTICS, 10-byte payload: [up_rssi1][up_rssi2][up_lq][up_snr][ant][mode]
 * [tx_pwr][dn_rssi][dn_lq][dn_snr] */
void ltx_crsf_link_stats(ltx_core_t *core, const uint8_t *p)
{
    int8_t r1 = crsf_rssi_to_dbm(p[0]);
    int8_t r2 = crsf_rssi_to_dbm(p[1]);
    core->telem.active_antenna = p[4];
    core->telem.uplink_rssi1_dbm = r1;
    core->telem.uplink_rssi2_dbm = r2;
    core->telem.uplink_rssi_dbm = (p[4] == 1U && r2 != 0) ? r2 : ((r1 != 0) ? r1 : r2);
    core->telem.uplink_lq = (p[2] > 100U) ? 100U : p[2];
    core->telem.uplink_snr = (int8_t)p[3];
    core->telem.rf_mode = p[5];
    static const uint16_t pwr_lut[9] = { 0, 10, 25, 100, 500, 1000, 2000, 250, 50 };
    core->telem.tx_power_mw = (p[6] < 9U) ? pwr_lut[p[6]] : 100U;
    core->telem.downlink_rssi_dbm = crsf_rssi_to_dbm(p[7]);
    core->telem.downlink_lq = (p[8] > 100U) ? 100U : p[8];
    core->telem.downlink_snr = (int8_t)p[9];
    core->telem.connected = (core->telem.uplink_lq > 0U) ? 1 : 0;
    core->telem.seen_mask |= LTX_TELEM_SEEN_LINK;
    core->telem.rx_frames++;
    core->link_last_rx_ms = core->hal->millis();

    if (!core->telem.connected) {
        core->telem.signal_bars = 0;
    } else if (core->telem.uplink_lq >= 85U) {
        core->telem.signal_bars = 4;
    } else if (core->telem.uplink_lq >= 65U) {
        core->telem.signal_bars = 3;
    } else if (core->telem.uplink_lq >= 40U) {
        core->telem.signal_bars = 2;
    } else {
        core->telem.signal_bars = 1;
    }
}

/* 0x08 BATTERY_SENSOR, 8-byte payload: [voltage u16 0.1V][current u16 0.1A][fuel u24 mAh][remaining %] */
void ltx_crsf_battery(ltx_core_t *core, const uint8_t *p)
{
    uint16_t dv = be_u16(&p[0]);
    uint32_t mv = (uint32_t)dv * 100U;
    if (mv > 65535U) mv = 65535U;
    core->telem.rx_vbat_mv = (uint16_t)mv;
    core->telem.rx_curr_da = be_u16(&p[2]);
    core->telem.rx_fuel_mah = ((uint32_t)p[4] << 16) | ((uint32_t)p[5] << 8) | p[6];
    core->telem.rx_batt_pct = p[7];
    core->telem.seen_mask |= LTX_TELEM_SEEN_BATT;
    core->telem.rx_frames++;
}

/* 0x29 DEVICE_INFO: [dest][orig][name\0][serial u32][hw u32][sw u32][field count][param ver] */
void ltx_crsf_device_info(ltx_core_t *core, const uint8_t *p, uint16_t plen)
{
    if (plen < 3U) return;
    uint8_t orig = p[1];
    const uint8_t *name = &p[2];
    uint16_t avail = (uint16_t)(plen - 2U);
    uint16_t nlen = ltx_bounded_strlen(name, avail);
    if (nlen >= avail) return; /* name not terminated inside the frame */
    if (orig == 0xEE) {
        ltx_copy_str(core->telem.tx_module_name, sizeof(core->telem.tx_module_name), name, nlen);
    } else if (orig == 0xEC) {
        ltx_copy_str(core->telem.rx_name, sizeof(core->telem.rx_name), name, nlen);
    }

    uint16_t meta = (uint16_t)(2U + nlen + 1U);
    if (orig == core->elrs_lua.target_addr && core->elrs_lua.scan_state == LTX_ELRS_SCAN_PING &&
        (uint32_t)meta + 14U <= plen) {
        ltx_copy_str(core->elrs_lua.device_name, sizeof(core->elrs_lua.device_name), name, nlen);
        core->elrs_lua.hw_ver =
            ((uint32_t)p[meta + 4] << 24) | ((uint32_t)p[meta + 5] << 16) | ((uint32_t)p[meta + 6] << 8) | p[meta + 7];
        core->elrs_lua.sw_ver = ((uint32_t)p[meta + 8] << 24) | ((uint32_t)p[meta + 9] << 16) |
                                ((uint32_t)p[meta + 10] << 8) | p[meta + 11];
        uint8_t fcnt = p[meta + 12];
        core->elrs_field_count = fcnt;
        core->elrs_visible_count = 0;
        core->elrs_in_place = false;
        core->elrs_reload_seen_mask = 0;
        core->elrs_lua.total_fields = (fcnt > LTX_ELRS_MAX_FIELDS) ? (uint8_t)LTX_ELRS_MAX_FIELDS : fcnt;
        core->elrs_lua.loaded_fields = 0;
        core->elrs_retries = 0;
        if (fcnt > 0) {
            core->elrs_lua.scan_state = LTX_ELRS_SCAN_READ;
            core->elrs_next_field = 1;
            ltx_elrs_send_param_read(core, 1, 0);
        } else {
            ltx_elrs_scan_finish(core, LTX_ELRS_SCAN_READY);
        }
    }
}

/* Link statistics expire without a fresh 0x14. A module silent this long may have rebooted (WiFi exit,
 * brown-out) and forgotten the Receiver ID. */
void ltx_link_timeout_tick(ltx_core_t *core, uint32_t now_ms)
{
    if (core->telem.connected && (now_ms - core->link_last_rx_ms) > LTX_LINK_TIMEOUT_MS) {
        ltx_reset_link(core);
    }
    if (core->int_rf_active && (now_ms - core->int_rf_last_rx_ms) >= LTX_ELRS_QUIET_MS) core->elrs_id_pending = true;
}
