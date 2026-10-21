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

#include "t8gui_mpi_utils.hxx"

#include <sc.h>

#include <algorithm>

namespace
{

/** Maximum number of bytes per point-to-point message. */
constexpr uint64_t max_message_bytes = uint64_t { 1 } << 30;

constexpr int gather_tag = 4711;

}  // namespace

void
t8gui_bcast_string (std::string &text, sc_MPI_Comm comm)
{
  long long size = static_cast<long long> (text.size ());
  int mpiret = sc_MPI_Bcast (&size, 1, sc_MPI_LONG_LONG_INT, 0, comm);
  SC_CHECK_MPI (mpiret);
  text.resize (static_cast<size_t> (size));
  for (long long offset = 0; offset < size;) {
    const int chunk = static_cast<int> (std::min<long long> (size - offset, max_message_bytes));
    mpiret = sc_MPI_Bcast (text.data () + offset, chunk, sc_MPI_CHAR, 0, comm);
    SC_CHECK_MPI (mpiret);
    offset += chunk;
  }
}

bool
t8gui_all_ok (bool local_ok, sc_MPI_Comm comm)
{
  int local = local_ok ? 1 : 0;
  int global = 0;
  const int mpiret = sc_MPI_Allreduce (&local, &global, 1, sc_MPI_INT, sc_MPI_MIN, comm);
  SC_CHECK_MPI (mpiret);
  return global == 1;
}

bool
t8gui_all_ok_with_error (bool local_ok, std::string &error, sc_MPI_Comm comm)
{
  int rank, size;
  sc_MPI_Comm_rank (comm, &rank);
  sc_MPI_Comm_size (comm, &size);
  const int candidate = local_ok ? size : rank;
  int failed = size;
  int mpiret = sc_MPI_Allreduce (&candidate, &failed, 1, sc_MPI_INT, sc_MPI_MIN, comm);
  SC_CHECK_MPI (mpiret);
  if (failed == size) {
    return true;
  }
  if (failed != 0) {
    long long length = static_cast<long long> (error.size ());
    if (rank == failed) {
      mpiret = sc_MPI_Send (&length, 1, sc_MPI_LONG_LONG_INT, 0, 4714, comm);
      SC_CHECK_MPI (mpiret);
      mpiret = sc_MPI_Send (error.data (), static_cast<int> (length), sc_MPI_CHAR, 0, 4715, comm);
      SC_CHECK_MPI (mpiret);
    }
    else if (rank == 0) {
      mpiret = sc_MPI_Recv (&length, 1, sc_MPI_LONG_LONG_INT, failed, 4714, comm, sc_MPI_STATUS_IGNORE);
      SC_CHECK_MPI (mpiret);
      error.resize (static_cast<size_t> (length));
      mpiret
        = sc_MPI_Recv (error.data (), static_cast<int> (length), sc_MPI_CHAR, failed, 4715, comm, sc_MPI_STATUS_IGNORE);
      SC_CHECK_MPI (mpiret);
    }
  }
  if (rank == 0 && error.empty ()) {
    error = "the command failed on process " + std::to_string (failed);
  }
  return false;
}

void
t8gui_gather_bytes (const std::vector<char> &local, std::vector<char> &global, std::vector<uint64_t> &sizes,
                    sc_MPI_Comm comm)
{
  int rank, size;
  sc_MPI_Comm_rank (comm, &rank);
  sc_MPI_Comm_size (comm, &size);

  unsigned long long local_size = local.size ();
  std::vector<unsigned long long> all_sizes (rank == 0 ? size : 0);
  int mpiret = sc_MPI_Gather (&local_size, 1, sc_MPI_UNSIGNED_LONG_LONG, all_sizes.data (), 1,
                              sc_MPI_UNSIGNED_LONG_LONG, 0, comm);
  SC_CHECK_MPI (mpiret);

  if (rank == 0) {
    uint64_t total = 0;
    sizes.assign (all_sizes.begin (), all_sizes.end ());
    for (const uint64_t s : sizes) {
      total += s;
    }
    global.resize (total);
    std::copy (local.begin (), local.end (), global.begin ());
    uint64_t offset = local.size ();
    for (int source = 1; source < size; ++source) {
      for (uint64_t received = 0; received < sizes[source];) {
        const int chunk = static_cast<int> (std::min (sizes[source] - received, max_message_bytes));
        mpiret = sc_MPI_Recv (global.data () + offset + received, chunk, sc_MPI_BYTE, source, gather_tag, comm,
                              sc_MPI_STATUS_IGNORE);
        SC_CHECK_MPI (mpiret);
        received += chunk;
      }
      offset += sizes[source];
    }
  }
  else {
    for (uint64_t sent = 0; sent < local.size ();) {
      const int chunk = static_cast<int> (std::min<uint64_t> (local.size () - sent, max_message_bytes));
      mpiret = sc_MPI_Send (local.data () + sent, chunk, sc_MPI_BYTE, 0, gather_tag, comm);
      SC_CHECK_MPI (mpiret);
      sent += chunk;
    }
  }
}
