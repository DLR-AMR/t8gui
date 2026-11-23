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

#include "t8gui_info.hxx"
#include "t8gui_element_data.hxx"
#include "t8gui_forest_ops.hxx"

#include <t8_forest/t8_forest_geometrical.h>
#include <t8_geometry/t8_geometry.h>
#include <t8_forest/t8_forest_subelement.hxx>

#include <algorithm>
#include <cstdio>
#include <unistd.h>
#include <vector>

namespace
{

/** Largest refinement level we keep a histogram bin for. */
constexpr int max_histogram_level = 64;

/** Whether a tree of \a cmesh has a geometry that is not linear, so that its elements can be curved. Collective. */
bool
has_curved_geometry (t8gui_worker &worker, t8_cmesh_t cmesh)
{
  int local = 0;
  const t8_gloidx_t first = t8_cmesh_get_first_treeid (cmesh);
  const t8_locidx_t num_trees = t8_cmesh_get_num_local_trees (cmesh);
  for (t8_locidx_t ltree = 0; ltree < num_trees && local == 0; ++ltree) {
    const t8_geometry_type_t type = t8_geometry_get_type (cmesh, first + ltree);
    local = type != T8_GEOMETRY_TYPE_ZERO && type != T8_GEOMETRY_TYPE_LINEAR
            && type != T8_GEOMETRY_TYPE_LINEAR_AXIS_ALIGNED;
  }
  int global = 0;
  const int mpiret = sc_MPI_Allreduce (&local, &global, 1, sc_MPI_INT, sc_MPI_LOR, worker.ctrl);
  SC_CHECK_MPI (mpiret);
  return global != 0;
}

}  // namespace

void
t8gui_cmesh_owned_trees (t8gui_worker &worker, t8_cmesh_t cmesh, t8_gloidx_t &first_owned, t8_locidx_t &num_owned)
{
  const long long first = t8_cmesh_get_first_treeid (cmesh);
  const long long count = t8_cmesh_get_num_local_trees (cmesh);
  long long mine[2] = { first, count };
  std::vector<long long> all (2 * worker.size);
  const int mpiret
    = sc_MPI_Allgather (mine, 2, sc_MPI_LONG_LONG_INT, all.data (), 2, sc_MPI_LONG_LONG_INT, worker.ctrl);
  SC_CHECK_MPI (mpiret);
  /* A tree belongs to the lowest rank that holds it. Ranges are sorted and overlap at most in one shared tree,
   * or completely for a replicated cmesh. */
  long long covered = first;
  for (int q = 0; q < worker.rank; ++q) {
    if (all[2 * q + 1] > 0) {
      covered = std::max (covered, all[2 * q] + all[2 * q + 1]);
    }
  }
  const long long end = first + count;
  first_owned = static_cast<t8_gloidx_t> (std::min (covered, end));
  num_owned = static_cast<t8_locidx_t> (std::max (0LL, end - covered));
}

std::vector<long long>
t8gui_cmesh_trees_per_rank (t8gui_worker &worker, t8_cmesh_t cmesh)
{
  if (!t8_cmesh_is_partitioned (cmesh)) {
    return {};
  }
  t8_gloidx_t first_owned;
  t8_locidx_t num_owned;
  t8gui_cmesh_owned_trees (worker, cmesh, first_owned, num_owned);
  long long local_owned = num_owned;
  std::vector<long long> trees_per_rank (worker.size);
  const int mpiret = sc_MPI_Allgather (&local_owned, 1, sc_MPI_LONG_LONG_INT, trees_per_rank.data (), 1,
                                       sc_MPI_LONG_LONG_INT, worker.ctrl);
  SC_CHECK_MPI (mpiret);
  return trees_per_rank;
}

t8gui_json
t8gui_cmesh_info (t8gui_worker &worker, t8_cmesh_t cmesh)
{
  t8_gloidx_t first_owned;
  t8_locidx_t num_owned;
  t8gui_cmesh_owned_trees (worker, cmesh, first_owned, num_owned);
  const t8_gloidx_t first_local = t8_cmesh_get_first_treeid (cmesh);

  long long local_classes[T8_ECLASS_COUNT] = {};
  for (t8_locidx_t i = 0; i < num_owned; ++i) {
    const t8_locidx_t ltree = static_cast<t8_locidx_t> (first_owned - first_local) + i;
    local_classes[t8_cmesh_get_tree_class (cmesh, ltree)]++;
  }
  long long classes[T8_ECLASS_COUNT];
  int mpiret
    = sc_MPI_Allreduce (local_classes, classes, T8_ECLASS_COUNT, sc_MPI_LONG_LONG_INT, sc_MPI_SUM, worker.ctrl);
  SC_CHECK_MPI (mpiret);

  t8gui_json tree_classes = t8gui_json::array ();
  for (const long long c : classes) {
    tree_classes.push_back (c);
  }
  /* Only a cmesh committed with tree reordering has the map; every rank holds all of it. */
  const t8_gloidx_t *reindex_map = t8_cmesh_get_tree_reindex_map (cmesh);
  t8gui_json info = { { "dim", t8_cmesh_get_dimension (cmesh) },
                      { "num_trees", static_cast<long long> (t8_cmesh_get_num_trees (cmesh)) },
                      { "num_elements", static_cast<long long> (t8_cmesh_get_num_trees (cmesh)) },
                      { "partitioned", t8_cmesh_is_partitioned (cmesh) != 0 },
                      { "tree_classes", tree_classes },
                      { "trees_per_rank", t8gui_cmesh_trees_per_rank (worker, cmesh) },
                      { "curved_geometry", has_curved_geometry (worker, cmesh) },
                      { "max_level", 0 } };
  if (reindex_map != nullptr) {
    info["tree_reindex_map"] = std::vector<long long> (reindex_map, reindex_map + t8_cmesh_get_num_trees (cmesh));
  }
  return info;
}

t8gui_json
t8gui_forest_info (t8gui_worker &worker, t8gui_object &object, const t8gui_json &tree_classes)
{
  t8_forest_t forest = object.forest;
  const t8_scheme *scheme = t8_forest_get_scheme (forest);

  std::vector<long long> local_hist (max_histogram_level + 1 + T8_ECLASS_COUNT, 0);
  long long *level_hist = local_hist.data ();
  long long *shape_hist = local_hist.data () + max_histogram_level + 1;
  const t8_locidx_t num_local_trees = t8_forest_get_num_local_trees (forest);
  for (t8_locidx_t itree = 0; itree < num_local_trees; ++itree) {
    const t8_eclass_t tree_class = t8_forest_get_tree_class (forest, itree);
    const t8_locidx_t num_elements = t8_forest_get_tree_num_leaf_elements (forest, itree);
    for (t8_locidx_t ielem = 0; ielem < num_elements; ++ielem) {
      const t8_element_t *element = t8_forest_get_leaf_element_in_tree (forest, itree, ielem);
      const int level = std::min (scheme->element_get_level (tree_class, element), max_histogram_level);
      level_hist[level]++;
      shape_hist[scheme->element_get_shape (tree_class, element)]++;
    }
  }
  std::vector<long long> hist (local_hist.size ());
  int mpiret = sc_MPI_Allreduce (local_hist.data (), hist.data (), static_cast<int> (hist.size ()),
                                 sc_MPI_LONG_LONG_INT, sc_MPI_SUM, worker.ctrl);
  SC_CHECK_MPI (mpiret);

  long long local_count = t8_forest_get_local_num_leaf_elements (forest);
  std::vector<long long> elements_per_rank (worker.size);
  mpiret = sc_MPI_Allgather (&local_count, 1, sc_MPI_LONG_LONG_INT, elements_per_rank.data (), 1, sc_MPI_LONG_LONG_INT,
                             worker.ctrl);
  SC_CHECK_MPI (mpiret);

  int min_level = -1, max_level = -1;
  t8gui_json levels = t8gui_json::array ();
  for (int level = 0; level <= max_histogram_level; ++level) {
    if (hist[level] > 0) {
      if (min_level < 0) {
        min_level = level;
      }
      max_level = level;
    }
  }
  for (int level = 0; level <= std::max (max_level, 0); ++level) {
    levels.push_back (hist[level]);
  }
  t8gui_json shapes = t8gui_json::array ();
  for (int shape = 0; shape < T8_ECLASS_COUNT; ++shape) {
    shapes.push_back (hist[max_histogram_level + 1 + shape]);
  }

  t8gui_json info = { { "dim", t8_forest_get_dimension (forest) },
                      { "num_trees", static_cast<long long> (t8_forest_get_num_global_trees (forest)) },
                      { "num_elements", static_cast<long long> (t8_forest_get_global_num_leaf_elements (forest)) },
                      { "elements_per_rank", elements_per_rank },
                      { "levels", levels },
                      { "min_level", std::max (min_level, 0) },
                      { "max_level", std::max (max_level, 0) },
                      { "shapes", shapes },
                      { "tree_classes", tree_classes },
                      { "scheme", t8gui_scheme_name (object.scheme) },
                      { "ghosts", object.has_ghosts },
                      { "balanced", object.balanced },
                      { "subelements", false },
                      { "conforming", nullptr },
                      { "element_data", t8gui_element_data_info (worker, object) },
                      { "data_revision", object.data_revision },
                      { "curved_geometry", has_curved_geometry (worker, t8_forest_get_cmesh (forest)) } };

  if (object.scheme == t8gui_scheme_kind::subelement) {
    object.has_subelements = t8_forest_has_subelements (forest);
    info["subelements"] = object.has_subelements;
    info["resolves_hanging_nodes"] = t8gui_resolves_hanging_nodes (worker, tree_classes);
    /* t8_forest_is_conforming aborts on subelements and needs ghosts on more than one process. */
    if (!object.has_subelements && (worker.size == 1 || object.has_ghosts)) {
      info["conforming"] = t8_forest_is_conforming (forest);
    }
    else if (object.has_subelements) {
      info["conforming"] = true;
    }
  }
  return info;
}

t8gui_json
t8gui_memory_usage (t8gui_worker &worker)
{
  long long resident = 0;
  if (FILE *statm = std::fopen ("/proc/self/statm", "r")) {
    long long size_pages = 0, resident_pages = 0;
    if (std::fscanf (statm, "%lld %lld", &size_pages, &resident_pages) == 2) {
      resident = resident_pages * sysconf (_SC_PAGESIZE);
    }
    std::fclose (statm);
  }
  std::vector<long long> all (worker.size);
  const int mpiret
    = sc_MPI_Allgather (&resident, 1, sc_MPI_LONG_LONG_INT, all.data (), 1, sc_MPI_LONG_LONG_INT, worker.ctrl);
  SC_CHECK_MPI (mpiret);
  return all;
}
