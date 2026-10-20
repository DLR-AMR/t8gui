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

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

namespace fs = std::filesystem;

namespace
{

/** Dimension of the Gmsh element types 1..31; -1 for unknown types. */
int
gmsh_type_dim (int type)
{
  static const std::map<int, int> table
    = { { 1, 1 },  { 2, 2 },  { 3, 2 },  { 4, 3 },  { 5, 3 },  { 6, 3 },  { 7, 3 },  { 8, 1 },
        { 9, 2 },  { 10, 2 }, { 11, 3 }, { 12, 3 }, { 13, 3 }, { 14, 3 }, { 15, 0 }, { 16, 2 },
        { 17, 3 }, { 18, 3 }, { 19, 3 }, { 20, 2 }, { 21, 2 }, { 22, 2 }, { 23, 2 }, { 24, 2 },
        { 25, 2 }, { 26, 1 }, { 27, 1 }, { 28, 1 }, { 29, 3 }, { 30, 3 }, { 31, 3 } };
  const auto it = table.find (type);
  return it == table.end () ? -1 : it->second;
}

std::string
lowercase_extension (const std::string &path)
{
  std::string ext = fs::path (path).extension ().string ();
  std::transform (ext.begin (), ext.end (), ext.begin (), [] (unsigned char c) { return std::tolower (c); });
  return ext;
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
  for (const auto &[type, count] : types) {
    const int dim = gmsh_type_dim (type);
    if (dim >= 0) {
      per_dim[dim] += count;
    }
  }
  int max_dim = 0;
  for (int d = 3; d >= 1; --d) {
    if (per_dim[d] > 0) {
      max_dim = d;
      break;
    }
  }
  msh["elements_per_dim"] = { per_dim[0], per_dim[1], per_dim[2], per_dim[3] };
  msh["max_dim"] = max_dim;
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

t8gui_files::t8gui_files (std::string session_dir_in)
  : start_dir (fs::current_path ().string ()), session_dir (std::move (session_dir_in))
{
  fs::create_directories (fs::path (session_dir) / "uploads");
  fs::create_directories (fs::path (session_dir) / "exports");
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
  /* Only facts for the Open dialog: whether t8code can read a file is for t8code to say. */
  if (ext == ".msh") {
    result["format"] = "msh";
    std::ifstream in (path);
    std::string line;
    std::getline (in, line);
    nlohmann::json msh = nlohmann::json::object ();
    if (line.rfind ("$MeshFormat", 0) == 0) {
      std::string version;
      int file_type = 0;
      in >> version >> file_type;
      std::getline (in, line);
      msh["version"] = version;
      msh["binary"] = file_type == 1;
      if (file_type == 0) {
        sniff_msh (in, version, msh);
      }
    }
    result["msh"] = msh;
    result["suggested_dim"] = msh.value ("max_dim", 0) > 0 ? msh["max_dim"].get<int> () : 3;
    const fs::path brep = fs::path (path).replace_extension (".brep");
    result["brep"] = fs::exists (brep, ec);
  }
  else if (ext == ".vtu" || ext == ".vtp" || ext == ".pvtu" || ext == ".pvtp") {
    result["format"] = "vtk";
  }
  else if (ext == ".foam") {
    result["format"] = "openfoam";
    nlohmann::json foam;
    sniff_openfoam (path, foam);
    result["openfoam"] = foam;
  }
  else {
    result["format"] = "unknown";
  }
  return result;
}
