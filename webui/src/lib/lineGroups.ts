/* Input / mix lines grouped by destination (I1..I8 or CH1..CH16).
 *
 * The firmware walks the lines in slot order: for inputs the first line of a destination whose
 * switch is on is used (dual rates), for mixes the lines of a channel combine top to bottom.
 * Only the order inside one destination matters, so the helpers below may rewrite the table as
 * "used lines in order, then the empty slots" without changing what the radio outputs. */

export interface LineRef<T> {
  line: T;
  idx: number; // slot in the model table
}

export interface LineGroup<T> {
  dest: number;
  items: LineRef<T>[];
}

export function groupLines<T>(lines: T[], used: (l: T) => boolean, dest: (l: T) => number): LineGroup<T>[] {
  const map = new Map<number, LineRef<T>[]>();
  lines.forEach((line, idx) => {
    if (!used(line)) return;
    const d = dest(line);
    const list = map.get(d);
    if (list) list.push({ line, idx });
    else map.set(d, [{ line, idx }]);
  });
  return [...map.entries()].sort((a, b) => a[0] - b[0]).map(([d, items]) => ({ dest: d, items }));
}

/* Adds `newLine` as the last line of its destination; null when the table is full */
export function insertLine<T>(lines: T[], used: (l: T) => boolean, dest: (l: T) => number, newLine: T): T[] | null {
  const empties = lines.filter((l) => !used(l));
  if (empties.length === 0) return null;
  const order = lines.filter(used);
  let at = order.length;
  order.forEach((l, i) => {
    if (dest(l) === dest(newLine)) at = i + 1;
  });
  order.splice(at, 0, newLine);
  return [...order, ...empties.slice(1)];
}

/* Moves the line in slot `idx` up (-1) or down (+1) within its destination */
export function moveLine<T>(
  lines: T[],
  used: (l: T) => boolean,
  dest: (l: T) => number,
  idx: number,
  dir: -1 | 1,
): T[] {
  const order = lines.filter(used);
  const pos = order.indexOf(lines[idx]);
  if (pos < 0) return lines;
  let j = pos + dir;
  while (j >= 0 && j < order.length && dest(order[j]) !== dest(order[pos])) j += dir;
  if (j < 0 || j >= order.length) return lines;
  [order[pos], order[j]] = [order[j], order[pos]];
  return [...order, ...lines.filter((l) => !used(l))];
}
