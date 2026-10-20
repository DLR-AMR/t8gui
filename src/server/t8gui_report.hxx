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

/** \file t8gui_report.hxx
 * Crash reports. When the worker dies, everything needed to understand and reproduce it goes into a new directory:
 *  - report.md: what happened, the versions and the machine, the command that crashed, the pipeline and the log
 *    of the server and all ranks;
 *  - replay.json: the pipeline steps and the command that crashed, for t8gui-worker --script;
 *  - files/: copies of uploaded input files, which are deleted when the server stops.
 */

#pragma once

#include "t8gui_session.hxx"

#include <nlohmann/json.hpp>

struct t8gui_app;

/** Write a crash report into a new directory below the report directory of \a app.
 * \param [in] crash  The circumstances, as passed to t8gui_session_config::on_crash.
 * \return the path of the new directory, empty if the report could not be written (the reason is logged), and the
 *         abort message and backtrace that the worker printed. */
t8gui_crash_info
t8gui_write_crash_report (t8gui_app &app, const nlohmann::json &crash);
