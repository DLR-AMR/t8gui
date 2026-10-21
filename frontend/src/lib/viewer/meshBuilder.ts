// Geometry preparation for rendering, independent of three.js so it can run in a Web Worker and in tests.
//
// buildTopology finds the unique faces (3D cells) and edges of a mesh by hashing their sorted point ids. A face
// shared by two cells is interior; a face with one cell is on the boundary. 2D cells are their own face.
// buildSurface then emits compact, non-indexed-per-face buffers for the faces that are visible under a cell
// visibility mask, optionally shrinking every cell towards its centroid.

import { SHAPE_DIM, SHAPE_EDGES, SHAPE_FACES } from './topology';

export interface MeshGeometry {
  points: Float32Array;
  cellTypes: Uint8Array;
  connectivity: Uint32Array;
  offsets: Uint32Array;
}

export interface Topology {
  numCells: number;
  dim: number;
  /** Face corners (4 per face, NONE in the 4th slot for triangles), in the order of the owning cell. */
  faceCorners: Uint32Array;
  faceCount: number;
  /** First cell of a face. */
  faceCellA: Uint32Array;
  /** Second cell of a face, NONE for boundary faces, SHEET for 2D cells. */
  faceCellB: Uint32Array;
  /** Unique edges (2 points each) and one cell that contains each edge. */
  edges: Uint32Array;
  edgeCell: Uint32Array;
  edgeCount: number;
  /** Cell centroids (3 per cell). */
  centroids: Float32Array;
  /** Cell adjacency in CSR form: neighbors of cell i are adjacency[adjacencyStart[i] .. adjacencyStart[i+1]). */
  adjacencyStart: Uint32Array;
  adjacency: Uint32Array;
}

export const NONE = 0xffffffff;
export const SHEET = 0xfffffffe;

/** Open addressing hash table keyed by up to four sorted uint32 values. */
class KeyTable {
  private readonly slots: Int32Array;
  private readonly mask: number;
  readonly keys: Uint32Array;
  count = 0;

  constructor(
    private readonly width: number,
    capacity: number,
  ) {
    let size = 16;
    while (size < 2 * capacity) size *= 2;
    this.slots = new Int32Array(size).fill(-1);
    this.mask = size - 1;
    this.keys = new Uint32Array(Math.max(1, capacity) * width);
  }

  /** Returns the index of the key and whether it was inserted now. */
  insert(key: ArrayLike<number>): [number, boolean] {
    const w = this.width;
    let h = 0x811c9dc5;
    for (let i = 0; i < w; i++) h = Math.imul(h ^ key[i], 0x01000193);
    h ^= h >>> 15;
    h = Math.imul(h, 0x2c1b3c6d);
    h ^= h >>> 12;
    let slot = h & this.mask;
    for (;;) {
      const index = this.slots[slot];
      if (index < 0) break;
      let equal = true;
      for (let i = 0; i < w; i++) {
        if (this.keys[index * w + i] !== key[i]) {
          equal = false;
          break;
        }
      }
      if (equal) return [index, false];
      slot = (slot + 1) & this.mask;
    }
    const index = this.count++;
    this.slots[slot] = index;
    for (let i = 0; i < w; i++) this.keys[index * w + i] = key[i];
    return [index, true];
  }
}

/** Copy the first n entries of key into out, sorted ascending; unused entries of out become NONE. */
function sortedKey(key: number[], n: number, out: number[]): number[] {
  for (let i = 0; i < 4; i++) out[i] = i < n ? key[i] : NONE;
  for (let i = 1; i < n; i++) {
    const value = out[i];
    let j = i - 1;
    while (j >= 0 && out[j] > value) {
      out[j + 1] = out[j];
      j--;
    }
    out[j + 1] = value;
  }
  return out;
}

export function buildTopology(mesh: MeshGeometry): Topology {
  const { points, cellTypes, connectivity, offsets } = mesh;
  const numCells = cellTypes.length;
  let dim = 0;
  let maxFaces = 0;
  let maxEdges = 0;
  for (let c = 0; c < numCells; c++) {
    const shape = cellTypes[c];
    dim = Math.max(dim, SHAPE_DIM[shape]);
    maxFaces += SHAPE_FACES[shape].length;
    maxEdges += SHAPE_EDGES[shape].length;
  }

  // Centroids.
  const centroids = new Float32Array(3 * numCells);
  for (let c = 0; c < numCells; c++) {
    const start = offsets[c];
    const n = offsets[c + 1] - start;
    let x = 0,
      y = 0,
      z = 0;
    for (let k = 0; k < n; k++) {
      const p = connectivity[start + k] * 3;
      x += points[p];
      y += points[p + 1];
      z += points[p + 2];
    }
    centroids[3 * c] = x / n;
    centroids[3 * c + 1] = y / n;
    centroids[3 * c + 2] = z / n;
  }

  // Faces.
  const faceTable = new KeyTable(4, maxFaces);
  const faceCorners = new Uint32Array(4 * maxFaces);
  const faceCellA = new Uint32Array(maxFaces);
  const faceCellB = new Uint32Array(maxFaces);
  const key = [0, 0, 0, 0];
  const lookup = [0, 0, 0, 0];
  for (let c = 0; c < numCells; c++) {
    const shape = cellTypes[c];
    const start = offsets[c];
    const sheet = SHAPE_DIM[shape] === 2;
    for (const face of SHAPE_FACES[shape]) {
      for (let i = 0; i < 4; i++) key[i] = i < face.length ? connectivity[start + face[i]] : NONE;
      const [index, inserted] = sheet
        ? [faceTable.count++, true]
        : faceTable.insert(sortedKey(key, face.length, lookup));
      if (inserted) {
        for (let i = 0; i < 4; i++) faceCorners[4 * index + i] = key[i];
        faceCellA[index] = c;
        faceCellB[index] = sheet ? SHEET : NONE;
      } else {
        faceCellB[index] = c;
      }
    }
  }
  const faceCount = faceTable.count;

  // Edges (for wireframes, and for the adjacency of 2D meshes).
  const edgeTable = new KeyTable(2, maxEdges);
  const edgeCell = new Uint32Array(maxEdges);
  const edgeOtherCell = new Uint32Array(maxEdges).fill(NONE);
  const pair = [0, 0];
  for (let c = 0; c < numCells; c++) {
    const shape = cellTypes[c];
    const start = offsets[c];
    for (const edge of SHAPE_EDGES[shape]) {
      const a = connectivity[start + edge[0]];
      const b = connectivity[start + edge[1]];
      pair[0] = Math.min(a, b);
      pair[1] = Math.max(a, b);
      const [index, inserted] = edgeTable.insert(pair);
      if (inserted) edgeCell[index] = c;
      else if (edgeOtherCell[index] === NONE && edgeCell[index] !== c) edgeOtherCell[index] = c;
    }
  }
  const edgeCount = edgeTable.count;

  // Cell adjacency: across faces in 3D, across edges in 2D, across points in 1D.
  const pairs: number[] = [];
  if (dim === 3) {
    for (let f = 0; f < faceCount; f++) {
      const b = faceCellB[f];
      if (b !== NONE && b !== SHEET) pairs.push(faceCellA[f], b);
    }
  } else if (dim === 2) {
    for (let e = 0; e < edgeCount; e++) if (edgeOtherCell[e] !== NONE) pairs.push(edgeCell[e], edgeOtherCell[e]);
  } else {
    const firstCellOfPoint = new Uint32Array(points.length / 3).fill(NONE);
    for (let c = 0; c < numCells; c++) {
      for (let k = offsets[c]; k < offsets[c + 1]; k++) {
        const p = connectivity[k];
        if (firstCellOfPoint[p] === NONE) firstCellOfPoint[p] = c;
        else if (firstCellOfPoint[p] !== c) pairs.push(firstCellOfPoint[p], c);
      }
    }
  }
  const degree = new Uint32Array(numCells + 1);
  for (let i = 0; i < pairs.length; i++) degree[pairs[i]]++;
  const adjacencyStart = new Uint32Array(numCells + 1);
  for (let c = 0; c < numCells; c++) adjacencyStart[c + 1] = adjacencyStart[c] + degree[c];
  const fill = adjacencyStart.slice(0, numCells);
  const adjacency = new Uint32Array(pairs.length);
  for (let i = 0; i < pairs.length; i += 2) {
    adjacency[fill[pairs[i]]++] = pairs[i + 1];
    adjacency[fill[pairs[i + 1]]++] = pairs[i];
  }

  return {
    numCells,
    dim,
    faceCorners: faceCorners.slice(0, 4 * faceCount),
    faceCount,
    faceCellA: faceCellA.slice(0, faceCount),
    faceCellB: faceCellB.slice(0, faceCount),
    edges: edgeTable.keys.slice(0, 2 * edgeCount),
    edgeCell: edgeCell.slice(0, edgeCount),
    edgeCount,
    centroids,
    adjacencyStart,
    adjacency,
  };
}

export interface SurfaceBuffers {
  positions: Float32Array;
  cellIds: Uint32Array;
  /** Distances to the face's edges at each vertex (4 x uint8, normalized), for shader-drawn element edges. */
  edgeDistance: Uint8Array;
  index: Uint32Array;
  faceCount: number;
}

export interface SurfaceOptions {
  /** Per cell: 1 visible, 0 hidden. Undefined: all visible. */
  mask?: Uint8Array;
  /** 1: no shrinking. Values below 1 pull every cell towards its centroid and show all of its faces. */
  shrink?: number;
}

const TRIANGLE_EDGE = [255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255];
const QUAD_EDGE = [0, 255, 0, 255, 255, 0, 0, 255, 255, 0, 255, 0, 0, 255, 255, 0];

export function buildSurface(mesh: MeshGeometry, topo: Topology, options: SurfaceOptions = {}): SurfaceBuffers {
  const { points } = mesh;
  const mask = options.mask;
  const shrink = options.shrink ?? 1;
  const shrinking = shrink < 0.999;
  const visible = (c: number) => (mask ? mask[c] !== 0 : true);

  // Collect (face, cell) pairs to draw.
  const drawFace: number[] = [];
  const drawCell: number[] = [];
  for (let f = 0; f < topo.faceCount; f++) {
    const a = topo.faceCellA[f];
    const b = topo.faceCellB[f];
    if (b === SHEET || b === NONE) {
      if (visible(a)) {
        drawFace.push(f);
        drawCell.push(a);
      }
      continue;
    }
    const va = visible(a);
    const vb = visible(b);
    if (shrinking) {
      if (va) {
        drawFace.push(f);
        drawCell.push(a);
      }
      if (vb) {
        drawFace.push(f);
        drawCell.push(b);
      }
    } else if (va !== vb) {
      drawFace.push(f);
      drawCell.push(va ? a : b);
    }
  }

  let vertexCount = 0;
  let indexCount = 0;
  for (const f of drawFace) {
    const quad = topo.faceCorners[4 * f + 3] !== NONE;
    vertexCount += quad ? 4 : 3;
    indexCount += quad ? 6 : 3;
  }
  const positions = new Float32Array(3 * vertexCount);
  const cellIds = new Uint32Array(vertexCount);
  const edgeDistance = new Uint8Array(4 * vertexCount);
  const index = new Uint32Array(indexCount);
  let v = 0;
  let i = 0;
  for (let n = 0; n < drawFace.length; n++) {
    const f = drawFace[n];
    const cell = drawCell[n];
    const quad = topo.faceCorners[4 * f + 3] !== NONE;
    const corners = quad ? 4 : 3;
    const cx = topo.centroids[3 * cell];
    const cy = topo.centroids[3 * cell + 1];
    const cz = topo.centroids[3 * cell + 2];
    const pattern = quad ? QUAD_EDGE : TRIANGLE_EDGE;
    for (let k = 0; k < corners; k++) {
      const p = 3 * topo.faceCorners[4 * f + k];
      let x = points[p],
        y = points[p + 1],
        z = points[p + 2];
      if (shrinking) {
        x = cx + shrink * (x - cx);
        y = cy + shrink * (y - cy);
        z = cz + shrink * (z - cz);
      }
      positions[3 * (v + k)] = x;
      positions[3 * (v + k) + 1] = y;
      positions[3 * (v + k) + 2] = z;
      cellIds[v + k] = cell;
      for (let j = 0; j < 4; j++) edgeDistance[4 * (v + k) + j] = pattern[4 * k + j];
    }
    index[i++] = v;
    index[i++] = v + 1;
    index[i++] = v + 2;
    if (quad) {
      index[i++] = v;
      index[i++] = v + 2;
      index[i++] = v + 3;
    }
    v += corners;
  }
  return { positions, cellIds, edgeDistance, index, faceCount: drawFace.length };
}

export interface LineBuffers {
  positions: Float32Array;
  cellIds: Uint32Array;
}

/** All element edges of the visible cells (wireframe representation). */
export function buildWireframe(mesh: MeshGeometry, topo: Topology, mask?: Uint8Array): LineBuffers {
  const { points } = mesh;
  let count = 0;
  for (let e = 0; e < topo.edgeCount; e++) if (!mask || mask[topo.edgeCell[e]]) count++;
  const positions = new Float32Array(6 * count);
  const cellIds = new Uint32Array(2 * count);
  let n = 0;
  for (let e = 0; e < topo.edgeCount; e++) {
    const cell = topo.edgeCell[e];
    if (mask && !mask[cell]) continue;
    for (let k = 0; k < 2; k++) {
      const p = 3 * topo.edges[2 * e + k];
      positions.set([points[p], points[p + 1], points[p + 2]], 3 * (2 * n + k));
      cellIds[2 * n + k] = cell;
    }
    n++;
  }
  return { positions, cellIds };
}

/** The 1D cells as line segments (always drawn as lines). */
export function buildLineCells(mesh: MeshGeometry, mask?: Uint8Array): LineBuffers {
  const { points, cellTypes, connectivity, offsets } = mesh;
  let count = 0;
  for (let c = 0; c < cellTypes.length; c++) if (cellTypes[c] === 1 && (!mask || mask[c])) count++;
  const positions = new Float32Array(6 * count);
  const cellIds = new Uint32Array(2 * count);
  let n = 0;
  for (let c = 0; c < cellTypes.length; c++) {
    if (cellTypes[c] !== 1 || (mask && !mask[c])) continue;
    for (let k = 0; k < 2; k++) {
      const p = 3 * connectivity[offsets[c] + k];
      positions.set([points[p], points[p + 1], points[p + 2]], 3 * (2 * n + k));
      cellIds[2 * n + k] = c;
    }
    n++;
  }
  return { positions, cellIds };
}

/** Points: the corners of 0D cells, or (forPoints) the centroid of every visible cell. */
export function buildPointCells(mesh: MeshGeometry, topo: Topology, everyCell: boolean, mask?: Uint8Array): LineBuffers {
  const { cellTypes } = mesh;
  const cells: number[] = [];
  for (let c = 0; c < cellTypes.length; c++) {
    if ((everyCell || cellTypes[c] === 0) && (!mask || mask[c])) cells.push(c);
  }
  const positions = new Float32Array(3 * cells.length);
  const cellIds = new Uint32Array(cells.length);
  cells.forEach((c, n) => {
    positions.set(topo.centroids.subarray(3 * c, 3 * c + 3), 3 * n);
    cellIds[n] = c;
  });
  return { positions, cellIds };
}

export interface ArrowBuffers {
  /** Where each arrow is centered: the centroid of its cell. */
  centers: Float32Array;
  /** The vector of each arrow; the components a field of a 1D or 2D mesh does not have are 0. */
  vectors: Float32Array;
  cellIds: Uint32Array;
}

/** One arrow per visible cell for a field with \a components (1 to 3) values per cell (Vectors representation).
 * A cell whose vector is zero or not finite gets none: it has no direction. */
export function buildArrows(topo: Topology, values: ArrayLike<number>, components: number, mask?: Uint8Array): ArrowBuffers {
  const cells: number[] = [];
  for (let c = 0; c < topo.numCells; c++) {
    if (mask && !mask[c]) continue;
    let sum = 0;
    for (let k = 0; k < components; k++) sum += values[components * c + k] ** 2;
    if (sum > 0 && Number.isFinite(sum)) cells.push(c);
  }
  const centers = new Float32Array(3 * cells.length);
  const vectors = new Float32Array(3 * cells.length);
  cells.forEach((c, n) => {
    centers.set(topo.centroids.subarray(3 * c, 3 * c + 3), 3 * n);
    for (let k = 0; k < components; k++) vectors[3 * n + k] = values[components * c + k];
  });
  return { centers, vectors, cellIds: Uint32Array.from(cells) };
}
