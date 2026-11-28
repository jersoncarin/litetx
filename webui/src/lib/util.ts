export function concatBytes(a: Uint8Array, b: Uint8Array): Uint8Array {
  if (a.length === 0) return b.slice();
  if (b.length === 0) return a;
  const out = new Uint8Array(a.length + b.length);
  out.set(a, 0);
  out.set(b, a.length);
  return out;
}

export function clamp(v: number, lo: number, hi: number): number {
  if (Number.isNaN(v)) return lo;
  return Math.max(lo, Math.min(hi, v));
}

export function parseNumericInput(raw: string): number | null {
  if (raw === '' || raw === '-') return null;
  const n = Number(raw);
  return Number.isNaN(n) ? null : Math.trunc(n);
}

export function toHex(bytes: Uint8Array): string {
  return Array.from(bytes)
    .map((b) => b.toString(16).toUpperCase().padStart(2, '0'))
    .join(' ');
}

/* An ELRS COMMAND field is a bind command when its name or option text says so */
export function isElrsBindCommand(field: { name: string; rawOptions: string }): boolean {
  return /bind/i.test(field.name) || /bind/i.test(field.rawOptions);
}
