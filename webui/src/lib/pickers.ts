import { LtxModelConfig } from '../msp/litetxEngine';
import { SOURCE_NAMES, SWITCH_COND_NAMES, SW_NOT_FLAG, TELEM_SOURCE_NAMES } from './constants';

/* Source ids (C ltx_source_t) */
const SRC_IN1 = 14;
const SRC_IN8 = 21;
const SRC_LS1 = 22;
const SRC_LS8 = 29;
/* Switch condition ids (C ltx_switch_cond_t) */
const SW_LS1 = 15;
const SW_LS8 = 22;

export type PickerOption = { id: number; label: string };

/* Inputs I1..I8 that have at least one line with a source */
function usedInputs(m: LtxModelConfig): Set<number> {
  return new Set(m.inputs.filter((inp) => inp.src !== 0).map((inp) => inp.destInput));
}

/* Logical switches L1..L8 that are set up (index 0..7) */
function setUpLogicalSws(m: LtxModelConfig): Set<number> {
  const set = new Set<number>();
  m.logicalSws.forEach((ls, i) => {
    if (ls.func !== 0) set.add(i);
  });
  return set;
}

/* Filter source list to active inputs and configured logical switches; always keeps current value. */
export function sourceOptions(m: LtxModelConfig, current: number, from = 1, includeTelem = false): PickerOption[] {
  const inputs = usedInputs(m);
  const lss = setUpLogicalSws(m);
  const base = SOURCE_NAMES.slice(from).filter((s) => {
    if (s.id === current) return true;
    if (s.id >= SRC_IN1 && s.id <= SRC_IN8) return inputs.has(s.id - SRC_IN1);
    if (s.id >= SRC_LS1 && s.id <= SRC_LS8) return lss.has(s.id - SRC_LS1);
    return true;
  });
  return includeTelem ? [...base, ...TELEM_SOURCE_NAMES] : base;
}

/* Label of a switch condition, "!" in front when inverted */
export function switchLabel(id: number): string {
  const base = SWITCH_COND_NAMES.find((sc) => sc.id === (id & ~SW_NOT_FLAG))?.label ?? `#${id}`;
  return id & SW_NOT_FLAG ? `!${base}` : base;
}

/* Switch condition list: L1..L8 only once set up; `exclude` hides a logical switch's own entry.
 * The inverted ("!") variants follow the normal ones (no "!Always"). */
export function switchOptions(m: LtxModelConfig, current: number, exclude = -1): PickerOption[] {
  const lss = setUpLogicalSws(m);
  const shown = (id: number) => {
    if (id >= SW_LS1 && id <= SW_LS8) {
      const idx = id - SW_LS1;
      return idx !== exclude && lss.has(idx);
    }
    return true;
  };
  const normal = SWITCH_COND_NAMES.filter((sc) => sc.id === current || shown(sc.id));
  const inverted = SWITCH_COND_NAMES.filter((sc) => sc.id !== 0)
    .map((sc) => ({ id: sc.id | SW_NOT_FLAG, label: `!${sc.label}` }))
    .filter((sc) => sc.id === current || shown(sc.id & ~SW_NOT_FLAG));
  return [...normal, ...inverted];
}
