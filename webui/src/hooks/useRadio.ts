import { useState, useEffect, useRef, useCallback } from 'react';
import {
  MSP2_LTX_STATUS,
  MSP2_LTX_GET_GLOBAL,
  MSP2_LTX_GET_MODEL,
  MSP2_LTX_GET_MODEL_LIST,
  MSP2_LTX_ELRS_LUA_READ,
  MSP2_LTX_TELEMETRY,
  MSP_FC_VERSION,
  MSP_BOARD_INFO,
  LtxLiveStatus,
  LtxGlobalConfig,
  LtxModelConfig,
  LtxElrsLuaState,
  LtxElrsField,
  LtxTelemetry,
  unpackStatusPayload,
  unpackGlobalConfig,
  unpackModelConfig,
  unpackModelList,
  unpackElrsLuaState,
  unpackTelemetry,
  LTX_GLOBAL_SIZE,
  LTX_MODEL_SIZE,
  LTX_TELEM_SIZE,
} from '../msp/litetxEngine';
import { PageId } from '../lib/types';
import { useMspTransport } from './useMspTransport';
import { useRadioPolling } from './useRadioPolling';
import { useRadioActions } from './useRadioActions';
import { toHex } from '../lib/util';
import { friendlySerialError, FirmwareMismatchError } from '../lib/errors';

interface WebSerialPort {
  open: (opts: { baudRate: number }) => Promise<void>;
  close: () => Promise<void>;
  writable: WritableStream<Uint8Array> | null;
  readable: ReadableStream<Uint8Array> | null;
}

interface WebSerialApi extends EventTarget {
  requestPort: () => Promise<WebSerialPort>;
}

function getWebSerial(): WebSerialApi | undefined {
  return (navigator as unknown as { serial?: WebSerialApi }).serial;
}

/* All radio connection state: connect/disconnect, full firmware sync, background polling, and actions. */
export function useRadio() {
  const [connected, setConnected] = useState(false);
  const [connecting, setConnecting] = useState(false);
  const [activePage, setActivePage] = useState<PageId>('channels');
  const [connectError, setConnectError] = useState<string>('');
  const [notice, setNotice] = useState<string>('');

  const [status, setStatus] = useState<LtxLiveStatus | null>(null);
  const [globalCfg, setGlobalCfg] = useState<LtxGlobalConfig | null>(null);
  const [modelCfg, setModelCfg] = useState<LtxModelConfig | null>(null);
  const [modelNames, setModelNames] = useState<string[]>([]);
  const [elrsLua, setElrsLua] = useState<LtxElrsLuaState | null>(null);
  const [telemetry, setTelemetry] = useState<LtxTelemetry | null>(null);
  const [fwVersion, setFwVersion] = useState<string>('');
  const [boardTarget, setBoardTarget] = useState<string>('');
  const [cmdModalField, setCmdModalField] = useState<LtxElrsField | null>(null);
  const [calSaving, setCalSaving] = useState(false);

  const {
    mspLog,
    serialWriterRef,
    serialReaderRef,
    serialPortRef,
    serialRxBufRef,
    pendingSerialReadRef,
    closeSerialPort,
    sendMspV2,
  } = useMspTransport();

  const connectingRef = useRef(false);
  const activePageRef = useRef<PageId>('channels');
  const statusRef = useRef<LtxLiveStatus | null>(null);
  const powerStateRef = useRef<number>(0);
  const lastModelIdxRef = useRef<number | null>(null);
  // Radio-side settings changes (e.g. Next LED Mode / Mute Buzzer buttons) are picked up by
  // re-reading the global config every few polls; skipped right after our own SET_GLOBAL.
  const globalPollCountRef = useRef(0);
  const lastGlobalHexRef = useRef('');
  const lastGlobalPushMsRef = useRef(0);
  const elrsTargetRef = useRef<number>(0xee);

  const cmdTimerRef = useRef<ReturnType<typeof setTimeout> | null>(null);
  const cmdPollerRef = useRef<ReturnType<typeof setTimeout> | null>(null); // self-rescheduling, never overlaps
  const calSavingRef = useRef(false);
  const calAbortRef = useRef(false);

  const clearElrsModalTimers = useCallback(() => {
    if (cmdTimerRef.current !== null) {
      clearTimeout(cmdTimerRef.current);
      cmdTimerRef.current = null;
    }
    if (cmdPollerRef.current !== null) {
      clearTimeout(cmdPollerRef.current);
      cmdPollerRef.current = null;
    }
  }, []);

  // Sync Global Config, Active Model, and 10-Model List from the radio
  const syncAllFromFirmware = useCallback(
    async (requireInitial = false) => {
      let nextStatus: LtxLiveStatus | null = null;
      let nextGlobal: LtxGlobalConfig | null = null;
      let nextModel: LtxModelConfig | null = null;

      const stRes = await sendMspV2(
        MSP2_LTX_STATUS,
        new Uint8Array(requireInitial ? [1] : []),
        true,
        'MSP2_LTX_STATUS',
      );
      if (stRes && stRes.ok && stRes.payload.length >= 135) {
        nextStatus = unpackStatusPayload(stRes.payload);
        statusRef.current = nextStatus;
        powerStateRef.current = nextStatus.powerState;
        lastModelIdxRef.current = nextStatus.activeModelIdx;
        setStatus(nextStatus);
      }

      const verRes = await sendMspV2(MSP_FC_VERSION, new Uint8Array(0), false, 'MSP_FC_VERSION');
      const detectedFw =
        verRes && verRes.ok && verRes.payload.length >= 3
          ? `v${verRes.payload[0]}.${verRes.payload[1]}.${verRes.payload[2]}`
          : '';
      if (detectedFw) setFwVersion(detectedFw);

      const brdRes = await sendMspV2(MSP_BOARD_INFO, new Uint8Array(0), false, 'MSP_BOARD_INFO');
      if (brdRes && brdRes.ok && brdRes.payload.length >= 4) {
        const id = new TextDecoder().decode(brdRes.payload.subarray(0, 4)).trim();
        if (id) setBoardTarget(id);
      }

      const glRes = await sendMspV2(MSP2_LTX_GET_GLOBAL, new Uint8Array(0), true, 'MSP2_LTX_GET_GLOBAL');
      if (requireInitial && glRes && glRes.ok && glRes.payload.length !== LTX_GLOBAL_SIZE) {
        // Settings layout differs: the radio firmware and this configurator are different versions
        throw new FirmwareMismatchError(glRes.payload.length < LTX_GLOBAL_SIZE, detectedFw);
      }
      if (glRes && glRes.ok && glRes.payload.length >= LTX_GLOBAL_SIZE) {
        nextGlobal = unpackGlobalConfig(glRes.payload);
        lastGlobalHexRef.current = toHex(glRes.payload);
        setGlobalCfg(nextGlobal);
      }

      const mlRes = await sendMspV2(MSP2_LTX_GET_MODEL_LIST, new Uint8Array(0), true, 'MSP2_LTX_GET_MODEL_LIST');
      if (mlRes && mlRes.ok && mlRes.payload.length >= 162) {
        setModelNames(unpackModelList(mlRes.payload).names);
      }

      const mdRes = await sendMspV2(MSP2_LTX_GET_MODEL, new Uint8Array([0xff]), true, 'MSP2_LTX_GET_MODEL');
      if (requireInitial && mdRes && mdRes.ok && mdRes.payload.length !== LTX_MODEL_SIZE) {
        throw new FirmwareMismatchError(mdRes.payload.length < LTX_MODEL_SIZE, detectedFw);
      }
      if (mdRes && mdRes.ok && mdRes.payload.length >= LTX_MODEL_SIZE) {
        nextModel = unpackModelConfig(mdRes.payload);
        setModelCfg(nextModel);
      }

      const elRes = await sendMspV2(MSP2_LTX_ELRS_LUA_READ, new Uint8Array(0), false);
      if (elRes && elRes.ok && elRes.payload.length >= 36) {
        const nextElrs = unpackElrsLuaState(elRes.payload);
        elrsTargetRef.current = nextElrs.targetAddr || 0xee;
        setElrsLua(nextElrs);
      }

      if (requireInitial && (!nextStatus || !nextGlobal || !nextModel)) {
        const missing: string[] = [];
        if (!nextStatus) missing.push('status');
        if (!nextGlobal) missing.push('global config');
        if (!nextModel) missing.push('active model');
        const hint = nextStatus ? '' : ' If the radio is in ELRS Passthrough, hold Power for 3 s to exit it first.';
        throw new Error(`Failed to load ${missing.join(', ')} from LiteTX firmware.${hint}`);
      }
    },
    [sendMspV2],
  );

  const handleDisconnect = useCallback(
    async (reason?: string) => {
      calAbortRef.current = true;
      calSavingRef.current = false;
      setCalSaving(false);
      clearElrsModalTimers();
      setConnected(false);
      statusRef.current = null;
      powerStateRef.current = 0;
      lastModelIdxRef.current = null;
      globalPollCountRef.current = 0;
      lastGlobalHexRef.current = '';
      elrsTargetRef.current = 0xee;
      setStatus(null);
      setGlobalCfg(null);
      setModelCfg(null);
      setModelNames([]);
      setElrsLua(null);
      setTelemetry(null);
      setFwVersion('');
      setBoardTarget('');
      setCmdModalField(null);
      setNotice('');
      if (typeof reason === 'string' && reason.length > 0) {
        setConnectError(reason);
      }
      await closeSerialPort();
    },
    [clearElrsModalTimers, closeSerialPort],
  );

  // Connect to Hardware USB VCP via WebSerial
  const handleConnectWebSerial = async () => {
    if (connectingRef.current) return;
    const serial = getWebSerial();
    if (!serial) {
      setConnectError('This browser cannot use USB serial ports. Use Chrome or Edge on a computer.');
      return;
    }
    connectingRef.current = true;
    setConnecting(true);
    setConnectError('');
    let stage: 'select' | 'open' | 'sync' = 'select';
    try {
      const port = await serial.requestPort();
      stage = 'open';
      await port.open({ baudRate: 420000 });
      stage = 'sync';
      serialPortRef.current = port;
      if (!port.readable || !port.writable) {
        throw new Error('Serial port is not readable/writable.');
      }
      serialRxBufRef.current = new Uint8Array(0);
      pendingSerialReadRef.current = null;
      serialWriterRef.current = port.writable.getWriter();
      serialReaderRef.current = port.readable.getReader();
      await syncAllFromFirmware(true);
      setConnected(true);
    } catch (err) {
      await closeSerialPort();
      statusRef.current = null;
      powerStateRef.current = 0;
      lastModelIdxRef.current = null;
      globalPollCountRef.current = 0;
      lastGlobalHexRef.current = '';
      setStatus(null);
      setGlobalCfg(null);
      setModelCfg(null);
      setModelNames([]);
      setElrsLua(null);
      setTelemetry(null);
      setFwVersion('');
      setBoardTarget('');
      setConnectError(friendlySerialError(err, stage));
    } finally {
      connectingRef.current = false;
      setConnecting(false);
    }
  };

  // Unmount cleanup
  useEffect(() => {
    return () => {
      calAbortRef.current = true;
      clearElrsModalTimers();
      closeSerialPort();
    };
  }, [clearElrsModalTimers, closeSerialPort]);

  // Listen to WebSerial hardware disconnect events for the active port
  useEffect(() => {
    const serial = getWebSerial();
    if (!serial) return;
    const onSerialDisconnect = (ev: Event) => {
      const evWithPort = ev as Event & { port?: unknown };
      const disconnectedPort = evWithPort.port ?? (ev.target !== serial ? ev.target : null);
      if (serialPortRef.current && (!disconnectedPort || disconnectedPort === serialPortRef.current)) {
        handleDisconnect('USB serial device disconnected.');
      }
    };
    serial.addEventListener('disconnect', onSerialDisconnect);
    return () => {
      serial.removeEventListener('disconnect', onSerialDisconnect);
    };
  }, [handleDisconnect]);

  // Keep activePageRef synced, clear ELRS modal when leaving ELRS tab, and trigger immediate tab reads
  useEffect(() => {
    activePageRef.current = activePage;
    if (activePage !== 'elrs') {
      clearElrsModalTimers();
      setCmdModalField(null);
    }
    if (!connected || powerStateRef.current === 5) return;
    if (activePage !== 'elrs' && activePage !== 'telemetry') return;
    let cancelled = false;
    if (activePage === 'elrs') {
      sendMspV2(MSP2_LTX_ELRS_LUA_READ)
        .then((elRes) => {
          if (!cancelled && elRes && elRes.ok && elRes.payload.length >= 36) {
            const nextElrs = unpackElrsLuaState(elRes.payload);
            elrsTargetRef.current = nextElrs.targetAddr || 0xee;
            setElrsLua(nextElrs);
          }
        })
        .catch(() => {
          // Polling loop handles persistent link errors
        });
    } else {
      sendMspV2(MSP2_LTX_TELEMETRY)
        .then((tRes) => {
          if (!cancelled && tRes && tRes.ok && tRes.payload.length >= LTX_TELEM_SIZE) {
            setTelemetry(unpackTelemetry(tRes.payload));
          }
        })
        .catch(() => {
          // Polling loop handles persistent link errors
        });
    }
    return () => {
      cancelled = true;
    };
  }, [activePage, connected, sendMspV2, clearElrsModalTimers]);

  useRadioPolling({
    connected,
    sendMspV2,
    handleDisconnect,
    statusRef,
    powerStateRef,
    lastModelIdxRef,
    globalPollCountRef,
    lastGlobalHexRef,
    lastGlobalPushMsRef,
    elrsTargetRef,
    activePageRef,
    setStatus,
    setGlobalCfg,
    setModelNames,
    setModelCfg,
    setElrsLua,
    setTelemetry,
  });

  const actions = useRadioActions({
    sendMspV2,
    syncAllFromFirmware,
    clearElrsModalTimers,
    elrsLua,
    setNotice,
    setStatus,
    setGlobalCfg,
    setModelCfg,
    setModelNames,
    setElrsLua,
    setCmdModalField,
    setCalSaving,
    statusRef,
    powerStateRef,
    lastGlobalPushMsRef,
    lastGlobalHexRef,
    elrsTargetRef,
    calSavingRef,
    calAbortRef,
    cmdTimerRef,
    cmdPollerRef,
    activePageRef,
  });

  return {
    connected,
    connecting,
    activePage,
    setActivePage,
    connectError,
    notice,
    setNotice,
    status,
    globalCfg,
    modelCfg,
    modelNames,
    elrsLua,
    telemetry,
    setTelemetry,
    fwVersion,
    boardTarget,
    cmdModalField,
    setCmdModalField,
    calSaving,
    mspLog,
    sendMspV2,
    syncAllFromFirmware,
    clearElrsModalTimers,
    handleDisconnect,
    handleConnectWebSerial,
    ...actions,
  };
}

export type Radio = ReturnType<typeof useRadio>;
