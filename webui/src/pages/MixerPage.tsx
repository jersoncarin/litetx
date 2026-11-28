import { LTX_MAX_CURVES, LTX_T8L_CHANNELS, LtxLiveStatus, LtxMixLine, LtxModelConfig } from '../msp/litetxEngine';
import { sourceOptions, switchOptions } from '../lib/pickers';
import { clamp } from '../lib/util';
import { groupLines, insertLine, moveLine } from '../lib/lineGroups';
import { NumberInput } from '../components/NumberInput';
import { SourceSelect, SwitchSelect } from '../components/AutoSelect';
import { RadioActions } from '../hooks/useRadioActions';

interface MixerPageProps {
  status: LtxLiveStatus | null;
  modelCfg: LtxModelConfig;
  pushModelUpdate: RadioActions['pushModelUpdate'];
}

const used = (l: LtxMixLine) => l.src !== 0;
const destOf = (l: LtxMixLine) => l.destCh;
const SRC_IN1 = 14;

/* Slow up / down in 0.1 s for the full -100..+100 % travel (0 = instant, max 10 s) */
const SLOW_STEPS = [0, 2, 5, 10, 15, 20, 30, 40, 50, 70, 100];
const slowOptions = (cur: number) =>
  SLOW_STEPS.includes(cur) ? SLOW_STEPS : [...SLOW_STEPS, cur].sort((a, b) => a - b);
const slowLabel = (v: number) => (v === 0 ? 'Off' : `${(v / 10).toFixed(1)} s`);

const newMix = (destCh: number, src: number): LtxMixLine => ({
  destCh,
  src,
  weight: 100,
  offset: 0,
  expo: 0,
  curveIdx: 0,
  sw: 0,
  mltpx: 0,
  slowUp: 0,
  slowDown: 0,
  midtoneBeep: false,
});

/* Mixer (CH1–CH16), grouped per channel: lines combine top to bottom */
export function MixerPage({ status, modelCfg, pushModelUpdate }: MixerPageProps) {
  const groups = groupLines(modelCfg.mixes, used, destOf);
  const full = !modelCfg.mixes.some((l) => !used(l));

  const setLine = (idx: number, next: LtxMixLine) => {
    const nextMixes = [...modelCfg.mixes];
    nextMixes[idx] = next;
    pushModelUpdate({ ...modelCfg, mixes: nextMixes });
  };
  const addLine = (line: LtxMixLine) => {
    const nextMixes = insertLine(modelCfg.mixes, used, destOf, line);
    if (nextMixes) pushModelUpdate({ ...modelCfg, mixes: nextMixes });
  };
  const move = (idx: number, dir: -1 | 1) => {
    pushModelUpdate({ ...modelCfg, mixes: moveLine(modelCfg.mixes, used, destOf, idx, dir) });
  };

  /* New mix: the first channel without lines, fed by the matching input (CH1 = I1 ...) */
  const addMix = () => {
    let ch = Array.from({ length: LTX_T8L_CHANNELS }, (_, c) => c).find((c) => !groups.some((g) => g.dest === c));
    if (ch === undefined) ch = 0;
    addLine(newMix(ch, SRC_IN1 + (ch < 8 ? ch : 0)));
  };

  return (
    <div>
      <div className="section-header">
        <span className="comm-title">Mixes (CH1–CH16)</span>
        <button className="small-btn" disabled={full} onClick={addMix}>
          + Add Mix
        </button>
      </div>

      <div className="table-scroll">
        <table className="ltx-table" style={{ minWidth: 900 }}>
          <thead>
            <tr>
              <th>Channel</th>
              <th>Source</th>
              <th>Weight %</th>
              <th>Offset %</th>
              <th>Expo %</th>
              <th>Curve</th>
              <th>Switch</th>
              <th>Multiplex</th>
              <th title="Time for the full -100..+100 % travel when the value rises">Slow ↑</th>
              <th title="Time for the full travel when the value falls">Slow ↓</th>
              <th>Midtone</th>
              <th />
            </tr>
          </thead>
          {groups.map((g) => (
            <tbody key={g.dest} className="ltx-group">
              <tr className="ltx-group-row">
                <td colSpan={12}>
                  <div className="ltx-group-head">
                    <span className="ltx-group-name">CH{g.dest + 1}</span>
                    {g.items.length > 1 && (
                      <span className="ltx-group-hint">{g.items.length} lines, combined top to bottom</span>
                    )}
                    <button
                      className="small-btn"
                      disabled={full}
                      title="Add another line to this channel"
                      onClick={() => addLine(newMix(g.dest, g.items[g.items.length - 1].line.src))}
                    >
                      + Line
                    </button>
                  </div>
                </td>
              </tr>
              {g.items.map(({ line: mx, idx }, pos) => (
                <tr key={idx}>
                  <td>
                    <select value={mx.destCh} onChange={(e) => setLine(idx, { ...mx, destCh: +e.target.value })}>
                      {Array.from({ length: LTX_T8L_CHANNELS }, (_, c) => (
                        <option key={c} value={c}>
                          CH{c + 1}
                        </option>
                      ))}
                    </select>
                  </td>
                  <td>
                    <SourceSelect
                      value={mx.src}
                      options={sourceOptions(modelCfg, mx.src)}
                      status={status}
                      modelCfg={modelCfg}
                      preferInputs
                      onChange={(id) => setLine(idx, { ...mx, src: id })}
                    />
                  </td>
                  <td>
                    <NumberInput
                      min={-125}
                      max={125}
                      value={mx.weight}
                      onCommit={(v) => setLine(idx, { ...mx, weight: clamp(v, -125, 125) })}
                    />
                  </td>
                  <td>
                    <NumberInput
                      min={-100}
                      max={100}
                      value={mx.offset}
                      onCommit={(v) => setLine(idx, { ...mx, offset: clamp(v, -100, 100) })}
                    />
                  </td>
                  <td>
                    <NumberInput
                      min={-100}
                      max={100}
                      value={mx.expo}
                      onCommit={(v) => setLine(idx, { ...mx, expo: clamp(v, -100, 100) })}
                    />
                  </td>
                  <td>
                    <select value={mx.curveIdx} onChange={(e) => setLine(idx, { ...mx, curveIdx: +e.target.value })}>
                      <option value={0}>Expo</option>
                      {Array.from({ length: LTX_MAX_CURVES }, (_, c) => (
                        <option key={c} value={c + 1}>
                          CV{c + 1}
                        </option>
                      ))}
                    </select>
                  </td>
                  <td>
                    <SwitchSelect
                      value={mx.sw}
                      options={switchOptions(modelCfg, mx.sw)}
                      status={status}
                      modelCfg={modelCfg}
                      onChange={(id) => setLine(idx, { ...mx, sw: id })}
                    />
                  </td>
                  <td>
                    <select value={mx.mltpx} onChange={(e) => setLine(idx, { ...mx, mltpx: +e.target.value })}>
                      <option value={0}>Add</option>
                      <option value={1}>Multiply</option>
                      <option value={2}>Replace</option>
                    </select>
                  </td>
                  <td>
                    <select value={mx.slowUp} onChange={(e) => setLine(idx, { ...mx, slowUp: +e.target.value })}>
                      {slowOptions(mx.slowUp).map((v) => (
                        <option key={v} value={v}>
                          {slowLabel(v)}
                        </option>
                      ))}
                    </select>
                  </td>
                  <td>
                    <select value={mx.slowDown} onChange={(e) => setLine(idx, { ...mx, slowDown: +e.target.value })}>
                      {slowOptions(mx.slowDown).map((v) => (
                        <option key={v} value={v}>
                          {slowLabel(v)}
                        </option>
                      ))}
                    </select>
                  </td>
                  <td>
                    <input
                      type="checkbox"
                      checked={mx.midtoneBeep}
                      onChange={(e) => setLine(idx, { ...mx, midtoneBeep: e.target.checked })}
                    />
                  </td>
                  <td>
                    <div className="ltx-line-actions">
                      {g.items.length > 1 && (
                        <>
                          <button
                            className="small-btn"
                            title="Move up"
                            disabled={pos === 0}
                            onClick={() => move(idx, -1)}
                          >
                            ▲
                          </button>
                          <button
                            className="small-btn"
                            title="Move down"
                            disabled={pos === g.items.length - 1}
                            onClick={() => move(idx, 1)}
                          >
                            ▼
                          </button>
                        </>
                      )}
                      <button
                        className="small-btn danger"
                        title="Delete line"
                        onClick={() => setLine(idx, { ...mx, src: 0 })}
                      >
                        ×
                      </button>
                    </div>
                  </td>
                </tr>
              ))}
            </tbody>
          ))}
        </table>
      </div>
    </div>
  );
}
