import { LTX_MAX_MIXES, LtxGlobalConfig, LtxLiveStatus, LtxMixLine, LtxModelConfig } from '../msp/litetxEngine';
import { clamp } from './util';

export const WING_MIX_CHANNELS = 10;

export type WingMixMode = 'none' | 'vtail' | 'delta';
export type WingSide = 0 | 1 | 2; // 0 = off, 1 = left, 2 = right

export interface WingChannelCfg {
  side: WingSide;
  rev: boolean;
}

export interface WingMixState {
  mode: WingMixMode;
  weight: number;
  channels: WingChannelCfg[];
}

const SRC_AIL = 1;
const SRC_ELE = 2;
const SRC_RUD = 4;
const SRC_IN1 = 14; // I1:Ail
const SRC_IN2 = 15; // I2:Ele
const SRC_IN3 = 16; // I3:Thr
const SRC_IN4 = 17; // I4:Rud
const SRC_IN5 = 18; // I5:S1

// Matches src/core/system/defaults.c def_mix_src[10]
const DEFAULT_MIX_SRC = [SRC_IN1, SRC_IN2, SRC_IN3, SRC_IN4, 10, 6, 7, 8, 9, SRC_IN5];

// Matches src/core/input/sticks.c ltx_mode_map[mode-1][func] = phys axis (0=RH, 1=RV, 2=LV, 3=LH)
const MODE_MAP = [
  [0, 2, 1, 3],
  [0, 1, 2, 3],
  [3, 2, 1, 0],
  [3, 1, 2, 0],
];

const emptyMix = (): LtxMixLine => ({
  destCh: 0,
  src: 0,
  weight: 0,
  offset: 0,
  expo: 0,
  curveIdx: 0,
  sw: 0,
  mltpx: 0,
  slowUp: 0,
  slowDown: 0,
  midtoneBeep: false,
});

const plainMix = (destCh: number, src: number, weight: number): LtxMixLine => ({
  destCh,
  src,
  weight,
  offset: 0,
  expo: 0,
  curveIdx: 0,
  sw: 0,
  mltpx: 0,
  slowUp: 0,
  slowDown: 0,
  midtoneBeep: false,
});

export function emptyChannels(): WingChannelCfg[] {
  return Array.from({ length: WING_MIX_CHANNELS }, () => ({ side: 0 as WingSide, rev: false }));
}

export function defaultChannelsForMode(mode: WingMixMode): WingChannelCfg[] {
  const chs = emptyChannels();
  if (mode === 'delta') {
    chs[0] = { side: 1, rev: false }; // CH1 Left elevon
    chs[1] = { side: 2, rev: false }; // CH2 Right elevon
  } else if (mode === 'vtail') {
    chs[1] = { side: 1, rev: false }; // CH2 Left V-tail
    chs[3] = { side: 2, rev: false }; // CH4 Right V-tail
  }
  return chs;
}

function isSimpleLine(l: LtxMixLine): boolean {
  return l.src !== 0 && l.sw === 0 && l.mltpx === 0 && l.curveIdx === 0 && l.offset === 0 && l.expo === 0;
}

const isEle = (src: number) => src === SRC_IN2 || src === SRC_ELE;
const isAil = (src: number) => src === SRC_IN1 || src === SRC_AIL;
const isRud = (src: number) => src === SRC_IN4 || src === SRC_RUD;

interface Match {
  mode: 'delta' | 'vtail';
  side: 1 | 2;
  rev: boolean;
  weight: number;
}

function matchChannel(lines: LtxMixLine[]): Match | null {
  if (lines.length !== 2 || !isSimpleLine(lines[0]) || !isSimpleLine(lines[1])) return null;
  const [a, b] = lines;
  let eleW = 0;
  let otherW = 0;
  let mode: 'delta' | 'vtail' | null = null;

  if (isEle(a.src) && isAil(b.src)) {
    eleW = a.weight;
    otherW = b.weight;
    mode = 'delta';
  } else if (isAil(a.src) && isEle(b.src)) {
    eleW = b.weight;
    otherW = a.weight;
    mode = 'delta';
  } else if (isEle(a.src) && isRud(b.src)) {
    eleW = a.weight;
    otherW = b.weight;
    mode = 'vtail';
  } else if (isRud(a.src) && isEle(b.src)) {
    eleW = b.weight;
    otherW = a.weight;
    mode = 'vtail';
  }

  if (!mode || eleW === 0 || otherW === 0) return null;
  const sameSign = Math.sign(eleW) === Math.sign(otherW);
  return {
    mode,
    side: sameSign ? 1 : 2,
    rev: eleW < 0,
    weight: clamp(Math.round((Math.abs(eleW) + Math.abs(otherW)) / 2), 10, 100),
  };
}

// Detect whether the model's current mixer lines encode a Delta or V-Tail setup.
export function detectWingMix(modelCfg: LtxModelConfig): WingMixState {
  const byCh: LtxMixLine[][] = Array.from({ length: WING_MIX_CHANNELS }, () => []);
  for (const line of modelCfg.mixes) {
    if (line.src !== 0 && line.destCh < WING_MIX_CHANNELS) {
      byCh[line.destCh].push(line);
    }
  }

  const deltaMatches: (Match | null)[] = [];
  const vtailMatches: (Match | null)[] = [];
  let deltaCount = 0;
  let vtailCount = 0;

  for (let ch = 0; ch < WING_MIX_CHANNELS; ch++) {
    const m = matchChannel(byCh[ch]);
    deltaMatches.push(m?.mode === 'delta' ? m : null);
    vtailMatches.push(m?.mode === 'vtail' ? m : null);
    if (m?.mode === 'delta') deltaCount++;
    if (m?.mode === 'vtail') vtailCount++;
  }

  let mode: WingMixMode = 'none';
  if (deltaCount > 0 && deltaCount >= vtailCount) mode = 'delta';
  else if (vtailCount > 0) mode = 'vtail';

  const channels = emptyChannels();
  let weightSum = 0;
  let weightN = 0;
  const chosen = mode === 'delta' ? deltaMatches : mode === 'vtail' ? vtailMatches : null;

  if (chosen) {
    for (let ch = 0; ch < WING_MIX_CHANNELS; ch++) {
      const m = chosen[ch];
      if (m) {
        channels[ch] = { side: m.side, rev: m.rev };
        weightSum += m.weight;
        weightN++;
      }
    }
  }

  return {
    mode,
    weight: weightN > 0 ? Math.round(weightSum / weightN) : 50,
    channels,
  };
}

export function wingMixEquals(a: WingMixState, b: WingMixState): boolean {
  if (a.mode !== b.mode) return false;
  if (a.mode === 'none') return true;
  if (a.weight !== b.weight) return false;
  for (let i = 0; i < WING_MIX_CHANNELS; i++) {
    if (a.channels[i].side !== b.channels[i].side || a.channels[i].rev !== b.channels[i].rev) return false;
  }
  return true;
}

// Write the Delta / V-Tail config into modelCfg.mixes while preserving unrelated channels.
export function buildWingMixes(
  modelCfg: LtxModelConfig,
  next: WingMixState,
): { ok: true; mixes: LtxMixLine[] } | { ok: false; error: string } {
  const prev = detectWingMix(modelCfg);
  const w = clamp(Math.round(next.weight), 10, 100);
  const otherSrc = next.mode === 'delta' ? SRC_IN1 : SRC_IN4;

  const existingByCh = new Map<number, LtxMixLine[]>();
  for (const l of modelCfg.mixes) {
    if (l.src === 0) continue;
    const arr = existingByCh.get(l.destCh) ?? [];
    arr.push(l);
    existingByCh.set(l.destCh, arr);
  }

  const out: LtxMixLine[] = [];
  for (let ch = 0; ch < 16; ch++) {
    const prevAssigned = ch < WING_MIX_CHANNELS && prev.mode !== 'none' && prev.channels[ch].side !== 0;
    const nextCfg = ch < WING_MIX_CHANNELS && next.mode !== 'none' ? next.channels[ch] : null;

    if (nextCfg && nextCfg.side !== 0) {
      const revSign = nextCfg.rev ? -1 : 1;
      const eleW = w * revSign;
      const otherW = w * (nextCfg.side === 1 ? 1 : -1) * revSign;
      out.push(plainMix(ch, SRC_IN2, eleW));
      out.push(plainMix(ch, otherSrc, otherW));
    } else if (prevAssigned) {
      out.push(plainMix(ch, DEFAULT_MIX_SRC[ch], 100));
    } else {
      const kept = existingByCh.get(ch);
      if (kept) out.push(...kept);
    }
  }

  if (out.length > LTX_MAX_MIXES) {
    return {
      ok: false,
      error: `This setup needs ${out.length} mixer lines, but LiteTX supports at most ${LTX_MAX_MIXES}. Remove unused mixes first.`,
    };
  }

  while (out.length < LTX_MAX_MIXES) out.push(emptyMix());
  return { ok: true, mixes: out };
}

function scaleAxis(
  raw: number,
  cal: { minAdc: number; midAdc: number; maxAdc: number; deadband: number; inverted: boolean },
): number {
  const mid = cal.midAdc;
  let pct = 0;
  if (raw >= mid) {
    const span = Math.max(1, cal.maxAdc - mid);
    pct = ((raw - mid) * 100) / span;
  } else {
    const span = Math.max(1, mid - cal.minAdc);
    pct = -(((mid - raw) * 100) / span);
  }
  pct = clamp(pct, -100, 100);
  if (Math.abs(pct) < cal.deadband) pct = 0;
  if (cal.inverted) pct = -pct;
  return pct;
}

export function readLiveSticks(
  status: LtxLiveStatus,
  globalCfg: LtxGlobalConfig,
  stickMode: number,
): { ail: number; ele: number; thr: number; rud: number } {
  const modeIdx = stickMode >= 1 && stickMode <= 4 ? stickMode - 1 : 1;
  const map = MODE_MAP[modeIdx];
  const val = (fn: number) => {
    const phys = map[fn];
    const raw = status.adcFiltered[phys] ?? 2048;
    const cal = globalCfg.calib[phys];
    return cal ? scaleAxis(raw, cal) : 0;
  };
  return { ail: val(0), ele: val(1), thr: val(2), rud: val(3) };
}
