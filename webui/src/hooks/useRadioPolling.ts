import { useEffect, Dispatch, MutableRefObject, SetStateAction } from 'react';
import {
  MSP2_LTX_STATUS,
  MSP2_LTX_GET_GLOBAL,
  MSP2_LTX_GET_MODEL,
  MSP2_LTX_GET_MODEL_LIST,
  MSP2_LTX_ELRS_LUA_READ,
  MSP2_LTX_TELEMETRY,
  LtxLiveStatus,
  LtxGlobalConfig,
  LtxModelConfig,
  LtxElrsLuaState,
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
import { POLL_MAX_FAILURES } from '../lib/constants';
import { PageId } from '../lib/types';
import { toHex } from '../lib/util';
import { SendMspV2 } from './useMspTransport';

export interface RadioPollingDeps {
  connected: boolean;
  sendMspV2: SendMspV2;
  handleDisconnect: (reason?: string) => Promise<void>;
  statusRef: MutableRefObject<LtxLiveStatus | null>;
  powerStateRef: MutableRefObject<number>;
  lastModelIdxRef: MutableRefObject<number | null>;
  globalPollCountRef: MutableRefObject<number>;
  lastGlobalHexRef: MutableRefObject<string>;
  lastGlobalPushMsRef: MutableRefObject<number>;
  elrsTargetRef: MutableRefObject<number>;
  activePageRef: MutableRefObject<PageId>;
  setStatus: Dispatch<SetStateAction<LtxLiveStatus | null>>;
  setGlobalCfg: Dispatch<SetStateAction<LtxGlobalConfig | null>>;
  setModelNames: Dispatch<SetStateAction<string[]>>;
  setModelCfg: Dispatch<SetStateAction<LtxModelConfig | null>>;
  setElrsLua: Dispatch<SetStateAction<LtxElrsLuaState | null>>;
  setTelemetry: Dispatch<SetStateAction<LtxTelemetry | null>>;
}

// Refs and state setters are stable, so the effect only restarts on connected/sendMspV2/handleDisconnect;
// the loop reads live values through the refs to avoid stale closures.
export function useRadioPolling(deps: RadioPollingDeps) {
  const {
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
  } = deps;

  // Self-scheduling 20Hz poll loop (never overlaps, pauses in Passthrough, resyncs on handset model change)
  useEffect(() => {
    if (!connected) return;
    let active = true;
    let timerId: ReturnType<typeof setTimeout> | null = null;
    let consecutiveFailures = 0;

    const scheduleNext = (delayMs: number) => {
      if (!active) return;
      timerId = setTimeout(pollOnce, delayMs);
    };

    const readElrsLua = async () => {
      const elRes = await sendMspV2(MSP2_LTX_ELRS_LUA_READ);
      if (!active) return;
      if (elRes && elRes.ok && elRes.payload.length >= 36) {
        const nextElrs = unpackElrsLuaState(elRes.payload);
        elrsTargetRef.current = nextElrs.targetAddr || 0xee;
        setElrsLua(nextElrs);
      }
    };

    const readTelemetry = async () => {
      const tRes = await sendMspV2(MSP2_LTX_TELEMETRY);
      if (!active) return;
      if (tRes && tRes.ok && tRes.payload.length >= LTX_TELEM_SIZE) {
        setTelemetry(unpackTelemetry(tRes.payload));
      }
    };

    const pollOnce = async () => {
      if (!active) return;

      // Pause MSP polling while radio is in ESP32 bootloader passthrough
      if (powerStateRef.current === 5) {
        scheduleNext(250);
        return;
      }

      try {
        const res = await sendMspV2(MSP2_LTX_STATUS);
        if (!active) return;

        if (res && res.ok && res.payload.length >= 135) {
          consecutiveFailures = 0;
          const st = unpackStatusPayload(res.payload);
          const prevRfActive = statusRef.current?.intRfActive ?? null;
          statusRef.current = st;
          powerStateRef.current = st.powerState;
          const prevModelIdx = lastModelIdxRef.current;
          lastModelIdxRef.current = st.activeModelIdx;
          setStatus(st);
          const rfChanged = prevRfActive !== null && prevRfActive !== st.intRfActive;

          // Active model changed on handset (e.g. M+Power combo): resync global, list, model & ELRS cleanly
          if (prevModelIdx !== null && prevModelIdx !== st.activeModelIdx && st.powerState !== 5) {
            const glRes = await sendMspV2(MSP2_LTX_GET_GLOBAL);
            if (!active) return;
            if (glRes && glRes.ok && glRes.payload.length >= LTX_GLOBAL_SIZE) {
              lastGlobalHexRef.current = toHex(glRes.payload);
              setGlobalCfg(unpackGlobalConfig(glRes.payload));
            }

            const mlRes = await sendMspV2(MSP2_LTX_GET_MODEL_LIST);
            if (!active) return;
            if (mlRes && mlRes.ok && mlRes.payload.length >= 162) {
              setModelNames(unpackModelList(mlRes.payload).names);
            }

            const mdRes = await sendMspV2(MSP2_LTX_GET_MODEL, new Uint8Array([st.activeModelIdx]));
            if (!active) return;
            if (mdRes && mdRes.ok && mdRes.payload.length >= LTX_MODEL_SIZE) {
              setModelCfg(unpackModelConfig(mdRes.payload));
            }

            await readElrsLua();
          } else if (st.powerState !== 5 && (rfChanged || ++globalPollCountRef.current >= 10)) {
            globalPollCountRef.current = 0;
            const glRes = await sendMspV2(MSP2_LTX_GET_GLOBAL);
            if (!active) return;
            if (glRes && glRes.ok && glRes.payload.length >= LTX_GLOBAL_SIZE) {
              const hex = toHex(glRes.payload);
              if (hex !== lastGlobalHexRef.current && (rfChanged || Date.now() - lastGlobalPushMsRef.current > 1000)) {
                lastGlobalHexRef.current = hex;
                setGlobalCfg(unpackGlobalConfig(glRes.payload));
              }
            }
            if (rfChanged) {
              await readElrsLua();
            }
          } else if (st.powerState !== 5 && activePageRef.current === 'elrs') {
            await readElrsLua();
          } else if (st.powerState !== 5 && activePageRef.current === 'telemetry') {
            await readTelemetry();
          }
        } else {
          consecutiveFailures++;
          if (consecutiveFailures >= POLL_MAX_FAILURES) {
            handleDisconnect('Connection lost: invalid responses from radio.');
            return;
          }
        }
      } catch (err) {
        if (!active) return;
        if (
          err instanceof Error &&
          (err.message === 'Serial port closed' || err.name === 'NetworkError' || err.name === 'InvalidStateError')
        ) {
          handleDisconnect(err.message || 'Serial connection lost.');
          return;
        }
        consecutiveFailures++;
        if (consecutiveFailures >= POLL_MAX_FAILURES) {
          const reason = err instanceof Error ? err.message : 'Radio stopped responding';
          handleDisconnect(`Connection lost: ${reason}`);
          return;
        }
      }

      scheduleNext(50);
    };

    scheduleNext(50);
    return () => {
      active = false;
      if (timerId !== null) clearTimeout(timerId);
    };
  }, [connected, sendMspV2, handleDisconnect]);
}
