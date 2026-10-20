// Types of the t8gui server API (see src/server/t8gui_http.cxx and src/worker/t8gui_commands.hxx).

export type Eclass = 'vertex' | 'line' | 'quad' | 'triangle' | 'hex' | 'tet' | 'prism' | 'pyramid';
export const ECLASS_NAMES: Eclass[] = ['vertex', 'line', 'quad', 'triangle', 'hex', 'tet', 'prism', 'pyramid'];

export interface ServerInfo {
  version: string;
  hostname: string;
  cores: number;
  max_np: number;
  launcher: string;
  mpi: string;
  gmsh: string;
  /** Starting points of the file browser (see t8gui_files::locations). */
  locations: { path: string; label: string; kind: 'start' | 'home' | 'root' | 'uploads' }[];
  max_upload_mb: number;
  max_elements: number;
}

export type SessionState = 'stopped' | 'starting' | 'running' | 'crashed';

export interface SessionStatus {
  state: SessionState;
  message: string;
  np: number;
  busy: boolean;
  busy_command: string;
  busy_since: number;
  journal_length: number;
  started_at: number;
  /** Directory of the crash report about the last worker (report.md, replay.json and input files). */
  crash_report?: string;
  t8code_version?: string;
  t8code_debug?: boolean;
  capabilities?: { vtk: boolean; occ: boolean; subelements: boolean };
  hostname?: string;
  pids?: number[];
  max_elements?: number;
}

export interface CmeshInfo {
  dim: number;
  num_trees: number;
  num_elements: number;
  partitioned: boolean;
  tree_classes: number[];
  trees_per_rank: number[];
  max_level: number;
}

export interface ForestInfo {
  dim: number;
  num_trees: number;
  num_elements: number;
  elements_per_rank: number[];
  levels: number[];
  min_level: number;
  max_level: number;
  shapes: number[];
  tree_classes: number[];
  scheme: string;
  ghosts: boolean;
  balanced: boolean;
  subelements: boolean;
  /** Subelement scheme only: t8code can resolve the hanging nodes of these element classes. */
  resolves_hanging_nodes?: boolean;
  conforming: boolean | null;
}

export interface PipelineObject {
  id: number;
  kind: 'cmesh' | 'forest';
  name: string;
  parent: number;
  source: { cmd: string; args: Record<string, unknown> };
  info: CmeshInfo & Partial<ForestInfo>;
}

export interface Status {
  server: ServerInfo;
  session: SessionStatus;
  objects: PipelineObject[];
}

export interface ExampleParam {
  name: string;
  label: string;
  type: 'int' | 'real' | 'bool' | 'eclass';
  default: number | boolean | string;
  min?: number;
  max?: number;
  choices?: string[];
}

export interface ExampleSpec {
  id: string;
  label: string;
  group: string;
  description: string;
  params: ExampleParam[];
}

export interface Sources {
  examples: ExampleSpec[];
  p4est: { name: string; dim: number; description: string }[];
  schemes: string[];
  log_levels: string[];
  capabilities: { vtk: boolean; occ: boolean; subelements: boolean };
  gmsh: boolean;
}

export interface LogLine {
  seq: number;
  time: number;
  source: string;
  text: string;
}

export interface DirEntry {
  name: string;
  path: string;
  type: 'dir' | 'file';
  size?: number;
}

export interface Listing {
  path: string;
  parent: string | null;
  entries: DirEntry[];
}

export interface Sniff {
  path: string;
  size: number;
  format: 'msh' | 'geometry' | 'vtk' | 'openfoam' | 'unknown';
  readable: boolean;
  gmsh: boolean;
  needs_conversion?: boolean;
  needs_meshing?: boolean;
  reason?: string;
  suggested_dim?: number;
  first_order?: boolean;
  brep?: boolean;
  msh?: {
    version: string;
    binary: boolean;
    elements_per_dim?: number[];
    max_dim?: number;
    types?: Record<string, number>;
    unsupported_types?: number[];
    higher_order?: boolean;
    /** Nodes carry parametric coordinates (Mesh.SaveParametric = 1), which t8code's CAD geometry needs. */
    parametric?: boolean;
  };
  /** Facts about the OpenFOAM case of a .foam file; t8code reads its mesh from constant/polyMesh. */
  openfoam?: {
    /** The case directory, which holds the .foam file. */
    case: string;
    /** No polyMesh file is missing (compressed ones count as present). */
    complete: boolean;
    /** polyMesh files that do not exist. */
    missing: string[];
    /** polyMesh files that exist only gzip-compressed (.gz). */
    compressed: string[];
    /** polyMesh files in OpenFOAM's binary format. */
    binary: string[];
    /** From the note in the header of the owner file, if it has one. */
    num_cells?: number;
  };
}

export interface ElementFace {
  face: number;
  neighbors: { id: number; dual_face: number; ghost?: boolean; orientation?: number }[];
}

export interface ElementDetails {
  id: number;
  rank: number;
  tree: number;
  tree_index?: number;
  level: number;
  shape: Eclass;
  tree_class: Eclass;
  corners: [number, number, number][];
  centroid: [number, number, number];
  volume: number;
  linear_id?: string;
  child_id?: number;
  description?: string;
  faces: ElementFace[] | null;
}
