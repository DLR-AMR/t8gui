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
 * Server-side file access: browsing the file system with the rights of the user running t8gui, uploads and
 * inspection of mesh files.
 */

#pragma once

#include <nlohmann/json.hpp>

#include <mutex>
#include <string>

class t8gui_files {
 public:
  /** \param session_dir  Private directory of this server run (uploads, exports). */
  explicit t8gui_files (std::string session_dir);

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

  /** Facts about a mesh file for the Open dialog, without reading it into t8code. For Gmsh files: format version,
   * ASCII/binary, number of elements per dimension, parametric node coordinates, a .brep next to it. For the .foam
   * file of an OpenFOAM case: which polyMesh files are missing, compressed or binary, and the number of cells. */
  nlohmann::json
  sniff (const std::string &path) const;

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

  std::string start_dir; /**< Working directory at startup, where the file browser opens first. */
  std::string session_dir;
  mutable std::mutex mutex;
};
