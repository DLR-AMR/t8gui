// Types of the t8gui server API (see src/server/t8gui_http.cxx and src/worker/t8gui_commands.hxx).

export type Eclass = 'vertex' | 'line' | 'quad' | 'triangle' | 'hex' | 'tet' | 'prism' | 'pyramid';
export const ECLASS_NAMES: Eclass[] = ['vertex', 'line', 'quad', 'triangle', 'hex', 'tet', 'prism', 'pyramid'];

/** A library t8gui is built with; `url` is empty if there is no single home page. */
export interface Library {
  name: string;
  version: string;
  url: string;
}

export interface ServerInfo {
  version: string;
  hostname: string;
  cores: number;
  /** "none": the worker runs directly, on one process. */
  launcher: string;
  mpi: string;
  /** Starting points of the file browser (see t8gui_files::locations). */
  locations: { path: string; label: string; kind: 'start' | 'home' | 'root' | 'uploads' }[];
  max_upload_mb: number;
  max_elements: number;
  libraries: Library[];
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
  /** That directory packed into one .tar.gz file, to attach to an issue; missing if packing failed. */
  crash_archive?: string;
  /** What all ranks of the last worker printed before it crashed, unchanged: since the command that crashed started,
   * or since the worker started if it was idle. */
  crash_output?: string;
  t8code_version?: string;
  t8code_debug?: boolean;
  libraries?: Library[];
  capabilities?: Capabilities;
  hostname?: string;
  pids?: number[];
  max_elements?: number;
}

/** What the worker can do. */
export interface Capabilities {
  vtk: boolean;
  occ: boolean;
  subelements: boolean;
  /** The interpreter for element data from Python functions, or why there is none. */
  python?: { path?: string; version?: string; error?: string };
}

export interface CmeshInfo {
  dim: number;
  num_trees: number;
  num_elements: number;
  partitioned: boolean;
  tree_classes: number[];
  /** Trees owned by each rank; empty for a replicated cmesh, where every rank holds every tree. */
  trees_per_rank: number[];
  max_level: number;
  /** A tree has a geometry that is not linear, so its elements can be drawn curved. */
  curved_geometry: boolean;
  /** New tree ID of every original tree, if the cmesh was committed with tree reordering. */
  tree_reindex_map?: number[];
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
  element_data: ElementDataInfo[];
  /** Counts the changes of the element data (to reload the mesh). */
  data_revision: number;
}

/** A field of element data of a forest. */
export interface ElementDataInfo {
  name: string;
  components: number;
  /** [min, max] of each component, null if it has no finite values. */
  range: ([number, number] | null)[];
  /** How it was created (the arguments of forest.add_data). */
  generator: { kind: string; params: Record<string, unknown> };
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
  type: 'int' | 'real' | 'bool' | 'eclass' | 'text';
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

/** A kind of element data (see t8gui_element_data_catalog in the worker). Text parameters hold code. */
export interface ElementDataKind {
  id: string;
  label: string;
  description: string;
  params: ExampleParam[];
  /** One component per dimension of the forest (drawn as arrows); else one, or as many as chosen for Python. */
  vector: boolean;
  /** The lowest dimension of a forest the kind is defined for. */
  min_dim: number;
  /** Python only: code to start from. */
  examples?: PythonExample[];
}

/** Code for the setup and the element callback of a Python field. */
export interface PythonExample {
  label: string;
  components: number;
  setup: string;
  element: string;
}

/** A setting that t8code applies to a cmesh before committing it (see t8gui_cmesh_option_catalog in the worker). */
export interface CmeshOption {
  name: string;
  label: string;
  description: string;
  type: 'bool';
  /** t8code's default. */
  default: boolean;
  /** False if this t8code ignores the option; then \a note says why. */
  effective: boolean;
  note?: string;
}

export interface Sources {
  examples: ExampleSpec[];
  p4est: { name: string; dim: number; description: string }[];
  /** Options of the examples, Gmsh files and p4est connectivities (t8code's other readers set up the cmesh themselves). */
  cmesh_options: CmeshOption[];
  element_data: ElementDataKind[];
  schemes: string[];
  log_levels: string[];
  capabilities: Capabilities;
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
  format: 'msh' | 'vtk' | 'openfoam' | 'unknown';
  suggested_dim?: number;
  brep?: boolean;
  /** Facts about a Gmsh file; version and binary are missing without a $MeshFormat header. */
  msh?: {
    version?: string;
    binary?: boolean;
    elements_per_dim?: number[];
    max_dim?: number;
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
  /** The corners in t8code's order. */
  corners: [number, number, number][];
  /** For each face the numbers of its corners (in `corners`); missing for subelements, whose faces are not those of
   * their shape. */
  face_corners?: number[][];
  /** The local coordinate system: the origin and the end of each axis (as many as the dimension of the shape). */
  frame: [number, number, number][];
  centroid: [number, number, number];
  volume: number;
  linear_id?: string;
  child_id?: number;
  description?: string;
  faces: ElementFace[] | null;
}
