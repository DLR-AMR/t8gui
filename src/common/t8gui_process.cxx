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

#include "t8gui_process.hxx"

#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

bool
t8gui_spawn (const std::vector<std::string> &argv, const std::vector<std::string> &extra_env, t8gui_child &child,
             std::string &error, const t8gui_spawn_options &options)
{
  if (argv.empty ()) {
    error = "empty command";
    return false;
  }
  /* Everything the child needs is prepared before fork: after fork only async-signal-safe calls are allowed. */
  std::vector<char *> args;
  for (const std::string &arg : argv) {
    args.push_back (const_cast<char *> (arg.c_str ()));
  }
  args.push_back (nullptr);

  std::vector<std::string> env_strings;
  for (char **e = environ; *e != nullptr; ++e) {
    const std::string entry (*e);
    const std::string name = entry.substr (0, entry.find ('='));
    bool overridden = false;
    for (const std::string &extra : extra_env) {
      if (extra.compare (0, name.size () + 1, name + "=") == 0) {
        overridden = true;
      }
    }
    if (!overridden) {
      env_strings.push_back (entry);
    }
  }
  env_strings.insert (env_strings.end (), extra_env.begin (), extra_env.end ());
  std::vector<char *> envp;
  for (const std::string &entry : env_strings) {
    envp.push_back (const_cast<char *> (entry.c_str ()));
  }
  envp.push_back (nullptr);

  /* Pipes that are not wanted stay at -1. */
  int in_pipe[2] = { -1, -1 }, out_pipe[2] = { -1, -1 }, err_pipe[2] = { -1, -1 };
  const auto close_all = [&] () {
    for (int fd : { in_pipe[0], in_pipe[1], out_pipe[0], out_pipe[1], err_pipe[0], err_pipe[1] }) {
      if (fd >= 0) {
        close (fd);
      }
    }
  };
  if ((options.pipe_stdin && pipe2 (in_pipe, O_CLOEXEC) != 0) || pipe2 (out_pipe, O_CLOEXEC) != 0
      || (options.pipe_stderr && pipe2 (err_pipe, O_CLOEXEC) != 0)) {
    error = std::string ("pipe: ") + std::strerror (errno);
    close_all ();
    return false;
  }

  const pid_t parent = getpid ();
  const pid_t pid = fork ();
  if (pid < 0) {
    error = std::string ("fork: ") + std::strerror (errno);
    close_all ();
    return false;
  }
  if (pid == 0) {
    if (options.new_session) {
      setsid ();
    }
    else {
      prctl (PR_SET_PDEATHSIG, SIGKILL);
      if (getppid () != parent) {
        _exit (127);
      }
    }
    if (options.pipe_stdin) {
      dup2 (in_pipe[0], STDIN_FILENO);
    }
    else {
      const int null_fd = open ("/dev/null", O_RDONLY);
      if (null_fd >= 0) {
        dup2 (null_fd, STDIN_FILENO);
      }
    }
    dup2 (out_pipe[1], STDOUT_FILENO);
    if (options.pipe_stderr) {
      dup2 (err_pipe[1], STDERR_FILENO);
    }
    /* Do not leak the parent's sockets (e.g. the HTTP listener) into the child. */
    close_range (3, ~0U, 0);
    /* The server blocks SIGINT/SIGTERM for its signal thread; the child must receive them again. */
    sigset_t no_signals;
    sigemptyset (&no_signals);
    sigprocmask (SIG_SETMASK, &no_signals, nullptr);
    signal (SIGPIPE, SIG_DFL);
    execvpe (args[0], args.data (), envp.data ());
    const char message[] = "t8gui: could not execute the command\n";
    [[maybe_unused]] const ssize_t written = write (STDERR_FILENO, message, sizeof (message) - 1);
    _exit (127);
  }
  for (int fd : { in_pipe[0], out_pipe[1], err_pipe[1] }) {
    if (fd >= 0) {
      close (fd);
    }
  }
  child.pid = pid;
  child.stdin_fd = in_pipe[1];
  child.stdout_fd = out_pipe[0];
  child.stderr_fd = err_pipe[0];
  return true;
}

int
t8gui_run (const std::vector<std::string> &argv, std::string &output, int timeout_s)
{
  t8gui_child child;
  std::string error;
  if (!t8gui_spawn (argv, {}, child, error)) {
    output = error;
    return -1;
  }
  const auto deadline = std::chrono::steady_clock::now () + std::chrono::seconds (timeout_s);
  int open_fds = 2;
  pollfd fds[2] = { { child.stdout_fd, POLLIN, 0 }, { child.stderr_fd, POLLIN, 0 } };
  bool timed_out = false;
  while (open_fds > 0) {
    const auto remaining
      = std::chrono::duration_cast<std::chrono::milliseconds> (deadline - std::chrono::steady_clock::now ()).count ();
    if (remaining <= 0) {
      timed_out = true;
      break;
    }
    const int ready = poll (fds, 2, static_cast<int> (std::min<long long> (remaining, 1000)));
    if (ready < 0 && errno != EINTR) {
      break;
    }
    for (pollfd &p : fds) {
      if (p.fd >= 0 && (p.revents & (POLLIN | POLLHUP | POLLERR))) {
        char buffer[4096];
        const ssize_t got = read (p.fd, buffer, sizeof (buffer));
        if (got > 0) {
          output.append (buffer, static_cast<size_t> (got));
        }
        else if (got == 0 || errno != EINTR) {
          close (p.fd);
          p.fd = -1;
          --open_fds;
        }
      }
    }
  }
  if (timed_out) {
    kill (-child.pid, SIGKILL);
  }
  for (pollfd &p : fds) {
    if (p.fd >= 0) {
      close (p.fd);
    }
  }
  int status = 0;
  while (waitpid (child.pid, &status, 0) < 0 && errno == EINTR) {
  }
  if (timed_out || !WIFEXITED (status)) {
    return -1;
  }
  return WEXITSTATUS (status);
}

std::vector<std::string>
t8gui_split_command (const std::string &command)
{
  std::vector<std::string> words;
  std::string word;
  bool in_word = false;
  char quote = 0;
  for (const char c : command) {
    if (quote != 0) {
      if (c == quote) {
        quote = 0;
      }
      else {
        word.push_back (c);
      }
    }
    else if (c == '"' || c == '\'') {
      quote = c;
      in_word = true;
    }
    else if (c == ' ' || c == '\t' || c == '\n') {
      if (in_word) {
        words.push_back (word);
        word.clear ();
        in_word = false;
      }
    }
    else {
      word.push_back (c);
      in_word = true;
    }
  }
  if (in_word) {
    words.push_back (word);
  }
  return words;
}

std::string
t8gui_random_hex (size_t bytes)
{
  std::string data (bytes, '\0');
  const int fd = open ("/dev/urandom", O_RDONLY | O_CLOEXEC);
  if (fd < 0 || read (fd, data.data (), bytes) != static_cast<ssize_t> (bytes)) {
    std::abort ();
  }
  close (fd);
  static const char digits[] = "0123456789abcdef";
  std::string hex;
  for (const char byte : data) {
    hex.push_back (digits[(static_cast<unsigned char> (byte) >> 4) & 15]);
    hex.push_back (digits[static_cast<unsigned char> (byte) & 15]);
  }
  return hex;
}

std::string
t8gui_find_executable (const std::string &name)
{
  const auto executable = [] (const std::string &path) {
    struct stat st;
    return stat (path.c_str (), &st) == 0 && S_ISREG (st.st_mode) && access (path.c_str (), X_OK) == 0;
  };
  if (name.find ('/') != std::string::npos) {
    return executable (name) ? name : std::string ();
  }
  const char *path = std::getenv ("PATH");
  if (path == nullptr) {
    return std::string ();
  }
  std::string dirs (path);
  size_t start = 0;
  while (start <= dirs.size ()) {
    const size_t end = dirs.find (':', start);
    const std::string dir = dirs.substr (start, end == std::string::npos ? std::string::npos : end - start);
    if (!dir.empty () && executable (dir + "/" + name)) {
      return dir + "/" + name;
    }
    if (end == std::string::npos) {
      break;
    }
    start = end + 1;
  }
  return std::string ();
}
