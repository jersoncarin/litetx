import { useEffect, useMemo, useState } from 'react';
import { LtxGlobalConfig, LtxLiveStatus, LtxModelConfig } from '../msp/litetxEngine';
import { RadioActions } from '../hooks/useRadioActions';
import { NumberInput } from '../components/NumberInput';
import { clamp } from '../lib/util';
import {
  WING_MIX_CHANNELS,
  WingMixMode,
  WingMixState,
  WingSide,
  buildWingMixes,
  defaultChannelsForMode,
  detectWingMix,
  emptyChannels,
  readLiveSticks,
  wingMixEquals,
} from '../lib/wingMix';

interface WingMixPageProps {
  status: LtxLiveStatus;
  globalCfg: LtxGlobalConfig;
  modelCfg: LtxModelConfig;
  pushModelUpdate: RadioActions['pushModelUpdate'];
  setNotice: (msg: string) => void;
}

const pctToUs = (pct: number) => Math.round(1500 + (clamp(pct, -100, 100) * 512) / 100);

function PlaneVisual({ mode, leftPct, rightPct }: { mode: 'vtail' | 'delta'; leftPct: number; rightPct: number }) {
  const leftAngle = clamp(leftPct, -100, 100) * 0.45;
  const rightAngle = clamp(rightPct, -100, 100) * 0.45;
  const leftNeedle = clamp(leftPct, -100, 100) * 0.85;
  const rightNeedle = clamp(rightPct, -100, 100) * 0.85;

  return (
    <svg className="wing-svg" viewBox="0 0 280 280" aria-label="Aircraft control surface preview">
      <defs>
        <linearGradient id="wm-fuselage" x1="0%" y1="0%" x2="0%" y2="100%">
          <stop offset="0%" stopColor="#5a9aff" />
          <stop offset="100%" stopColor="#2a4bc2" />
        </linearGradient>
        <linearGradient id="wm-wing" x1="0%" y1="0%" x2="100%" y2="100%">
          <stop offset="0%" stopColor="#7eb3ff" />
          <stop offset="100%" stopColor="#3d6fd9" />
        </linearGradient>
        <linearGradient id="wm-delta" x1="50%" y1="0%" x2="50%" y2="100%">
          <stop offset="0%" stopColor="#8ec0ff" />
          <stop offset="100%" stopColor="#3358e0" />
        </linearGradient>
        <linearGradient id="wm-surf-l" x1="0%" y1="0%" x2="100%" y2="0%">
          <stop offset="0%" stopColor="#ff8a7a" />
          <stop offset="100%" stopColor="#e74c3c" />
        </linearGradient>
        <linearGradient id="wm-surf-r" x1="0%" y1="0%" x2="100%" y2="0%">
          <stop offset="0%" stopColor="#5fd89a" />
          <stop offset="100%" stopColor="#27ae60" />
        </linearGradient>
        <filter id="wm-shadow" x="-20%" y="-20%" width="140%" height="140%">
          <feDropShadow dx="0" dy="2" stdDeviation="3" floodColor="#3358e0" floodOpacity="0.18" />
        </filter>
        <marker id="wm-arrow" markerWidth="7" markerHeight="7" refX="3.5" refY="3.5" orient="auto">
          <path d="M0,0 L7,3.5 L0,7 Z" fill="#94a8d8" />
        </marker>
      </defs>

      <circle cx="140" cy="140" r="118" fill="#f0f5ff" stroke="#d4e2ff" strokeWidth="1.5" />
      <circle cx="140" cy="140" r="88" fill="none" stroke="#e2ebff" strokeWidth="1" strokeDasharray="4 6" />
      <line x1="140" y1="44" x2="140" y2="28" stroke="#94a8d8" strokeWidth="2" markerEnd="url(#wm-arrow)" />
      <text x="140" y="18" textAnchor="middle" className="wing-svg-label" fill="#7a8fb8">
        NOSE
      </text>

      {mode === 'vtail' ? (
        <g filter="url(#wm-shadow)">
          <path
            d="M140,52 L132,58 L128,195 Q140,208 152,195 L148,58 Z"
            fill="url(#wm-fuselage)"
            stroke="#254a9e"
            strokeWidth="1.5"
            strokeLinejoin="round"
          />
          <ellipse cx="140" cy="74" rx="5.5" ry="10" fill="rgba(255,255,255,0.35)" />
          <path
            d="M140,104 L52,126 L56,136 L140,122 L224,136 L228,126 Z"
            fill="url(#wm-wing)"
            stroke="#2a4bc2"
            strokeWidth="1.5"
            strokeLinejoin="round"
          />
          {/* Left V-tail fin + moving ruddervator */}
          <path
            d="M132,188 L88,214 L98,220 L136,198 Z"
            fill="url(#wm-wing)"
            stroke="#2a4bc2"
            strokeWidth="1.5"
            strokeLinejoin="round"
          />
          <g transform={`translate(96,216) rotate(${leftAngle})`}>
            <path
              d="M0,0 L-24,20 L14,12 Z"
              fill="url(#wm-surf-l)"
              stroke="#c0392b"
              strokeWidth="1.5"
              strokeLinejoin="round"
            />
          </g>
          {/* Right V-tail fin + moving ruddervator */}
          <path
            d="M148,188 L192,214 L182,220 L144,198 Z"
            fill="url(#wm-wing)"
            stroke="#2a4bc2"
            strokeWidth="1.5"
            strokeLinejoin="round"
          />
          <g transform={`translate(184,216) rotate(${-rightAngle})`}>
            <path
              d="M0,0 L24,20 L-14,12 Z"
              fill="url(#wm-surf-r)"
              stroke="#1e8449"
              strokeWidth="1.5"
              strokeLinejoin="round"
            />
          </g>
          {/* Left & Right deflection dial gauges */}
          <g transform="translate(64,212)">
            <path d="M-16,0 A16,16 0 0 1 16,0" fill="none" stroke="#ffd4cf" strokeWidth="4" strokeLinecap="round" />
            <line
              x1="0"
              y1="0"
              x2="0"
              y2="-14"
              stroke="#e74c3c"
              strokeWidth="2.5"
              strokeLinecap="round"
              transform={`rotate(${leftNeedle})`}
            />
            <circle cx="0" cy="0" r="3" fill="#fff" stroke="#e74c3c" strokeWidth="1.5" />
          </g>
          <g transform="translate(216,212)">
            <path d="M-16,0 A16,16 0 0 1 16,0" fill="none" stroke="#c8f5dc" strokeWidth="4" strokeLinecap="round" />
            <line
              x1="0"
              y1="0"
              x2="0"
              y2="-14"
              stroke="#27ae60"
              strokeWidth="2.5"
              strokeLinecap="round"
              transform={`rotate(${rightNeedle})`}
            />
            <circle cx="0" cy="0" r="3" fill="#fff" stroke="#27ae60" strokeWidth="1.5" />
          </g>
          <text x="42" y="252" className="wing-svg-label" fill="#e74c3c">
            Left Servo
          </text>
          <text x="238" y="252" className="wing-svg-label" fill="#27ae60" textAnchor="end">
            Right Servo
          </text>
          <text x="140" y="270" textAnchor="middle" className="wing-svg-sub" fill="#5a6f9e">
            V-Tail · ELE ± RUD
          </text>
        </g>
      ) : (
        <g filter="url(#wm-shadow)">
          <path
            d="M140,62 L38,206 L124,196 L140,204 L156,196 L242,206 Z"
            fill="url(#wm-delta)"
            stroke="#2a4bc2"
            strokeWidth="1.5"
            strokeLinejoin="round"
          />
          <path d="M140,86 L74,196 L140,178 L206,196 Z" fill="rgba(255,255,255,0.12)" />
          <ellipse cx="140" cy="126" rx="7" ry="18" fill="rgba(255,255,255,0.32)" />
          {/* Left elevon */}
          <g transform={`translate(82,202) rotate(${leftAngle})`}>
            <path
              d="M-38,2 L34,-6 L34,12 L-34,18 Z"
              fill="url(#wm-surf-l)"
              stroke="#c0392b"
              strokeWidth="1.5"
              strokeLinejoin="round"
            />
          </g>
          {/* Right elevon */}
          <g transform={`translate(198,202) rotate(${-rightAngle})`}>
            <path
              d="M38,2 L-34,-6 L-34,12 L34,18 Z"
              fill="url(#wm-surf-r)"
              stroke="#1e8449"
              strokeWidth="1.5"
              strokeLinejoin="round"
            />
          </g>
          {/* Left & Right deflection dial gauges */}
          <g transform="translate(52,164)">
            <path d="M-16,0 A16,16 0 0 1 16,0" fill="none" stroke="#ffd4cf" strokeWidth="4" strokeLinecap="round" />
            <line
              x1="0"
              y1="0"
              x2="0"
              y2="-14"
              stroke="#e74c3c"
              strokeWidth="2.5"
              strokeLinecap="round"
              transform={`rotate(${leftNeedle})`}
            />
            <circle cx="0" cy="0" r="3" fill="#fff" stroke="#e74c3c" strokeWidth="1.5" />
          </g>
          <g transform="translate(228,164)">
            <path d="M-16,0 A16,16 0 0 1 16,0" fill="none" stroke="#c8f5dc" strokeWidth="4" strokeLinecap="round" />
            <line
              x1="0"
              y1="0"
              x2="0"
              y2="-14"
              stroke="#27ae60"
              strokeWidth="2.5"
              strokeLinecap="round"
              transform={`rotate(${rightNeedle})`}
            />
            <circle cx="0" cy="0" r="3" fill="#fff" stroke="#27ae60" strokeWidth="1.5" />
          </g>
          <text x="42" y="252" className="wing-svg-label" fill="#e74c3c">
            Left Elevon
          </text>
          <text x="238" y="252" className="wing-svg-label" fill="#27ae60" textAnchor="end">
            Right Elevon
          </text>
          <text x="140" y="270" textAnchor="middle" className="wing-svg-sub" fill="#5a6f9e">
            Delta Wing · ELE ± AIL
          </text>
        </g>
      )}
    </svg>
  );
}

export function WingMixPage({ status, globalCfg, modelCfg, pushModelUpdate, setNotice }: WingMixPageProps) {
  const applied = useMemo(() => detectWingMix(modelCfg), [modelCfg]);
  const [draft, setDraft] = useState<WingMixState>(applied);
  const [error, setError] = useState<string>('');

  // Sync draft when switching models or when mixes change externally
  useEffect(() => {
    setDraft(applied);
    setError('');
  }, [applied]);

  const dirty = !wingMixEquals(draft, applied);

  const selectMode = (mode: WingMixMode) => {
    setError('');
    if (mode === 'none') {
      setDraft({ mode: 'none', weight: draft.weight, channels: emptyChannels() });
      return;
    }
    const hasAssigned = draft.channels.some((c) => c.side !== 0);
    const channels =
      mode === applied.mode
        ? applied.channels.map((c) => ({ ...c }))
        : draft.mode === 'none' || !hasAssigned || mode !== draft.mode
          ? defaultChannelsForMode(mode)
          : draft.channels;
    setDraft({ mode, weight: draft.weight || 50, channels });
  };

  const setChannelSide = (ch: number, side: WingSide) => {
    setError('');
    const next = draft.channels.map((c, i) => (i === ch ? { ...c, side } : c));
    setDraft({ ...draft, channels: next });
  };

  const toggleChannelRev = (ch: number) => {
    setError('');
    const next = draft.channels.map((c, i) => (i === ch ? { ...c, rev: !c.rev } : c));
    setDraft({ ...draft, channels: next });
  };

  const handleApply = async () => {
    setError('');
    const res = buildWingMixes(modelCfg, draft);
    if (!res.ok) {
      setError(res.error);
      return;
    }
    const ok = await pushModelUpdate({ ...modelCfg, mixes: res.mixes });
    if (ok) {
      const label =
        draft.mode === 'delta'
          ? 'Delta Wing (Elevon) mix applied to Mixes.'
          : draft.mode === 'vtail'
            ? 'V-Tail mix applied to Mixes.'
            : 'Restored standard single-channel mixes.';
      setNotice(label);
    }
  };

  const handleRestore = async () => {
    const noneState: WingMixState = { mode: 'none', weight: 50, channels: emptyChannels() };
    setDraft(noneState);
    setError('');
    if (applied.mode !== 'none') {
      const res = buildWingMixes(modelCfg, noneState);
      if (res.ok) {
        const ok = await pushModelUpdate({ ...modelCfg, mixes: res.mixes });
        if (ok) setNotice('Restored standard single-channel mixes.');
      }
    }
  };

  // Compute live left/right outputs: use actual radio channels when applied, live stick preview when editing
  const sticks = readLiveSticks(status, globalCfg, modelCfg.stickMode);
  const leftChIdx = draft.channels.findIndex((c) => c.side === 1);
  const rightChIdx = draft.channels.findIndex((c) => c.side === 2);

  let leftPct = 0;
  let rightPct = 0;
  let leftUs = 1500;
  let rightUs = 1500;

  if (draft.mode !== 'none') {
    const scale = clamp(draft.weight, 10, 100) / 100;
    const other = draft.mode === 'delta' ? sticks.ail : sticks.rud;

    if (!dirty && leftChIdx >= 0) {
      leftPct = status.chPct[leftChIdx] ?? 0;
      leftUs = status.chPwmUs[leftChIdx] ?? pctToUs(leftPct);
    } else {
      const rev = leftChIdx >= 0 && draft.channels[leftChIdx].rev ? -1 : 1;
      leftPct = Math.round(clamp((sticks.ele + other) * scale * rev, -100, 100));
      leftUs = pctToUs(leftPct);
    }

    if (!dirty && rightChIdx >= 0) {
      rightPct = status.chPct[rightChIdx] ?? 0;
      rightUs = status.chPwmUs[rightChIdx] ?? pctToUs(rightPct);
    } else {
      const rev = rightChIdx >= 0 && draft.channels[rightChIdx].rev ? -1 : 1;
      rightPct = Math.round(clamp((sticks.ele - other) * scale * rev, -100, 100));
      rightUs = pctToUs(rightPct);
    }
  }

  return (
    <div>
      <div className="section-header">
        <div>
          <span className="comm-title">Delta Wing / V-Tail Mix</span>
          <div className="wing-sub">
            Generates standard mixer lines on the selected channels — uses zero extra radio RAM.
          </div>
        </div>
        <div className="wing-header-actions">
          <button className="small-btn" disabled={!dirty} onClick={handleApply}>
            Apply to Mixes
          </button>
          <button
            className="small-btn ghost"
            disabled={applied.mode === 'none' && draft.mode === 'none'}
            onClick={handleRestore}
          >
            Restore Standard
          </button>
        </div>
      </div>

      {error && <div className="wing-error">{error}</div>}

      {/* Mode Selector */}
      <div className="wing-card">
        <div className="wing-card-head">
          <span className="wing-card-title">Aircraft Mix Type</span>
          {draft.mode !== 'none' && (
            <div className="wing-weight-ctl">
              <span className="wing-weight-label" title="Weight for each of the two mixed inputs (50% avoids clipping)">
                Mix Weight %
              </span>
              <NumberInput
                min={10}
                max={100}
                value={draft.weight}
                onCommit={(v) => setDraft({ ...draft, weight: clamp(v, 10, 100) })}
              />
            </div>
          )}
        </div>
        <div className="wing-radio-row">
          {(
            [
              { id: 'none', label: 'None (Standard)' },
              { id: 'vtail', label: 'V-Tail Mix' },
              { id: 'delta', label: 'Delta Wing (Elevon)' },
            ] as const
          ).map((opt) => (
            <label key={opt.id} className={`wing-radio-pill ${draft.mode === opt.id ? 'active' : ''}`}>
              <input
                type="radio"
                name="wing-mix-type"
                value={opt.id}
                checked={draft.mode === opt.id}
                onChange={() => selectMode(opt.id)}
              />
              <span>{opt.label}</span>
            </label>
          ))}
        </div>
      </div>

      {/* Live Visual + Output Bars */}
      {draft.mode !== 'none' && (
        <>
          <div className="wing-card">
            <div className="wing-card-head">
              <span className="wing-card-title">Live Control Surface Preview</span>
              <span className={`wing-live-badge ${dirty ? 'preview' : 'live'}`}>
                {dirty ? 'Preview (click Apply to write)' : 'Live Radio Output'}
              </span>
            </div>
            <div className="wing-visual-row">
              <div className="wing-stage">
                <PlaneVisual mode={draft.mode} leftPct={leftPct} rightPct={rightPct} />
              </div>

              <div className="wing-outputs">
                <div className="wing-out-card">
                  <div className="wing-out-head">
                    <span className="wing-out-title left">
                      Left Output {leftChIdx >= 0 ? `(CH${leftChIdx + 1})` : '(unassigned)'}
                    </span>
                    <span className="wing-out-val">
                      {leftPct > 0 ? `+${leftPct}` : leftPct}% · {leftUs} us
                    </span>
                  </div>
                  <div className="wing-bar-track">
                    <div className="wing-bar-mid" />
                    <div className="wing-bar-fill left" style={{ width: `${clamp(50 + leftPct / 2, 0, 100)}%` }} />
                  </div>
                </div>

                <div className="wing-out-card">
                  <div className="wing-out-head">
                    <span className="wing-out-title right">
                      Right Output {rightChIdx >= 0 ? `(CH${rightChIdx + 1})` : '(unassigned)'}
                    </span>
                    <span className="wing-out-val">
                      {rightPct > 0 ? `+${rightPct}` : rightPct}% · {rightUs} us
                    </span>
                  </div>
                  <div className="wing-bar-track">
                    <div className="wing-bar-mid" />
                    <div className="wing-bar-fill right" style={{ width: `${clamp(50 + rightPct / 2, 0, 100)}%` }} />
                  </div>
                </div>

                <div className="wing-sticks-row">
                  <div className="wing-stick-chip">
                    <span>ELE</span>
                    <strong>{Math.round(sticks.ele)}%</strong>
                  </div>
                  {draft.mode === 'delta' ? (
                    <div className="wing-stick-chip">
                      <span>AIL</span>
                      <strong>{Math.round(sticks.ail)}%</strong>
                    </div>
                  ) : (
                    <div className="wing-stick-chip">
                      <span>RUD</span>
                      <strong>{Math.round(sticks.rud)}%</strong>
                    </div>
                  )}
                  <div className="wing-stick-chip">
                    <span>THR</span>
                    <strong>{Math.round(sticks.thr)}%</strong>
                  </div>
                </div>
              </div>
            </div>
          </div>

          {/* Channel Assignment Grid (CH1..CH10) */}
          <div className="wing-card">
            <div className="wing-card-head">
              <span className="wing-card-title">Channel Assignment (CH1–CH{WING_MIX_CHANNELS})</span>
              <span className="wing-card-hint">Unassigned channels keep their existing Mixes untouched.</span>
            </div>
            <div className="wing-ch-grid">
              {draft.channels.map((cfg, ch) => {
                const active = cfg.side !== 0;
                return (
                  <div key={ch} className={`wing-ch-row ${active ? 'assigned' : ''}`}>
                    <span className="wing-ch-name">CH{ch + 1}</span>
                    <select value={cfg.side} onChange={(e) => setChannelSide(ch, Number(e.target.value) as WingSide)}>
                      <option value={0}>Off</option>
                      <option value={1}>Left</option>
                      <option value={2}>Right</option>
                    </select>
                    <button
                      type="button"
                      className={`wing-dir-btn ${cfg.rev ? 'rev' : 'nor'}`}
                      disabled={!active}
                      onClick={() => toggleChannelRev(ch)}
                      title="Servo direction for this mixed surface"
                    >
                      {cfg.rev ? 'REV' : 'NOR'}
                    </button>
                  </div>
                );
              })}
            </div>
          </div>
        </>
      )}
    </div>
  );
}
