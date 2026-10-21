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

#include "t8gui_report.hxx"

#include "t8gui_app.hxx"
#include "t8gui_process.hxx"
#include "t8gui_revision.hxx"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <sstream>
#include <sys/utsname.h>
#include <vector>

namespace fs = std::filesystem;
using json = nlohmann::json;

namespace
{

/** Temporary input files are copied into a report as long as they stay below this size in total. */
constexpr uintmax_t max_copied_bytes = uintmax_t { 256 } << 20;

double
now_seconds ()
{
  return std::chrono::duration<double> (std::chrono::system_clock::now ().time_since_epoch ()).count ();
}

std::string
format_time (double seconds, const char *format)
{
  const std::time_t t = static_cast<std::time_t> (seconds);
  std::tm local {};
  localtime_r (&t, &local);
  char buffer[64];
  return std::strftime (buffer, sizeof (buffer), format, &local) > 0 ? std::string (buffer) : std::string ();
}

std::string
format_duration (double seconds)
{
  char buffer[64];
  if (seconds < 120) {
    std::snprintf (buffer, sizeof (buffer), "%.1f s", seconds);
  }
  else {
    const long long total = static_cast<long long> (seconds);
    std::snprintf (buffer, sizeof (buffer), "%lld min %lld s", total / 60, total % 60);
  }
  return buffer;
}

std::string
format_size (uintmax_t bytes)
{
  char buffer[64];
  if (bytes < 1024) {
    std::snprintf (buffer, sizeof (buffer), "%ju bytes", bytes);
  }
  else if (bytes < (uintmax_t { 1 } << 20)) {
    std::snprintf (buffer, sizeof (buffer), "%.1f KiB", static_cast<double> (bytes) / 1024);
  }
  else {
    std::snprintf (buffer, sizeof (buffer), "%.1f MiB", static_cast<double> (bytes) / (1024 * 1024));
  }
  return buffer;
}

/** "1 tree", "2 trees". */
std::string
counted (long long n, const std::string &noun)
{
  return std::to_string (n) + " " + noun + (n == 1 ? "" : "s");
}

/** JSON as text; invalid UTF-8 (e.g. in file names) is replaced instead of throwing. */
std::string
dump (const json &value, int indent = -1)
{
  return value.dump (indent, ' ', false, json::error_handler_t::replace);
}

/** The member \a key of \a object if it is an object, otherwise an empty object. */
json
object_member (const json &object, const char *key)
{
  return object.contains (key) && object[key].is_object () ? object[key] : json::object ();
}

/** Size of a file, or a note that it is missing. */
std::string
describe_file (const fs::path &path)
{
  std::error_code ec;
  const uintmax_t size = fs::file_size (path, ec);
  return ec ? std::string ("missing now") : format_size (size);
}

bool
is_inside (const fs::path &path, const fs::path &directory)
{
  if (directory.empty ()) {
    return false;
  }
  std::error_code ec;
  const std::string resolved = fs::weakly_canonical (path, ec).string ();
  const std::string prefix = directory.string () + "/";
  return !ec && resolved.compare (0, prefix.size (), prefix) == 0;
}

bool
write_file (const fs::path &path, const std::string &content)
{
  std::ofstream out (path, std::ios::binary);
  out << content;
  return static_cast<bool> (out);
}

/** The steps in replay.json: one command per line, so long selections do not spread over thousands of lines. */
std::string
script_text (const json &steps)
{
  std::string text = "[\n";
  for (size_t i = 0; i < steps.size (); ++i) {
    const json step = { { "id", i + 1 }, { "cmd", steps[i]["cmd"] }, { "args", steps[i]["args"] } };
    text += "  " + dump (step) + (i + 1 < steps.size () ? ",\n" : "\n");
  }
  return text + "]\n";
}

/** Copy the input files of \a steps that lie in the session directory (uploads) into \a directory and point the steps
 * to the copies (relative to \a directory). Other input files are not copied, and the steps name them without their
 * directory, which says nothing that helps and may say who the user is. \return one Markdown list item per input
 * file. */
std::vector<std::string>
keep_inputs (json &steps, const fs::path &session_dir, const fs::path &directory)
{
  std::vector<std::string> notes;
  uintmax_t copied_bytes = 0;
  for (size_t i = 0; i < steps.size (); ++i) {
    const std::string cmd = steps[i].value ("cmd", "");
    json &args = steps[i]["args"];
    if (cmd == "forest.add_data" && args.is_object () && args.value ("kind", "") == "python") {
      notes.push_back ("- Step " + std::to_string (i + 1)
                       + " runs Python code: it needs the modules the code imports and the files it reads");
      continue;
    }
    if ((cmd != "cmesh.msh" && cmd != "cmesh.vtk") || !args.is_object () || !args.contains ("path")
        || !args["path"].is_string ()) {
      continue;
    }
    const fs::path path (args["path"].get<std::string> ());
    std::vector<fs::path> files = { path };
    if (cmd == "cmesh.msh" && args.value ("use_cad", false)) {
      /* t8code reads the geometry from the .brep next to the mesh. */
      files.push_back (fs::path (path).replace_extension (".brep"));
    }
    std::error_code ec;
    uintmax_t size = 0;
    for (const fs::path &file : files) {
      const uintmax_t file_size = fs::file_size (file, ec);
      size += ec ? 0 : file_size;
    }
    if (!is_inside (path, session_dir)) {
      for (const fs::path &file : files) {
        notes.push_back ("- `" + file.filename ().string () + "` (" + describe_file (file)
                         + "): not included; put it next to `replay.json`");
      }
      args["path"] = path.filename ().string ();
      continue;
    }
    const std::string temporary = "an uploaded file, which is deleted when the server stops";
    if (copied_bytes + size > max_copied_bytes) {
      notes.push_back ("- `" + path.filename ().string () + "`, " + temporary + ": not copied, too large ("
                       + format_size (size) + ")");
      args["path"] = path.filename ().string ();
      continue;
    }
    const fs::path target = fs::path ("files") / std::to_string (i + 1);
    bool copied = fs::create_directories (directory / target, ec) || !ec;
    for (const fs::path &file : files) {
      copied = copied && fs::copy_file (file, directory / target / file.filename (), ec);
    }
    if (!copied) {
      notes.push_back ("- `" + path.filename ().string () + "`, " + temporary + ": could not be copied ("
                       + ec.message () + ")");
      args["path"] = path.filename ().string ();
      continue;
    }
    copied_bytes += size;
    args["path"] = (target / path.filename ()).string ();
    notes.push_back ("- `" + args["path"].get<std::string> () + "`: copy of " + temporary);
  }
  return notes;
}

/** Replace each \a from in \a text that stands on its own (not inside a longer name) by \a to. */
void
replace_name (std::string &text, const std::string &from, const std::string &to)
{
  if (from.empty ()) {
    return;
  }
  const auto in_name = [] (char c) { return std::isalnum (static_cast<unsigned char> (c)) || c == '-' || c == '_'; };
  size_t pos = 0;
  while ((pos = text.find (from, pos)) != std::string::npos) {
    const size_t end = pos + from.size ();
    if ((pos > 0 && in_name (text[pos - 1])) || (end < text.size () && in_name (text[end]))) {
      pos = end;
      continue;
    }
    text.replace (pos, from.size (), to);
    pos += to.size ();
  }
}

/** Reports are meant to be shared, so they say neither who ran t8gui nor on which machine: the worker is named
 * without its directory, the home directory becomes ~ (also in the log, which has paths) and the host name <host>
 * (Open MPI puts it into its messages). */
std::string
anonymize (std::string text, const std::string &worker, const std::string &hostname)
{
  replace_name (text, worker, fs::path (worker).filename ().string ());
  const char *home = std::getenv ("HOME");
  std::string home_directory = home != nullptr ? home : "";
  while (home_directory.size () > 1 && home_directory.back () == '/') {
    home_directory.pop_back ();
  }
  if (home_directory.size () > 1) {
    replace_name (text, home_directory, "~");
  }
  replace_name (text, hostname, "<host>");
  return text;
}

/** The pipeline as a nested Markdown list, from the objects' parent links. */
void
write_pipeline (std::ostringstream &out, const json &objects)
{
  std::map<int, std::vector<const json *>> children;
  for (const json &object : objects) {
    children[object.value ("parent", -1)].push_back (&object);
  }
  const auto write_level = [&] (const auto &self, int parent, int depth) -> void {
    const auto it = children.find (parent);
    if (it == children.end ()) {
      return;
    }
    for (const json *object : it->second) {
      const json info = object_member (*object, "info");
      const bool forest = object->value ("kind", "") == "forest";
      out << std::string (2 * depth, ' ') << "- " << object->value ("id", 0) << " " << object->value ("kind", "")
          << " \"" << object->value ("name", "") << "\": `"
          << object_member (*object, "source").value ("cmd", std::string ("?")) << "`, ";
      if (forest) {
        out << counted (info.value ("num_elements", 0LL), "element") << ", levels " << info.value ("min_level", 0)
            << "–" << info.value ("max_level", 0) << ", " << info.value ("scheme", "") << " scheme";
      }
      else {
        out << counted (info.value ("num_trees", 0LL), "tree");
      }
      out << "\n";
      self (self, object->value ("id", 0), depth + 1);
    }
  };
  write_level (write_level, -1, 0);
}

/** The stack frames that libsc printed since \a since, with function names and source files from addr2line: the bare
 * offsets in the log only mean something for this very build of the worker. Empty if no frame is in the worker or
 * addr2line is not available. */
std::string
resolve_backtrace (const json &lines, double since, const std::string &worker)
{
  /* libsc prints "[libsc 1] Stack 0: t8gui-worker(+0x12e1bf) [0x60cef15341bf]". */
  const std::string marker = fs::path (worker).filename ().string () + "(+";
  const auto offset_in = [&marker] (const std::string &frame, size_t &start) {
    start = frame.find (marker);
    const size_t end = start == std::string::npos ? start : frame.find (')', start);
    return end == std::string::npos ? std::string ()
                                    : frame.substr (start + marker.size (), end - start - marker.size ());
  };
  std::vector<std::string> frames;
  std::vector<std::string> offsets;
  for (const json &line : lines) {
    const std::string text = line.value ("text", std::string ());
    if (line.value ("time", 0.0) < since || text.find ("] Stack ") == std::string::npos) {
      continue;
    }
    frames.push_back (text);
    size_t start;
    const std::string offset = offset_in (text, start);
    if (!offset.empty ()) {
      offsets.push_back (offset);
    }
  }
  const std::string addr2line = t8gui_find_executable ("addr2line");
  if (offsets.empty () || addr2line.empty ()) {
    return std::string ();
  }
  std::vector<std::string> argv = { addr2line, "-C", "-f", "-e", worker };
  for (const std::string &offset : offsets) {
    /* The frames are return addresses. Look up the call just before them: after a call that does not return (like
     * the one to sc_abort), the return address may already belong to the next function. */
    char call[32];
    std::snprintf (call, sizeof (call), "0x%llx", std::strtoull (offset.c_str (), nullptr, 16) - 1);
    argv.push_back (call);
  }
  std::string output;
  if (t8gui_run (argv, output, 30) != 0) {
    return std::string ();
  }
  /* Two lines per address: the function, and file:line with "??" or "?" where unknown. */
  std::map<std::string, std::string> names;
  std::istringstream in (output);
  std::string function, location;
  for (const std::string &offset : offsets) {
    if (!std::getline (in, function) || !std::getline (in, location)) {
      break;
    }
    const size_t colon = location.rfind (':');
    const std::string file = location.substr (0, colon);
    std::string number = colon == std::string::npos ? std::string () : location.substr (colon + 1);
    number = number.substr (0, number.find (' ')); /* drop " (discriminator 2)" */
    const bool known_line
      = !number.empty () && number != "0" && number.find_first_not_of ("0123456789") == std::string::npos;
    names[offset]
      = function
        + (file == "??" ? std::string ()
                        : " (" + fs::path (file).filename ().string () + (known_line ? ":" + number : "") + ")");
  }
  std::string result;
  for (const std::string &frame : frames) {
    size_t start;
    const auto it = names.find (offset_in (frame, start));
    result += (it == names.end () ? frame : frame.substr (0, start) + it->second) + "\n";
  }
  return result;
}

/** What the ranks printed since \a since, as they printed it (stdout and stderr). */
std::string
worker_output (const json &lines, double since)
{
  std::string result;
  for (const json &line : lines) {
    if (line.value ("time", 0.0) >= since && line.value ("source", std::string ()).rfind ("worker", 0) == 0) {
      result += line.value ("text", std::string ()) + "\n";
    }
  }
  return result;
}

/** The log lines of the server and of all ranks, with the time and the source of every line. */
void
write_log (std::ostringstream &out, const json &lines)
{
  size_t width = 0;
  for (const json &line : lines) {
    width = std::max (width, line.value ("source", std::string ()).size ());
  }
  for (const json &line : lines) {
    const double time = line.value ("time", 0.0);
    char milliseconds[16];
    std::snprintf (milliseconds, sizeof (milliseconds), ".%03d",
                   static_cast<int> ((time - static_cast<double> (static_cast<long long> (time))) * 1000));
    const std::string source = line.value ("source", std::string ());
    out << format_time (time, "%H:%M:%S") << milliseconds << "  " << source << std::string (width - source.size (), ' ')
        << "  " << line.value ("text", std::string ()) << "\n";
  }
}

/** Write a report into a new directory below the report directory of \a app: about a crash, or about a problem the
 * user sees (\a crashed false).
 * \param [in] lines        The log lines of the server and of all ranks.
 * \param [in] crash        As passed to t8gui_session_config::on_crash, or t8gui_session::report_context.
 * \param [in] description  What the user sees (user reports).
 * \param [in] screenshot   A PNG image of the browser window, may be empty (user reports).
 * \return the paths of the new directory and its archive, empty if they could not be written (the reason is logged).
 */
t8gui_report_info
write_report (t8gui_app &app, const json &lines, const json &crash, bool crashed, const std::string &description,
              const std::string &screenshot)
{
  const double now = now_seconds ();
  const json command = crash.contains ("command") ? crash["command"] : json ();
  const std::string kind = crashed ? "crash report" : "report";
  t8gui_report_info info;
  std::error_code ec;
  const fs::path base (app.config.report_dir);
  fs::create_directories (base, ec);
  fs::path directory;
  const std::string stamp = (crashed ? "t8gui-crash-" : "t8gui-report-") + format_time (now, "%Y%m%d-%H%M%S");
  for (int attempt = 1; attempt <= 100 && directory.empty (); ++attempt) {
    const fs::path candidate = base / (attempt == 1 ? stamp : stamp + "-" + std::to_string (attempt));
    if (fs::create_directory (candidate, ec)) {
      directory = candidate;
    }
    else if (ec) {
      break;
    }
  }
  if (directory.empty ()) {
    app.events.log (
      "server", "Could not write a " + kind + " into " + base.string () + (ec ? ": " + ec.message () : std::string ()));
    return info;
  }

  /* The steps to reproduce it: the pipeline, then the command that was running. */
  json steps = crash.contains ("journal") && crash["journal"].is_array () ? crash["journal"] : json::array ();
  const json running_command
    = command.is_object () ? json { { "cmd", command.value ("cmd", "") }, { "args", object_member (command, "args") } }
                           : json ();
  if (command.is_object ()) {
    steps.push_back (running_command);
  }
  const std::vector<std::string> inputs
    = keep_inputs (steps, fs::weakly_canonical (app.files->session_directory (), ec), directory);
  const std::string script = script_text (steps);

  const json hello = object_member (crash, "hello");
  const json capabilities = object_member (hello, "capabilities");
  const json server = object_member (app.status (), "server");
  json objects;
  {
    std::lock_guard<std::mutex> lock (app.objects_mutex);
    objects = app.objects;
  }
  const int np = crash.value ("np", 0);
  const bool by_user = crash.value ("killed_by_user", false);
  utsname machine {};
  uname (&machine);

  std::ostringstream out;
  out << "# t8gui " << kind << "\n\n"
      << (crashed ? crash.value ("message", std::string ()) : "The user reported a problem; the worker did not crash.")
      << "\n\n";
  out << "- **Time:** " << format_time (now, "%Y-%m-%d %H:%M:%S %z");
  if (crash.value ("started_at", 0.0) > 0) {
    out << ", " << format_duration (now - crash.value ("started_at", 0.0)) << " after the worker started";
  }
  out << "\n- **t8gui:** " << T8GUI_VERSION << ", built from `" << T8GUI_REVISION << "`\n";
  if (hello.contains ("t8code_version")) {
    out << "- **t8code:** " << hello.value ("t8code_version", "")
        << (hello.value ("t8code_debug", false) ? ", debug build" : ", release build") << ", "
        << (capabilities.value ("vtk", false) ? "with" : "without") << " VTK, "
        << (capabilities.value ("occ", false) ? "with" : "without") << " OpenCASCADE\n";
  }
  out << "- **MPI:** " << np << " process" << (np == 1 ? "" : "es") << ", " << server.value ("mpi", "") << "\n";
  out << "- **Started with:** `" << crash.value ("launch", "") << "`\n";
  out << "- **Machine:** " << server.value ("cores", 0) << " cores, " << machine.sysname << " " << machine.release
      << " " << machine.machine << "\n\n";

  if (!crashed) {
    out << "## Problem\n\n" << (description.empty () ? "The user did not describe it." : description) << "\n\n";
    if (!screenshot.empty ()) {
      out << "![The browser window](screenshot.png)\n\n";
    }
  }
  else if (command.is_object ()) {
    out << "## Command\n\n"
        << (by_user ? "The worker was killed by the user while it ran this command (it may have hung)"
                    : "The worker crashed while it ran this command");
    if (crash.contains ("command_started") && crash["command_started"].is_number ()) {
      out << ", " << format_duration (now - crash["command_started"].get<double> ()) << " after it started";
    }
    out << ":\n\n```json\n" << dump (running_command) << "\n```\n\n";
  }
  else {
    out << "## Command\n\nNone: the worker died while it was idle.\n\n";
  }
  const std::string backtrace = resolve_backtrace (lines, crash.value ("started_at", 0.0), app.config.worker);
  if (!backtrace.empty ()) {
    out << "## Backtrace\n\nThe stack that libsc printed, with the function names in the worker:\n\n```text\n"
        << backtrace << "```\n\n";
  }

  out << "## Pipeline\n\n";
  if (objects.empty ()) {
    out << "No objects.\n\n";
  }
  else {
    out << "The objects " << (crashed ? "before the crash" : "when the report was written")
        << " (id, kind, name, command that made it, size):\n\n";
    write_pipeline (out, objects);
    out << "\n";
  }

  out << "## Reproduce\n\n`replay.json` holds the "
      << counted (static_cast<long long> (steps.size ()) - (command.is_object () ? 1 : 0), "pipeline step")
      << (command.is_object () ? " and, last, the command that was running" : "")
      << ". To run them without the GUI, in the report's directory:\n\n```sh\n";
  std::string launcher = app.config.launcher == "none" ? std::string () : app.config.launcher;
  const size_t np_position = launcher.find ("{np}");
  if (np_position != std::string::npos) {
    launcher.replace (np_position, 4, std::to_string (np));
  }
  out << (launcher.empty () ? "" : launcher + " ") << app.config.worker << " --script replay.json --max-elements "
      << app.config.max_elements << " --log-level " << app.config.log_level
      << (app.config.python.empty () || app.config.python == "python3" ? "" : " --python " + app.config.python)
      << "\n```\n\n";
  if (!inputs.empty ()) {
    out << "Input files:\n\n";
    for (const std::string &note : inputs) {
      out << note << "\n";
    }
    out << "\n";
  }
  out << "```json\n" << script << "```\n\n";

  out << "## Log\n\nThe last " << lines.size () << " lines of the server and of all ranks, oldest first:\n\n````text\n";
  write_log (out, lines);
  out << "````\n";

  const std::string hostname = server.value ("hostname", "");
  if (!write_file (directory / "replay.json", anonymize (script, app.config.worker, hostname))
      || !write_file (directory / "report.md", anonymize (out.str (), app.config.worker, hostname))
      || (!screenshot.empty () && !write_file (directory / "screenshot.png", screenshot))) {
    app.events.log ("server", "Could not write the " + kind + " into " + directory.string ());
    return info;
  }
  info.report = directory.string ();

  /* Everything in one file, to attach to an issue. */
  const std::string name = directory.filename ().string ();
  const fs::path archive = base / (name + ".tar.gz");
  const std::string tar = t8gui_find_executable ("tar");
  std::string output;
  if (tar.empty () || t8gui_run ({ tar, "-czf", archive.string (), "-C", base.string (), name }, output, 120) != 0) {
    app.events.log ("server", "Could not pack the " + kind + " into " + archive.string () + ": "
                                + (tar.empty () ? std::string ("tar was not found") : output));
  }
  else {
    info.archive = archive.string ();
  }
  const std::string written = info.archive.empty () ? info.report : info.archive;
  app.events.log ("server", (crashed ? "Crash report: " : "Report: ") + written);
  std::printf ("t8gui: %s written to %s\n", kind.c_str (), written.c_str ());
  std::fflush (stdout);
  return info;
}

}  // namespace

t8gui_report_info
t8gui_write_crash_report (t8gui_app &app, const json &crash)
{
  const json lines = app.events.recent_logs (std::numeric_limits<size_t>::max ());
  const bool during_command = crash.contains ("command") && crash["command"].is_object ();
  t8gui_report_info info = write_report (app, lines, crash, true, std::string (), std::string ());
  info.output
    = worker_output (lines, during_command ? crash.value ("command_started", 0.0) : crash.value ("started_at", 0.0));
  return info;
}

t8gui_report_info
t8gui_write_user_report (t8gui_app &app, const json &context, const std::string &description,
                         const std::string &screenshot)
{
  return write_report (app, app.events.recent_logs (std::numeric_limits<size_t>::max ()), context, false, description,
                       screenshot);
}
