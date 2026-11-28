import { MSP2_LTX_SELECT_MODEL, MSP2_LTX_RESET_MODEL, LtxLiveStatus, LtxModelConfig } from '../msp/litetxEngine';
import { Radio } from '../hooks/useRadio';

interface ModelsPageProps {
  status: LtxLiveStatus;
  modelCfg: LtxModelConfig;
  modelNames: string[];
  pushModelUpdate: Radio['pushModelUpdate'];
  sendMspV2: Radio['sendMspV2'];
  syncAllFromFirmware: Radio['syncAllFromFirmware'];
  setNotice: Radio['setNotice'];
}

export function ModelsPage({
  status,
  modelCfg,
  modelNames,
  pushModelUpdate,
  sendMspV2,
  syncAllFromFirmware,
  setNotice,
}: ModelsPageProps) {
  return (
    <div>
      <div className="section-header">
        <span className="comm-title">Models (10 Slots)</span>
      </div>

      <div className="setting-item">
        <span className="setting-label">Model Name</span>
        <div className="setting-control">
          <input
            type="text"
            maxLength={15}
            value={modelCfg.name}
            onChange={(e) => pushModelUpdate({ ...modelCfg, name: e.target.value })}
          />
          <select
            value={modelCfg.stickMode}
            onChange={(e) => pushModelUpdate({ ...modelCfg, stickMode: +e.target.value })}
          >
            <option value={1}>Mode 1</option>
            <option value={2}>Mode 2</option>
            <option value={3}>Mode 3</option>
            <option value={4}>Mode 4</option>
          </select>
        </div>
      </div>

      <div className="table-scroll">
        <table className="ltx-table" style={{ minWidth: 460 }}>
          <thead>
            <tr>
              <th>Slot</th>
              <th>Name</th>
              <th>Action</th>
            </tr>
          </thead>
          <tbody>
            {modelNames.map((nm, idx) => {
              const isAct = idx === status.activeModelIdx;
              return (
                <tr key={idx}>
                  <td style={{ fontWeight: 700, color: '#3358e0' }}>M{idx + 1}</td>
                  <td style={{ fontWeight: isAct ? 700 : 400 }}>{nm}</td>
                  <td style={{ display: 'flex', gap: 8 }}>
                    <button
                      className={`small-btn ${isAct ? 'ok' : ''}`}
                      onClick={async () => {
                        try {
                          const res = await sendMspV2(
                            MSP2_LTX_SELECT_MODEL,
                            new Uint8Array([idx]),
                            true,
                            'MSP2_LTX_SELECT_MODEL',
                          );
                          if (!res || !res.ok) {
                            setNotice('Failed to select model on radio.');
                          }
                          await syncAllFromFirmware();
                        } catch (err) {
                          const msg = err instanceof Error ? err.message : String(err);
                          setNotice(`Failed to select model: ${msg}`);
                        }
                      }}
                    >
                      {isAct ? 'Active' : 'Select'}
                    </button>
                    <button
                      className="small-btn ghost"
                      onClick={async () => {
                        try {
                          const res = await sendMspV2(
                            MSP2_LTX_RESET_MODEL,
                            new Uint8Array([idx]),
                            true,
                            'MSP2_LTX_RESET_MODEL',
                          );
                          if (!res || !res.ok) {
                            setNotice('Failed to reset model on radio.');
                          } else {
                            setNotice(`Model M${idx + 1} reset to defaults.`);
                          }
                          await syncAllFromFirmware();
                        } catch (err) {
                          const msg = err instanceof Error ? err.message : String(err);
                          setNotice(`Failed to reset model: ${msg}`);
                        }
                      }}
                    >
                      Reset
                    </button>
                  </td>
                </tr>
              );
            })}
          </tbody>
        </table>
      </div>
    </div>
  );
}
