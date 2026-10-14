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

/** \file t8gui_events.hxx
 * Fan-out of server events to all connected browsers (Server-Sent Events) and a ring buffer of log lines.
 */

#pragma once

#include <nlohmann/json.hpp>

#include <chrono>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <string>

class t8gui_events {
 public:
  /** Send an event to every subscriber. Thread safe. */
  void
  publish (const std::string &type, const nlohmann::json &data);

  /** Store a log line and publish it as a "log" event. Thread safe. */
  void
  log (const std::string &source, const std::string &text);

  /** The most recent log lines (oldest first). */
  nlohmann::json
  recent_logs (size_t max_lines) const;

  /** Register a new subscriber. \return its id. */
  int
  subscribe ();

  /** Wait for the next event of a subscriber.
   * \return the formatted SSE message, or an empty string on timeout. */
  std::string
  next (int subscriber, std::chrono::milliseconds timeout);

  void
  unsubscribe (int subscriber);

  /** Wake up all waiting subscribers (on shutdown). */
  void
  close ();

  bool
  closed () const;

 private:
  mutable std::mutex mutex;
  std::condition_variable changed;
  std::map<int, std::deque<std::string>> queues;
  std::deque<nlohmann::json> logs;
  long long next_log_sequence = 0;
  int next_subscriber = 1;
  bool is_closed = false;
};
