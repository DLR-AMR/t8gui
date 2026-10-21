// One pipeline object in the 3D scene: geometry built by the mesh worker, a cell color texture and the
// materials for drawing and picking.

import * as THREE from 'three';
import { Line2 } from 'three/addons/lines/Line2.js';
import { LineGeometry } from 'three/addons/lines/LineGeometry.js';
import { LineMaterial } from 'three/addons/lines/LineMaterial.js';
import { mergeGeometries } from 'three/addons/utils/BufferGeometryUtils.js';
import type { MeshPayload } from '../api/payload';
import { applySelection, computeColors, fieldValues, type Legend } from './coloring';
import type { Theme } from './colormaps';
import { GHOST_OPACITY, SEE_THROUGH_OPACITY, vectorField, type DisplaySettings } from './display';
import type { BuildResult, LoadResult } from './mesh.worker';
import type { ArrowBuffers } from './meshBuilder';
import type { MeshWorkerClient } from './meshWorkerClient';
import { arrowMaterial, arrowPickMaterial, createColorTexture, lineMaterial, pickMaterial, surfaceMaterial } from './shaders';

export interface ThemeColors {
  theme: Theme;
  edge: string;
  wire: string;
  selection: string;
}

function geometryFrom(positions: Float32Array, cellIds: Uint32Array, index?: Uint32Array, edge?: Uint16Array) {
  const geometry = new THREE.BufferGeometry();
  geometry.setAttribute('position', new THREE.BufferAttribute(positions, 3));
  geometry.setAttribute('cellId', new THREE.BufferAttribute(cellIds, 1));
  if (edge) geometry.setAttribute('edgeDistance', new THREE.BufferAttribute(edge, 4, true));
  if (index) geometry.setIndex(new THREE.BufferAttribute(index, 1));
  geometry.computeBoundingSphere();
  return geometry;
}

/** One instance of the arrow per cell (shaders.ts): along +y, 1 long and centered on the origin, with ParaView's
 * proportions. The arrow is built for each geometry, as geometries that share attributes break when one of them is
 * disposed. */
function arrowsFrom(arrows: ArrowBuffers) {
  const shaft = new THREE.CylinderGeometry(0.03, 0.03, 0.65, 12).translate(0, -0.175, 0);
  const head = new THREE.ConeGeometry(0.1, 0.35, 12).translate(0, 0.325, 0);
  const arrow = mergeGeometries([shaft, head])!;
  const geometry = new THREE.InstancedBufferGeometry();
  geometry.setIndex(arrow.index);
  geometry.setAttribute('position', arrow.getAttribute('position'));
  geometry.setAttribute('normal', arrow.getAttribute('normal'));
  geometry.setAttribute('center', new THREE.InstancedBufferAttribute(arrows.centers, 3));
  geometry.setAttribute('vector', new THREE.InstancedBufferAttribute(arrows.vectors, 3));
  geometry.setAttribute('cellId', new THREE.InstancedBufferAttribute(arrows.cellIds, 1));
  geometry.instanceCount = arrows.cellIds.length;
  for (const part of [shaft, head, arrow]) part.dispose();
  return geometry;
}

type Part = THREE.Mesh | THREE.LineSegments | THREE.Points;
type Materials = { surface: THREE.RawShaderMaterial; line: THREE.RawShaderMaterial; wire: THREE.RawShaderMaterial; point: THREE.RawShaderMaterial };

/** A see-through part of the mesh: the cells with this state in computeMask, drawn translucent after the rest. */
interface SeeThroughSpec {
  state: number;
  /** Picked by the mouse; otherwise the part can not hide what lies behind it from the mouse. */
  pickable: boolean;
  opacity: (display: DisplaySettings) => number;
}

/** What clip and threshold cut away with "see-through" on; and the ghosts of a process's view, which are picked, so
 * their data can be read. */
const SEE_THROUGH: SeeThroughSpec[] = [
  { state: 2, pickable: false, opacity: (d) => d.clip.seeThroughOpacity ?? SEE_THROUGH_OPACITY },
  { state: 3, pickable: false, opacity: (d) => d.threshold.seeThroughOpacity ?? SEE_THROUGH_OPACITY },
  { state: 4, pickable: true, opacity: (d) => d.ghostOpacity ?? GHOST_OPACITY },
];

export class MeshActor {
  readonly group = new THREE.Group();
  readonly colors: THREE.DataTexture;
  readonly surfaceMat: THREE.RawShaderMaterial;
  readonly lineMat: THREE.RawShaderMaterial;
  readonly wireMat: THREE.RawShaderMaterial;
  readonly pointMat: THREE.RawShaderMaterial;
  readonly arrowMat: THREE.RawShaderMaterial;
  /** The see-through parts, each with its own materials (for its opacity) and objects. */
  readonly seeThrough: { spec: SeeThroughSpec; materials: Materials; depth: THREE.RawShaderMaterial; objects: Part[] }[];
  readonly pickMeshMat = pickMaterial();
  readonly pickLineMat = pickMaterial();
  readonly pickPointMat = pickMaterial();
  readonly pickArrowMat = arrowPickMaterial();
  surface: THREE.Mesh | null = null;
  wireframe: THREE.LineSegments | null = null;
  lines: THREE.LineSegments | null = null;
  points: THREE.Points | null = null;
  /** The arrows of the Vectors representation. */
  arrows: THREE.Mesh | null = null;
  curve: Line2 | null = null;
  legend: Legend = { title: '', kind: 'none' };
  /** Drawing buffer size in pixels, needed by the screen-space curve material. */
  readonly resolution = new THREE.Vector2(1, 1);
  selected = new Set<number>();
  /** Per-cell visibility from clip/threshold/hidden cells (the see-through part counts as invisible); undefined: all
   * visible. */
  mask: Uint8Array | undefined;
  private baseColors: Uint8Array | null = null;
  private buildVersion = 0;
  private builtKey = '';

  constructor(
    readonly objectId: number,
    readonly mesh: MeshPayload,
    readonly workerKey: number,
    readonly topology: LoadResult,
    private readonly worker: MeshWorkerClient,
    public display: DisplaySettings,
  ) {
    this.colors = createColorTexture(mesh.numCells);
    this.surfaceMat = surfaceMaterial(this.colors);
    this.lineMat = lineMaterial(this.colors);
    this.wireMat = lineMaterial(this.colors);
    this.pointMat = lineMaterial(this.colors);
    this.arrowMat = arrowMaterial(this.colors);
    this.seeThrough = SEE_THROUGH.map((spec) => ({
      spec,
      materials: { surface: surfaceMaterial(this.colors), line: lineMaterial(this.colors), wire: lineMaterial(this.colors), point: lineMaterial(this.colors) },
      depth: Object.assign(surfaceMaterial(this.colors), { colorWrite: false }),
      objects: [],
    }));
    this.group.name = `object-${objectId}`;
  }

  get numCells() {
    return this.mesh.numCells;
  }

  /** Centroid of a cell in the actor's local coordinates. */
  centroid(cell: number): THREE.Vector3 {
    const c = this.topology.centroids;
    return new THREE.Vector3(c[3 * cell], c[3 * cell + 1], c[3 * cell + 2]);
  }

  /** How each cell is drawn, from the ghosts, clip, threshold and hidden cells: 1 normally, 0 not at all, or the state
   * of a see-through part (SEE_THROUGH). undefined: all normally. */
  private computeMask(): Uint8Array | undefined {
    const { clip, threshold, hidden } = this.display;
    const ghost = this.mesh.ghost;
    if (!clip.enabled && !threshold.enabled && hidden.length === 0 && !ghost) return undefined;
    const n = this.mesh.numCells;
    const mask = new Uint8Array(n).fill(1);
    if (ghost) {
      const shown = this.display.ghosts ?? true;
      for (let i = 0; i < n; i++) if (ghost[i]) mask[i] = shown ? 4 : 0;
    }
    // A cut-away cell becomes see-through if its filter says so (the first filter that cuts it decides how), unless
    // something hides it altogether.
    const cutAway = (i: number, seeThrough: boolean | undefined, state: number) => {
      if (!seeThrough) mask[i] = 0;
      else if (mask[i] === 1) mask[i] = state;
    };
    if (clip.enabled) {
      const axis = clip.axis;
      const lo = this.mesh.bbox[axis] - this.mesh.origin[axis];
      const hi = this.mesh.bbox[axis + 3] - this.mesh.origin[axis];
      const cut = lo + clip.position * (hi - lo);
      const c = this.topology.centroids;
      for (let i = 0; i < n; i++) {
        const keep = c[3 * i + axis] <= cut;
        if (keep === clip.invert) cutAway(i, clip.seeThrough, 2);
      }
    }
    if (threshold.enabled) {
      const values = fieldValues(this.mesh, threshold.field);
      for (let i = 0; i < n; i++) if (values[i] < threshold.min || values[i] > threshold.max) cutAway(i, threshold.seeThrough, 3);
    }
    for (const cell of hidden) if (cell < n) mask[cell] = 0;
    return mask;
  }

  /** Rebuild the geometry if representation, shrink, clip or threshold changed. */
  async rebuild(force = false): Promise<boolean> {
    const d = this.display;
    let hiddenHash = 0;
    for (const cell of d.hidden) hiddenHash = (Math.imul(hiddenHash, 31) + cell) | 0;
    // The opacity of a see-through part is a uniform; changing it needs no new geometry.
    const filters = [d.clip, d.threshold].map((filter) => ({ ...filter, seeThroughOpacity: undefined }));
    // The Vectors representation draws the arrows of one field (the see-through parts get none) and the wireframe.
    const vectors = d.representation === 'vectors' ? vectorField(this.mesh, d)?.name : undefined;
    const key = JSON.stringify([d.representation, vectors, d.shrink, ...filters, d.ghosts, d.hidden.length, hiddenHash]);
    if (!force && key === this.builtKey) return false;
    this.builtKey = key;
    const version = ++this.buildVersion;
    const state = this.computeMask();
    const options = { shrink: d.shrink, wireframe: d.representation === 'wireframe' || d.representation === 'vectors', points: d.representation === 'points' };
    const only = (kind: number) => (state?.includes(kind) ? state.map((s) => (s === kind ? 1 : 0)) : undefined);
    const mask = state?.map((s) => (s === 1 ? 1 : 0));
    const [result, ...seeThrough] = await Promise.all([
      this.worker.build(this.workerKey, { mask, ...options, vectors }),
      ...this.seeThrough.map(({ spec }) => {
        const part = only(spec.state);
        return part ? this.worker.build(this.workerKey, { mask: part, ...options }) : null;
      }),
    ]);
    if (version !== this.buildVersion) return false; // a newer build is on its way
    this.mask = mask;
    this.replaceGeometry(result, seeThrough);
    return true;
  }

  /** The objects of one build: surface, wireframe, lines (1D cells) and points (vertices), with their materials and,
   * if they can be picked, pick materials. */
  private parts(result: BuildResult, materials: Materials, pickable: boolean) {
    const s = result.surface;
    const make = <T extends Part>(object: T, pick: THREE.RawShaderMaterial) => {
      if (pickable) object.userData.pick = pick;
      this.group.add(object);
      return object;
    };
    return {
      surface: s.index.length > 0 ? make(new THREE.Mesh(geometryFrom(s.positions, s.cellIds, s.index, s.edgeDistance), materials.surface), this.pickMeshMat) : null,
      wireframe:
        result.wireframe && result.wireframe.positions.length > 0
          ? make(new THREE.LineSegments(geometryFrom(result.wireframe.positions, result.wireframe.cellIds), materials.wire), this.pickLineMat)
          : null,
      lines: result.lines.positions.length > 0 ? make(new THREE.LineSegments(geometryFrom(result.lines.positions, result.lines.cellIds), materials.line), this.pickLineMat) : null,
      points: result.points.positions.length > 0 ? make(new THREE.Points(geometryFrom(result.points.positions, result.points.cellIds), materials.point), this.pickPointMat) : null,
    };
  }

  private replaceGeometry(result: BuildResult, seeThrough: (BuildResult | null)[]) {
    for (const object of [this.surface, this.wireframe, this.lines, this.points, this.arrows, ...this.seeThrough.flatMap((p) => p.objects)]) {
      if (object) {
        this.group.remove(object);
        object.geometry.dispose();
      }
    }
    ({ surface: this.surface, wireframe: this.wireframe, lines: this.lines, points: this.points } = this.parts(
      result,
      { surface: this.surfaceMat, line: this.lineMat, wire: this.wireMat, point: this.pointMat },
      true,
    ));
    this.arrows = null;
    if (result.arrows && result.arrows.cellIds.length > 0) {
      this.arrows = new THREE.Mesh(arrowsFrom(result.arrows), this.arrowMat);
      // The geometry's bounds are those of a single arrow at the origin.
      this.arrows.frustumCulled = false;
      this.arrows.userData.pick = this.pickArrowMat;
      this.group.add(this.arrows);
    }
    this.seeThrough.forEach((part, i) => {
      part.objects = [];
      const built = seeThrough[i];
      if (!built) return;
      const parts = this.parts(built, part.materials, part.spec.pickable);
      // The surface first goes into the depth buffer alone, after everything opaque; then only its front-most faces
      // pass the depth test and get color. Without this, the part's back faces would show through its front faces.
      const depth = parts.surface ? new THREE.Mesh(parts.surface.geometry, part.depth) : null;
      if (depth) this.group.add(depth);
      for (const object of [depth, parts.surface, parts.wireframe, parts.lines, parts.points]) {
        if (!object) continue;
        object.userData.kind = object === parts.surface || object === depth ? 'surface' : object === parts.wireframe ? 'wireframe' : object === parts.points ? 'points' : 'lines';
        object.renderOrder = object === depth ? 1 : 2;
        part.objects.push(object);
      }
    });
    this.applyRepresentation();
  }

  /** The space-filling curve: centroids of the visible cells in global element order. Its color runs from blue
   * (first element) to red (last), dark on the light theme and light on the dark theme, to stand out on any
   * face color. */
  updateCurve(theme: Theme) {
    const [from, to] = theme === 'light' ? [[13, 54, 107], [181, 42, 42]] : [[158, 197, 244], [244, 181, 176]];
    const color = new THREE.Color();
    if (this.curve) {
      this.group.remove(this.curve);
      this.curve.geometry.dispose();
      this.curve.material.dispose();
      this.curve = null;
    }
    if (!this.display.sfcCurve) return;
    // A process's view: the curve runs through its own elements, not through its ghosts.
    const n = this.mesh.numLocal;
    const cells: number[] = [];
    for (let c = 0; c < n; c++) if (!this.mask || this.mask[c]) cells.push(c);
    if (cells.length < 2) return;
    const positions = new Float32Array(3 * cells.length);
    const colors = new Float32Array(3 * cells.length);
    cells.forEach((cell, i) => {
      positions.set(this.topology.centroids.subarray(3 * cell, 3 * cell + 3), 3 * i);
      const f = cell / Math.max(1, n - 1);
      // The line material expects linear colors; the ramp is defined in sRGB.
      color.setRGB(...([0, 1, 2].map((c) => (from[c] + f * (to[c] - from[c])) / 255) as [number, number, number]), THREE.SRGBColorSpace);
      colors.set([color.r, color.g, color.b], 3 * i);
    });
    const geometry = new LineGeometry();
    geometry.setPositions(positions);
    geometry.setColors(colors);
    // A screen-space line of 2.5 px, drawn on top: inside volumes it would otherwise be hidden by the surface.
    const material = new LineMaterial({ linewidth: 2.5, vertexColors: true, depthTest: false, transparent: true });
    material.resolution.copy(this.resolution);
    this.curve = new Line2(geometry, material);
    this.curve.renderOrder = 10;
    this.group.add(this.curve);
  }

  /** Visibility of the parts and the uniforms that follow from the display settings. */
  applyRepresentation() {
    const d = this.display;
    const surfaceVisible = d.representation === 'surface' || d.representation === 'surface-edges';
    const wireframeVisible = d.representation === 'wireframe' || d.representation === 'vectors';
    if (this.surface) this.surface.visible = surfaceVisible;
    if (this.wireframe) this.wireframe.visible = wireframeVisible;
    if (this.points) this.points.visible = d.representation === 'points' || this.mesh.dim === 0;
    if (this.arrows) this.arrows.visible = d.representation === 'vectors';
    for (const object of this.seeThrough.flatMap((p) => p.objects)) {
      const kind = object.userData.kind;
      object.visible = kind === 'surface' ? surfaceVisible : kind === 'wireframe' ? wireframeVisible : kind === 'points' ? d.representation === 'points' || this.mesh.dim === 0 : true;
    }
    // Next to the arrows, which carry the colors, the wireframe is drawn in one color.
    for (const material of [this.wireMat, ...this.seeThrough.map((p) => p.materials.wire)]) {
      material.uniforms.useCellColors.value = d.coloring.field === 'solid' || d.representation === 'vectors' ? 0 : 1;
    }
    for (const material of [this.arrowMat, this.pickArrowMat]) material.uniforms.scale.value = d.vectors?.scale ?? 1;
    for (const material of [this.surfaceMat, ...this.seeThrough.map((p) => p.materials.surface)]) {
      material.uniforms.showEdges.value = d.representation === 'surface-edges' ? 1 : 0;
      material.uniforms.edgeWidth.value = d.edgeWidth;
    }
    const transparent = d.opacity < 0.999;
    for (const material of [this.surfaceMat, this.lineMat, this.wireMat, this.pointMat, this.arrowMat]) {
      material.uniforms.opacity.value = d.opacity;
      material.transparent = transparent;
      material.depthWrite = !transparent;
    }
    for (const { spec, materials } of this.seeThrough) {
      for (const material of Object.values(materials)) {
        material.uniforms.opacity.value = spec.opacity(d);
        material.transparent = true;
        material.depthWrite = false;
      }
      materials.point.uniforms.pointSize.value = d.pointSize;
    }
    this.pointMat.uniforms.pointSize.value = d.pointSize;
    this.pickPointMat.uniforms.pointSize.value = d.pointSize;
  }

  /** Recompute the cell colors (after a change of coloring, theme or adjacency). */
  recolor(theme: ThemeColors) {
    const adjacency = { start: this.topology.adjacencyStart, list: this.topology.adjacency };
    const result = computeColors(this.mesh, this.display.coloring, theme.theme, adjacency, this.mask);
    if (this.mesh.rank !== null) {
      const ghosts = this.mesh.numCells - this.mesh.numLocal;
      const shown = (this.display.ghosts ?? true) ? 'see-through' : 'hidden';
      result.legend.note = `Process ${this.mesh.rank}: ${this.mesh.numLocal.toLocaleString()} elements and ${ghosts.toLocaleString()} ghosts (${shown})`;
    }
    this.baseColors = result.rgba;
    this.legend = result.legend;
    this.uploadColors();
    this.setThemeColors(theme);
  }

  setThemeColors(theme: ThemeColors) {
    const parts = this.seeThrough.map((p) => p.materials);
    for (const material of [this.surfaceMat, ...parts.map((m) => m.surface)]) material.uniforms.edgeColor.value.set(theme.edge);
    for (const material of [this.surfaceMat, this.lineMat, this.wireMat, this.pointMat, this.arrowMat, ...parts.flatMap((m) => Object.values(m))]) {
      material.uniforms.selectionColor.value.set(theme.selection);
    }
    for (const material of [this.wireMat, ...parts.map((m) => m.wire)]) material.uniforms.solidColor.value.set(theme.wire);
  }

  setSelection(cells: Iterable<number>) {
    this.selected = new Set(cells);
    this.uploadColors();
  }

  private uploadColors() {
    if (!this.baseColors) return;
    const data = this.colors.image.data as Uint8Array;
    data.set(this.baseColors);
    applySelection(data.subarray(0, this.baseColors.length), this.selected);
    this.colors.needsUpdate = true;
  }

  /** Swap in the pick materials (for the id pass) or back. */
  setResolution(width: number, height: number) {
    this.resolution.set(width, height);
    this.curve?.material.resolution.set(width, height);
  }

  usePickMaterials(pick: boolean, base: number) {
    if (this.curve) this.curve.visible = !pick;
    // A see-through part that is not picked is not drawn into the id pass either.
    const seeThrough = this.seeThrough.flatMap((p) => p.objects);
    if (pick) for (const object of seeThrough) object.visible = object.visible && !!object.userData.pick;
    else this.applyRepresentation();
    for (const object of [this.surface, this.wireframe, this.lines, this.points, this.arrows, ...seeThrough]) {
      if (!object?.userData.pick) continue;
      const pickMat = object.userData.pick as THREE.RawShaderMaterial;
      if (pick) {
        object.userData.material = object.material;
        pickMat.uniforms.pickBase.value = base;
        object.material = pickMat;
      } else if (object.userData.material) {
        object.material = object.userData.material;
      }
    }
  }

  dispose() {
    for (const object of [this.surface, this.wireframe, this.lines, this.points, this.arrows, ...this.seeThrough.flatMap((p) => p.objects)]) object?.geometry.dispose();
    const seeThroughMaterials = this.seeThrough.flatMap((p) => [...Object.values(p.materials), p.depth]);
    for (const material of [this.surfaceMat, this.lineMat, this.wireMat, this.pointMat, this.arrowMat, ...seeThroughMaterials, this.pickMeshMat, this.pickLineMat, this.pickPointMat, this.pickArrowMat]) {
      material.dispose();
    }
    this.colors.dispose();
    this.worker.dispose(this.workerKey);
  }
}
