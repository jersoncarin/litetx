import { LtxGlobalConfig } from '../msp/litetxEngine';
import { clamp } from '../lib/util';
import { NumberInput } from './NumberInput';
import { RadioActions } from '../hooks/useRadioActions';

interface AlarmsPanelProps {
  globalCfg: LtxGlobalConfig;
  pushGlobalUpdate: RadioActions['pushGlobalUpdate'];
}

/* Beeps + repeat interval inputs shared by every alarm row */
function BeepPattern(props: {
  beeps: number;
  intervalS: number;
  onChange: (beeps: number, intervalS: number) => void;
}) {
  return (
    <div style={{ display: 'flex', alignItems: 'center', gap: 6, flexWrap: 'wrap' }}>
      <NumberInput
        min={1}
        max={10}
        value={props.beeps}
        onCommit={(v) => props.onChange(clamp(v, 1, 10), props.intervalS)}
      />
      <span style={{ fontSize: '0.88em', color: '#475569', fontWeight: 600 }}>beeps every</span>
      <NumberInput
        min={1}
        max={60}
        value={props.intervalS}
        onCommit={(v) => props.onChange(props.beeps, clamp(v, 1, 60))}
      />
      <span style={{ fontSize: '0.88em', color: '#475569', fontWeight: 600 }}>s</span>
    </div>
  );
}

/* Warning Alarm: low battery and RF link lost / back (radio-wide) */
export function AlarmsPanel({ globalCfg, pushGlobalUpdate }: AlarmsPanelProps) {
  const g = globalCfg;
  const set = (patch: Partial<LtxGlobalConfig>) => {
    pushGlobalUpdate({ ...g, ...patch });
  };
  const lowBatOn = g.lowVbatMv !== 0;
  const unit = { fontSize: '0.88em', color: '#475569', fontWeight: 600 } as const;

  return (
    <div className="panel-box">
      <div className="comm-title" style={{ marginBottom: 12 }}>
        Warning Alarm
      </div>

      {/* Low battery: 0 mV threshold = off; threshold and beep pattern in one row */}
      <div className="setting-item">
        <span className="setting-label">Low Battery</span>
        <div style={{ display: 'flex', flexDirection: 'column', alignItems: 'flex-end', gap: 8 }}>
          <div className="setting-control">
            <input
              type="checkbox"
              checked={lowBatOn}
              onChange={(e) => set({ lowVbatMv: e.target.checked ? 6800 : 0 })}
            />
            {lowBatOn && (
              <>
                <span style={unit}>below</span>
                <NumberInput
                  min={2500}
                  max={12000}
                  value={g.lowVbatMv}
                  onCommit={(v) => set({ lowVbatMv: clamp(v, 2500, 12000) })}
                />
                <span style={unit}>mV</span>
              </>
            )}
          </div>
          {lowBatOn && (
            <BeepPattern
              beeps={g.lowbatBeeps}
              intervalS={g.lowbatIntervalS}
              onChange={(b, s) => set({ lowbatBeeps: b, lowbatIntervalS: s })}
            />
          )}
        </div>
      </div>

      {/* RF lost / back: the same number of beeps, once each */}
      <div className="setting-item">
        <span className="setting-label">RF Link Lost / Back</span>
        <div style={{ display: 'flex', flexDirection: 'column', alignItems: 'flex-end', gap: 8 }}>
          <div className="setting-control">
            <input type="checkbox" checked={g.linkToneBeep} onChange={(e) => set({ linkToneBeep: e.target.checked })} />
            {g.linkToneBeep && (
              <>
                <NumberInput
                  min={1}
                  max={10}
                  value={g.rfLinkBeeps}
                  onCommit={(v) => set({ rfLinkBeeps: clamp(v, 1, 10) })}
                />
                <span style={unit}>beeps</span>
              </>
            )}
          </div>
          {g.linkToneBeep && (
            <span style={{ ...unit, fontWeight: 500 }}>
              once when the receiver disconnects and once when it connects
            </span>
          )}
        </div>
      </div>
    </div>
  );
}
