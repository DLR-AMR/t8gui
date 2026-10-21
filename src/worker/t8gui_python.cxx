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

#include "t8gui_python.hxx"

#include <t8gui_process.hxx>

#include <t8_eclass/t8_eclass.h>

#include <cerrno>
#include <csignal>
#include <cstring>
#include <sys/wait.h>
#include <unistd.h>

const char *const t8gui_python_setup_template = R"PY(def setup():
    """Prepare what element_callback() needs.

    Runs once on every process, before element_callback() is called. Import modules and read files
    here.

    Returns:
        Anything. It is passed to element_callback() as its argument data.
    """
    return None
)PY";

const char *const t8gui_python_element_template = R"PY(def element_callback(data, coords, level, element_id, eclass):
    """Compute the value of one element.

    Args:
        data: What setup() returned.
        coords: The center of the element, a tuple (x, y, z).
        level: The refinement level of the element.
        element_id: The global id of the element, its position along the space-filling curve.
        eclass: The shape of the element: "Vertex", "Line", "Quad", "Triangle", "Hex", "Tet",
            "Prism" or "Pyramid".

    Returns:
        A number, or a sequence of as many numbers as the element data has components.
    """
    return 0.0
)PY";

namespace
{

const char *const csv_setup = R"PY(import pandas as pd


def setup():
    """Read points and their values from a CSV file.

    The file has a header line and the columns x, y, z and value, one row per point:

        x,y,z,value
        0.0,0.0,0.0,1.5
        1.0,0.0,0.0,2.5

    A relative path starts in the directory t8gui was started in. This needs pandas and numpy:
    start t8gui with --python and a Python that has them.

    Returns:
        The coordinates of the points (an array of shape (n, 3)) and their values, passed to
        element_callback() as its argument data.
    """
    table = pd.read_csv("points.csv")
    return table[["x", "y", "z"]].to_numpy(), table["value"].to_numpy()
)PY";

const char *const csv_element = R"PY(import numpy as np


def element_callback(data, coords, level, element_id, eclass):
    """Give the element the value of the point nearest to its center.

    Args:
        data: The coordinates of the points and their values, from setup().
        coords: The center of the element, a tuple (x, y, z).
        level: The refinement level of the element.
        element_id: The global id of the element, its position along the space-filling curve.
        eclass: The shape of the element: "Vertex", "Line", "Quad", "Triangle", "Hex", "Tet",
            "Prism" or "Pyramid".

    Returns:
        The value of the nearest point.
    """
    points, values = data
    nearest = np.argmin(((points - coords) ** 2).sum(axis=1))
    return values[nearest]
)PY";

}  // namespace

const std::vector<t8gui_python_example> &
t8gui_python_examples ()
{
  static const std::vector<t8gui_python_example> examples
    = { { "Empty functions", 1, t8gui_python_setup_template, t8gui_python_element_template },
        { "Values from a CSV file (pandas)", 1, csv_setup, csv_element } };
  return examples;
}

namespace
{

/** Reads the header line and the element arrays from stdin, runs the user's code and writes a status line and
 * the values to stdout. Only the standard library, so it runs with any Python 3. */
const char *const runner = R"PY(
import array, json, sys, traceback

def main():
    source, result = sys.stdin.buffer, sys.stdout.buffer
    # print() in the user's code goes to the log, not between the values.
    sys.stdout = sys.stderr
    header = json.loads(source.readline())
    count, components, names = header["count"], header["components"], header["shapes"]

    def read(code, n):
        values = array.array(code)
        values.frombytes(source.read(n * values.itemsize))
        return values

    centers, levels, ids, shapes = read("d", 3 * count), read("i", count), read("q", count), read("B", count)

    def finish(status, values=None):
        result.write(json.dumps(status).encode() + b"\n")
        if values is not None:
            result.write(values.tobytes())
        result.flush()

    def fail(exception, prefix):
        # Leave out this runner's own frame: the traceback starts in the user's code.
        lines = traceback.format_exception(type(exception), exception, exception.__traceback__.tb_next)
        finish({"error": prefix + "".join(lines).rstrip()})

    module = {"__name__": "__t8gui__"}
    try:
        exec(compile(header["setup"], "Setup", "exec"), module)
        exec(compile(header["element"], "Element", "exec"), module)
        for name in ("setup", "element_callback"):
            if not callable(module.get(name)):
                raise NameError("the code must define a function %s()" % name)
        data = module["setup"]()
    except BaseException as exception:
        fail(exception, "")
        return
    element = module["element_callback"]
    values = array.array("d")
    for i in range(count):
        try:
            value = element(data, (centers[3 * i], centers[3 * i + 1], centers[3 * i + 2]), levels[i], ids[i],
                            names[shapes[i]])
            if hasattr(value, "__iter__") and not isinstance(value, str):
                value = [float(v) for v in value]
            else:
                value = [float(value)]
            if len(value) != components:
                raise ValueError("element_callback() returned %d values, but the field has %d components"
                                 % (len(value), components))
        except BaseException as exception:
            fail(exception, "element %d: " % ids[i])
            return
        values.extend(value)
    finish({"ok": True}, values)

main()
)PY";

template <class T>
void
append_bytes (std::string &buffer, const std::vector<T> &values)
{
  buffer.append (reinterpret_cast<const char *> (values.data ()), values.size () * sizeof (T));
}

/** Write everything; false if the reader went away. */
bool
write_all (int fd, const std::string &data)
{
  size_t done = 0;
  while (done < data.size ()) {
    const ssize_t written = write (fd, data.data () + done, data.size () - done);
    if (written < 0 && errno == EINTR) {
      continue;
    }
    if (written <= 0) {
      return false;
    }
    done += static_cast<size_t> (written);
  }
  return true;
}

void
read_all (int fd, std::string &data)
{
  char buffer[65536];
  for (;;) {
    const ssize_t got = read (fd, buffer, sizeof (buffer));
    if (got < 0 && errno == EINTR) {
      continue;
    }
    if (got <= 0) {
      return;
    }
    data.append (buffer, static_cast<size_t> (got));
  }
}

}  // namespace

bool
t8gui_python_run (const std::string &python, const std::string &setup, const std::string &element, int components,
                  const t8gui_python_elements &elements, std::vector<double> &values, std::string &error)
{
  const size_t count = elements.levels.size ();
  t8gui_json names = t8gui_json::array ();
  for (int shape = 0; shape < T8_ECLASS_COUNT; ++shape) {
    names.push_back (t8_eclass_to_string[shape]);
  }
  const t8gui_json header = { { "setup", setup },
                              { "element", element },
                              { "components", components },
                              { "count", count },
                              { "shapes", names } };
  std::string input = header.dump () + "\n";
  append_bytes (input, elements.centers);
  append_bytes (input, elements.levels);
  append_bytes (input, elements.ids);
  append_bytes (input, elements.shapes);

  t8gui_spawn_options options;
  options.pipe_stdin = true;
  options.pipe_stderr = false;
  options.new_session = false;
  t8gui_child child;
  if (!t8gui_spawn ({ python, "-c", runner }, {}, child, error, options)) {
    error = "could not start " + python + ": " + error;
    return false;
  }
  /* If Python ends early, writing its input must not kill the worker with SIGPIPE. */
  struct sigaction ignore = {}, previous;
  ignore.sa_handler = SIG_IGN;
  sigaction (SIGPIPE, &ignore, &previous);
  write_all (child.stdin_fd, input);
  close (child.stdin_fd);
  std::string output;
  read_all (child.stdout_fd, output);
  close (child.stdout_fd);
  sigaction (SIGPIPE, &previous, nullptr);
  int status = 0;
  while (waitpid (child.pid, &status, 0) < 0 && errno == EINTR) {
  }

  const size_t newline = output.find ('\n');
  const t8gui_json result = t8gui_json::parse (output.substr (0, newline), nullptr, false);
  if (newline == std::string::npos || result.is_discarded () || !result.is_object ()) {
    if (WIFEXITED (status) && WEXITSTATUS (status) == 127) {
      error = "could not start " + python + " (see the log)";
    }
    else if (WIFSIGNALED (status)) {
      error = python + " was killed by signal " + std::to_string (WTERMSIG (status));
    }
    else {
      error = python + " stopped without a result (see the log)";
    }
    return false;
  }
  if (result.contains ("error")) {
    error = result["error"].is_string () ? result["error"].get<std::string> () : result["error"].dump ();
    return false;
  }
  const size_t expected = count * static_cast<size_t> (components);
  if (output.size () - newline - 1 != expected * sizeof (double)) {
    error = python + " returned " + std::to_string ((output.size () - newline - 1) / sizeof (double))
            + " values instead of " + std::to_string (expected);
    return false;
  }
  values.resize (expected);
  if (expected > 0) {
    std::memcpy (values.data (), output.data () + newline + 1, expected * sizeof (double));
  }
  return true;
}

t8gui_json
t8gui_python_info (const std::string &python)
{
  if (python.empty ()) {
    return { { "error", "Python is switched off (t8gui was started with --no-python)" } };
  }
  const std::string path = t8gui_find_executable (python);
  if (path.empty ()) {
    return { { "error", python + " was not found; start t8gui with --python <interpreter>" } };
  }
  std::string output;
  if (t8gui_run ({ path, "-c", "import sys; print(sys.version.split()[0])" }, output, 30) != 0) {
    return { { "error", path + " does not run: " + output } };
  }
  while (!output.empty () && (output.back () == '\n' || output.back () == '\r' || output.back () == ' ')) {
    output.pop_back ();
  }
  return { { "path", path }, { "version", output } };
}
