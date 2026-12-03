/**
 * @file litetxEngine.ts
 * @brief MSP / MSPv2 Binary Protocol & Struct Serializer for LiteTX v1.0.0
 *        Packs/unpacks exact C #pragma pack(push,1) structs from litetx_core.h & litetx_msp.c
 *        to communicate directly with the LiteTX firmware over USB VCP (WebSerial).
 */

export const LTX_MAX_MODELS = 10;
export const LTX_T8L_CHANNELS = 16;
export const LTX_MAX_INPUTS = 16;
export const LTX_MAX_MIXES = 24;
export const LTX_MAX_LOGICAL_SW = 8;
export const LTX_MAX_SPECIAL_FN = 8;
export const LTX_MAX_CURVES = 8;
export const LTX_GLOBAL_SIZE = 94; // sizeof(ltx_global_t)
export const LTX_MODEL_SIZE = 708; // sizeof(ltx_model_t)

/* MSP / MSPv2 Command IDs */
export const MSP_FC_VERSION = 3; // reply [major, minor, patch]
export const MSP_BOARD_INFO = 4; // reply [boardId 4B, hwRev u16, caps u16, nameLen u8, targetName...]
export const MSP2_LTX_STATUS = 0x4c01;
export const MSP2_LTX_GET_GLOBAL = 0x4c02;
export const MSP2_LTX_SET_GLOBAL = 0x4c03;
export const MSP2_LTX_GET_MODEL = 0x4c04;
export const MSP2_LTX_SET_MODEL = 0x4c05;
export const MSP2_LTX_GET_MODEL_LIST = 0x4c06;
export const MSP2_LTX_SELECT_MODEL = 0x4c07;
export const MSP2_LTX_RESET_MODEL = 0x4c08;
export const MSP2_LTX_CALIBRATE = 0x4c09;
export const MSP2_LTX_ELRS_CMD = 0x4c0a;
export const MSP2_LTX_PASSTHROUGH = 0x4c0b;
export const MSP2_LTX_ENTER_DFU = 0x4c0c;
export const MSP2_LTX_ELRS_LUA_RELOAD = 0x4c0d;
export const MSP2_LTX_ELRS_LUA_READ = 0x4c0e;
export const MSP2_LTX_ELRS_LUA_WRITE = 0x4c0f;
export const MSP2_LTX_SAVE_FLASH = 0x4c11;
export const MSP2_LTX_FINDER = 0x4c12; // [on]: start / stop the ELRS Finder
export const MSP2_LTX_TELEMETRY = 0x4c13; // [clear?]: read (or clear) CRSF telemetry sensors
export const MSP2_LTX_FORCE_RF = 0x4c14; // [on]: RAM-only recovery override (resets on power-off)

export const LTX_TELEM_SIZE = 109; // sizeof(ltx_telem_state_t)
export const TELEM_SEEN_LINK = 0x01;
export const TELEM_SEEN_BATT = 0x02;
export const TELEM_SEEN_GPS = 0x04;
export const TELEM_SEEN_VARIO = 0x08;
export const TELEM_SEEN_BARO = 0x10;
export const TELEM_SEEN_ATTITUDE = 0x20;
export const TELEM_SEEN_FM = 0x40;

export interface LtxTelemetry {
  connected: boolean;
  seenMask: number;
  signalBars: number;
  activeAntenna: number;
  uplinkRssiDbm: number;
  uplinkRssi1Dbm: number;
  uplinkRssi2Dbm: number;
  uplinkLq: number;
  uplinkSnr: number;
  rfMode: number;
  txPowerMw: number;
  downlinkRssiDbm: number;
  downlinkLq: number;
  downlinkSnr: number;
  rxVbatMv: number;
  rxCurrDa: number;
  rxFuelMah: number;
  rxBattPct: number;
  gpsLatE7: number;
  gpsLonE7: number;
  gpsGspdDkmh: number;
  gpsHdgCdeg: number;
  gpsAltM: number;
  gpsSats: number;
  baroAltDm: number;
  vspdCms: number;
  pitchMrad10: number;
  rollMrad10: number;
  yawMrad10: number;
  flightMode: string;
  txModuleName: string;
  rxName: string;
  rxFrames: number;
}

export interface LtxElrsField {
  fieldId: number;
  parentId: number;
  dataType: number; // 0x00=UINT8, 0x01=INT8, 0x09=Selection, 0x0B=Folder, 0x0C=Info, 0x0D=Command
  value: number;
  minVal: number;
  maxVal: number;
  defaultVal: number;
  name: string;
  options: string[];
  rawOptions: string;
  unit: string;
}

export interface LtxElrsLuaState {
  targetAddr: number; // 0xEE=TX, 0xEC=RX
  scanState: number; // 0=Idle, 1=Ping, 2=Reading, 3=Ready, 4=Failed (no answer after 5 retries)
  totalFields: number;
  loadedFields: number;
  deviceName: string;
  hwVer: number;
  swVer: number;
  fields: LtxElrsField[];
}

export interface LtxLiveStatus {
  powerState: number; // 0=OFF,1=TURNING_ON,2=RUNNING,3=TURNING_OFF,4=CALIBRATING,5=PASSTHROUGH
  usbMode: number; // 0=OFF,1=HID,2=VCP
  powerLedCountdown: number; // 0..4
  activeModelIdx: number; // 0..9
  activeModelName: string;
  vbatMv: number;
  vbatPct: number;
  charging: boolean;
  signalConnected: boolean;
  signalBars: number; // 0..4
  uplinkRssiDbm: number;
  uplinkLq: number;
  uplinkSnr: number;
  txPowerMw: number;
  intRfActive: boolean;
  rfForceOn: boolean;
  leds: number[]; // 6 LEDs
  swState: number[]; // 5 switches (SA..SE)
  btnMDown: boolean;
  btnPwrDown: boolean;
  trims: number[]; // 4 trims
  adcFiltered: number[]; // 5 axes
  chPwmUs: number[]; // 16 channels (988..2012 us)
  chPct: number[]; // 16 channels (-125..+125 %)
  buzzerFreqHz: number;
  ramStateDirty: boolean;
  flashWriteCount: number;
  warnings: number; // LTX_WARN_* bits
  finderActive: boolean;
  finderStrength: number; // 0..100
  finderKind: number; // 0 none, 1 RSSI, 2 SNR, 3 LQ
  finderAvgDbm: number; // smoothed signal
  lastBeepReason: number; // LTX_BEEP_SRC_*
  resetReason: number; // LTX_RESET_* captured at boot
}

export interface CalibAxis {
  minAdc: number;
  midAdc: number;
  maxAdc: number;
  deadband: number;
  inverted: boolean;
}

export interface LtxSavedGps {
  valid: boolean;
  latE7: number;
  lonE7: number;
  altM: number;
  sats: number;
}

export interface LtxGlobalConfig {
  activeModelIdx: number;
  dfuBootFlag: number;
  ledMode: number; // 0=Battery,1=Signal,2=Model
  rfOff: boolean; // internal ELRS off. Global: ELRS keeps one set of settings, not one per model
  calib: CalibAxis[];
  adcWindowSize: number;
  adcHysteresis: number;
  adcTrimExtremes: boolean;
  buzzerEnabled: boolean;
  buzzerVolume: number;
  keyBeep: boolean;
  switchBeep: boolean;
  mixMidtoneBeep: boolean;
  linkToneBeep: boolean;
  defaultFreqHz: number;
  lowVbatMv: number;
  mShortClick: number;
  mDoubleClick: number;
  mLongHold: number;
  pwrShortClick: number;
  pwrDoubleClick: number;
  comboMPlusPwr: number;
  powerHoldMs: number;
  mHoldMs: number;
  vbatScaleMv: number;
  /* Warning beeps + ELRS Finder (ltx_alarm_cfg_t, offset 74; 79..81 reserved) */
  lowbatBeeps: number;
  lowbatIntervalS: number;
  rfLinkBeeps: number; // RF link lost / back, same count for both
  finderFarDbm: number; // -120..-50
  finderNearDbm: number; // -90..-20
  /* Last captured GPS coordinates (ltx_saved_gps_t, offset 82..93) */
  savedGps: LtxSavedGps;
}

export interface LtxInputLine {
  destInput: number;
  src: number;
  weight: number;
  offset: number;
  expo: number;
  curveIdx: number;
  sw: number;
  trimEn: boolean;
}

export interface LtxMixLine {
  destCh: number;
  src: number;
  weight: number;
  offset: number;
  expo: number;
  curveIdx: number;
  sw: number;
  mltpx: number; // 0=ADD,1=MUL,2=REP
  slowUp: number;
  slowDown: number;
  midtoneBeep: boolean;
}

export interface LtxOutputCh {
  subtrim: number; // -500..+500 (0.1% units)
  minPct: number;
  maxPct: number;
  inverted: boolean;
  failsafePct: number;
}

/* C ltx_logical_sw_t (6 bytes, model offset 604) */
export interface LtxLogicalSw {
  func: number; // 0 None, 1 a>x, 2 a<x, 3 |a|>x, 4 AND, 5 OR, 6 XOR, 7 Sticky, 8 a~x, 9 a!~x
  v1: number; // comparisons: source id (incl. telemetry 41..58) | AND/OR/XOR/Sticky: switch condition
  v2: number; // comparisons: threshold (raw units per source) | switch condition (Sticky: reset)
  andSw: number; // extra condition that must also be on (ignored by Sticky)
  delayDs: number; // 0.1 s hold before turning on (0 = instant, ignored by Sticky)
}

/* C ltx_special_fn_t (6 bytes, model offset 652) */
export interface LtxSpecialFn {
  sw: number; // ltx_switch_cond_t
  func: number; // 0 None, 1 Override CH, 2 Play Beep, 3 RF Power, 4 Reset Trims, 5 ELRS Finder, 6 Radio Action
  param1: number; // Override: channel 0..15 | Beep: 1 single, 3 double, 4 alarm | RF: 0 off, 1 on
  param2: number; // Override: value -125..125 % | Beep: repeat interval 0..60 s (0 = once)
}

export interface LtxModelConfig {
  name: string;
  modelId: number;
  stickMode: number;
  switchCfg: number[];
  savedSwState: number[];
  trims: number[];
  crsfModelId: number; // 0..63: CRSF Receiver / Model ID
  curves: number[][];
  inputs: LtxInputLine[];
  mixes: LtxMixLine[];
  outputs: LtxOutputCh[];
  logicalSws: LtxLogicalSw[];
  specialFns: LtxSpecialFn[];
  thrWarning: boolean; // startup: throttle must be at its idle position
  thrWarnSrc: number; // 0 = THR stick, 1..16 = CH1..CH16 output
  thrWarnPos: number; // idle position % (-100..100)
  swWarning: number[]; // startup: 0 = off, else required switch state + 1
  rawBytes: Uint8Array; // Full 708-byte C ltx_model_t struct buffer
}

/* CRC8 DVB-S2 (0xD5) */
export function crc8DvbS2(data: Uint8Array): number {
  let crc = 0;
  for (let i = 0; i < data.length; i++) {
    crc ^= data[i];
    for (let b = 0; b < 8; b++) {
      crc = crc & 0x80 ? ((crc << 1) ^ 0xd5) & 0xff : (crc << 1) & 0xff;
    }
  }
  return crc;
}

export function buildMspV2Request(cmd: number, payload: Uint8Array = new Uint8Array(0)): Uint8Array {
  const frame = new Uint8Array(9 + payload.length);
  frame[0] = 0x24; // '$'
  frame[1] = 0x58; // 'X'
  frame[2] = 0x3c; // '<'
  frame[3] = 0;
  frame[4] = cmd & 0xff;
  frame[5] = (cmd >> 8) & 0xff;
  frame[6] = payload.length & 0xff;
  frame[7] = (payload.length >> 8) & 0xff;
  frame.set(payload, 8);
  frame[8 + payload.length] = crc8DvbS2(frame.subarray(3, 8 + payload.length));
  return frame;
}

export interface MspV2Frame {
  ok: boolean;
  cmd: number;
  payload: Uint8Array;
}

export interface MspV2ExtractResult {
  frame: MspV2Frame | null;
  consumed: number;
}

const MSP_MAX_PAYLOAD_LEN = 3072;

export function extractMspV2Frame(buf: Uint8Array): MspV2ExtractResult {
  let start = 0;
  while (start < buf.length) {
    if (buf[start] !== 0x24) {
      start++;
      continue;
    }
    if (start + 1 >= buf.length) {
      return { frame: null, consumed: start };
    }
    if (buf[start + 1] !== 0x58) {
      start++;
      continue;
    }
    if (start + 2 >= buf.length) {
      return { frame: null, consumed: start };
    }
    const dir = buf[start + 2];
    if (dir !== 0x3e && dir !== 0x21) {
      start++;
      continue;
    }
    if (buf.length - start < 9) {
      return { frame: null, consumed: start };
    }
    const cmd = buf[start + 4] | (buf[start + 5] << 8);
    const plen = buf[start + 6] | (buf[start + 7] << 8);
    if (plen > MSP_MAX_PAYLOAD_LEN) {
      start++;
      continue;
    }
    const frameLen = 9 + plen;
    if (buf.length - start < frameLen) {
      return { frame: null, consumed: start };
    }
    const expectedCrc = crc8DvbS2(buf.subarray(start + 3, start + 8 + plen));
    if (expectedCrc !== buf[start + 8 + plen]) {
      start++;
      continue;
    }
    const payload = buf.slice(start + 8, start + 8 + plen);
    return {
      frame: { ok: dir === 0x3e, cmd, payload },
      consumed: start + frameLen,
    };
  }
  return { frame: null, consumed: buf.length };
}

function readCString(bytes: Uint8Array, offset: number, maxLen: number): string {
  let end = offset;
  const limit = Math.min(bytes.length, offset + maxLen);
  while (end < limit && bytes[end] !== 0) end++;
  return new TextDecoder().decode(bytes.subarray(offset, end));
}

function writeCString(bytes: Uint8Array, offset: number, maxLen: number, str: string): void {
  bytes.fill(0, offset, offset + maxLen);
  if (maxLen <= 1) return;
  const enc = new TextEncoder().encode(str);
  let len = Math.min(enc.length, maxLen - 1);
  if (len < enc.length) {
    // Do not split a multi-byte UTF-8 sequence (back up past continuation bytes 0x80..0xBF)
    while (len > 0 && (enc[len] & 0xc0) === 0x80) {
      len--;
    }
  }
  bytes.set(enc.subarray(0, len), offset);
  bytes[offset + maxLen - 1] = 0;
}

/* Unpack 140-byte C ltx_msp_status_payload_t (older firmware may send fewer bytes) */
export function unpackStatusPayload(p: Uint8Array): LtxLiveStatus {
  const dv = new DataView(p.buffer, p.byteOffset, p.byteLength);
  const leds = Array.from({ length: 6 }, (_, i) => p[33 + i]);
  const swState = Array.from({ length: 5 }, (_, i) => p[39 + i]);
  const trims = Array.from({ length: 4 }, (_, i) => dv.getInt16(46 + i * 2, true));
  const adcFiltered = Array.from({ length: 5 }, (_, i) => dv.getUint16(54 + i * 2, true));
  const chPwmUs = Array.from({ length: LTX_T8L_CHANNELS }, (_, i) => dv.getUint16(64 + i * 2, true));
  const chPct = Array.from({ length: LTX_T8L_CHANNELS }, (_, i) => Math.round(dv.getInt16(96 + i * 2, true) / 10));

  return {
    powerState: p[0],
    usbMode: p[1],
    powerLedCountdown: p[2],
    activeModelIdx: p[3],
    activeModelName: readCString(p, 4, 16),
    vbatMv: dv.getUint16(20, true),
    vbatPct: p[22],
    charging: p[23] !== 0,
    signalConnected: p[24] !== 0,
    signalBars: p[25],
    uplinkRssiDbm: dv.getInt8(26),
    uplinkLq: p[27],
    uplinkSnr: dv.getInt8(28),
    txPowerMw: dv.getUint16(29, true),
    intRfActive: p[31] !== 0,
    rfForceOn: p[32] !== 0,
    leds,
    swState,
    btnMDown: p[44] !== 0,
    btnPwrDown: p[45] !== 0,
    trims,
    adcFiltered,
    chPwmUs,
    chPct,
    buzzerFreqHz: dv.getUint16(128, true),
    ramStateDirty: p[130] !== 0,
    flashWriteCount: dv.getUint32(131, true),
    warnings: p.length > 135 ? p[135] : 0,
    finderActive: p.length > 136 && p[136] !== 0,
    finderStrength: p.length > 137 ? p[137] : 0,
    finderKind: p.length > 138 ? p[138] : 0,
    finderAvgDbm: p.length > 139 ? (p[139] << 24) >> 24 : 0,
    lastBeepReason: p.length > 140 ? p[140] : 0,
    resetReason: p.length > 141 ? p[141] : 0,
  };
}

/* Unpack 82-byte C ltx_global_t */
export function unpackGlobalConfig(p: Uint8Array): LtxGlobalConfig {
  const dv = new DataView(p.buffer, p.byteOffset, p.byteLength);
  const calib: CalibAxis[] = [];
  for (let i = 0; i < 5; i++) {
    const base = 4 + i * 8;
    calib.push({
      minAdc: dv.getUint16(base, true),
      midAdc: dv.getUint16(base + 2, true),
      maxAdc: dv.getUint16(base + 4, true),
      deadband: p[base + 6],
      inverted: p[base + 7] !== 0,
    });
  }
  return {
    activeModelIdx: p[0],
    dfuBootFlag: p[1],
    ledMode: p[2],
    rfOff: p[3] !== 0,
    calib,
    adcWindowSize: p[44],
    adcHysteresis: p[45],
    adcTrimExtremes: p[46] !== 0,
    buzzerEnabled: p[48] !== 0,
    buzzerVolume: p[49],
    keyBeep: p[50] !== 0,
    switchBeep: p[51] !== 0,
    mixMidtoneBeep: p[52] !== 0,
    linkToneBeep: p[53] !== 0,
    defaultFreqHz: dv.getUint16(54, true),
    lowVbatMv: dv.getUint16(58, true),
    mShortClick: p[62],
    mDoubleClick: p[63],
    mLongHold: p[64],
    pwrShortClick: p[65],
    pwrDoubleClick: p[66],
    comboMPlusPwr: p[67],
    powerHoldMs: dv.getUint16(68, true),
    mHoldMs: dv.getUint16(70, true) || 2000,
    vbatScaleMv: dv.getUint16(72, true),
    lowbatBeeps: p[74],
    lowbatIntervalS: p[75],
    rfLinkBeeps: p[76],
    finderFarDbm: (p[77] << 24) >> 24,
    finderNearDbm: (p[78] << 24) >> 24,
    savedGps:
      p.length >= LTX_GLOBAL_SIZE
        ? {
            valid: p[82] !== 0,
            latE7: dv.getInt32(83, true),
            lonE7: dv.getInt32(87, true),
            altM: dv.getInt16(91, true),
            sats: p[93],
          }
        : { valid: false, latE7: 0, lonE7: 0, altM: 0, sats: 0 },
  };
}

/* Pack 94-byte C ltx_global_t */
export function packGlobalConfig(g: LtxGlobalConfig): Uint8Array {
  const buf = new Uint8Array(LTX_GLOBAL_SIZE);
  const dv = new DataView(buf.buffer);
  buf[0] = g.activeModelIdx;
  buf[1] = g.dfuBootFlag;
  buf[2] = g.ledMode;
  buf[3] = g.rfOff ? 1 : 0;
  for (let i = 0; i < 5; i++) {
    const base = 4 + i * 8;
    const c = g.calib[i];
    dv.setUint16(base, c.minAdc, true);
    dv.setUint16(base + 2, c.midAdc, true);
    dv.setUint16(base + 4, c.maxAdc, true);
    buf[base + 6] = c.deadband;
    buf[base + 7] = c.inverted ? 1 : 0;
  }
  buf[44] = g.adcWindowSize;
  buf[45] = g.adcHysteresis;
  buf[46] = g.adcTrimExtremes ? 1 : 0;
  buf[48] = g.buzzerEnabled ? 1 : 0;
  buf[49] = g.buzzerVolume;
  buf[50] = g.keyBeep ? 1 : 0;
  buf[51] = g.switchBeep ? 1 : 0;
  buf[52] = g.mixMidtoneBeep ? 1 : 0;
  buf[53] = g.linkToneBeep ? 1 : 0;
  dv.setUint16(54, g.defaultFreqHz, true);
  dv.setUint16(58, g.lowVbatMv, true);
  buf[62] = g.mShortClick;
  buf[63] = g.mDoubleClick;
  buf[64] = g.mLongHold;
  buf[65] = g.pwrShortClick;
  buf[66] = g.pwrDoubleClick;
  buf[67] = g.comboMPlusPwr;
  dv.setUint16(68, g.powerHoldMs, true);
  dv.setUint16(70, g.mHoldMs || 2000, true);
  dv.setUint16(72, g.vbatScaleMv, true);
  buf[74] = g.lowbatBeeps;
  buf[75] = g.lowbatIntervalS;
  buf[76] = g.rfLinkBeeps;
  buf[77] = g.finderFarDbm & 0xff;
  buf[78] = g.finderNearDbm & 0xff;
  buf[82] = g.savedGps.valid ? 1 : 0;
  dv.setInt32(83, g.savedGps.latE7, true);
  dv.setInt32(87, g.savedGps.lonE7, true);
  dv.setInt16(91, g.savedGps.altM, true);
  buf[93] = g.savedGps.sats & 0xff;
  return buf;
}

/* Unpack 708-byte C ltx_model_t */
export function unpackModelConfig(p: Uint8Array): LtxModelConfig {
  const raw = new Uint8Array(LTX_MODEL_SIZE);
  raw.set(p.subarray(0, LTX_MODEL_SIZE));
  const dv = new DataView(raw.buffer, raw.byteOffset, raw.byteLength);

  const curves: number[][] = [];
  for (let c = 0; c < LTX_MAX_CURVES; c++) {
    curves.push(Array.from({ length: 5 }, (_, pt) => dv.getInt8(52 + c * 5 + pt)));
  }

  const inputs: LtxInputLine[] = [];
  for (let i = 0; i < LTX_MAX_INPUTS; i++) {
    const b = 92 + i * 8;
    inputs.push({
      destInput: raw[b],
      src: raw[b + 1],
      weight: dv.getInt8(b + 2),
      offset: dv.getInt8(b + 3),
      expo: dv.getInt8(b + 4),
      curveIdx: raw[b + 5],
      sw: raw[b + 6],
      trimEn: raw[b + 7] !== 0,
    });
  }

  const mixes: LtxMixLine[] = [];
  for (let i = 0; i < LTX_MAX_MIXES; i++) {
    const b = 220 + i * 12;
    mixes.push({
      destCh: raw[b],
      src: raw[b + 1],
      weight: dv.getInt8(b + 2),
      offset: dv.getInt8(b + 3),
      expo: dv.getInt8(b + 4),
      curveIdx: raw[b + 5],
      sw: raw[b + 6],
      mltpx: raw[b + 7],
      slowUp: raw[b + 8],
      slowDown: raw[b + 9],
      midtoneBeep: raw[b + 10] !== 0,
    });
  }

  const outputs: LtxOutputCh[] = [];
  for (let i = 0; i < LTX_T8L_CHANNELS; i++) {
    const b = 508 + i * 6;
    outputs.push({
      subtrim: dv.getInt16(b, true),
      minPct: dv.getInt8(b + 2),
      maxPct: dv.getInt8(b + 3),
      inverted: raw[b + 4] !== 0,
      failsafePct: dv.getInt8(b + 5),
    });
  }

  const logicalSws: LtxLogicalSw[] = [];
  for (let i = 0; i < LTX_MAX_LOGICAL_SW; i++) {
    const b = 604 + i * 6;
    logicalSws.push({
      func: raw[b],
      v1: raw[b + 1],
      v2: dv.getInt16(b + 2, true),
      andSw: raw[b + 4],
      delayDs: raw[b + 5],
    });
  }

  const specialFns: LtxSpecialFn[] = [];
  for (let i = 0; i < LTX_MAX_SPECIAL_FN; i++) {
    const b = 652 + i * 6;
    specialFns.push({
      sw: raw[b],
      func: raw[b + 1],
      param1: dv.getInt16(b + 2, true),
      param2: dv.getInt16(b + 4, true),
    });
  }

  return {
    name: readCString(raw, 0, 16),
    modelId: raw[16],
    stickMode: raw[17],
    switchCfg: Array.from({ length: 5 }, (_, i) => raw[18 + i]),
    savedSwState: Array.from({ length: 5 }, (_, i) => raw[23 + i]),
    trims: Array.from({ length: 4 }, (_, i) => dv.getInt16(28 + i * 2, true)),
    crsfModelId: raw[36],
    curves,
    inputs,
    mixes,
    outputs,
    logicalSws,
    specialFns,
    thrWarning: raw[700] !== 0,
    thrWarnSrc: raw[706],
    thrWarnPos: raw[700] === 2 ? (raw[707] << 24) >> 24 : -90, // 1 = <= -90 %
    swWarning: Array.from({ length: 5 }, (_, i) => raw[701 + i]),
    rawBytes: raw,
  };
}

/* Pack 708-byte C ltx_model_t */
export function packModelConfig(m: LtxModelConfig): Uint8Array {
  const buf = new Uint8Array(LTX_MODEL_SIZE);
  buf.set(m.rawBytes.subarray(0, LTX_MODEL_SIZE));
  const dv = new DataView(buf.buffer, buf.byteOffset, buf.byteLength);

  writeCString(buf, 0, 16, m.name);
  buf[16] = m.modelId;
  buf[17] = m.stickMode;
  for (let i = 0; i < 5; i++) {
    buf[18 + i] = m.switchCfg[i];
    buf[23 + i] = m.savedSwState[i];
  }
  for (let i = 0; i < 4; i++) {
    dv.setInt16(28 + i * 2, m.trims[i], true);
  }

  buf[36] = m.crsfModelId & 0xff;
  /* 37..51 unused, left 0 */

  for (let c = 0; c < LTX_MAX_CURVES; c++) {
    for (let pt = 0; pt < 5; pt++) {
      dv.setInt8(52 + c * 5 + pt, m.curves[c][pt]);
    }
  }

  for (let i = 0; i < LTX_MAX_INPUTS; i++) {
    const b = 92 + i * 8;
    const inp = m.inputs[i];
    buf[b] = inp.destInput;
    buf[b + 1] = inp.src;
    dv.setInt8(b + 2, inp.weight);
    dv.setInt8(b + 3, inp.offset);
    dv.setInt8(b + 4, inp.expo);
    buf[b + 5] = inp.curveIdx;
    buf[b + 6] = inp.sw;
    buf[b + 7] = inp.trimEn ? 1 : 0;
  }

  for (let i = 0; i < LTX_MAX_MIXES; i++) {
    const b = 220 + i * 12;
    const mx = m.mixes[i];
    buf[b] = mx.destCh;
    buf[b + 1] = mx.src;
    dv.setInt8(b + 2, mx.weight);
    dv.setInt8(b + 3, mx.offset);
    dv.setInt8(b + 4, mx.expo);
    buf[b + 5] = mx.curveIdx;
    buf[b + 6] = mx.sw;
    buf[b + 7] = mx.mltpx;
    buf[b + 8] = mx.slowUp;
    buf[b + 9] = mx.slowDown;
    buf[b + 10] = mx.midtoneBeep ? 1 : 0;
  }

  for (let i = 0; i < LTX_T8L_CHANNELS; i++) {
    const b = 508 + i * 6;
    const out = m.outputs[i];
    dv.setInt16(b, out.subtrim, true);
    dv.setInt8(b + 2, out.minPct);
    dv.setInt8(b + 3, out.maxPct);
    buf[b + 4] = out.inverted ? 1 : 0;
    dv.setInt8(b + 5, out.failsafePct);
  }

  for (let i = 0; i < LTX_MAX_LOGICAL_SW; i++) {
    const b = 604 + i * 6;
    const ls = m.logicalSws[i];
    buf[b] = ls.func;
    buf[b + 1] = ls.v1;
    dv.setInt16(b + 2, ls.v2, true);
    buf[b + 4] = ls.andSw;
    buf[b + 5] = ls.delayDs & 0xff;
  }

  for (let i = 0; i < LTX_MAX_SPECIAL_FN; i++) {
    const b = 652 + i * 6;
    const sf = m.specialFns[i];
    buf[b] = sf.sw;
    buf[b + 1] = sf.func;
    dv.setInt16(b + 2, sf.param1, true);
    dv.setInt16(b + 4, sf.param2, true);
  }

  buf[700] = !m.thrWarning ? 0 : m.thrWarnPos === -90 ? 1 : 2;
  buf[706] = m.thrWarnSrc;
  buf[707] = m.thrWarnPos & 0xff;
  for (let i = 0; i < 5; i++) buf[701 + i] = m.swWarning[i];

  return buf;
}

/* Unpack 162-byte Model List (active_idx, count, 10 x 16-byte names) */
export function unpackModelList(p: Uint8Array): { activeIdx: number; names: string[] } {
  const activeIdx = p.length > 0 ? p[0] : 0;
  const count = p.length >= 2 ? Math.min(LTX_MAX_MODELS, p[1] || LTX_MAX_MODELS, Math.floor((p.length - 2) / 16)) : 0;
  const names: string[] = [];
  for (let i = 0; i < count; i++) {
    names.push(readCString(p, 2 + i * 16, 16) || `MODEL ${i + 1}`);
  }
  return { activeIdx, names };
}

/* Unpack 2150-byte C ltx_elrs_lua_state_t (Dynamic CRSF 0x29 / 0x2B Parameter Tree) */
/* Human-readable ELRS parameter discovery state (firmware scan_state) */
export const ELRS_SCAN_FAILED = 4;
export function elrsScanStateLabel(s: number): string {
  switch (s) {
    case 0:
      return 'Idle';
    case 1:
      return 'Pinging module...';
    case 2:
      return 'Reading parameters...';
    case 3:
      return 'Ready';
    case ELRS_SCAN_FAILED:
      return 'Module not responding';
    default:
      return `State ${s}`;
  }
}

export function formatElrsSwVer(swVer: number): string {
  if (!swVer) return '';
  // ExpressLRS CRSF::VersionStrToU32 encodes "M.m.p" as 0x00MMmmpp; fallback for 0xMMmmpp00 devices
  const b3 = (swVer >>> 24) & 0xff;
  const b2 = (swVer >>> 16) & 0xff;
  const b1 = (swVer >>> 8) & 0xff;
  const b0 = swVer & 0xff;
  return b3 === 0 ? `v${b2}.${b1}.${b0}` : `v${b3}.${b2}.${b1}`;
}

export function elrsMajorVer(swVer?: number): number {
  if (!swVer) return 0;
  const b3 = (swVer >>> 24) & 0xff;
  return b3 === 0 ? (swVer >>> 16) & 0xff : b3;
}

const ELRS_RFMD_V3: Record<number, string> = {
  1: '25Hz',
  2: '50Hz',
  3: '100Hz',
  4: '100HzFull',
  5: '150Hz',
  6: '200Hz',
  7: '250Hz',
  8: '333HzFull',
  9: '500Hz',
  10: 'D250',
  11: 'D500',
  12: 'F500',
  13: 'F1000',
  14: 'D50',
  15: '200HzFull',
  16: 'DK500',
  17: 'K1000',
  18: '9K1000',
  19: 'K1000Full',
};

const ELRS_RFMD_V4: Record<number, string> = {
  0: '25Hz',
  1: '50Hz',
  2: '100Hz',
  3: '100HzFull',
  4: '150Hz',
  5: '200Hz',
  6: '200HzFull',
  7: '250Hz',
  8: '333HzFull',
  9: '500Hz',
  10: 'D50',
  11: 'K1000Full',
  20: '25Hz',
  21: '50Hz',
  22: '100Hz',
  23: '100HzFull',
  24: '150Hz',
  25: '200Hz',
  26: '200HzFull',
  27: '250Hz',
  28: '333HzFull',
  29: '500Hz',
  30: 'D250',
  31: 'D500',
  32: 'F500',
  33: 'F1000',
  34: 'DK250',
  35: 'DK500',
  36: 'K1000',
  100: 'X100Full',
  101: 'X150',
};

export function formatElrsRfMode(rfMode: number, swVer?: number): string {
  const maj = elrsMajorVer(swVer);
  const name = maj >= 4 ? ELRS_RFMD_V4[rfMode] : maj === 3 ? ELRS_RFMD_V3[rfMode] : undefined;
  return name ?? String(rfMode);
}

export function unpackElrsLuaState(p: Uint8Array): LtxElrsLuaState {
  const dv = new DataView(p.buffer, p.byteOffset, p.byteLength);
  const targetAddr = p[0];
  const scanState = p[1];
  const totalFields = p[2];
  const loadedFields = p[3];
  const deviceName = readCString(p, 4, 24);
  const hwVer = dv.getUint32(28, true);
  const swVer = dv.getUint32(32, true);
  const fields: LtxElrsField[] = [];

  const maxFields = Math.floor((p.length - 36) / 151);
  for (let i = 0; i < totalFields && i < maxFields; i++) {
    const b = 36 + i * 151;
    if (b + 151 > p.length) break;
    const fieldId = p[b];
    if (fieldId === 0) continue;
    const parentId = p[b + 1];
    const dataType = p[b + 2];
    const isSigned = dataType === 0x01; // CRSF_PARAM_INT8
    let value = isSigned ? dv.getInt8(b + 3) : p[b + 3];
    let minVal = isSigned ? dv.getInt8(b + 4) : p[b + 4];
    let maxVal = isSigned ? dv.getInt8(b + 5) : p[b + 5];
    let defaultVal = isSigned ? dv.getInt8(b + 6) : p[b + 6];
    const name = readCString(p, b + 7, 24);
    const rawOptions = readCString(p, b + 31, 112);
    const unit = readCString(p, b + 143, 8);
    let options: string[] = [];

    if (dataType === 0x02 || dataType === 0x03) {
      // UINT16 / INT16 values encoded as "val;min;max;def" in options
      const parts = rawOptions.split(';').map((s) => Number(s));
      if (parts.length >= 4 && parts.every((n) => Number.isFinite(n))) {
        value = parts[0];
        minVal = parts[1];
        maxVal = parts[2];
        defaultVal = parts[3];
      }
    } else if (rawOptions) {
      options = rawOptions.split(';').map((s) => s.replace(/\u00c0/g, '↑').replace(/\u00c1/g, '↓'));
    }

    fields.push({
      fieldId,
      parentId,
      dataType,
      value,
      minVal,
      maxVal,
      defaultVal,
      name,
      options,
      rawOptions,
      unit,
    });
  }

  return {
    targetAddr,
    scanState,
    totalFields,
    loadedFields,
    deviceName,
    hwVer,
    swVer,
    fields,
  };
}

/* MSP status `warnings` bits (C LTX_WARN_*) */
export const WARN_THROTTLE = 0x01;
export const WARN_SWITCH = 0x02;
export const WARN_LOW_BATTERY = 0x04;
export const WARN_RF_LOST = 0x08;

/* MSP status `lastBeepReason` (C LTX_BEEP_SRC_*) */
const BEEP_REASON_LABELS: Record<number, string> = {
  1: 'System',
  2: 'Startup Warning',
  3: 'Low Battery',
  4: 'RF Link',
  5: 'ELRS Finder',
  6: 'Mix Midtone',
  7: 'Trim Key',
  8: 'Switch',
  9: 'Button',
  10: 'Special Fn',
  11: 'ELRS',
  12: 'ELRS Error',
  13: 'Calibration',
};

export function beepReasonLabel(code: number): string {
  return BEEP_REASON_LABELS[code] ?? '';
}

/* MSP status `resetReason` (C LTX_RESET_*) */
const RESET_REASON_LABELS: Record<number, string> = {
  0: 'Unknown',
  1: 'Power-On',
  2: 'Brownout (BOR)',
  3: 'Reset Pin',
  4: 'Software Reboot',
  5: 'Watchdog (IWDG)',
  6: 'Watchdog (WWDG)',
  7: 'Low-Power Reset',
  8: 'CPU Fault',
};

export function resetReasonLabel(code: number): string {
  return RESET_REASON_LABELS[code] ?? `Code ${code}`;
}

export function isAbnormalReset(code: number): boolean {
  return code === 2 || code === 5 || code === 6 || code === 7 || code === 8;
}

export function unpackTelemetry(payload: Uint8Array): LtxTelemetry {
  const dv = new DataView(payload.buffer, payload.byteOffset, payload.byteLength);
  let off = 0;
  const connected = dv.getUint8(off++) !== 0;
  const seenMask = dv.getUint8(off++);
  const signalBars = dv.getUint8(off++);
  const activeAntenna = dv.getUint8(off++);
  const uplinkRssiDbm = dv.getInt8(off++);
  const uplinkRssi1Dbm = dv.getInt8(off++);
  const uplinkRssi2Dbm = dv.getInt8(off++);
  const uplinkLq = dv.getUint8(off++);
  const uplinkSnr = dv.getInt8(off++);
  const rfMode = dv.getUint8(off++);
  const txPowerMw = dv.getUint16(off, true);
  off += 2;
  const downlinkRssiDbm = dv.getInt8(off++);
  const downlinkLq = dv.getUint8(off++);
  const downlinkSnr = dv.getInt8(off++);
  const rxVbatMv = dv.getUint16(off, true);
  off += 2;
  const rxCurrDa = dv.getUint16(off, true);
  off += 2;
  const rxFuelMah = dv.getUint32(off, true);
  off += 4;
  const rxBattPct = dv.getUint8(off++);
  const gpsLatE7 = dv.getInt32(off, true);
  off += 4;
  const gpsLonE7 = dv.getInt32(off, true);
  off += 4;
  const gpsGspdDkmh = dv.getUint16(off, true);
  off += 2;
  const gpsHdgCdeg = dv.getUint16(off, true);
  off += 2;
  const gpsAltM = dv.getInt16(off, true);
  off += 2;
  const gpsSats = dv.getUint8(off++);
  const baroAltDm = dv.getInt16(off, true);
  off += 2;
  const vspdCms = dv.getInt16(off, true);
  off += 2;
  const pitchMrad10 = dv.getInt16(off, true);
  off += 2;
  const rollMrad10 = dv.getInt16(off, true);
  off += 2;
  const yawMrad10 = dv.getInt16(off, true);
  off += 2;
  const flightMode = readCString(payload, off, 16);
  off += 16;
  const txModuleName = readCString(payload, off, 20);
  off += 20;
  const rxName = readCString(payload, off, 20);
  off += 20;
  const rxFrames = dv.getUint32(off, true);
  return {
    connected,
    seenMask,
    signalBars,
    activeAntenna,
    uplinkRssiDbm,
    uplinkRssi1Dbm,
    uplinkRssi2Dbm,
    uplinkLq,
    uplinkSnr,
    rfMode,
    txPowerMw,
    downlinkRssiDbm,
    downlinkLq,
    downlinkSnr,
    rxVbatMv,
    rxCurrDa,
    rxFuelMah,
    rxBattPct,
    gpsLatE7,
    gpsLonE7,
    gpsGspdDkmh,
    gpsHdgCdeg,
    gpsAltM,
    gpsSats,
    baroAltDm,
    vspdCms,
    pitchMrad10,
    rollMrad10,
    yawMrad10,
    flightMode,
    txModuleName,
    rxName,
    rxFrames,
  };
}
