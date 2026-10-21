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

#include "t8gui_session.hxx"

#include <t8gui_protocol.hxx>
#include <t8gui_socket.hxx>

#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstring>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

namespace
{

double
now_seconds ()
{
  return std::chrono::duration<double> (std::chrono::system_clock::now ().time_since_epoch ()).count ();
}

const char *
state_name (t8gui_session::state s)
{
  switch (s) {
  case t8gui_session::state::stopped:
    return "stopped";
  case t8gui_session::state::starting:
    return "starting";
  case t8gui_session::state::running:
    return "running";
  case t8gui_session::state::crashed:
    return "crashed";
  }
  return "unknown";
}

bool
wait_readable (int fd, int timeout_ms)
{
  pollfd pfd { fd, POLLIN, 0 };
  int ready;
  do {
    ready = poll (&pfd, 1, timeout_ms);
  } while (ready < 0 && errno == EINTR);
  return ready > 0;
}

std::string
describe_exit (int status)
{
  if (WIFSIGNALED (status)) {
    const int sig = WTERMSIG (status);
    return "was killed by signal " + std::to_string (sig) + " (" + strsignal (sig) + ")";
  }
  if (WIFEXITED (status)) {
    return "exited with code " + std::to_string (WEXITSTATUS (status));
  }
  return "stopped";
}

}  // namespace

t8gui_session::t8gui_session (t8gui_session_config config_in, t8gui_events &events_in)
  : config (std::move (config_in)), events (events_in)
{
}

t8gui_session::~t8gui_session ()
{
  stop ();
}

void
t8gui_session::set_state (state new_state, const std::string &new_message)
{
  {
    std::lock_guard<std::mutex> lock (state_mutex);
    current = new_state;
    message = new_message;
  }
  events.publish ("session", status ());
}

bool
t8gui_session::running () const
{
  std::lock_guard<std::mutex> lock (state_mutex);
  return current == state::running;
}

nlohmann::json
t8gui_session::status () const
{
  std::lock_guard<std::mutex> lock (state_mutex);
  nlohmann::json s = { { "state", state_name (current) },
                       { "message", message },
                       { "np", np },
                       { "busy", !busy_command.empty () },
                       { "busy_command", busy_command },
                       { "busy_since", busy_since },
                       { "journal_length", journal_entries.size () },
                       { "started_at", started_at } };
  if (!last_crash.report.empty ()) {
    s["crash_report"] = last_crash.report;
  }
  if (!last_crash.archive.empty ()) {
    s["crash_archive"] = last_crash.archive;
  }
  if (!last_crash.output.empty ()) {
    s["crash_output"] = last_crash.output;
  }
  if (current == state::running && hello_reply.is_object ()) {
    s["t8code_version"] = hello_reply.value ("t8code_version", "");
    s["t8code_debug"] = hello_reply.value ("t8code_debug", false);
    s["libraries"] = hello_reply.value ("libraries", nlohmann::json::array ());
    s["capabilities"] = hello_reply.value ("capabilities", nlohmann::json::object ());
    s["hostname"] = hello_reply.value ("hostname", "");
    s["pids"] = hello_reply.value ("pids", nlohmann::json::array ());
    s["max_elements"] = hello_reply.value ("max_elements", 0LL);
  }
  return s;
}

nlohmann::json
t8gui_session::hello () const
{
  std::lock_guard<std::mutex> lock (state_mutex);
  return hello_reply;
}

nlohmann::json
t8gui_session::report_context () const
{
  std::lock_guard<std::mutex> lock (state_mutex);
  return { { "np", np },
           { "launch", launch_command },
           { "started_at", started_at },
           { "hello", hello_reply },
           { "journal", journal_entries } };
}

nlohmann::json
t8gui_session::journal () const
{
  std::lock_guard<std::mutex> lock (state_mutex);
  return journal_entries;
}

void
t8gui_session::set_journal (const nlohmann::json &journal)
{
  std::lock_guard<std::mutex> lock (state_mutex);
  journal_entries = journal.is_array () ? journal : nlohmann::json::array ();
}

void
t8gui_session::drain (int fd, const std::string &source)
{
  std::string pending;
  char buffer[8192];
  for (;;) {
    const ssize_t got = read (fd, buffer, sizeof (buffer));
    if (got < 0 && errno == EINTR) {
      continue;
    }
    if (got <= 0) {
      break;
    }
    pending.append (buffer, static_cast<size_t> (got));
    size_t newline;
    while ((newline = pending.find ('\n')) != std::string::npos) {
      std::string line = pending.substr (0, newline);
      if (!line.empty () && line.back () == '\r') {
        line.pop_back ();
      }
      events.log (source, line);
      pending.erase (0, newline + 1);
    }
    if (pending.size () > 65536) {
      events.log (source, pending);
      pending.clear ();
    }
  }
  if (!pending.empty ()) {
    events.log (source, pending);
  }
  close (fd);
  {
    std::lock_guard<std::mutex> lock (state_mutex);
    --open_streams;
  }
  exited_changed.notify_all ();
}

void
t8gui_session::monitor (pid_t pid)
{
  int status = 0;
  while (waitpid (pid, &status, 0) < 0 && errno == EINTR) {
  }
  bool idle_death = false;
  bool by_user = false;
  {
    std::lock_guard<std::mutex> lock (state_mutex);
    exited = true;
    exit_status = status;
    /* A death during a command is reported by the command (worker_lost), which knows what was running. */
    idle_death = current == state::running && !stopping && busy_command.empty () && !loss_handled;
    loss_handled = loss_handled || idle_death;
    by_user = killed_by_user;
    if (idle_death && socket_fd >= 0) {
      /* Wake up any reader; the descriptor itself is only closed under the command mutex. */
      shutdown (socket_fd, SHUT_RDWR);
    }
  }
  exited_changed.notify_all ();
  if (idle_death) {
    report_loss (by_user ? "The t8code worker was killed." : "The t8code worker " + describe_exit (status) + ".",
                 nullptr, by_user);
  }
}

bool
t8gui_session::wait_for_exit (int timeout_ms)
{
  std::unique_lock<std::mutex> lock (state_mutex);
  return exited_changed.wait_for (lock, std::chrono::milliseconds (timeout_ms),
                                  [this] { return exited || child.pid <= 0; });
}

bool
t8gui_session::wait_for_output (int timeout_ms)
{
  std::unique_lock<std::mutex> lock (state_mutex);
  return exited_changed.wait_for (lock, std::chrono::milliseconds (timeout_ms), [this] { return open_streams == 0; });
}

void
t8gui_session::signal_workers (int signal_number)
{
  pid_t pid;
  std::vector<long long> pids;
  {
    std::lock_guard<std::mutex> lock (state_mutex);
    pid = exited ? -1 : child.pid;
    if (config.local_ranks && hello_reply.is_object () && hello_reply.contains ("pids")) {
      pids = hello_reply["pids"].get<std::vector<long long>> ();
    }
  }
  if (pid > 0) {
    ::kill (-pid, signal_number);
  }
  if (signal_number == SIGKILL) {
    /* Launchers may move ranks into their own process groups. */
    for (const long long rank_pid : pids) {
      if (rank_pid > 1) {
        ::kill (static_cast<pid_t> (rank_pid), SIGKILL);
      }
    }
  }
}

void
t8gui_session::join_threads ()
{
  for (std::thread &t : threads) {
    if (t.joinable ()) {
      t.join ();
    }
  }
  threads.clear ();
}

bool
t8gui_session::start (int new_np, std::string &error)
{
  std::lock_guard<std::mutex> command_lock (command_mutex);
  {
    std::lock_guard<std::mutex> lock (state_mutex);
    if (current == state::running || current == state::starting) {
      error = "the worker is already running";
      return false;
    }
    if (socket_fd >= 0) {
      close (socket_fd);
      socket_fd = -1;
    }
  }
  join_threads ();
  set_state (state::starting, "Starting t8code on " + std::to_string (new_np) + " process(es)");

  const std::string socket_path = config.runtime_dir + "/worker.sock";
  unlink (socket_path.c_str ());
  const int listen_fd = socket (AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  sockaddr_un addr {};
  addr.sun_family = AF_UNIX;
  std::strncpy (addr.sun_path, socket_path.c_str (), sizeof (addr.sun_path) - 1);
  if (listen_fd < 0 || socket_path.size () >= sizeof (addr.sun_path)
      || bind (listen_fd, reinterpret_cast<sockaddr *> (&addr), sizeof (addr)) != 0 || listen (listen_fd, 1) != 0) {
    error = std::string ("cannot create the worker socket: ") + std::strerror (errno);
    if (listen_fd >= 0) {
      close (listen_fd);
    }
    set_state (state::stopped, error);
    return false;
  }
  chmod (socket_path.c_str (), 0600);

  const std::string secret = t8gui_random_hex (16);
  std::vector<std::string> argv;
  for (const std::string &word : config.launcher) {
    std::string replaced = word;
    const size_t pos = replaced.find ("{np}");
    if (pos != std::string::npos) {
      replaced.replace (pos, 4, std::to_string (new_np));
    }
    argv.push_back (replaced);
  }
  argv.insert (argv.end (), { config.worker_path, "--connect", "unix:" + socket_path, "--max-elements",
                              std::to_string (config.max_elements), "--log-level", config.log_level });
  if (config.python.empty ()) {
    argv.push_back ("--no-python");
  }
  else {
    argv.insert (argv.end (), { "--python", config.python });
  }
  std::string command_line;
  for (const std::string &word : argv) {
    command_line += (command_line.empty () ? "" : " ") + word;
  }
  events.log ("server", "$ " + command_line);

  t8gui_child new_child;
  if (!t8gui_spawn (argv, { "T8GUI_WORKER_SECRET=" + secret }, new_child, error)) {
    close (listen_fd);
    unlink (socket_path.c_str ());
    set_state (state::stopped, error);
    return false;
  }
  {
    std::lock_guard<std::mutex> lock (state_mutex);
    child = new_child;
    exited = false;
    exit_status = 0;
    killed_by_user = false;
    stopping = false;
    np = new_np;
    hello_reply = nlohmann::json ();
    launch_command = command_line;
    open_streams = 2;
    loss_handled = false;
    last_crash = t8gui_report_info ();
  }
  threads.emplace_back (&t8gui_session::drain, this, new_child.stdout_fd, std::string ("worker"));
  threads.emplace_back (&t8gui_session::drain, this, new_child.stderr_fd, std::string ("worker-stderr"));
  threads.emplace_back (&t8gui_session::monitor, this, new_child.pid);

  /* Wait for rank 0 to connect, but give up early if the job dies. */
  int fd = -1;
  const auto deadline = std::chrono::steady_clock::now () + std::chrono::seconds (config.connect_timeout_s);
  while (fd < 0) {
    bool dead;
    int status;
    {
      std::lock_guard<std::mutex> lock (state_mutex);
      dead = exited;
      status = exit_status;
    }
    if (dead) {
      error = "the worker " + describe_exit (status) + " before it connected (see the log)";
      break;
    }
    if (std::chrono::steady_clock::now () > deadline) {
      error = "the worker did not connect within " + std::to_string (config.connect_timeout_s) + " s";
      break;
    }
    fd = t8gui_tcp_accept (listen_fd, 250);
  }
  close (listen_fd);
  unlink (socket_path.c_str ());

  if (fd >= 0) {
    std::string text;
    std::vector<char> binary;
    if (!wait_readable (fd, 30000) || !t8gui_read_frame (fd, text, binary)) {
      error = "the worker connected but did not identify itself";
    }
    else {
      const nlohmann::json hello_frame = nlohmann::json::parse (text, nullptr, false);
      if (hello_frame.is_discarded () || hello_frame.value ("event", "") != "connected"
          || hello_frame.value ("secret", "") != secret || hello_frame.value ("protocol", 0) != 1) {
        error = "the process that connected is not the expected worker";
      }
    }
    if (!error.empty ()) {
      close (fd);
      fd = -1;
    }
  }
  if (fd < 0) {
    signal_workers (SIGKILL);
    wait_for_exit (5000);
    join_threads ();
    events.log ("server", "Starting the worker failed: " + error);
    set_state (state::stopped, error);
    return false;
  }

  {
    std::lock_guard<std::mutex> lock (state_mutex);
    socket_fd = fd;
    current = state::running;
  }
  const t8gui_command_result hello_result = execute_locked ({ { "cmd", "hello" } }, false);
  std::string failure;
  int mpi_size = 0;
  if (hello_result.ok && hello_result.reply.is_object () && hello_result.reply.contains ("result")
      && hello_result.reply["result"].is_object ()) {
    mpi_size = hello_result.reply["result"].value ("mpi_size", 0);
  }
  if (!hello_result.ok) {
    failure = "the worker did not answer: " + hello_result.error;
  }
  else if (mpi_size != new_np) {
    /* A launcher of another MPI starts np unrelated single-process jobs instead of one job with np processes. So does
     * the mpich package of Ubuntu 24.04, whose library expects PMIx, which its own mpiexec does not provide. */
    failure = "t8code runs on " + std::to_string (mpi_size) + " MPI process(es) instead of " + std::to_string (new_np)
              + ". Either the MPI launcher belongs to another MPI than the one t8gui-worker was built with (see "
                "--mpi-launcher), or the MPI cannot start parallel jobs, like the mpich package of Ubuntu 24.04 (see "
                "INSTALL.md)";
  }
  if (!failure.empty ()) {
    error = failure;
    events.log ("server", "Starting the worker failed: " + error);
    {
      std::lock_guard<std::mutex> lock (state_mutex);
      stopping = true;
      if (socket_fd >= 0) {
        close (socket_fd);
        socket_fd = -1;
      }
    }
    signal_workers (SIGKILL);
    wait_for_exit (5000);
    join_threads ();
    {
      std::lock_guard<std::mutex> lock (state_mutex);
      stopping = false;
    }
    set_state (state::stopped, error);
    return false;
  }
  {
    std::lock_guard<std::mutex> lock (state_mutex);
    hello_reply = hello_result.reply["result"];
    started_at = now_seconds ();
  }
  events.log ("server", "t8code " + hello_reply.value ("t8code_version", std::string ("?")) + " is running on "
                          + std::to_string (new_np) + " process(es)");
  if (hello_reply.value ("t8code_debug", false)) {
    events.log ("server", "t8code is a debug build (T8_ENABLE_DEBUG, no optimization): forest operations are about "
                          "10 times slower. Configure with -DCMAKE_BUILD_TYPE=Release for normal use.");
  }
  set_state (state::running);
  return true;
}

t8gui_command_result
t8gui_session::execute (nlohmann::json request, bool journal)
{
  std::lock_guard<std::mutex> lock (command_mutex);
  return execute_locked (std::move (request), journal);
}

t8gui_command_result
t8gui_session::execute_locked (nlohmann::json request, bool journal)
{
  t8gui_command_result result;
  const std::string cmd = request.value ("cmd", "");
  if (!request.contains ("args")) {
    request["args"] = nlohmann::json::object ();
  }
  int fd;
  {
    std::lock_guard<std::mutex> lock (state_mutex);
    if (current != state::running || socket_fd < 0) {
      result.error = "no t8code worker is running";
      return result;
    }
    fd = socket_fd;
    request["id"] = next_request_id++;
    busy_command = cmd;
    busy_since = now_seconds ();
  }
  events.publish ("busy", { { "busy", true }, { "cmd", cmd } });
  std::string text;
  const bool ok = t8gui_write_frame (fd, request.dump (), nullptr, 0) && t8gui_read_frame (fd, text, result.payload);
  if (!ok) {
    /* Still busy: the monitor must not take this for a death while idle. */
    result.error = worker_lost (request);
  }
  {
    std::lock_guard<std::mutex> lock (state_mutex);
    busy_command.clear ();
  }
  events.publish ("busy", { { "busy", false }, { "cmd", cmd } });
  if (!ok) {
    return result;
  }
  result.reply = nlohmann::json::parse (text, nullptr, false);
  if (result.reply.is_discarded ()) {
    result.error = "malformed reply from the worker";
    return result;
  }
  result.ok = result.reply.value ("ok", false);
  if (!result.ok) {
    result.error = result.reply.value ("error", std::string ("unknown error"));
  }
  else if (journal) {
    std::lock_guard<std::mutex> lock (state_mutex);
    journal_entries.push_back ({ { "cmd", cmd }, { "args", request["args"] } });
  }
  return result;
}

std::string
t8gui_session::worker_lost (const nlohmann::json &request)
{
  {
    std::lock_guard<std::mutex> lock (state_mutex);
    if (socket_fd >= 0) {
      close (socket_fd);
      socket_fd = -1;
    }
  }
  wait_for_exit (5000);
  std::string what;
  bool by_user;
  {
    std::lock_guard<std::mutex> lock (state_mutex);
    if (loss_handled) {
      return "the t8code worker stopped before it received the command";
    }
    loss_handled = true;
    by_user = killed_by_user;
    what = exited ? describe_exit (exit_status) : "closed the connection";
  }
  const std::string during = request.value ("cmd", "");
  const std::string text = by_user ? "The t8code worker was killed while running '" + during + "'."
                                   : "The t8code worker " + what + " while running '" + during
                                       + "'. The command was not recorded; restart the worker to replay the "
                                         "pipeline.";
  report_loss (text, request, by_user);
  return text;
}

void
t8gui_session::report_loss (const std::string &text, const nlohmann::json &command, bool by_user)
{
  events.log ("server", text);
  t8gui_report_info crash_info;
  if (config.on_crash && !(by_user && command.is_null ())) {
    /* The last output (an abort message, a backtrace) may still be in the pipes. */
    wait_for_output (3000);
    nlohmann::json crash = report_context ();
    crash["message"] = text;
    crash["command"] = command;
    crash["killed_by_user"] = by_user;
    {
      std::lock_guard<std::mutex> lock (state_mutex);
      crash["command_started"] = command.is_null () ? nlohmann::json () : nlohmann::json (busy_since);
    }
    crash_info = config.on_crash (crash);
  }
  {
    std::lock_guard<std::mutex> lock (state_mutex);
    last_crash = crash_info;
    busy_command.clear ();
  }
  set_state (by_user ? state::stopped : state::crashed, text);
}

bool
t8gui_session::replay (std::string &error)
{
  std::lock_guard<std::mutex> command_lock (command_mutex);
  nlohmann::json entries;
  {
    std::lock_guard<std::mutex> lock (state_mutex);
    entries = journal_entries;
    journal_entries = nlohmann::json::array ();
  }
  const size_t total = entries.size ();
  for (size_t i = 0; i < total; ++i) {
    events.publish ("replay", { { "done", i }, { "total", total } });
    const t8gui_command_result result = execute_locked (entries[i], true);
    if (!result.ok) {
      error = "replaying step " + std::to_string (i + 1) + " of " + std::to_string (total) + " ("
              + entries[i].value ("cmd", std::string ("?")) + ") failed: " + result.error;
      events.publish ("replay", { { "done", i }, { "total", total }, { "error", error } });
      return false;
    }
  }
  events.publish ("replay", { { "done", total }, { "total", total } });
  return true;
}

void
t8gui_session::stop ()
{
  {
    std::lock_guard<std::mutex> lock (state_mutex);
    stopping = true;
  }
  std::lock_guard<std::mutex> command_lock (command_mutex);
  int fd;
  bool alive;
  {
    std::lock_guard<std::mutex> lock (state_mutex);
    fd = socket_fd;
    alive = child.pid > 0 && !exited;
  }
  if (fd >= 0 && alive) {
    const nlohmann::json request = { { "id", 0 }, { "cmd", "shutdown" }, { "args", nlohmann::json::object () } };
    if (t8gui_write_frame (fd, request.dump (), nullptr, 0) && wait_readable (fd, 5000)) {
      std::string text;
      std::vector<char> binary;
      t8gui_read_frame (fd, text, binary);
    }
  }
  {
    std::lock_guard<std::mutex> lock (state_mutex);
    if (socket_fd >= 0) {
      close (socket_fd);
      socket_fd = -1;
    }
  }
  if (alive && !wait_for_exit (5000)) {
    signal_workers (SIGTERM);
    if (!wait_for_exit (3000)) {
      signal_workers (SIGKILL);
      wait_for_exit (3000);
    }
  }
  join_threads ();
  bool was_active;
  {
    std::lock_guard<std::mutex> lock (state_mutex);
    child = t8gui_child ();
    stopping = false;
    was_active = current != state::stopped;
  }
  if (was_active) {
    set_state (state::stopped, "The worker was stopped.");
  }
}

void
t8gui_session::kill ()
{
  {
    std::lock_guard<std::mutex> lock (state_mutex);
    if (child.pid <= 0 || exited) {
      return;
    }
    killed_by_user = true;
    if (socket_fd >= 0) {
      shutdown (socket_fd, SHUT_RDWR);
    }
  }
  events.log ("server", "Killing the t8code worker");
  signal_workers (SIGKILL);
}
