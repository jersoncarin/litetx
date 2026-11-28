import { LtxModelConfig } from '../msp/litetxEngine';
import { RadioActions } from '../hooks/useRadioActions';
import { NumberInput } from './NumberInput';
import { clamp } from '../lib/util';

interface StartupWarningsPanelProps {
  modelCfg: LtxModelConfig;
  pushModelUpdate: RadioActions['pushModelUpdate'];
}

/* Switch index (C order SA..SE), label and the positions it can be required in (sw_state values) */
const SWITCHES: { idx: number; label: string; positions: string[] }[] = [
  { idx: 4, label: 'SE', positions: ['Off (out)', 'On (in)'] },
  { idx: 0, label: 'SA', positions: ['Off', 'On'] },
  { idx: 1, label: 'SB', positions: ['Up', 'Middle', 'Down'] },
  { idx: 2, label: 'SC', positions: ['Up', 'Middle', 'Down'] },
  { idx: 3, label: 'SD', positions: ['Off', 'On'] },
];

const SW_CFG_2POS = 0; /* C LTX_SW_CFG_2POS */

/* Per-model startup checks: at power-on and model change, RF output waits until they pass */
export function StartupWarningsPanel({ modelCfg, pushModelUpdate }: StartupWarningsPanelProps) {
  const setSw = (idx: number, value: number) => {
    const next = [...modelCfg.swWarning];
    next[idx] = value;
    pushModelUpdate({ ...modelCfg, swWarning: next });
  };

  const unit = { fontSize: '0.88em', color: '#475569', fontWeight: 600 } as const;

  return (
    <div className="panel-box">
      <div className="comm-title" style={{ marginBottom: 12 }}>
        Startup Warnings
      </div>

      {/* Throttle: source (stick or output channel) must be at or below the set limit */}
      <div className="setting-item">
        <span className="setting-label">Throttle Idle</span>
        <div className="setting-control">
          <input
            type="checkbox"
            checked={modelCfg.thrWarning}
            onChange={(e) => {
              pushModelUpdate({ ...modelCfg, thrWarning: e.target.checked });
            }}
          />
          {modelCfg.thrWarning && (
            <>
              <select
                value={modelCfg.thrWarnSrc}
                onChange={(e) => {
                  pushModelUpdate({ ...modelCfg, thrWarnSrc: +e.target.value });
                }}
              >
                <option value={0}>THR stick</option>
                {Array.from({ length: 16 }, (_, i) => (
                  <option key={i} value={i + 1}>
                    CH{i + 1}
                  </option>
                ))}
              </select>
              <span style={unit}>≤</span>
              <NumberInput
                min={-100}
                max={100}
                value={modelCfg.thrWarnPos}
                onCommit={(v) => {
                  pushModelUpdate({ ...modelCfg, thrWarnPos: clamp(v, -100, 100) });
                }}
              />
              <span style={unit}>%</span>
            </>
          )}
        </div>
      </div>

      {SWITCHES.map(({ idx, label, positions }) => {
        /* SB / SC set to 2-POS only report up (0) or middle-or-down (1) */
        const twoPos = (idx === 1 || idx === 2) && modelCfg.switchCfg[idx] === SW_CFG_2POS;
        const shown = twoPos ? ['Up', 'Down'] : positions;
        const value = twoPos && modelCfg.swWarning[idx] > 2 ? 2 : modelCfg.swWarning[idx];
        return (
          <div key={label} className="setting-item">
            <span className="setting-label">{label} Position</span>
            <select value={value} onChange={(e) => setSw(idx, +e.target.value)}>
              <option value={0}>Not checked</option>
              {shown.map((pos, state) => (
                <option key={pos} value={state + 1}>
                  {pos}
                </option>
              ))}
            </select>
          </div>
        );
      })}

      <div className="setting-note">
        Checked at power-on and when you change model. Until the throttle is at or below the set limit (default -90 %)
        and every checked switch is in its position, nothing is sent to the receiver or the USB joystick, the 4 LEDs
        blink and the radio beeps every second. The USB joystick is held the same way.
      </div>
    </div>
  );
}
