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

/** \file t8gui_process.hxx
 * Starting child processes (the MPI launcher, gmsh) from the multithreaded server.
 */

#pragma once

#include <string>
#include <sys/types.h>
#include <vector>

/** A started child process. It leads its own process group, so the whole tree can be signalled at once. */
struct t8gui_child
{
  pid_t pid = -1;
  int stdout_fd = -1; /**< Read end of the child's stdout. */
  int stderr_fd = -1; /**< Read end of the child's stderr. */
};

/** Start a process in a new session with stdin from /dev/null and stdout/stderr piped.
 * \param [in]  argv       Program and arguments; the program is searched in PATH.
 * \param [in]  extra_env  Additional "NAME=value" entries; they override inherited variables.
 * \param [out] child      The started process.
 * \param [out] error      Reason for failure.
 */
bool
t8gui_spawn (const std::vector<std::string> &argv, const std::vector<std::string> &extra_env, t8gui_child &child,
             std::string &error);

/** Run a process to completion and capture stdout and stderr together.
 * \param [in]  argv       Program and arguments.
 * \param [out] output     Everything the process printed.
 * \param [in]  timeout_s  The process group is killed after this many seconds.
 * \return the exit code, or -1 if the process could not be started, was killed or timed out.
 */
int
t8gui_run (const std::vector<std::string> &argv, std::string &output, int timeout_s);

/** Split a command line into words. Supports single and double quotes; no other shell syntax. */
std::vector<std::string>
t8gui_split_command (const std::string &command);

/** Random hexadecimal string from /dev/urandom. */
std::string
t8gui_random_hex (size_t bytes);

/** Find an executable: absolute/relative paths are checked directly, plain names are searched in PATH.
 * \return the full path or an empty string. */
std::string
t8gui_find_executable (const std::string &name);
