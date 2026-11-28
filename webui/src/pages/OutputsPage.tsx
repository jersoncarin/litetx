import { LtxLiveStatus, LtxModelConfig } from '../msp/litetxEngine';
import { clamp } from '../lib/util';
import { NumberInput } from '../components/NumberInput';
import { RadioActions } from '../hooks/useRadioActions';

interface OutputsPageProps {
  status: LtxLiveStatus;
  modelCfg: LtxModelConfig;
  pushModelUpdate: RadioActions['pushModelUpdate'];
}

export function OutputsPage({ status, modelCfg, pushModelUpdate }: OutputsPageProps) {
  return (
    <div>
      <div className="section-header">
        <span className="comm-title">Outputs (CH1–CH16)</span>
      </div>

      <div className="table-scroll">
        <table className="ltx-table" style={{ minWidth: 640 }}>
          <thead>
            <tr>
              <th>Channel</th>
              <th title="Centre shift in 0.1 % steps (500 = 50 %)">Subtrim 0.1 %</th>
              <th>Min %</th>
              <th>Max %</th>
              <th>Direction</th>
              <th title="Value this channel is held at while the sticks are being calibrated. The receiver's failsafe is set on the ELRS receiver.">
                Calib hold %
              </th>
              <th>Live Output</th>
            </tr>
          </thead>
          <tbody>
            {modelCfg.outputs.map((out, idx) => (
              <tr key={idx}>
                <td style={{ fontWeight: 700, color: '#3358e0' }}>CH{idx + 1}</td>
                <td>
                  <NumberInput
                    min={-500}
                    max={500}
                    value={out.subtrim}
                    onCommit={(parsed) => {
                      const nextOut = [...modelCfg.outputs];
                      nextOut[idx] = { ...out, subtrim: clamp(parsed, -500, 500) };
                      pushModelUpdate({ ...modelCfg, outputs: nextOut });
                    }}
                  />
                </td>
                <td>
                  <NumberInput
                    min={-125}
                    max={0}
                    value={out.minPct}
                    onCommit={(parsed) => {
                      const nextOut = [...modelCfg.outputs];
                      nextOut[idx] = { ...out, minPct: clamp(parsed, -125, 0) };
                      pushModelUpdate({ ...modelCfg, outputs: nextOut });
                    }}
                  />
                </td>
                <td>
                  <NumberInput
                    min={0}
                    max={125}
                    value={out.maxPct}
                    onCommit={(parsed) => {
                      const nextOut = [...modelCfg.outputs];
                      nextOut[idx] = { ...out, maxPct: clamp(parsed, 0, 125) };
                      pushModelUpdate({ ...modelCfg, outputs: nextOut });
                    }}
                  />
                </td>
                <td>
                  <button
                    className={`small-btn ${out.inverted ? 'danger' : 'ghost'}`}
                    onClick={() => {
                      const nextOut = [...modelCfg.outputs];
                      nextOut[idx] = { ...out, inverted: !out.inverted };
                      pushModelUpdate({ ...modelCfg, outputs: nextOut });
                    }}
                  >
                    {out.inverted ? 'Reverse' : 'Normal'}
                  </button>
                </td>
                <td>
                  <NumberInput
                    min={-100}
                    max={100}
                    value={out.failsafePct}
                    onCommit={(parsed) => {
                      const nextOut = [...modelCfg.outputs];
                      nextOut[idx] = { ...out, failsafePct: clamp(parsed, -100, 100) };
                      pushModelUpdate({ ...modelCfg, outputs: nextOut });
                    }}
                  />
                </td>
                <td style={{ fontWeight: 600 }}>
                  {status.chPwmUs[idx]} us ({status.chPct[idx]}%)
                </td>
              </tr>
            ))}
          </tbody>
        </table>
      </div>
    </div>
  );
}
