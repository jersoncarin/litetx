import { useEffect, useState } from 'react';
import { MSP2_LTX_CALIBRATE, CalibAxis, LtxGlobalConfig, LtxLiveStatus } from '../msp/litetxEngine';
import { clamp } from '../lib/util';
import { Radio } from '../hooks/useRadio';

/* Stick and S1 pot calibration view.
 * Physical ADC axes (status.adcFiltered): 0 RH, 1 RV, 2 LV, 3 LH, 4 S1 pot (higher = right / up).
 * The radio captures endpoints directly; the range bar reflects values seen in status polls. */

const AX_RH = 0;
const AX_RV = 1;
const AX_LV = 2;
const AX_LH = 3;
const AX_POT = 4;

const ADC_MAX = 4095;
const POT_CENTER = 2048; // LTX_CAL_POT_CENTER
const NEED = 210; // LTX_CAL_MIN_MARGIN + LTX_CAL_END_INSET: counts needed past the centre each way

/* ltx_mode_map[mode-1][function] = physical axis (functions Ail, Ele, Thr, Rud) */
const MODE_MAP = [
  [0, 2, 1, 3],
  [0, 1, 2, 3],
  [3, 2, 1, 0],
  [3, 1, 2, 0],
];
const FN_NAMES = ['Ail', 'Ele', 'Thr', 'Rud'];

function axisName(stickMode: number, phys: number): string {
  const map = MODE_MAP[(stickMode >= 1 && stickMode <= 4 ? stickMode : 2) - 1];
  const f = map.indexOf(phys);
  return f >= 0 ? FN_NAMES[f] : '';
}

/* Same as the firmware's calibrate_axis, without deadband / invert: the physical position in % */
function axisPct(raw: number, c: CalibAxis): number {
  const span = raw >= c.midAdc ? c.maxAdc - c.midAdc : c.midAdc - c.minAdc;
  const v = span > 10 ? ((raw - c.midAdc) * 100) / span : 0;
  return Math.round(clamp(v, -100, 100));
}

interface Range {
  min: number[];
  max: number[];
}

interface AxisView {
  label: string;
  raw: number;
  pct: number;
  centre: number; // centre estimate in ADC counts (stored centre, or pot centre)
  lo?: number; // covered range while calibrating
  hi?: number;
  ok: boolean; // covered far enough both ways
}

const pctOfAdc = (v: number) => (clamp(v, 0, ADC_MAX) * 100) / ADC_MAX;

/* One axis bar. Normal: fill from the centre to the position. Calibrating: the covered range as a
 * band (green once far enough both ways), a grey tick at the centre, red line = live position. */
function AxisBar({ a, vertical, calibrating }: { a: AxisView; vertical: boolean; calibrating: boolean }) {
  const pos = calibrating ? pctOfAdc(a.raw) : (a.pct + 100) / 2;
  const start = calibrating ? pctOfAdc(a.lo ?? a.raw) : Math.min(50, pos);
  const end = calibrating ? pctOfAdc(a.hi ?? a.raw) : Math.max(50, pos);
  const mid = calibrating ? pctOfAdc(a.centre) : 50;
  const along = vertical ? 'bottom' : 'left';
  const size = vertical ? 'height' : 'width';

  return (
    <div className={`calib-bar ${vertical ? 'v' : 'h'}`}>
      <div
        className={`calib-bar-fill ${calibrating ? `band${a.ok ? ' ok' : ''}` : ''}`}
        style={{ [along]: `${start}%`, [size]: `${end - start}%` }}
      />
      <div className="calib-bar-mid" style={{ [along]: `${mid}%` }} />
      <div className="calib-bar-ind" style={{ [along]: `${pos}%` }} />
    </div>
  );
}

function AxisValues({ a, calibrating }: { a: AxisView; calibrating: boolean }) {
  return (
    <div className="calib-vals">
      <span className="calib-axis-name">{a.label}</span>
      {calibrating ? (
        <span className={`calib-val ${a.ok ? 'ok' : 'todo'}`}>{a.ok ? '✓' : '…'}</span>
      ) : (
        <span className="calib-val">{a.pct > 0 ? `+${a.pct}` : a.pct}%</span>
      )}
      <span className="calib-val raw">{a.raw}</span>
    </div>
  );
}

/* Stick box: dashed cross, red centre, blue line to the stick position. While calibrating the
 * covered area is drawn as a rectangle (green once both axes are done). */
function StickPad({ x, y, calibrating }: { x: AxisView; y: AxisView; calibrating: boolean }) {
  const px = calibrating ? pctOfAdc(x.raw) * 2 : x.pct + 100; // 0..200
  const py = 200 - (calibrating ? pctOfAdc(y.raw) * 2 : y.pct + 100);
  const cx = calibrating ? pctOfAdc(x.centre) * 2 : 100;
  const cy = calibrating ? 200 - pctOfAdc(y.centre) * 2 : 100;
  const rx0 = pctOfAdc(x.lo ?? x.raw) * 2;
  const rx1 = pctOfAdc(x.hi ?? x.raw) * 2;
  const ry0 = 200 - pctOfAdc(y.hi ?? y.raw) * 2;
  const ry1 = 200 - pctOfAdc(y.lo ?? y.raw) * 2;
  const done = x.ok && y.ok;

  return (
    <svg className="calib-pad" viewBox="-12 -12 224 224" role="img" aria-label="Stick position">
      <rect x={-12} y={-12} width={224} height={224} rx={14} className="calib-pad-bg" />
      <line x1={100} y1={0} x2={100} y2={200} className="calib-pad-cross" />
      <line x1={0} y1={100} x2={200} y2={100} className="calib-pad-cross" />
      {calibrating && (
        <rect
          x={rx0}
          y={ry0}
          width={Math.max(0, rx1 - rx0)}
          height={Math.max(0, ry1 - ry0)}
          rx={6}
          className={`calib-pad-range${done ? ' ok' : ''}`}
        />
      )}
      <line x1={cx} y1={cy} x2={px} y2={py} className="calib-pad-line" />
      <circle cx={cx} cy={cy} r={6} className="calib-pad-centre" />
      <circle cx={px} cy={py} r={10} className="calib-pad-knob" />
    </svg>
  );
}

interface CalibrationPanelProps {
  status: LtxLiveStatus;
  globalCfg: LtxGlobalConfig;
  stickMode: number;
  calSaving: boolean;
  handleCalibrationSave: Radio['handleCalibrationSave'];
  cancelCalibration: Radio['cancelCalibration'];
  sendMspV2: Radio['sendMspV2'];
  syncAllFromFirmware: Radio['syncAllFromFirmware'];
  setNotice: Radio['setNotice'];
}

export function CalibrationPanel({
  status,
  globalCfg,
  stickMode,
  calSaving,
  handleCalibrationSave,
  cancelCalibration,
  sendMspV2,
  syncAllFromFirmware,
  setNotice,
}: CalibrationPanelProps) {
  const calibrating = status.powerState === 4;
  const adc = status.adcFiltered;
  const [range, setRange] = useState<Range | null>(null);

  /* Covered range: starts at the first status seen in calibration, cleared when it ends */
  useEffect(() => {
    if (!calibrating) {
      setRange(null);
      return;
    }
    setRange((prev) => {
      if (!prev) return { min: [...adc], max: [...adc] };
      let changed = false;
      const min = prev.min.map((m, i) => (adc[i] < m ? ((changed = true), adc[i]) : m));
      const max = prev.max.map((m, i) => (adc[i] > m ? ((changed = true), adc[i]) : m));
      return changed ? { min, max } : prev;
    });
  }, [calibrating, adc]);

  const view = (phys: number): AxisView => {
    const c = globalCfg.calib[phys];
    const centre = phys === AX_POT ? POT_CENTER : c.midAdc;
    const lo = range?.min[phys];
    const hi = range?.max[phys];
    return {
      label: phys === AX_POT ? 'S1' : axisName(stickMode, phys),
      raw: adc[phys],
      pct: axisPct(adc[phys], c),
      centre,
      lo,
      hi,
      ok: lo !== undefined && hi !== undefined && lo + NEED <= centre && centre + NEED <= hi,
    };
  };

  const lh = view(AX_LH);
  const lv = view(AX_LV);
  const rh = view(AX_RH);
  const rv = view(AX_RV);
  const pot = view(AX_POT);
  const sticksDone = lh.ok && lv.ok && rh.ok && rv.ok;

  const step = !calibrating
    ? { text: 'Click "Start Calibration" to calibrate the sticks.', cls: '' }
    : calSaving
      ? { text: 'Keep the sticks centred...', cls: 'busy' }
      : sticksDone
        ? { text: 'Done. Centre both sticks, then click "Save Calibration".', cls: 'ok' }
        : { text: 'Move both sticks to all their ends (and the S1 pot both ways).', cls: '' };

  const startCalibration = async () => {
    try {
      const res = await sendMspV2(MSP2_LTX_CALIBRATE, new Uint8Array([0]), true, 'MSP2_LTX_CALIBRATE_START');
      if (!res || !res.ok) {
        setNotice(
          !res
            ? 'No valid response from radio when starting calibration.'
            : 'Calibration can only start while the radio is running.',
        );
      }
    } catch (err) {
      const msg = err instanceof Error ? err.message : String(err);
      setNotice(`Failed to start calibration: ${msg}`);
    }
  };

  const resetCalibration = async () => {
    try {
      const res = await sendMspV2(MSP2_LTX_CALIBRATE, new Uint8Array([4]), true, 'MSP2_LTX_CALIBRATE_RESET');
      await syncAllFromFirmware();
      setNotice(
        !res || !res.ok
          ? 'Calibration reset is only allowed while the radio is running.'
          : 'Calibration reset to the default values.',
      );
    } catch (err) {
      const msg = err instanceof Error ? err.message : String(err);
      setNotice(`Failed to reset calibration: ${msg}`);
    }
  };

  return (
    <div className="calib-panel">
      <div className={`calib-step ${step.cls}`}>{step.text}</div>

      <div className="calib-actions">
        {calibrating ? (
          <>
            <button className="small-btn ok" disabled={calSaving} onClick={handleCalibrationSave}>
              {calSaving ? 'Saving...' : 'Save Calibration'}
            </button>
            <button className="small-btn danger" onClick={cancelCalibration}>
              Cancel
            </button>
          </>
        ) : (
          <>
            <button className="small-btn" onClick={startCalibration}>
              Start Calibration
            </button>
            <button className="small-btn ghost" onClick={resetCalibration}>
              Reset Calibration
            </button>
          </>
        )}
      </div>

      <div className="calib-sticks">
        <div className="calib-stick">
          <div className="calib-stick-title">Left stick</div>
          {/* values on the outer side, so the bar lines up with the stick box below */}
          <div className="calib-hrow">
            <AxisValues a={lh} calibrating={calibrating} />
            <AxisBar a={lh} vertical={false} calibrating={calibrating} />
          </div>
          <div className="calib-stick-body">
            <div className="calib-vcol">
              <AxisBar a={lv} vertical calibrating={calibrating} />
              <AxisValues a={lv} calibrating={calibrating} />
            </div>
            <StickPad x={lh} y={lv} calibrating={calibrating} />
          </div>
        </div>

        <div className="calib-stick">
          <div className="calib-stick-title">Right stick</div>
          <div className="calib-hrow">
            <AxisBar a={rh} vertical={false} calibrating={calibrating} />
            <AxisValues a={rh} calibrating={calibrating} />
          </div>
          <div className="calib-stick-body">
            <StickPad x={rh} y={rv} calibrating={calibrating} />
            <div className="calib-vcol">
              <AxisBar a={rv} vertical calibrating={calibrating} />
              <AxisValues a={rv} calibrating={calibrating} />
            </div>
          </div>
        </div>
      </div>

      <div className="calib-pot">
        <AxisBar a={pot} vertical={false} calibrating={calibrating} />
        <AxisValues a={pot} calibrating={calibrating} />
      </div>

      <div className="setting-note calib-note">
        {calibrating
          ? 'While calibrating the channels are held and trims are off. The S1 pot is optional: it is only stored when turned both ways. Cancel keeps the old calibration.'
          : 'Numbers: position in % and the raw stick value (0..4095). A saved calibration still needs "Save changes" to stay after the battery is removed.'}
      </div>
    </div>
  );
}
