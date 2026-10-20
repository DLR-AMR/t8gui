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
#include <cstdlib>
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

/** CAD and surface formats that gmsh meshes. No .geo: t8gui never lets gmsh run scripts (see run_gmsh). */
bool
is_geometry_extension (const std::string &ext)
{
  return ext == ".step" || ext == ".stp" || ext == ".brep" || ext == ".iges" || ext == ".igs" || ext == ".stl";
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

/** The entries of the "FoamFile { key value; ... }" header of an OpenFOAM file, without ';' and quotes. */
std::map<std::string, std::string>
foam_header (const fs::path &file)
{
  std::map<std::string, std::string> entries;
  std::ifstream in (file);
  std::string line;
  bool inside = false;
  /* The header follows a comment banner within the first few lines; a missing one leaves the map empty. */
  for (int n = 0; n < 50 && std::getline (in, line); ++n) {
    std::istringstream fields (line);
    std::string key;
    if (!(fields >> key)) {
      continue;
    }
    if (!inside) {
      inside = key == "FoamFile";
      continue;
    }
    if (key == "}") {
      break;
    }
    std::string value;
    std::getline (fields >> std::ws, value);
    value = value.substr (0, value.find_last_not_of ("; \t\r") + 1);
    if (value.size () >= 2 && value.front () == '"' && value.back () == '"') {
      value = value.substr (1, value.size () - 2);
    }
    entries[key] = value;
  }
  return entries;
}

/** Facts about the polyMesh files of the OpenFOAM case that \a foam_file marks. t8code reads them from
 * constant/polyMesh next to the .foam file. */
void
sniff_openfoam (const fs::path &foam_file, nlohmann::json &foam)
{
  const fs::path mesh_directory = foam_file.parent_path () / "constant" / "polyMesh";
  nlohmann::json missing = nlohmann::json::array ();
  nlohmann::json compressed = nlohmann::json::array ();
  nlohmann::json binary = nlohmann::json::array ();
  std::error_code ec;
  for (const char *name : { "points", "faces", "owner", "neighbour", "boundary" }) {
    const fs::path file = mesh_directory / name;
    if (fs::is_regular_file (file, ec)) {
      if (foam_header (file)["format"] == "binary") {
        binary.push_back (name);
      }
    }
    else if (fs::is_regular_file (fs::path (file) += ".gz", ec)) {
      compressed.push_back (name);
    }
    else {
      missing.push_back (name);
    }
  }
  foam["case"] = foam_file.parent_path ().string ();
  foam["complete"] = missing.empty ();
  foam["missing"] = missing;
  foam["compressed"] = compressed;
  foam["binary"] = binary;
  /* OpenFOAM notes the mesh size in the header of the owner file: "nPoints:27 nCells:8 nFaces:36 ...". */
  const std::string note = foam_header (mesh_directory / "owner")["note"];
  const size_t cells = note.find ("nCells:");
  if (cells != std::string::npos) {
    std::istringstream count (note.substr (cells + 7));
    long long num_cells = 0;
    if (count >> num_cells) {
      foam["num_cells"] = num_cells;
    }
  }
}

}  // namespace

t8gui_files::t8gui_files (std::string session_dir_in, std::string gmsh, t8gui_events &events_in)
  : start_dir (fs::current_path ().string ()), session_dir (std::move (session_dir_in)), gmsh_path (std::move (gmsh)),
    events (events_in)
{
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
  /* A relative path would depend on the server's working directory, which the browser does not know. */
  if (!fs::path (path).is_absolute ()) {
    error = "not an absolute path: " + path;
    return false;
  }
  std::error_code ec;
  const fs::path canonical = fs::weakly_canonical (fs::path (path), ec);
  if (ec) {
    error = "invalid path " + path;
    return false;
  }
  resolved = canonical.string ();
  return true;
}

nlohmann::json
t8gui_files::locations () const
{
  nlohmann::json list = nlohmann::json::array ();
  list.push_back (
    { { "path", start_dir }, { "label", fs::path (start_dir).filename ().string () }, { "kind", "start" } });
  const char *home = std::getenv ("HOME");
  if (home != nullptr && *home != '\0' && fs::path (home) != fs::path (start_dir)) {
    list.push_back ({ { "path", home }, { "label", "Home" }, { "kind", "home" } });
  }
  list.push_back ({ { "path", "/" }, { "label", "Computer" }, { "kind", "root" } });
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
  if (!fs::exists (dir, ec)) {
    error = path + " does not exist";
    return false;
  }
  if (!fs::is_directory (dir, ec)) {
    error = path + " is not a directory";
    return false;
  }
  /* Without the permission to read the directory, show that instead of an empty directory. */
  fs::directory_iterator iterator (dir, ec);
  if (ec) {
    error = "cannot read " + dir + ": " + ec.message ();
    return false;
  }
  nlohmann::json entries = nlohmann::json::array ();
  for (const fs::directory_entry &entry : iterator) {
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
    else if (line.rfind ("$NOD", 0) == 0) {
      version = "1";
    }
    else {
      /* gmsh would run such a file as a script, so it is never converted. */
      result["readable"] = false;
      result["needs_conversion"] = false;
      result["reason"] = "not a Gmsh mesh file";
      result["suggested_dim"] = 3;
      return result;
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
    result["suggested_dim"] = ext == ".stl" ? 2 : 3;
  }
  else if (ext == ".vtu" || ext == ".vtp" || ext == ".pvtu" || ext == ".pvtp") {
    result["format"] = "vtk";
    result["readable"] = true;
  }
  else if (ext == ".foam") {
    result["format"] = "openfoam";
    nlohmann::json foam;
    sniff_openfoam (path, foam);
    result["openfoam"] = foam;
    /* Every case goes to t8code's reader: what it cannot read, it reports itself. */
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
  if (lowercase_extension (input) != ".msh" || !sniff (input).value ("needs_conversion", false)) {
    error = fs::path (input).filename ().string () + " is not a Gmsh mesh file that needs conversion";
    return false;
  }
  {
    std::lock_guard<std::mutex> lock (mutex);
    output
      = unique_path ((fs::path (session_dir) / "converted").string (), fs::path (input).stem ().string () + ".msh");
  }
  std::string commands = first_order ? "SetOrder 1;\n" : "";
  commands += "Save \"" + output + "\";\n";
  events.log ("server", "Converting " + input + " with gmsh");
  if (!run_gmsh (input, { output }, commands, 600) || !fs::exists (output)) {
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
  if (!is_geometry_extension (lowercase_extension (input)) || dim < 1 || dim > 3) {
    error = "invalid meshing request";
    return false;
  }
  {
    std::lock_guard<std::mutex> lock (mutex);
    output
      = unique_path ((fs::path (session_dir) / "converted").string (), fs::path (input).stem ().string () + ".msh");
  }
  const std::string brep = fs::path (output).replace_extension (".brep").string ();
  std::ostringstream commands;
  if (mesh_size > 0) {
    commands << "Mesh.MeshSizeMax = " << mesh_size << ";\n";
  }
  if (recombine) {
    commands << "Mesh.RecombineAll = 1;\n";
    if (dim == 3) {
      commands << "Mesh.SubdivisionAlgorithm = 2;\n";
    }
  }
  if (with_cad) {
    commands << "Mesh.SaveParametric = 1;\n";
  }
  commands << "Mesh " << dim << ";\nSetOrder 1;\n";
  commands << "Save \"" << output << "\";\n";
  if (with_cad) {
    /* Saved from the same model, so the entity tags of the mesh and the .brep match. */
    commands << "Save \"" << brep << "\";\n";
  }
  events.log ("server", "Meshing " + input + " with gmsh (dimension " + std::to_string (dim) + ")");
  if (!run_gmsh (input, { output, brep }, commands.str (), 1800) || !fs::exists (output)) {
    error = "gmsh could not mesh " + fs::path (input).filename ().string ();
    return false;
  }
  return true;
}

bool
t8gui_files::run_gmsh (const std::string &input, const std::vector<std::string> &outputs, const std::string &commands,
                       int timeout_s)
{
  /* gmsh executes scripts, including their system calls, and has no option to forbid that. Besides .geo files it runs
   * as a script any file with an unknown extension, a .msh file without a mesh header, and the option file
   * "<input>.opt" next to the input. So the callers pass only known mesh and CAD formats, and gmsh reads the input
   * through a link in a fresh private directory that holds nothing but this link and t8gui's own script. */
  std::string private_dir = (fs::path (session_dir) / "converted" / "gmsh-XXXXXX").string ();
  if (mkdtemp (private_dir.data ()) == nullptr) {
    events.log ("server", "Cannot create a temporary directory for gmsh");
    return false;
  }
  const fs::path link = fs::path (private_dir) / ("input" + lowercase_extension (input));
  const fs::path script_path = fs::path (private_dir) / "t8gui.geo";
  std::error_code ec;
  fs::create_symlink (fs::absolute (input), link, ec);
  /* The paths are written into the script as quoted strings. */
  bool safe = !ec && script_safe (link.string ());
  for (const std::string &output : outputs) {
    safe = safe && script_safe (output);
  }
  int status = -1;
  std::string log;
  if (safe) {
    {
      std::ofstream script (script_path);
      script << "Mesh.MshFileVersion = 4.1;\nMesh.Binary = 0;\nMesh.SaveAll = 1;\n";
      script << "Merge \"" << link.string () << "\";\n" << commands;
    }
    status = t8gui_run ({ gmsh_path, script_path.string (), "-0", "-nopopup", "-v", "3" }, log, timeout_s);
  }
  else {
    log = "t8gui: unsupported characters in the file name of " + input;
  }
  fs::remove_all (private_dir, ec);
  std::istringstream lines (log);
  for (std::string line; std::getline (lines, line);) {
    events.log ("gmsh", line);
  }
  return status == 0;
}
