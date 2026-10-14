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

#include "t8gui_protocol.hxx"

#include <cerrno>
#include <cstring>
#include <sys/socket.h>
#include <unistd.h>

namespace
{

constexpr char frame_magic[4] = { 'T', '8', 'G', 'F' };

/** Writes in chunks so a single huge payload never exceeds what one write call may transfer. */
constexpr size_t max_chunk_size = size_t { 1 } << 30;

}  // namespace

bool
t8gui_write_all (int fd, const void *data, size_t size)
{
  const char *bytes = static_cast<const char *> (data);
  while (size > 0) {
    const size_t chunk = size < max_chunk_size ? size : max_chunk_size;
    /* MSG_NOSIGNAL: a closed peer must not kill the process with SIGPIPE. Fall back to write for pipes. */
    ssize_t written = send (fd, bytes, chunk, MSG_NOSIGNAL);
    if (written < 0 && errno == ENOTSOCK) {
      written = write (fd, bytes, chunk);
    }
    if (written < 0) {
      if (errno == EINTR) {
        continue;
      }
      return false;
    }
    bytes += written;
    size -= static_cast<size_t> (written);
  }
  return true;
}

bool
t8gui_read_all (int fd, void *data, size_t size)
{
  char *bytes = static_cast<char *> (data);
  while (size > 0) {
    const size_t chunk = size < max_chunk_size ? size : max_chunk_size;
    const ssize_t got = read (fd, bytes, chunk);
    if (got < 0) {
      if (errno == EINTR) {
        continue;
      }
      return false;
    }
    if (got == 0) {
      return false;
    }
    bytes += got;
    size -= static_cast<size_t> (got);
  }
  return true;
}

bool
t8gui_write_frame (int fd, const std::string &json, const void *binary, size_t binary_size)
{
  if (json.size () > t8gui_max_frame_json_size) {
    return false;
  }
  char header[16];
  const uint32_t json_size = static_cast<uint32_t> (json.size ());
  const uint64_t binary_size_u64 = binary_size;
  std::memcpy (header, frame_magic, 4);
  std::memcpy (header + 4, &json_size, 4);
  std::memcpy (header + 8, &binary_size_u64, 8);
  if (!t8gui_write_all (fd, header, sizeof (header)) || !t8gui_write_all (fd, json.data (), json.size ())) {
    return false;
  }
  return binary_size == 0 || t8gui_write_all (fd, binary, binary_size);
}

bool
t8gui_read_frame (int fd, std::string &json, std::vector<char> &binary)
{
  char header[16];
  if (!t8gui_read_all (fd, header, sizeof (header)) || std::memcmp (header, frame_magic, 4) != 0) {
    return false;
  }
  uint32_t json_size;
  uint64_t binary_size;
  std::memcpy (&json_size, header + 4, 4);
  std::memcpy (&binary_size, header + 8, 8);
  if (json_size > t8gui_max_frame_json_size) {
    return false;
  }
  json.resize (json_size);
  if (json_size > 0 && !t8gui_read_all (fd, json.data (), json_size)) {
    return false;
  }
  binary.resize (binary_size);
  return binary_size == 0 || t8gui_read_all (fd, binary.data (), binary_size);
}
