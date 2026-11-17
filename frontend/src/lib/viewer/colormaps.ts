// Color palettes. Categorical colors are the validated 8-hue palette (fixed order, separately stepped for the
// light and dark theme). Sequential maps are perceptually uniform; no rainbow maps.

export type Rgb = [number, number, number];
export type Theme = 'light' | 'dark';

export function hexToRgb(hex: string): Rgb {
  const value = parseInt(hex.replace('#', ''), 16);
  return [(value >> 16) & 255, (value >> 8) & 255, value & 255];
}

export const CATEGORICAL: Record<Theme, string[]> = {
  light: ['#2a78d6', '#eb6834', '#1baf7a', '#eda100', '#e87ba4', '#008300', '#6250d6', '#e34948'],
  dark: ['#3987e5', '#d95926', '#199e70', '#c98500', '#d55181', '#008300', '#9085e9', '#e66767'],
};

export const CATEGORY_NAMES = ['blue', 'orange', 'aqua', 'yellow', 'magenta', 'green', 'violet', 'red'];

/** Palette slot pairs that must not touch (normal-vision difference too small). */
export const HARD_CONFLICTS: [number, number][] = [
  [0, 6],
  [1, 3],
  [1, 4],
  [1, 7],
  [4, 7],
  [2, 5],
  [3, 7],
];

/** Palette slot pairs that should not touch (hard to tell apart with color vision deficiencies). */
export const SOFT_CONFLICTS: [number, number][] = [
  [1, 5],
  [2, 4],
  [2, 7],
  [5, 7],
  [3, 5],
];

/** Fixed colors for element shapes so that shapes that can share a face never get conflicting colors.
 * vertex, line, quad, triangle, hex, tet, prism, pyramid -> palette slot. */
export const SHAPE_SLOTS = [0, 0, 0, 1, 0, 6, 1, 2];

/** Palette slot of each face of an element, by shape (as in SHAPE_SLOTS). Faces that touch never get a hard conflict
 * for lines, quads, triangles, hexahedra and tetrahedra (opposite faces of a hexahedron are 0/1, 2/3 and 4/5); a
 * prism and a pyramid have one, so the faces are numbered beside their colors too. */
export const FACE_SLOTS = [[], [2, 5], [2, 5, 0, 6], [0, 2, 3], [2, 5, 0, 6, 1, 3], [0, 2, 3, 4], [0, 2, 3, 4, 6], [0, 2, 3, 4, 6]];

/** Colors of the x, y and z axes: in the corner of the view and in the local coordinate system of an element. */
export const AXIS_COLORS = [0xe34948, 0x1baf7a, 0x2a78d6];

export function faceColor(shape: number, face: number, theme: Theme): string {
  return CATEGORICAL[theme][FACE_SLOTS[shape][face]];
}

export interface Colormap {
  id: string;
  label: string;
  kind: 'sequential' | 'diverging';
  stops: string[];
}

export const COLORMAPS: Colormap[] = [
  {
    id: 'viridis',
    label: 'Viridis',
    kind: 'sequential',
    stops: ['#440154', '#482878', '#3e4989', '#31688e', '#26828e', '#1f9e89', '#35b779', '#6ece58', '#b5de2b', '#fde725'],
  },
  {
    id: 'cividis',
    label: 'Cividis',
    kind: 'sequential',
    stops: ['#00224e', '#123570', '#3b496c', '#575d6d', '#707173', '#8a8779', '#a69d75', '#c4b56c', '#e4cf5b', '#fee838'],
  },
  {
    id: 'magma',
    label: 'Magma',
    kind: 'sequential',
    stops: ['#000004', '#180f3d', '#440f76', '#721f81', '#9e2f7f', '#cd4071', '#f1605d', '#fd9668', '#feca8d', '#fcfdbf'],
  },
  {
    id: 'inferno',
    label: 'Inferno',
    kind: 'sequential',
    stops: ['#000004', '#1b0c41', '#4a0c6b', '#781c6d', '#a52c60', '#cf4446', '#ed6925', '#fb9b06', '#f7d13d', '#fcffa4'],
  },
  {
    id: 'blues',
    label: 'Blue',
    kind: 'sequential',
    stops: ['#cde2fb', '#9ec5f4', '#6da7ec', '#3987e5', '#256abf', '#184f95', '#0d366b'],
  },
  {
    id: 'coolwarm',
    label: 'Blue–red (diverging)',
    kind: 'diverging',
    stops: ['#256abf', '#6da7ec', '#b7d3f6', '#e1e0d9', '#f4b5b0', '#e66767', '#b52a2a'],
  },
];

/** A 256-entry lookup table of a colormap as RGB bytes. */
export function colormapLut(id: string): Uint8Array {
  const map = COLORMAPS.find((m) => m.id === id) ?? COLORMAPS[0];
  const stops = map.stops.map(hexToRgb);
  const lut = new Uint8Array(256 * 3);
  for (let i = 0; i < 256; i++) {
    const t = (i / 255) * (stops.length - 1);
    const k = Math.min(Math.floor(t), stops.length - 2);
    const f = t - k;
    for (let c = 0; c < 3; c++) lut[3 * i + c] = Math.round(stops[k][c] + f * (stops[k + 1][c] - stops[k][c]));
  }
  return lut;
}

export function cssGradient(id: string, direction = 'to right'): string {
  const map = COLORMAPS.find((m) => m.id === id) ?? COLORMAPS[0];
  return `linear-gradient(${direction}, ${map.stops.join(', ')})`;
}
