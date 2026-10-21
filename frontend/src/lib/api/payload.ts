// Decoder for the binary mesh payload ("T8GM", see src/worker/t8gui_extract.hxx). All arrays are views into
// the received buffer; nothing is copied.

export type FieldKind = 'categorical' | 'ordinal' | 'continuous';

export interface MeshField {
  name: string;
  label: string;
  kind: FieldKind;
  range: [number, number];
  /** Values per cell; `values` holds them interleaved, cell by cell. */
  components: number;
  /** Element data the user created (named "data:<name>"), not a property of the mesh. */
  elementData: boolean;
  values: ArrayLike<number>;
}

export interface MeshPayload {
  kind: 'forest' | 'cmesh';
  object: number;
  dim: number;
  numCells: number;
  numPoints: number;
  origin: [number, number, number];
  bbox: [number, number, number, number, number, number];
  mpiSize: number;
  /** Cells of each rank, in cell order; empty if no rank stands out (a replicated cmesh). */
  cellsPerRank: number[];
  points: Float32Array;
  cellTypes: Uint8Array;
  connectivity: Uint32Array;
  /** Start of each cell in the connectivity; offsets[numCells] is the total length. */
  offsets: Uint32Array;
  /** The corners of each cell are followed by the middle of each of its edges (VTK's quadratic cells). */
  curved: boolean;
  fields: MeshField[];
  /** Which version of the object's element data the payload holds. */
  dataRevision: number;
  /** The view of one process (null: the whole object): its elements, then its ghost elements. Then the cell index is
   * not the element id; `elementIds`, `ranks` and `ghost` hold the id, the owner and the ghost flag of each cell. */
  rank: number | null;
  /** Elements of the process (the cells before the ghosts). */
  numLocal: number;
  elementIds: ArrayLike<number> | null;
  ranks: ArrayLike<number> | null;
  ghost: Uint8Array | null;
}

/** The global element id of a cell. */
export function elementId(mesh: MeshPayload, cell: number): number {
  return mesh.elementIds ? mesh.elementIds[cell] : cell;
}

/** The cell of a global element id, or -1 if the mesh does not hold that element. */
export function cellOfElement(mesh: MeshPayload, id: number): number {
  if (!mesh.elementIds) return id < mesh.numCells ? id : -1;
  for (let cell = 0; cell < mesh.numCells; cell++) if (mesh.elementIds[cell] === id) return cell;
  return -1;
}

/** Number of corners of each t8code shape (vertex, line, quad, triangle, hex, tet, prism, pyramid). */
export const SHAPE_CORNERS = [1, 2, 4, 3, 8, 4, 6, 5];

/** Number of nodes of each shape in a curved payload: its corners and the middle of each edge. */
const SHAPE_NODES_CURVED = [1, 3, 8, 6, 20, 10, 15, 13];

interface ArrayDescriptor {
  name: string;
  dtype: 'u8' | 'u16' | 'u32' | 'f32' | 'f64';
  components: number;
  count: number;
  offset: number;
  role: 'geometry' | 'field' | 'cell';
  kind?: FieldKind;
  label?: string;
  range?: [number, number];
  element_data?: boolean;
}

const CONSTRUCTORS = {
  u8: Uint8Array,
  u16: Uint16Array,
  u32: Uint32Array,
  f32: Float32Array,
  f64: Float64Array,
} as const;

export class PayloadError extends Error {}

export function decodePayload(buffer: ArrayBuffer): MeshPayload {
  if (buffer.byteLength < 16) throw new PayloadError('mesh payload too short');
  const head = new DataView(buffer, 0, 16);
  const magic = String.fromCharCode(head.getUint8(0), head.getUint8(1), head.getUint8(2), head.getUint8(3));
  if (magic !== 'T8GM') throw new PayloadError('not a t8gui mesh payload');
  const version = head.getUint32(4, true);
  if (version !== 1) throw new PayloadError(`unsupported mesh payload version ${version}`);
  const headerSize = head.getUint32(8, true);
  const header = JSON.parse(new TextDecoder().decode(new Uint8Array(buffer, 16, headerSize)));
  const dataStart = 16 + headerSize;

  const arrays = new Map<string, { descriptor: ArrayDescriptor; values: ArrayLike<number> }>();
  for (const descriptor of header.arrays as ArrayDescriptor[]) {
    const Ctor = CONSTRUCTORS[descriptor.dtype];
    if (!Ctor) throw new PayloadError(`unknown dtype ${descriptor.dtype}`);
    const length = descriptor.count * descriptor.components;
    const values = new Ctor(buffer, dataStart + descriptor.offset, length);
    arrays.set(descriptor.name, { descriptor, values });
  }
  const geometry = (name: string) => {
    const entry = arrays.get(name);
    if (!entry) throw new PayloadError(`mesh payload lacks ${name}`);
    return entry.values;
  };

  const cellTypes = geometry('cell_types') as Uint8Array;
  const curved = !!header.curved;
  const nodes = curved ? SHAPE_NODES_CURVED : SHAPE_CORNERS;
  const offsets = new Uint32Array(cellTypes.length + 1);
  for (let i = 0; i < cellTypes.length; i++) offsets[i + 1] = offsets[i] + nodes[cellTypes[i]];

  const fields: MeshField[] = [];
  for (const { descriptor, values } of arrays.values()) {
    if (descriptor.role !== 'field') continue;
    fields.push({
      name: descriptor.name,
      label: descriptor.label ?? descriptor.name,
      kind: descriptor.kind ?? 'continuous',
      range: descriptor.range ?? [0, 0],
      components: descriptor.components,
      elementData: !!descriptor.element_data,
      values,
    });
  }

  return {
    kind: header.kind,
    object: header.object,
    dim: header.dim,
    numCells: header.num_cells,
    numPoints: header.num_points,
    origin: header.origin,
    bbox: header.bbox,
    mpiSize: header.mpi_size,
    cellsPerRank: header.cells_per_rank,
    points: geometry('points') as Float32Array,
    cellTypes,
    connectivity: geometry('connectivity') as Uint32Array,
    offsets,
    curved,
    fields,
    dataRevision: header.data_revision ?? 0,
    rank: header.rank ?? null,
    numLocal: header.num_local ?? cellTypes.length,
    elementIds: arrays.get('element_id')?.values ?? null,
    ranks: arrays.get('mpi_rank')?.values ?? null,
    ghost: (arrays.get('ghost')?.values as Uint8Array | undefined) ?? null,
  };
}
