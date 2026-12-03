import { LtxLiveStatus, LtxModelConfig, LtxSpecialFn } from '../msp/litetxEngine';
import { BTN_ACTION_NAMES } from '../lib/constants';
import { switchOptions } from '../lib/pickers';
import { clamp } from '../lib/util';
import { NumberInput } from '../components/NumberInput';
import { SwitchSelect } from '../components/AutoSelect';
import { RadioActions } from '../hooks/useRadioActions';

interface SpecialFnPageProps {
  status: LtxLiveStatus | null;
  modelCfg: LtxModelConfig;
  pushModelUpdate: RadioActions['pushModelUpdate'];
}

/* C ltx_sf_func_t */
const SF_NONE = 0;
const SF_OVERRIDE_CH = 1;
const SF_PLAY_BEEP = 2;
const SF_SET_RF = 3;
const SF_RESET_TRIMS = 4;
const SF_ELRS_FINDER = 5;
const SF_RUN_ACTION = 6;

const SF_FUNC_NAMES: { id: number; label: string }[] = [
  { id: SF_NONE, label: '—' },
  { id: SF_OVERRIDE_CH, label: 'Override Channel' },
  { id: SF_PLAY_BEEP, label: 'Play Beep' },
  { id: SF_SET_RF, label: 'RF Power' },
  { id: SF_RESET_TRIMS, label: 'Reset Trims' },
  { id: SF_ELRS_FINDER, label: 'ELRS Finder' },
  { id: SF_RUN_ACTION, label: 'Radio Action' },
];

/* Button actions usable from a Special Function (None and Calibration Cancel excluded) */
const SF_ACTION_OPTIONS = BTN_ACTION_NAMES.filter((a) => a.id !== 0 && a.id !== 9);

/* Defaults for param1 / param2 when a function is picked */
function withFunc(sf: LtxSpecialFn, func: number): LtxSpecialFn {
  if (func === SF_OVERRIDE_CH) return { ...sf, func, param1: 2, param2: -100 }; // CH3 (throttle) -100 %
  if (func === SF_PLAY_BEEP) return { ...sf, func, param1: 1, param2: 0 };
  if (func === SF_SET_RF) return { ...sf, func, param1: 0, param2: 0 };
  if (func === SF_RUN_ACTION) return { ...sf, sw: sf.sw === 0 ? 2 : sf.sw, func, param1: 14, param2: 0 }; // SA on, Toggle RF
  return { ...sf, func, param1: 0, param2: 0 };
}

/* Special Functions (SF1–SF8): switch-triggered actions */
export function SpecialFnPage({ status, modelCfg, pushModelUpdate }: SpecialFnPageProps) {
  const update = (idx: number, next: LtxSpecialFn) => {
    const nextFns = [...modelCfg.specialFns];
    nextFns[idx] = next;
    pushModelUpdate({ ...modelCfg, specialFns: nextFns });
  };

  return (
    <div>
      <div className="section-header">
        <span className="comm-title">Special Functions (SF1–SF8)</span>
      </div>

      <div className="table-scroll">
        <table className="ltx-table" style={{ minWidth: 560 }}>
          <thead>
            <tr>
              <th>#</th>
              <th>Switch</th>
              <th>Function</th>
              <th>Settings</th>
            </tr>
          </thead>
          <tbody>
            {modelCfg.specialFns.map((sf, idx) => (
              <tr key={idx}>
                <td style={{ fontWeight: 700, color: '#3358e0' }}>SF{idx + 1}</td>
                <td>
                  <SwitchSelect
                    value={sf.sw}
                    options={switchOptions(modelCfg, sf.sw).filter((sc) => !(sf.func === SF_RUN_ACTION && sc.id === 0))}
                    status={status}
                    modelCfg={modelCfg}
                    onChange={(id) => update(idx, { ...sf, sw: id })}
                  />
                </td>
                <td>
                  <select value={sf.func} onChange={(e) => update(idx, withFunc(sf, +e.target.value))}>
                    {SF_FUNC_NAMES.map((fn) => (
                      <option key={fn.id} value={fn.id}>
                        {fn.label}
                      </option>
                    ))}
                  </select>
                </td>
                <td>
                  {sf.func === SF_OVERRIDE_CH && (
                    <div style={{ display: 'flex', alignItems: 'center', gap: 8 }}>
                      <select value={sf.param1} onChange={(e) => update(idx, { ...sf, param1: +e.target.value })}>
                        {Array.from({ length: 16 }, (_, ch) => (
                          <option key={ch} value={ch}>
                            CH{ch + 1}
                          </option>
                        ))}
                      </select>
                      <NumberInput
                        min={-125}
                        max={125}
                        value={sf.param2}
                        onCommit={(parsed) => update(idx, { ...sf, param2: clamp(parsed, -125, 125) })}
                      />
                      <span style={{ fontSize: '0.88em', color: '#475569', fontWeight: 600 }}>%</span>
                    </div>
                  )}

                  {sf.func === SF_PLAY_BEEP && (
                    <div style={{ display: 'flex', alignItems: 'center', gap: 8, flexWrap: 'wrap' }}>
                      <select
                        value={sf.param1 === 3 || sf.param1 === 4 ? sf.param1 : 1}
                        onChange={(e) => update(idx, { ...sf, param1: +e.target.value })}
                      >
                        <option value={1}>1 beep</option>
                        <option value={3}>2 beeps</option>
                        <option value={4}>4 beeps</option>
                      </select>
                      <span style={{ fontSize: '0.88em', color: '#475569', fontWeight: 600 }}>Repeat</span>
                      <NumberInput
                        min={0}
                        max={60}
                        value={clamp(sf.param2, 0, 60)}
                        onCommit={(parsed) => update(idx, { ...sf, param2: clamp(parsed, 0, 60) })}
                      />
                      <span style={{ fontSize: '0.88em', color: '#475569', fontWeight: 600 }}>s (0 = once)</span>
                    </div>
                  )}

                  {sf.func === SF_SET_RF && (
                    <select value={sf.param1} onChange={(e) => update(idx, { ...sf, param1: +e.target.value })}>
                      <option value={0}>RF Off</option>
                      <option value={1}>RF On</option>
                    </select>
                  )}

                  {sf.func === SF_RESET_TRIMS && (
                    <span style={{ color: '#64748b', fontWeight: 600 }}>Zeroes all trims of this model</span>
                  )}

                  {sf.func === SF_ELRS_FINDER && (
                    <span style={{ color: '#64748b', fontWeight: 600 }}>Finder beeps while the switch is on</span>
                  )}

                  {sf.func === SF_RUN_ACTION && (
                    <select value={sf.param1} onChange={(e) => update(idx, { ...sf, param1: +e.target.value })}>
                      {SF_ACTION_OPTIONS.map((a) => (
                        <option key={a.id} value={a.id}>
                          {a.label}
                        </option>
                      ))}
                    </select>
                  )}
                </td>
              </tr>
            ))}
          </tbody>
        </table>
      </div>

      <div className="setting-note" style={{ marginTop: 12 }}>
        Override Channel, RF Power and ELRS Finder stay active while the switch is on. Play Beep runs when the switch
        turns on and repeats every N seconds while active (0 = once). Reset Trims and Radio Action run once when the
        switch turns on. When RF Power turns off, the global RF setting comes back.
      </div>
    </div>
  );
}
