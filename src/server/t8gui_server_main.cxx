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

/** \file t8gui_server_main.cxx
 * The t8gui server: serves the web UI and the API, and runs the t8code worker on the number of MPI processes
 * chosen in the browser.
 */

#include "t8gui_app.hxx"
#include "t8gui_process.hxx"
#include "t8gui_report.hxx"

#include <httplib.h>

#include <algorithm>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <pthread.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace fs = std::filesystem;

namespace
{

/** Print \a lines framed by '!', so that the warning stands out in the start output. */
void
print_warning_box (const std::vector<std::string> &lines)
{
  size_t width = 0;
  for (const std::string &line : lines) {
    width = std::max (width, line.size ());
  }
  const std::string border (width + 8, '!');
  std::printf ("\n  %s\n", border.c_str ());
  for (const std::string &line : lines) {
    std::printf ("  !!  %-*s  !!\n", static_cast<int> (width), line.c_str ());
  }
  std::printf ("  %s\n", border.c_str ());
}

void
usage ()
{
  std::printf (
    "Usage: t8gui [options]\n"
    "\n"
    "Serves the t8gui web interface and runs t8code on the number of MPI processes chosen in the browser.\n"
    "\n"
    "Options:\n"
    "  --host <addr>          address to listen on (default 127.0.0.1)\n"
    "  --port <n>             port (default 8080; the next free port is used if it is taken)\n"
    "  --strict-port          fail instead of trying the next port\n"
    "  --np <n>               start t8code with n processes right away instead of asking in the browser\n"
    "  --max-np <n>           largest number of processes the browser may request (default: number of cores)\n"
    "  --mpi-launcher <cmd>   launcher template, {np} is replaced, e.g. \"srun -n {np}\"; \"none\" runs the worker\n"
    "                         directly (one process); default: mpiexec of the MPI t8gui was built with\n"
    "  --worker <path>        t8gui-worker executable\n"
    "  --static-dir <dir>     directory of the built web interface\n"
    "  --token <token>        access token (default: random); --no-token disables authentication\n"
    "  --allow-host <name>    additional host name accepted in requests (repeatable)\n"
    "  --url-host <name>      host name shown in the printed link (e.g. localhost inside a container)\n"
    "  --max-elements <n>     refuse uniform refinements beyond n elements (default 50000000)\n"
    "  --max-upload-mb <n>    largest upload in MiB (default 2048)\n"
    "  --log-level <level>    t8code log level: debug, verbose, info, production, essential, error\n"
    "  --python <exe>         Python for element data from Python functions (default python3); --no-python\n"
    "                         switches them off\n"
    "  --report-dir <dir>     where crash reports are written (default: $XDG_STATE_HOME/t8gui/crash-reports or\n"
    "                         ~/.local/state/t8gui/crash-reports)\n"
    "  --open                 open the interface in a web browser\n"
    "  --help                 show this help\n");
}

std::string
executable_directory ()
{
  std::error_code ec;
  const fs::path exe = fs::read_symlink ("/proc/self/exe", ec);
  return ec ? std::string (".") : exe.parent_path ().string ();
}

std::string
first_existing (const std::vector<fs::path> &candidates, bool directory)
{
  for (const fs::path &candidate : candidates) {
    std::error_code ec;
    if (directory ? fs::is_regular_file (candidate / "index.html", ec) : fs::is_regular_file (candidate, ec)) {
      return fs::weakly_canonical (candidate).string ();
    }
  }
  return std::string ();
}

/** Pick a launcher matching the MPI the worker is linked with. CMake found its mpiexec; the first mpirun on the
 * PATH may belong to another MPI (e.g. Open MPI next to MPICH on Debian), which would start n unrelated
 * single-process jobs instead of one job with n processes. */
void
detect_launcher (t8gui_server_config &config)
{
  std::string program;
#ifdef T8GUI_MPIEXEC
  if (access (T8GUI_MPIEXEC, X_OK) == 0) {
    program = T8GUI_MPIEXEC;
  }
#endif
  if (program.empty ()) {
    const std::string mpirun = t8gui_find_executable ("mpirun");
    program = !mpirun.empty () ? mpirun : t8gui_find_executable ("mpiexec");
  }
  if (program.empty ()) {
    config.launcher = "none";
    config.mpi_flavor = "no MPI launcher found";
    return;
  }
  std::string version;
  t8gui_run ({ program, "--version" }, version, 20);
  config.mpi_flavor = version.substr (0, version.find ('\n'));
  if (version.find ("Open MPI") != std::string::npos || version.find ("OpenRTE") != std::string::npos) {
    config.launcher = program + " -n {np} --oversubscribe --bind-to none";
    return;
  }
  config.launcher = program + " -n {np}";
  /* MPICH's Hydra prints "HYDRA build details:" followed by "    Version:   4.2.0". */
  const size_t version_key = version.find ("Version:");
  const size_t start
    = version_key == std::string::npos ? version_key : version.find_first_not_of (" \t", version_key + 8);
  if (version.rfind ("HYDRA", 0) == 0 && start != std::string::npos) {
    const size_t end = version.find_first_of ("\r\n", start);
    config.mpi_flavor = "MPICH Hydra " + version.substr (start, end == std::string::npos ? end : end - start);
  }
}

void
open_browser (const std::string &url)
{
  for (const char *opener : { "wslview", "xdg-open", "open" }) {
    const std::string path = t8gui_find_executable (opener);
    if (!path.empty ()) {
      t8gui_child child;
      std::string error;
      if (t8gui_spawn ({ path, url }, {}, child, error)) {
        close (child.stdout_fd);
        close (child.stderr_fd);
        std::thread ([pid = child.pid] {
          int status;
          waitpid (pid, &status, 0);
        }).detach ();
      }
      return;
    }
  }
}

}  // namespace

int
main (int argc, char **argv)
{
  t8gui_server_config config;
  config.max_np = std::max (1, static_cast<int> (std::thread::hardware_concurrency ()));
  bool no_token = false;
  std::string url_host;
  bool max_np_given = false;
  std::string launcher_option;

  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    const auto value = [&] () -> std::string {
      if (i + 1 >= argc) {
        std::fprintf (stderr, "t8gui: %s needs a value\n", arg.c_str ());
        std::exit (EXIT_FAILURE);
      }
      return argv[++i];
    };
    if (arg == "--help" || arg == "-h") {
      usage ();
      return EXIT_SUCCESS;
    }
    else if (arg == "--host") {
      config.host = value ();
    }
    else if (arg == "--port") {
      config.port = std::atoi (value ().c_str ());
    }
    else if (arg == "--strict-port") {
      config.strict_port = true;
    }
    else if (arg == "--np") {
      config.np = std::atoi (value ().c_str ());
    }
    else if (arg == "--max-np") {
      config.max_np = std::max (1, std::atoi (value ().c_str ()));
      max_np_given = true;
    }
    else if (arg == "--mpi-launcher") {
      launcher_option = value ();
    }
    else if (arg == "--worker") {
      config.worker = value ();
    }
    else if (arg == "--static-dir") {
      config.static_dir = value ();
    }
    else if (arg == "--token") {
      config.token = value ();
    }
    else if (arg == "--no-token") {
      no_token = true;
    }
    else if (arg == "--allow-host") {
      config.allowed_hosts.push_back (value ());
    }
    else if (arg == "--url-host") {
      url_host = value ();
    }
    else if (arg == "--max-elements") {
      config.max_elements = std::atoll (value ().c_str ());
    }
    else if (arg == "--max-upload-mb") {
      config.max_upload_mb = std::atoll (value ().c_str ());
    }
    else if (arg == "--log-level") {
      config.log_level = value ();
    }
    else if (arg == "--python") {
      config.python = value ();
    }
    else if (arg == "--no-python") {
      config.python.clear ();
    }
    else if (arg == "--report-dir") {
      config.report_dir = value ();
    }
    else if (arg == "--open") {
      config.open_browser = true;
    }
    else {
      std::fprintf (stderr, "t8gui: unknown option %s (see --help)\n", arg.c_str ());
      return EXIT_FAILURE;
    }
  }

  /* Locate the worker and the web UI next to the executable (installed or in the build tree). */
  const fs::path exe_dir = executable_directory ();
  if (config.worker.empty ()) {
    config.worker = first_existing ({ exe_dir / "t8gui-worker", exe_dir / "src" / "worker" / "t8gui-worker" }, false);
  }
  if (config.worker.empty () || !fs::is_regular_file (config.worker)) {
    std::fprintf (stderr, "t8gui: cannot find the t8gui-worker executable (use --worker)\n");
    return EXIT_FAILURE;
  }
  if (config.static_dir.empty ()) {
    config.static_dir = first_existing (
      { exe_dir / ".." / "share" / "t8gui" / "www", fs::path (T8GUI_SOURCE_DIR) / "frontend" / "dist" }, true);
  }

  if (launcher_option.empty ()) {
    detect_launcher (config);
  }
  else {
    config.launcher = launcher_option;
    config.mpi_flavor = "custom launcher";
  }
  std::vector<std::string> launcher_words;
  bool local_ranks = launcher_option.empty ();
  if (config.launcher == "none") {
    if (!max_np_given || config.max_np > 1) {
      config.max_np = 1;
    }
  }
  else {
    launcher_words = t8gui_split_command (config.launcher);
  }
  if (config.np > config.max_np) {
    std::fprintf (stderr, "t8gui: --np %d exceeds the maximum of %d processes (see --max-np)\n", config.np,
                  config.max_np);
    return EXIT_FAILURE;
  }

  if (config.report_dir.empty ()) {
    /* Crash reports must outlive the server, so they do not go into its temporary session directory. */
    const char *state_home = std::getenv ("XDG_STATE_HOME");
    const char *home = std::getenv ("HOME");
    const fs::path state = state_home != nullptr && *state_home ? fs::path (state_home)
                           : home != nullptr && *home           ? fs::path (home) / ".local" / "state"
                                                                : fs::current_path ();
    config.report_dir = (state / "t8gui" / "crash-reports").string ();
  }
  if (!no_token && config.token.empty ()) {
    config.token = t8gui_random_hex (16);
  }
  if (no_token) {
    config.token.clear ();
  }

  /* Private directory for this run: worker socket, uploads, exports. */
  const char *tmp = std::getenv ("TMPDIR");
  std::string session_template = std::string (tmp != nullptr && *tmp ? tmp : "/tmp") + "/t8gui-XXXXXX";
  if (mkdtemp (session_template.data ()) == nullptr) {
    std::perror ("t8gui: cannot create the session directory");
    return EXIT_FAILURE;
  }
  const std::string session_dir = session_template;

  /* Signals are handled by a dedicated thread; every other thread (and every child) inherits the mask. */
  sigset_t signals;
  sigemptyset (&signals);
  sigaddset (&signals, SIGINT);
  sigaddset (&signals, SIGTERM);
  sigaddset (&signals, SIGHUP);
  pthread_sigmask (SIG_BLOCK, &signals, nullptr);
  std::signal (SIGPIPE, SIG_IGN);

  t8gui_app app;
  app.config = config;
  char hostname[256] = "";
  gethostname (hostname, sizeof (hostname) - 1);
  app.hostname = hostname;
  app.cores = static_cast<int> (std::thread::hardware_concurrency ());
  app.files = std::make_unique<t8gui_files> (session_dir);

  t8gui_session_config session_config;
  session_config.worker_path = config.worker;
  session_config.launcher = launcher_words;
  session_config.local_ranks = local_ranks;
  session_config.runtime_dir = session_dir;
  session_config.max_elements = config.max_elements;
  session_config.log_level = config.log_level;
  session_config.python = config.python;
  session_config.on_crash = [&app] (const nlohmann::json &crash) { return t8gui_write_crash_report (app, crash); };
  app.session = std::make_unique<t8gui_session> (session_config, app.events);

  httplib::Server server;
  server.new_task_queue = [] { return new httplib::ThreadPool (8, 64); };
  server.set_payload_max_length (static_cast<size_t> (config.max_upload_mb) << 20);
  server.set_read_timeout (300);
  server.set_write_timeout (300);
  /* cpp-httplib sets SO_REUSEPORT by default, which lets a second server listen on a port that is in use, so
   * --strict-port and the search for a free port would never notice a taken port. SO_REUSEADDR alone still allows a
   * restart on the same port while connections of the previous server linger. */
  server.set_socket_options ([] (socket_t sock) { httplib::set_socket_opt (sock, SOL_SOCKET, SO_REUSEADDR, 1); });
  t8gui_install_routes (server, app);

  int port = config.port;
  bool bound = false;
  for (int attempt = 0; attempt < (config.strict_port ? 1 : 20); ++attempt, ++port) {
    if (server.bind_to_port (config.host, port)) {
      bound = true;
      break;
    }
    /* A failed bind marks the server as decommissioned, so that every later bind fails too; stop () resets that. */
    server.stop ();
  }
  if (!bound) {
    std::fprintf (stderr, "t8gui: cannot listen on %s:%d\n", config.host.c_str (), config.port);
    fs::remove_all (session_dir);
    return EXIT_FAILURE;
  }

  const std::string display_host = !url_host.empty ()                                  ? url_host
                                   : (config.host == "0.0.0.0" || config.host == "::") ? std::string (hostname)
                                                                                       : config.host;
  std::string url = "http://" + display_host + ":" + std::to_string (port) + "/";
  if (!config.token.empty ()) {
    url += "?token=" + config.token;
  }
  std::printf ("\n  t8gui %s\n\n", T8GUI_VERSION);
  std::printf ("  Open in your browser:  %s\n\n", url.c_str ());
  std::printf ("  worker:   %s\n", config.worker.c_str ());
  std::printf ("  launcher: %s (%s)\n", config.launcher.c_str (), config.mpi_flavor.c_str ());
  std::printf ("  reports:  %s\n", config.report_dir.c_str ());
  if (config.static_dir.empty ()) {
    std::printf ("  web UI:   not built (see INSTALL.md)\n");
  }
  if (config.token.empty ()) {
    /* 127.0.0.1 is not private to the user: every account and program on the machine can connect to it. */
    const bool loopback = config.host == "127.0.0.1" || config.host == "localhost" || config.host == "::1";
    const std::string address = config.host + ":" + std::to_string (port);
    std::vector<std::string> lines = { "WARNING: t8gui runs without a token (--no-token).", "",
                                       loopback ? "Every user and every program on this machine can connect to"
                                                : "Everyone who can reach this machine over the network can connect to",
                                       address + " without a password. They can open every file that you can" };
    if (config.python.empty ()) {
      lines.push_back ("read, write VTK files into your directories and run t8code as you.");
    }
    else {
      lines.insert (lines.end (), { "read, write VTK files into your directories, and run t8code and",
                                    "Python code as you (--no-python switches Python off)." });
    }
    lines.insert (lines.end (), { "", loopback ? "Use --no-token only on a machine that nobody else uses."
                                               : "Never use --no-token with --host on a shared network." });
    print_warning_box (lines);
  }
  std::printf ("\n  Press Ctrl+C to stop.\n\n");
  std::fflush (stdout);

  std::thread signal_thread ([&server, &signals, &app] {
    int received = 0;
    sigwait (&signals, &received);
    /* Release the event streams first, otherwise stopping waits for their keep-alive timeout. */
    app.events.close ();
    server.stop ();
  });

  std::thread starter;
  if (config.np > 0) {
    starter = std::thread ([&app, np = config.np] {
      std::string error;
      if (!app.session->start (np, error)) {
        app.events.log ("server", "Could not start the worker: " + error);
      }
      app.refresh_objects ();
    });
  }
  if (config.open_browser) {
    open_browser (url);
  }

  server.listen_after_bind ();

  std::printf ("t8gui: shutting down\n");
  app.events.close ();
  if (starter.joinable ()) {
    starter.join ();
  }
  app.session->stop ();
  /* Wake the signal thread if the server stopped for another reason. */
  pthread_kill (signal_thread.native_handle (), SIGTERM);
  signal_thread.join ();
  std::error_code ec;
  fs::remove_all (session_dir, ec);
  return EXIT_SUCCESS;
}
