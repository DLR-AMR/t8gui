// Per-object display settings (what the Display panel edits).

import type { ColoringSettings } from './coloring';

export type Representation = 'surface' | 'surface-edges' | 'wireframe' | 'points';

/** Opacity of a see-through part unless the display settings give one. */
export const SEE_THROUGH_OPACITY = 0.2;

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
  };
}
