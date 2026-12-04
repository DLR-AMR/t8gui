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

/** \file t8gui_element_data.hxx
 * Element data of forests: named fields of doubles, with one or more components per leaf element.
 *
 * A field is created on a forest by a generator (a constant, a linear function or a Gaussian of the element center,
 * or a Python function, see t8gui_python.hxx). t8code stores no element data itself, but it offers what is needed to
 * carry the fields to the forests derived from a forest. t8gui uses them in the order of t8code's mesh handle
 * (mesh::commit):
 *  1. adapt (not recursively) and balance (without repartitioning) in one commit,
 *  2. t8_forest_iterate_replace: refined elements take the value of their parent, a coarsened family gets the mean
 *     of its members, unchanged elements keep their value,
 *  3. partition in a commit of its own, then t8_forest_partition_data.
 * Without element data, the forest operations stay in one commit.
 *
 * t8_forest_iterate_replace relates only elements that are equal, children or parents of each other. So element
 * data can not follow recursive adaptation, the balancing of a forest that is not balanced yet (which may refine
 * by several levels), or the subelement operations; \ref t8gui_element_data_refusal names these cases.
 * The values of the ghost elements are exchanged with t8_forest_ghost_exchange_data when the view of one process is
 * shown (\ref t8gui_element_data_ghosts).
 */

#pragma once

#include "t8gui_worker.hxx"

#include <string>
#include <vector>

/** The catalog of generators, as sent to the GUI: [{id, label, description, params}]. */
t8gui_json
t8gui_element_data_catalog ();

/** Validate and normalize a forest.add_data request on rank 0: {forest, name, kind, params} for \a forest. */
bool
t8gui_element_data_validate (const t8gui_worker &worker, const t8gui_object &forest, t8gui_json &args,
                             std::string &error);

/** Compute a field for the local leaves of \a forest from validated arguments. Collective in the sense that every
 * rank computes its own elements; the forest is not changed.
 * \param [out] field  The new field.
 * \param [out] error  Why it failed on this rank (e.g. the Python traceback).
 */
bool
t8gui_element_data_compute (const t8gui_worker &worker, const t8gui_object &forest, const t8gui_json &args,
                            t8gui_element_data &field, std::string &error);

/** Add \a field to \a forest, replacing a field of the same name. */
void
t8gui_element_data_set (t8gui_object &forest, t8gui_element_data &&field);

/** Remove the field \a name from \a forest. \return false if there is none. */
bool
t8gui_element_data_remove (t8gui_object &forest, const std::string &name);

/** Summary of the fields of a forest for its info: [{name, components, range ([min, max] per component, null
 * without finite values), generator}]. Collective. */
t8gui_json
t8gui_element_data_info (const t8gui_worker &worker, const t8gui_object &forest);

/** Why element data can not follow a forest operation, or "" if it can. Non-collective.
 * \param [in] forest  The source forest.
 * \param [in] cmd     The command (forest.adapt, forest.balance, ...).
 * \param [in] args    Its normalized arguments.
 */
std::string
t8gui_element_data_refusal (const t8gui_object &forest, const std::string &cmd, const t8gui_json &args);

/** Interpolate fields from \a from to \a to, which is \a from adapted and/or balanced on the same processes, with
 * t8_forest_iterate_replace. Collective. */
std::vector<t8gui_element_data>
t8gui_element_data_replace (t8_forest_t from, t8_forest_t to, const std::vector<t8gui_element_data> &data);

/** Repartition fields from \a from to \a to, the same elements on other processes, with t8_forest_partition_data.
 * Collective. */
std::vector<t8gui_element_data>
t8gui_element_data_partition (t8_forest_t from, t8_forest_t to, const std::vector<t8gui_element_data> &data);

/** The values of \a field on the ghost elements of this process, in t8code's ghost order, as
 * t8_forest_ghost_exchange_data delivers them from their owners. Collective. */
std::vector<double>
t8gui_element_data_ghosts (t8_forest_t forest, const t8gui_element_data &field);

/** The absolute gradient of \a field on each local leaf of \a forest: the largest difference quotient
 * |u_N - u_E| / |centroid_N - centroid_E| over all face neighbors N of the element E (0 without neighbors). u is the
 * component \a component of the field, or the Euclidean length of all its components if \a magnitude. Needs a ghost
 * layer on more than one process. Collective. */
std::vector<double>
t8gui_element_data_gradient (t8_forest_t forest, const t8gui_element_data &field, bool magnitude, int component);
