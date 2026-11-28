import { useState } from 'react';
import { LtxGlobalConfig, LtxLiveStatus, MSP2_LTX_FINDER } from '../msp/litetxEngine';
import { clamp } from '../lib/util';
import { NumberInput } from './NumberInput';
import { RadioActions } from '../hooks/useRadioActions';
import { Radio } from '../hooks/useRadio';

interface FinderPanelProps {
  status: LtxLiveStatus;
  globalCfg: LtxGlobalConfig;
  pushGlobalUpdate: RadioActions['pushGlobalUpdate'];
  sendMspV2: Radio['sendMspV2'];
  setNotice: Radio['setNotice'];
}

const SRC_LABEL = ['No link', 'RSSI', 'SNR', 'LQ'];

/* ELRS Finder: start / stop, live strength, settings, and last saved GPS coordinates */
export function FinderPanel({ status, globalCfg, pushGlobalUpdate, sendMspV2, setNotice }: FinderPanelProps) {
  const [copied, setCopied] = useState(false);
  const g = globalCfg;
  const active = status.finderActive;
  const unit = { fontSize: '0.88em', color: '#475569', fontWeight: 600 } as const;

  const setFinder = async (on: boolean) => {
    const res = await sendMspV2(MSP2_LTX_FINDER, new Uint8Array([on ? 1 : 0]), true, 'MSP2_LTX_FINDER');
    if (!res || !res.ok) setNotice('ELRS Finder needs the radio powered on with RF enabled.');
  };

  /* far / near must stay at least 20 dB apart */
  const setFar = (v: number) => {
    const far = clamp(v, -120, -50);
    pushGlobalUpdate({ ...g, finderFarDbm: far, finderNearDbm: Math.max(g.finderNearDbm, far + 20) });
  };
  const setNear = (v: number) => {
    const near = clamp(v, -90, -20);
    pushGlobalUpdate({ ...g, finderNearDbm: near, finderFarDbm: Math.min(g.finderFarDbm, near - 20) });
  };

  const gps = g.savedGps;
  const latStr = (gps.latE7 / 1e7).toFixed(6);
  const lonStr = (gps.lonE7 / 1e7).toFixed(6);
  const coordsText = `${latStr}, ${lonStr}`;
  const mapsUrl = `https://www.google.com/maps?q=${latStr},${lonStr}`;

  const handleCopyGps = () => {
    if (!gps.valid || !navigator.clipboard) return;
    navigator.clipboard.writeText(coordsText).then(
      () => {
        setCopied(true);
        setTimeout(() => {
          setCopied(false);
        }, 1500);
      },
      () => {},
    );
  };

  const handleClearGps = () => {
    pushGlobalUpdate({
      ...g,
      savedGps: { valid: false, latE7: 0, lonE7: 0, altM: 0, sats: 0 },
    });
  };

  return (
    <div style={{ display: 'flex', flexDirection: 'column', gap: 16 }}>
      <div className="panel-box">
        <div className="comm-title" style={{ marginBottom: 12, display: 'flex', alignItems: 'center', gap: 10 }}>
          ELRS Finder
          <button
            className={`small-btn${active ? ' danger' : ''}`}
            style={{ marginLeft: 'auto' }}
            disabled={!active && !status.intRfActive}
            title={!active && !status.intRfActive ? 'Turn RF ON first' : undefined}
            onClick={() => {
              setFinder(!active);
            }}
          >
            {active ? 'Stop' : 'Start'}
          </button>
        </div>

        <div className="setting-note" style={{ margin: '0 0 14px', padding: 0, fontSize: '0.9em' }}>
          Helps you find a lost model, for example after a crash in tall grass or trees. The radio listens to the signal
          from the model's ELRS receiver: the stronger it gets, the faster it beeps and the more LEDs light, like a
          "hotter / colder" game. Walk in the direction where the beeps speed up. The model's battery must still be
          connected so its receiver keeps sending.
        </div>

        {active && (
          <div className="setting-item" style={{ flexDirection: 'column', alignItems: 'stretch', gap: 6 }}>
            <div style={{ display: 'flex', justifyContent: 'space-between' }}>
              <span className="setting-label">Signal</span>
              <span style={unit}>
                {status.finderKind === 0
                  ? 'No link'
                  : `${status.finderAvgDbm} dBm · ${SRC_LABEL[status.finderKind] ?? ''} · ${status.finderStrength}%`}
              </span>
            </div>
            <div className="finder-meter">
              <div className="finder-meter-fill" style={{ width: `${status.finderStrength}%` }} />
            </div>
          </div>
        )}

        <div className="setting-item">
          <span className="setting-label">Far (slowest beep)</span>
          <div className="setting-control">
            <NumberInput min={-120} max={-50} value={g.finderFarDbm} onCommit={setFar} />
            <span style={unit}>dBm</span>
          </div>
        </div>

        <div className="setting-item">
          <span className="setting-label">Near (fastest beep)</span>
          <div className="setting-control">
            <NumberInput min={-90} max={-20} value={g.finderNearDbm} onCommit={setNear} />
            <span style={unit}>dBm</span>
          </div>
        </div>

        <div className="setting-note">
          Far and Near set the signal range the beeps cover: at Far or weaker the beeps are slowest, at Near or stronger
          they are fastest. Start it here, with a button action or a special function. When you get close, lower the TX
          power so the signal does not reach Near too early.
        </div>
      </div>

      <div className="panel-box">
        <div className="comm-title" style={{ marginBottom: 12, display: 'flex', alignItems: 'center', gap: 10 }}>
          Last Saved GPS Coordinates
          <span className={`etx-pill ${gps.valid ? 'on' : 'off'}`} style={{ marginLeft: 'auto' }}>
            {gps.valid ? 'Saved' : 'No GPS'}
          </span>
        </div>

        {gps.valid ? (
          <>
            <div className="setting-item" style={{ flexWrap: 'wrap' }}>
              <div>
                <div className="setting-label" style={{ fontSize: '0.84em', marginBottom: 2 }}>
                  Coordinates
                </div>
                <div style={{ fontFamily: 'monospace', fontWeight: 700, fontSize: '1.12em', color: '#1e3a8a' }}>
                  {coordsText}
                </div>
                <div style={{ fontSize: '0.84em', color: '#64748b', marginTop: 2 }}>
                  Altitude {gps.altM} m · {gps.sats} satellites
                </div>
              </div>
              <div className="setting-control" style={{ flexWrap: 'wrap' }}>
                <button type="button" className="small-btn ghost" onClick={handleCopyGps}>
                  {copied ? 'Copied' : 'Copy'}
                </button>
                <a
                  className="small-btn"
                  href={mapsUrl}
                  target="_blank"
                  rel="noopener noreferrer"
                  style={{ textDecoration: 'none' }}
                >
                  Open Map
                </a>
                <button type="button" className="small-btn ghost" onClick={handleClearGps}>
                  Clear
                </button>
              </div>
            </div>
            <div className="setting-note">
              Saved on the radio and kept in flash on power-off. Trigger <strong>Save Last Coordinates</strong> again
              after a crash to update it with the latest GPS fix.
            </div>
          </>
        ) : (
          <div className="setting-note" style={{ margin: 0, padding: 0, fontSize: '0.92em' }}>
            No valid GPS coordinates saved. This requires a GPS module with a valid fix on your aircraft — assign{' '}
            <strong>Save Last Coordinates</strong> to a button combo or Special Function to capture the last known
            location before powering off.
          </div>
        )}
      </div>
    </div>
  );
}
