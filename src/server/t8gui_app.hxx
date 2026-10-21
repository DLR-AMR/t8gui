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

/** \file t8gui_app.hxx
 * Configuration and components of a running t8gui server.
 */

#pragma once

#include "t8gui_events.hxx"
#include "t8gui_files.hxx"
#include "t8gui_session.hxx"

#include <nlohmann/json.hpp>

#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace httplib
{
class Server;
}

struct t8gui_server_config
{
  std::string host = "127.0.0.1";
  int port = 8080;
  bool strict_port = false;
  int np = 0;             /**< Start the worker right away with this many processes (0: ask in the browser). */
  std::string launcher;   /**< Launcher template; "{np}" is replaced. "none": run the worker directly. */
  std::string mpi_flavor; /**< Description of the detected MPI launcher. */
  std::string worker;
  std::string static_dir;
  std::string token; /**< Empty: no authentication. */
  std::vector<std::string> allowed_hosts;
  long long max_elements = 50000000;
  long long max_upload_mb = 2048;
  std::string log_level = "production";
  std::string python = "python3"; /**< Interpreter for element data from Python functions; empty: switched off. */
  std::string report_dir;         /**< Crash reports go into subdirectories of this directory. */
  bool open_browser = false;
};

struct t8gui_app
{
  t8gui_server_config config;
  t8gui_events events;
  std::unique_ptr<t8gui_files> files;
  std::unique_ptr<t8gui_session> session;
  std::string hostname;
  int cores = 1;

  /** Cached object list of the worker, refreshed after every change. */
  std::mutex objects_mutex;
  nlohmann::json objects = nlohmann::json::array ();

  /** Ask the worker for its objects, cache and publish them. */
  void
  refresh_objects ();

  nlohmann::json
  status ();
};

/** Check that the worker can be started on \a np processes. There is no upper limit: Open MPI is started with
 * --oversubscribe, MPICH oversubscribes by itself, and idle ranks sleep. The browser asks before it starts more
 * processes than there are cores. */
bool
t8gui_check_np (const t8gui_server_config &config, int np, std::string &error);

/** Register all HTTP routes and the authentication filter. */
void
t8gui_install_routes (httplib::Server &server, t8gui_app &app);
