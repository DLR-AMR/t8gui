// Faces and edges of the t8code shapes in VTK corner order (the order of the mesh payload).
// Shapes: 0 vertex, 1 line, 2 quad, 3 triangle, 4 hex, 5 tet, 6 prism, 7 pyramid.

export const SHAPE_DIM = [0, 1, 2, 2, 3, 3, 3, 3];

export const SHAPE_FACES: number[][][] = [
  [],
  [],
  [[0, 1, 2, 3]],
  [[0, 1, 2]],
  [
    [0, 4, 7, 3],
    [1, 2, 6, 5],
    [0, 1, 5, 4],
    [3, 7, 6, 2],
    [0, 3, 2, 1],
    [4, 5, 6, 7],
  ],
  [
    [0, 1, 3],
    [1, 2, 3],
    [2, 0, 3],
    [0, 2, 1],
  ],
  [
    [0, 1, 2],
    [3, 5, 4],
    [0, 3, 4, 1],
    [1, 4, 5, 2],
    [2, 5, 3, 0],
  ],
  [
    [0, 3, 2, 1],
    [0, 1, 4],
    [1, 2, 4],
    [2, 3, 4],
    [3, 0, 4],
  ],
];

export const SHAPE_EDGES: number[][][] = [
  [],
  [[0, 1]],
  [
    [0, 1],
    [1, 2],
    [2, 3],
    [3, 0],
  ],
  [
    [0, 1],
    [1, 2],
    [2, 0],
  ],
  [
    [0, 1],
    [1, 2],
    [2, 3],
    [3, 0],
    [4, 5],
    [5, 6],
    [6, 7],
    [7, 4],
    [0, 4],
    [1, 5],
    [2, 6],
    [3, 7],
  ],
  [
    [0, 1],
    [1, 2],
    [2, 0],
    [0, 3],
    [1, 3],
    [2, 3],
  ],
  [
    [0, 1],
    [1, 2],
    [2, 0],
    [3, 4],
    [4, 5],
    [5, 3],
    [0, 3],
    [1, 4],
    [2, 5],
  ],
  [
    [0, 1],
    [1, 2],
    [2, 3],
    [3, 0],
    [0, 4],
    [1, 4],
    [2, 4],
    [3, 4],
  ],
];

/** For each face of each shape: the index in SHAPE_EDGES of the edge from face corner k to face corner k + 1. In a
 * curved mesh, the middle of edge e of a cell follows its corners at position e. */
export const FACE_EDGES: number[][][] = SHAPE_FACES.map((faces, shape) =>
  faces.map((face) =>
    face.map((a, k) => {
      const b = face[(k + 1) % face.length];
      return SHAPE_EDGES[shape].findIndex(([p, q]) => (p === a && q === b) || (p === b && q === a));
    }),
  ),
);
