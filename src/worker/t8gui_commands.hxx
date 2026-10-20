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

/** \file t8gui_commands.hxx
 * The worker's command set.
 *
 * A request is {"id": any, "cmd": "<command>", "args": {...}}, a reply is
 * {"id": <same>, "ok": true, "result": {...}} or {"id": <same>, "ok": false, "error": "<message>"}.
 *
 * Every request first passes \ref t8gui_command_prepare on rank 0, which validates and normalizes the arguments
 * (fills defaults, checks ranges, rejects anything that would make t8code abort). Only valid requests are
 * broadcast and executed by all ranks with \ref t8gui_command_execute. Executing never throws: after
 * validation all accessed JSON members exist and have the expected types.
 *
 * Commands: hello, object.list, cmesh.example, cmesh.msh, cmesh.openfoam, cmesh.p4est, cmesh.vtk, cmesh.partition,
 * forest.uniform, forest.adapt, forest.partition, forest.balance, forest.remove_hanging_nodes,
 * forest.discard_subelements, object.info, object.mesh, object.element, object.delete, object.rename,
 * object.export_vtk, worker.log_level, worker.memory, shutdown.
 */

#pragma once

#include "t8gui_worker.hxx"

#include <vector>

/** Validate and normalize a request. Runs on rank 0 only.
 * \param [in]     worker   The worker.
 * \param [in,out] request  The request; its arguments are normalized in place.
 * \param [out]    reply    The error reply if the request is rejected.
 * \return true if the request is valid and may be broadcast.
 */
bool
t8gui_command_prepare (t8gui_worker &worker, t8gui_json &request, t8gui_json &reply);

/** Execute a prepared request on all ranks. Collective.
 * \param [in]  worker   The worker.
 * \param [in]  request  A request that passed \ref t8gui_command_prepare.
 * \param [out] reply    The reply (valid on rank 0).
 * \param [out] payload  Binary payload of the reply, e.g. a mesh (valid on rank 0).
 */
void
t8gui_command_execute (t8gui_worker &worker, const t8gui_json &request, t8gui_json &reply, std::vector<char> &payload);
