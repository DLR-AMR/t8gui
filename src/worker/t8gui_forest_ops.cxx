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

#include "t8gui_forest_ops.hxx"
#include "t8gui_element_data.hxx"

#include <t8_element/t8_element.h>
#include <t8_forest/t8_forest_geometrical.h>
#include <t8_data/t8_shmem.h>
#include <t8_forest/t8_forest_subelement.hxx>
#include <t8_schemes/t8_subelement/t8_subelement.hxx>
#include <t8_vector/t8_vec.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace
{

enum class criterion_type { selection, sphere, plane, level_below, random, all, gradient };

/** Everything the adapt callback needs. Lives on the stack of \ref t8gui_forest_adapt during commit. */
struct adapt_data
{
  criterion_type type = criterion_type::all;
  int action = 1;                    /**< 1 refine, -1 coarsen (selection and all). */
  std::vector<t8_gloidx_t> elements; /**< Sorted global ids (selection). */
  double center[3] = { 0, 0, 0 };    /**< Sphere center. */
  double radius = 0;                 /**< Sphere radius. */
  bool surface = true;               /**< Sphere: refine elements cut by the surface (true) or inside it. */
  double point[3] = { 0, 0, 0 };     /**< A point on the plane. */
  double normal[3] = { 0, 0, 1 };    /**< Unit plane normal. */
  int target_level = 0;              /**< level_below: refine elements below this level. */
  double probability = 0.5;          /**< random: refinement probability. */
  uint64_t seed = 0;                 /**< random: seed, combined with the global element id. */
  bool coarsen_elsewhere = false;    /**< Geometric criteria: coarsen families that do not match. */
  int max_level = 0;                 /**< Never refine beyond this level. */
  t8_gloidx_t first_gid = 0;         /**< First global leaf id of forest_from on this rank. */
  bool per_point = false;            /**< Evaluate one reference point per call (subelement scheme). */
  std::vector<double> gradient;      /**< gradient: absolute gradient per local leaf of forest_from. */
  double threshold_coarsen = 0;      /**< gradient: coarsen families whose members are all below this. */
  double threshold_refine = 0;       /**< gradient: refine elements above this. */
};

uint64_t
splitmix64 (uint64_t x)
{
  x += 0x9e3779b97f4a7c15ull;
  x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
  x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
  return x ^ (x >> 31);
}

bool
contains (const std::vector<t8_gloidx_t> &sorted, t8_gloidx_t gid)
{
  return std::binary_search (sorted.begin (), sorted.end (), gid);
}

/** Maps sorted global leaf ids of \a with_subelements to the local leaves of \a discarded, the same forest after
 * t8_forest_discard_subelements: the subelements of a transition cell are consecutive leaves starting with child
 * id 0, and all of them stand for one element. Both forests have the same partition, so this is local. */
std::vector<t8_gloidx_t>
map_to_discarded (t8_forest_t with_subelements, t8_forest_t discarded, const std::vector<t8_gloidx_t> &sorted_ids)
{
  const t8_scheme *scheme = t8_forest_get_scheme (with_subelements);
  t8_gloidx_t gid = t8_forest_get_first_local_leaf_element_id (with_subelements);
  t8_gloidx_t element = t8_forest_get_first_local_leaf_element_id (discarded) - 1;
  auto next = std::lower_bound (sorted_ids.begin (), sorted_ids.end (), gid);
  std::vector<t8_gloidx_t> mapped;
  const t8_locidx_t num_trees = t8_forest_get_num_local_trees (with_subelements);
  for (t8_locidx_t itree = 0; itree < num_trees; ++itree) {
    const t8_eclass_t tree_class = t8_forest_get_tree_class (with_subelements, itree);
    const t8_locidx_t num_elements = t8_forest_get_tree_num_leaf_elements (with_subelements, itree);
    for (t8_locidx_t ielem = 0; ielem < num_elements; ++ielem, ++gid) {
      const t8_element_t *leaf = t8_forest_get_leaf_element_in_tree (with_subelements, itree, ielem);
      if (!t8_element_is_subelement (scheme, tree_class, leaf)
          || scheme->element_get_child_id (tree_class, leaf) == 0) {
        ++element;
      }
      if (next != sorted_ids.end () && *next == gid) {
        if (mapped.empty () || mapped.back () != element) {
          mapped.push_back (element);
        }
        ++next;
      }
    }
  }
  return mapped;
}

/** Does the element match a geometric criterion (sphere or plane)? Computes the centroid and half of
 * t8_forest_element_diam (the average corner distance from the centroid) from a single geometry evaluation;
 * the t8code functions evaluate the centroid and every corner in separate calls. */
bool
geometric_match (const adapt_data &data, t8_forest_t forest_from, t8_locidx_t which_tree, const t8_element_t *element)
{
  const t8_eclass_t tree_class = t8_forest_get_tree_class (forest_from, which_tree);
  const t8_element_shape_t shape = t8_forest_get_scheme (forest_from)->element_get_shape (tree_class, element);
  const int num_corners = t8_eclass_num_vertices[shape];
  double ref[T8_ECLASS_MAX_CORNERS + 1][3];
  double out[T8_ECLASS_MAX_CORNERS + 1][3];
  std::memcpy (ref, t8_element_corner_ref_coords[shape], sizeof (double) * 3 * num_corners);
  std::memcpy (ref[num_corners], t8_element_centroid_ref_coords[shape], sizeof (double) * 3);
  if (data.per_point) {
    for (int k = 0; k <= num_corners; ++k) {
      t8_forest_element_from_ref_coords (forest_from, which_tree, element, ref[k], 1, out[k]);
    }
  }
  else {
    t8_forest_element_from_ref_coords (forest_from, which_tree, element, &ref[0][0], num_corners + 1, &out[0][0]);
  }
  const double *centroid = out[num_corners];
  double half_diam = 0;
  for (int k = 0; k < num_corners; ++k) {
    half_diam += t8_dist (out[k], centroid);
  }
  half_diam /= num_corners;
  if (data.type == criterion_type::sphere) {
    const double dist = std::sqrt ((centroid[0] - data.center[0]) * (centroid[0] - data.center[0])
                                   + (centroid[1] - data.center[1]) * (centroid[1] - data.center[1])
                                   + (centroid[2] - data.center[2]) * (centroid[2] - data.center[2]));
    return data.surface ? std::fabs (dist - data.radius) <= half_diam : dist < data.radius;
  }
  const double signed_distance = (centroid[0] - data.point[0]) * data.normal[0]
                                 + (centroid[1] - data.point[1]) * data.normal[1]
                                 + (centroid[2] - data.point[2]) * data.normal[2];
  return std::fabs (signed_distance) <= half_diam;
}

int
adapt_callback (t8_forest_t forest, t8_forest_t forest_from, t8_locidx_t which_tree, const t8_eclass_t tree_class,
                t8_locidx_t lelement_id, const t8_scheme_c *scheme, const int is_family, const int num_elements,
                t8_element_t *elements[])
{
  const adapt_data &data = *static_cast<const adapt_data *> (t8_forest_get_user_data (forest));
  const int level = scheme->element_get_level (tree_class, elements[0]);
  const bool may_refine = level < data.max_level;

  switch (data.type) {
  case criterion_type::selection: {
    const t8_gloidx_t gid = data.first_gid + t8_forest_get_tree_element_offset (forest_from, which_tree) + lelement_id;
    if (!contains (data.elements, gid)) {
      return 0;
    }
    if (data.action == 1) {
      return may_refine ? 1 : 0;
    }
    /* Coarsen only if the whole family is selected. */
    if (!is_family || level == 0) {
      return 0;
    }
    for (int i = 1; i < num_elements; ++i) {
      if (!contains (data.elements, gid + i)) {
        return 0;
      }
    }
    return -1;
  }
  case criterion_type::random: {
    const t8_gloidx_t gid = data.first_gid + t8_forest_get_tree_element_offset (forest_from, which_tree) + lelement_id;
    const double u
      = static_cast<double> (splitmix64 (data.seed ^ splitmix64 (static_cast<uint64_t> (gid))) >> 11) * 0x1.0p-53;
    return (u < data.probability && may_refine) ? 1 : 0;
  }
  case criterion_type::level_below:
    return (level < data.target_level && may_refine) ? 1 : 0;
  case criterion_type::all:
    if (data.action == 1) {
      return may_refine ? 1 : 0;
    }
    return (is_family && level > 0) ? -1 : 0;
  case criterion_type::sphere:
  case criterion_type::plane:
    if (geometric_match (data, forest_from, which_tree, elements[0])) {
      return may_refine ? 1 : 0;
    }
    if (data.coarsen_elsewhere && is_family && level > 0) {
      for (int i = 0; i < num_elements; ++i) {
        if (geometric_match (data, forest_from, which_tree, elements[i])) {
          return 0;
        }
      }
      return -1;
    }
    return 0;
  case criterion_type::gradient: {
    const size_t index
      = static_cast<size_t> (t8_forest_get_tree_element_offset (forest_from, which_tree) + lelement_id);
    if (data.gradient[index] > data.threshold_refine) {
      return may_refine ? 1 : 0;
    }
    if (!is_family || level == 0) {
      return 0;
    }
    for (int i = 0; i < num_elements; ++i) {
      if (!(data.gradient[index + static_cast<size_t> (i)] < data.threshold_coarsen)) {
        return 0;
      }
    }
    return -1;
  }
  }
  return 0;
}

bool
read_vector3 (const t8gui_json &value, double out[3])
{
  if (!value.is_array () || value.size () != 3) {
    return false;
  }
  for (int i = 0; i < 3; ++i) {
    if (!value[i].is_number () || !std::isfinite (value[i].get<double> ())) {
      return false;
    }
    out[i] = value[i].get<double> ();
  }
  return true;
}

/** Maximum refinement level of \a scheme over the tree classes present in the forest/cmesh info. */
int
max_level_for (t8gui_worker &worker, t8gui_scheme_kind kind, const t8gui_json &tree_classes)
{
  const t8_scheme *scheme = worker.scheme (kind);
  int max_level = 64;
  for (int ec = 0; ec < T8_ECLASS_COUNT; ++ec) {
    if (tree_classes.at (ec).get<long long> () > 0) {
      max_level = std::min (max_level, scheme->get_maxlevel (static_cast<t8_eclass_t> (ec)));
    }
  }
  return max_level;
}

/** Partition a forest so that families are not split between processes (required for deterministic
 * coarsening), with a ghost layer if \a ghost. Consumes nothing: takes its own reference of \a from. */
t8_forest_t
partition_for_coarsening (t8_forest_t from, bool ghost)
{
  t8_forest_t forest;
  t8_forest_init (&forest);
  t8_forest_ref (from);
  t8_forest_set_partition (forest, from, 1);
  if (ghost) {
    t8_forest_set_ghost (forest, 1, T8_GHOST_FACES);
  }
  t8_forest_commit (forest);
  return forest;
}

}  // namespace

bool
t8gui_uniform_validate (t8gui_worker &worker, const t8gui_object &cmesh, t8gui_scheme_kind scheme_kind, int level,
                        long long &estimate, std::string &error)
{
  const t8gui_json &tree_classes = cmesh.info.at ("tree_classes");
  const int max_level = max_level_for (worker, scheme_kind, tree_classes);
  if (level < 0 || level > max_level) {
    error = "level must be in [0, " + std::to_string (max_level) + "] for this mesh and scheme";
    return false;
  }
  const t8_scheme *scheme = worker.scheme (scheme_kind);
  long double total = 0;
  for (int ec = 0; ec < T8_ECLASS_COUNT; ++ec) {
    const long long trees = tree_classes.at (ec).get<long long> ();
    if (trees > 0) {
      total += static_cast<long double> (trees)
               * static_cast<long double> (scheme->count_leaves_from_root (static_cast<t8_eclass_t> (ec), level));
    }
  }
  estimate = total > 9.0e18L ? static_cast<long long> (9.0e18) : static_cast<long long> (total);
  if (total > static_cast<long double> (worker.max_elements)) {
    error = "a uniform level " + std::to_string (level) + " forest would have " + std::to_string (estimate)
            + " elements, more than the limit of " + std::to_string (worker.max_elements)
            + " (start the server with a higher --max-elements to allow this)";
    return false;
  }
  return true;
}

t8_forest_t
t8gui_forest_uniform (t8gui_worker &worker, t8_cmesh_t cmesh, t8gui_scheme_kind scheme, int level, bool ghost)
{
  t8_cmesh_ref (cmesh);
  return t8_forest_new_uniform (cmesh, worker.scheme_reference (scheme), level, ghost ? 1 : 0, worker.comm);
}

bool
t8gui_resolves_hanging_nodes (t8gui_worker &worker, const t8gui_json &tree_classes)
{
  const t8_scheme *scheme = worker.scheme (t8gui_scheme_kind::subelement);
  for (size_t c = 0; c < tree_classes.size () && c < T8_ECLASS_COUNT; ++c) {
    if (tree_classes[c].get<long long> () > 0
        && !t8_eclass_scheme_is_subelement (scheme, static_cast<t8_eclass_t> (c))) {
      return false;
    }
  }
  return true;
}

bool
t8gui_adapt_validate (t8gui_worker &worker, const t8gui_object &forest, t8gui_json &args, std::string &error)
{
  if (!args.contains ("criterion") || !args["criterion"].is_object ()) {
    error = "missing criterion";
    return false;
  }
  t8gui_json &criterion = args["criterion"];
  const std::string type = criterion.value ("type", "");
  const int current_max = forest.info.at ("max_level").get<int> ();
  const int scheme_max = max_level_for (worker, forest.scheme, forest.info.at ("tree_classes"));

  const bool recursive = args.value ("recursive", false);
  int max_level = args.contains ("max_level") && args["max_level"].is_number_integer () ? args["max_level"].get<int> ()
                                                                                        : current_max + 1;
  if (max_level < 0 || max_level > scheme_max) {
    error = "max_level must be in [0, " + std::to_string (scheme_max) + "]";
    return false;
  }

  t8gui_json normalized = { { "type", type } };
  bool coarsens = false;
  if (type == "selection") {
    const std::string action = criterion.value ("action", "refine");
    if (action != "refine" && action != "coarsen") {
      error = "selection action must be refine or coarsen";
      return false;
    }
    if (!criterion.contains ("elements") || !criterion["elements"].is_array ()) {
      error = "selection needs an array of element ids";
      return false;
    }
    const long long num_elements = forest.info.at ("num_elements").get<long long> ();
    std::vector<long long> ids;
    ids.reserve (criterion["elements"].size ());
    for (const t8gui_json &id : criterion["elements"]) {
      if (!id.is_number_integer () || id.get<long long> () < 0 || id.get<long long> () >= num_elements) {
        error = "element ids must be integers in [0, " + std::to_string (num_elements) + ")";
        return false;
      }
      ids.push_back (id.get<long long> ());
    }
    std::sort (ids.begin (), ids.end ());
    ids.erase (std::unique (ids.begin (), ids.end ()), ids.end ());
    normalized["action"] = action;
    normalized["elements"] = ids;
    coarsens = action == "coarsen";
  }
  else if (type == "sphere") {
    double center[3];
    if (!read_vector3 (criterion.value ("center", t8gui_json ()), center)) {
      error = "sphere needs a center [x, y, z]";
      return false;
    }
    const double radius = criterion.value ("radius", -1.0);
    if (!(radius > 0)) {
      error = "sphere needs a positive radius";
      return false;
    }
    const std::string region = criterion.value ("region", "surface");
    if (region != "surface" && region != "inside") {
      error = "sphere region must be surface or inside";
      return false;
    }
    normalized["center"] = { center[0], center[1], center[2] };
    normalized["radius"] = radius;
    normalized["region"] = region;
    normalized["coarsen_elsewhere"] = criterion.value ("coarsen_elsewhere", false);
    coarsens = normalized["coarsen_elsewhere"].get<bool> ();
  }
  else if (type == "plane") {
    double point[3], normal[3];
    if (!read_vector3 (criterion.value ("point", t8gui_json ()), point)
        || !read_vector3 (criterion.value ("normal", t8gui_json ()), normal)) {
      error = "plane needs a point and a normal [x, y, z]";
      return false;
    }
    const double length = std::sqrt (normal[0] * normal[0] + normal[1] * normal[1] + normal[2] * normal[2]);
    if (!(length > 0)) {
      error = "plane normal must not be zero";
      return false;
    }
    normalized["point"] = { point[0], point[1], point[2] };
    normalized["normal"] = { normal[0] / length, normal[1] / length, normal[2] / length };
    normalized["coarsen_elsewhere"] = criterion.value ("coarsen_elsewhere", false);
    coarsens = normalized["coarsen_elsewhere"].get<bool> ();
  }
  else if (type == "level_below") {
    const int level = criterion.value ("level", -1);
    if (level < 0 || level > scheme_max) {
      error = "level_below needs a level in [0, " + std::to_string (scheme_max) + "]";
      return false;
    }
    normalized["level"] = level;
    if (!args.contains ("max_level")) {
      max_level = level;
    }
  }
  else if (type == "random") {
    const double probability = criterion.value ("probability", -1.0);
    if (!(probability >= 0 && probability <= 1)) {
      error = "random needs a probability in [0, 1]";
      return false;
    }
    normalized["probability"] = probability;
    normalized["seed"] = criterion.value ("seed", 0);
  }
  else if (type == "all") {
    const std::string action = criterion.value ("action", "refine");
    if (action != "refine" && action != "coarsen") {
      error = "all: action must be refine or coarsen";
      return false;
    }
    normalized["action"] = action;
    coarsens = action == "coarsen";
  }
  else if (type == "gradient") {
    const std::string field = criterion.value ("field", "");
    const auto found = std::find_if (forest.data.begin (), forest.data.end (),
                                     [&field] (const t8gui_element_data &d) { return d.name == field; });
    if (found == forest.data.end ()) {
      error = "the forest has no element data named '" + field + "'";
      return false;
    }
    const std::string value = criterion.value ("value", "component");
    if (value != "component" && value != "magnitude") {
      error = "gradient value must be component or magnitude";
      return false;
    }
    const int component = criterion.value ("component", 0);
    if (component < 0 || component >= found->components) {
      error = "gradient component must be in [0, " + std::to_string (found->components) + ")";
      return false;
    }
    const double threshold_coarsen = criterion.value ("threshold_coarsen", -1.0);
    const double threshold_refine = criterion.value ("threshold_refine", -1.0);
    if (!(threshold_coarsen >= 0 && std::isfinite (threshold_coarsen) && threshold_refine >= 0
          && std::isfinite (threshold_refine))) {
      error = "gradient needs thresholds of at least 0";
      return false;
    }
    if (threshold_coarsen > threshold_refine) {
      error = "the coarsen threshold must not be above the refine threshold";
      return false;
    }
    normalized["field"] = field;
    normalized["value"] = value;
    normalized["component"] = component;
    normalized["threshold_coarsen"] = threshold_coarsen;
    normalized["threshold_refine"] = threshold_refine;
    coarsens = true;
  }
  else {
    error = "unknown criterion '" + type + "'";
    return false;
  }

  if (recursive && (type == "selection" || type == "random")) {
    error = "selection and random criteria can not be applied recursively";
    return false;
  }
  if (recursive && coarsens) {
    error = "coarsening criteria can not be applied recursively";
    return false;
  }
  if (recursive && type != "level_below" && max_level > current_max + 10) {
    error = "recursive refinement is limited to 10 levels beyond the current maximum level";
    return false;
  }
  /* In the subelement scheme, adapting resolves the hanging nodes again unless asked not to, or unless element data
   * has to follow (it can not follow subelements). */
  const bool resolvable = forest.scheme == t8gui_scheme_kind::subelement
                          && t8gui_resolves_hanging_nodes (worker, forest.info.at ("tree_classes"));
  const bool resolve = args.value ("resolve_hanging_nodes", resolvable && forest.data.empty ());
  if (resolve && !resolvable) {
    error = forest.scheme == t8gui_scheme_kind::subelement
              ? "the subelement scheme resolves hanging nodes only in meshes of quadrilaterals and triangles"
              : "hanging nodes can only be resolved in forests built with the subelement scheme";
    return false;
  }
  args["criterion"] = normalized;
  args["recursive"] = recursive;
  args["max_level"] = max_level;
  args["resolve_hanging_nodes"] = resolve;
  args["balance"] = args.value ("balance", false);
  args["partition"] = args.value ("partition", false);
  args["ghost"] = args.value ("ghost", true);
  return true;
}

t8_forest_t
t8gui_forest_adapt (t8gui_worker &worker, const t8gui_object &from_object, const t8gui_json &args,
                    std::vector<t8gui_element_data> &element_data)
{
  const t8gui_json &criterion = args.at ("criterion");
  const std::string type = criterion.at ("type").get<std::string> ();

  adapt_data data;
  data.max_level = args.at ("max_level").get<int> ();
  if (type == "selection") {
    data.type = criterion_type::selection;
    const std::string action = criterion.at ("action").get<std::string> ();
    data.action = action == "refine" ? 1 : -1;
    data.elements = criterion.at ("elements").get<std::vector<t8_gloidx_t>> ();
  }
  else if (type == "sphere") {
    data.type = criterion_type::sphere;
    for (int i = 0; i < 3; ++i) {
      data.center[i] = criterion.at ("center")[i].get<double> ();
    }
    data.radius = criterion.at ("radius").get<double> ();
    data.surface = criterion.at ("region").get<std::string> () == "surface";
    data.coarsen_elsewhere = criterion.at ("coarsen_elsewhere").get<bool> ();
  }
  else if (type == "plane") {
    data.type = criterion_type::plane;
    for (int i = 0; i < 3; ++i) {
      data.point[i] = criterion.at ("point")[i].get<double> ();
      data.normal[i] = criterion.at ("normal")[i].get<double> ();
    }
    data.coarsen_elsewhere = criterion.at ("coarsen_elsewhere").get<bool> ();
  }
  else if (type == "level_below") {
    data.type = criterion_type::level_below;
    data.target_level = criterion.at ("level").get<int> ();
  }
  else if (type == "random") {
    data.type = criterion_type::random;
    data.probability = criterion.at ("probability").get<double> ();
    data.seed = criterion.at ("seed").get<uint64_t> ();
  }
  else if (type == "gradient") {
    data.type = criterion_type::gradient;
    data.threshold_coarsen = criterion.at ("threshold_coarsen").get<double> ();
    data.threshold_refine = criterion.at ("threshold_refine").get<double> ();
  }
  else {
    data.type = criterion_type::all;
    data.action = criterion.at ("action").get<std::string> () == "refine" ? 1 : -1;
  }

  /* Coarsening needs complete families on one process, otherwise the result would depend on the number of
   * processes. Repartition first if the criterion may coarsen. */
  const bool may_coarsen
    = data.action == -1 || data.type == criterion_type::gradient
      || ((data.type == criterion_type::sphere || data.type == criterion_type::plane) && data.coarsen_elsewhere);
  t8_forest_t source = from_object.forest;
  t8_forest_t discarded = nullptr;
  if (from_object.has_subelements) {
    /* Subelements are never refined: go back to the forest of whole elements first. */
    discarded = t8gui_forest_discard_subelements (source);
    if (data.type == criterion_type::selection) {
      data.elements = map_to_discarded (source, discarded, data.elements);
    }
    source = discarded;
  }
  /* Element data follows each step (t8gui_element_data_refusal excludes subelements, so nothing is discarded). */
  const bool carry = !from_object.data.empty ();
  element_data = from_object.data;
  t8_forest_t repartitioned = nullptr;
  if (may_coarsen && worker.size > 1) {
    /* The gradient needs the values of neighbors on other processes. */
    repartitioned = partition_for_coarsening (source, data.type == criterion_type::gradient);
    if (carry) {
      element_data = t8gui_element_data_partition (source, repartitioned, element_data);
    }
    source = repartitioned;
  }
  data.first_gid = t8_forest_get_first_local_leaf_element_id (source);
  if (data.type == criterion_type::gradient) {
    /* t8gui_adapt_validate checked that the field exists. */
    const std::string field = criterion.at ("field").get<std::string> ();
    const auto found = std::find_if (element_data.begin (), element_data.end (),
                                     [&field] (const t8gui_element_data &d) { return d.name == field; });
    data.gradient
      = t8gui_element_data_gradient (source, *found, criterion.at ("value").get<std::string> () == "magnitude",
                                     criterion.at ("component").get<int> ());
  }
  data.per_point = from_object.scheme == t8gui_scheme_kind::subelement;

  t8_forest_t forest;
  t8_forest_init (&forest);
  t8_forest_set_user_data (forest, &data);
  t8_forest_ref (source);
  t8_forest_set_adapt (forest, source, adapt_callback, args.at ("recursive").get<bool> () ? 1 : 0);
  const bool partition = args.at ("partition").get<bool> ();
  const bool ghost = args.at ("ghost").get<bool> ();
  if (carry) {
    /* As t8code's mesh handle (mesh::commit) does with element data: adapt and balance without repartitioning, so
     * the elements stay on the processes of the source for t8_forest_iterate_replace, and partition afterwards. */
    if (args.at ("balance").get<bool> ()) {
      t8_forest_set_balance (forest, nullptr, 1);
    }
    if (ghost && !partition) {
      t8_forest_set_ghost (forest, 1, T8_GHOST_FACES);
    }
    t8_forest_commit (forest);
    t8_forest_set_user_data (forest, nullptr);
    element_data = t8gui_element_data_replace (source, forest, element_data);
    if (partition) {
      t8_forest_t partitioned = t8gui_forest_partition (forest, ghost);
      element_data = t8gui_element_data_partition (forest, partitioned, element_data);
      t8_forest_unref (&forest);
      forest = partitioned;
    }
  }
  else {
    /* As in t8code's mesh handle (mesh::commit), balancing repartitions in each round only if the forest is
     * partitioned as well: t8_forest_commit repartitions the cmesh to match the new forest only for a set partition. */
    if (partition) {
      t8_forest_set_partition (forest, nullptr, 1);
    }
    if (args.at ("balance").get<bool> ()) {
      t8_forest_set_balance (forest, nullptr, partition ? 0 : 1);
    }
    if (ghost) {
      t8_forest_set_ghost (forest, 1, T8_GHOST_FACES);
    }
    t8_forest_commit (forest);
    t8_forest_set_user_data (forest, nullptr);
  }
  if (repartitioned != nullptr) {
    t8_forest_unref (&repartitioned);
  }
  if (discarded != nullptr) {
    t8_forest_unref (&discarded);
  }
  if (args.at ("resolve_hanging_nodes").get<bool> ()) {
    const bool ready = args.at ("balance").get<bool> () && (worker.size == 1 || args.at ("ghost").get<bool> ());
    t8_forest_t resolved = t8gui_forest_remove_hanging_nodes (forest, ready);
    t8_forest_unref (&forest);
    forest = resolved;
  }
  return forest;
}

t8_forest_t
t8gui_forest_partition (t8_forest_t from, bool ghost)
{
  t8_forest_t forest;
  t8_forest_init (&forest);
  t8_forest_ref (from);
  t8_forest_set_partition (forest, from, 1);
  if (ghost) {
    t8_forest_set_ghost (forest, 1, T8_GHOST_FACES);
  }
  t8_forest_commit (forest);
  return forest;
}

t8_forest_t
t8gui_forest_balance (t8_forest_t from, bool ghost)
{
  t8_forest_t forest;
  t8_forest_init (&forest);
  t8_forest_ref (from);
  /* Without a partition, balancing does not repartition (see t8gui_forest_adapt). */
  t8_forest_set_balance (forest, from, 1);
  if (ghost) {
    t8_forest_set_ghost (forest, 1, T8_GHOST_FACES);
  }
  t8_forest_commit (forest);
  return forest;
}

t8_forest_t
t8gui_forest_remove_hanging_nodes (t8_forest_t from, bool balanced)
{
  /* The subelement transition looks at face neighbors: it needs a balanced forest with a ghost layer. */
  t8_forest_t source = balanced ? (t8_forest_ref (from), from) : t8gui_forest_balance (from, true);
  return t8_forest_remove_hanging_nodes (source);
}

t8_forest_t
t8gui_forest_discard_subelements (t8_forest_t from)
{
  t8_forest_ref (from);
  return t8_forest_discard_subelements (from);
}

bool
t8gui_cmesh_partition_validate (t8gui_worker &worker, const t8gui_object &cmesh, t8gui_json &args, std::string &error)
{
  const std::string mode = args.value ("mode", "uniform");
  if (mode == "uniform") {
    t8gui_scheme_kind scheme;
    if (!t8gui_scheme_from_name (args.value ("scheme", "default"), scheme)) {
      error = "scheme must be default, standalone or subelement";
      return false;
    }
    const t8gui_json level = args.value ("level", t8gui_json (0));
    const int max_level = max_level_for (worker, scheme, cmesh.info.at ("tree_classes"));
    if (!level.is_number_integer () || level.get<long long> () < 0 || level.get<long long> () > max_level) {
      error = "level must be an integer in [0, " + std::to_string (max_level) + "] for this mesh and scheme";
      return false;
    }
    args["mode"] = mode;
    args["scheme"] = t8gui_scheme_name (scheme);
    args["level"] = level;
    args.erase ("first_trees");
    return true;
  }
  if (mode != "ranges") {
    error = "mode must be uniform or ranges";
    return false;
  }
  if (!args.contains ("first_trees") || !args["first_trees"].is_array ()) {
    error = "ranges need 'first_trees', the first tree of each process";
    return false;
  }
  const t8gui_json &first_trees = args["first_trees"];
  if (first_trees.size () != static_cast<size_t> (worker.size)) {
    error = "the ranges give the first tree of " + std::to_string (first_trees.size ())
            + " processes, but t8code runs on " + std::to_string (worker.size)
            + "; partition the cmesh again for this number of processes";
    return false;
  }
  const long long num_trees = cmesh.info.at ("num_trees").get<long long> ();
  long long previous = 0;
  for (size_t p = 0; p < first_trees.size (); ++p) {
    const t8gui_json &first = first_trees[p];
    if (!first.is_number_integer () || first.get<long long> () < previous || first.get<long long> () > num_trees
        || (p == 0 && first.get<long long> () != 0)) {
      error = "the first trees must start at 0, must not decrease and must be at most " + std::to_string (num_trees)
              + " (the number of trees); process " + std::to_string (p) + " breaks this";
      return false;
    }
    previous = first.get<long long> ();
  }
  args["mode"] = mode;
  args.erase ("level");
  args.erase ("scheme");
  return true;
}

t8_cmesh_t
t8gui_cmesh_partition (t8gui_worker &worker, t8_cmesh_t from, const t8gui_json &args)
{
  t8_cmesh_t cmesh;
  t8_cmesh_init (&cmesh);
  /* t8_cmesh_commit drops a reference of the cmesh it derives from. */
  t8_cmesh_ref (from);
  t8_cmesh_set_derive (cmesh, from);
  if (args.at ("mode") == "uniform") {
    t8gui_scheme_kind scheme;
    t8gui_scheme_from_name (args.at ("scheme").get<std::string> (), scheme);
    t8_cmesh_set_partition_uniform (cmesh, args.at ("level").get<int> (), worker.scheme_reference (scheme));
  }
  else {
    /* The offsets live in shared memory; set it up as t8code does for its own offsets. */
    t8_shmem_init (worker.comm);
    t8_shmem_set_type (worker.comm, T8_SHMEM_BEST_TYPE);
    t8_shmem_array_t offsets = t8_cmesh_alloc_offsets (worker.size, worker.comm);
    if (t8_shmem_array_start_writing (offsets)) {
      const t8gui_json &first_trees = args.at ("first_trees");
      for (int p = 0; p < worker.size; ++p) {
        t8_shmem_array_set_gloidx (offsets, p, first_trees.at (p).get<t8_gloidx_t> ());
      }
      t8_shmem_array_set_gloidx (offsets, worker.size, t8_cmesh_get_num_trees (from));
    }
    t8_shmem_array_end_writing (offsets);
    t8_cmesh_set_partition_offsets (cmesh, offsets);
  }
  t8_cmesh_commit (cmesh, worker.comm);
  return cmesh;
}
