import { useEffect, useRef, useState } from 'react';
import {
  LtxLiveStatus,
  LtxTelemetry,
  LTX_TELEM_SIZE,
  MSP2_LTX_TELEMETRY,
  TELEM_SEEN_ATTITUDE,
  TELEM_SEEN_BARO,
  TELEM_SEEN_BATT,
  TELEM_SEEN_FM,
  TELEM_SEEN_GPS,
  TELEM_SEEN_LINK,
  TELEM_SEEN_VARIO,
  formatElrsRfMode,
  unpackTelemetry,
} from '../msp/litetxEngine';
import { clamp } from '../lib/util';
import { Radio } from '../hooks/useRadio';

interface TelemetryPageProps {
  status: LtxLiveStatus;
  telemetry: LtxTelemetry | null;
  elrsSwVer?: number;
  setTelemetry: Radio['setTelemetry'];
  sendMspV2: Radio['sendMspV2'];
}

type SensorGroup = 'Link' | 'Battery' | 'Flight' | 'GPS' | 'Baro / Vario';

interface SensorRow {
  id: string;
  label: string;
  group: SensorGroup;
  seen: boolean;
  value: string;
  unit: string;
  numeric?: number;
  decimals?: number;
}

interface MinMax {
  min: number;
  max: number;
}

const GROUP_ORDER: SensorGroup[] = ['Link', 'Battery', 'Flight', 'GPS', 'Baro / Vario'];

function rad10kToDeg(v: number): number {
  return (v / 10000) * (180 / Math.PI);
}

function fmtNum(v: number, decimals = 0): string {
  return decimals > 0 ? v.toFixed(decimals) : String(Math.round(v));
}

function barTone(pct: number): 'good' | 'warn' | 'bad' {
  if (pct >= 70) return 'good';
  if (pct >= 40) return 'warn';
  return 'bad';
}

function buildSensors(t: LtxTelemetry, elrsSwVer?: number): SensorRow[] {
  const hasLink = (t.seenMask & TELEM_SEEN_LINK) !== 0;
  const hasBatt = (t.seenMask & TELEM_SEEN_BATT) !== 0;
  const hasGps = (t.seenMask & TELEM_SEEN_GPS) !== 0;
  const hasBaro = (t.seenMask & TELEM_SEEN_BARO) !== 0;
  const hasVario = (t.seenMask & TELEM_SEEN_VARIO) !== 0;
  const hasAtt = (t.seenMask & TELEM_SEEN_ATTITUDE) !== 0;
  const hasFm = (t.seenMask & TELEM_SEEN_FM) !== 0;

  const vbatV = t.rxVbatMv / 1000;
  const currA = t.rxCurrDa / 10;
  const gspd = t.gpsGspdDkmh / 10;
  const hdg = t.gpsHdgCdeg / 100;
  const baroAlt = t.baroAltDm / 10;
  const vspd = t.vspdCms / 100;
  const pitch = rad10kToDeg(t.pitchMrad10);
  const roll = rad10kToDeg(t.rollMrad10);
  const yaw = rad10kToDeg(t.yawMrad10);
  const lat = t.gpsLatE7 / 1e7;
  const lon = t.gpsLonE7 / 1e7;

  return [
    {
      id: '1RSS',
      label: 'Uplink RSSI Ant 1',
      group: 'Link',
      seen: hasLink,
      value: fmtNum(t.uplinkRssi1Dbm),
      unit: 'dBm',
      numeric: t.uplinkRssi1Dbm,
    },
    {
      id: '2RSS',
      label: 'Uplink RSSI Ant 2',
      group: 'Link',
      seen: hasLink,
      value: fmtNum(t.uplinkRssi2Dbm),
      unit: 'dBm',
      numeric: t.uplinkRssi2Dbm,
    },
    {
      id: 'RQly',
      label: 'Uplink Link Quality',
      group: 'Link',
      seen: hasLink,
      value: fmtNum(t.uplinkLq),
      unit: '%',
      numeric: t.uplinkLq,
    },
    {
      id: 'RSNR',
      label: 'Uplink SNR',
      group: 'Link',
      seen: hasLink,
      value: fmtNum(t.uplinkSnr),
      unit: 'dB',
      numeric: t.uplinkSnr,
    },
    {
      id: 'ANT',
      label: 'Active Antenna',
      group: 'Link',
      seen: hasLink,
      value: String(t.activeAntenna),
      unit: '',
    },
    {
      id: 'RFMD',
      label: 'RF Mode',
      group: 'Link',
      seen: hasLink,
      value: formatElrsRfMode(t.rfMode, elrsSwVer),
      unit: '',
    },
    {
      id: 'TPWR',
      label: 'TX Power',
      group: 'Link',
      seen: hasLink,
      value: fmtNum(t.txPowerMw),
      unit: 'mW',
      numeric: t.txPowerMw,
    },
    {
      id: 'TRSS',
      label: 'Downlink RSSI',
      group: 'Link',
      seen: hasLink,
      value: fmtNum(t.downlinkRssiDbm),
      unit: 'dBm',
      numeric: t.downlinkRssiDbm,
    },
    {
      id: 'TQly',
      label: 'Downlink Link Quality',
      group: 'Link',
      seen: hasLink,
      value: fmtNum(t.downlinkLq),
      unit: '%',
      numeric: t.downlinkLq,
    },
    {
      id: 'TSNR',
      label: 'Downlink SNR',
      group: 'Link',
      seen: hasLink,
      value: fmtNum(t.downlinkSnr),
      unit: 'dB',
      numeric: t.downlinkSnr,
    },
    {
      id: 'RxBt',
      label: 'Battery Voltage',
      group: 'Battery',
      seen: hasBatt,
      value: fmtNum(vbatV, 1),
      unit: 'V',
      numeric: vbatV,
      decimals: 1,
    },
    {
      id: 'Curr',
      label: 'Current',
      group: 'Battery',
      seen: hasBatt,
      value: fmtNum(currA, 1),
      unit: 'A',
      numeric: currA,
      decimals: 1,
    },
    {
      id: 'Capa',
      label: 'Capacity Drawn',
      group: 'Battery',
      seen: hasBatt,
      value: fmtNum(t.rxFuelMah),
      unit: 'mAh',
      numeric: t.rxFuelMah,
    },
    {
      id: 'Bat%',
      label: 'Battery Remaining',
      group: 'Battery',
      seen: hasBatt,
      value: fmtNum(t.rxBattPct),
      unit: '%',
      numeric: t.rxBattPct,
    },
    {
      id: 'FM',
      label: 'Flight Mode',
      group: 'Flight',
      seen: hasFm,
      value: t.flightMode || '—',
      unit: '',
    },
    {
      id: 'Ptch',
      label: 'Pitch',
      group: 'Flight',
      seen: hasAtt,
      value: fmtNum(pitch, 1),
      unit: '°',
      numeric: pitch,
      decimals: 1,
    },
    {
      id: 'Roll',
      label: 'Roll',
      group: 'Flight',
      seen: hasAtt,
      value: fmtNum(roll, 1),
      unit: '°',
      numeric: roll,
      decimals: 1,
    },
    {
      id: 'Yaw',
      label: 'Yaw',
      group: 'Flight',
      seen: hasAtt,
      value: fmtNum(yaw, 1),
      unit: '°',
      numeric: yaw,
      decimals: 1,
    },
    {
      id: 'GPS',
      label: 'Coordinates',
      group: 'GPS',
      seen: hasGps,
      value: `${lat.toFixed(5)}, ${lon.toFixed(5)}`,
      unit: '',
    },
    {
      id: 'GSpd',
      label: 'Ground Speed',
      group: 'GPS',
      seen: hasGps,
      value: fmtNum(gspd, 1),
      unit: 'km/h',
      numeric: gspd,
      decimals: 1,
    },
    {
      id: 'Hdg',
      label: 'Heading',
      group: 'GPS',
      seen: hasGps,
      value: fmtNum(hdg, 1),
      unit: '°',
      numeric: hdg,
      decimals: 1,
    },
    {
      id: 'Alt',
      label: 'GPS Altitude',
      group: 'GPS',
      seen: hasGps,
      value: fmtNum(t.gpsAltM),
      unit: 'm',
      numeric: t.gpsAltM,
    },
    {
      id: 'Sats',
      label: 'Satellites',
      group: 'GPS',
      seen: hasGps,
      value: fmtNum(t.gpsSats),
      unit: '',
      numeric: t.gpsSats,
    },
    {
      id: 'BAlt',
      label: 'Baro Altitude',
      group: 'Baro / Vario',
      seen: hasBaro,
      value: fmtNum(baroAlt, 1),
      unit: 'm',
      numeric: baroAlt,
      decimals: 1,
    },
    {
      id: 'VSpd',
      label: 'Vertical Speed',
      group: 'Baro / Vario',
      seen: hasVario,
      value: fmtNum(vspd, 2),
      unit: 'm/s',
      numeric: vspd,
      decimals: 2,
    },
  ];
}

function MiniHorizon({ pitchDeg, rollDeg, active }: { pitchDeg: number; rollDeg: number; active: boolean }) {
  const dy = active ? clamp(pitchDeg * 0.45, -22, 22) : 0;
  const rot = active ? clamp(-rollDeg, -90, 90) : 0;
  return (
    <div className="telem-horizon" aria-hidden="true">
      <svg viewBox="-30 -30 60 60" width="56" height="56">
        <g transform={`rotate(${rot.toFixed(1)}) translate(0 ${dy.toFixed(1)})`}>
          <rect x="-50" y="-60" width="100" height="60" fill={active ? '#60a5fa' : '#cbd5e1'} />
          <rect x="-50" y="0" width="100" height="60" fill={active ? '#a16207' : '#94a3b8'} fillOpacity="0.55" />
          <line x1="-50" y1="0" x2="50" y2="0" stroke="#fff" strokeWidth="1.5" />
        </g>
        <line x1="-14" y1="0" x2="-5" y2="0" stroke="#1e3a8a" strokeWidth="2.2" strokeLinecap="round" />
        <line x1="5" y1="0" x2="14" y2="0" stroke="#1e3a8a" strokeWidth="2.2" strokeLinecap="round" />
        <circle cx="0" cy="0" r="2" fill="#1e3a8a" />
      </svg>
    </div>
  );
}

export function TelemetryPage({ status, telemetry, elrsSwVer, setTelemetry, sendMspV2 }: TelemetryPageProps) {
  const [clearing, setClearing] = useState(false);
  const [pulse, setPulse] = useState(false);
  const [copiedGps, setCopiedGps] = useState(false);
  const [stats, setStats] = useState<Record<string, MinMax>>({});
  const lastFramesRef = useRef<number>(0);

  const sensors = telemetry ? buildSensors(telemetry, elrsSwVer) : [];
  const visibleSensors = sensors.filter((s) => s.seen);
  const discoveredCount = visibleSensors.length;

  useEffect(() => {
    if (!telemetry) return;
    if (telemetry.rxFrames !== lastFramesRef.current) {
      lastFramesRef.current = telemetry.rxFrames;
      setPulse(true);
      const timer = setTimeout(() => {
        setPulse(false);
      }, 180);

      const rows = buildSensors(telemetry, elrsSwVer);
      setStats((prev) => {
        let changed = false;
        const next = { ...prev };
        for (const s of rows) {
          if (!s.seen || s.numeric === undefined) continue;
          const cur = prev[s.id];
          if (!cur) {
            next[s.id] = { min: s.numeric, max: s.numeric };
            changed = true;
          } else if (s.numeric < cur.min || s.numeric > cur.max) {
            next[s.id] = {
              min: Math.min(cur.min, s.numeric),
              max: Math.max(cur.max, s.numeric),
            };
            changed = true;
          }
        }
        return changed ? next : prev;
      });
      return () => {
        clearTimeout(timer);
      };
    }
    return undefined;
  }, [telemetry]);

  const handleClearSensors = async () => {
    setClearing(true);
    try {
      const res = await sendMspV2(MSP2_LTX_TELEMETRY, new Uint8Array([1]), true, 'MSP2_LTX_TELEMETRY_CLEAR');
      if (res && res.ok && res.payload.length >= LTX_TELEM_SIZE) {
        const fresh = unpackTelemetry(res.payload);
        lastFramesRef.current = fresh.rxFrames;
        setTelemetry(fresh);
      }
      setStats({});
    } finally {
      setClearing(false);
    }
  };

  const handleCopyGps = () => {
    if (!telemetry) return;
    const text = `${(telemetry.gpsLatE7 / 1e7).toFixed(6)}, ${(telemetry.gpsLonE7 / 1e7).toFixed(6)}`;
    if (navigator.clipboard) {
      navigator.clipboard.writeText(text).then(
        () => {
          setCopiedGps(true);
          setTimeout(() => {
            setCopiedGps(false);
          }, 1500);
        },
        () => {},
      );
    }
  };

  const rfOff = !status.intRfActive;
  const hasLink = telemetry?.connected ?? false;
  const hasBatt = telemetry ? (telemetry.seenMask & TELEM_SEEN_BATT) !== 0 : false;
  const hasAtt = telemetry ? (telemetry.seenMask & TELEM_SEEN_ATTITUDE) !== 0 : false;
  const hasGps = telemetry ? (telemetry.seenMask & TELEM_SEEN_GPS) !== 0 : false;
  const hasBaro = telemetry ? (telemetry.seenMask & TELEM_SEEN_BARO) !== 0 : false;
  const hasVario = telemetry ? (telemetry.seenMask & TELEM_SEEN_VARIO) !== 0 : false;
  const hasFm = telemetry ? (telemetry.seenMask & TELEM_SEEN_FM) !== 0 : false;

  const pitchDeg = telemetry ? rad10kToDeg(telemetry.pitchMrad10) : 0;
  const rollDeg = telemetry ? rad10kToDeg(telemetry.rollMrad10) : 0;
  const yawDeg = telemetry ? rad10kToDeg(telemetry.yawMrad10) : 0;

  const grouped = GROUP_ORDER.map((group) => ({
    group,
    rows: visibleSensors.filter((s) => s.group === group),
  })).filter((g) => g.rows.length > 0);

  return (
    <div>
      <div className="section-header">
        <div className="telem-header-left">
          <span className="comm-title">ELRS Telemetry</span>
          <span className={`etx-pill ${rfOff ? 'off' : hasLink ? 'on' : 'warn'}`}>
            <span className={`telem-dot${hasLink && pulse ? ' pulse' : ''}`} />
            {rfOff ? 'RF Off' : hasLink ? 'Link Active' : 'Waiting for RX'}
          </span>
          {hasFm && telemetry?.flightMode && <span className="etx-pill">FM: {telemetry.flightMode}</span>}
          {telemetry && telemetry.rxFrames > 0 && <span className="etx-pill off">{telemetry.rxFrames} frames</span>}
        </div>

        <div className="telem-actions">
          <button
            type="button"
            className="small-btn ghost"
            onClick={() => setStats({})}
            disabled={Object.keys(stats).length === 0}
          >
            Reset Min/Max
          </button>
          <button
            type="button"
            className="small-btn ghost"
            onClick={() => {
              handleClearSensors();
            }}
            disabled={clearing || discoveredCount === 0}
          >
            {clearing ? 'Clearing…' : 'Clear'}
          </button>
        </div>
      </div>

      {/* Live summary dashboard */}
      <div className="telem-grid">
        <div className="telem-tile">
          <div className="telem-tile-head">
            <span className="telem-tile-label">RF Link</span>
            <span className="telem-tile-sub">
              {hasLink && telemetry
                ? `ANT ${telemetry.activeAntenna} · ${telemetry.txPowerMw} mW`
                : telemetry?.txModuleName || 'Internal ELRS'}
            </span>
          </div>
          <div className={`telem-tile-main${hasLink ? '' : ' dim'}`}>
            {hasLink && telemetry ? (
              <>
                {telemetry.uplinkLq}
                <span className="telem-unit">% LQ</span>
                <span style={{ fontSize: '0.68em', color: '#3358e0', marginLeft: 'auto' }}>
                  {telemetry.uplinkRssiDbm} dBm
                </span>
              </>
            ) : (
              '—'
            )}
          </div>
          <div className="telem-bar">
            <div
              className={`telem-bar-fill ${hasLink && telemetry ? barTone(telemetry.uplinkLq) : ''}`}
              style={{ width: `${hasLink && telemetry ? clamp(telemetry.uplinkLq, 0, 100) : 0}%` }}
            />
          </div>
          <div className="telem-tile-sub">
            {hasLink && telemetry
              ? `SNR ${telemetry.uplinkSnr} dB · DL ${telemetry.downlinkLq}% (${telemetry.downlinkRssiDbm} dBm)`
              : rfOff
                ? 'Internal RF is disabled'
                : 'Power on bound receiver'}
          </div>
        </div>

        <div className="telem-tile">
          <div className="telem-tile-head">
            <span className="telem-tile-label">Aircraft Battery</span>
            {hasBatt && telemetry && <span className="telem-tile-sub">{telemetry.rxBattPct}%</span>}
          </div>
          <div className={`telem-tile-main${hasBatt ? '' : ' dim'}`}>
            {hasBatt && telemetry ? (
              <>
                {(telemetry.rxVbatMv / 1000).toFixed(1)}
                <span className="telem-unit">V</span>
                <span style={{ fontSize: '0.68em', color: '#3358e0', marginLeft: 'auto' }}>
                  {(telemetry.rxCurrDa / 10).toFixed(1)} A
                </span>
              </>
            ) : (
              '—'
            )}
          </div>
          <div className="telem-bar">
            <div
              className={`telem-bar-fill ${hasBatt && telemetry ? barTone(telemetry.rxBattPct) : ''}`}
              style={{ width: `${hasBatt && telemetry ? clamp(telemetry.rxBattPct, 0, 100) : 0}%` }}
            />
          </div>
          <div className="telem-tile-sub">
            {hasBatt && telemetry
              ? `Used ${telemetry.rxFuelMah} mAh · ${telemetry.rxName || 'RX'}`
              : 'No battery sensor'}
          </div>
        </div>

        <div className="telem-tile">
          <div className="telem-tile-head">
            <span className="telem-tile-label">Attitude</span>
            {hasFm && telemetry?.flightMode && <span className="telem-tile-sub">{telemetry.flightMode}</span>}
          </div>
          <div className="telem-att-row">
            <MiniHorizon pitchDeg={pitchDeg} rollDeg={rollDeg} active={hasAtt} />
            <div className="telem-att-vals">
              <div>
                <span>PTCH</span>
                {hasAtt ? `${pitchDeg.toFixed(1)}°` : '—'}
              </div>
              <div>
                <span>ROLL</span>
                {hasAtt ? `${rollDeg.toFixed(1)}°` : '—'}
              </div>
              <div>
                <span>YAW</span>
                {hasAtt ? `${yawDeg.toFixed(1)}°` : '—'}
              </div>
            </div>
          </div>
        </div>

        <div className="telem-tile">
          <div className="telem-tile-head">
            <span className="telem-tile-label">GPS &amp; Altitude</span>
            {hasGps && (
              <button type="button" className="telem-copy-btn" onClick={handleCopyGps}>
                {copiedGps ? 'Copied' : 'Copy GPS'}
              </button>
            )}
          </div>
          <div className={`telem-tile-main${hasGps || hasBaro ? '' : ' dim'}`}>
            {hasGps && telemetry ? (
              <>
                {telemetry.gpsSats}
                <span className="telem-unit">sats</span>
                <span style={{ fontSize: '0.68em', color: '#3358e0', marginLeft: 'auto' }}>
                  {hasBaro ? `${(telemetry.baroAltDm / 10).toFixed(1)} m` : `${telemetry.gpsAltM} m`}
                </span>
              </>
            ) : hasBaro && telemetry ? (
              <>
                {(telemetry.baroAltDm / 10).toFixed(1)}
                <span className="telem-unit">m baro</span>
              </>
            ) : (
              '—'
            )}
          </div>
          <div className="telem-tile-sub">
            {hasGps && telemetry
              ? `${(telemetry.gpsGspdDkmh / 10).toFixed(1)} km/h · Hdg ${(telemetry.gpsHdgCdeg / 100).toFixed(0)}°${hasVario ? ` · ${(telemetry.vspdCms / 100).toFixed(1)} m/s` : ''}`
              : hasVario && telemetry
                ? `Vario ${(telemetry.vspdCms / 100).toFixed(2)} m/s`
                : 'No GPS / Baro sensor'}
          </div>
          <div className="telem-tile-sub">
            {hasGps && telemetry
              ? `${(telemetry.gpsLatE7 / 1e7).toFixed(5)}, ${(telemetry.gpsLonE7 / 1e7).toFixed(5)}`
              : telemetry?.rxName || 'Waiting for coordinates'}
          </div>
        </div>
      </div>

      {/* EdgeTX-style CRSF sensor table */}
      {grouped.length === 0 ? (
        <div className="panel-box telem-empty">
          <div className="telem-empty-title">
            {rfOff ? 'Internal RF is currently OFF' : 'No telemetry sensors discovered yet'}
          </div>
          <div className="telem-empty-sub">
            {rfOff
              ? 'Enable the internal ELRS module in RF Settings (or press M + Power on the radio) to receive telemetry.'
              : 'Power on your bound ELRS receiver / flight controller. Sensors appear automatically as telemetry arrives.'}
          </div>
        </div>
      ) : (
        <div className="telem-table-wrap">
          <table className="ltx-table">
            <thead>
              <tr>
                <th style={{ width: 120 }}>Sensor</th>
                <th>Description</th>
                <th style={{ textAlign: 'right', width: 170 }}>Value</th>
                <th style={{ textAlign: 'right', width: 120 }}>Min</th>
                <th style={{ textAlign: 'right', width: 120 }}>Max</th>
              </tr>
            </thead>
            {grouped.map(({ group, rows }) => (
              <tbody key={group}>
                <tr className="ltx-group-row">
                  <td colSpan={5}>
                    <div className="ltx-group-head">
                      <span className="ltx-group-name">{group}</span>
                      <span className="ltx-group-hint">
                        {rows.filter((r) => r.seen).length} / {rows.length} active
                      </span>
                    </div>
                  </td>
                </tr>
                {rows.map((s) => {
                  const mm = stats[s.id];
                  const dec = s.decimals ?? 0;
                  return (
                    <tr key={s.id} className={s.seen ? undefined : 'telem-row-unseen'}>
                      <td>
                        <span className="telem-sensor-id">
                          <span className={`telem-star${s.seen && hasLink && pulse ? ' live' : ''}`}>
                            {s.seen ? '*' : ' '}
                          </span>
                          <span className="telem-sensor-chip">{s.id}</span>
                        </span>
                      </td>
                      <td>{s.label}</td>
                      <td className="telem-num telem-val">
                        {s.seen ? (s.unit ? `${s.value} ${s.unit}` : s.value) : '—'}
                      </td>
                      <td className="telem-num telem-mm">
                        {mm ? (s.unit ? `${fmtNum(mm.min, dec)} ${s.unit}` : fmtNum(mm.min, dec)) : '—'}
                      </td>
                      <td className="telem-num telem-mm">
                        {mm ? (s.unit ? `${fmtNum(mm.max, dec)} ${s.unit}` : fmtNum(mm.max, dec)) : '—'}
                      </td>
                    </tr>
                  );
                })}
              </tbody>
            ))}
          </table>
        </div>
      )}
    </div>
  );
}
