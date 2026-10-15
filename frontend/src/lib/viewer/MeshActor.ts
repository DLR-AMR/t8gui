// One pipeline object in the 3D scene: geometry built by the mesh worker, a cell color texture and the
// materials for drawing and picking.

import * as THREE from 'three';
import { Line2 } from 'three/addons/lines/Line2.js';
import { LineGeometry } from 'three/addons/lines/LineGeometry.js';
import { LineMaterial } from 'three/addons/lines/LineMaterial.js';
import type { MeshPayload } from '../api/payload';
import { applySelection, computeColors, fieldValues, type Legend } from './coloring';
import type { Theme } from './colormaps';
import type { DisplaySettings } from './display';
import type { BuildResult, LoadResult } from './mesh.worker';
import type { MeshWorkerClient } from './meshWorkerClient';
import { createColorTexture, lineMaterial, pickMaterial, surfaceMaterial } from './shaders';

export interface ThemeColors {
  theme: Theme;
  edge: string;
  wire: string;
  selection: string;
}

function geometryFrom(positions: Float32Array, cellIds: Uint32Array, index?: Uint32Array, edge?: Uint8Array) {
  const geometry = new THREE.BufferGeometry();
  geometry.setAttribute('position', new THREE.BufferAttribute(positions, 3));
  geometry.setAttribute('cellId', new THREE.BufferAttribute(cellIds, 1));
  if (edge) geometry.setAttribute('edgeDistance', new THREE.BufferAttribute(edge, 4, true));
  if (index) geometry.setIndex(new THREE.BufferAttribute(index, 1));
  geometry.computeBoundingSphere();
  return geometry;
}

export class MeshActor {
  readonly group = new THREE.Group();
  readonly colors: THREE.DataTexture;
  readonly surfaceMat: THREE.RawShaderMaterial;
  readonly lineMat: THREE.RawShaderMaterial;
  readonly wireMat: THREE.RawShaderMaterial;
  readonly pointMat: THREE.RawShaderMaterial;
  readonly pickMeshMat = pickMaterial();
  readonly pickLineMat = pickMaterial();
  readonly pickPointMat = pickMaterial();
  surface: THREE.Mesh | null = null;
  wireframe: THREE.LineSegments | null = null;
  lines: THREE.LineSegments | null = null;
  points: THREE.Points | null = null;
  curve: Line2 | null = null;
  legend: Legend = { title: '', kind: 'none' };
  /** Drawing buffer size in pixels, needed by the screen-space curve material. */
  readonly resolution = new THREE.Vector2(1, 1);
  selected = new Set<number>();
  /** Per-cell visibility from clip/threshold/hidden cells; undefined: all visible. */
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

  /** Recompute which cells are visible from the clip and threshold settings. */
  private computeMask(): Uint8Array | undefined {
    const { clip, threshold, hidden } = this.display;
    if (!clip.enabled && !threshold.enabled && hidden.length === 0) return undefined;
    const n = this.mesh.numCells;
    const mask = new Uint8Array(n).fill(1);
    if (clip.enabled) {
      const axis = clip.axis;
      const lo = this.mesh.bbox[axis] - this.mesh.origin[axis];
      const hi = this.mesh.bbox[axis + 3] - this.mesh.origin[axis];
      const cut = lo + clip.position * (hi - lo);
      const c = this.topology.centroids;
      for (let i = 0; i < n; i++) {
        const keep = c[3 * i + axis] <= cut;
        if (keep === clip.invert) mask[i] = 0;
      }
    }
    if (threshold.enabled) {
      const values = fieldValues(this.mesh, threshold.field);
      for (let i = 0; i < n; i++) if (values[i] < threshold.min || values[i] > threshold.max) mask[i] = 0;
    }
    for (const cell of hidden) if (cell < n) mask[cell] = 0;
    return mask;
  }

  /** Rebuild the geometry if representation, shrink, clip or threshold changed. */
  async rebuild(force = false): Promise<boolean> {
    const d = this.display;
    let hiddenHash = 0;
    for (const cell of d.hidden) hiddenHash = (Math.imul(hiddenHash, 31) + cell) | 0;
    const key = JSON.stringify([d.representation, d.shrink, d.clip, d.threshold, d.hidden.length, hiddenHash]);
    if (!force && key === this.builtKey) return false;
    this.builtKey = key;
    const version = ++this.buildVersion;
    const mask = this.computeMask();
    const result = await this.worker.build(this.workerKey, {
      mask,
      shrink: d.shrink,
      wireframe: d.representation === 'wireframe',
      points: d.representation === 'points',
    });
    if (version !== this.buildVersion) return false; // a newer build is on its way
    this.mask = mask;
    this.replaceGeometry(result);
    return true;
  }

  private replaceGeometry(result: BuildResult) {
    for (const object of [this.surface, this.wireframe, this.lines, this.points]) {
      if (object) {
        this.group.remove(object);
        object.geometry.dispose();
      }
    }
    this.surface = this.wireframe = this.lines = this.points = null;
    const s = result.surface;
    if (s.index.length > 0) {
      this.surface = new THREE.Mesh(geometryFrom(s.positions, s.cellIds, s.index, s.edgeDistance), this.surfaceMat);
      this.surface.userData.pick = this.pickMeshMat;
      this.group.add(this.surface);
    }
    if (result.wireframe && result.wireframe.positions.length > 0) {
      this.wireframe = new THREE.LineSegments(geometryFrom(result.wireframe.positions, result.wireframe.cellIds), this.wireMat);
      this.wireframe.userData.pick = this.pickLineMat;
      this.group.add(this.wireframe);
    }
    if (result.lines.positions.length > 0) {
      this.lines = new THREE.LineSegments(geometryFrom(result.lines.positions, result.lines.cellIds), this.lineMat);
      this.lines.userData.pick = this.pickLineMat;
      this.group.add(this.lines);
    }
    if (result.points.positions.length > 0) {
      this.points = new THREE.Points(geometryFrom(result.points.positions, result.points.cellIds), this.pointMat);
      this.points.userData.pick = this.pickPointMat;
      this.group.add(this.points);
    }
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
    const n = this.mesh.numCells;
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
    if (this.surface) this.surface.visible = surfaceVisible;
    if (this.wireframe) this.wireframe.visible = d.representation === 'wireframe';
    if (this.points) this.points.visible = d.representation === 'points' || this.mesh.dim === 0;
    this.surfaceMat.uniforms.showEdges.value = d.representation === 'surface-edges' ? 1 : 0;
    this.surfaceMat.uniforms.edgeWidth.value = d.edgeWidth;
    const transparent = d.opacity < 0.999;
    for (const material of [this.surfaceMat, this.lineMat, this.wireMat, this.pointMat]) {
      material.uniforms.opacity.value = d.opacity;
      material.transparent = transparent;
      material.depthWrite = !transparent;
    }
    this.pointMat.uniforms.pointSize.value = d.pointSize;
    this.pickPointMat.uniforms.pointSize.value = d.pointSize;
  }

  /** Recompute the cell colors (after a change of coloring, theme or adjacency). */
  recolor(theme: ThemeColors) {
    const adjacency = { start: this.topology.adjacencyStart, list: this.topology.adjacency };
    const result = computeColors(this.mesh, this.display.coloring, theme.theme, adjacency, this.mask);
    this.baseColors = result.rgba;
    this.legend = result.legend;
    this.uploadColors();
    this.setThemeColors(theme);
  }

  setThemeColors(theme: ThemeColors) {
    this.surfaceMat.uniforms.edgeColor.value.set(theme.edge);
    for (const material of [this.surfaceMat, this.lineMat, this.wireMat, this.pointMat]) {
      material.uniforms.selectionColor.value.set(theme.selection);
    }
    this.wireMat.uniforms.useCellColors.value = this.display.coloring.field === 'solid' ? 0 : 1;
    this.wireMat.uniforms.solidColor.value.set(theme.wire);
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
    for (const object of [this.surface, this.wireframe, this.lines, this.points]) {
      if (!object) continue;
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
    for (const object of [this.surface, this.wireframe, this.lines, this.points]) object?.geometry.dispose();
    for (const material of [this.surfaceMat, this.lineMat, this.wireMat, this.pointMat, this.pickMeshMat, this.pickLineMat, this.pickPointMat]) {
      material.dispose();
    }
    this.colors.dispose();
    this.worker.dispose(this.workerKey);
  }
}
