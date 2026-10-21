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

/** \file t8gui_mpi_utils.hxx
 * Small collective helpers used by the worker.
 */

#pragma once

#include <sc.h>

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

/** Broadcast a string from rank 0 to all ranks of \a comm. */
void
t8gui_bcast_string (std::string &text, sc_MPI_Comm comm);

/** Collective agreement on success: true iff \a local_ok is true on every rank. */
bool
t8gui_all_ok (bool local_ok, sc_MPI_Comm comm);

/** Like \ref t8gui_all_ok, but on failure \a error on rank 0 becomes the error of the lowest failing rank, so a
 * failure on another rank is reported with its reason. */
bool
t8gui_all_ok_with_error (bool local_ok, std::string &error, sc_MPI_Comm comm);

/** Gather byte buffers on rank 0 in rank order. Uses chunked point-to-point messages, so neither the per-rank
 * nor the total size is limited by MPI's int counts.
 * \param [in]  local   This rank's bytes.
 * \param [out] global  On rank 0: the concatenation of all ranks' bytes. Untouched on other ranks.
 * \param [out] sizes   On rank 0: the byte count of every rank. Untouched on other ranks.
 * \param [in]  comm    The communicator.
 */
void
t8gui_gather_bytes (const std::vector<char> &local, std::vector<char> &global, std::vector<uint64_t> &sizes,
                    sc_MPI_Comm comm);

/** Typed convenience wrapper around \ref t8gui_gather_bytes for trivially copyable element types. */
template <class T>
void
t8gui_gather_vector (const std::vector<T> &local, std::vector<T> &global, std::vector<uint64_t> &counts,
                     sc_MPI_Comm comm)
{
  std::vector<char> local_bytes (local.size () * sizeof (T));
  if (!local.empty ()) {
    std::copy_n (reinterpret_cast<const char *> (local.data ()), local_bytes.size (), local_bytes.data ());
  }
  std::vector<char> global_bytes;
  std::vector<uint64_t> byte_sizes;
  t8gui_gather_bytes (local_bytes, global_bytes, byte_sizes, comm);
  int rank;
  sc_MPI_Comm_rank (comm, &rank);
  if (rank == 0) {
    global.resize (global_bytes.size () / sizeof (T));
    if (!global.empty ()) {
      std::copy_n (global_bytes.data (), global_bytes.size (), reinterpret_cast<char *> (global.data ()));
    }
    counts.resize (byte_sizes.size ());
    for (size_t i = 0; i < byte_sizes.size (); ++i) {
      counts[i] = byte_sizes[i] / sizeof (T);
    }
  }
}
