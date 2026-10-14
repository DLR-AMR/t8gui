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

/** \file t8gui_test_protocol.cxx
 * Round trip of frames over a socket pair, including empty and large payloads and a truncated stream.
 */

#include <t8gui_protocol.hxx>

#include <cstdio>
#include <cstdlib>
#include <string>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace
{

int failures = 0;

void
expect (bool condition, const char *what)
{
  if (!condition) {
    std::fprintf (stderr, "FAIL: %s\n", what);
    ++failures;
  }
}

}  // namespace

int
main ()
{
  int fds[2];
  if (socketpair (AF_UNIX, SOCK_STREAM, 0, fds) != 0) {
    std::perror ("socketpair");
    return EXIT_FAILURE;
  }

  /* A payload larger than the socket buffer forces partial reads and writes. */
  std::vector<char> big (32u << 20);
  for (size_t i = 0; i < big.size (); ++i) {
    big[i] = static_cast<char> (i * 2654435761u >> 24);
  }
  const std::string json_a = R"({"cmd":"hello"})";
  const std::string json_b (100000, 'x');

  std::thread writer ([&] {
    expect (t8gui_write_frame (fds[0], json_a, nullptr, 0), "write empty payload");
    expect (t8gui_write_frame (fds[0], json_b, big.data (), big.size ()), "write large payload");
    expect (t8gui_write_frame (fds[0], "", nullptr, 0), "write empty json");
    /* A truncated frame: header promises more than follows. */
    const char partial[8] = { 'T', '8', 'G', 'F', 10, 0, 0, 0 };
    expect (t8gui_write_all (fds[0], partial, sizeof (partial)), "write partial header");
    close (fds[0]);
  });

  std::string json;
  std::vector<char> binary;
  expect (t8gui_read_frame (fds[1], json, binary) && json == json_a && binary.empty (), "read first frame");
  expect (t8gui_read_frame (fds[1], json, binary) && json == json_b && binary == big, "read large frame");
  expect (t8gui_read_frame (fds[1], json, binary) && json.empty () && binary.empty (), "read empty frame");
  expect (!t8gui_read_frame (fds[1], json, binary), "truncated frame is an error");
  expect (!t8gui_read_frame (fds[1], json, binary), "end of stream is an error");
  writer.join ();
  close (fds[1]);

  if (failures == 0) {
    std::printf ("protocol round trip: all checks passed\n");
  }
  return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
