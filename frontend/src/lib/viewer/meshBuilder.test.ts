import { describe, expect, it } from 'vitest';
import { buildArrows, buildLineCells, buildSurface, buildTopology, buildWireframe, type MeshGeometry } from './meshBuilder';
import { distinctColoring, elementDataAt, fieldOptions, fieldValues, legendTicks } from './coloring';
import { representationOptions, vectorFields } from './display';
import { HARD_CONFLICTS } from './colormaps';
import { cellOfElement, decodePayload, elementId, type MeshPayload } from '../api/payload';
import { highlightPython } from '../ui/python';

/** Two unit hexes side by side along x (VTK corner order), sharing the face x = 1. */
function twoHexes(): MeshGeometry {
  const points: number[] = [];
  for (let z = 0; z <= 1; z++) for (let y = 0; y <= 1; y++) for (let x = 0; x <= 2; x++) points.push(x, y, z);
  const id = (x: number, y: number, z: number) => x + 3 * y + 6 * z;
  const hex = (x0: number) => [
    id(x0, 0, 0), id(x0 + 1, 0, 0), id(x0 + 1, 1, 0), id(x0, 1, 0),
    id(x0, 0, 1), id(x0 + 1, 0, 1), id(x0 + 1, 1, 1), id(x0, 1, 1),
  ];
  return {
    points: Float32Array.from(points),
    cellTypes: Uint8Array.from([4, 4]),
    connectivity: Uint32Array.from([...hex(0), ...hex(1)]),
    offsets: Uint32Array.from([0, 8, 16]),
  };
}

/** A unit square split into two triangles (shape 3) plus a quad next to it. */
function hybrid2d(): MeshGeometry {
  return {
    points: Float32Array.from([0, 0, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0, 2, 0, 0, 2, 1, 0]),
    cellTypes: Uint8Array.from([3, 3, 2]),
    connectivity: Uint32Array.from([0, 1, 2, 0, 2, 3, 1, 4, 5, 2]),
    offsets: Uint32Array.from([0, 3, 6, 10]),
  };
}

describe('buildTopology', () => {
  it('finds shared faces and boundary faces of hexes', () => {
    const topo = buildTopology(twoHexes());
    expect(topo.dim).toBe(3);
    expect(topo.faceCount).toBe(11);
    expect(topo.edgeCount).toBe(20);
    expect(Array.from(topo.adjacency)).toEqual([1, 0]);
  });

  it('uses edges for the adjacency of 2D meshes', () => {
    const topo = buildTopology(hybrid2d());
    expect(topo.dim).toBe(2);
    expect(topo.faceCount).toBe(3);
    const neighbors = (c: number) => Array.from(topo.adjacency.subarray(topo.adjacencyStart[c], topo.adjacencyStart[c + 1])).sort();
    expect(neighbors(0)).toEqual([1, 2]);
    expect(neighbors(1)).toEqual([0]);
    expect(neighbors(2)).toEqual([0]);
  });
});

describe('buildSurface', () => {
  const mesh = twoHexes();
  const topo = buildTopology(mesh);

  it('draws only boundary faces', () => {
    const surface = buildSurface(mesh, topo);
    expect(surface.faceCount).toBe(10);
    expect(surface.index.length).toBe(60);
    expect(surface.positions.length).toBe(3 * 40);
  });

  it('opens the shared face when one cell is hidden', () => {
    const surface = buildSurface(mesh, topo, { mask: Uint8Array.from([1, 0]) });
    expect(surface.faceCount).toBe(6);
    expect(new Set(surface.cellIds)).toEqual(new Set([0]));
  });

  it('draws every face of every cell when shrinking', () => {
    const surface = buildSurface(mesh, topo, { shrink: 0.5 });
    expect(surface.faceCount).toBe(12);
    const xs = Array.from(surface.positions.filter((_, i) => i % 3 === 0));
    expect(Math.min(...xs)).toBeCloseTo(0.25);
    expect(Math.max(...xs)).toBeCloseTo(1.75);
  });

  it('builds the wireframe of all unique edges', () => {
    expect(buildWireframe(mesh, topo).positions.length).toBe(20 * 6);
  });
});

/** A unit quad whose first edge bulges to y = -0.25 in the middle: corners, then the middles of its edges. */
function curvedQuad(): MeshGeometry {
  return {
    points: Float32Array.from([0, 0, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0, 0.5, -0.25, 0, 1, 0.5, 0, 0.5, 1, 0, 0, 0.5, 0]),
    cellTypes: Uint8Array.from([2]),
    connectivity: Uint32Array.from([0, 1, 2, 3, 4, 5, 6, 7]),
    offsets: Uint32Array.from([0, 8]),
    curved: true,
  };
}

describe('curved cells', () => {
  it('subdivide faces through the middles of their edges and keep the edge distances', () => {
    const mesh = curvedQuad();
    const topo = buildTopology(mesh);
    expect(Array.from(topo.faceMids!)).toEqual([4, 5, 6, 7]);
    expect(Array.from(topo.centroids)).toEqual([0.5, 0.5, 0]);
    const surface = buildSurface(mesh, topo);
    // One face gets 8 subdivisions per edge: 9 x 9 points, two triangles per square.
    expect(surface.positions.length).toBe(3 * 81);
    expect(surface.index.length).toBe(3 * 2 * 64);
    expect(Array.from(surface.positions.subarray(3 * 4, 3 * 4 + 3))).toEqual([0.5, -0.25, 0]);
    expect(Array.from(surface.edgeDistance.subarray(4 * 4, 4 * 4 + 4))).toEqual([32768, 32768, 0, 65535]);
  });

  it('draw edges and 1D cells along parabolas', () => {
    const mesh = curvedQuad();
    const wireframe = buildWireframe(mesh, buildTopology(mesh));
    expect(wireframe.positions.length).toBe(4 * 8 * 6);
    const middle = wireframe.positions.slice(0, 48).filter((_, i) => i % 3 === 1);
    expect(Math.min(...middle)).toBe(-0.25);
    const line: MeshGeometry = {
      points: Float32Array.from([0, 0, 0, 2, 0, 0, 1, 1, 0]),
      cellTypes: Uint8Array.from([1]),
      connectivity: Uint32Array.from([0, 1, 2]),
      offsets: Uint32Array.from([0, 3]),
      curved: true,
    };
    const lines = buildLineCells(line);
    expect(lines.positions.length).toBe(8 * 6);
    expect(Array.from(lines.positions.subarray(3 * 8, 3 * 8 + 3))).toEqual([1, 1, 0]);
  });
});

describe('buildArrows', () => {
  it('centers an arrow on each visible cell with a direction and pads the vectors of 2D fields', () => {
    const topo = buildTopology(hybrid2d());
    const arrows = buildArrows(topo, [1, 2, 0, 0, NaN, 1], 2);
    expect(Array.from(arrows.cellIds)).toEqual([0]);
    expect(Array.from(arrows.vectors)).toEqual([1, 2, 0]);
    expect(Array.from(arrows.centers)).toEqual(Array.from(topo.centroids.subarray(0, 3)));
    expect(Array.from(buildArrows(topo, [1, 0, 0, 1, 0, 3], 2, Uint8Array.from([0, 1, 1])).cellIds)).toEqual([1, 2]);
  });
});

describe('distinctColoring', () => {
  it('never gives neighbors the same or a conflicting color on a small grid', () => {
    // 6 x 6 grid graph with diagonals (like a quad mesh with vertex neighbors).
    const n = 6;
    const lists: number[][] = Array.from({ length: n * n }, () => []);
    for (let y = 0; y < n; y++)
      for (let x = 0; x < n; x++)
        for (const [dx, dy] of [[1, 0], [0, 1], [1, 1], [1, -1]]) {
          const X = x + dx, Y = y + dy;
          if (X < n && Y >= 0 && Y < n) {
            lists[x + n * y].push(X + n * Y);
            lists[X + n * Y].push(x + n * y);
          }
        }
    const start = new Uint32Array(n * n + 1);
    lists.forEach((l, i) => (start[i + 1] = start[i] + l.length));
    const adjacency = Uint32Array.from(lists.flat());
    const slots = distinctColoring(n * n, start, adjacency);
    const hard = new Set(HARD_CONFLICTS.map(([a, b]) => `${a},${b}`));
    lists.forEach((l, i) =>
      l.forEach((j) => {
        expect(slots[i]).not.toBe(slots[j]);
        expect(hard.has(`${slots[i]},${slots[j]}`)).toBe(false);
      }),
    );
  });
});

describe('decodePayload', () => {
  it('decodes the header and typed arrays', () => {
    const points = new Float32Array([0, 0, 0, 1, 0, 0]);
    const types = new Uint8Array([1]);
    const conn = new Uint32Array([0, 1]);
    const arrays = [
      { name: 'points', dtype: 'f32', components: 3, count: 2, offset: 0, role: 'geometry' },
      { name: 'cell_types', dtype: 'u8', components: 1, count: 1, offset: 24, role: 'geometry' },
      { name: 'connectivity', dtype: 'u32', components: 1, count: 2, offset: 32, role: 'geometry' },
    ];
    let text = JSON.stringify({ kind: 'forest', object: 3, dim: 1, num_cells: 1, num_points: 2, origin: [0, 0, 0], bbox: [0, 0, 0, 1, 0, 0], mpi_size: 1, cells_per_rank: [1], arrays });
    while (text.length % 8) text += ' ';
    const buffer = new ArrayBuffer(16 + text.length + 40);
    const view = new DataView(buffer);
    'T8GM'.split('').forEach((ch, i) => view.setUint8(i, ch.charCodeAt(0)));
    view.setUint32(4, 1, true);
    view.setUint32(8, text.length, true);
    new Uint8Array(buffer, 16, text.length).set(new TextEncoder().encode(text));
    const data = 16 + text.length;
    new Float32Array(buffer, data, 6).set(points);
    new Uint8Array(buffer, data + 24, 1).set(types);
    new Uint32Array(buffer, data + 32, 2).set(conn);
    const mesh = decodePayload(buffer);
    expect(mesh.numCells).toBe(1);
    expect(Array.from(mesh.points)).toEqual(Array.from(points));
    expect(Array.from(mesh.offsets)).toEqual([0, 2]);
    expect(mesh.object).toBe(3);
  });
});

describe('element data', () => {
  it('decodes a vector field and colors by its magnitude or a component', () => {
    const arrays = [
      { name: 'points', dtype: 'f32', components: 3, count: 3, offset: 0, role: 'geometry' },
      { name: 'cell_types', dtype: 'u8', components: 1, count: 2, offset: 40, role: 'geometry' },
      { name: 'connectivity', dtype: 'u32', components: 1, count: 4, offset: 48, role: 'geometry' },
      { name: 'data:v', dtype: 'f64', components: 3, count: 2, offset: 64, role: 'field', kind: 'continuous', label: 'v', element_data: true },
    ];
    let text = JSON.stringify({ kind: 'forest', object: 1, dim: 1, num_cells: 2, num_points: 3, origin: [0, 0, 0], bbox: [0, 0, 0, 2, 0, 0], mpi_size: 1, cells_per_rank: [2], data_revision: 2, arrays });
    while (text.length % 8) text += ' ';
    const buffer = new ArrayBuffer(16 + text.length + 112);
    const view = new DataView(buffer);
    'T8GM'.split('').forEach((ch, i) => view.setUint8(i, ch.charCodeAt(0)));
    view.setUint32(4, 1, true);
    view.setUint32(8, text.length, true);
    new Uint8Array(buffer, 16, text.length).set(new TextEncoder().encode(text));
    const data = 16 + text.length;
    new Float32Array(buffer, data, 9).set([0, 0, 0, 1, 0, 0, 2, 0, 0]);
    new Uint8Array(buffer, data + 40, 2).set([1, 1]);
    new Uint32Array(buffer, data + 48, 4).set([0, 1, 1, 2]);
    new Float64Array(buffer, data + 64, 6).set([3, 4, 0, 0, 0, 2]);
    const mesh = decodePayload(buffer);
    expect(mesh.dataRevision).toBe(2);
    const options = fieldOptions(mesh).filter((o) => o.group === 'Element data');
    expect(options.map((o) => [o.id, o.label])).toEqual([
      ['data:v', 'v magnitude'],
      ['data:v:0', 'v X'],
      ['data:v:1', 'v Y'],
      ['data:v:2', 'v Z'],
    ]);
    expect(Array.from(fieldValues(mesh, 'data:v'))).toEqual([5, 2]);
    expect(Array.from(fieldValues(mesh, 'data:v:1'))).toEqual([4, 0]);
    expect(elementDataAt(mesh, 1)).toEqual([['v', '(0.000, 0.000, 2.000)']]);
    // Arrows need one component per dimension of the mesh.
    expect(vectorFields(mesh)).toEqual([]);
    expect(representationOptions(mesh).find((r) => r.id === 'vectors')).toEqual({ id: 'vectors', label: 'Vectors (needs element data with 1 component)', disabled: true });
    expect(vectorFields({ ...mesh, dim: 3 }).map((f) => f.name)).toEqual(['data:v']);
  });
});

describe('highlightPython', () => {
  it('colors keywords, names, strings, numbers and comments and escapes the rest', () => {
    expect(highlightPython('def f(x):  # a < b\n    """doc"""\n    return len(x) + 1.5')).toBe(
      '<span class="keyword">def</span> <span class="function">f</span>(x):  <span class="comment"># a &lt; b</span>\n' +
        '    <span class="string">"""doc"""</span>\n' +
        '    <span class="keyword">return</span> <span class="builtin">len</span>(x) + <span class="number">1.5</span>',
    );
    expect(highlightPython("s = 'open")).toBe('s = <span class="string">\'open</span>');
  });
});

describe('process view', () => {
  it('maps cells to element ids and back', () => {
    const view = { numCells: 3, elementIds: [32, 33, 7] } as unknown as MeshPayload;
    expect([0, 1, 2].map((c) => elementId(view, c))).toEqual([32, 33, 7]);
    expect([7, 33, 5].map((id) => cellOfElement(view, id))).toEqual([2, 1, -1]);
  });
});

describe('legendTicks', () => {
  it('marks both ends and round values between them', () => {
    expect(legendTicks(0, 1, 6)).toEqual([0, 0.2, 0.4, 0.6, 0.8, 1].map((v) => ({ value: v, at: v })));
    expect(legendTicks(0.13, 0.97, 4).map((t) => t.value)).toEqual([0.13, 0.5, 0.97]);
  });
  it('leaves room for the labels', () => {
    const ticks = legendTicks(-3.7, 41.2, 3);
    expect(ticks.length).toBeLessThanOrEqual(3);
    for (let i = 1; i < ticks.length; i++) expect(ticks[i].at - ticks[i - 1].at).toBeGreaterThanOrEqual(1 / 2);
  });
  it('marks only whole numbers of discrete fields', () => {
    expect(legendTicks(0, 3, 8, { integer: true }).map((t) => t.value)).toEqual([0, 1, 2, 3]);
  });
  it('places values logarithmically', () => {
    expect(legendTicks(1e-3, 10, 6, { log: true })).toEqual([1e-3, 1e-2, 1e-1, 1, 10].map((v, i) => ({ value: v, at: i / 4 })));
  });
  it('marks a single value in the middle', () => {
    expect(legendTicks(2, 2, 5)).toEqual([{ value: 2, at: 0.5 }]);
  });
});
