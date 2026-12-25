import { LtxLiveStatus, LtxModelConfig, beepReasonLabel, isAbnormalReset, resetReasonLabel } from '../msp/litetxEngine';

interface RadioHeaderProps {
  status: LtxLiveStatus | null;
  modelCfg: LtxModelConfig | null;
  fwVersion?: string;
  handleSaveFlash: () => void;
  handleDisconnect: (reason?: string) => Promise<void>;
  onStartWalkthrough: () => void;
}

/* Compact radio status header (always includes Disconnect) */
export function RadioHeader({
  status,
  modelCfg,
  fwVersion,
  handleSaveFlash,
  handleDisconnect,
  onStartWalkthrough,
}: RadioHeaderProps) {
  const beepLabel = status ? beepReasonLabel(status.lastBeepReason) : '';
  const beepingNow = !!status && status.buzzerFreqHz > 0;
  const resetCode = status?.resetReason ?? 0;
  const resetBad = isAbnormalReset(resetCode);
  return status && modelCfg ? (
    <div className="edgetx-screen">
      <div className="etx-info">
        <div className="etx-model-title">{status.activeModelName}</div>
        <div className="etx-badges">
          <span className="etx-pill">Mode {modelCfg.stickMode}</span>
          {fwVersion && (
            <span className="etx-pill" title="LiteTX firmware version running on the radio">
              FW {fwVersion}
            </span>
          )}
          <span className={`etx-pill ${status.rfForceOn ? 'warn' : status.intRfActive ? 'on' : 'off'}`}>
            RF {status.rfForceOn ? 'FORCED ON' : status.intRfActive ? 'ON' : 'OFF'}
          </span>
          {resetCode > 0 && (
            <span className={`etx-pill ${resetBad ? 'off' : ''}`} title="Hardware cause of the last MCU boot/reset">
              {resetBad ? 'Reset' : 'Boot'}: {resetReasonLabel(resetCode)}
            </span>
          )}
          {beepLabel && (
            <span className={`etx-pill ${beepingNow ? 'warn' : ''}`} title="Last buzzer trigger">
              Beep: {beepLabel}
            </span>
          )}
          {status.ramStateDirty && <span className="etx-pill warn">Unsaved Changes</span>}
        </div>
      </div>

      {/* Centered 4-LED + 2 Trim LEDs */}
      <div className="etx-leds">
        <div className="led-bar-box">
          <span style={{ fontSize: '0.82em', fontWeight: 700, color: '#3358e0' }}>LED</span>
          {[0, 1, 2, 3].map((i) => (
            <div key={i} className={`led-dot ${status.leds[i] ? 'on' : ''}`} />
          ))}
          <span style={{ fontSize: '0.82em', fontWeight: 700, color: '#64748b', marginLeft: 10 }}>TRIM</span>
          <div className={`led-dot trim ${status.leds[4] ? 'on' : ''}`} />
          <div className={`led-dot trim ${status.leds[5] ? 'on' : ''}`} />
        </div>
      </div>

      <div className="etx-actions">
        <button className="small-btn ghost" onClick={onStartWalkthrough} title="Open the guided walkthrough">
          Walkthrough
        </button>
        <button className="small-btn" disabled={!status.ramStateDirty} onClick={handleSaveFlash}>
          Save changes
        </button>
        <button
          className="small-btn danger"
          onClick={() => {
            handleDisconnect();
          }}
        >
          Disconnect
        </button>
      </div>
    </div>
  ) : (
    <div className="edgetx-screen">
      <div className="etx-info">
        <div className="etx-model-title">Syncing radio...</div>
      </div>
      <div />
      <div className="etx-actions">
        <button
          className="small-btn danger"
          onClick={() => {
            handleDisconnect();
          }}
        >
          Disconnect
        </button>
      </div>
    </div>
  );
}
