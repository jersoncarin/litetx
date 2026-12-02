import { useRef, useState } from 'react';
import {
  MSP2_LTX_ENTER_DFU,
  MSP2_LTX_FORCE_RF,
  LtxLiveStatus,
  LtxGlobalConfig,
  resetReasonLabel,
} from '../msp/litetxEngine';
import { APP_VERSION } from '../lib/constants';
import { clamp } from '../lib/util';
import { downloadRadioBackupBin, parseRadioBackupBin, readRadioBackupBin, writeRadioBackupBin } from '../lib/backup';
import { NumberInput } from '../components/NumberInput';
import { MspLogPanel } from '../components/MspLogPanel';
import { AlarmsPanel } from '../components/AlarmsPanel';
import { CalibrationPanel } from '../components/CalibrationPanel';
import { Radio } from '../hooks/useRadio';

interface SystemPageProps {
  section: 'sound' | 'calibration' | 'alarms' | 'tools' | 'log';
  status: LtxLiveStatus;
  globalCfg: LtxGlobalConfig;
  fwVersion: string;
  boardTarget: string;
  stickMode: number; // active model's stick mode, names the calibration axes
  calSaving: boolean;
  mspLog: string[];
  pushGlobalUpdate: Radio['pushGlobalUpdate'];
  handleCalibrationSave: Radio['handleCalibrationSave'];
  cancelCalibration: Radio['cancelCalibration'];
  togglePassthrough: Radio['togglePassthrough'];
  sendMspV2: Radio['sendMspV2'];
  syncAllFromFirmware: Radio['syncAllFromFirmware'];
  setNotice: Radio['setNotice'];
  onEnterDfuFlasher: (notice?: string) => void;
}

export function SystemPage({
  section,
  status,
  globalCfg,
  fwVersion,
  boardTarget,
  stickMode,
  calSaving,
  mspLog,
  pushGlobalUpdate,
  handleCalibrationSave,
  cancelCalibration,
  togglePassthrough,
  sendMspV2,
  syncAllFromFirmware,
  setNotice,
  onEnterDfuFlasher,
}: SystemPageProps) {
  const [backupBusy, setBackupBusy] = useState(false);
  const [forceRfBusy, setForceRfBusy] = useState(false);
  const importInputRef = useRef<HTMLInputElement | null>(null);

  const handleForceRfToggle = async (on: boolean) => {
    if (forceRfBusy) return;
    setForceRfBusy(true);
    try {
      const res = await sendMspV2(
        MSP2_LTX_FORCE_RF,
        new Uint8Array([on ? 1 : 0]),
        true,
        on ? 'MSP2_LTX_FORCE_RF_ON' : 'MSP2_LTX_FORCE_RF_OFF',
      );
      if (!res || !res.ok) {
        setNotice('Force RF Power request was rejected by radio.');
        return;
      }
      await syncAllFromFirmware();
      setNotice(
        on
          ? 'Emergency Force RF Power enabled (temporary—resets automatically on power-off or reboot).'
          : 'Emergency Force RF Power disabled.',
      );
    } catch (err) {
      const msg = err instanceof Error ? err.message : String(err);
      setNotice(`Force RF Power failed: ${msg}`);
    } finally {
      setForceRfBusy(false);
    }
  };

  const handleExportBackup = async () => {
    if (backupBusy) return;
    setBackupBusy(true);
    try {
      setNotice('Reading global settings and all 10 models from radio…');
      const image = await readRadioBackupBin(sendMspV2);
      const filename = downloadRadioBackupBin(image);
      setNotice(`Exported settings backup (${image.length} bytes) to ${filename}.`);
    } catch (err) {
      const msg = err instanceof Error ? err.message : String(err);
      setNotice(`Export failed: ${msg}`);
    } finally {
      setBackupBusy(false);
    }
  };

  const handleImportBackup = async (file: File) => {
    if (backupBusy) return;
    setBackupBusy(true);
    try {
      const buf = new Uint8Array(await file.arrayBuffer());
      const backup = parseRadioBackupBin(buf);
      await writeRadioBackupBin(sendMspV2, backup, (msg) => setNotice(msg));
      await syncAllFromFirmware();
      setNotice(
        `Imported global settings and ${backup.modelBytes.length} models from ${file.name} and saved to Flash.`,
      );
    } catch (err) {
      const msg = err instanceof Error ? err.message : String(err);
      setNotice(`Import failed: ${msg}`);
      try {
        await syncAllFromFirmware();
      } catch {
        // Ignore secondary resync failure
      }
    } finally {
      setBackupBusy(false);
    }
  };

  if (section === 'log') return <MspLogPanel mspLog={mspLog} />;

  if (section === 'alarms') {
    return (
      <div className="section-narrow">
        <AlarmsPanel globalCfg={globalCfg} pushGlobalUpdate={pushGlobalUpdate} />
      </div>
    );
  }

  if (section === 'sound') {
    return (
      <div className="section-narrow">
        <div className="panel-box">
          <div className="comm-title" style={{ marginBottom: 12 }}>
            Sound
          </div>

          <div className="setting-item">
            <span className="setting-label">Buzzer Audio</span>
            <input
              type="checkbox"
              checked={globalCfg.buzzerEnabled}
              onChange={(e) => {
                pushGlobalUpdate({ ...globalCfg, buzzerEnabled: e.target.checked });
              }}
            />
          </div>

          <div className="setting-item">
            <span className="setting-label">Buzzer Volume</span>
            <input
              type="range"
              min={1}
              max={100}
              value={globalCfg.buzzerVolume}
              onChange={(e) => {
                pushGlobalUpdate({ ...globalCfg, buzzerVolume: +e.target.value });
              }}
            />
          </div>

          <div className="setting-item">
            <span className="setting-label">Mix Midtone Beep</span>
            <input
              type="checkbox"
              checked={globalCfg.mixMidtoneBeep}
              onChange={(e) => {
                pushGlobalUpdate({ ...globalCfg, mixMidtoneBeep: e.target.checked });
              }}
            />
          </div>
        </div>
      </div>
    );
  }

  if (section === 'calibration') {
    return (
      <div>
        <div className="panel-box">
          <div className="comm-title" style={{ marginBottom: 12 }}>
            Stick Calibration
          </div>
          <CalibrationPanel
            status={status}
            globalCfg={globalCfg}
            stickMode={stickMode}
            calSaving={calSaving}
            handleCalibrationSave={handleCalibrationSave}
            cancelCalibration={cancelCalibration}
            sendMspV2={sendMspV2}
            syncAllFromFirmware={syncAllFromFirmware}
            setNotice={setNotice}
          />
        </div>

        <div className="panel-box section-narrow">
          <div className="comm-title" style={{ marginBottom: 12 }}>
            Stick Filter
          </div>
          <div className="setting-item">
            <span className="setting-label">ADC Filter</span>
            <div className="setting-control">
              <select
                value={globalCfg.adcWindowSize > 1 ? 1 : 0}
                onChange={(e) => {
                  pushGlobalUpdate({
                    ...globalCfg,
                    adcWindowSize: +e.target.value ? (globalCfg.adcWindowSize > 1 ? globalCfg.adcWindowSize : 8) : 0,
                  });
                }}
              >
                <option value={1}>ON</option>
                <option value={0}>OFF</option>
              </select>
              {globalCfg.adcWindowSize > 1 && (
                <NumberInput
                  min={2}
                  max={10}
                  value={globalCfg.adcWindowSize}
                  onCommit={(parsed) => {
                    pushGlobalUpdate({ ...globalCfg, adcWindowSize: clamp(parsed, 2, 10) });
                  }}
                />
              )}
            </div>
          </div>
          <div className="setting-note">
            Smooths out small stick jitter. ON averages the last 2–10 stick readings (the radio takes one every
            millisecond), and the value only moves when it changes by more than a few counts, so a resting stick stays
            still. More readings give steadier sticks but a slightly slower response (default 8 is about 8 ms). OFF uses
            every raw reading: the fastest response, but channels may flicker a little.
          </div>
        </div>
      </div>
    );
  }

  /* section === 'tools' */
  const canBackup = !backupBusy && status.powerState === 2;
  return (
    <div className="section-narrow">
      <div className="panel-box" style={{ marginBottom: 18 }}>
        <div className="comm-title" style={{ marginBottom: 12 }}>
          Radio Info
        </div>

        <div className="setting-item">
          <span className="setting-label">Firmware Version</span>
          <span className="elrs-ver-badge">{fwVersion ? `LiteTX ${fwVersion}` : 'Unknown'}</span>
        </div>

        <div className="setting-item">
          <span className="setting-label">Web Configurator</span>
          <span className="elrs-ver-badge">v{APP_VERSION}</span>
        </div>

        <div className="setting-item">
          <span className="setting-label">Hardware Target</span>
          <span style={{ fontWeight: 700, color: '#1e3a8a' }}>{boardTarget || 'T8L'}</span>
        </div>

        <div className="setting-item" style={{ marginBottom: 0 }}>
          <span className="setting-label">Last Boot</span>
          <span style={{ fontWeight: 600, color: '#475569' }}>{resetReasonLabel(status.resetReason)}</span>
        </div>
      </div>

      <div className="panel-box" style={{ marginBottom: 18 }}>
        <div className="comm-title" style={{ marginBottom: 12 }}>
          Settings Backup &amp; Restore
        </div>

        <div className="setting-item">
          <span className="setting-label">Export All Settings</span>
          <button className="small-btn" disabled={!canBackup} onClick={handleExportBackup}>
            {backupBusy ? 'Working…' : 'Export .bin'}
          </button>
        </div>

        <div className="setting-item">
          <span className="setting-label">Import Settings Backup</span>
          <div className="setting-control">
            <input
              ref={importInputRef}
              type="file"
              accept=".bin,application/octet-stream"
              style={{ display: 'none' }}
              onChange={(e) => {
                const file = e.target.files?.[0];
                e.target.value = '';
                if (file) handleImportBackup(file);
              }}
            />
            <button className="small-btn ghost" disabled={!canBackup} onClick={() => importInputRef.current?.click()}>
              {backupBusy ? 'Working…' : 'Import .bin'}
            </button>
          </div>
        </div>

        <div className="setting-note">
          Saves global settings, stick calibration, button mappings, alarms, and all 10 models to a single .bin backup
          file. Export a backup before updating firmware over USB, then import it back after reconnecting.
        </div>
      </div>

      <div className="panel-box">
        <div className="comm-title" style={{ marginBottom: 12 }}>
          Recovery, Passthrough &amp; DFU
        </div>

        <div className="setting-item">
          <span className="setting-label">Force RF Power (Recovery)</span>
          <label className="ltx-switch">
            <input
              type="checkbox"
              role="switch"
              disabled={forceRfBusy || status.powerState !== 2}
              checked={status.rfForceOn}
              onChange={(e) => {
                handleForceRfToggle(e.target.checked);
              }}
            />
            <span className="ltx-switch-track" />
            <span className="ltx-switch-text">{status.rfForceOn ? 'ON' : 'OFF'}</span>
          </label>
        </div>

        <div className="setting-note" style={{ marginBottom: 14 }}>
          Emergency recovery override: keeps the internal ELRS module powered ON even when RF is OFF, and disables
          silent-module auto-shutoff. Use this if an ELRS update reset serial pins or left the module unresponsive (so
          you can wait 60 s for the module&apos;s WiFi hotspot to fix settings, or start ELRS Passthrough to reflash).
          Temporary only—resets automatically when you power off or reboot.
        </div>

        <div className="setting-item">
          <span className="setting-label">ELRS Passthrough</span>
          <button className="small-btn" onClick={() => togglePassthrough(status.powerState)}>
            {status.powerState === 5 ? 'Exit Passthrough' : 'Start Passthrough'}
          </button>
        </div>

        <div className="setting-item">
          <span className="setting-label">Firmware Update (DFU)</span>
          <div className="setting-control">
            <button
              className="small-btn danger"
              onClick={async () => {
                try {
                  const res = await sendMspV2(MSP2_LTX_ENTER_DFU, new Uint8Array(0), true, 'MSP2_LTX_ENTER_DFU');
                  if (!res || !res.ok) {
                    setNotice(
                      !res ? 'No valid response from radio for DFU request.' : 'DFU request rejected (radio is off).',
                    );
                    return;
                  }
                  onEnterDfuFlasher(
                    'Radio rebooted into bootloader mode. Choose your firmware file and click Flash Firmware.',
                  );
                } catch (err) {
                  const msg = err instanceof Error ? err.message : String(err);
                  setNotice(`DFU request failed: ${msg}`);
                }
              }}
            >
              Enter DFU &amp; Flash
            </button>
          </div>
        </div>
      </div>
    </div>
  );
}
