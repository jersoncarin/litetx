import { useCallback, useRef, Dispatch, MutableRefObject, SetStateAction } from 'react';
import {
  MSP2_LTX_SET_GLOBAL,
  MSP2_LTX_SET_MODEL,
  MSP2_LTX_CALIBRATE,
  MSP2_LTX_PASSTHROUGH,
  MSP2_LTX_ELRS_LUA_RELOAD,
  MSP2_LTX_ELRS_LUA_READ,
  MSP2_LTX_ELRS_LUA_WRITE,
  MSP2_LTX_SAVE_FLASH,
  LtxLiveStatus,
  LtxGlobalConfig,
  LtxModelConfig,
  LtxElrsLuaState,
  LtxElrsField,
  packGlobalConfig,
  packModelConfig,
  unpackElrsLuaState,
} from '../msp/litetxEngine';
import { PageId } from '../lib/types';
import { SendMspV2 } from './useMspTransport';
import { errorMessage } from '../lib/errors';
import { toHex, isElrsBindCommand } from '../lib/util';

export interface RadioActionsDeps {
  sendMspV2: SendMspV2;
  syncAllFromFirmware: (requireInitial?: boolean) => Promise<void>;
  clearElrsModalTimers: () => void;
  elrsLua: LtxElrsLuaState | null;
  setNotice: Dispatch<SetStateAction<string>>;
  setStatus: Dispatch<SetStateAction<LtxLiveStatus | null>>;
  setGlobalCfg: Dispatch<SetStateAction<LtxGlobalConfig | null>>;
  setModelCfg: Dispatch<SetStateAction<LtxModelConfig | null>>;
  setModelNames: Dispatch<SetStateAction<string[]>>;
  setElrsLua: Dispatch<SetStateAction<LtxElrsLuaState | null>>;
  setCmdModalField: Dispatch<SetStateAction<LtxElrsField | null>>;
  setCalSaving: Dispatch<SetStateAction<boolean>>;
  statusRef: MutableRefObject<LtxLiveStatus | null>;
  powerStateRef: MutableRefObject<number>;
  lastGlobalPushMsRef: MutableRefObject<number>;
  lastGlobalHexRef: MutableRefObject<string>;
  elrsTargetRef: MutableRefObject<number>;
  calSavingRef: MutableRefObject<boolean>;
  calAbortRef: MutableRefObject<boolean>;
  cmdTimerRef: MutableRefObject<ReturnType<typeof setTimeout> | null>;
  cmdPollerRef: MutableRefObject<ReturnType<typeof setTimeout> | null>;
  activePageRef: MutableRefObject<PageId>;
}

/* Write-side radio actions (model/global push, flash save, calibration, passthrough, ELRS params).
 * Plain functions are recreated every render exactly like the original inline handlers. */
export function useRadioActions(deps: RadioActionsDeps) {
  const {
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
  } = deps;
  const cmdTargetRef = useRef<number>(0xee); // device the open ELRS command runs on

  // Write updated Model Config to C firmware via MSP2_LTX_SET_MODEL
  const pushModelUpdate = async (nextModel: LtxModelConfig, explicitTrims = false): Promise<boolean> => {
    const liveStatus = statusRef.current;
    const mergedModel: LtxModelConfig =
      !explicitTrims && liveStatus && liveStatus.activeModelIdx === nextModel.modelId
        ? { ...nextModel, trims: [...liveStatus.trims] }
        : nextModel;

    setModelCfg(mergedModel);
    try {
      const bytes = packModelConfig(mergedModel);
      const res = await sendMspV2(MSP2_LTX_SET_MODEL, bytes, true, 'MSP2_LTX_SET_MODEL');
      if (!res || !res.ok) {
        setNotice(
          !res
            ? 'No valid response from radio while updating model. Reloaded current settings.'
            : 'Model change rejected by the radio (value out of range). Reloaded current settings.',
        );
        try {
          await syncAllFromFirmware();
        } catch {
          // Ignore secondary resync failure
        }
        return false;
      }
      setModelNames((prev) => {
        const copy = [...prev];
        if (mergedModel.modelId < copy.length) {
          copy[mergedModel.modelId] = mergedModel.name;
        }
        return copy;
      });
      return true;
    } catch (err) {
      setNotice(`Failed to update model: ${errorMessage(err)}`);
      try {
        await syncAllFromFirmware();
      } catch {
        // Ignore secondary resync failure
      }
      return false;
    }
  };

  // Write updated Global Config to C firmware via MSP2_LTX_SET_GLOBAL
  const pushGlobalUpdate = async (nextGlobal: LtxGlobalConfig): Promise<boolean> => {
    const liveStatus = statusRef.current;
    const mergedGlobal: LtxGlobalConfig = liveStatus
      ? { ...nextGlobal, activeModelIdx: liveStatus.activeModelIdx }
      : nextGlobal;

    setGlobalCfg(mergedGlobal);
    lastGlobalPushMsRef.current = Date.now();
    try {
      const bytes = packGlobalConfig(mergedGlobal);
      lastGlobalHexRef.current = toHex(bytes);
      const res = await sendMspV2(MSP2_LTX_SET_GLOBAL, bytes, true, 'MSP2_LTX_SET_GLOBAL');
      if (!res || !res.ok) {
        setNotice(
          !res
            ? 'No valid response from radio while updating settings. Reloaded current settings.'
            : 'Radio setting rejected by the radio (value out of range). Reloaded current settings.',
        );
        try {
          await syncAllFromFirmware();
        } catch {
          // Ignore secondary resync failure
        }
        return false;
      }
      return true;
    } catch (err) {
      setNotice(`Failed to update radio settings: ${errorMessage(err)}`);
      try {
        await syncAllFromFirmware();
      } catch {
        // Ignore secondary resync failure
      }
      return false;
    }
  };

  // Stick calibration commit: firmware needs a centre sample (op 1, ~100 ticks) before commit (op 2).
  const handleCalibrationSave = async () => {
    if (calSavingRef.current) return;
    calSavingRef.current = true;
    calAbortRef.current = false;
    setCalSaving(true);
    try {
      const sample = await sendMspV2(MSP2_LTX_CALIBRATE, new Uint8Array([1]), true, 'MSP2_LTX_CALIBRATE_CENTER');
      if (calAbortRef.current) return;
      if (!sample || !sample.ok) {
        setNotice('Calibration is not running on the radio. Start it again.');
        await syncAllFromFirmware();
        return;
      }
      setNotice('Sampling stick centres — keep the sticks centred...');
      // Commit is NACKed while sampling is still running; retry until it is accepted or clearly invalid.
      const deadline = Date.now() + 5000;
      let committed = false;
      while (Date.now() < deadline && !calAbortRef.current) {
        await new Promise((r) => setTimeout(r, 300));
        if (calAbortRef.current) return;
        const res = await sendMspV2(MSP2_LTX_CALIBRATE, new Uint8Array([2]), true, 'MSP2_LTX_CALIBRATE_SAVE');
        if (calAbortRef.current) return;
        if (res && res.ok) {
          committed = true;
          break;
        }
      }
      if (calAbortRef.current) return;
      await syncAllFromFirmware();
      if (calAbortRef.current) return;
      setNotice(
        committed
          ? 'Calibration saved.'
          : 'Calibration not saved: move every stick fully to all extents, centre them, then click Save again (or Cancel).',
      );
    } catch (err) {
      if (!calAbortRef.current) {
        setNotice(`Calibration save failed: ${errorMessage(err)}`);
      }
    } finally {
      calSavingRef.current = false;
      setCalSaving(false);
    }
  };

  // Persist RAM to Flash via MSP2_LTX_SAVE_FLASH
  const handleSaveFlash = async () => {
    try {
      const res = await sendMspV2(MSP2_LTX_SAVE_FLASH, new Uint8Array(0), true, 'MSP2_LTX_SAVE_FLASH');
      if (res && res.ok && res.payload.length >= 1 && res.payload[0] === 1) {
        setNotice('Saved to Flash. A beep means changes were written; no beep means nothing changed.');
      } else {
        setNotice('Failed to save settings to Flash.');
      }
    } catch (err) {
      setNotice(`Failed to save to Flash: ${errorMessage(err)}`);
    }
  };

  // Write CRSF parameter via MSP2_LTX_ELRS_LUA_WRITE and read back after module 0x2B echo settles
  const writeElrsParam = useCallback(
    async (field: LtxElrsField, val: number | string, targetOverride?: number): Promise<LtxElrsLuaState | null> => {
      const target = targetOverride ?? elrsTargetRef.current ?? 0xee;
      let payload: Uint8Array;
      if (field.dataType === 0x02 || field.dataType === 0x03) {
        const n = Number(val) & 0xffff;
        payload = new Uint8Array([target, field.fieldId, (n >>> 8) & 0xff, n & 0xff]);
      } else if (field.dataType === 0x0a) {
        const maxLen = field.maxVal > 0 ? Math.min(field.maxVal, 32) : 32;
        const text = String(val).replace(/\0/g, '').slice(0, maxLen);
        const bytes = new Uint8Array(2 + text.length + 1);
        bytes[0] = target;
        bytes[1] = field.fieldId;
        for (let i = 0; i < text.length; i++) bytes[2 + i] = text.charCodeAt(i) & 0x7f;
        bytes[2 + text.length] = 0;
        payload = bytes;
      } else {
        payload = new Uint8Array([target, field.fieldId, Number(val) & 0xff]);
      }
      try {
        const wRes = await sendMspV2(MSP2_LTX_ELRS_LUA_WRITE, payload, true, `CRSF_WRITE_0x2D_${field.name}`);
        if (!wRes || !wRes.ok) {
          setNotice(`ELRS write for "${field.name}" was rejected by radio.`);
          return null;
        }
        await new Promise((r) => setTimeout(r, 80));
        const elRes = await sendMspV2(MSP2_LTX_ELRS_LUA_READ);
        if (elRes && elRes.ok && elRes.payload.length >= 36) {
          const nextLua = unpackElrsLuaState(elRes.payload);
          elrsTargetRef.current = nextLua.targetAddr || 0xee;
          setElrsLua(nextLua);
          return nextLua;
        }
        return null;
      } catch (err) {
        setNotice(`ELRS write failed: ${errorMessage(err)}`);
        return null;
      }
    },
    [sendMspV2],
  );

  // Trigger ELRS CRSF parameter discovery reload (TX 0xEE or RX 0xEC)
  const reloadElrsParams = useCallback(
    async (targetAddr: number, tag: string) => {
      clearElrsModalTimers();
      setCmdModalField(null);
      try {
        const res = await sendMspV2(MSP2_LTX_ELRS_LUA_RELOAD, new Uint8Array([targetAddr]), true, tag);
        if (!res || !res.ok) {
          setNotice('ELRS parameter reload rejected by radio.');
          return;
        }
        const elRes = await sendMspV2(MSP2_LTX_ELRS_LUA_READ);
        if (elRes && elRes.ok && elRes.payload.length >= 36) {
          const nextLua = unpackElrsLuaState(elRes.payload);
          elrsTargetRef.current = nextLua.targetAddr || 0xee;
          setElrsLua(nextLua);
        }
      } catch (err) {
        setNotice(`ELRS parameter reload failed: ${errorMessage(err)}`);
      }
    },
    [clearElrsModalTimers, sendMspV2],
  );

  const scheduleElrsCommandPoll = (field: LtxElrsField, cmdTarget: number) => {
    const poll = async () => {
      const handle = cmdPollerRef.current;
      if (activePageRef.current !== 'elrs') {
        clearElrsModalTimers();
        setCmdModalField(null);
        return;
      }
      const nextLua = await writeElrsParam(field, 6, cmdTarget); // 6 = CMD_QUERY
      if (cmdPollerRef.current !== handle) return;
      const updated = nextLua?.fields.find((f) => f.fieldId === field.fieldId);
      if (updated) {
        setCmdModalField(updated);
        if (updated.value === 0) {
          clearElrsModalTimers();
          setCmdModalField(null);
          return;
        }
        if (updated.value === 3) {
          // CMD_ASKCONFIRM: wait for user Confirm or Cancel instead of polling
          cmdPollerRef.current = null;
          return;
        }
      }
      cmdPollerRef.current = setTimeout(poll, 1500);
    };
    cmdPollerRef.current = setTimeout(poll, 1500);
  };

  // ELRS COMMAND (0x0D) Start: send CLICK, open modal, then finish (bind) or poll until done
  const startElrsCommand = (field: LtxElrsField) => {
    clearElrsModalTimers();
    const cmdTarget = elrsLua?.targetAddr || 0xee;
    cmdTargetRef.current = cmdTarget;
    setCmdModalField(field);
    writeElrsParam(field, 1, cmdTarget).then((nextLua) => {
      const updated = nextLua?.fields.find((f) => f.fieldId === field.fieldId);
      if (updated) {
        setCmdModalField(updated);
        if (updated.value === 3) {
          clearElrsModalTimers();
        }
      }
    });

    if (isElrsBindCommand(field)) {
      cmdTimerRef.current = setTimeout(() => {
        cmdTimerRef.current = null;
        writeElrsParam(field, 6, cmdTarget); // 6 = CMD_QUERY / Finish
        setCmdModalField(null);
      }, 2200);
    } else {
      scheduleElrsCommandPoll(field, cmdTarget);
    }
  };

  // Modal Confirm: send CMD_CONFIRMED (4) for ELRS 4.x confirmation commands and resume polling
  const confirmElrsCommand = (field: LtxElrsField | null) => {
    if (!field) return;
    clearElrsModalTimers();
    const cmdTarget = cmdTargetRef.current;
    writeElrsParam(field, 4, cmdTarget).then((nextLua) => {
      const updated = nextLua?.fields.find((f) => f.fieldId === field.fieldId);
      if (updated) {
        setCmdModalField(updated);
        if (updated.value === 0) {
          clearElrsModalTimers();
          setCmdModalField(null);
          return;
        }
      }
      scheduleElrsCommandPoll(field, cmdTarget);
    });
  };

  // Modal Cancel: stop timers and send CANCEL to the device the command was started on
  const cancelElrsCommand = (field: LtxElrsField | null) => {
    clearElrsModalTimers();
    setCmdModalField(null);
    if (field) {
      writeElrsParam(field, 5, cmdTargetRef.current); // 5 = CMD_CANCEL
    }
  };

  // Cancel a running stick calibration on the radio
  const cancelCalibration = async () => {
    calAbortRef.current = true;
    try {
      const res = await sendMspV2(MSP2_LTX_CALIBRATE, new Uint8Array([3]), true, 'MSP2_LTX_CALIBRATE_CANCEL');
      await syncAllFromFirmware();
      setNotice(!res || !res.ok ? 'Calibration cancel was rejected by the radio.' : 'Calibration cancelled.');
    } catch (err) {
      setNotice(`Failed to cancel calibration: ${errorMessage(err)}`);
    }
  };

  // Enter / exit ELRS passthrough (MSP polling pauses while powerState is 5)
  const togglePassthrough = async (currentPowerState: number) => {
    try {
      const enable = currentPowerState === 5 ? 0 : 1;
      const res = await sendMspV2(MSP2_LTX_PASSTHROUGH, new Uint8Array([enable, 0]), true, 'MSP2_LTX_PASSTHROUGH');
      if (!res || !res.ok) {
        setNotice(
          enable
            ? 'Failed to enter ELRS Passthrough (needs USB VCP mode with RF enabled).'
            : 'Failed to exit ELRS Passthrough.',
        );
        return;
      }
      if (enable) {
        powerStateRef.current = 5;
        setStatus((prev) => {
          const next = prev ? { ...prev, powerState: 5 } : prev;
          statusRef.current = next;
          return next;
        });
        setNotice('ELRS Passthrough Active (MSP polling paused).');
      } else {
        powerStateRef.current = 2;
        setNotice('Exited ELRS Passthrough.');
        await syncAllFromFirmware();
      }
    } catch (err) {
      setNotice(`Passthrough command failed: ${errorMessage(err)}`);
    }
  };

  return {
    pushModelUpdate,
    pushGlobalUpdate,
    handleCalibrationSave,
    handleSaveFlash,
    writeElrsParam,
    reloadElrsParams,
    startElrsCommand,
    confirmElrsCommand,
    cancelElrsCommand,
    cancelCalibration,
    togglePassthrough,
  };
}

export type RadioActions = ReturnType<typeof useRadioActions>;
