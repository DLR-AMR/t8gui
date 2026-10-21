// Per-object display settings (what the Display panel edits).

import type { MeshField, MeshPayload } from '../api/payload';
import type { ColoringSettings } from './coloring';

export type Representation = 'surface' | 'surface-edges' | 'wireframe' | 'points' | 'vectors';

const REPRESENTATIONS: { id: Representation; label: string }[] = [
  { id: 'surface-edges', label: 'Surface with edges' },
  { id: 'surface', label: 'Surface' },
  { id: 'wireframe', label: 'Wireframe' },
  { id: 'points', label: 'Points' },
  { id: 'vectors', label: 'Vectors' },
];

/** Opacity of a see-through part unless the display settings give one. */
export const SEE_THROUGH_OPACITY = 0.2;

/** Opacity of the ghosts of a process's view unless the display settings give one. */
export const GHOST_OPACITY = 0.35;

export interface DisplaySettings {
  representation: Representation;
  coloring: ColoringSettings;
  opacity: number;
  /** 1: off; smaller values shrink every cell towards its centroid. */
  shrink: number;
  edgeWidth: number;
  pointSize: number;
  /** `seeThrough`: draw what is cut away translucent, with `seeThroughOpacity`, instead of not at all (missing in old
   * settings: off, SEE_THROUGH_OPACITY). */
  clip: { enabled: boolean; axis: 0 | 1 | 2; position: number; invert: boolean; seeThrough?: boolean; seeThroughOpacity?: number };
  threshold: { enabled: boolean; field: string; min: number; max: number; seeThrough?: boolean; seeThroughOpacity?: number };
  /** Cells hidden by the user (hide/isolate selection). */
  hidden: number[];
  /** Draw the space-filling curve through the element centroids. */
  sfcCurve: boolean;
  /** The Vectors style: the element data field it draws (see vectorField) and the length of an arrow per unit of
   * magnitude (missing in old settings: the first field, 1). */
  vectors?: { field: string; scale: number };
  /** Show only what this process holds, with its ghost elements; null (or missing in old settings): everything. */
  process?: number | null;
  /** Draw the elements curved, through the middles of their edges mapped by the geometry (missing in old settings:
   * straight). */
  curved?: boolean;
  /** In the view of a process: draw its ghost elements, see-through with `ghostOpacity` (missing: yes, GHOST_OPACITY). */
  ghosts?: boolean;
  ghostOpacity?: number;
}

/** Defaults for an object: forests with several levels are colored by level, everything else by tree. */
export function defaultDisplay(kind: 'cmesh' | 'forest', levelsVary = false): DisplaySettings {
  return {
    representation: 'surface-edges',
    coloring: { field: kind === 'forest' && levelsVary ? 'level' : 'tree_id', colormap: 'viridis', range: null, logScale: false },
    opacity: 1,
    shrink: 1,
    edgeWidth: 1.2,
    pointSize: 6,
    clip: { enabled: false, axis: 0, position: 0.5, invert: false, seeThrough: false, seeThroughOpacity: SEE_THROUGH_OPACITY },
    threshold: { enabled: false, field: 'level', min: 0, max: 0, seeThrough: false, seeThroughOpacity: SEE_THROUGH_OPACITY },
    hidden: [],
    sfcCurve: false,
    vectors: { field: '', scale: 1 },
    process: null,
    ghosts: true,
    ghostOpacity: GHOST_OPACITY,
  };
}

/** The element data the Vectors style can draw: fields with one component per dimension of the mesh. */
export function vectorFields(mesh: MeshPayload): MeshField[] {
  return mesh.dim > 0 ? mesh.fields.filter((f) => f.elementData && f.components === mesh.dim) : [];
}

/** The field the Vectors style draws: the chosen one, or else the first one it can draw. */
export function vectorField(mesh: MeshPayload, display: DisplaySettings): MeshField | undefined {
  const fields = vectorFields(mesh);
  return fields.find((f) => f.name === display.vectors?.field) ?? fields[0];
}

/** The styles for the select, Vectors greyed out with the reason when \a mesh has nothing it can draw. */
export function representationOptions(mesh: MeshPayload | null | undefined): { id: Representation; label: string; disabled: boolean }[] {
  const components = mesh ? `${mesh.dim} component${mesh.dim === 1 ? '' : 's'}` : '';
  const reason = !mesh ? 'show the object first' : mesh.dim === 0 ? 'not for vertices' : vectorFields(mesh).length === 0 ? `needs element data with ${components}` : '';
  return REPRESENTATIONS.map((r) => (r.id === 'vectors' && reason ? { ...r, label: `${r.label} (${reason})`, disabled: true } : { ...r, disabled: false }));
}
