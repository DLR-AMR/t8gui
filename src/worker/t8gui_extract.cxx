/*
  This file is part of t8gui, a web-based GUI for t8code.

  t8gui is free software; you can redistribute it and/or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation; either version 2 of the License, or
  (at your option) any later version.

  t8gui is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
  GNU General Public License for more details.

  You should have received a copy of the GNU General Public License
  along with t8gui; if not, write to the Free Software Foundation, Inc.,
  51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA.
*/

#include "t8gui_extract.hxx"
#include "t8gui_element_data.hxx"
#include "t8gui_info.hxx"
#include "t8gui_mpi_utils.hxx"

#include <t8_eclass/t8_eclass.h>
#include <t8_element/t8_element.h>
#include <t8_forest/t8_forest_geometrical.h>
#include <t8_forest/t8_forest_ghost/t8_forest_ghost.h>
#include <t8_geometry/t8_geometry.h>
#include <t8_schemes/t8_default/t8_default.hxx>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <limits>
#include <string>

namespace
{

constexpr uint32_t payload_version = 1;

/** Open addressing hash set of points; returns a stable index per distinct (x, y, z) bit pattern. */
class point_dedup {
 public:
  explicit point_dedup (size_t expected)
  {
    size_t capacity = 64;
    while (capacity < 2 * expected) {
      capacity *= 2;
    }
    table.assign (capacity, empty);
    mask = capacity - 1;
    points.reserve (3 * expected);
  }

  uint32_t
  insert (float x, float y, float z)
  {
    if (2 * (count () + 1) > table.size ()) {
      grow ();
    }
    uint32_t bits[3];
    std::memcpy (&bits[0], &x, 4);
    std::memcpy (&bits[1], &y, 4);
    std::memcpy (&bits[2], &z, 4);
    size_t slot = hash (bits) & mask;
    while (table[slot] != empty) {
      if (std::memcmp (&points[3 * static_cast<size_t> (table[slot])], bits, 12) == 0) {
        return table[slot];
      }
      slot = (slot + 1) & mask;
    }
    const uint32_t index = static_cast<uint32_t> (count ());
    table[slot] = index;
    points.push_back (x);
    points.push_back (y);
    points.push_back (z);
    return index;
  }

  size_t
  count () const
  {
    return points.size () / 3;
  }

  std::vector<float> points;

 private:
  static constexpr uint32_t empty = std::numeric_limits<uint32_t>::max ();

  static uint64_t
  hash (const uint32_t bits[3])
  {
    uint64_t h = (static_cast<uint64_t> (bits[0]) << 32) ^ bits[1];
    h ^= static_cast<uint64_t> (bits[2]) * 0x9e3779b97f4a7c15ull;
    h ^= h >> 31;
    h *= 0xbf58476d1ce4e5b9ull;
    h ^= h >> 29;
    return h;
  }

  void
  grow ()
  {
    std::vector<uint32_t> old;
    old.swap (table);
    table.assign (2 * old.size (), empty);
    mask = table.size () - 1;
    for (const uint32_t index : old) {
      if (index == empty) {
        continue;
      }
      uint32_t bits[3];
      std::memcpy (bits, &points[3 * static_cast<size_t> (index)], 12);
      size_t slot = hash (bits) & mask;
      while (table[slot] != empty) {
        slot = (slot + 1) & mask;
      }
      table[slot] = index;
    }
  }

  std::vector<uint32_t> table;
  size_t mask = 0;
};

/** Snaps coordinates to a grid fine enough to be invisible but coarse enough to merge the same vertex computed
 * in different trees (or on different ranks), which may differ in the last bits. */
struct quantizer
{
  double origin[3] = { 0, 0, 0 };
  double step = 1;

  float
  coord (double x, int c) const
  {
    /* Round half away from zero like std::llround, but inline: the libm call dominated this function. */
    const double scaled = (x - origin[c]) / step;
    const long long key = static_cast<long long> (scaled + (scaled < 0 ? -0.5 : 0.5));
    return static_cast<float> (static_cast<double> (key) * step);
  }
};

/** Choose the grid from the extent of the cmesh (tree corners evaluated through the geometry). Collective. */
quantizer
make_quantizer (t8gui_worker &worker, t8_cmesh_t cmesh)
{
  double lo[3], hi[3];
  for (int c = 0; c < 3; ++c) {
    lo[c] = std::numeric_limits<double>::infinity ();
    hi[c] = -std::numeric_limits<double>::infinity ();
  }
  const t8_locidx_t num_local_trees = t8_cmesh_get_num_local_trees (cmesh);
  const t8_gloidx_t first_tree = t8_cmesh_get_first_treeid (cmesh);
  for (t8_locidx_t ltree = 0; ltree < num_local_trees; ++ltree) {
    const t8_eclass_t eclass = t8_cmesh_get_tree_class (cmesh, ltree);
    const int dim = t8_eclass_to_dimension[eclass];
    const int num_corners = t8_eclass_num_vertices[eclass];
    double ref[T8_ECLASS_MAX_CORNERS * 3] = {};
    double out[T8_ECLASS_MAX_CORNERS * 3];
    for (int k = 0; k < num_corners; ++k) {
      for (int d = 0; d < dim; ++d) {
        ref[k * dim + d] = t8_element_corner_ref_coords[eclass][k][d];
      }
    }
    t8_geometry_evaluate (cmesh, first_tree + ltree, ref, num_corners, out);
    for (int k = 0; k < num_corners; ++k) {
      for (int c = 0; c < 3; ++c) {
        lo[c] = std::min (lo[c], out[3 * k + c]);
        hi[c] = std::max (hi[c], out[3 * k + c]);
      }
    }
  }
  double glo[3], ghi[3];
  int mpiret = sc_MPI_Allreduce (lo, glo, 3, sc_MPI_DOUBLE, sc_MPI_MIN, worker.ctrl);
  SC_CHECK_MPI (mpiret);
  mpiret = sc_MPI_Allreduce (hi, ghi, 3, sc_MPI_DOUBLE, sc_MPI_MAX, worker.ctrl);
  SC_CHECK_MPI (mpiret);

  quantizer q;
  double diag2 = 0, magnitude = 0;
  for (int c = 0; c < 3; ++c) {
    if (!(glo[c] <= ghi[c])) {
      glo[c] = 0;
      ghi[c] = 1;
    }
    diag2 += (ghi[c] - glo[c]) * (ghi[c] - glo[c]);
    magnitude = std::max ({ magnitude, std::fabs (glo[c]), std::fabs (ghi[c]) });
  }
  double diag = std::sqrt (diag2);
  if (!(diag > 0)) {
    diag = std::max (1.0, magnitude);
  }
  q.step = std::ldexp (diag, -40);
  for (int c = 0; c < 3; ++c) {
    q.origin[c] = static_cast<double> (std::llround (0.5 * (glo[c] + ghi[c]) / q.step)) * q.step;
  }
  return q;
}

/** The cells of one rank. */
struct local_mesh
{
  explicit local_mesh (size_t expected_points): points (expected_points)
  {
    for (int c = 0; c < 3; ++c) {
      lo[c] = std::numeric_limits<double>::infinity ();
      hi[c] = -std::numeric_limits<double>::infinity ();
    }
  }

  point_dedup points;
  std::vector<uint32_t> connectivity;
  std::vector<uint8_t> shapes;
  std::vector<uint32_t> tree_ids;
  std::vector<uint8_t> levels;
  std::vector<float> volumes;
  double lo[3], hi[3];
};

/** The edges of each shape (by t8code shape) as pairs of VTK corners, in the order of VTK's quadratic cells, whose
 * nodes are the corners followed by the middle of each edge. */
const std::vector<std::array<int, 2>> quadratic_edges[T8_ECLASS_COUNT] = {
  {},
  { { 0, 1 } },
  { { 0, 1 }, { 1, 2 }, { 2, 3 }, { 3, 0 } },
  { { 0, 1 }, { 1, 2 }, { 2, 0 } },
  { { 0, 1 },
    { 1, 2 },
    { 2, 3 },
    { 3, 0 },
    { 4, 5 },
    { 5, 6 },
    { 6, 7 },
    { 7, 4 },
    { 0, 4 },
    { 1, 5 },
    { 2, 6 },
    { 3, 7 } },
  { { 0, 1 }, { 1, 2 }, { 2, 0 }, { 0, 3 }, { 1, 3 }, { 2, 3 } },
  { { 0, 1 }, { 1, 2 }, { 2, 0 }, { 3, 4 }, { 4, 5 }, { 5, 3 }, { 0, 3 }, { 1, 4 }, { 2, 5 } },
  { { 0, 1 }, { 1, 2 }, { 2, 3 }, { 3, 0 }, { 0, 4 }, { 1, 4 }, { 2, 4 }, { 3, 4 } },
};

/** Most nodes of a cell: the corners and edge middles of a hexahedron. */
constexpr int max_nodes = 20;

/** How the cells of a forest are extracted. */
struct cell_options
{
  bool per_corner;  /**< Map one point at a time (see element_nodes_vtk). */
  bool with_levels; /**< Record the refinement level of each cell. */
  bool curved;      /**< Add the middle of each edge after the corners: the nodes of VTK's quadratic cells. */
};

/** The nodes of a leaf element, mapped through the geometry, in VTK order: its corners, and with \a curved the middle
 * of each edge (as t8code writes curved VTK files). Returns the number of nodes. */
int
element_nodes_vtk (t8_forest_t forest, t8_locidx_t ltree, const t8_element_t *element, t8_element_shape_t shape,
                   const cell_options &options, double (*vtk)[3])
{
  const int num_corners = t8_eclass_num_vertices[shape];
  double ref[max_nodes][3];
  for (int k = 0; k < num_corners; ++k) {
    std::memcpy (ref[t8_eclass_t8_to_vtk_corner_number[shape][k]], t8_element_corner_ref_coords[shape][k],
                 sizeof (double) * 3);
  }
  int num_nodes = num_corners;
  if (options.curved) {
    for (const std::array<int, 2> &edge : quadratic_edges[shape]) {
      for (int c = 0; c < 3; ++c) {
        ref[num_nodes][c] = 0.5 * (ref[edge[0]][c] + ref[edge[1]][c]);
      }
      ++num_nodes;
    }
  }
  if (options.per_corner) {
    /* The subelement scheme reads reference coordinates with a different stride, one point at a time is correct
     * for every scheme. */
    for (int k = 0; k < num_nodes; ++k) {
      t8_forest_element_from_ref_coords (forest, ltree, element, ref[k], 1, vtk[k]);
    }
  }
  else {
    t8_forest_element_from_ref_coords (forest, ltree, element, &ref[0][0], num_nodes, &vtk[0][0]);
  }
  return num_nodes;
}

/** Append one leaf to \a mesh. \a ltree is a local tree, or a ghost tree counted after the local trees. */
void
add_cell (t8_forest_t forest, t8_locidx_t ltree, t8_eclass_t tree_class, uint32_t gtree, const t8_element_t *element,
          const cell_options &options, const quantizer &q, local_mesh &mesh)
{
  const t8_scheme *scheme = t8_forest_get_scheme (forest);
  const t8_element_shape_t shape = scheme->element_get_shape (tree_class, element);
  double nodes[max_nodes][3];
  const int num_nodes = element_nodes_vtk (forest, ltree, element, shape, options, nodes);
  for (int k = 0; k < num_nodes; ++k) {
    for (int c = 0; c < 3; ++c) {
      mesh.lo[c] = std::min (mesh.lo[c], nodes[k][c]);
      mesh.hi[c] = std::max (mesh.hi[c], nodes[k][c]);
    }
    mesh.connectivity.push_back (
      mesh.points.insert (q.coord (nodes[k][0], 0), q.coord (nodes[k][1], 1), q.coord (nodes[k][2], 2)));
  }
  mesh.shapes.push_back (static_cast<uint8_t> (shape));
  mesh.tree_ids.push_back (gtree);
  /* The corners come first. */
  mesh.volumes.push_back (static_cast<float> (t8gui_cell_volume (shape, nodes)));
  if (options.with_levels) {
    mesh.levels.push_back (static_cast<uint8_t> (scheme->element_get_level (tree_class, element)));
  }
}

void
extract_local (t8_forest_t forest, const cell_options &options, const quantizer &q, local_mesh &mesh)
{
  const t8_locidx_t num_trees = t8_forest_get_num_local_trees (forest);
  const size_t num_elements = static_cast<size_t> (t8_forest_get_local_num_leaf_elements (forest));
  mesh.shapes.reserve (num_elements);
  mesh.tree_ids.reserve (num_elements);
  mesh.volumes.reserve (num_elements);
  if (options.with_levels) {
    mesh.levels.reserve (num_elements);
  }
  for (t8_locidx_t itree = 0; itree < num_trees; ++itree) {
    const t8_eclass_t tree_class = t8_forest_get_tree_class (forest, itree);
    const uint32_t gtree = static_cast<uint32_t> (t8_forest_global_tree_id (forest, itree));
    const t8_locidx_t tree_elements = t8_forest_get_tree_num_leaf_elements (forest, itree);
    for (t8_locidx_t ielem = 0; ielem < tree_elements; ++ielem) {
      add_cell (forest, itree, tree_class, gtree, t8_forest_get_leaf_element_in_tree (forest, itree, ielem), options, q,
                mesh);
    }
  }
}

/** Append the ghost leaves of this process to \a mesh. \return the ghost index (t8code's order of the ghosts, as in
 * t8_forest_ghost_exchange_data) of each appended cell. */
std::vector<size_t>
extract_ghosts (t8_forest_t forest, const cell_options &options, const quantizer &q, local_mesh &mesh)
{
  const t8_locidx_t num_local_trees = t8_forest_get_num_local_trees (forest);
  const t8_locidx_t num_ghost_trees = t8_forest_ghost_num_trees (forest);
  std::vector<size_t> indices;
  for (t8_locidx_t itree = 0; itree < num_ghost_trees; ++itree) {
    const t8_eclass_t tree_class = t8_forest_ghost_get_tree_class (forest, itree);
    const uint32_t gtree = static_cast<uint32_t> (t8_forest_ghost_get_global_treeid (forest, itree));
    const t8_locidx_t offset = t8_forest_ghost_get_tree_element_offset (forest, itree);
    const t8_locidx_t tree_elements = t8_forest_ghost_tree_num_leaf_elements (forest, itree);
    for (t8_locidx_t ielem = 0; ielem < tree_elements; ++ielem) {
      add_cell (forest, num_local_trees + itree, tree_class, gtree,
                t8_forest_ghost_get_leaf_element (forest, itree, ielem), options, q, mesh);
      indices.push_back (static_cast<size_t> (offset + ielem));
    }
  }
  return indices;
}

/** Assembles the binary payload: header JSON plus 8 byte aligned arrays. */
class payload_builder {
 public:
  template <class T>
  void
  add (const char *name, const char *dtype, int components, const std::vector<T> &values, t8gui_json extra)
  {
    while (data.size () % 8 != 0) {
      data.push_back (0);
    }
    const size_t offset = data.size ();
    const char *bytes = reinterpret_cast<const char *> (values.data ());
    data.insert (data.end (), bytes, bytes + values.size () * sizeof (T));
    extra["name"] = name;
    extra["dtype"] = dtype;
    extra["components"] = components;
    extra["count"] = values.size () / static_cast<size_t> (components);
    extra["offset"] = offset;
    arrays.push_back (extra);
  }

  void
  finish (t8gui_json header, std::vector<char> &payload)
  {
    header["arrays"] = arrays;
    std::string text = header.dump ();
    while (text.size () % 8 != 0) {
      text.push_back (' ');
    }
    const uint32_t text_size = static_cast<uint32_t> (text.size ());
    const uint32_t reserved = 0;
    payload.resize (16 + text.size () + data.size ());
    std::memcpy (payload.data (), "T8GM", 4);
    std::memcpy (payload.data () + 4, &payload_version, 4);
    std::memcpy (payload.data () + 8, &text_size, 4);
    std::memcpy (payload.data () + 12, &reserved, 4);
    std::memcpy (payload.data () + 16, text.data (), text.size ());
    if (!data.empty ()) {
      std::memcpy (payload.data () + 16 + text.size (), data.data (), data.size ());
    }
  }

 private:
  t8gui_json arrays = t8gui_json::array ();
  std::vector<char> data;
};

template <class T>
t8gui_json
value_range (const std::vector<T> &values)
{
  if (values.empty ()) {
    return { 0, 0 };
  }
  const auto [lo, hi] = std::minmax_element (values.begin (), values.end ());
  return { static_cast<double> (*lo), static_cast<double> (*hi) };
}

/** Smallest and largest finite value (element data may contain infinities and NaNs). */
t8gui_json
finite_range (const std::vector<double> &values)
{
  double lo = std::numeric_limits<double>::infinity (), hi = -lo;
  for (const double v : values) {
    if (std::isfinite (v)) {
      lo = std::min (lo, v);
      hi = std::max (hi, v);
    }
  }
  return lo <= hi ? t8gui_json ({ lo, hi }) : t8gui_json ({ 0, 0 });
}

double
tet_volume (const double *a, const double *b, const double *c, const double *d)
{
  const double u[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] };
  const double v[3] = { c[0] - a[0], c[1] - a[1], c[2] - a[2] };
  const double w[3] = { d[0] - a[0], d[1] - a[1], d[2] - a[2] };
  return std::fabs (u[0] * (v[1] * w[2] - v[2] * w[1]) - u[1] * (v[0] * w[2] - v[2] * w[0])
                    + u[2] * (v[0] * w[1] - v[1] * w[0]))
         / 6.0;
}

double
triangle_area (const double *a, const double *b, const double *c)
{
  const double u[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] };
  const double v[3] = { c[0] - a[0], c[1] - a[1], c[2] - a[2] };
  const double n[3] = { u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0] };
  return 0.5 * std::sqrt (n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
}

t8gui_json
centroid_json (const double (*corners)[3], int num_corners)
{
  double centroid[3] = { 0, 0, 0 };
  for (int k = 0; k < num_corners; ++k) {
    for (int c = 0; c < 3; ++c) {
      centroid[c] += corners[k][c] / num_corners;
    }
  }
  return { centroid[0], centroid[1], centroid[2] };
}

/** The corners of a \a shape in t8code's order, given in VTK's order. */
t8gui_json
corners_t8code_json (t8_eclass_t shape, const double (*vtk)[3])
{
  t8gui_json list = t8gui_json::array ();
  for (int k = 0; k < t8_eclass_num_vertices[shape]; ++k) {
    const double *corner = vtk[t8_eclass_t8_to_vtk_corner_number[shape][k]];
    list.push_back ({ corner[0], corner[1], corner[2] });
  }
  return list;
}

/** For each face of a \a shape the numbers of its corners (in t8code's order, as in corners_t8code_json). */
t8gui_json
face_corners_json (t8_eclass_t shape)
{
  t8gui_json faces = t8gui_json::array ();
  for (int face = 0; face < t8_eclass_num_faces[shape]; ++face) {
    t8gui_json face_corners = t8gui_json::array ();
    for (int k = 0; k < t8_eclass_num_vertices[t8_eclass_face_types[shape][face]]; ++k) {
      face_corners.push_back (t8_face_vertex_to_tree_vertex[shape][face][k]);
    }
    faces.push_back (face_corners);
  }
  return faces;
}

/** The origin and the unit points of the axes in reference coordinates: the local coordinate system of an element
 * or tree. */
constexpr double frame_ref[4][3] = { { 0, 0, 0 }, { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };

/** The local coordinate system of a \a shape: the points of frame_ref, mapped through the geometry to \a mapped,
 * as many axes as the dimension of the shape. */
t8gui_json
frame_json (t8_eclass_t shape, const double (*mapped)[3])
{
  t8gui_json frame = t8gui_json::array ();
  for (int axis = 0; axis <= t8_eclass_to_dimension[shape]; ++axis) {
    frame.push_back ({ mapped[axis][0], mapped[axis][1], mapped[axis][2] });
  }
  return frame;
}

/** Fill the global ids of all ghost leaves (collective, cached per forest). */
void
ensure_ghost_ids (t8gui_object &object)
{
  if (object.ghost_ids_valid) {
    return;
  }
  t8_forest_t forest = object.forest;
  const t8_locidx_t num_local = t8_forest_get_local_num_leaf_elements (forest);
  const t8_locidx_t num_ghosts = t8_forest_get_num_ghosts (forest);
  sc_array_t *ids = sc_array_new_count (sizeof (t8_gloidx_t), static_cast<size_t> (num_local + num_ghosts));
  const t8_gloidx_t first = t8_forest_get_first_local_leaf_element_id (forest);
  for (t8_locidx_t i = 0; i < num_local; ++i) {
    *static_cast<t8_gloidx_t *> (sc_array_index (ids, i)) = first + i;
  }
  t8_forest_ghost_exchange_data (forest, ids);
  object.ghost_ids.resize (num_ghosts);
  for (t8_locidx_t g = 0; g < num_ghosts; ++g) {
    object.ghost_ids[g] = *static_cast<t8_gloidx_t *> (sc_array_index (ids, num_local + g));
  }
  sc_array_destroy (ids);
  object.ghost_ids_valid = true;
}

/** Send a JSON document from \a owner to rank 0 (collective over ctrl). */
t8gui_json
collect_on_root (t8gui_worker &worker, bool is_owner, const t8gui_json &local)
{
  int candidate = is_owner ? worker.rank : -1;
  int owner = -1;
  int mpiret = sc_MPI_Allreduce (&candidate, &owner, 1, sc_MPI_INT, sc_MPI_MAX, worker.ctrl);
  SC_CHECK_MPI (mpiret);
  if (owner < 0) {
    return t8gui_json ();
  }
  if (owner == 0) {
    return worker.rank == 0 ? local : t8gui_json ();
  }
  std::string text;
  if (worker.rank == owner) {
    text = local.dump ();
    long long size = static_cast<long long> (text.size ());
    mpiret = sc_MPI_Send (&size, 1, sc_MPI_LONG_LONG_INT, 0, 4712, worker.ctrl);
    SC_CHECK_MPI (mpiret);
    mpiret = sc_MPI_Send (text.data (), static_cast<int> (size), sc_MPI_CHAR, 0, 4713, worker.ctrl);
    SC_CHECK_MPI (mpiret);
  }
  else if (worker.rank == 0) {
    long long size = 0;
    mpiret = sc_MPI_Recv (&size, 1, sc_MPI_LONG_LONG_INT, owner, 4712, worker.ctrl, sc_MPI_STATUS_IGNORE);
    SC_CHECK_MPI (mpiret);
    text.resize (static_cast<size_t> (size));
    mpiret = sc_MPI_Recv (text.data (), static_cast<int> (size), sc_MPI_CHAR, owner, 4713, worker.ctrl,
                          sc_MPI_STATUS_IGNORE);
    SC_CHECK_MPI (mpiret);
    return t8gui_json::parse (text);
  }
  return t8gui_json ();
}

t8gui_json
forest_element_details (t8gui_worker &worker, t8gui_object &object, t8_gloidx_t gid)
{
  t8_forest_t forest = object.forest;
  const bool neighbors_available = !object.has_subelements && (worker.size == 1 || object.has_ghosts);
  if (neighbors_available && worker.size > 1) {
    ensure_ghost_ids (object);
  }
  const t8_gloidx_t first = t8_forest_get_first_local_leaf_element_id (forest);
  const t8_locidx_t num_local = t8_forest_get_local_num_leaf_elements (forest);
  const bool is_owner = gid >= first && gid < first + num_local;

  t8gui_json details;
  if (is_owner) {
    const t8_scheme *scheme = t8_forest_get_scheme (forest);
    t8_locidx_t ltree;
    const t8_locidx_t lid = static_cast<t8_locidx_t> (gid - first);
    const t8_element_t *element = t8_forest_get_leaf_element (forest, lid, &ltree);
    const t8_eclass_t tree_class = t8_forest_get_tree_class (forest, ltree);
    const t8_element_shape_t shape = scheme->element_get_shape (tree_class, element);
    const int level = scheme->element_get_level (tree_class, element);
    double corners[max_nodes][3];
    const int num_corners = element_nodes_vtk (
      forest, ltree, element, shape, { object.scheme == t8gui_scheme_kind::subelement, true, false }, corners);
    details = { { "id", gid },
                { "rank", worker.rank },
                { "tree", static_cast<long long> (t8_forest_global_tree_id (forest, ltree)) },
                { "tree_index", static_cast<long long> (lid - t8_forest_get_tree_element_offset (forest, ltree)) },
                { "level", level },
                { "shape", t8gui_eclass_name (shape) },
                { "tree_class", t8gui_eclass_name (tree_class) },
                { "corners", corners_t8code_json (shape, corners) },
                { "centroid", centroid_json (corners, num_corners) },
                { "volume", t8gui_cell_volume (shape, corners) } };
    /* One point at a time, as in element_nodes_vtk, for the subelement scheme. */
    double frame[4][3];
    for (int axis = 0; axis <= t8_eclass_to_dimension[shape]; ++axis) {
      t8_forest_element_from_ref_coords (forest, ltree, element, frame_ref[axis], 1, frame[axis]);
    }
    details["frame"] = frame_json (shape, frame);
    if (!object.has_subelements) {
      /* The faces of a subelement are not those of its shape. */
      details["face_corners"] = face_corners_json (shape);
      details["linear_id"] = std::to_string (scheme->element_get_linear_id (tree_class, element, level));
      details["child_id"] = level > 0 ? scheme->element_get_child_id (tree_class, element) : -1;
    }
    char description[BUFSIZ];
    scheme->element_to_string (tree_class, element, description, BUFSIZ);
    details["description"] = description;

    if (neighbors_available) {
      t8gui_json faces = t8gui_json::array ();
      const int num_faces = scheme->element_get_num_faces (tree_class, element);
      for (int face = 0; face < num_faces; ++face) {
        const t8_element_t **neighbor_leaves = nullptr;
        int *dual_faces = nullptr;
        int num_neighbors = 0;
        t8_locidx_t *element_indices = nullptr;
        t8_eclass_t neighbor_class;
        t8_forest_leaf_face_neighbors (forest, ltree, element, &neighbor_leaves, face, &dual_faces, &num_neighbors,
                                       &element_indices, &neighbor_class);
        t8gui_json neighbors = t8gui_json::array ();
        for (int n = 0; n < num_neighbors; ++n) {
          const t8_locidx_t index = element_indices[n];
          const bool ghost = index >= num_local;
          const t8_gloidx_t neighbor_gid = ghost ? object.ghost_ids[index - num_local] : first + index;
          neighbors.push_back ({ { "id", neighbor_gid }, { "dual_face", dual_faces[n] }, { "ghost", ghost } });
        }
        if (num_neighbors > 0) {
          T8_FREE (neighbor_leaves);
          T8_FREE (dual_faces);
          T8_FREE (element_indices);
        }
        faces.push_back ({ { "face", face }, { "neighbors", neighbors } });
      }
      details["faces"] = faces;
    }
    else {
      details["faces"] = nullptr;
    }
  }
  return collect_on_root (worker, is_owner, details);
}

t8gui_json
cmesh_tree_details (t8gui_worker &worker, t8gui_object &object, t8_gloidx_t gid)
{
  t8_cmesh_t cmesh = object.cmesh;
  t8_gloidx_t first_owned;
  t8_locidx_t num_owned;
  t8gui_cmesh_owned_trees (worker, cmesh, first_owned, num_owned);
  const bool is_owner = gid >= first_owned && gid < first_owned + num_owned;
  t8gui_json details;
  if (is_owner) {
    const t8_locidx_t ltree = static_cast<t8_locidx_t> (gid - t8_cmesh_get_first_treeid (cmesh));
    const t8_eclass_t eclass = t8_cmesh_get_tree_class (cmesh, ltree);
    const int dim = t8_eclass_to_dimension[eclass];
    const int num_corners = t8_eclass_num_vertices[eclass];
    double ref[T8_ECLASS_MAX_CORNERS * 3] = {};
    double out[T8_ECLASS_MAX_CORNERS * 3];
    for (int k = 0; k < num_corners; ++k) {
      for (int d = 0; d < dim; ++d) {
        ref[k * dim + d] = t8_element_corner_ref_coords[eclass][k][d];
      }
    }
    t8_geometry_evaluate (cmesh, gid, ref, num_corners, out);
    double corners[T8_ECLASS_MAX_CORNERS][3];
    for (int k = 0; k < num_corners; ++k) {
      std::memcpy (corners[t8_eclass_t8_to_vtk_corner_number[eclass][k]], &out[3 * k], sizeof (double) * 3);
    }
    /* The geometry reads the reference coordinates of dim values per point. */
    double frame_in[4 * 3] = {};
    double frame_out[4 * 3];
    for (int axis = 0; axis <= dim; ++axis) {
      for (int d = 0; d < dim; ++d) {
        frame_in[axis * dim + d] = frame_ref[axis][d];
      }
    }
    t8_geometry_evaluate (cmesh, gid, frame_in, dim + 1, frame_out);
    double frame[4][3];
    std::memcpy (frame, frame_out, sizeof (double) * 3 * (dim + 1));
    t8gui_json faces = t8gui_json::array ();
    for (int face = 0; face < t8_eclass_num_faces[eclass]; ++face) {
      int dual_face = -1, orientation = 0;
      const t8_locidx_t neighbor = t8_cmesh_get_face_neighbor (cmesh, ltree, face, &dual_face, &orientation);
      t8gui_json neighbors = t8gui_json::array ();
      if (neighbor >= 0) {
        neighbors.push_back ({ { "id", static_cast<long long> (t8_cmesh_get_global_id (cmesh, neighbor)) },
                               { "dual_face", dual_face },
                               { "orientation", orientation } });
      }
      faces.push_back ({ { "face", face }, { "neighbors", neighbors } });
    }
    details = { { "id", gid },
                { "rank", worker.rank },
                { "tree", gid },
                { "level", 0 },
                { "shape", t8gui_eclass_name (eclass) },
                { "tree_class", t8gui_eclass_name (eclass) },
                { "corners", corners_t8code_json (eclass, corners) },
                { "face_corners", face_corners_json (eclass) },
                { "frame", frame_json (eclass, frame) },
                { "centroid", centroid_json (corners, num_corners) },
                { "volume", t8gui_cell_volume (eclass, corners) },
                { "faces", faces } };
  }
  return collect_on_root (worker, is_owner, details);
}

/** The payload of what process \a rank holds of a forest: its leaves, then its ghost leaves, with the element data
 * that t8code exchanged for the ghosts. The cells carry their global element id, owner and ghost flag, since their
 * index is not the element id here. Collective; the payload is only filled on rank 0. */
void
process_payload (t8gui_worker &worker, t8gui_object &object, int rank, bool curved, std::vector<char> &payload)
{
  t8_forest_t forest = object.forest;
  const quantizer q = make_quantizer (worker, t8_forest_get_cmesh (forest));
  ensure_ghost_ids (object);
  std::vector<std::vector<double>> ghost_data;
  for (const t8gui_element_data &field : object.data) {
    ghost_data.push_back (t8gui_element_data_ghosts (forest, field));
  }
  /* The first element of every process, to tell the owner of a ghost from its id. */
  long long first = t8_forest_get_first_local_leaf_element_id (forest);
  std::vector<long long> firsts (worker.size);
  const int mpiret
    = sc_MPI_Allgather (&first, 1, sc_MPI_LONG_LONG_INT, firsts.data (), 1, sc_MPI_LONG_LONG_INT, worker.ctrl);
  SC_CHECK_MPI (mpiret);

  std::vector<char> local_payload;
  if (worker.rank == rank) {
    const cell_options options = { object.scheme == t8gui_scheme_kind::subelement, true, curved };
    const size_t num_local = static_cast<size_t> (t8_forest_get_local_num_leaf_elements (forest));
    local_mesh mesh (num_local + static_cast<size_t> (t8_forest_get_num_ghosts (forest)) + 16);
    extract_local (forest, options, q, mesh);
    const std::vector<size_t> ghosts = extract_ghosts (forest, options, q, mesh);
    const size_t num_cells = num_local + ghosts.size ();
    std::vector<double> ids (num_cells);
    std::vector<uint32_t> owners (num_cells, static_cast<uint32_t> (rank));
    std::vector<uint8_t> is_ghost (num_cells, 0);
    for (size_t i = 0; i < num_local; ++i) {
      ids[i] = static_cast<double> (first + static_cast<long long> (i));
    }
    for (size_t g = 0; g < ghosts.size (); ++g) {
      const long long gid = object.ghost_ids[ghosts[g]];
      ids[num_local + g] = static_cast<double> (gid);
      owners[num_local + g]
        = static_cast<uint32_t> (std::upper_bound (firsts.begin (), firsts.end (), gid) - firsts.begin () - 1);
      is_ghost[num_local + g] = 1;
    }
    for (int c = 0; c < 3; ++c) {
      if (!(mesh.lo[c] <= mesh.hi[c])) {
        mesh.lo[c] = mesh.hi[c] = 0;
      }
    }
    const t8gui_json header = { { "kind", "forest" },
                                { "object", object.id },
                                { "dim", t8_forest_get_dimension (forest) },
                                { "num_cells", num_cells },
                                { "num_points", mesh.points.count () },
                                { "origin", { q.origin[0], q.origin[1], q.origin[2] } },
                                { "bbox", { mesh.lo[0], mesh.lo[1], mesh.lo[2], mesh.hi[0], mesh.hi[1], mesh.hi[2] } },
                                { "mpi_size", worker.size },
                                { "cells_per_rank", t8gui_json::array () },
                                { "data_revision", object.data_revision },
                                { "curved", curved },
                                { "rank", rank },
                                { "num_local", num_local } };
    payload_builder builder;
    builder.add ("points", "f32", 3, mesh.points.points, { { "role", "geometry" } });
    builder.add ("cell_types", "u8", 1, mesh.shapes, { { "role", "geometry" } });
    builder.add ("connectivity", "u32", 1, mesh.connectivity, { { "role", "geometry" } });
    builder.add ("element_id", "f64", 1, ids, { { "role", "cell" } });
    builder.add ("mpi_rank", "u32", 1, owners, { { "role", "cell" } });
    builder.add ("ghost", "u8", 1, is_ghost, { { "role", "cell" } });
    builder.add ("tree_id", "u32", 1, mesh.tree_ids,
                 { { "role", "field" },
                   { "kind", "categorical" },
                   { "label", "Tree" },
                   { "range", value_range (mesh.tree_ids) } });
    builder.add (
      "level", "u8", 1, mesh.levels,
      { { "role", "field" }, { "kind", "ordinal" }, { "label", "Level" }, { "range", value_range (mesh.levels) } });
    const int dim = t8_forest_get_dimension (forest);
    builder.add ("volume", "f32", 1, mesh.volumes,
                 { { "role", "field" },
                   { "kind", "continuous" },
                   { "label", dim == 1 ? "Length" : (dim == 2 ? "Area" : "Volume") },
                   { "range", value_range (mesh.volumes) } });
    for (size_t f = 0; f < object.data.size (); ++f) {
      const t8gui_element_data &field = object.data[f];
      const size_t m = static_cast<size_t> (field.components);
      std::vector<double> values (field.values);
      for (const size_t g : ghosts) {
        values.insert (values.end (), ghost_data[f].begin () + static_cast<std::ptrdiff_t> (m * g),
                       ghost_data[f].begin () + static_cast<std::ptrdiff_t> (m * (g + 1)));
      }
      builder.add (("data:" + field.name).c_str (), "f64", field.components, values,
                   { { "role", "field" },
                     { "kind", "continuous" },
                     { "label", field.name },
                     { "element_data", true },
                     { "range", finite_range (values) } });
    }
    builder.finish (header, local_payload);
  }
  std::vector<uint64_t> sizes;
  t8gui_gather_bytes (local_payload, payload, sizes, worker.ctrl);
}

}  // namespace

double
t8gui_cell_volume (int shape, const double (*p)[3])
{
  switch (shape) {
  case T8_ECLASS_LINE:
    return std::sqrt ((p[1][0] - p[0][0]) * (p[1][0] - p[0][0]) + (p[1][1] - p[0][1]) * (p[1][1] - p[0][1])
                      + (p[1][2] - p[0][2]) * (p[1][2] - p[0][2]));
  case T8_ECLASS_TRIANGLE:
    return triangle_area (p[0], p[1], p[2]);
  case T8_ECLASS_QUAD:
    return triangle_area (p[0], p[1], p[2]) + triangle_area (p[0], p[2], p[3]);
  case T8_ECLASS_TET:
    return tet_volume (p[0], p[1], p[2], p[3]);
  case T8_ECLASS_HEX:
    /* Six tetrahedra around the diagonal 0-6. */
    return tet_volume (p[0], p[1], p[2], p[6]) + tet_volume (p[0], p[2], p[3], p[6])
           + tet_volume (p[0], p[3], p[7], p[6]) + tet_volume (p[0], p[7], p[4], p[6])
           + tet_volume (p[0], p[4], p[5], p[6]) + tet_volume (p[0], p[5], p[1], p[6]);
  case T8_ECLASS_PRISM:
    return tet_volume (p[0], p[1], p[2], p[3]) + tet_volume (p[1], p[2], p[3], p[4])
           + tet_volume (p[2], p[3], p[4], p[5]);
  case T8_ECLASS_PYRAMID:
    return tet_volume (p[0], p[1], p[2], p[4]) + tet_volume (p[0], p[2], p[3], p[4]);
  default:
    return 0.0;
  }
}

void
t8gui_mesh_payload (t8gui_worker &worker, t8gui_object &object, std::vector<char> &payload, int rank, bool curved)
{
  if (rank >= 0) {
    process_payload (worker, object, rank, curved, payload);
    return;
  }
  const bool is_forest = object.kind == t8gui_object_kind::forest;
  /* A cmesh is displayed through a temporary level 0 forest: one element per tree, partitioned uniquely. */
  t8_forest_t forest = object.forest;
  if (!is_forest) {
    t8_cmesh_ref (object.cmesh);
    forest = t8_forest_new_uniform (object.cmesh, worker.scheme_reference (t8gui_scheme_kind::default_scheme), 0, 0,
                                    worker.comm);
  }
  /* The ranks of a cmesh's cells are the ranks that own its trees, not those of the forest it is drawn with. The cells
   * come in the order of the trees, as do the ranks' trees. */
  const t8gui_json cells_per_rank_of_cmesh
    = is_forest ? t8gui_json () : t8gui_json (t8gui_cmesh_trees_per_rank (worker, object.cmesh));
  const quantizer q = make_quantizer (worker, t8_forest_get_cmesh (forest));
  local_mesh mesh (static_cast<size_t> (t8_forest_get_local_num_leaf_elements (forest)) + 16);
  extract_local (forest, { is_forest && object.scheme == t8gui_scheme_kind::subelement, is_forest, curved }, q, mesh);
  const int dim = t8_forest_get_dimension (forest);
  if (!is_forest) {
    t8_forest_unref (&forest);
  }

  /* Gather everything on rank 0. */
  std::vector<float> points;
  std::vector<uint32_t> connectivity, tree_ids;
  std::vector<uint8_t> shapes, levels;
  std::vector<float> volumes;
  std::vector<uint64_t> point_counts, connectivity_counts, cell_counts, unused;
  t8gui_gather_vector (mesh.points.points, points, point_counts, worker.ctrl);
  t8gui_gather_vector (mesh.connectivity, connectivity, connectivity_counts, worker.ctrl);
  t8gui_gather_vector (mesh.shapes, shapes, cell_counts, worker.ctrl);
  t8gui_gather_vector (mesh.tree_ids, tree_ids, unused, worker.ctrl);
  t8gui_gather_vector (mesh.volumes, volumes, unused, worker.ctrl);
  if (is_forest) {
    t8gui_gather_vector (mesh.levels, levels, unused, worker.ctrl);
  }
  /* Element data is stored in leaf order, the order of the cells. */
  std::vector<std::vector<double>> data (object.data.size ());
  for (size_t f = 0; f < object.data.size (); ++f) {
    t8gui_gather_vector (object.data[f].values, data[f], unused, worker.ctrl);
  }
  double lo[3], hi[3];
  int mpiret = sc_MPI_Allreduce (mesh.lo, lo, 3, sc_MPI_DOUBLE, sc_MPI_MIN, worker.ctrl);
  SC_CHECK_MPI (mpiret);
  mpiret = sc_MPI_Allreduce (mesh.hi, hi, 3, sc_MPI_DOUBLE, sc_MPI_MAX, worker.ctrl);
  SC_CHECK_MPI (mpiret);
  if (worker.rank != 0) {
    return;
  }

  /* Merge points shared between ranks and renumber the connectivity. */
  const size_t total_points = points.size () / 3;
  point_dedup merged (total_points);
  std::vector<uint32_t> remap (total_points);
  for (size_t i = 0; i < total_points; ++i) {
    remap[i] = merged.insert (points[3 * i], points[3 * i + 1], points[3 * i + 2]);
  }
  size_t position = 0, point_offset = 0;
  for (int r = 0; r < worker.size; ++r) {
    for (uint64_t j = 0; j < connectivity_counts[r]; ++j, ++position) {
      connectivity[position] = remap[point_offset + connectivity[position]];
    }
    point_offset += point_counts[r] / 3;
  }

  if (!(lo[0] <= hi[0])) {
    for (int c = 0; c < 3; ++c) {
      lo[c] = hi[c] = 0;
    }
  }
  t8gui_json header = { { "kind", is_forest ? "forest" : "cmesh" },
                        { "object", object.id },
                        { "dim", dim },
                        { "num_cells", shapes.size () },
                        { "num_points", merged.count () },
                        { "origin", { q.origin[0], q.origin[1], q.origin[2] } },
                        { "bbox", { lo[0], lo[1], lo[2], hi[0], hi[1], hi[2] } },
                        { "mpi_size", worker.size },
                        { "cells_per_rank", is_forest ? t8gui_json (cell_counts) : cells_per_rank_of_cmesh },
                        { "data_revision", object.data_revision },
                        { "curved", curved } };
  payload_builder builder;
  builder.add ("points", "f32", 3, merged.points, { { "role", "geometry" } });
  builder.add ("cell_types", "u8", 1, shapes, { { "role", "geometry" } });
  builder.add ("connectivity", "u32", 1, connectivity, { { "role", "geometry" } });
  builder.add (
    "tree_id", "u32", 1, tree_ids,
    { { "role", "field" }, { "kind", "categorical" }, { "label", "Tree" }, { "range", value_range (tree_ids) } });
  if (is_forest) {
    builder.add (
      "level", "u8", 1, levels,
      { { "role", "field" }, { "kind", "ordinal" }, { "label", "Level" }, { "range", value_range (levels) } });
  }
  builder.add ("volume", "f32", 1, volumes,
               { { "role", "field" },
                 { "kind", "continuous" },
                 { "label", dim == 1 ? "Length" : (dim == 2 ? "Area" : "Volume") },
                 { "range", value_range (volumes) } });
  for (size_t f = 0; f < object.data.size (); ++f) {
    const t8gui_element_data &field = object.data[f];
    builder.add (("data:" + field.name).c_str (), "f64", field.components, data[f],
                 { { "role", "field" },
                   { "kind", "continuous" },
                   { "label", field.name },
                   { "element_data", true },
                   { "range", finite_range (data[f]) } });
  }
  builder.finish (header, payload);
}

t8gui_json
t8gui_element_details (t8gui_worker &worker, t8gui_object &object, t8_gloidx_t gid)
{
  if (object.kind == t8gui_object_kind::forest) {
    return forest_element_details (worker, object, gid);
  }
  return cmesh_tree_details (worker, object, gid);
}
