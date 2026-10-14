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

/** \file t8gui_socket.hxx
 * Minimal blocking TCP helpers for the server <-> worker connection.
 */

#pragma once

#include <string>

/** Open a listening TCP socket.
 * \param [in]  host        Address to bind, e.g. "127.0.0.1".
 * \param [in]  port        Port to bind; 0 lets the kernel pick a free port.
 * \param [out] bound_port  The port that was bound.
 * \param [out] error       Description of the failure, if any.
 * \return The socket file descriptor, or -1 on failure.
 */
int
t8gui_tcp_listen (const std::string &host, int port, int *bound_port, std::string &error);

/** Wait for an incoming connection.
 * \param [in] listen_fd   A socket returned by \ref t8gui_tcp_listen.
 * \param [in] timeout_ms  Maximum time to wait; negative waits forever.
 * \return The connected socket, or -1 on timeout or error.
 */
int
t8gui_tcp_accept (int listen_fd, int timeout_ms);

/** Connect to a listening socket.
 * \param [in]  host   Host name or address.
 * \param [in]  port   Port.
 * \param [out] error  Description of the failure, if any.
 * \return The connected socket, or -1 on failure.
 */
int
t8gui_tcp_connect (const std::string &host, int port, std::string &error);
