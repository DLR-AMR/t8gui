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

#include "t8gui_element_data.hxx"
#include "t8gui_params.hxx"
#include "t8gui_python.hxx"

#include <t8_forest/t8_forest_geometrical.h>
#include <t8_forest/t8_forest_iterate.h>
#include <t8_forest/t8_forest_partition.h>
#include <t8_vector/t8_vec.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numbers>

namespace
{

/** Values beyond this are refused as parameters (they would only overflow). */
constexpr double big = 1e12;

struct kind_spec
{
  const char *id;
  const char *label;
  const char *description;
  std::vector<t8gui_param_spec> params;
  /** A vector with one component per dimension of the forest, which the GUI can draw as arrows; else a scalar (or,
   * for Python, as many components as the user chooses). */
  bool vector = false;
  /** The lowest dimension of a forest the kind is defined for. */
  int min_dim = 0;
};

/** The parameters of a center, of which the Gaussian is a quarter of the unit cube wide. */
std::vector<t8gui_param_spec>
center_params (bool with_z)
{
  std::vector<t8gui_param_spec> params = { t8gui_real_param ("center_x", "Center x", 0.5, -big, big),
                                           t8gui_real_param ("center_y", "Center y", 0.5, -big, big) };
  if (with_z) {
    params.push_back (t8gui_real_param ("center_z", "Center z", 0.5, -big, big));
  }
  return params;
}

/** \a first followed by \a rest. */
std::vector<t8gui_param_spec>
concat (std::vector<t8gui_param_spec> first, const std::vector<t8gui_param_spec> &rest)
{
  first.insert (first.end (), rest.begin (), rest.end ());
  return first;
}

const std::vector<t8gui_param_spec> gaussian_params = { t8gui_real_param ("width", "Width", 0.25, 1e-12, big),
                                                        t8gui_real_param ("amplitude", "Amplitude", 1, -big, big) };

const std::vector<kind_spec> &
kinds ()
{
  static const std::vector<kind_spec> list = {
    { "constant",
      "Constant",
      "The same value on every element.",
      { t8gui_real_param ("value", "Value", 1, -big, big) } },
    { "linear",
      "Linear",
      "a x + b y + c z + d of the element center.",
      { t8gui_real_param ("a", "a", 1, -big, big), t8gui_real_param ("b", "b", 0, -big, big),
        t8gui_real_param ("c", "c", 0, -big, big), t8gui_real_param ("d", "d", 0, -big, big) } },
    { "gaussian", "Gaussian",
      "amplitude exp (-r² / (2 width²)), where r is the distance of the element center from the center.",
      concat (center_params (true), gaussian_params) },
    { "sine",
      "Sine wave",
      "amplitude sin (2π (fx x + fy y + fz z) + phase) of the element center: fx waves per unit length along x, and "
      "so on. The phase is in radians.",
      { t8gui_real_param ("frequency_x", "Frequency x", 2, -big, big),
        t8gui_real_param ("frequency_y", "Frequency y", 0, -big, big),
        t8gui_real_param ("frequency_z", "Frequency z", 0, -big, big),
        t8gui_real_param ("amplitude", "Amplitude", 1, -big, big),
        t8gui_real_param ("phase", "Phase", 0, -big, big) } },
    { "constant_vector",
      "Constant vector",
      "The same vector (x, y, z) on every element.",
      { t8gui_real_param ("x", "x", 1, -big, big), t8gui_real_param ("y", "y", 0, -big, big),
        t8gui_real_param ("z", "z", 0, -big, big) },
      true,
      1 },
    { "vortex", "Vortex",
      "strength (-(y - center y), x - center x, 0) of the element center: a rotation about the z axis through the "
      "center.",
      concat (center_params (false), { t8gui_real_param ("strength", "Strength", 1, -big, big) }), true, 2 },
    { "source", "Radial source",
      "strength (x - center) of the element center: away from the center, or towards it for a negative strength.",
      concat (center_params (true), { t8gui_real_param ("strength", "Strength", 1, -big, big) }), true, 1 },
    { "gaussian_gradient", "Gaussian gradient",
      "The gradient of the Gaussian amplitude exp (-r² / (2 width²)) at the element center: -amplitude (x - center) / "
      "width² exp (-r² / (2 width²)).",
      concat (center_params (true), gaussian_params), true, 1 },
    { "python",
      "Custom (Python function)",
      "Python functions compute the value of every element from its center, level, id and shape.",
      { t8gui_int_param ("components", "Components", 1, 1, 16),
        t8gui_text_param ("setup", "Setup", t8gui_python_setup_template),
        t8gui_text_param ("element", "Element callback", t8gui_python_element_template) } },
  };
  return list;
}

const kind_spec *
find_kind (const std::string &id)
{
  for (const kind_spec &spec : kinds ()) {
    if (id == spec.id) {
      return &spec;
    }
  }
  return nullptr;
}

/** Center, level, global id and shape of every local leaf, in leaf order. */
t8gui_python_elements
local_elements (t8_forest_t forest)
{
  t8gui_python_elements elements;
  const size_t num_local = static_cast<size_t> (t8_forest_get_local_num_leaf_elements (forest));
  elements.centers.reserve (3 * num_local);
  elements.levels.reserve (num_local);
  elements.ids.reserve (num_local);
  elements.shapes.reserve (num_local);
  const t8_scheme *scheme = t8_forest_get_scheme (forest);
  const t8_gloidx_t first = t8_forest_get_first_local_leaf_element_id (forest);
  const t8_locidx_t num_trees = t8_forest_get_num_local_trees (forest);
  for (t8_locidx_t itree = 0; itree < num_trees; ++itree) {
    const t8_eclass_t tree_class = t8_forest_get_tree_class (forest, itree);
    const t8_locidx_t offset = t8_forest_get_tree_element_offset (forest, itree);
    const t8_locidx_t num_elements = t8_forest_get_tree_num_leaf_elements (forest, itree);
    for (t8_locidx_t ielem = 0; ielem < num_elements; ++ielem) {
      const t8_element_t *element = t8_forest_get_leaf_element_in_tree (forest, itree, ielem);
      double center[3];
      t8_forest_element_centroid (forest, itree, element, center);
      elements.centers.insert (elements.centers.end (), center, center + 3);
      elements.levels.push_back (scheme->element_get_level (tree_class, element));
      elements.ids.push_back (first + offset + ielem);
      elements.shapes.push_back (static_cast<uint8_t> (scheme->element_get_shape (tree_class, element)));
    }
  }
  return elements;
}

/** The fields of \a forest_old and the new fields of \a forest_new, for the replace callback. */
struct replace_context
{
  const std::vector<t8gui_element_data> *from;
  std::vector<t8gui_element_data> *to;
};

void
replace_callback (t8_forest_t forest_old, t8_forest_t forest_new, t8_locidx_t which_tree, const t8_eclass_t,
                  const t8_scheme_c *, const int refine, const int num_outgoing, const t8_locidx_t first_outgoing,
                  const int num_incoming, const t8_locidx_t first_incoming)
{
  const replace_context &context = *static_cast<const replace_context *> (t8_forest_get_user_data (forest_new));
  /* The indices are local to the tree. */
  const size_t old_index
    = static_cast<size_t> (t8_forest_get_tree_element_offset (forest_old, which_tree) + first_outgoing);
  const size_t new_index
    = static_cast<size_t> (t8_forest_get_tree_element_offset (forest_new, which_tree) + first_incoming);
  for (size_t f = 0; f < context.from->size (); ++f) {
    const size_t m = static_cast<size_t> ((*context.from)[f].components);
    const double *in = (*context.from)[f].values.data () + m * old_index;
    double *out = (*context.to)[f].values.data () + m * new_index;
    if (refine == -1) {
      /* A family becomes its parent: the mean of the family. */
      for (size_t c = 0; c < m; ++c) {
        double sum = 0;
        for (int k = 0; k < num_outgoing; ++k) {
          sum += in[k * m + c];
        }
        out[c] = sum / num_outgoing;
      }
      continue;
    }
    /* Unchanged, or refined into its children: the children take the value of their parent. */
    for (int k = 0; k < num_incoming; ++k) {
      std::copy_n (in, m, out + k * m);
    }
  }
}

/** Empty fields with the names of \a data, sized for the local leaves of \a forest. */
std::vector<t8gui_element_data>
empty_like (const std::vector<t8gui_element_data> &data, t8_forest_t forest)
{
  const size_t num_local = static_cast<size_t> (t8_forest_get_local_num_leaf_elements (forest));
  std::vector<t8gui_element_data> result;
  for (const t8gui_element_data &field : data) {
    result.push_back ({ field.name, field.components,
                        std::vector<double> (num_local * static_cast<size_t> (field.components)), field.generator });
  }
  return result;
}

}  // namespace

t8gui_json
t8gui_element_data_catalog ()
{
  t8gui_json catalog = t8gui_json::array ();
  for (const kind_spec &spec : kinds ()) {
    t8gui_json entry = { { "id", spec.id },
                         { "label", spec.label },
                         { "description", spec.description },
                         { "params", t8gui_params_describe (spec.params) },
                         { "vector", spec.vector },
                         { "min_dim", spec.min_dim } };
    if (spec.id == std::string ("python")) {
      entry["examples"] = t8gui_json::array ();
      for (const t8gui_python_example &example : t8gui_python_examples ()) {
        entry["examples"].push_back ({ { "label", example.label },
                                       { "components", example.components },
                                       { "setup", example.setup },
                                       { "element", example.element } });
      }
    }
    catalog.push_back (entry);
  }
  return catalog;
}

bool
t8gui_element_data_validate (const t8gui_worker &worker, const t8gui_object &forest, t8gui_json &args,
                             std::string &error)
{
  const kind_spec *spec = find_kind (args.value ("kind", ""));
  if (spec == nullptr) {
    error = "unknown kind of element data '" + args.value ("kind", "") + "'";
    return false;
  }
  if (spec->id == std::string ("python") && worker.python.empty ()) {
    error = "Python is switched off (t8gui was started with --no-python)";
    return false;
  }
  if (t8_forest_get_dimension (forest.forest) < spec->min_dim) {
    error = std::string (spec->label) + " needs a forest of dimension " + std::to_string (spec->min_dim) + " or more";
    return false;
  }
  const std::string name = args.value ("name", spec->label);
  if (name.empty () || name.size () > 200) {
    error = "the name of the element data must have 1 to 200 characters";
    return false;
  }
  t8gui_json params = args.value ("params", t8gui_json::object ());
  if (!t8gui_params_validate (spec->params, params, error)) {
    return false;
  }
  args["name"] = name;
  args["params"] = params;
  return true;
}

bool
t8gui_element_data_compute (const t8gui_worker &worker, const t8gui_object &forest, const t8gui_json &args,
                            t8gui_element_data &field, std::string &error)
{
  const std::string kind = args.at ("kind").get<std::string> ();
  const t8gui_json &p = args.at ("params");
  field.name = args.at ("name").get<std::string> ();
  field.generator = { { "kind", kind }, { "params", p } };
  const t8gui_python_elements elements = local_elements (forest.forest);
  const size_t count = elements.levels.size ();
  if (kind == "python") {
    field.components = p.at ("components").get<int> ();
    return t8gui_python_run (worker.python, p.at ("setup").get<std::string> (), p.at ("element").get<std::string> (),
                             field.components, elements, field.values, error);
  }
  const auto param = [&p] (const char *name) { return p.value (name, 0.0); };
  field.components = find_kind (kind)->vector ? t8_forest_get_dimension (forest.forest) : 1;
  const size_t m = static_cast<size_t> (field.components);
  const double center[3] = { param ("center_x"), param ("center_y"), param ("center_z") };
  const double width = param ("width");
  const auto gaussian = [&] (double r2) { return param ("amplitude") * std::exp (-r2 / (2 * width * width)); };
  field.values.resize (m * count);
  for (size_t i = 0; i < count; ++i) {
    const double *x = &elements.centers[3 * i];
    const double d[3] = { x[0] - center[0], x[1] - center[1], x[2] - center[2] };
    const double r2 = d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
    /* A vector keeps its first m components. */
    double v[3] = {};
    if (kind == "constant") {
      v[0] = param ("value");
    }
    else if (kind == "linear") {
      v[0] = param ("a") * x[0] + param ("b") * x[1] + param ("c") * x[2] + param ("d");
    }
    else if (kind == "gaussian") {
      v[0] = gaussian (r2);
    }
    else if (kind == "gaussian_gradient") {
      for (int c = 0; c < 3; ++c) {
        v[c] = -gaussian (r2) * d[c] / (width * width);
      }
    }
    else if (kind == "sine") {
      const double phase = param ("frequency_x") * x[0] + param ("frequency_y") * x[1] + param ("frequency_z") * x[2];
      v[0] = param ("amplitude") * std::sin (2 * std::numbers::pi * phase + param ("phase"));
    }
    else if (kind == "constant_vector") {
      v[0] = param ("x");
      v[1] = param ("y");
      v[2] = param ("z");
    }
    else if (kind == "vortex") {
      v[0] = -param ("strength") * d[1];
      v[1] = param ("strength") * d[0];
    }
    else {
      for (int c = 0; c < 3; ++c) {
        v[c] = param ("strength") * d[c];
      }
    }
    std::copy_n (v, m, field.values.begin () + static_cast<std::ptrdiff_t> (m * i));
  }
  return true;
}

void
t8gui_element_data_set (t8gui_object &forest, t8gui_element_data &&field)
{
  const auto same = std::find_if (forest.data.begin (), forest.data.end (),
                                  [&field] (const t8gui_element_data &other) { return other.name == field.name; });
  if (same != forest.data.end ()) {
    *same = std::move (field);
  }
  else {
    forest.data.push_back (std::move (field));
  }
  ++forest.data_revision;
}

bool
t8gui_element_data_remove (t8gui_object &forest, const std::string &name)
{
  const auto same = std::find_if (forest.data.begin (), forest.data.end (),
                                  [&name] (const t8gui_element_data &other) { return other.name == name; });
  if (same == forest.data.end ()) {
    return false;
  }
  forest.data.erase (same);
  ++forest.data_revision;
  return true;
}

t8gui_json
t8gui_element_data_info (const t8gui_worker &worker, const t8gui_object &forest)
{
  /* The minima and the negated maxima of all components of all fields, reduced at once. */
  std::vector<double> local;
  for (const t8gui_element_data &field : forest.data) {
    const size_t m = static_cast<size_t> (field.components);
    std::vector<double> lo (m, std::numeric_limits<double>::infinity ());
    std::vector<double> neg_hi (m, std::numeric_limits<double>::infinity ());
    for (size_t i = 0; i < field.values.size (); ++i) {
      const double v = field.values[i];
      if (std::isfinite (v)) {
        lo[i % m] = std::min (lo[i % m], v);
        neg_hi[i % m] = std::min (neg_hi[i % m], -v);
      }
    }
    local.insert (local.end (), lo.begin (), lo.end ());
    local.insert (local.end (), neg_hi.begin (), neg_hi.end ());
  }
  std::vector<double> global (local.size ());
  if (!local.empty ()) {
    const int mpiret = sc_MPI_Allreduce (local.data (), global.data (), static_cast<int> (local.size ()), sc_MPI_DOUBLE,
                                         sc_MPI_MIN, worker.ctrl);
    SC_CHECK_MPI (mpiret);
  }
  t8gui_json info = t8gui_json::array ();
  size_t position = 0;
  for (const t8gui_element_data &field : forest.data) {
    const size_t m = static_cast<size_t> (field.components);
    t8gui_json range = t8gui_json::array ();
    for (size_t c = 0; c < m; ++c) {
      const double lo = global[position + c];
      const double hi = -global[position + m + c];
      range.push_back (std::isfinite (lo) ? t8gui_json ({ lo, hi }) : t8gui_json ());
    }
    position += 2 * m;
    info.push_back ({ { "name", field.name },
                      { "components", field.components },
                      { "range", range },
                      { "generator", field.generator } });
  }
  return info;
}

std::string
t8gui_element_data_refusal (const t8gui_object &forest, const std::string &cmd, const t8gui_json &args)
{
  if (forest.data.empty ()) {
    return "";
  }
  std::string operation;
  if (cmd == "forest.adapt") {
    if (forest.has_subelements) {
      operation = "the adaptation of a forest with subelements";
    }
    else if (args.at ("recursive").get<bool> ()) {
      operation = "recursive adaptation";
    }
    else if (args.at ("balance").get<bool> () && !forest.balanced) {
      operation = "balancing a forest that is not balanced yet";
    }
    else if (args.at ("resolve_hanging_nodes").get<bool> ()) {
      operation = "the resolution of hanging nodes";
    }
  }
  else if (cmd == "forest.balance" && !forest.balanced) {
    operation = "balancing a forest that is not balanced yet";
  }
  else if (cmd == "forest.remove_hanging_nodes") {
    operation = "the resolution of hanging nodes";
  }
  else if (cmd == "forest.discard_subelements") {
    operation = "the removal of subelements";
  }
  if (operation.empty ()) {
    return "";
  }
  return "t8code carries element data only between elements that are equal, children or parents of each other "
         "(t8_forest_iterate_replace), so element data can not follow "
         + operation + "; remove the element data first";
}

std::vector<t8gui_element_data>
t8gui_element_data_replace (t8_forest_t from, t8_forest_t to, const std::vector<t8gui_element_data> &data)
{
  if (data.empty ()) {
    return {};
  }
  std::vector<t8gui_element_data> result = empty_like (data, to);
  replace_context context { &data, &result };
  void *previous = t8_forest_get_user_data (to);
  t8_forest_set_user_data (to, &context);
  t8_forest_iterate_replace (to, from, replace_callback);
  t8_forest_set_user_data (to, previous);
  return result;
}

std::vector<t8gui_element_data>
t8gui_element_data_partition (t8_forest_t from, t8_forest_t to, const std::vector<t8gui_element_data> &data)
{
  if (data.empty ()) {
    return {};
  }
  std::vector<t8gui_element_data> result = empty_like (data, to);
  for (size_t f = 0; f < data.size (); ++f) {
    const size_t size = sizeof (double) * static_cast<size_t> (data[f].components);
    sc_array_t in, out;
    sc_array_init_data (&in, const_cast<double *> (data[f].values.data ()), size,
                        static_cast<size_t> (t8_forest_get_local_num_leaf_elements (from)));
    sc_array_init_data (&out, result[f].values.data (), size,
                        static_cast<size_t> (t8_forest_get_local_num_leaf_elements (to)));
    t8_forest_partition_data (from, to, &in, &out);
  }
  return result;
}

std::vector<double>
t8gui_element_data_ghosts (t8_forest_t forest, const t8gui_element_data &field)
{
  const size_t m = static_cast<size_t> (field.components);
  const size_t num_local = static_cast<size_t> (t8_forest_get_local_num_leaf_elements (forest));
  const size_t num_ghosts = static_cast<size_t> (t8_forest_get_num_ghosts (forest));
  /* t8code reads the local values and writes the ghost values behind them. */
  std::vector<double> values (field.values);
  values.resize (m * (num_local + num_ghosts));
  sc_array_t array;
  sc_array_init_data (&array, values.data (), sizeof (double) * m, num_local + num_ghosts);
  t8_forest_ghost_exchange_data (forest, &array);
  return std::vector<double> (values.begin () + static_cast<std::ptrdiff_t> (m * num_local), values.end ());
}

std::vector<double>
t8gui_element_data_gradient (t8_forest_t forest, const t8gui_element_data &field, bool magnitude, int component)
{
  const size_t m = static_cast<size_t> (field.components);
  const t8_locidx_t num_local = t8_forest_get_local_num_leaf_elements (forest);
  t8gui_element_data value;
  value.name = field.name;
  t8gui_element_data centroids;
  centroids.name = "centroids";
  centroids.components = 3;
  value.values.reserve (static_cast<size_t> (num_local));
  centroids.values.resize (3 * static_cast<size_t> (num_local));
  const t8_locidx_t num_trees = t8_forest_get_num_local_trees (forest);
  for (t8_locidx_t itree = 0, index = 0; itree < num_trees; ++itree) {
    const t8_locidx_t num_elements = t8_forest_get_tree_num_leaf_elements (forest, itree);
    for (t8_locidx_t ielem = 0; ielem < num_elements; ++ielem, ++index) {
      const double *u = &field.values[m * static_cast<size_t> (index)];
      double v = u[component];
      if (magnitude) {
        v = 0;
        for (size_t c = 0; c < m; ++c) {
          v += u[c] * u[c];
        }
        v = std::sqrt (v);
      }
      value.values.push_back (v);
      t8_forest_element_centroid (forest, itree, t8_forest_get_leaf_element_in_tree (forest, itree, ielem),
                                  &centroids.values[3 * static_cast<size_t> (index)]);
    }
  }
  /* Neighbors on other processes are ghosts: their centroids come along with their values. */
  const std::vector<double> ghost_values = t8gui_element_data_ghosts (forest, value);
  const std::vector<double> ghost_centroids = t8gui_element_data_ghosts (forest, centroids);

  const t8_scheme *scheme = t8_forest_get_scheme (forest);
  std::vector<double> gradient (static_cast<size_t> (num_local), 0.0);
  for (t8_locidx_t itree = 0, index = 0; itree < num_trees; ++itree) {
    const t8_eclass_t tree_class = t8_forest_get_tree_class (forest, itree);
    const t8_locidx_t num_elements = t8_forest_get_tree_num_leaf_elements (forest, itree);
    for (t8_locidx_t ielem = 0; ielem < num_elements; ++ielem, ++index) {
      const t8_element_t *element = t8_forest_get_leaf_element_in_tree (forest, itree, ielem);
      const double *x = &centroids.values[3 * static_cast<size_t> (index)];
      const double u = value.values[static_cast<size_t> (index)];
      double max_quotient = 0;
      const int num_faces = scheme->element_get_num_faces (tree_class, element);
      for (int face = 0; face < num_faces; ++face) {
        const t8_element_t **neighbor_leaves = nullptr;
        int *dual_faces = nullptr;
        int num_neighbors = 0;
        t8_locidx_t *element_indices = nullptr;
        t8_eclass_t neighbor_class;
        t8_forest_leaf_face_neighbors (forest, itree, element, &neighbor_leaves, face, &dual_faces, &num_neighbors,
                                       &element_indices, &neighbor_class);
        for (int n = 0; n < num_neighbors; ++n) {
          const t8_locidx_t neighbor = element_indices[n];
          const bool ghost = neighbor >= num_local;
          const size_t k = static_cast<size_t> (ghost ? neighbor - num_local : neighbor);
          const double u_n = ghost ? ghost_values[k] : value.values[k];
          const double *x_n = ghost ? &ghost_centroids[3 * k] : &centroids.values[3 * k];
          const double distance = t8_dist (x, x_n);
          if (distance > 0) {
            max_quotient = std::max (max_quotient, std::fabs (u_n - u) / distance);
          }
        }
        if (num_neighbors > 0) {
          T8_FREE (neighbor_leaves);
          T8_FREE (dual_faces);
          T8_FREE (element_indices);
        }
      }
      gradient[static_cast<size_t> (index)] = max_quotient;
    }
  }
  return gradient;
}
