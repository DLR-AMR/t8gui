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

/** \file t8gui_worker_main.cxx
 * Entry point of the t8code compute worker.
 *
 *   t8gui-worker --connect unix:<path> | tcp:<host>:<port>   serve commands from the t8gui server
 *   t8gui-worker --script <commands.json>                     run a JSON array of commands (for tests)
 *   t8gui-worker --selftest <file.msh> <dim> <level>          check an installation
 *
 * Options: --max-elements <n> (limit for uniform refinement), --log-level <level>, --python <interpreter> (for
 * element data from Python functions, default python3) or --no-python.
 * The server passes a shared secret in the environment variable T8GUI_WORKER_SECRET; rank 0 sends it back in
 * its first frame so the server knows the connection is genuine.
 */

#include "t8gui_commands.hxx"
#include "t8gui_mpi_utils.hxx"
#include "t8gui_worker.hxx"

#include <t8gui_protocol.hxx>
#include <t8gui_socket.hxx>

#include <t8_cmesh/t8_cmesh_io/t8_cmesh_readmshfile.h>
#include <t8_schemes/t8_default/t8_default.hxx>
#include <p4est_base.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <fstream>
#include <memory>
#include <poll.h>
#include <sstream>
#include <string>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#if !T8_ENABLE_MPI
#error "t8gui-worker needs t8code built with MPI (T8CODE_ENABLE_MPI=ON)"
#endif

namespace
{

/** Source of requests and sink of replies on rank 0. */
struct channel
{
  virtual ~channel () = default;
  /** Fetch the next request. \return false if there are no more requests (shut down). */
  virtual bool
  next (t8gui_json &request)
    = 0;
  virtual void
  reply (const t8gui_json &reply, const std::vector<char> &payload)
    = 0;
};

/** Requests come from the t8gui server over a socket. */
struct socket_channel: channel
{
  socket_channel (int fd, pid_t parent): fd (fd), parent (parent)
  {
  }

  ~socket_channel () override
  {
    close (fd);
  }

  bool
  next (t8gui_json &request) override
  {
    for (;;) {
      /* Wake up regularly to notice when the launcher died. */
      pollfd pfd { fd, POLLIN, 0 };
      const int ready = poll (&pfd, 1, 1000);
      if (ready < 0 && errno != EINTR) {
        return false;
      }
      if (getppid () != parent) {
        return false;
      }
      if (ready <= 0) {
        continue;
      }
      std::string text;
      std::vector<char> binary;
      if (!t8gui_read_frame (fd, text, binary)) {
        return false;
      }
      request = t8gui_json::parse (text, nullptr, false);
      if (!request.is_discarded ()) {
        return true;
      }
      reply ({ { "id", nullptr }, { "ok", false }, { "error", "malformed JSON request" } }, {});
    }
  }

  void
  reply (const t8gui_json &reply, const std::vector<char> &payload) override
  {
    t8gui_write_frame (fd, reply.dump (), payload.data (), payload.size ());
  }

  int fd;
  pid_t parent;
};

/** Requests come from a JSON file; replies are printed as "T8GUI_REPLY <json>" lines. */
struct script_channel: channel
{
  explicit script_channel (t8gui_json requests): requests (std::move (requests))
  {
  }

  bool
  next (t8gui_json &request) override
  {
    if (position >= requests.size ()) {
      return false;
    }
    request = requests[position++];
    return true;
  }

  void
  reply (const t8gui_json &reply, const std::vector<char> &payload) override
  {
    t8gui_json printed = reply;
    if (payload.size () >= 16) {
      uint32_t header_size;
      std::memcpy (&header_size, payload.data () + 8, 4);
      t8gui_json header = t8gui_json::parse (std::string (payload.data () + 16, header_size));
      printed["payload"] = { { "bytes", payload.size () },
                             { "num_cells", header["num_cells"] },
                             { "num_points", header["num_points"] },
                             { "cells_per_rank", header["cells_per_rank"] },
                             { "bbox", header["bbox"] } };
    }
    std::printf ("T8GUI_REPLY %s\n", printed.dump ().c_str ());
    std::fflush (stdout);
  }

  t8gui_json requests;
  size_t position = 0;
};

/** Broadcast the next command from rank 0. The other ranks sleep between polls instead of spinning in a
 * blocking broadcast (Open MPI busy-waits there). */
void
broadcast_command (t8gui_worker &worker, std::string &text, pid_t parent)
{
  long long size = worker.rank == 0 ? static_cast<long long> (text.size ()) : 0;
  MPI_Request request;
  int mpiret = MPI_Ibcast (&size, 1, MPI_LONG_LONG, 0, worker.ctrl, &request);
  SC_CHECK_MPI (mpiret);
  if (worker.rank == 0) {
    mpiret = MPI_Wait (&request, MPI_STATUS_IGNORE);
    SC_CHECK_MPI (mpiret);
  }
  else {
    long sleep_ns = 20000;
    for (int done = 0;;) {
      mpiret = MPI_Test (&request, &done, MPI_STATUS_IGNORE);
      SC_CHECK_MPI (mpiret);
      if (done) {
        break;
      }
      if (getppid () != parent) {
        /* The launcher is gone; nobody will ever send another command. */
        _exit (EXIT_FAILURE);
      }
      const timespec pause { 0, sleep_ns };
      nanosleep (&pause, nullptr);
      sleep_ns = std::min (2 * sleep_ns, 2000000L);
    }
  }
  text.resize (static_cast<size_t> (size));
  t8gui_bcast_string (text, worker.ctrl);
}

/** The command loop, run by all ranks. \a source is only used on rank 0. */
void
run_loop (t8gui_worker &worker, channel *source)
{
  const pid_t parent = getppid ();
  for (;;) {
    std::string text;
    if (worker.rank == 0) {
      for (;;) {
        t8gui_json request;
        if (!source->next (request)) {
          text = R"({"cmd":"shutdown","args":{}})";
          break;
        }
        t8gui_json reply;
        if (!t8gui_command_prepare (worker, request, reply)) {
          source->reply (reply, {});
          continue;
        }
        text = request.dump ();
        break;
      }
    }
    broadcast_command (worker, text, parent);
    const t8gui_json request = t8gui_json::parse (text);
    if (request.at ("cmd") == "shutdown") {
      if (worker.rank == 0) {
        source->reply ({ { "id", request.contains ("id") ? request["id"] : t8gui_json () },
                         { "ok", true },
                         { "result", t8gui_json::object () } },
                       {});
      }
      break;
    }
    t8gui_json reply;
    std::vector<char> payload;
    t8gui_command_execute (worker, request, reply, payload);
    if (worker.rank == 0) {
      source->reply (reply, payload);
    }
  }
}

int
connect_endpoint (const std::string &endpoint, std::string &error)
{
  if (endpoint.rfind ("unix:", 0) == 0) {
    const std::string path = endpoint.substr (5);
    sockaddr_un addr {};
    if (path.size () >= sizeof (addr.sun_path)) {
      error = "socket path too long";
      return -1;
    }
    const int fd = socket (AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    addr.sun_family = AF_UNIX;
    std::strncpy (addr.sun_path, path.c_str (), sizeof (addr.sun_path) - 1);
    if (fd < 0 || connect (fd, reinterpret_cast<sockaddr *> (&addr), sizeof (addr)) != 0) {
      error = std::string ("connect: ") + std::strerror (errno);
      if (fd >= 0) {
        close (fd);
      }
      return -1;
    }
    return fd;
  }
  if (endpoint.rfind ("tcp:", 0) == 0) {
    const size_t colon = endpoint.find_last_of (':');
    if (colon <= 4) {
      error = "expected tcp:<host>:<port>";
      return -1;
    }
    return t8gui_tcp_connect (endpoint.substr (4, colon - 4), std::atoi (endpoint.c_str () + colon + 1), error);
  }
  error = "unknown endpoint '" + endpoint + "' (expected unix:<path> or tcp:<host>:<port>)";
  return -1;
}

int
serve (t8gui_worker &worker, const std::string &endpoint)
{
  std::unique_ptr<socket_channel> source;
  int connected = 1;
  if (worker.rank == 0) {
    std::string error;
    const int fd = connect_endpoint (endpoint, error);
    if (fd < 0) {
      t8_global_errorf ("t8gui-worker: cannot connect to %s: %s\n", endpoint.c_str (), error.c_str ());
      connected = 0;
    }
    else {
      source = std::make_unique<socket_channel> (fd, getppid ());
      const char *secret = std::getenv ("T8GUI_WORKER_SECRET");
      const t8gui_json hello = { { "event", "connected" },
                                 { "protocol", 1 },
                                 { "secret", secret != nullptr ? secret : "" },
                                 { "pid", static_cast<long long> (getpid ()) },
                                 { "mpi_size", worker.size } };
      if (!t8gui_write_frame (fd, hello.dump (), nullptr, 0)) {
        connected = 0;
      }
    }
  }
  int mpiret = sc_MPI_Bcast (&connected, 1, sc_MPI_INT, 0, worker.ctrl);
  SC_CHECK_MPI (mpiret);
  if (!connected) {
    return EXIT_FAILURE;
  }
  run_loop (worker, source.get ());
  return EXIT_SUCCESS;
}

int
run_script (t8gui_worker &worker, const std::string &path)
{
  std::unique_ptr<script_channel> source;
  int loaded = 1;
  if (worker.rank != 0) {
    /* Rank 0 prints the replies to stdout. Launchers merge the output of all ranks into one stream and may split
     * lines while doing so (MPICH's Hydra does), so the log lines of the other ranks go to stderr. */
    std::fflush (stdout);
    if (dup2 (STDERR_FILENO, STDOUT_FILENO) < 0) {
      std::perror ("t8gui-worker: cannot send the output of this rank to stderr");
    }
  }
  if (worker.rank == 0) {
    std::ifstream file (path);
    std::stringstream buffer;
    buffer << file.rdbuf ();
    t8gui_json requests = t8gui_json::parse (buffer.str (), nullptr, false);
    if (!file || requests.is_discarded () || !requests.is_array ()) {
      t8_global_errorf ("t8gui-worker: %s must contain a JSON array of requests\n", path.c_str ());
      loaded = 0;
    }
    else {
      source = std::make_unique<script_channel> (std::move (requests));
    }
  }
  int mpiret = sc_MPI_Bcast (&loaded, 1, sc_MPI_INT, 0, worker.ctrl);
  SC_CHECK_MPI (mpiret);
  if (!loaded) {
    return EXIT_FAILURE;
  }
  run_loop (worker, source.get ());
  return EXIT_SUCCESS;
}

/** Read a msh file, build a uniform forest and print local/global counts. Used to check an installation. */
int
selftest (t8gui_worker &worker, const char *msh_file, int dim, int level)
{
  std::string prefix (msh_file);
  if (prefix.size () > 4 && prefix.compare (prefix.size () - 4, 4, ".msh") == 0) {
    prefix.resize (prefix.size () - 4);
  }
  t8_cmesh_t cmesh;
  t8_cmesh_init (&cmesh);
  t8_cmesh_from_msh_file (&cmesh, prefix.c_str (), 1, worker.comm, dim, 0, 0);
  if (cmesh == nullptr) {
    t8_global_errorf ("Could not read %s\n", msh_file);
    return EXIT_FAILURE;
  }
  const t8_gloidx_t num_trees = t8_cmesh_get_num_trees (cmesh);
  t8_forest_t forest = t8_forest_new_uniform (cmesh, t8_scheme_new_default (), level, 0, worker.comm);
  t8_global_productionf ("selftest: %lld trees, level %d, %lld global elements on %d ranks\n",
                         static_cast<long long> (num_trees), level,
                         static_cast<long long> (t8_forest_get_global_num_leaf_elements (forest)), worker.size);
  std::printf ("[rank %d] local elements: %ld, first global id: %lld\n", worker.rank,
               static_cast<long> (t8_forest_get_local_num_leaf_elements (forest)),
               static_cast<long long> (t8_forest_get_first_local_leaf_element_id (forest)));
  t8_forest_unref (&forest);
  return EXIT_SUCCESS;
}

int
log_priority (const std::string &level)
{
  if (level == "debug") {
    return SC_LP_DEBUG;
  }
  if (level == "verbose") {
    return SC_LP_VERBOSE;
  }
  if (level == "info") {
    return SC_LP_INFO;
  }
  if (level == "essential") {
    return SC_LP_ESSENTIAL;
  }
  if (level == "error") {
    return SC_LP_ERROR;
  }
  return SC_LP_PRODUCTION;
}

void
usage (const char *program)
{
  std::fprintf (stderr,
                "Usage: %s --connect unix:<path>|tcp:<host>:<port> [options]\n"
                "       %s --script <commands.json> [options]\n"
                "       %s --selftest <file.msh> <dim> <level>\n"
                "Options: --max-elements <n>  --log-level debug|verbose|info|production|essential|error\n"
                "         --python <interpreter>  --no-python\n",
                program, program, program);
}

/** Report an uncaught exception the way libsc reports its aborts: the message, then the stack, which crash reports
 * resolve. The C++ runtime calls this before it unwinds the stack, so the stack still leads to the throw. */
[[noreturn]] void
abort_on_terminate ()
{
  std::string message = "std::terminate was called without an exception";
  if (std::current_exception ()) {
    message = "uncaught exception";
    try {
      std::rethrow_exception (std::current_exception ());
    } catch (const std::exception &e) {
      message += std::string (": ") + e.what ();
    } catch (...) {
    }
  }
  SC_LERRORF ("Abort: %s\n", message.c_str ());
  sc_abort ();
}

}  // namespace

int
main (int argc, char **argv)
{
  int mpiret = sc_MPI_Init (&argc, &argv);
  SC_CHECK_MPI (mpiret);
  /* Our output goes through pipes to the server; flush it line by line. */
  setvbuf (stdout, nullptr, _IOLBF, 0);

  std::string mode, target, log_level = "production", python = "python3";
  long long max_elements = 50000000;
  int selftest_dim = 0, selftest_level = 0;
  bool bad_usage = false;
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if ((arg == "--connect" || arg == "--script") && i + 1 < argc) {
      mode = arg;
      target = argv[++i];
    }
    else if (arg == "--selftest" && i + 3 < argc) {
      mode = arg;
      target = argv[++i];
      selftest_dim = std::atoi (argv[++i]);
      selftest_level = std::atoi (argv[++i]);
    }
    else if (arg == "--max-elements" && i + 1 < argc) {
      max_elements = std::atoll (argv[++i]);
    }
    else if (arg == "--log-level" && i + 1 < argc) {
      log_level = argv[++i];
    }
    else if (arg == "--python" && i + 1 < argc) {
      python = argv[++i];
    }
    else if (arg == "--no-python") {
      python.clear ();
    }
    else {
      bad_usage = true;
    }
  }

  /* Catch SIGSEGV (and SIGINT) and uncaught exceptions: libsc then prints a backtrace before it aborts, which ends up
   * in crash reports. */
  sc_init (sc_MPI_COMM_WORLD, 1, 1, nullptr, SC_LP_ESSENTIAL);
  std::set_terminate (abort_on_terminate);
  p4est_init (nullptr, SC_LP_ESSENTIAL);
  t8_init (log_priority (log_level));

  t8gui_worker worker;
  worker.comm = sc_MPI_COMM_WORLD;
  mpiret = MPI_Comm_dup (MPI_COMM_WORLD, &worker.ctrl);
  SC_CHECK_MPI (mpiret);
  sc_MPI_Comm_rank (worker.comm, &worker.rank);
  sc_MPI_Comm_size (worker.comm, &worker.size);
  worker.package_id = sc_package_register (nullptr, SC_LP_DEFAULT, "t8gui", "t8gui worker");
  worker.max_elements = max_elements;
  worker.python = python;

  int status = EXIT_FAILURE;
  if (bad_usage || mode.empty ()) {
    if (worker.rank == 0) {
      usage (argv[0]);
    }
  }
  else if (mode == "--connect") {
    status = serve (worker, target);
  }
  else if (mode == "--script") {
    status = run_script (worker, target);
  }
  else {
    status = selftest (worker, target.c_str (), selftest_dim, selftest_level);
  }

  worker.release_all ();
  MPI_Comm_free (&worker.ctrl);
  sc_finalize_noabort ();
  mpiret = sc_MPI_Finalize ();
  SC_CHECK_MPI (mpiret);
  return status;
}
