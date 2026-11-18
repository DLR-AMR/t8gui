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

#include "t8gui_commands.hxx"
#include "t8gui_element_data.hxx"
#include "t8gui_extract.hxx"
#include "t8gui_forest_ops.hxx"
#include "t8gui_info.hxx"
#include "t8gui_mpi_utils.hxx"
#include "t8gui_python.hxx"
#include "t8gui_sources.hxx"

#include <t8_forest/t8_forest_io.h>
#include <t8_misc/t8_version.h>
#include <t8_vtk/t8_vtk_writer.h>
#include <p4est_base.h>

#if T8_ENABLE_VTK
#include <vtkVersion.h>
#endif
#if T8_ENABLE_OCC
#include <Standard_Version.hxx>
#endif

/* The version of a library that t8code links privately: its headers are not available here. */
#ifndef T8GUI_EIGEN_VERSION
#define T8GUI_EIGEN_VERSION "installed with t8code"
#endif
#ifndef T8GUI_GMSH_VERSION
#define T8GUI_GMSH_VERSION "installed with t8code"
#endif

#include <algorithm>
#include <cstdio>
#include <list>
#include <set>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

namespace
{

bool
ends_with (const std::string &text, const std::string &suffix)
{
  return text.size () >= suffix.size () && text.compare (text.size () - suffix.size (), suffix.size (), suffix) == 0;
}

std::string
basename_of (const std::string &path)
{
  const size_t slash = path.find_last_of ('/');
  return slash == std::string::npos ? path : path.substr (slash + 1);
}

bool
readable_file (const std::string &path)
{
  struct stat st;
  return stat (path.c_str (), &st) == 0 && S_ISREG (st.st_mode) && access (path.c_str (), R_OK) == 0;
}

std::string
t8code_version ()
{
  std::string version = t8_get_version_number ();
  const std::string point = t8_get_version_point_string ();
  if (!point.empty () && point != "0") {
    version += "-" + point;
  }
  return version;
}

/** The libraries this worker is linked against, with the versions it was built with, for the About dialog. */
t8gui_json
linked_libraries ()
{
  char mpi_version[MPI_MAX_LIBRARY_VERSION_STRING] = "";
  int mpi_length = 0;
  MPI_Get_library_version (mpi_version, &mpi_length);
  std::string mpi (mpi_version);
  mpi = mpi.substr (0, mpi.find ('\n'));
  t8gui_json libraries = t8gui_json::array ();
  libraries.push_back (
    { { "name", "t8code" }, { "version", t8code_version () }, { "url", "https://github.com/DLR-AMR/t8code" } });
  libraries.push_back (
    { { "name", "libsc" }, { "version", sc_version () }, { "url", "https://github.com/cburstedde/libsc" } });
  libraries.push_back (
    { { "name", "p4est" }, { "version", p4est_version () }, { "url", "https://github.com/cburstedde/p4est" } });
  libraries.push_back ({ { "name", "MPI" }, { "version", mpi }, { "url", "" } });
#if T8_ENABLE_VTK
  libraries.push_back (
    { { "name", "VTK" }, { "version", vtkVersion::GetVTKVersion () }, { "url", "https://vtk.org" } });
#endif
#if T8_ENABLE_OCC
  libraries.push_back (
    { { "name", "OpenCASCADE" }, { "version", OCC_VERSION_STRING }, { "url", "https://dev.opencascade.org" } });
#endif
#if T8_ENABLE_EIGEN
  libraries.push_back (
    { { "name", "Eigen" }, { "version", T8GUI_EIGEN_VERSION }, { "url", "https://libeigen.gitlab.io" } });
#endif
#if T8_ENABLE_GMSH
  libraries.push_back ({ { "name", "Gmsh" }, { "version", T8GUI_GMSH_VERSION }, { "url", "https://gmsh.info" } });
#endif
  return libraries;
}

struct log_level_entry
{
  const char *name;
  int priority;
};

constexpr log_level_entry log_levels[] = { { "debug", SC_LP_DEBUG },
                                           { "verbose", SC_LP_VERBOSE },
                                           { "info", SC_LP_INFO },
                                           { "statistics", SC_LP_STATISTICS },
                                           { "production", SC_LP_PRODUCTION },
                                           { "essential", SC_LP_ESSENTIAL },
                                           { "error", SC_LP_ERROR } };

/** Helper for validation: fetch an object by id from the arguments and check its kind. */
t8gui_object *
lookup (t8gui_worker &worker, const t8gui_json &args, const char *key, int kind, std::string &error)
{
  if (!args.contains (key) || !args[key].is_number_integer ()) {
    error = std::string ("argument '") + key + "' must be an object id";
    return nullptr;
  }
  t8gui_object *object = worker.find (args[key].get<int> ());
  if (object == nullptr) {
    error = "no object with id " + std::to_string (args[key].get<int> ());
    return nullptr;
  }
  if (kind == 0 && object->kind != t8gui_object_kind::cmesh) {
    error = "object " + std::to_string (object->id) + " is not a cmesh";
    return nullptr;
  }
  if (kind == 1 && object->kind != t8gui_object_kind::forest) {
    error = "object " + std::to_string (object->id) + " is not a forest";
    return nullptr;
  }
  return object;
}

/** The ids of an object and all objects derived from it, children before parents. */
std::vector<int>
with_descendants (const t8gui_worker &worker, int id)
{
  std::vector<int> result = { id };
  for (size_t i = 0; i < result.size (); ++i) {
    for (const auto &[other_id, other] : worker.objects) {
      if (other.parent == result[i]) {
        result.push_back (other_id);
      }
    }
  }
  std::sort (result.begin (), result.end (), std::greater<int> ());
  return result;
}

t8gui_json
hello (t8gui_worker &worker)
{
  long long pid = getpid ();
  std::vector<long long> pids (worker.size);
  const int mpiret
    = sc_MPI_Allgather (&pid, 1, sc_MPI_LONG_LONG_INT, pids.data (), 1, sc_MPI_LONG_LONG_INT, worker.ctrl);
  SC_CHECK_MPI (mpiret);
  char hostname[256] = "";
  gethostname (hostname, sizeof (hostname) - 1);
  t8gui_json levels = t8gui_json::array ();
  for (const log_level_entry &entry : log_levels) {
    levels.push_back (entry.name);
  }
  return { { "protocol", 1 },
           { "t8gui_version", T8GUI_VERSION },
           { "t8code_version", t8code_version () },
           { "t8code_debug", t8gui_t8code_debug },
           { "libraries", linked_libraries () },
           { "mpi_size", worker.size },
           { "pids", pids },
           { "hostname", hostname },
           { "max_elements", worker.max_elements },
           { "capabilities",
             { { "vtk", t8gui_have_vtk () },
               { "occ", t8gui_have_occ () },
               { "eigen", t8gui_have_eigen () },
               { "gmsh", t8gui_have_gmsh () },
               { "subelements", true },
               /* Only rank 0 replies; the other ranks need not start Python. */
               { "python", worker.rank == 0 ? t8gui_python_info (worker.python) : t8gui_json () } } },
           { "schemes", { "default", "standalone", "subelement" } },
           { "log_levels", levels },
           { "examples", t8gui_example_catalog () },
           { "cmesh_options", t8gui_cmesh_option_catalog () },
           { "element_data", t8gui_element_data_catalog () },
           { "p4est", t8gui_p4est_catalog () } };
}

/** Store a new cmesh object, derived from the object \a parent (-1 for a source), and return its metadata. */
t8gui_json
add_cmesh (t8gui_worker &worker, t8_cmesh_t cmesh, const std::string &name, const t8gui_json &request, int parent = -1)
{
  t8gui_object object;
  object.kind = t8gui_object_kind::cmesh;
  object.cmesh = cmesh;
  object.parent = parent;
  object.name = name;
  object.source = { { "cmd", request.at ("cmd") }, { "args", request.at ("args") } };
  object.info = t8gui_cmesh_info (worker, cmesh);
  return t8gui_object_meta (worker.add (std::move (object)));
}

/** Store a new forest object with the element data carried to it and return its metadata. */
t8gui_json
add_forest (t8gui_worker &worker, t8_forest_t forest, const t8gui_object &parent, t8gui_scheme_kind scheme, bool ghost,
            bool balanced, const std::string &name, const t8gui_json &request,
            std::vector<t8gui_element_data> data = {})
{
  t8gui_object object;
  object.kind = t8gui_object_kind::forest;
  object.forest = forest;
  object.parent = parent.id;
  object.scheme = scheme;
  object.has_ghosts = ghost;
  object.balanced = balanced;
  object.name = name;
  object.source = { { "cmd", request.at ("cmd") }, { "args", request.at ("args") } };
  object.data = std::move (data);
  object.info = t8gui_forest_info (worker, object, parent.info.at ("tree_classes"));
  return t8gui_object_meta (worker.add (std::move (object)));
}

/** The element data of a forest as data fields for t8code's VTK writer. A VTK vector has three components, so
 * fields with two are padded with zeros and fields with more than three become one scalar per component. All
 * scalars come before all vectors, since the writer of the .pvtu file expects that. */
struct vtk_fields
{
  explicit vtk_fields (const t8gui_object &forest)
  {
    std::vector<t8_vtk_data_field_t> vectors;
    for (const t8gui_element_data &field : forest.data) {
      const size_t m = static_cast<size_t> (field.components);
      const size_t count = field.values.size () / m;
      if (m == 2 || m == 3) {
        std::vector<double> &values = buffers.emplace_back (3 * count, 0.0);
        for (size_t i = 0; i < count; ++i) {
          std::copy_n (&field.values[m * i], m, &values[3 * i]);
        }
        vectors.push_back (make (T8_VTK_VECTOR, field.name, values));
        continue;
      }
      for (size_t c = 0; c < m; ++c) {
        std::vector<double> &values = buffers.emplace_back (count);
        for (size_t i = 0; i < count; ++i) {
          values[i] = field.values[m * i + c];
        }
        fields.push_back (
          make (T8_VTK_SCALAR, m == 1 ? field.name : field.name + "_" + std::to_string (c + 1), values));
      }
    }
    fields.insert (fields.end (), vectors.begin (), vectors.end ());
  }

  static t8_vtk_data_field_t
  make (t8_vtk_data_type_t type, const std::string &name, std::vector<double> &values)
  {
    t8_vtk_data_field_t field {};
    field.type = type;
    std::snprintf (field.description, sizeof (field.description), "%s", name.c_str ());
    field.data = values.data ();
    return field;
  }

  std::list<std::vector<double>> buffers; /**< The values the fields point to; a list keeps them in place. */
  std::vector<t8_vtk_data_field_t> fields;
};

std::string
name_or (const t8gui_json &args, const std::string &fallback)
{
  if (args.contains ("name") && args["name"].is_string () && !args["name"].get<std::string> ().empty ()) {
    return args["name"].get<std::string> ();
  }
  return fallback;
}

}  // namespace

bool
t8gui_command_prepare (t8gui_worker &worker, t8gui_json &request, t8gui_json &reply)
{
  reply = { { "id", request.is_object () && request.contains ("id") ? request["id"] : t8gui_json () } };
  std::string error;
  const auto fail = [&reply] (const std::string &message) {
    reply["ok"] = false;
    reply["error"] = message;
    return false;
  };
  if (!request.is_object () || !request.contains ("cmd") || !request["cmd"].is_string ()) {
    return fail ("a request needs a string 'cmd'");
  }
  if (!request.contains ("args") || request["args"].is_null ()) {
    request["args"] = t8gui_json::object ();
  }
  if (!request["args"].is_object ()) {
    return fail ("'args' must be an object");
  }
  const std::string cmd = request["cmd"].get<std::string> ();
  t8gui_json &args = request["args"];
  if (args.contains ("name") && !args["name"].is_string ()) {
    return fail ("'name' must be a string");
  }
  /* Validate and complete the cmesh options of a source command. */
  const auto take_cmesh_options = [&args, &error] () {
    t8gui_json options = args.value ("options", t8gui_json::object ());
    if (!t8gui_cmesh_options_validate (options, error)) {
      return false;
    }
    args["options"] = options;
    return true;
  };

  if (cmd == "hello" || cmd == "object.list" || cmd == "worker.memory" || cmd == "shutdown") {
    return true;
  }
  if (cmd == "cmesh.example") {
    if (!args.contains ("example") || !args["example"].is_string ()) {
      return fail ("cmesh.example needs a string 'example'");
    }
    t8gui_json params = args.value ("params", t8gui_json::object ());
    if (!t8gui_example_validate (args["example"].get<std::string> (), params, error)) {
      return fail (error);
    }
    args["params"] = params;
    return take_cmesh_options () ? true : fail (error);
  }
  if (cmd == "cmesh.msh") {
    const std::string path = args.value ("path", "");
    if (!ends_with (path, ".msh")) {
      return fail ("the Gmsh file name must end with .msh");
    }
    if (!readable_file (path)) {
      return fail ("cannot read " + path);
    }
    const int dim = args.value ("dim", 0);
    if (dim < 1 || dim > 3) {
      return fail ("dim must be 1, 2 or 3");
    }
    const bool use_cad = args.value ("use_cad", false);
    if (use_cad && !t8gui_have_occ ()) {
      return fail ("CAD geometry needs a t8code built with OpenCASCADE");
    }
    if (use_cad && !readable_file (path.substr (0, path.size () - 4) + ".brep")) {
      return fail ("CAD geometry needs a .brep file next to the .msh file");
    }
    args["dim"] = dim;
    args["use_cad"] = use_cad;
    return take_cmesh_options () ? true : fail (error);
  }
  if (cmd == "cmesh.openfoam") {
    if (args.contains ("options")) {
      return fail ("t8code's OpenFOAM reader sets up the cmesh itself, so it takes no cmesh options");
    }
    const std::string path = args.value ("path", "");
    /* t8code's OpenFOAM reader aborts (SC_CHECK_ABORTF in its constructor) if the .foam file does not exist. Missing
     * or unreadable mesh files are left to the reader, which reports them itself. */
    if (access (path.c_str (), F_OK) != 0) {
      return fail ("the .foam file " + path + " does not exist");
    }
    return true;
  }
  if (cmd == "cmesh.p4est") {
    const std::string name = args.value ("connectivity", "");
    const int dim = args.value ("dim", 2);
    if (!t8gui_p4est_validate (name, dim, error)) {
      return fail (error);
    }
    args["connectivity"] = name;
    args["dim"] = dim;
    return take_cmesh_options () ? true : fail (error);
  }
  if (cmd == "cmesh.vtk") {
    if (!t8gui_have_vtk ()) {
      return fail ("reading VTK files needs a t8code built with VTK");
    }
    if (args.contains ("options")) {
      return fail ("t8code's VTK reader sets up the cmesh itself, so it takes no cmesh options");
    }
    const std::string path = args.value ("path", "");
    if (!(ends_with (path, ".vtu") || ends_with (path, ".vtp") || ends_with (path, ".pvtu")
          || ends_with (path, ".pvtp"))) {
      return fail ("supported VTK files: .vtu, .vtp, .pvtu, .pvtp");
    }
    if (!readable_file (path)) {
      return fail ("cannot read " + path);
    }
    return true;
  }
  if (cmd == "cmesh.partition") {
    const t8gui_object *cmesh = lookup (worker, args, "cmesh", 0, error);
    if (cmesh == nullptr) {
      return fail (error);
    }
    return t8gui_cmesh_partition_validate (worker, *cmesh, args, error) ? true : fail (error);
  }
  if (cmd == "forest.uniform") {
    const t8gui_object *cmesh = lookup (worker, args, "cmesh", 0, error);
    if (cmesh == nullptr) {
      return fail (error);
    }
    t8gui_scheme_kind scheme;
    if (!t8gui_scheme_from_name (args.value ("scheme", "default"), scheme)) {
      return fail ("scheme must be default, standalone or subelement");
    }
    if (!args.contains ("level") || !args["level"].is_number_integer ()) {
      return fail ("forest.uniform needs an integer 'level'");
    }
    long long estimate = 0;
    if (!t8gui_uniform_validate (worker, *cmesh, scheme, args["level"].get<int> (), estimate, error)) {
      return fail (error);
    }
    args["scheme"] = t8gui_scheme_name (scheme);
    args["ghost"] = args.value ("ghost", true);
    return true;
  }
  if (cmd == "forest.adapt" || cmd == "forest.partition" || cmd == "forest.balance"
      || cmd == "forest.remove_hanging_nodes" || cmd == "forest.discard_subelements") {
    const t8gui_object *forest = lookup (worker, args, "forest", 1, error);
    if (forest == nullptr) {
      return fail (error);
    }
    if (cmd == "forest.discard_subelements") {
      if (!forest->has_subelements) {
        return fail ("the forest has no subelements");
      }
    }
    else if (cmd == "forest.adapt") {
      if (!t8gui_adapt_validate (worker, *forest, args, error)) {
        return fail (error);
      }
    }
    else if (forest->has_subelements) {
      return fail (
        "forests with subelements can only be viewed, adapted, exported or have their subelements discarded");
    }
    else if (cmd == "forest.remove_hanging_nodes") {
      if (forest->scheme != t8gui_scheme_kind::subelement) {
        return fail ("hanging nodes can only be resolved in forests built with the subelement scheme");
      }
      if (!t8gui_resolves_hanging_nodes (worker, forest->info.at ("tree_classes"))) {
        return fail ("the subelement scheme resolves hanging nodes only in meshes of quadrilaterals and triangles");
      }
    }
    else {
      args["ghost"] = args.value ("ghost", true);
    }
    error = t8gui_element_data_refusal (*forest, cmd, args);
    return error.empty () ? true : fail (error);
  }
  if (cmd == "forest.add_data") {
    const t8gui_object *forest = lookup (worker, args, "forest", 1, error);
    if (forest == nullptr) {
      return fail (error);
    }
    return t8gui_element_data_validate (worker, *forest, args, error) ? true : fail (error);
  }
  if (cmd == "forest.remove_data") {
    const t8gui_object *forest = lookup (worker, args, "forest", 1, error);
    if (forest == nullptr) {
      return fail (error);
    }
    const std::string name = args.value ("name", "");
    for (const t8gui_element_data &field : forest->data) {
      if (field.name == name) {
        return true;
      }
    }
    return fail ("the forest has no element data named '" + name + "'");
  }
  if (cmd == "object.info" || cmd == "object.delete") {
    return lookup (worker, args, "id", -1, error) != nullptr ? true : fail (error);
  }
  if (cmd == "object.mesh") {
    const t8gui_object *object = lookup (worker, args, "id", -1, error);
    if (object == nullptr) {
      return fail (error);
    }
    if (args.contains ("curved") && !args["curved"].is_boolean ()) {
      return fail ("curved must be true or false");
    }
    if (!args.contains ("rank")) {
      return true;
    }
    if (object->kind != t8gui_object_kind::forest) {
      return fail ("only a forest can be shown process by process");
    }
    const t8gui_json &rank = args["rank"];
    if (!rank.is_number_integer () || rank.get<int> () < 0 || rank.get<int> () >= worker.size) {
      return fail ("rank must be a process number in [0, " + std::to_string (worker.size) + ")");
    }
    return true;
  }
  if (cmd == "object.element") {
    const t8gui_object *object = lookup (worker, args, "id", -1, error);
    if (object == nullptr) {
      return fail (error);
    }
    const long long num_elements = object->info.at ("num_elements").get<long long> ();
    if (!args.contains ("element") || !args["element"].is_number_integer () || args["element"].get<long long> () < 0
        || args["element"].get<long long> () >= num_elements) {
      return fail ("element must be an integer in [0, " + std::to_string (num_elements) + ")");
    }
    return true;
  }
  if (cmd == "object.rename") {
    if (lookup (worker, args, "id", -1, error) == nullptr) {
      return fail (error);
    }
    const std::string name = args.value ("name", "");
    if (name.empty () || name.size () > 200) {
      return fail ("name must be a non-empty string of at most 200 characters");
    }
    return true;
  }
  if (cmd == "object.export_vtk") {
    if (lookup (worker, args, "id", -1, error) == nullptr) {
      return fail (error);
    }
    const std::string prefix = args.value ("prefix", "");
    if (prefix.empty () || prefix[0] != '/') {
      return fail ("prefix must be an absolute path");
    }
    struct stat st;
    const std::string directory = prefix.substr (0, prefix.find_last_of ('/') + 1);
    if (stat (directory.c_str (), &st) != 0 || !S_ISDIR (st.st_mode) || access (directory.c_str (), W_OK) != 0) {
      return fail ("cannot write to " + directory);
    }
    return true;
  }
  if (cmd == "worker.log_level") {
    const std::string level = args.value ("level", "");
    for (const log_level_entry &entry : log_levels) {
      if (level == entry.name) {
        return true;
      }
    }
    return fail ("unknown log level '" + level + "'");
  }
  return fail ("unknown command '" + cmd + "'");
}

void
t8gui_command_execute (t8gui_worker &worker, const t8gui_json &request, t8gui_json &reply, std::vector<char> &payload)
{
  const std::string cmd = request.at ("cmd").get<std::string> ();
  const t8gui_json &args = request.at ("args");
  t8gui_json result = t8gui_json::object ();
  bool ok = true;
  std::string error;

  if (cmd == "hello") {
    result = hello (worker);
  }
  else if (cmd == "object.list") {
    result = t8gui_json::array ();
    for (const auto &[id, object] : worker.objects) {
      result.push_back (t8gui_object_meta (object));
    }
  }
  else if (cmd == "cmesh.example" || cmd == "cmesh.msh" || cmd == "cmesh.openfoam" || cmd == "cmesh.p4est"
           || cmd == "cmesh.vtk") {
    t8_cmesh_t cmesh = nullptr;
    std::string name;
    if (cmd == "cmesh.example") {
      const std::string example = args.at ("example").get<std::string> ();
      cmesh = t8gui_example_build (worker, example, args.at ("params"), args.at ("options"));
      for (const t8gui_json &entry : t8gui_example_catalog ()) {
        if (entry.at ("id") == example) {
          name = entry.at ("label").get<std::string> ();
        }
      }
    }
    else if (cmd == "cmesh.msh") {
      const std::string path = args.at ("path").get<std::string> ();
      cmesh = t8gui_msh_read (path, args.at ("dim").get<int> (), args.at ("use_cad").get<bool> (), args.at ("options"),
                              worker.comm);
      name = basename_of (path);
      error = "t8code could not read " + name
              + " (only ASCII MSH 4.x with first-order elements of the chosen dimension is supported)";
    }
    else if (cmd == "cmesh.openfoam") {
      const std::string path = args.at ("path").get<std::string> ();
      cmesh = t8gui_openfoam_read (path, worker.comm);
      name = basename_of (path);
      error = "t8code could not read the OpenFOAM case " + name + " (see the log for t8code's error)";
    }
    else if (cmd == "cmesh.p4est") {
      const int dim = args.at ("dim").get<int> ();
      cmesh = t8gui_p4est_build (args.at ("connectivity").get<std::string> (), dim, args.at ("options"), worker.comm);
      name = std::string (dim == 2 ? "p4est " : "p8est ") + args.at ("connectivity").get<std::string> ();
    }
    else {
      const std::string path = args.at ("path").get<std::string> ();
      cmesh = t8gui_vtk_read (worker, path);
      name = basename_of (path);
      error = "t8code could not read " + name;
    }
    if (cmesh == nullptr) {
      ok = false;
    }
    else {
      result = add_cmesh (worker, cmesh, name_or (args, name), request);
    }
  }
  else if (cmd == "cmesh.partition") {
    const t8gui_object &from = *worker.find (args.at ("cmesh").get<int> ());
    t8_cmesh_t cmesh = t8gui_cmesh_partition (worker, from.cmesh, args);
    const std::string name = args.at ("mode") == "uniform"
                               ? "Partitioned (level " + std::to_string (args.at ("level").get<int> ()) + ")"
                               : "Partitioned (custom ranges)";
    result = add_cmesh (worker, cmesh, name_or (args, name), request, from.id);
  }
  else if (cmd == "forest.uniform") {
    const t8gui_object &cmesh = *worker.find (args.at ("cmesh").get<int> ());
    t8gui_scheme_kind scheme;
    t8gui_scheme_from_name (args.at ("scheme").get<std::string> (), scheme);
    const int level = args.at ("level").get<int> ();
    const bool ghost = args.at ("ghost").get<bool> ();
    t8_forest_t forest = t8gui_forest_uniform (worker, cmesh.cmesh, scheme, level, ghost);
    std::string name = "Level " + std::to_string (level);
    if (scheme != t8gui_scheme_kind::default_scheme) {
      name += std::string (" (") + t8gui_scheme_name (scheme) + ")";
    }
    result = add_forest (worker, forest, cmesh, scheme, ghost, true, name_or (args, name), request);
  }
  else if (cmd == "forest.adapt") {
    const t8gui_object &from = *worker.find (args.at ("forest").get<int> ());
    std::vector<t8gui_element_data> data;
    t8_forest_t forest = t8gui_forest_adapt (worker, from, args, data);
    const t8gui_json &criterion = args.at ("criterion");
    std::string what = criterion.at ("type").get<std::string> ();
    if (criterion.contains ("action")) {
      what = criterion.at ("action").get<std::string> () + " " + what;
    }
    /* Resolving hanging nodes balances the forest and builds the result without a ghost layer. */
    const bool resolved = args.at ("resolve_hanging_nodes").get<bool> ();
    result = add_forest (worker, forest, from, from.scheme, !resolved && args.at ("ghost").get<bool> (),
                         resolved || args.at ("balance").get<bool> (), name_or (args, "Adapted (" + what + ")"),
                         request, std::move (data));
  }
  else if (cmd == "forest.partition") {
    const t8gui_object &from = *worker.find (args.at ("forest").get<int> ());
    const bool ghost = args.at ("ghost").get<bool> ();
    t8_forest_t forest = t8gui_forest_partition (from.forest, ghost);
    result = add_forest (worker, forest, from, from.scheme, ghost, from.balanced, name_or (args, "Partitioned"),
                         request, t8gui_element_data_partition (from.forest, forest, from.data));
  }
  else if (cmd == "forest.balance") {
    const t8gui_object &from = *worker.find (args.at ("forest").get<int> ());
    const bool ghost = args.at ("ghost").get<bool> ();
    t8_forest_t forest = t8gui_forest_balance (from.forest, ghost);
    result = add_forest (worker, forest, from, from.scheme, ghost, true, name_or (args, "Balanced"), request,
                         t8gui_element_data_replace (from.forest, forest, from.data));
  }
  else if (cmd == "forest.remove_hanging_nodes") {
    const t8gui_object &from = *worker.find (args.at ("forest").get<int> ());
    const bool ready = from.balanced && (worker.size == 1 || from.has_ghosts);
    t8_forest_t forest = t8gui_forest_remove_hanging_nodes (from.forest, ready);
    result
      = add_forest (worker, forest, from, from.scheme, false, true, name_or (args, "Hanging nodes removed"), request);
  }
  else if (cmd == "forest.discard_subelements") {
    const t8gui_object &from = *worker.find (args.at ("forest").get<int> ());
    t8_forest_t forest = t8gui_forest_discard_subelements (from.forest);
    result
      = add_forest (worker, forest, from, from.scheme, false, true, name_or (args, "Subelements discarded"), request);
  }
  else if (cmd == "forest.add_data") {
    t8gui_object &object = *worker.find (args.at ("forest").get<int> ());
    t8gui_element_data field;
    ok = t8gui_element_data_compute (worker, object, args, field, error);
    /* Change the forest only if every rank has its values. */
    if (t8gui_all_ok (ok, worker.ctrl)) {
      t8gui_element_data_set (object, std::move (field));
      const t8gui_json tree_classes = object.info.at ("tree_classes");
      object.info = t8gui_forest_info (worker, object, tree_classes);
      result = t8gui_object_meta (object);
    }
  }
  else if (cmd == "forest.remove_data") {
    t8gui_object &object = *worker.find (args.at ("forest").get<int> ());
    t8gui_element_data_remove (object, args.at ("name").get<std::string> ());
    const t8gui_json tree_classes = object.info.at ("tree_classes");
    object.info = t8gui_forest_info (worker, object, tree_classes);
    result = t8gui_object_meta (object);
  }
  else if (cmd == "object.info") {
    result = t8gui_object_meta (*worker.find (args.at ("id").get<int> ()));
  }
  else if (cmd == "object.mesh") {
    t8gui_object &object = *worker.find (args.at ("id").get<int> ());
    t8gui_mesh_payload (worker, object, payload, args.value ("rank", -1), args.value ("curved", false));
    result = { { "bytes", payload.size () } };
  }
  else if (cmd == "object.element") {
    t8gui_object &object = *worker.find (args.at ("id").get<int> ());
    result = t8gui_element_details (worker, object, args.at ("element").get<t8_gloidx_t> ());
  }
  else if (cmd == "object.delete") {
    const std::vector<int> ids = with_descendants (worker, args.at ("id").get<int> ());
    for (const int id : ids) {
      worker.remove (id);
    }
    result = { { "deleted", ids } };
  }
  else if (cmd == "object.rename") {
    t8gui_object &object = *worker.find (args.at ("id").get<int> ());
    object.name = args.at ("name").get<std::string> ();
    result = t8gui_object_meta (object);
  }
  else if (cmd == "object.export_vtk") {
    const t8gui_object &object = *worker.find (args.at ("id").get<int> ());
    const std::string prefix = args.at ("prefix").get<std::string> ();
    int written;
    if (object.kind == t8gui_object_kind::forest) {
      /* The VTK library writer mishandles subelements; use the ASCII writer for them. */
      const int ascii = object.has_subelements || !t8gui_have_vtk () ? 1 : 0;
      vtk_fields fields (object);
      written = t8_forest_write_vtk_ext (object.forest, prefix.c_str (), 1, 1, 1, 1, 0, 0, ascii,
                                         static_cast<int> (fields.fields.size ()), fields.fields.data ());
    }
    else {
      written = t8_cmesh_vtk_write_file (object.cmesh, prefix.c_str ());
    }
    ok = written != 0;
    error = "writing the VTK files failed";
    result = { { "prefix", prefix }, { "parallel", worker.size > 1 } };
  }
  else if (cmd == "worker.log_level") {
    const std::string level = args.at ("level").get<std::string> ();
    for (const log_level_entry &entry : log_levels) {
      if (level == entry.name) {
        sc_package_set_verbosity (t8_get_package_id (), entry.priority);
      }
    }
  }
  else if (cmd == "worker.memory") {
    result = { { "resident_bytes", t8gui_memory_usage (worker) } };
  }

  /* Agree on the outcome so that a failure on one rank is reported with its reason, not silently ignored. */
  const bool all_ok = t8gui_all_ok_with_error (ok, error, worker.ctrl);
  reply = { { "id", request.contains ("id") ? request.at ("id") : t8gui_json () }, { "ok", all_ok } };
  if (all_ok) {
    reply["result"] = result;
  }
  else {
    reply["error"] = error;
    payload.clear ();
  }
}
