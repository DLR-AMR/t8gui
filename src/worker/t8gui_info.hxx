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

/** \file t8gui_info.hxx
 * Summaries of cmeshes and forests (counts, histograms, distribution over the processes).
 */

#pragma once

#include "t8gui_worker.hxx"

#include <vector>

/** Compute the info of a cmesh object. Collective; the result is identical on all ranks. */
t8gui_json
t8gui_cmesh_info (t8gui_worker &worker, t8_cmesh_t cmesh);

/** Compute the info of a forest object. Collective; the result is identical on all ranks.
 * \param [in] tree_classes  Global number of trees per eclass, inherited from the cmesh. */
t8gui_json
t8gui_forest_info (t8gui_worker &worker, t8gui_object &object, const t8gui_json &tree_classes);

/** For each local tree of a cmesh, whether this rank is the unique owner (lowest rank holding it). Collective.
 * \param [out] first_owned  Global id of the first tree owned by this rank.
 * \param [out] num_owned    Number of trees owned by this rank (they are contiguous). */
void
t8gui_cmesh_owned_trees (t8gui_worker &worker, t8_cmesh_t cmesh, t8_gloidx_t &first_owned, t8_locidx_t &num_owned);

/** The number of trees each rank owns (see t8gui_cmesh_owned_trees), in the order of the ranks, which is also the
 * order of the trees. Empty for a replicated cmesh: every rank holds every tree, so no rank stands out. Collective;
 * the result is identical on all ranks. */
std::vector<long long>
t8gui_cmesh_trees_per_rank (t8gui_worker &worker, t8_cmesh_t cmesh);

/** Resident memory of every rank in bytes (gathered on all ranks). Collective. */
t8gui_json
t8gui_memory_usage (t8gui_worker &worker);
