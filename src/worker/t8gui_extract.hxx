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

/** \file t8gui_extract.hxx
 * Geometry export for the browser.
 *
 * The mesh payload ("T8GM") is a binary blob:
 *   offset  0: char[4]  "T8GM"
 *   offset  4: uint32   format version (1)
 *   offset  8: uint32   size of the JSON header in bytes (a multiple of 8)
 *   offset 12: uint32   reserved (0)
 *   offset 16: JSON header, padded with spaces
 *   then the data section. Every array starts at an 8 byte aligned offset relative to the data section.
 *
 * The header lists the arrays (name, dtype, components, count, offset, role, ...). Geometry arrays:
 *   points        f32 x 3   unique points, relative to "origin" (f64, in the header)
 *   cell_types    u8        t8code shape of each cell (0 vertex ... 7 pyramid)
 *   connectivity  u32       point ids of each cell in VTK corner order, cells concatenated. With "curved": true in
 *                           the header, the corners of a cell are followed by the middle of each of its edges, as in
 *                           VTK's quadratic cells (VTK_QUADRATIC_QUAD, ...).
 * Field arrays (role "field"): tree_id (u32), level (u8, forests only), volume (f32), and for every field of element
 * data "data:<name>" (f64, with its components, "element_data": true). The header's "data_revision" tells which
 * version of the element data the payload holds.
 * Implicit fields: the global element id is the cell index, and the owning rank follows from
 * "cells_per_rank" (cells are ordered by rank, i.e. along the space-filling curve). For a cmesh these are the trees
 * each rank owns (t8gui_cmesh_trees_per_rank), empty for a replicated cmesh.
 */

#pragma once

#include "t8gui_worker.hxx"

#include <vector>

/** Build the mesh payload of an object. Collective; the payload is only filled on rank 0.
 * \param [in] rank    -1 for the whole object. For a forest, a process: only its leaves and then its ghost leaves,
 *                     with the arrays element_id (f64), mpi_rank (u32, the owner) and ghost (u8) per cell (role
 *                     "cell"), and "rank" and "num_local" in the header.
 * \param [in] curved  Add the middle of each edge, mapped through the geometry, to every cell.
 */
void
t8gui_mesh_payload (t8gui_worker &worker, t8gui_object &object, std::vector<char> &payload, int rank = -1,
                    bool curved = false);

/** Details of one element of a forest (or one tree of a cmesh): coordinates, level, neighbors, ...
 * Collective; the result is only valid on rank 0. \a gid must be a valid global id. */
t8gui_json
t8gui_element_details (t8gui_worker &worker, t8gui_object &object, t8_gloidx_t gid);

/** Volume (length/area) of a cell from its corners in VTK order. */
double
t8gui_cell_volume (int shape, const double (*corners)[3]);
