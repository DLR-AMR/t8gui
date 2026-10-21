// Web Worker: decodes mesh payloads, builds the topology once per mesh and the render buffers on demand, so
// the UI never blocks on large meshes.

import { decodePayload } from '../api/payload';
import { buildArrows, buildLineCells, buildPointCells, buildSurface, buildTopology, buildWireframe, type ArrowBuffers, type Topology } from './meshBuilder';
import type { MeshPayload } from '../api/payload';
import { vectorFields } from './display';

export type WorkerRequest =
  | { type: 'load'; request: number; key: number; buffer: ArrayBuffer }
  | { type: 'build'; request: number; key: number; mask?: Uint8Array; shrink: number; wireframe: boolean; points: boolean; vectors?: string }
  | { type: 'dispose'; key: number };

export interface BuildResult {
  surface: { positions: Float32Array; cellIds: Uint32Array; edgeDistance: Uint16Array; index: Uint32Array };
  wireframe: { positions: Float32Array; cellIds: Uint32Array } | null;
  lines: { positions: Float32Array; cellIds: Uint32Array };
  points: { positions: Float32Array; cellIds: Uint32Array };
  /** The arrows of the field named in the request's `vectors`. */
  arrows: ArrowBuffers | null;
}

export interface LoadResult {
  adjacencyStart: Uint32Array;
  adjacency: Uint32Array;
  centroids: Float32Array;
  dim: number;
}

const meshes = new Map<number, { mesh: MeshPayload; topo: Topology }>();

self.onmessage = (event: MessageEvent<WorkerRequest>) => {
  const message = event.data;
  try {
    if (message.type === 'dispose') {
      meshes.delete(message.key);
      return;
    }
    if (message.type === 'load') {
      const mesh = decodePayload(message.buffer);
      const topo = buildTopology(mesh);
      meshes.set(message.key, { mesh, topo });
      const result: LoadResult = {
        adjacencyStart: topo.adjacencyStart.slice(),
        adjacency: topo.adjacency.slice(),
        centroids: topo.centroids.slice(),
        dim: topo.dim,
      };
      postMessage({ request: message.request, result }, {
        transfer: [result.adjacencyStart.buffer, result.adjacency.buffer, result.centroids.buffer],
      });
      return;
    }
    const entry = meshes.get(message.key);
    if (!entry) throw new Error('unknown mesh');
    const { mesh, topo } = entry;
    const surface = buildSurface(mesh, topo, { mask: message.mask, shrink: message.shrink });
    const wireframe = message.wireframe ? buildWireframe(mesh, topo, message.mask) : null;
    const lines = buildLineCells(mesh, message.mask);
    const points = buildPointCells(mesh, topo, message.points, message.mask);
    const vector = vectorFields(mesh).find((f) => f.name === message.vectors);
    const arrows = vector ? buildArrows(topo, vector.values, vector.components, message.mask) : null;
    const result: BuildResult = { surface, wireframe, lines, points, arrows };
    const transfer: ArrayBuffer[] = [
      surface.positions.buffer,
      surface.cellIds.buffer,
      surface.edgeDistance.buffer,
      surface.index.buffer,
      lines.positions.buffer,
      lines.cellIds.buffer,
      points.positions.buffer,
      points.cellIds.buffer,
    ] as ArrayBuffer[];
    if (wireframe) transfer.push(wireframe.positions.buffer as ArrayBuffer, wireframe.cellIds.buffer as ArrayBuffer);
    if (arrows) transfer.push(arrows.centers.buffer as ArrayBuffer, arrows.vectors.buffer as ArrayBuffer, arrows.cellIds.buffer as ArrayBuffer);
    postMessage({ request: message.request, result }, { transfer });
  } catch (error) {
    if ('request' in message) postMessage({ request: message.request, error: String(error) });
  }
};
