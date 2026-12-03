import { useState, useEffect, useRef } from 'react';
import { clamp, parseNumericInput } from '../lib/util';

/* Number box that can be cleared while typing. The text is kept locally while focused;
 * every valid number is committed (or only on blur / Enter with commitOnBlur), and on
 * blur the box shows the committed value again (empty or "-" reverts). */
export function NumberInput(props: {
  value: number;
  min: number;
  max: number;
  step?: number;
  onCommit: (parsed: number) => void;
  commitOnBlur?: boolean;
  disabled?: boolean;
}) {
  const { value, min, max, step, onCommit, commitOnBlur, disabled } = props;
  const decimal = step !== undefined && step < 1;
  const fmt = (n: number) => (decimal ? n.toFixed(1) : String(n));
  const parse = (raw: string): number | null => {
    if (!decimal) return parseNumericInput(raw);
    if (raw === '' || raw === '-' || raw === '.' || raw === '-.') return null;
    const n = Number(raw);
    if (!Number.isFinite(n)) return null;
    const inv = Math.round(1 / step);
    return Math.round(n * inv) / inv;
  };
  const [draft, setDraft] = useState<string>(fmt(value));
  const focused = useRef(false);
  useEffect(() => {
    if (!focused.current) setDraft(fmt(value));
  }, [value, decimal]);
  const commit = (raw: string) => {
    const parsed = parse(raw);
    if (parsed !== null && clamp(parsed, min, max) !== value) onCommit(clamp(parsed, min, max));
  };
  return (
    <input
      type="number"
      min={min}
      max={max}
      step={step}
      value={draft}
      disabled={disabled}
      onFocus={() => {
        focused.current = true;
      }}
      onChange={(e) => {
        setDraft(e.target.value);
        if (!commitOnBlur) commit(e.target.value);
      }}
      onBlur={() => {
        focused.current = false;
        if (commitOnBlur) commit(draft);
        const parsed = parse(draft);
        setDraft(fmt(parsed === null ? value : clamp(parsed, min, max)));
      }}
      onKeyDown={(e) => {
        if (e.key === 'Enter') (e.target as HTMLInputElement).blur();
      }}
    />
  );
}
