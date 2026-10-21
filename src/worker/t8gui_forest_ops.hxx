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

/** \file t8gui_forest_ops.hxx
 * Construction of forests: uniform refinement, adaptation by several criteria, partition, balance and the
 * subelement operations; and the repartition of a cmesh.
 *
 * All construction functions are collective and keep the source object alive: they take an extra reference
 * of the source cmesh/forest before handing it to t8code, which consumes one reference.
 */

#pragma once

#include "t8gui_worker.hxx"

#include <string>

/** Validate a uniform refinement request on rank 0 (level within the scheme's maximum, element budget).
 * \param [in] worker      The worker.
 * \param [in] cmesh       The source cmesh object (its info holds the global tree counts per eclass).
 * \param [in] scheme      The scheme kind.
 * \param [in] level       The requested level.
 * \param [out] estimate   The number of elements the forest will have.
 * \param [out] error      Reason for rejection.
 */
bool
t8gui_uniform_validate (t8gui_worker &worker, const t8gui_object &cmesh, t8gui_scheme_kind scheme, int level,
                        long long &estimate, std::string &error);

/** Build a uniform forest. Collective. */
t8_forest_t
t8gui_forest_uniform (t8gui_worker &worker, t8_cmesh_t cmesh, t8gui_scheme_kind scheme, int level, bool ghost);

/** Can the subelement scheme resolve the hanging nodes of a forest with these trees (\a tree_classes counts trees
 * per element class)? t8code implements it for quadrilaterals and triangles. */
bool
t8gui_resolves_hanging_nodes (t8gui_worker &worker, const t8gui_json &tree_classes);

/** Validate and normalize an adapt request on rank 0. See the protocol documentation for the criteria. */
bool
t8gui_adapt_validate (t8gui_worker &worker, const t8gui_object &forest, t8gui_json &args, std::string &error);

/** Adapt a forest by a validated criterion, optionally followed by partition and balance. In the subelement scheme,
 * existing subelements are discarded first (selected subelements stand for their element), and with
 * resolve_hanging_nodes the result is balanced and made conforming with new subelements. Collective.
 * \param [out] element_data  The element data of \a from, carried to the new forest (see t8gui_element_data.hxx).
 */
t8_forest_t
t8gui_forest_adapt (t8gui_worker &worker, const t8gui_object &from, const t8gui_json &args,
                    std::vector<t8gui_element_data> &element_data);

/** Repartition a forest (families are kept on one process). Collective. */
t8_forest_t
t8gui_forest_partition (t8_forest_t from, bool ghost);

/** 2:1 balance a forest; the elements stay on their processes. Collective. */
t8_forest_t
t8gui_forest_balance (t8_forest_t from, bool ghost);

/** Resolve hanging nodes with subelements; balances first if \a balanced is false. Collective. */
t8_forest_t
t8gui_forest_remove_hanging_nodes (t8_forest_t from, bool balanced);

/** Remove all subelements of a forest that has subelements. Collective. */
t8_forest_t
t8gui_forest_discard_subelements (t8_forest_t from);

/** Validate and normalize a cmesh repartition request on rank 0. \a args holds the source cmesh and a mode:
 * - "uniform": t8code divides the elements of a uniform refinement to \a level (default 0, one element per tree) with
 *   \a scheme (default "default") evenly among the processes; a tree may then be shared by neighboring processes.
 * - "ranges": \a first_trees lists the first tree of each process, one entry per process: starting at 0, not
 *   decreasing, at most the number of trees. A process gets the trees up to the next process's first tree, so it is
 *   empty if both are equal. Since the list depends on the number of processes, a replay on another number fails.
 */
bool
t8gui_cmesh_partition_validate (t8gui_worker &worker, const t8gui_object &cmesh, t8gui_json &args, std::string &error);

/** Repartition a cmesh as validated by \ref t8gui_cmesh_partition_validate. Collective. */
t8_cmesh_t
t8gui_cmesh_partition (t8gui_worker &worker, t8_cmesh_t from, const t8gui_json &args);
