import { LtxLiveStatus, LtxModelConfig } from '../msp/litetxEngine';
import { clamp } from '../lib/util';
import { RadioActions } from '../hooks/useRadioActions';

interface ChannelsPageProps {
  status: LtxLiveStatus;
  modelCfg: LtxModelConfig | null;
  pushModelUpdate: RadioActions['pushModelUpdate'];
}

/* One trim step (4 = 0.4%): stops at 0 when crossing centre. */
function trimStep(prev: number, delta: number): number {
  const next = clamp(prev + delta, -300, 300);
  return prev !== 0 && (next === 0 || Math.sign(next) !== Math.sign(prev)) ? 0 : next;
}

export function ChannelsPage({ status, modelCfg, pushModelUpdate }: ChannelsPageProps) {
  return (
    <div>
      <div className="section-header">
        <span className="comm-title">Channel Monitor (CH1–CH16)</span>
      </div>

      <div className="ch-grid">
        {status.chPwmUs.map((us, i) => {
          const pct = status.chPct[i] ?? 0;
          const left = pct >= 0 ? 50 : 50 + clamp(pct / 2, -50, 0);
          const width = Math.abs(clamp(pct / 2, -50, 50));
          return (
            <div key={i} className="ch-item">
              <div className="ch-head">
                <span>CH{i + 1}</span>
                <span>
                  {us} us ({pct > 0 ? `+${pct}` : pct}%)
                </span>
              </div>
              <div className="ch-track">
                <div className="ch-mid" />
                <div className="ch-fill" style={{ left: `${left}%`, width: `${width}%` }} />
              </div>
            </div>
          );
        })}
      </div>

      {/* Live Switch & Trim Readout (SE=CH5, SA=CH6, SB=CH7, SC=CH8, SD=CH9) */}
      <div className="switches-bar" style={{ marginTop: 16 }}>
        {(
          [
            { label: 'SE (CH5)', idx: 4 },
            { label: 'SA (CH6)', idx: 0 },
            { label: 'SB (CH7)', idx: 1 },
            { label: 'SC (CH8)', idx: 2 },
            { label: 'SD (CH9)', idx: 3 },
          ] as const
        ).map(({ label, idx }) => (
          <div key={label} className="sw-card">
            <div className="sw-title">{label}</div>
            <div style={{ fontWeight: 700, color: '#1e3a8a' }}>
              {idx === 1 || idx === 2
                ? modelCfg?.switchCfg[idx] === 0
                  ? status.swState[idx]
                    ? 'DOWN'
                    : 'UP'
                  : status.swState[idx] === 0
                    ? 'UP'
                    : status.swState[idx] === 1
                      ? 'MID'
                      : 'DOWN'
                : status.swState[idx]
                  ? 'ON'
                  : 'OFF'}
            </div>
          </div>
        ))}
      </div>

      <div style={{ display: 'grid', gridTemplateColumns: 'repeat(auto-fit, minmax(210px, 1fr))', gap: 10 }}>
        {(['Ail Trim', 'Ele Trim', 'Thr Trim', 'Rud Trim'] as const).map((tLabel, idx) => (
          <div key={tLabel} className="setting-item" style={{ marginBottom: 0 }}>
            <span className="setting-label">
              {tLabel}: <strong>{status.trims[idx]}</strong>
            </span>
            {modelCfg && (
              <div className="setting-control">
                <button
                  className="small-btn ghost"
                  onClick={() => {
                    const baseTrims = status ? [...status.trims] : [...modelCfg.trims];
                    baseTrims[idx] = trimStep(baseTrims[idx], -4);
                    pushModelUpdate({ ...modelCfg, trims: baseTrims }, true);
                  }}
                >
                  -
                </button>
                <button
                  className="small-btn ghost"
                  onClick={() => {
                    const baseTrims = status ? [...status.trims] : [...modelCfg.trims];
                    baseTrims[idx] = 0;
                    pushModelUpdate({ ...modelCfg, trims: baseTrims }, true);
                  }}
                >
                  0
                </button>
                <button
                  className="small-btn ghost"
                  onClick={() => {
                    const baseTrims = status ? [...status.trims] : [...modelCfg.trims];
                    baseTrims[idx] = trimStep(baseTrims[idx], 4);
                    pushModelUpdate({ ...modelCfg, trims: baseTrims }, true);
                  }}
                >
                  +
                </button>
              </div>
            )}
          </div>
        ))}
      </div>
    </div>
  );
}
