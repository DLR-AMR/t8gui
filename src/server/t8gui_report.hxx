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
 * Reports. When the worker dies, or when the user reports a problem that did not crash it (a mesh that looks wrong),
 * everything needed to understand and reproduce it goes into a new directory:
 *  - report.md: what happened, the versions and the machine, the command that crashed, the pipeline and the log
 *    of the server and all ranks;
 *  - replay.json: the pipeline steps and the command that crashed, for t8gui-worker --script;
 *  - screenshot.png: the view in the browser, if the user sent one with a report;
 *  - files/: copies of uploaded input files, which are deleted when the server stops.
 * The directory is also packed into <directory>.tar.gz next to it, the one file to attach to an issue. Since reports
 * are meant to be shared, they name neither the user nor the machine, nor the directories of input files.
 */

#pragma once

#include "t8gui_session.hxx"

#include <nlohmann/json.hpp>

#include <string>

struct t8gui_app;

/** Write a crash report into a new directory below the report directory of \a app.
 * \param [in] crash  The circumstances, as passed to t8gui_session_config::on_crash.
 * \return the paths of the new directory and its archive, empty if they could not be written (the reason is logged),
 *         and what the worker printed before the crash. */
t8gui_report_info
t8gui_write_crash_report (t8gui_app &app, const nlohmann::json &crash);

/** Write a report about a problem the user sees although the worker did not crash, into a new directory below the
 * report directory of \a app. It has what a crash report has except the command, and what the user describes.
 * \param [in] context      t8gui_session::report_context
 * \param [in] description  What the user sees, may be empty.
 * \param [in] screenshot   A PNG image of the view, may be empty.
 * \return the paths of the new directory and its archive, empty if they could not be written (the reason is logged).
 */
t8gui_report_info
t8gui_write_user_report (t8gui_app &app, const nlohmann::json &context, const std::string &description,
                         const std::string &screenshot);
