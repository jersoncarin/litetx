import { LtxLiveStatus, LtxModelConfig, LtxLogicalSw } from '../msp/litetxEngine';
import { clamp } from '../lib/util';
import { sourceOptions, switchOptions } from '../lib/pickers';
import { NumberInput } from './NumberInput';
import { SourceSelect, SwitchSelect } from './AutoSelect';
import { RadioActions } from '../hooks/useRadioActions';

interface LogicalSwitchesPanelProps {
  status: LtxLiveStatus | null;
  modelCfg: LtxModelConfig;
  pushModelUpdate: RadioActions['pushModelUpdate'];
}

/* C ltx_ls_func_t */
const LS_NONE = 0;
const LS_A_GT_X = 1;
const LS_A_LT_X = 2;
const LS_ABS_A_GT_X = 3;
const LS_AND = 4;
const LS_STICKY = 7;
const LS_A_EQ_X = 8;
const LS_A_NEQ_X = 9;
const SRC_THR = 3;

interface SrcFmt {
  min: number;
  max: number;
  step: number;
  factor: number; // raw v2 = uiValue * factor
  unit: string;
  def: number; // raw v2 default when selecting this source
}

const DEFAULT_FMT: SrcFmt = { min: -125, max: 125, step: 1, factor: 10, unit: '%', def: 0 };

const SRC_FMTS: Record<number, SrcFmt> = {
  30: { min: 0, max: 30000, step: 1, factor: 1, unit: 'mV', def: 7000 }, // VBAT
  41: { min: -130, max: 0, step: 1, factor: 1, unit: 'dBm', def: -90 }, // RSSI
  42: { min: 0, max: 100, step: 1, factor: 1, unit: '%', def: 70 }, // LQ
  43: { min: -30, max: 30, step: 1, factor: 1, unit: 'dB', def: 0 }, // SNR
  44: { min: 0, max: 2000, step: 1, factor: 1, unit: 'mW', def: 100 }, // TX Pwr
  45: { min: -130, max: 0, step: 1, factor: 1, unit: 'dBm', def: -90 }, // DL RSSI
  46: { min: 0, max: 100, step: 1, factor: 1, unit: '%', def: 70 }, // DL LQ
  47: { min: 0, max: 65.5, step: 0.1, factor: 10, unit: 'V', def: 140 }, // RxBt (0.1 V)
  48: { min: 0, max: 300, step: 0.1, factor: 10, unit: 'A', def: 300 }, // Current (0.1 A)
  49: { min: 0, max: 32000, step: 1, factor: 1, unit: 'mAh', def: 1000 }, // Used
  50: { min: 0, max: 100, step: 1, factor: 1, unit: '%', def: 20 }, // Batt %
  51: { min: 0, max: 99, step: 1, factor: 1, unit: 'sats', def: 6 }, // Sats
  52: { min: 0, max: 500, step: 0.1, factor: 10, unit: 'km/h', def: 500 }, // Speed (0.1 km/h)
  53: { min: -1000, max: 10000, step: 1, factor: 1, unit: 'm', def: 120 }, // GPS Alt
  54: { min: -1000, max: 3000, step: 0.1, factor: 10, unit: 'm', def: 1200 }, // Baro Alt (0.1 m)
  55: { min: -100, max: 100, step: 0.1, factor: 10, unit: 'm/s', def: 20 }, // VSpd (0.1 m/s)
  56: { min: -180, max: 180, step: 1, factor: 1, unit: '°', def: 45 }, // Pitch
  57: { min: -180, max: 180, step: 1, factor: 1, unit: '°', def: 45 }, // Roll
  58: { min: -180, max: 180, step: 1, factor: 1, unit: '°', def: 90 }, // Yaw
};

const srcFmt = (src: number): SrcFmt => SRC_FMTS[src] ?? DEFAULT_FMT;

const LS_FUNC_NAMES: { id: number; label: string }[] = [
  { id: LS_NONE, label: '—' },
  { id: LS_A_GT_X, label: 'a > x' },
  { id: LS_A_LT_X, label: 'a < x' },
  { id: LS_ABS_A_GT_X, label: '|a| > x' },
  { id: LS_A_EQ_X, label: 'a ~ x' },
  { id: LS_A_NEQ_X, label: 'a !~ x' },
  { id: LS_AND, label: 'AND' },
  { id: 5, label: 'OR' },
  { id: 6, label: 'XOR' },
  { id: LS_STICKY, label: 'Sticky' },
];

const isCompare = (func: number) =>
  (func >= LS_A_GT_X && func <= LS_ABS_A_GT_X) || func === LS_A_EQ_X || func === LS_A_NEQ_X;

/* Sensible starting values when the function changes between the two families */
function withFunc(ls: LtxLogicalSw, func: number): LtxLogicalSw {
  if (func === LS_NONE) return { func, v1: 0, v2: 0, andSw: 0, delayDs: 0 };
  if (isCompare(func)) {
    return isCompare(ls.func) ? { ...ls, func } : { func, v1: SRC_THR, v2: 0, andSw: ls.andSw, delayDs: ls.delayDs };
  }
  return isCompare(ls.func) || ls.func === LS_NONE
    ? { func, v1: 0, v2: 0, andSw: ls.andSw, delayDs: func === LS_STICKY ? 0 : ls.delayDs }
    : { ...ls, func, delayDs: func === LS_STICKY ? 0 : ls.delayDs };
}

/* Logical switches L1..L8: virtual switches usable as a Switch or Source anywhere */
export function LogicalSwitchesPanel({ status, modelCfg, pushModelUpdate }: LogicalSwitchesPanelProps) {
  const update = (idx: number, next: LtxLogicalSw) => {
    const nextLs = [...modelCfg.logicalSws];
    nextLs[idx] = next;
    pushModelUpdate({ ...modelCfg, logicalSws: nextLs });
  };

  const switchSelect = (idx: number, value: number, onChange: (v: number) => void) => (
    <SwitchSelect
      value={value}
      options={switchOptions(modelCfg, value, idx)}
      status={status}
      modelCfg={modelCfg}
      onChange={onChange}
    />
  );

  return (
    <div className="panel-box">
      <div className="comm-title" style={{ marginBottom: 12 }}>
        Logical Switches (L1–L8)
      </div>
      <div className="table-scroll">
        <table className="ltx-table" style={{ minWidth: 680 }}>
          <thead>
            <tr>
              <th>#</th>
              <th>Function</th>
              <th>V1</th>
              <th>V2</th>
              <th>AND Switch</th>
              <th>Delay</th>
            </tr>
          </thead>
          <tbody>
            {modelCfg.logicalSws.map((ls, idx) => {
              const compare = isCompare(ls.func);
              const fmt = srcFmt(ls.v1);
              const uiV2 = fmt.step < 1 ? Math.round((ls.v2 / fmt.factor) * 10) / 10 : Math.round(ls.v2 / fmt.factor);
              return (
                <tr key={idx}>
                  <td style={{ fontWeight: 700, color: '#3358e0' }}>L{idx + 1}</td>
                  <td>
                    <select value={ls.func} onChange={(e) => update(idx, withFunc(ls, +e.target.value))}>
                      {LS_FUNC_NAMES.map((fn) => (
                        <option key={fn.id} value={fn.id}>
                          {fn.label}
                        </option>
                      ))}
                    </select>
                  </td>
                  <td>
                    {compare && (
                      <SourceSelect
                        value={ls.v1}
                        options={sourceOptions(modelCfg, ls.v1, 1, true)}
                        status={status}
                        modelCfg={modelCfg}
                        onChange={(id) => update(idx, { ...ls, v1: id, v2: srcFmt(id).def })}
                      />
                    )}
                    {!compare && ls.func !== LS_NONE && switchSelect(idx, ls.v1, (v) => update(idx, { ...ls, v1: v }))}
                  </td>
                  <td>
                    {compare && (
                      <div style={{ display: 'flex', alignItems: 'center', gap: 6 }}>
                        <NumberInput
                          min={fmt.min}
                          max={fmt.max}
                          step={fmt.step < 1 ? fmt.step : undefined}
                          value={uiV2}
                          onCommit={(parsed) =>
                            update(idx, {
                              ...ls,
                              v2: Math.round(clamp(parsed, fmt.min, fmt.max) * fmt.factor),
                            })
                          }
                        />
                        <span style={{ fontSize: '0.88em', color: '#475569', fontWeight: 600 }}>{fmt.unit}</span>
                      </div>
                    )}
                    {!compare && ls.func !== LS_NONE && switchSelect(idx, ls.v2, (v) => update(idx, { ...ls, v2: v }))}
                  </td>
                  <td>
                    {ls.func !== LS_NONE &&
                      ls.func !== LS_STICKY &&
                      switchSelect(idx, ls.andSw, (v) => update(idx, { ...ls, andSw: v }))}
                  </td>
                  <td>
                    {ls.func !== LS_NONE && ls.func !== LS_STICKY && (
                      <div style={{ display: 'flex', alignItems: 'center', gap: 6 }}>
                        <NumberInput
                          min={0}
                          max={25.5}
                          step={0.1}
                          value={Math.round(ls.delayDs) / 10}
                          onCommit={(parsed) =>
                            update(idx, {
                              ...ls,
                              delayDs: clamp(Math.round(parsed * 10), 0, 255),
                            })
                          }
                        />
                        <span style={{ fontSize: '0.88em', color: '#475569', fontWeight: 600 }}>s</span>
                      </div>
                    )}
                  </td>
                </tr>
              );
            })}
          </tbody>
        </table>
      </div>
      <div className="setting-note" style={{ marginTop: 12 }}>
        a &gt; x / a &lt; x / |a| &gt; x / a ~ x / a !~ x: compare source V1 against V2 (~ matches within ±1% on sticks,
        ±50 mV on VBAT, exact on telemetry; telemetry stays off while disconnected or unseen). AND / OR / XOR combine
        switches V1 and V2. Sticky turns on when V1 turns on and stays on until V2 turns on. AND Switch (optional) must
        also be on, and Delay holds the condition true before the switch turns on.
      </div>
    </div>
  );
}
