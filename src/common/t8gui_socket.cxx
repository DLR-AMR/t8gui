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

#include "t8gui_socket.hxx"

#include <arpa/inet.h>
#include <cerrno>
#include <cstring>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

namespace
{

void
set_no_delay (int fd)
{
  const int one = 1;
  setsockopt (fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof (one));
}

}  // namespace

int
t8gui_tcp_listen (const std::string &host, int port, int *bound_port, std::string &error)
{
  const int fd = socket (AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (fd < 0) {
    error = std::string ("socket: ") + std::strerror (errno);
    return -1;
  }
  const int one = 1;
  setsockopt (fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof (one));

  sockaddr_in addr {};
  addr.sin_family = AF_INET;
  addr.sin_port = htons (static_cast<uint16_t> (port));
  if (inet_pton (AF_INET, host.c_str (), &addr.sin_addr) != 1) {
    error = "invalid IPv4 address: " + host;
    close (fd);
    return -1;
  }
  if (bind (fd, reinterpret_cast<sockaddr *> (&addr), sizeof (addr)) != 0 || listen (fd, 4) != 0) {
    error = std::string ("bind/listen: ") + std::strerror (errno);
    close (fd);
    return -1;
  }
  socklen_t len = sizeof (addr);
  getsockname (fd, reinterpret_cast<sockaddr *> (&addr), &len);
  *bound_port = ntohs (addr.sin_port);
  return fd;
}

int
t8gui_tcp_accept (int listen_fd, int timeout_ms)
{
  pollfd pfd { listen_fd, POLLIN, 0 };
  int ready;
  do {
    ready = poll (&pfd, 1, timeout_ms);
  } while (ready < 0 && errno == EINTR);
  if (ready <= 0) {
    return -1;
  }
  const int fd = accept4 (listen_fd, nullptr, nullptr, SOCK_CLOEXEC);
  if (fd >= 0) {
    set_no_delay (fd);
  }
  return fd;
}

int
t8gui_tcp_connect (const std::string &host, int port, std::string &error)
{
  addrinfo hints {};
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  addrinfo *result = nullptr;
  const std::string port_string = std::to_string (port);
  const int status = getaddrinfo (host.c_str (), port_string.c_str (), &hints, &result);
  if (status != 0) {
    error = std::string ("getaddrinfo: ") + gai_strerror (status);
    return -1;
  }
  int fd = -1;
  for (addrinfo *ai = result; ai != nullptr; ai = ai->ai_next) {
    fd = socket (ai->ai_family, ai->ai_socktype | SOCK_CLOEXEC, ai->ai_protocol);
    if (fd < 0) {
      continue;
    }
    if (connect (fd, ai->ai_addr, ai->ai_addrlen) == 0) {
      break;
    }
    error = std::string ("connect: ") + std::strerror (errno);
    close (fd);
    fd = -1;
  }
  freeaddrinfo (result);
  if (fd >= 0) {
    set_no_delay (fd);
  }
  return fd;
}
