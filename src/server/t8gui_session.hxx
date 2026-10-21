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

/** \file t8gui_session.hxx
 * The t8code worker as seen from the server: starting it with the chosen number of MPI processes, sending
 * commands one at a time, recording the pipeline (journal) for replay, and noticing crashes.
 */

#pragma once

#include "t8gui_events.hxx"
#include "t8gui_process.hxx"

#include <nlohmann/json.hpp>

#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

/** Where a report was written and, for a crash, what the worker printed (see t8gui_session_config::on_crash). */
struct t8gui_report_info
{
  std::string report;  /**< Directory of the report, empty if none was written. */
  std::string archive; /**< The directory packed into one .tar.gz file next to it, empty if packing failed. */
  std::string output;  /**< Crashes: what all ranks printed, unchanged: since the crashed command started, or since
                            the worker started if it was idle. */
};

struct t8gui_session_config
{
  std::string worker_path;           /**< The t8gui-worker executable. */
  std::vector<std::string> launcher; /**< Launcher words; "{np}" is replaced. Empty: run the worker directly. */
  bool local_ranks = true;           /**< The ranks run on this machine (their pids may be signalled). */
  std::string runtime_dir;           /**< Private directory for the worker socket. */
  long long max_elements = 50000000;
  std::string log_level = "production";
  std::string python = "python3"; /**< Passed to the worker; empty: --no-python. */
  int connect_timeout_s = 120;
  /** Called when the worker dies unexpectedly, or is killed while it runs a command (it may have hung), before the
   * new state is published. Gets the circumstances: t8gui_session::report_context and {message, command (the request
   * that was running, null if the worker was idle), command_started, killed_by_user}. Returns the crash report it
   * wrote and what the worker printed about the crash. */
  std::function<t8gui_report_info (const nlohmann::json &crash)> on_crash;
};

/** Outcome of one worker command. */
struct t8gui_command_result
{
  bool ok = false;           /**< The worker executed the command successfully. */
  nlohmann::json reply;      /**< The worker's reply (on success or a worker-side error). */
  std::vector<char> payload; /**< Binary payload of the reply. */
  std::string error;         /**< Error message (transport problems or the worker's error). */
};

class t8gui_session {
 public:
  enum class state { stopped, starting, running, crashed };

  t8gui_session (t8gui_session_config config, t8gui_events &events);
  ~t8gui_session ();

  /** Start the worker on \a np processes and wait until it is connected. Blocks. */
  bool
  start (int np, std::string &error);

  /** Shut the worker down gracefully (waits for a running command), escalating to signals if needed. */
  void
  stop ();

  /** Kill the worker immediately, e.g. to abort a runaway command. */
  void
  kill ();

  /** Send one command and wait for the reply. Thread safe; commands are serialized.
   * \param [in] request  {"cmd": ..., "args": {...}}; the id is assigned here.
   * \param [in] journal  Record the command in the journal if it succeeds. */
  t8gui_command_result
  execute (nlohmann::json request, bool journal);

  /** Re-run every journaled command on the current worker (after a restart). */
  bool
  replay (std::string &error);

  /** Status for the browser. Thread safe. */
  nlohmann::json
  status () const;

  nlohmann::json
  journal () const;

  void
  set_journal (const nlohmann::json &journal);

  /** The worker's "hello" reply (capabilities, catalogs). */
  nlohmann::json
  hello () const;

  /** What a report needs to know about the worker: {np, launch (command line), started_at, hello (the worker's hello
   * reply), journal}. Thread safe. */
  nlohmann::json
  report_context () const;

  bool
  running () const;

 private:
  void
  set_state (state new_state, const std::string &message = "");

  t8gui_command_result
  execute_locked (nlohmann::json request, bool journal);

  /** The connection broke while \a request was running. \return the error message for the command. */
  std::string
  worker_lost (const nlohmann::json &request);

  /** Log the loss of the worker, have a crash report written (unless the user killed an idle worker) and publish
   * the new state. \a command is the request that was running, null if the worker was idle. */
  void
  report_loss (const std::string &text, const nlohmann::json &command, bool by_user);

  void
  drain (int fd, const std::string &source);

  void
  monitor (pid_t pid);

  bool
  wait_for_exit (int timeout_ms);

  /** Wait until the worker's output pipes are at their end, so its last words are in the log. */
  bool
  wait_for_output (int timeout_ms);

  void
  signal_workers (int signal_number);

  void
  join_threads ();

  t8gui_session_config config;
  t8gui_events &events;

  /** Held while talking to the worker (one command at a time) and while starting/stopping. */
  mutable std::mutex command_mutex;
  /** Protects the fields below. */
  mutable std::mutex state_mutex;
  std::condition_variable exited_changed;

  state current = state::stopped;
  std::string message;
  int np = 0;
  t8gui_child child;
  int socket_fd = -1;
  bool exited = false;
  int exit_status = 0;
  bool killed_by_user = false;
  bool stopping = false;
  nlohmann::json hello_reply;
  nlohmann::json journal_entries = nlohmann::json::array ();
  std::string busy_command;
  double busy_since = 0;
  long long next_request_id = 1;
  double started_at = 0;
  std::string launch_command;   /**< Command line the worker was started with. */
  int open_streams = 0;         /**< Output pipes of the worker that are not at their end yet. */
  bool loss_handled = false;    /**< The end of the current worker has been reported (by the command or the monitor). */
  t8gui_report_info last_crash; /**< The crash report about the last worker and what it printed, empty if none. */
  std::vector<std::thread> threads;
};
