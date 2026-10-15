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

#include "t8gui_files.hxx"
#include "t8gui_process.hxx"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

namespace fs = std::filesystem;

namespace
{

/** Dimension and order of the Gmsh element types 1..31; {-1, 0} for unknown types. */
struct gmsh_type
{
  int dim;
  int order;
};

gmsh_type
gmsh_type_info (int type)
{
  static const std::map<int, gmsh_type> table
    = { { 1, { 1, 1 } },  { 2, { 2, 1 } },  { 3, { 2, 1 } },  { 4, { 3, 1 } },  { 5, { 3, 1 } },  { 6, { 3, 1 } },
        { 7, { 3, 1 } },  { 8, { 1, 2 } },  { 9, { 2, 2 } },  { 10, { 2, 2 } }, { 11, { 3, 2 } }, { 12, { 3, 2 } },
        { 13, { 3, 2 } }, { 14, { 3, 2 } }, { 15, { 0, 1 } }, { 16, { 2, 2 } }, { 17, { 3, 2 } }, { 18, { 3, 2 } },
        { 19, { 3, 2 } }, { 20, { 2, 3 } }, { 21, { 2, 3 } }, { 22, { 2, 4 } }, { 23, { 2, 4 } }, { 24, { 2, 5 } },
        { 25, { 2, 5 } }, { 26, { 1, 3 } }, { 27, { 1, 4 } }, { 28, { 1, 5 } }, { 29, { 3, 3 } }, { 30, { 3, 4 } },
        { 31, { 3, 5 } } };
  const auto it = table.find (type);
  return it == table.end () ? gmsh_type { -1, 0 } : it->second;
}

/** Element types t8code's reader understands. */
bool
t8code_supports_type (int type)
{
  return (type >= 1 && type <= 7) || type == 15;
}

std::string
lowercase_extension (const std::string &path)
{
  std::string ext = fs::path (path).extension ().string ();
  std::transform (ext.begin (), ext.end (), ext.begin (), [] (unsigned char c) { return std::tolower (c); });
  return ext;
}

bool
is_geometry_extension (const std::string &ext)
{
  return ext == ".geo" || ext == ".step" || ext == ".stp" || ext == ".brep" || ext == ".iges" || ext == ".igs"
         || ext == ".stl";
}

/** gmsh script strings are double quoted; refuse paths that would break out of them. */
bool
script_safe (const std::string &path)
{
  return path.find_first_of ("\"\n\r\\") == std::string::npos;
}

/** Scan the $Elements section of an ASCII Gmsh file. */
void
sniff_msh (std::istream &in, const std::string &version, nlohmann::json &msh)
{
  std::map<int, long long> types;
  std::string line;
  bool parametric = false;
  while (std::getline (in, line)) {
    if (line.rfind ("$Nodes", 0) == 0 && version.rfind ("4", 0) == 0) {
      /* Entity blocks "dim tag parametric count", each followed by count tags and count coordinate lines. Gmsh
       * writes parametric coordinates with Mesh.SaveParametric = 1; t8code's CAD geometry needs them. */
      long long num_blocks = 0, num_nodes = 0, min_tag = 0, max_tag = 0;
      in >> num_blocks >> num_nodes >> min_tag >> max_tag;
      std::getline (in, line);
      for (long long b = 0; b < num_blocks && in; ++b) {
        long long entity_dim = 0, entity_tag = 0, block_parametric = 0, count = 0;
        in >> entity_dim >> entity_tag >> block_parametric >> count;
        std::getline (in, line);
        parametric = parametric || (entity_dim > 0 && block_parametric != 0);
        for (long long n = 0; n < 2 * count && std::getline (in, line); ++n) {
        }
      }
      continue;
    }
    if (line.rfind ("$Elements", 0) != 0) {
      continue;
    }
    if (version.rfind ("4", 0) == 0) {
      long long num_blocks = 0, num_elements = 0;
      in >> num_blocks >> num_elements;
      std::getline (in, line);
      for (long long b = 0; b < num_blocks && in; ++b) {
        long long entity_dim, entity_tag, element_type, count;
        in >> entity_dim >> entity_tag >> element_type >> count;
        std::getline (in, line);
        types[static_cast<int> (element_type)] += count;
        for (long long e = 0; e < count && std::getline (in, line); ++e) {
        }
      }
    }
    else {
      long long num_elements = 0;
      in >> num_elements;
      std::getline (in, line);
      for (long long e = 0; e < num_elements && std::getline (in, line); ++e) {
        std::istringstream fields (line);
        long long id;
        int type;
        if (fields >> id >> type) {
          types[type]++;
        }
      }
    }
    break;
  }
  long long per_dim[4] = { 0, 0, 0, 0 };
  nlohmann::json type_counts = nlohmann::json::object ();
  nlohmann::json unsupported = nlohmann::json::array ();
  bool higher_order = false;
  for (const auto &[type, count] : types) {
    const gmsh_type info = gmsh_type_info (type);
    if (info.dim >= 0) {
      per_dim[info.dim] += count;
    }
    if (info.order > 1) {
      higher_order = true;
    }
    if (!t8code_supports_type (type)) {
      unsupported.push_back (type);
    }
    type_counts[std::to_string (type)] = count;
  }
  int max_dim = 0;
  for (int d = 3; d >= 1; --d) {
    if (per_dim[d] > 0) {
      max_dim = d;
      break;
    }
  }
  msh["types"] = type_counts;
  msh["elements_per_dim"] = { per_dim[0], per_dim[1], per_dim[2], per_dim[3] };
  msh["max_dim"] = max_dim;
  msh["unsupported_types"] = unsupported;
  msh["higher_order"] = higher_order;
  msh["parametric"] = parametric;
}

}  // namespace

t8gui_files::t8gui_files (std::vector<std::string> roots, std::string session_dir_in, std::string gmsh,
                          t8gui_events &events_in)
  : session_dir (std::move (session_dir_in)), gmsh_path (std::move (gmsh)), events (events_in)
{
  for (const std::string &root : roots) {
    std::error_code ec;
    const fs::path canonical = fs::canonical (root, ec);
    if (!ec && fs::is_directory (canonical)) {
      data_roots.push_back (canonical.string ());
    }
  }
  fs::create_directories (fs::path (session_dir) / "uploads");
  fs::create_directories (fs::path (session_dir) / "converted");
  fs::create_directories (fs::path (session_dir) / "exports");
  if (!gmsh_path.empty ()) {
    std::string output;
    if (t8gui_run ({ gmsh_path, "-version" }, output, 30) == 0) {
      gmsh_version_string = output.substr (0, output.find_first_of ("\r\n"));
    }
    else {
      gmsh_path.clear ();
    }
  }
}

std::string
t8gui_files::gmsh_version () const
{
  return gmsh_version_string;
}

std::string
t8gui_files::export_directory () const
{
  return (fs::path (session_dir) / "exports").string ();
}

bool
t8gui_files::resolve (const std::string &path, std::string &resolved, std::string &error) const
{
  if (path.empty ()) {
    error = "empty path";
    return false;
  }
  std::error_code ec;
  /* weakly_canonical resolves symlinks of the existing part, so a link cannot lead out of a root. */
  const fs::path canonical = fs::weakly_canonical (fs::path (path), ec);
  if (ec) {
    error = "invalid path " + path;
    return false;
  }
  const std::string candidate = canonical.string ();
  std::vector<std::string> allowed = data_roots;
  allowed.push_back (fs::weakly_canonical (session_dir).string ());
  for (const std::string &root : allowed) {
    if (candidate == root
        || (candidate.size () > root.size () && candidate.compare (0, root.size (), root) == 0
            && (root.back () == '/' || candidate[root.size ()] == '/'))) {
      resolved = candidate;
      return true;
    }
  }
  error = "access to " + path + " is not allowed (outside the data directories; see --data-dir)";
  return false;
}

nlohmann::json
t8gui_files::roots () const
{
  nlohmann::json list = nlohmann::json::array ();
  for (const std::string &root : data_roots) {
    list.push_back ({ { "path", root }, { "label", fs::path (root).filename ().string () }, { "kind", "data" } });
  }
  list.push_back (
    { { "path", (fs::path (session_dir) / "uploads").string () }, { "label", "Uploads" }, { "kind", "uploads" } });
  return list;
}

bool
t8gui_files::list (const std::string &path, nlohmann::json &result, std::string &error) const
{
  std::string dir;
  if (!resolve (path, dir, error)) {
    return false;
  }
  std::error_code ec;
  if (!fs::is_directory (dir, ec)) {
    error = path + " is not a directory";
    return false;
  }
  nlohmann::json entries = nlohmann::json::array ();
  for (const fs::directory_entry &entry :
       fs::directory_iterator (dir, fs::directory_options::skip_permission_denied, ec)) {
    const std::string name = entry.path ().filename ().string ();
    if (name.empty () || name[0] == '.') {
      continue;
    }
    std::error_code entry_ec;
    const bool is_dir = entry.is_directory (entry_ec);
    nlohmann::json item
      = { { "name", name }, { "path", entry.path ().string () }, { "type", is_dir ? "dir" : "file" } };
    if (!is_dir) {
      item["size"] = static_cast<long long> (entry.file_size (entry_ec));
    }
    entries.push_back (item);
  }
  std::sort (entries.begin (), entries.end (), [] (const nlohmann::json &a, const nlohmann::json &b) {
    if (a["type"] != b["type"]) {
      return a["type"] == "dir";
    }
    return a["name"].get<std::string> () < b["name"].get<std::string> ();
  });
  std::string parent;
  std::string ignored;
  const std::string parent_candidate = fs::path (dir).parent_path ().string ();
  if (parent_candidate != dir && resolve (parent_candidate, parent, ignored)) {
    result["parent"] = parent;
  }
  else {
    result["parent"] = nullptr;
  }
  result["path"] = dir;
  result["entries"] = entries;
  return true;
}

std::string
t8gui_files::unique_path (const std::string &directory, const std::string &name) const
{
  fs::path candidate = fs::path (directory) / name;
  const std::string stem = fs::path (name).stem ().string ();
  const std::string ext = fs::path (name).extension ().string ();
  for (int i = 1; fs::exists (candidate); ++i) {
    candidate = fs::path (directory) / (stem + "-" + std::to_string (i) + ext);
  }
  return candidate.string ();
}

bool
t8gui_files::store_upload (const std::string &filename, const std::string &content, std::string &path,
                           std::string &error)
{
  std::string safe;
  for (const char c : fs::path (filename).filename ().string ()) {
    safe.push_back ((std::isalnum (static_cast<unsigned char> (c)) || c == '.' || c == '-' || c == '_') ? c : '_');
  }
  if (safe.empty () || safe == "." || safe == ".." || safe[0] == '.') {
    error = "invalid file name";
    return false;
  }
  std::lock_guard<std::mutex> lock (mutex);
  path = unique_path ((fs::path (session_dir) / "uploads").string (), safe);
  std::ofstream out (path, std::ios::binary);
  out.write (content.data (), static_cast<std::streamsize> (content.size ()));
  if (!out) {
    error = "could not store the upload";
    return false;
  }
  return true;
}

nlohmann::json
t8gui_files::sniff (const std::string &path) const
{
  nlohmann::json result = { { "path", path } };
  std::error_code ec;
  result["size"] = static_cast<long long> (fs::file_size (path, ec));
  const std::string ext = lowercase_extension (path);
  result["gmsh"] = !gmsh_path.empty ();
  if (ext == ".msh") {
    result["format"] = "msh";
    std::ifstream in (path);
    std::string line, version;
    int file_type = 0;
    std::getline (in, line);
    if (line.rfind ("$MeshFormat", 0) == 0) {
      in >> version >> file_type;
      std::getline (in, line);
    }
    else {
      version = "1";
    }
    nlohmann::json msh = { { "version", version }, { "binary", file_type == 1 } };
    if (file_type == 0 && version != "1") {
      sniff_msh (in, version, msh);
    }
    const bool parsed = msh.contains ("max_dim");
    const bool readable = version == "4.1" && file_type == 0 && parsed && msh["unsupported_types"].empty ()
                          && msh["max_dim"].get<int> () > 0;
    std::string reason;
    if (!readable) {
      if (file_type == 1) {
        reason = "binary Gmsh files";
      }
      else if (version != "4.1") {
        reason = "Gmsh format " + version;
      }
      else if (parsed && !msh["unsupported_types"].empty ()) {
        reason = msh.value ("higher_order", false) ? "higher-order elements" : "unsupported element types";
      }
      else {
        reason = "no elements";
      }
    }
    msh["readable"] = readable;
    result["msh"] = msh;
    result["readable"] = readable;
    result["needs_conversion"] = !readable && !(parsed && msh["max_dim"].get<int> () == 0 && version == "4.1");
    result["reason"] = reason.empty () ? "" : "t8code does not read " + reason;
    result["suggested_dim"] = parsed ? msh["max_dim"].get<int> () : 3;
    result["first_order"] = parsed && msh.value ("higher_order", false);
    const fs::path brep = fs::path (path).replace_extension (".brep");
    result["brep"] = fs::exists (brep, ec);
  }
  else if (is_geometry_extension (ext)) {
    result["format"] = "geometry";
    result["readable"] = false;
    result["needs_meshing"] = true;
    result["script"] = ext == ".geo";
    result["suggested_dim"] = ext == ".stl" ? 2 : 3;
  }
  else if (ext == ".vtu" || ext == ".vtp" || ext == ".pvtu" || ext == ".pvtp") {
    result["format"] = "vtk";
    result["readable"] = true;
  }
  else {
    result["format"] = "unknown";
    result["readable"] = false;
  }
  return result;
}

bool
t8gui_files::gmsh_convert (const std::string &input, bool first_order, std::string &output, std::string &error)
{
  if (gmsh_path.empty ()) {
    error = "gmsh is not available (install it or pass --gmsh)";
    return false;
  }
  if (!script_safe (input)) {
    error = "unsupported characters in the file name";
    return false;
  }
  std::string script_path;
  {
    std::lock_guard<std::mutex> lock (mutex);
    output
      = unique_path ((fs::path (session_dir) / "converted").string (), fs::path (input).stem ().string () + ".msh");
    script_path = unique_path ((fs::path (session_dir) / "converted").string (), "convert.geo");
    std::ofstream script (script_path);
    script << "Mesh.MshFileVersion = 4.1;\nMesh.Binary = 0;\nMesh.SaveAll = 1;\n";
    script << "Merge \"" << input << "\";\n";
    if (first_order) {
      script << "SetOrder 1;\n";
    }
    script << "Save \"" << output << "\";\n";
  }
  events.log ("server", "Converting " + input + " with gmsh");
  std::string log;
  const int status = t8gui_run ({ gmsh_path, script_path, "-0", "-nopopup", "-v", "3" }, log, 600);
  fs::remove (script_path);
  std::istringstream lines (log);
  for (std::string line; std::getline (lines, line);) {
    events.log ("gmsh", line);
  }
  if (status != 0 || !fs::exists (output)) {
    error = "gmsh could not convert " + fs::path (input).filename ().string ();
    return false;
  }
  return true;
}

bool
t8gui_files::gmsh_mesh (const std::string &input, int dim, double mesh_size, bool recombine, bool with_cad,
                        std::string &output, std::string &error)
{
  if (gmsh_path.empty ()) {
    error = "gmsh is not available (install it or pass --gmsh)";
    return false;
  }
  if (!script_safe (input) || dim < 1 || dim > 3) {
    error = "invalid meshing request";
    return false;
  }
  std::string script_path;
  {
    std::lock_guard<std::mutex> lock (mutex);
    output
      = unique_path ((fs::path (session_dir) / "converted").string (), fs::path (input).stem ().string () + ".msh");
    script_path = unique_path ((fs::path (session_dir) / "converted").string (), "mesh.geo");
    std::ofstream script (script_path);
    script << "Mesh.MshFileVersion = 4.1;\nMesh.Binary = 0;\nMesh.SaveAll = 1;\n";
    script << "Merge \"" << input << "\";\n";
    if (mesh_size > 0) {
      script << "Mesh.MeshSizeMax = " << mesh_size << ";\n";
    }
    if (recombine) {
      script << "Mesh.RecombineAll = 1;\n";
      if (dim == 3) {
        script << "Mesh.SubdivisionAlgorithm = 2;\n";
      }
    }
    if (with_cad) {
      script << "Mesh.SaveParametric = 1;\n";
    }
    script << "Mesh " << dim << ";\nSetOrder 1;\n";
    script << "Save \"" << output << "\";\n";
    if (with_cad) {
      /* Saved from the same model, so the entity tags of the mesh and the .brep match. */
      script << "Save \"" << fs::path (output).replace_extension (".brep").string () << "\";\n";
    }
  }
  events.log ("server", "Meshing " + input + " with gmsh (dimension " + std::to_string (dim) + ")");
  std::string log;
  const int status = t8gui_run ({ gmsh_path, script_path, "-0", "-nopopup", "-v", "3" }, log, 1800);
  fs::remove (script_path);
  std::istringstream lines (log);
  for (std::string line; std::getline (lines, line);) {
    events.log ("gmsh", line);
  }
  if (status != 0 || !fs::exists (output)) {
    error = "gmsh could not mesh " + fs::path (input).filename ().string ();
    return false;
  }
  return true;
}
