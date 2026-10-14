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

#include "t8gui_events.hxx"

namespace
{

/** A browser that stops reading must not make the server buffer without bound. */
constexpr size_t max_queued_events = 5000;

constexpr size_t max_log_lines = 5000;

double
now_seconds ()
{
  return std::chrono::duration<double> (std::chrono::system_clock::now ().time_since_epoch ()).count ();
}

}  // namespace

void
t8gui_events::publish (const std::string &type, const nlohmann::json &data)
{
  const std::string message = "event: " + type + "\ndata: " + data.dump () + "\n\n";
  {
    std::lock_guard<std::mutex> lock (mutex);
    for (auto &[id, queue] : queues) {
      queue.push_back (message);
      if (queue.size () > max_queued_events) {
        queue.pop_front ();
      }
    }
  }
  changed.notify_all ();
}

void
t8gui_events::log (const std::string &source, const std::string &text)
{
  nlohmann::json line;
  {
    std::lock_guard<std::mutex> lock (mutex);
    line = { { "seq", next_log_sequence++ }, { "time", now_seconds () }, { "source", source }, { "text", text } };
    logs.push_back (line);
    if (logs.size () > max_log_lines) {
      logs.pop_front ();
    }
  }
  publish ("log", line);
}

nlohmann::json
t8gui_events::recent_logs (size_t max_lines) const
{
  std::lock_guard<std::mutex> lock (mutex);
  nlohmann::json result = nlohmann::json::array ();
  const size_t start = logs.size () > max_lines ? logs.size () - max_lines : 0;
  for (size_t i = start; i < logs.size (); ++i) {
    result.push_back (logs[i]);
  }
  return result;
}

int
t8gui_events::subscribe ()
{
  std::lock_guard<std::mutex> lock (mutex);
  const int id = next_subscriber++;
  queues[id];
  return id;
}

std::string
t8gui_events::next (int subscriber, std::chrono::milliseconds timeout)
{
  std::unique_lock<std::mutex> lock (mutex);
  changed.wait_for (lock, timeout, [&] {
    const auto it = queues.find (subscriber);
    return is_closed || it == queues.end () || !it->second.empty ();
  });
  const auto it = queues.find (subscriber);
  if (it == queues.end () || it->second.empty ()) {
    return std::string ();
  }
  std::string message = std::move (it->second.front ());
  it->second.pop_front ();
  return message;
}

void
t8gui_events::unsubscribe (int subscriber)
{
  std::lock_guard<std::mutex> lock (mutex);
  queues.erase (subscriber);
}

void
t8gui_events::close ()
{
  {
    std::lock_guard<std::mutex> lock (mutex);
    is_closed = true;
  }
  changed.notify_all ();
}

bool
t8gui_events::closed () const
{
  std::lock_guard<std::mutex> lock (mutex);
  return is_closed;
}
