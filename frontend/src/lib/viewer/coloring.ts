// Per-cell colors. A coloring is computed on the CPU into an RGBA8 array (one texel per cell) that the mesh
// shader reads by cell id; changing the coloring never touches the geometry. The alpha channel marks selected
// cells.

import type { MeshField, MeshPayload } from '../api/payload';
import {
  CATEGORICAL,
  CATEGORY_NAMES,
  HARD_CONFLICTS,
  SHAPE_SLOTS,
  SOFT_CONFLICTS,
  colormapLut,
  hexToRgb,
  type Theme,
} from './colormaps';

export interface FieldOption {
  id: string;
  label: string;
  kind: 'solid' | 'categorical' | 'ordinal' | 'continuous' | 'distinct';
  /** Listed under this heading (element data). */
  group?: string;
}

export const SHAPE_LABELS = ['Vertex', 'Line', 'Quad', 'Triangle', 'Hex', 'Tet', 'Prism', 'Pyramid'];

/** The coloring options a mesh offers. */
export function fieldOptions(mesh: MeshPayload): FieldOption[] {
  const options: FieldOption[] = [{ id: 'solid', label: 'Solid color', kind: 'solid' }];
  const has = (name: string) => mesh.fields.some((f) => f.name === name);
  if (has('level')) options.push({ id: 'level', label: 'Refinement level', kind: 'ordinal' });
  options.push({ id: 'tree_id', label: 'Tree', kind: 'categorical' });
  if (mesh.cellsPerRank.length > 1 || mesh.ranks) options.push({ id: 'mpi_rank', label: 'MPI rank', kind: 'categorical' });
  options.push({ id: 'shape', label: 'Element shape', kind: 'categorical' });
  options.push({ id: 'element_id', label: mesh.kind === 'forest' ? 'Element id (SFC order)' : 'Tree id (order)', kind: 'continuous' });
  if (has('volume')) {
    const label = mesh.fields.find((f) => f.name === 'volume')!.label;
    options.push({ id: 'volume', label, kind: 'continuous' });
  }
  options.push({ id: 'distinct', label: mesh.kind === 'forest' ? 'Elements (neighbors differ)' : 'Trees (neighbors differ)', kind: 'distinct' });
  return [...options, ...elementDataOptions(mesh)];
}

/** Names of the components of a vector field with up to three components. */
const COMPONENT_NAMES = ['X', 'Y', 'Z'];

/** Name of component \a c of a field with \a components components. */
export function componentName(c: number, components: number): string {
  return components <= 3 ? COMPONENT_NAMES[c] : String(c + 1);
}

/** Element data: a scalar field, or the magnitude and each component of a vector field. The magnitude has the id
 * of the field, a component the id of the field followed by ":<component>". */
function elementDataOptions(mesh: MeshPayload): FieldOption[] {
  const options: FieldOption[] = [];
  const group = 'Element data';
  for (const f of mesh.fields) {
    if (!f.elementData) continue;
    if (f.components === 1) {
      options.push({ id: f.name, label: f.label, kind: 'continuous', group });
      continue;
    }
    options.push({ id: f.name, label: `${f.label} magnitude`, kind: 'continuous', group });
    for (let c = 0; c < f.components; c++) {
      options.push({ id: `${f.name}:${c}`, label: `${f.label} ${componentName(c, f.components)}`, kind: 'continuous', group });
    }
  }
  return options;
}

/** One component (or, for null, the magnitude) of each cell of a field with several components. */
function componentValues(f: MeshField, component: number | null): Float64Array {
  const m = f.components;
  const out = new Float64Array(f.values.length / m);
  for (let i = 0; i < out.length; i++) {
    if (component !== null) {
      out[i] = f.values[m * i + component];
      continue;
    }
    let sum = 0;
    for (let c = 0; c < m; c++) sum += f.values[m * i + c] ** 2;
    out[i] = Math.sqrt(sum);
  }
  return out;
}

/** Values of a field per cell (numbers), plus the number of categories for categorical fields. */
export function fieldValues(mesh: MeshPayload, field: string): ArrayLike<number> {
  switch (field) {
    case 'shape':
      return mesh.cellTypes;
    case 'mpi_rank': {
      if (mesh.ranks) return mesh.ranks;
      const ranks = new Uint32Array(mesh.numCells);
      let start = 0;
      mesh.cellsPerRank.forEach((count, rank) => {
        ranks.fill(rank, start, start + count);
        start += count;
      });
      return ranks;
    }
    case 'element_id': {
      if (mesh.elementIds) return mesh.elementIds;
      const ids = new Float32Array(mesh.numCells);
      for (let i = 0; i < ids.length; i++) ids[i] = i;
      return ids;
    }
    default: {
      const f = mesh.fields.find((x) => x.name === field);
      if (f) return f.components === 1 ? f.values : componentValues(f, null);
      const match = /^(.*):(\d+)$/.exec(field);
      const vector = match ? mesh.fields.find((x) => x.name === match[1] && Number(match[2]) < x.components) : undefined;
      return vector ? componentValues(vector, Number(match![2])) : new Float32Array(mesh.numCells);
    }
  }
}

/** A value for readouts: four significant digits, exponential notation for very large and very small values. */
export function formatValue(v: number | undefined): string {
  if (v === undefined) return '';
  return Math.abs(v) >= 1e4 || (Math.abs(v) < 1e-3 && v !== 0) ? v.toExponential(3) : v.toPrecision(4);
}

/** The element data of one cell for readouts: [label, value], the components of a vector in parentheses. */
export function elementDataAt(mesh: MeshPayload, cell: number): [string, string][] {
  return mesh.fields
    .filter((f) => f.elementData)
    .map((f) => {
      const values = Array.from({ length: f.components }, (_, c) => formatValue(f.values[f.components * cell + c]));
      return [f.label, f.components === 1 ? values[0] : `(${values.join(', ')})`];
    });
}

export function valueRange(values: ArrayLike<number>, mask?: Uint8Array): [number, number] {
  let lo = Infinity;
  let hi = -Infinity;
  for (let i = 0; i < values.length; i++) {
    if (mask && !mask[i]) continue;
    const v = values[i];
    if (v < lo) lo = v;
    if (v > hi) hi = v;
  }
  return lo <= hi ? [lo, hi] : [0, 0];
}

/** Max-heap of nodes keyed by a number; stale entries are skipped by the caller. */
class NodeHeap {
  private keys: number[] = [];
  private nodes: number[] = [];

  get size() {
    return this.keys.length;
  }

  push(key: number, node: number) {
    const keys = this.keys;
    const nodes = this.nodes;
    let i = keys.length;
    keys.push(key);
    nodes.push(node);
    while (i > 0) {
      const parent = (i - 1) >> 1;
      if (keys[parent] >= key) break;
      keys[i] = keys[parent];
      nodes[i] = nodes[parent];
      i = parent;
    }
    keys[i] = key;
    nodes[i] = node;
  }

  pop(): [number, number] {
    const keys = this.keys;
    const nodes = this.nodes;
    const top: [number, number] = [keys[0], nodes[0]];
    const lastKey = keys.pop()!;
    const lastNode = nodes.pop()!;
    if (keys.length > 0) {
      let i = 0;
      for (;;) {
        let child = 2 * i + 1;
        if (child >= keys.length) break;
        if (child + 1 < keys.length && keys[child + 1] > keys[child]) child++;
        if (keys[child] <= lastKey) break;
        keys[i] = keys[child];
        nodes[i] = nodes[child];
        i = child;
      }
      keys[i] = lastKey;
      nodes[i] = lastNode;
    }
    return top;
  }
}

function popcount8(x: number) {
  let n = 0;
  for (; x; x &= x - 1) n++;
  return n;
}

/** Graph coloring with the 8 palette slots (DSatur): neighbors never share a slot, conflicting slot pairs are
 * avoided, low slots are preferred. The node with the most blocked slots is colored next. */
export function distinctColoring(numNodes: number, adjacencyStart: Uint32Array, adjacency: Uint32Array): Uint8Array {
  const hard = new Uint8Array(64);
  const soft = new Uint8Array(64);
  const hardMask = new Uint8Array(8);
  for (const [a, b] of HARD_CONFLICTS) {
    hard[8 * a + b] = hard[8 * b + a] = 1;
    hardMask[a] |= 1 << b;
    hardMask[b] |= 1 << a;
  }
  for (const [a, b] of SOFT_CONFLICTS) soft[8 * a + b] = soft[8 * b + a] = 1;
  const degree = (v: number) => adjacencyStart[v + 1] - adjacencyStart[v];
  const blocked = new Uint8Array(numNodes);
  const slots = new Uint8Array(numNodes).fill(255);
  const heap = new NodeHeap();
  const key = (v: number) => popcount8(blocked[v]) * 1e7 + Math.min(degree(v), 1e7 - 1);
  for (let v = 0; v < numNodes; v++) heap.push(key(v), v);
  const cost = new Float64Array(8);
  while (heap.size > 0) {
    const [k, node] = heap.pop();
    if (slots[node] !== 255 || k !== key(node)) continue;
    cost.fill(0);
    for (let k = adjacencyStart[node]; k < adjacencyStart[node + 1]; k++) {
      const neighborNode = adjacency[k];
      const neighbor = slots[neighborNode];
      if (neighbor === 255) {
        // Look ahead: prefer slots that leave uncolored neighbors more choices.
        for (let s = 0; s < 8; s++) cost[s] += 1e-3 * popcount8(((1 << s) | hardMask[s]) & ~blocked[neighborNode]);
        continue;
      }
      for (let s = 0; s < 8; s++) {
        if (s === neighbor) cost[s] += 1e6;
        else if (hard[8 * s + neighbor]) cost[s] += 1e3;
        else if (soft[8 * s + neighbor]) cost[s] += 1;
      }
    }
    let best = 0;
    for (let s = 1; s < 8; s++) if (cost[s] < cost[best]) best = s;
    slots[node] = best;
    for (let j = adjacencyStart[node]; j < adjacencyStart[node + 1]; j++) {
      const neighbor = adjacency[j];
      if (slots[neighbor] !== 255) continue;
      const before = blocked[neighbor];
      blocked[neighbor] |= (1 << best) | hardMask[best];
      if (blocked[neighbor] !== before) heap.push(key(neighbor), neighbor);
    }
  }
  return slots;
}

/** Adjacency between the categories of a field, derived from the cell adjacency. */
function categoryAdjacency(values: ArrayLike<number>, numCategories: number, adjacencyStart: Uint32Array, adjacency: Uint32Array) {
  const sets: Set<number>[] = Array.from({ length: numCategories }, () => new Set<number>());
  for (let c = 0; c + 1 < adjacencyStart.length; c++) {
    const a = values[c];
    for (let k = adjacencyStart[c]; k < adjacencyStart[c + 1]; k++) {
      const b = values[adjacency[k]];
      if (a !== b) sets[a].add(b);
    }
  }
  const start = new Uint32Array(numCategories + 1);
  sets.forEach((s, i) => (start[i + 1] = start[i] + s.size));
  const list = new Uint32Array(start[numCategories]);
  sets.forEach((s, i) => list.set([...s], start[i]));
  return { start, list };
}

export interface ColoringSettings {
  field: string;
  colormap: string;
  /** Use a fixed range instead of the data range. */
  range?: [number, number] | null;
  logScale?: boolean;
  solidColor?: string;
}

export interface LegendEntry {
  label: string;
  color: string;
}

export interface Legend {
  title: string;
  kind: 'none' | 'categorical' | 'continuous';
  entries?: LegendEntry[];
  summary?: string;
  colormap?: string;
  range?: [number, number];
  discreteSteps?: number;
  /** The color of each discrete step, lowest first (up to 12 steps). */
  stepColors?: string[];
  logScale?: boolean;
  /** What else the view shows, e.g. the ghosts of a process. */
  note?: string;
}

/** A value marked on a legend bar, \a at from 0 (left end) to 1 (right end). */
export interface LegendTick {
  value: number;
  at: number;
}

/** The marks of a colormap bar from \a lo to \a hi: both ends, and round values between them that leave room for
 * labels, at most \a maxTicks in all. \a integer allows only whole numbers between the ends (discrete fields); \a log
 * places the values on a logarithmic bar (lo > 0) and marks powers of ten when the range spans a decade. */
export function legendTicks(lo: number, hi: number, maxTicks: number, { integer = false, log = false } = {}): LegendTick[] {
  if (!(hi > lo)) return [{ value: lo, at: 0.5 }];
  const t = (v: number) => (log ? Math.log10(v) : v);
  const tlo = t(lo);
  const span = t(hi) - tlo;
  const count = Math.max(2, maxTicks);
  const inner: number[] = [];
  if (log && span >= 1) {
    for (let k = Math.ceil(tlo); k <= t(hi); k++) inner.push(10 ** k);
  } else {
    const raw = (hi - lo) / (count - 1);
    const power = 10 ** Math.floor(Math.log10(raw));
    const mantissa = raw / power;
    let step = (mantissa <= 1 ? 1 : mantissa <= 2 ? 2 : mantissa <= 5 ? 5 : 10) * power;
    if (integer) step = Math.max(1, step);
    for (let k = Math.ceil(lo / step); k * step <= hi; k++) inner.push(Number((k * step).toPrecision(12)));
  }
  // Labels are centered on their marks and need 1 / (count - 1) of the bar each.
  const gap = (1 - 1e-9) / (count - 1);
  const ticks: LegendTick[] = [{ value: lo, at: 0 }];
  for (const value of inner) {
    const at = (t(value) - tlo) / span;
    if (at - ticks[ticks.length - 1].at >= gap && 1 - at >= gap) ticks.push({ value, at });
  }
  ticks.push({ value: hi, at: 1 });
  return ticks;
}

export interface ColoringResult {
  rgba: Uint8Array;
  legend: Legend;
}

function toHex([r, g, b]: number[]) {
  return '#' + [r, g, b].map((v) => v.toString(16).padStart(2, '0')).join('');
}

/** Compute per-cell colors. \a adjacency is needed for neighbor-distinct colorings of many categories. */
export function computeColors(
  mesh: MeshPayload,
  settings: ColoringSettings,
  theme: Theme,
  adjacency: { start: Uint32Array; list: Uint32Array } | null,
  mask?: Uint8Array,
): ColoringResult {
  const n = mesh.numCells;
  const rgba = new Uint8Array(4 * n);
  const palette = CATEGORICAL[theme].map(hexToRgb);
  const setSlot = (cell: number, slot: number) => {
    const c = palette[slot];
    rgba[4 * cell] = c[0];
    rgba[4 * cell + 1] = c[1];
    rgba[4 * cell + 2] = c[2];
  };
  const option = fieldOptions(mesh).find((o) => o.id === settings.field) ?? { id: 'solid', label: 'Solid color', kind: 'solid' };

  if (option.kind === 'solid') {
    const color = hexToRgb(settings.solidColor ?? (theme === 'light' ? '#9ab3cf' : '#5f7d9f'));
    for (let c = 0; c < n; c++) rgba.set(color, 4 * c);
    return { rgba, legend: { title: 'Solid color', kind: 'none' } };
  }

  if (option.kind === 'distinct') {
    const slots = adjacency
      ? distinctColoring(n, adjacency.start, adjacency.list)
      : new Uint8Array(n).map((_, i) => i % 8);
    for (let c = 0; c < n; c++) setSlot(c, slots[c]);
    return {
      rgba,
      legend: { title: option.label, kind: 'categorical', summary: 'Touching cells always have different colors' },
    };
  }

  const values = fieldValues(mesh, option.id);
  if (option.kind === 'categorical') {
    const [, hi] = valueRange(values);
    const numCategories = Math.max(0, hi) + 1;
    let slotOf: Uint8Array;
    if (option.id === 'shape') {
      slotOf = Uint8Array.from(SHAPE_SLOTS);
    } else if (numCategories <= 3) {
      slotOf = Uint8Array.from({ length: numCategories }, (_, i) => i);
    } else if (adjacency) {
      const cats = categoryAdjacency(values, numCategories, adjacency.start, adjacency.list);
      slotOf = distinctColoring(numCategories, cats.start, cats.list);
    } else {
      slotOf = Uint8Array.from({ length: numCategories }, (_, i) => i % 8);
    }
    for (let c = 0; c < n; c++) setSlot(c, slotOf[values[c]]);
    const present = new Set<number>();
    for (let c = 0; c < n && present.size <= 16; c++) present.add(values[c]);
    const label = (v: number) => (option.id === 'shape' ? SHAPE_LABELS[v] : option.id === 'mpi_rank' ? `Rank ${v}` : `Tree ${v}`);
    const legend: Legend = { title: option.label, kind: 'categorical' };
    if (present.size <= 12) {
      legend.entries = [...present].sort((a, b) => a - b).map((v) => ({ label: label(v), color: toHex(palette[slotOf[v]]) }));
    } else {
      legend.summary = `${numCategories} ${option.id === 'mpi_rank' ? 'ranks' : 'trees'}; touching ones always differ in color`;
    }
    return { rgba, legend };
  }

  // Ordinal and continuous fields: colormap lookup.
  const lut = colormapLut(settings.colormap);
  let [lo, hi] = settings.range ?? valueRange(values, mask);
  const log = !!settings.logScale && lo > 0;
  const transform = (v: number) => (log ? Math.log10(v) : v);
  const tlo = transform(lo);
  const thi = transform(hi);
  const span = thi - tlo;
  if (option.kind === 'ordinal') {
    // Discrete levels: one color step per level.
    const steps = Math.max(1, Math.round(hi - lo) + 1);
    const stepColor = (step: number) => {
      const k = Math.round((steps === 1 ? 0.5 : step / (steps - 1)) * 255);
      return lut.subarray(3 * k, 3 * k + 3);
    };
    for (let c = 0; c < n; c++) rgba.set(stepColor(Math.min(steps - 1, Math.max(0, Math.round(values[c] - lo)))), 4 * c);
    const legend: Legend = { title: option.label, kind: 'continuous', colormap: settings.colormap, range: [lo, hi], discreteSteps: steps };
    if (steps <= 12) legend.stepColors = Array.from({ length: steps }, (_, step) => toHex([...stepColor(step)]));
    return { rgba, legend };
  }
  for (let c = 0; c < n; c++) {
    const t = span > 0 ? (transform(values[c]) - tlo) / span : 0.5;
    const k = Math.round(Math.min(1, Math.max(0, t)) * 255);
    rgba.set(lut.subarray(3 * k, 3 * k + 3), 4 * c);
  }
  return { rgba, legend: { title: option.label, kind: 'continuous', colormap: settings.colormap, range: [lo, hi], logScale: log } };
}

/** Draw the ghost cells of a process's view faded towards the background, so its own elements stand out. */
export function fadeGhosts(rgba: Uint8Array, ghost: Uint8Array, theme: Theme): void {
  const background = theme === 'light' ? 255 : 30;
  for (let cell = 0; cell < ghost.length; cell++) {
    if (!ghost[cell]) continue;
    for (let c = 0; c < 3; c++) rgba[4 * cell + c] = Math.round(0.4 * rgba[4 * cell + c] + 0.6 * background);
  }
}

/** Mark selected cells in the alpha channel. */
export function applySelection(rgba: Uint8Array, selected: Iterable<number>): void {
  for (let i = 3; i < rgba.length; i += 4) rgba[i] = 0;
  for (const cell of selected) if (4 * cell + 3 < rgba.length) rgba[4 * cell + 3] = 255;
}

export { CATEGORY_NAMES };
