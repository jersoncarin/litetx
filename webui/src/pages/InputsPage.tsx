import { LTX_MAX_CURVES, LtxInputLine, LtxLiveStatus, LtxModelConfig } from '../msp/litetxEngine';
import { SOURCE_NAMES } from '../lib/constants';
import { switchOptions } from '../lib/pickers';
import { clamp } from '../lib/util';
import { groupLines, insertLine, moveLine } from '../lib/lineGroups';
import { NumberInput } from '../components/NumberInput';
import { SourceSelect, SwitchSelect } from '../components/AutoSelect';
import { RadioActions } from '../hooks/useRadioActions';

interface InputsPageProps {
  status: LtxLiveStatus | null;
  modelCfg: LtxModelConfig;
  pushModelUpdate: RadioActions['pushModelUpdate'];
}

const INPUT_NAMES = ['I1:Ail', 'I2:Ele', 'I3:Thr', 'I4:Rud', 'I5:S1', 'I6', 'I7', 'I8'];
const used = (l: LtxInputLine) => l.src !== 0;
const destOf = (l: LtxInputLine) => l.destInput;

/* Inputs grouped per destination: multiple lines on one input provide dual rates */
export function InputsPage({ status, modelCfg, pushModelUpdate }: InputsPageProps) {
  const groups = groupLines(modelCfg.inputs, used, destOf);
  const full = !modelCfg.inputs.some((l) => !used(l));

  const setLine = (idx: number, next: LtxInputLine) => {
    const nextInputs = [...modelCfg.inputs];
    nextInputs[idx] = next;
    pushModelUpdate({ ...modelCfg, inputs: nextInputs });
  };
  const addLine = (line: LtxInputLine) => {
    const nextInputs = insertLine(modelCfg.inputs, used, destOf, line);
    if (nextInputs) pushModelUpdate({ ...modelCfg, inputs: nextInputs });
  };
  const move = (idx: number, dir: -1 | 1) => {
    pushModelUpdate({ ...modelCfg, inputs: moveLine(modelCfg.inputs, used, destOf, idx, dir) });
  };

  /* New input: the first one without lines, fed by its own stick */
  const addInput = () => {
    let dest = INPUT_NAMES.findIndex((_, i) => !groups.some((g) => g.dest === i));
    if (dest < 0) dest = 0;
    addLine({
      destInput: dest,
      src: dest < 5 ? dest + 1 : 1,
      weight: 100,
      offset: 0,
      expo: 0,
      curveIdx: 0,
      sw: 0,
      trimEn: true,
    });
  };

  return (
    <div>
      <div className="section-header">
        <span className="comm-title">Inputs</span>
        <button className="small-btn" disabled={full} onClick={addInput}>
          + Add Input
        </button>
      </div>

      <div className="table-scroll">
        <table className="ltx-table" style={{ minWidth: 820 }}>
          <thead>
            <tr>
              <th>Input</th>
              <th>Source</th>
              <th>Weight %</th>
              <th>Offset %</th>
              <th>Expo %</th>
              <th>Curve</th>
              <th>Switch</th>
              <th>Trim</th>
              <th />
            </tr>
          </thead>
          {groups.map((g) => (
            <tbody key={g.dest} className="ltx-group">
              <tr className="ltx-group-row">
                <td colSpan={9}>
                  <div className="ltx-group-head">
                    <span className="ltx-group-name">{INPUT_NAMES[g.dest] ?? `I${g.dest + 1}`}</span>
                    {g.items.length > 1 && (
                      <span className="ltx-group-hint">
                        {g.items.length} lines: the first one with its switch on is used
                      </span>
                    )}
                    <button
                      className="small-btn"
                      disabled={full}
                      title="Add another line to this input"
                      onClick={() => addLine({ ...g.items[g.items.length - 1].line, sw: 0 })}
                    >
                      + Line
                    </button>
                  </div>
                </td>
              </tr>
              {g.items.map(({ line: inp, idx }, pos) => (
                <tr key={idx}>
                  <td>
                    <select
                      value={inp.destInput}
                      onChange={(e) => setLine(idx, { ...inp, destInput: +e.target.value })}
                    >
                      {INPUT_NAMES.map((nm, i) => (
                        <option key={nm} value={i}>
                          {nm}
                        </option>
                      ))}
                    </select>
                  </td>
                  <td>
                    <SourceSelect
                      value={inp.src}
                      options={SOURCE_NAMES.slice(1, 6)}
                      status={status}
                      modelCfg={modelCfg}
                      onChange={(id) => setLine(idx, { ...inp, src: id })}
                    />
                  </td>
                  <td>
                    <NumberInput
                      min={-100}
                      max={100}
                      value={inp.weight}
                      onCommit={(v) => setLine(idx, { ...inp, weight: clamp(v, -100, 100) })}
                    />
                  </td>
                  <td>
                    <NumberInput
                      min={-100}
                      max={100}
                      value={inp.offset}
                      onCommit={(v) => setLine(idx, { ...inp, offset: clamp(v, -100, 100) })}
                    />
                  </td>
                  <td>
                    <NumberInput
                      min={-100}
                      max={100}
                      value={inp.expo}
                      onCommit={(v) => setLine(idx, { ...inp, expo: clamp(v, -100, 100) })}
                    />
                  </td>
                  <td>
                    <select value={inp.curveIdx} onChange={(e) => setLine(idx, { ...inp, curveIdx: +e.target.value })}>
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
                      value={inp.sw}
                      options={switchOptions(modelCfg, inp.sw)}
                      status={status}
                      modelCfg={modelCfg}
                      onChange={(id) => setLine(idx, { ...inp, sw: id })}
                    />
                  </td>
                  <td>
                    <input
                      type="checkbox"
                      checked={inp.trimEn}
                      onChange={(e) => setLine(idx, { ...inp, trimEn: e.target.checked })}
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
                        onClick={() => setLine(idx, { ...inp, src: 0 })}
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
