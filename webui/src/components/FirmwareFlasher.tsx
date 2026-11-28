import { useRef, useState } from 'react';
import {
  FlashProgress,
  FirmwareValidation,
  T8lBootloaderSession,
  isWebSerialAvailable,
  sendEnterBootloader,
  validateT8lFirmware,
} from '../msp/t8lFlasher';

interface FirmwareFlasherProps {
  onBack?: () => void;
  initialNotice?: string;
}

type FlashPhase = 'idle' | 'entering_dfu' | 'flashing' | 'exiting_dfu' | 'done' | 'error';

/* Simple USB firmware flasher for the radio bootloader */
export function FirmwareFlasher({ onBack, initialNotice }: FirmwareFlasherProps) {
  const [fileName, setFileName] = useState<string>('');
  const [fileData, setFileData] = useState<Uint8Array | null>(null);
  const [validation, setValidation] = useState<FirmwareValidation | null>(null);
  const [autoExit, setAutoExit] = useState<boolean>(true);
  const [phase, setPhase] = useState<FlashPhase>('idle');
  const [progress, setProgress] = useState<FlashProgress | null>(null);
  const [statusMsg, setStatusMsg] = useState<string>(initialNotice ?? '');
  const [logs, setLogs] = useState<string[]>([]);
  const abortRef = useRef<AbortController | null>(null);
  const fileInputRef = useRef<HTMLInputElement | null>(null);

  const busy = phase === 'entering_dfu' || phase === 'flashing' || phase === 'exiting_dfu';
  const serialOk = isWebSerialAvailable();

  const addLog = (msg: string) => {
    const ts = new Date().toLocaleTimeString([], { hour12: false });
    setLogs((prev) => [`[${ts}] ${msg}`, ...prev.slice(0, 59)]);
  };

  const loadFile = async (file: File | undefined) => {
    if (!file) return;
    const buf = new Uint8Array(await file.arrayBuffer());
    const v = validateT8lFirmware(buf);
    setFileName(file.name);
    setFileData(buf);
    setValidation(v);
    setProgress(null);
    if (v.ok) {
      setStatusMsg('');
      setPhase('idle');
      addLog(`Loaded ${file.name} (${(v.size / 1024).toFixed(1)} KB).`);
    } else {
      setStatusMsg(v.error ?? 'Invalid firmware file.');
      setPhase('error');
    }
  };

  const handleEnterBootloader = async () => {
    if (busy) return;
    setPhase('entering_dfu');
    setStatusMsg('Select your radio COM port...');
    try {
      await sendEnterBootloader(addLog);
      setPhase('idle');
      setStatusMsg('Radio rebooted into bootloader mode. Choose your firmware file and click Flash Firmware.');
    } catch (err) {
      const msg = err instanceof Error ? err.message : String(err);
      addLog(`Enter bootloader failed: ${msg}`);
      setStatusMsg(msg);
      setPhase('error');
    }
  };

  const handleFlash = async () => {
    if (busy || !fileData || !validation?.ok) return;
    const ctrl = new AbortController();
    abortRef.current = ctrl;
    setPhase('flashing');
    setProgress({ sent: 0, total: fileData.length, packet: 0, totalPackets: Math.ceil(fileData.length / 1024) });
    setStatusMsg('Select the bootloader COM port...');

    let session: T8lBootloaderSession | null = null;
    try {
      session = await T8lBootloaderSession.open(addLog);
      setStatusMsg('Connecting to bootloader...');
      await session.triggerDownloadMode(addLog, ctrl.signal);
      setStatusMsg('Flashing firmware...');
      await session.ymodemSend(
        fileData,
        fileName,
        (p) => {
          setProgress(p);
          const pct = p.total > 0 ? Math.round((p.sent / p.total) * 100) : 0;
          setStatusMsg(`Flashing ${pct}%...`);
        },
        addLog,
        ctrl.signal,
      );

      if (autoExit) {
        setPhase('exiting_dfu');
        setStatusMsg('Rebooting radio...');
        const rebooted = await session.exitBootloader(addLog);
        setPhase('done');
        setStatusMsg(
          rebooted
            ? 'Flash complete! Hold M + Power to reconnect in USB mode.'
            : 'Flash complete! Power-cycle the radio to boot the new firmware.',
        );
      } else {
        setPhase('done');
        setStatusMsg('Flash complete! Click "Reboot Radio" or power-cycle the radio.');
      }
    } catch (err) {
      const msg = err instanceof Error ? err.message : String(err);
      addLog(`Flash failed: ${msg}`);
      setStatusMsg(msg);
      setPhase('error');
    } finally {
      abortRef.current = null;
      if (session) await session.close();
    }
  };

  const handleRebootOnly = async () => {
    if (busy) return;
    setPhase('exiting_dfu');
    setStatusMsg('Select the bootloader COM port...');
    let session: T8lBootloaderSession | null = null;
    try {
      session = await T8lBootloaderSession.open(addLog);
      const rebooted = await session.exitBootloader(addLog);
      setPhase(rebooted ? 'done' : 'idle');
      setStatusMsg(rebooted ? 'Radio rebooted.' : 'No automatic reboot detected. Power-cycle the radio manually.');
    } catch (err) {
      const msg = err instanceof Error ? err.message : String(err);
      addLog(`Reboot failed: ${msg}`);
      setStatusMsg(msg);
      setPhase('error');
    } finally {
      if (session) await session.close();
    }
  };

  const handleCancel = () => {
    abortRef.current?.abort();
  };

  const pct = progress && progress.total > 0 ? Math.min(100, Math.round((progress.sent / progress.total) * 100)) : 0;

  return (
    <div className="flasher-box">
      <div className="flasher-head">
        <div>
          <div className="comm-title">Firmware Flasher</div>
          <div className="flasher-sub">Flash or update firmware on your radio over USB.</div>
        </div>
        {onBack && (
          <button className="small-btn ghost" disabled={busy} onClick={onBack}>
            Back to Connect
          </button>
        )}
      </div>

      {!serialOk && (
        <div className="connect-error" role="alert" style={{ marginBottom: 12 }}>
          <strong>USB serial unavailable</strong>
          <span>Use Chrome or Edge on a desktop computer to flash firmware over USB.</span>
        </div>
      )}

      {/* Step 1: Enter bootloader */}
      <div className="flasher-step">
        <div className="flasher-step-title">1. Put Radio in Bootloader Mode</div>
        <div className="flasher-step-desc">
          Turn on your radio in USB mode (hold <strong>M + Power</strong>) and click <strong>Enter Bootloader</strong>{' '}
          (works on both LiteTX and stock firmware). For recovery from any state, hold{' '}
          <strong>SA + SD + M + Power</strong> for ~1 s while plugging in USB.
        </div>
        <div className="flasher-actions">
          <button className="small-btn ghost" disabled={!serialOk || busy} onClick={handleEnterBootloader}>
            {phase === 'entering_dfu' ? 'Rebooting...' : 'Enter Bootloader'}
          </button>
          <button className="small-btn ghost" disabled={!serialOk || busy} onClick={handleRebootOnly}>
            Reboot Radio
          </button>
        </div>
      </div>

      {/* Step 2: Select .bin */}
      <div className="flasher-step">
        <div className="flasher-step-title">2. Choose Firmware File</div>
        <input
          ref={fileInputRef}
          type="file"
          accept=".bin,application/octet-stream"
          style={{ display: 'none' }}
          onChange={(e) => {
            loadFile(e.target.files?.[0]);
          }}
        />
        <div
          className={`flasher-dropzone${fileName ? ' has-file' : ''}`}
          onClick={() => {
            if (!busy) fileInputRef.current?.click();
          }}
          onDragOver={(e) => e.preventDefault()}
          onDrop={(e) => {
            e.preventDefault();
            if (!busy) loadFile(e.dataTransfer.files?.[0]);
          }}
        >
          {fileName ? (
            <>
              <strong>{fileName}</strong>
              {validation && (
                <span className="flasher-file-meta">
                  {(validation.size / 1024).toFixed(1)} KB ({validation.size.toLocaleString()} bytes)
                </span>
              )}
            </>
          ) : (
            <span>
              Click or drop a <code>.bin</code> firmware file here
            </span>
          )}
        </div>

        {validation && validation.ok && <div className="flasher-badge ok">Firmware file ready</div>}
        {validation?.warning && <div className="flasher-badge warn">{validation.warning}</div>}
        {validation && !validation.ok && <div className="flasher-badge err">{validation.error}</div>}
      </div>

      {/* Step 3: Flash */}
      <div className="flasher-step">
        <div className="flasher-step-title">3. Flash Firmware</div>
        <label className="flasher-check">
          <input type="checkbox" checked={autoExit} disabled={busy} onChange={(e) => setAutoExit(e.target.checked)} />
          <span>Reboot radio automatically after flashing</span>
        </label>

        <div className="flasher-actions" style={{ marginTop: 10 }}>
          <button
            className="connect-btn"
            style={{ flex: 1 }}
            disabled={!serialOk || busy || !validation?.ok}
            onClick={handleFlash}
          >
            {phase === 'flashing' ? `Flashing ${pct}%...` : phase === 'exiting_dfu' ? 'Rebooting...' : 'Flash Firmware'}
          </button>
          {phase === 'flashing' && (
            <button className="small-btn danger" onClick={handleCancel}>
              Cancel
            </button>
          )}
        </div>

        {progress && (
          <div className="flasher-progress-wrap">
            <div className="flasher-progress-track">
              <div className="flasher-progress-fill" style={{ width: `${pct}%` }} />
            </div>
            <div className="flasher-progress-text">
              {pct}% ({(progress.sent / 1024).toFixed(1)} / {(progress.total / 1024).toFixed(1)} KB)
            </div>
          </div>
        )}

        {statusMsg && (
          <div className={`flasher-status ${phase === 'error' ? 'err' : phase === 'done' ? 'ok' : ''}`}>
            {statusMsg}
          </div>
        )}
      </div>

      {logs.length > 0 && (
        <div className="flasher-log">
          {logs.map((line, idx) => (
            <div key={idx}>{line}</div>
          ))}
        </div>
      )}
    </div>
  );
}
