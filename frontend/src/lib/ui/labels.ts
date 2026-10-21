// Worker commands as the user reads them.

/** What a command makes, as the Source tab of its object names it. */
export const COMMAND_LABELS: Record<string, string> = {
  'cmesh.example': 'Example mesh',
  'cmesh.msh': 'Gmsh file',
  'cmesh.openfoam': 'OpenFOAM case',
  'cmesh.p4est': 'p4est connectivity',
  'cmesh.vtk': 'VTK file',
  'cmesh.partition': 'Partition',
  'forest.uniform': 'Uniform refinement',
  'forest.adapt': 'Adaptation',
  'forest.partition': 'Partition',
  'forest.balance': '2:1 balance',
  'forest.remove_hanging_nodes': 'Hanging node removal',
  'forest.discard_subelements': 'Subelements discarded',
};

const BUSY_LABELS: Record<string, string> = {
  'cmesh.example': 'Creating the example mesh',
  'cmesh.msh': 'Reading the Gmsh file',
  'cmesh.openfoam': 'Reading the OpenFOAM case',
  'cmesh.p4est': 'Creating the p4est connectivity',
  'cmesh.vtk': 'Reading the VTK file',
  'cmesh.partition': 'Partitioning the cmesh',
  'forest.uniform': 'Refining uniformly',
  'forest.adapt': 'Adapting',
  'forest.partition': 'Partitioning the forest',
  'forest.balance': 'Balancing',
  'forest.remove_hanging_nodes': 'Removing hanging nodes',
  'forest.discard_subelements': 'Discarding subelements',
  'forest.add_data': 'Computing the element data',
  'forest.remove_data': 'Removing the element data',
  'object.mesh': 'Loading the mesh',
  'object.element': 'Reading the element',
  'object.export_vtk': 'Writing VTK files',
  'object.delete': 'Deleting',
};

/** What the worker is doing while it runs \a cmd. */
export function busyLabel(cmd: string): string {
  return BUSY_LABELS[cmd] ?? cmd;
}
