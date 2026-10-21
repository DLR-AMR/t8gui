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
 * Starting child processes: the MPI launcher from the multithreaded server, Python from the worker.
 */

#pragma once

#include <string>
#include <sys/types.h>
#include <vector>

/** A started child process. */
struct t8gui_child
{
  pid_t pid = -1;
  int stdin_fd = -1;  /**< Write end of the child's stdin, if piped. */
  int stdout_fd = -1; /**< Read end of the child's stdout. */
  int stderr_fd = -1; /**< Read end of the child's stderr, if piped. */
};

/** How a child is connected to its parent. */
struct t8gui_spawn_options
{
  bool pipe_stdin = false; /**< Pipe stdin (t8gui_child::stdin_fd) instead of reading /dev/null. */
  bool pipe_stderr = true; /**< Pipe stderr; otherwise the child writes to the parent's stderr. */
  bool new_session = true; /**< Lead a new session, so the whole tree can be signalled at once. Otherwise stay in
                             * the parent's process group and get killed when the parent dies. */
};

/** Start a process with stdout piped (and stdin and stderr as \a options say).
 * \param [in]  argv       Program and arguments; the program is searched in PATH.
 * \param [in]  extra_env  Additional "NAME=value" entries; they override inherited variables.
 * \param [out] child      The started process.
 * \param [out] error      Reason for failure.
 * \param [in]  options    How the child is connected.
 */
bool
t8gui_spawn (const std::vector<std::string> &argv, const std::vector<std::string> &extra_env, t8gui_child &child,
             std::string &error, const t8gui_spawn_options &options = {});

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
