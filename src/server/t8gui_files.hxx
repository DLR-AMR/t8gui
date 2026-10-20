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

/** \file t8gui_files.hxx
 * Server-side file access: browsing the file system with the rights of the user running t8gui, uploads,
 * inspection of mesh files and conversion/meshing with gmsh.
 */

#pragma once

#include "t8gui_events.hxx"

#include <nlohmann/json.hpp>

#include <mutex>
#include <string>
#include <vector>

class t8gui_files {
 public:
  /** \param session_dir  Private directory of this server run (uploads, converted files, exports).
   *  \param gmsh         Path of the gmsh executable, or empty if gmsh is not available. */
  t8gui_files (std::string session_dir, std::string gmsh, t8gui_events &events);

  /** Canonicalize the absolute \a path, resolving symbolic links. */
  bool
  resolve (const std::string &path, std::string &resolved, std::string &error) const;

  /** Starting points of the file browser: [{path, label, kind}] with kind "start" (the directory t8gui was
   * started in), "home", "root" (/) and "uploads". */
  nlohmann::json
  locations () const;

  /** Directory listing: {path, parent, entries: [{name, path, type, size, mtime}]}. */
  bool
  list (const std::string &path, nlohmann::json &result, std::string &error) const;

  /** Store an uploaded file in the session directory; returns its path. */
  bool
  store_upload (const std::string &filename, const std::string &content, std::string &path, std::string &error);

  /** Inspect a mesh file without reading it into t8code. For Gmsh files: format version, ASCII/binary,
   * number of elements per dimension, element types, whether t8code can read it directly. For the .foam file of an
   * OpenFOAM case: which polyMesh files are missing, compressed or binary, and the number of cells. */
  nlohmann::json
  sniff (const std::string &path) const;

  /** Convert a Gmsh file to ASCII MSH 4.1 (optionally first order) with gmsh. */
  bool
  gmsh_convert (const std::string &input, bool first_order, std::string &output, std::string &error);

  /** Mesh a CAD or STL file (.step, .brep, .iges, .stl) with gmsh into ASCII MSH 4.1. With \a with_cad the nodes get
   * parametric coordinates and the model is saved as a .brep next to the mesh, for t8code's CAD geometry. */
  bool
  gmsh_mesh (const std::string &input, int dim, double mesh_size, bool recombine, bool with_cad, std::string &output,
             std::string &error);

  /** gmsh version string, empty if gmsh is not available. */
  std::string
  gmsh_version () const;

  const std::string &
  session_directory () const
  {
    return session_dir;
  }

  std::string
  export_directory () const;

 private:
  std::string
  unique_path (const std::string &directory, const std::string &name) const;

  /** Run gmsh on \a input (a mesh or CAD format, checked by the caller) with t8gui's \a commands after the
   * input is merged; \a outputs are the paths that the commands write. Returns whether gmsh succeeded. */
  bool
  run_gmsh (const std::string &input, const std::vector<std::string> &outputs, const std::string &commands,
            int timeout_s);

  std::string start_dir; /**< Working directory at startup, where the file browser opens first. */
  std::string session_dir;
  std::string gmsh_path;
  std::string gmsh_version_string;
  t8gui_events &events;
  mutable std::mutex mutex;
};
