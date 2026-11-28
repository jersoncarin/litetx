import { useEffect, useRef, useState } from 'react';
import { LtxLiveStatus, LtxModelConfig } from '../msp/litetxEngine';
import { PickerOption } from '../lib/pickers';

const AUTO_VAL = -1;
const STICK_MOVE_THRESHOLD = 450; // ~25% of full ADC travel

// Matches src/core/input/sticks.c ltx_mode_map[mode-1][func] = phys axis (0=RH, 1=RV, 2=LV, 3=LH)
const MODE_MAP = [
  [0, 2, 1, 3],
  [0, 1, 2, 3],
  [3, 2, 1, 0],
  [3, 1, 2, 0],
];

interface InputSnapshot {
  swState: number[];
  adcFiltered: number[];
  btnMDown: boolean;
}

function captureSnapshot(status: LtxLiveStatus): InputSnapshot {
  return {
    swState: [...status.swState],
    adcFiltered: [...status.adcFiltered],
    btnMDown: status.btnMDown,
  };
}

/* Maps live switch index (0..4 = SA..SE) and state to ltx_switch_cond_t id. */
function switchStateToCond(idx: number, state: number): number {
  if (idx === 0) return state ? 2 : 1; // SA off / on
  if (idx === 1) return state === 0 ? 3 : state === 1 ? 4 : 5; // SB up / mid / down
  if (idx === 2) return state === 0 ? 6 : state === 1 ? 7 : 8; // SC up / mid / down
  if (idx === 3) return state ? 10 : 9; // SD off / on
  return state ? 12 : 11; // SE off / on
}

function detectSwitchCond(status: LtxLiveStatus, snap: InputSnapshot): number | null {
  for (let i = 0; i < 5; i++) {
    if (status.swState[i] !== snap.swState[i]) {
      return switchStateToCond(i, status.swState[i]);
    }
  }
  if (status.btnMDown && !snap.btnMDown) return 13; // M Btn
  return null;
}

function detectSourceId(
  status: LtxLiveStatus,
  snap: InputSnapshot,
  stickMode: number,
  options: PickerOption[],
  preferInputs: boolean,
): number | null {
  const hasOpt = (id: number) => options.some((o) => o.id === id);

  for (let i = 0; i < 5; i++) {
    if (status.swState[i] !== snap.swState[i]) {
      const id = 6 + i; // SA..SE
      if (hasOpt(id)) return id;
    }
  }
  if (status.btnMDown && !snap.btnMDown && hasOpt(11)) return 11; // M Btn

  // Check sticks (mapped by active stick mode) and S1 pot (axis 4)
  const modeIdx = stickMode >= 1 && stickMode <= 4 ? stickMode - 1 : 1;
  const map = MODE_MAP[modeIdx];
  let bestId: number | null = null;
  let bestDelta = STICK_MOVE_THRESHOLD - 1;

  for (let func = 0; func < 4; func++) {
    const phys = map[func];
    const delta = Math.abs((status.adcFiltered[phys] ?? 2048) - (snap.adcFiltered[phys] ?? 2048));
    if (delta > bestDelta) {
      const id = preferInputs && hasOpt(14 + func) ? 14 + func : 1 + func;
      if (hasOpt(id)) {
        bestDelta = delta;
        bestId = id;
      }
    }
  }

  const potDelta = Math.abs((status.adcFiltered[4] ?? 2048) - (snap.adcFiltered[4] ?? 2048));
  if (potDelta > bestDelta) {
    const id = preferInputs && hasOpt(18) ? 18 : 5; // I5:S1 or S1
    if (hasOpt(id)) bestId = id;
  }

  return bestId;
}

interface AutoSelectProps {
  mode: 'switch' | 'source';
  value: number;
  options: PickerOption[];
  status: LtxLiveStatus | null;
  modelCfg: LtxModelConfig;
  preferInputs?: boolean;
  onChange: (id: number) => void;
}

function AutoSelect({ mode, value, options, status, modelCfg, preferInputs = false, onChange }: AutoSelectProps) {
  const [listening, setListening] = useState(false);
  const snapRef = useRef<InputSnapshot | null>(null);

  useEffect(() => {
    if (!listening || !status) return;
    if (!snapRef.current) {
      snapRef.current = captureSnapshot(status);
      return;
    }

    const detected =
      mode === 'switch'
        ? detectSwitchCond(status, snapRef.current)
        : detectSourceId(status, snapRef.current, modelCfg.stickMode, options, preferInputs);

    if (detected !== null && options.some((o) => o.id === detected)) {
      snapRef.current = null;
      setListening(false);
      onChange(detected);
    }
  }, [listening, status, mode, modelCfg.stickMode, options, preferInputs, onChange]);

  const stopListening = () => {
    snapRef.current = null;
    setListening(false);
  };

  const listenLabel = mode === 'switch' ? 'Flick switch…' : 'Move stick / switch…';

  return (
    <select
      className={listening ? 'ltx-auto-listen' : undefined}
      value={listening ? AUTO_VAL : value}
      title={listening ? 'Move a control on the radio, or press Esc to cancel' : undefined}
      onKeyDown={(e) => {
        if (listening && e.key === 'Escape') {
          e.preventDefault();
          stopListening();
        }
      }}
      onChange={(e) => {
        const next = +e.target.value;
        if (next === AUTO_VAL) {
          snapRef.current = status ? captureSnapshot(status) : null;
          setListening(true);
        } else {
          stopListening();
          onChange(next);
        }
      }}
    >
      {status && <option value={AUTO_VAL}>{listening ? listenLabel : 'AUTO'}</option>}
      {options.map((opt) => (
        <option key={opt.id} value={opt.id}>
          {opt.label}
        </option>
      ))}
    </select>
  );
}

interface SwitchSelectProps {
  value: number;
  options: PickerOption[];
  status: LtxLiveStatus | null;
  modelCfg: LtxModelConfig;
  onChange: (id: number) => void;
}

export function SwitchSelect(props: SwitchSelectProps) {
  return <AutoSelect mode="switch" {...props} />;
}

interface SourceSelectProps {
  value: number;
  options: PickerOption[];
  status: LtxLiveStatus | null;
  modelCfg: LtxModelConfig;
  preferInputs?: boolean;
  onChange: (id: number) => void;
}

export function SourceSelect(props: SourceSelectProps) {
  return <AutoSelect mode="source" {...props} />;
}
