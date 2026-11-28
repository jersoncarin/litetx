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
const SRC_VBAT = 30; // source value is in mV, not %
const SRC_THR = 3;

const LS_FUNC_NAMES: { id: number; label: string }[] = [
  { id: LS_NONE, label: '—' },
  { id: LS_A_GT_X, label: 'a > x' },
  { id: LS_A_LT_X, label: 'a < x' },
  { id: LS_ABS_A_GT_X, label: '|a| > x' },
  { id: LS_AND, label: 'AND' },
  { id: 5, label: 'OR' },
  { id: 6, label: 'XOR' },
  { id: LS_STICKY, label: 'Sticky' },
];

const isCompare = (func: number) => func >= LS_A_GT_X && func <= LS_ABS_A_GT_X;

/* Sensible starting values when the function changes between the two families */
function withFunc(ls: LtxLogicalSw, func: number): LtxLogicalSw {
  if (func === LS_NONE) return { func, v1: 0, v2: 0, andSw: 0 };
  if (isCompare(func)) {
    return isCompare(ls.func) ? { ...ls, func } : { func, v1: SRC_THR, v2: 0, andSw: ls.andSw };
  }
  return isCompare(ls.func) || ls.func === LS_NONE ? { func, v1: 0, v2: 0, andSw: ls.andSw } : { ...ls, func };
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
        <table className="ltx-table" style={{ minWidth: 600 }}>
          <thead>
            <tr>
              <th>#</th>
              <th>Function</th>
              <th>V1</th>
              <th>V2</th>
              <th>AND Switch</th>
            </tr>
          </thead>
          <tbody>
            {modelCfg.logicalSws.map((ls, idx) => {
              const compare = isCompare(ls.func);
              const isVbat = compare && ls.v1 === SRC_VBAT;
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
                        options={sourceOptions(modelCfg, ls.v1)}
                        status={status}
                        modelCfg={modelCfg}
                        onChange={(id) => update(idx, { ...ls, v1: id, v2: 0 })}
                      />
                    )}
                    {!compare && ls.func !== LS_NONE && switchSelect(idx, ls.v1, (v) => update(idx, { ...ls, v1: v }))}
                  </td>
                  <td>
                    {compare && (
                      <div style={{ display: 'flex', alignItems: 'center', gap: 6 }}>
                        <NumberInput
                          min={isVbat ? 0 : -125}
                          max={isVbat ? 30000 : 125}
                          value={isVbat ? ls.v2 : Math.round(ls.v2 / 10)}
                          onCommit={(parsed) =>
                            update(idx, {
                              ...ls,
                              v2: isVbat ? clamp(parsed, 0, 30000) : clamp(parsed, -125, 125) * 10,
                            })
                          }
                        />
                        <span style={{ fontSize: '0.88em', color: '#475569', fontWeight: 600 }}>
                          {isVbat ? 'mV' : '%'}
                        </span>
                      </div>
                    )}
                    {!compare && ls.func !== LS_NONE && switchSelect(idx, ls.v2, (v) => update(idx, { ...ls, v2: v }))}
                  </td>
                  <td>
                    {ls.func !== LS_NONE &&
                      ls.func !== LS_STICKY &&
                      switchSelect(idx, ls.andSw, (v) => update(idx, { ...ls, andSw: v }))}
                  </td>
                </tr>
              );
            })}
          </tbody>
        </table>
      </div>
      <div className="setting-note" style={{ marginTop: 12 }}>
        a &gt; x / a &lt; x / |a| &gt; x: on when source V1 passes value V2. AND / OR / XOR combine switches V1 and V2.
        Sticky turns on when V1 turns on and stays on until V2 turns on. AND Switch (optional) must also be on. A
        logical switch shows up in the Switch and Source lists once it has a function.
      </div>
    </div>
  );
}
