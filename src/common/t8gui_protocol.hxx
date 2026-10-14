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

/** \file t8gui_protocol.hxx
 * Framing of the messages between the t8gui server and rank 0 of the worker.
 *
 * A frame is a 16 byte header followed by a JSON text and an optional binary payload:
 *   char     magic[4]     = "T8GF"
 *   uint32_t json_size
 *   uint64_t binary_size
 *   char     json[json_size]
 *   char     binary[binary_size]
 * Both processes run on the same machine (or the same cluster), so integers use the native byte order.
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

/** Upper bound for the JSON part of a frame; larger frames are treated as corrupt. */
inline constexpr uint32_t t8gui_max_frame_json_size = 256u << 20;

/** Write one frame to a file descriptor.
 * \param [in] fd           A connected socket or pipe.
 * \param [in] json         The JSON text.
 * \param [in] binary       Binary payload, may be NULL if \a binary_size is 0.
 * \param [in] binary_size  Size of the binary payload in bytes.
 * \return true on success, false if the connection broke.
 */
bool
t8gui_write_frame (int fd, const std::string &json, const void *binary, size_t binary_size);

/** Read one frame from a file descriptor. Blocks until a complete frame arrived.
 * \param [in]  fd      A connected socket or pipe.
 * \param [out] json    The JSON text.
 * \param [out] binary  The binary payload (empty if there is none).
 * \return true on success, false on end of stream or a malformed frame.
 */
bool
t8gui_read_frame (int fd, std::string &json, std::vector<char> &binary);

/** Write exactly \a size bytes, retrying on partial writes and EINTR. \return true on success. */
bool
t8gui_write_all (int fd, const void *data, size_t size);

/** Read exactly \a size bytes, retrying on partial reads and EINTR. \return true on success, false on EOF/error. */
bool
t8gui_read_all (int fd, void *data, size_t size);
