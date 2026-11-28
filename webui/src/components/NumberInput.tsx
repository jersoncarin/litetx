import { useState, useEffect, useRef } from 'react';
import { clamp, parseNumericInput } from '../lib/util';

/* Number box that can be cleared while typing. The text is kept locally while focused;
 * every valid number is committed (or only on blur / Enter with commitOnBlur), and on
 * blur the box shows the committed value again (empty or "-" reverts). */
export function NumberInput(props: {
  value: number;
  min: number;
  max: number;
  onCommit: (parsed: number) => void;
  commitOnBlur?: boolean;
  disabled?: boolean;
}) {
  const { value, min, max, onCommit, commitOnBlur, disabled } = props;
  const [draft, setDraft] = useState<string>(String(value));
  const focused = useRef(false);
  useEffect(() => {
    if (!focused.current) setDraft(String(value));
  }, [value]);
  const commit = (raw: string) => {
    const parsed = parseNumericInput(raw);
    if (parsed !== null && clamp(parsed, min, max) !== value) onCommit(clamp(parsed, min, max));
  };
  return (
    <input
      type="number"
      min={min}
      max={max}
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
        const parsed = parseNumericInput(draft);
        setDraft(String(parsed === null ? value : clamp(parsed, min, max)));
      }}
      onKeyDown={(e) => {
        if (e.key === 'Enter') (e.target as HTMLInputElement).blur();
      }}
    />
  );
}
