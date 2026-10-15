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

/** \file t8gui_http.cxx
 * The HTTP API of the server. See docs in the README; all responses are JSON {ok, result | error} except the
 * binary mesh payloads and the event stream.
 */

#include "t8gui_app.hxx"

#include <httplib.h>

#include <chrono>
#include <filesystem>
#include <memory>

namespace fs = std::filesystem;
using nlohmann::json;

namespace
{

void
send_json (httplib::Response &res, const json &body, int status = 200)
{
  res.status = status;
  res.set_header ("Cache-Control", "no-store");
  res.set_content (body.dump (), "application/json");
}

void
send_error (httplib::Response &res, const std::string &message, int status = 200)
{
  send_json (res, { { "ok", false }, { "error", message } }, status);
}

void
send_result (httplib::Response &res, const json &result)
{
  send_json (res, { { "ok", true }, { "result", result } });
}

/** Parse a JSON request body; an empty body is an empty object. */
bool
parse_body (const httplib::Request &req, json &body)
{
  if (req.body.empty ()) {
    body = json::object ();
    return true;
  }
  body = json::parse (req.body, nullptr, false);
  return !body.is_discarded () && body.is_object ();
}

std::string
cookie_value (const httplib::Request &req, const std::string &name)
{
  const std::string cookies = req.get_header_value ("Cookie");
  size_t pos = 0;
  while (pos < cookies.size ()) {
    size_t end = cookies.find (';', pos);
    if (end == std::string::npos) {
      end = cookies.size ();
    }
    std::string item = cookies.substr (pos, end - pos);
    const size_t first = item.find_first_not_of (' ');
    item = first == std::string::npos ? std::string () : item.substr (first);
    if (item.compare (0, name.size () + 1, name + "=") == 0) {
      return item.substr (name.size () + 1);
    }
    pos = end + 1;
  }
  return std::string ();
}

/** Constant time comparison of secrets. */
bool
same_secret (const std::string &a, const std::string &b)
{
  if (a.size () != b.size ()) {
    return false;
  }
  unsigned char difference = 0;
  for (size_t i = 0; i < a.size (); ++i) {
    difference |= static_cast<unsigned char> (a[i] ^ b[i]);
  }
  return difference == 0;
}

std::string
host_without_port (const std::string &host)
{
  if (!host.empty () && host[0] == '[') {
    const size_t close = host.find (']');
    return close == std::string::npos ? host : host.substr (0, close + 1);
  }
  const size_t colon = host.rfind (':');
  return colon == std::string::npos ? host : host.substr (0, colon);
}

bool
is_loopback (const std::string &host)
{
  return host == "127.0.0.1" || host == "localhost" || host == "::1" || host == "[::1]";
}

bool
is_mutating (const std::string &cmd)
{
  return cmd.rfind ("cmesh.", 0) == 0 || cmd.rfind ("forest.", 0) == 0 || cmd == "object.delete"
         || cmd == "object.rename";
}

std::string
sanitize_name (const std::string &name)
{
  std::string safe;
  for (const char c : name) {
    safe.push_back ((std::isalnum (static_cast<unsigned char> (c)) || c == '-' || c == '_') ? c : '_');
  }
  return safe.empty () ? std::string ("export") : safe;
}

/** Served at / when there is no built web interface. Self-contained, since t8gui must work offline. */
const char *fallback_page = R"HTML(<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="color-scheme" content="light dark"><title>t8gui</title>
<style>body{font:15px/1.5 system-ui,sans-serif;max-width:42rem;margin:4rem auto;padding:0 1rem}
h1{font-size:1.6em;line-height:1.25}
code{background:rgba(128,128,128,.2);padding:.1rem .3rem;border-radius:4px;white-space:nowrap}</style></head>
<body><h1>t8gui was built without its web interface</h1>
<p>The server is running, but the build skipped the web interface, or building it failed.</p>
<p>To get the interface:</p>
<ol><li>Install Node.js 22.12 or newer if you don't have it; see &ldquo;Node.js&rdquo; under Requirements in
<code>INSTALL.md</code>.</li>
<li>In the source directory, run <code>cmake --build build</code> again and look for errors from npm.</li>
<li>If you use an installed t8gui, install it again with the prefix you used before, e.g.
<code>cmake --install build --prefix ~/.local</code>.</li>
<li>Restart t8gui and reload this page.</li></ol>
<p>Or start t8gui with <code>--static-dir &lt;dir&gt;</code>, where <code>&lt;dir&gt;</code> contains a built web
interface, such as <code>frontend/dist</code> in the source directory.</p>
<p>The API is available under <code>/api</code>.</p></body></html>)HTML";

/** Resolve file paths in a command and convert/mesh files with gmsh where needed. Fills \a request with the
 * command that will be sent to the worker. */
bool
prepare_command (t8gui_app &app, json &request, std::string &error)
{
  const std::string cmd = request.value ("cmd", "");
  json &args = request["args"];
  if (!args.is_object ()) {
    args = json::object ();
  }
  if (cmd == "cmesh.msh" || cmd == "cmesh.vtk" || cmd == "cmesh.geometry") {
    std::string path;
    if (!args.contains ("path") || !args["path"].is_string ()
        || !app.files->resolve (args["path"].get<std::string> (), path, error)) {
      if (error.empty ()) {
        error = "missing path";
      }
      return false;
    }
    const std::string original_name = fs::path (path).filename ().string ();
    if (!args.contains ("name")) {
      args["name"] = original_name;
    }
    if (cmd == "cmesh.vtk") {
      args["path"] = path;
      return true;
    }
    if (cmd == "cmesh.geometry") {
      if (fs::path (path).extension () == ".geo" && !args.value ("trust_script", false)) {
        error = ".geo files are scripts that gmsh executes; confirm that you trust this file";
        return false;
      }
      const int dim = args.value ("dim", 3);
      /* CAD files keep their geometry if t8code can use it: curved boundaries instead of straight edges. */
      const std::string extension = fs::path (path).extension ().string ();
      const bool cad_file = extension == ".brep" || extension == ".step" || extension == ".stp" || extension == ".iges"
                            || extension == ".igs";
      const bool occ = app.session->status ().value ("capabilities", json::object ()).value ("occ", false);
      const bool use_cad = args.value ("use_cad", cad_file && occ);
      if (use_cad && !(cad_file && occ)) {
        error = occ ? "CAD geometry can only be kept for .brep, .step and .iges files"
                    : "CAD geometry needs a t8code built with OpenCASCADE";
        return false;
      }
      std::string meshed;
      if (!app.files->gmsh_mesh (path, dim, args.value ("mesh_size", 0.0), args.value ("recombine", false), use_cad,
                                 meshed, error)) {
        return false;
      }
      request["cmd"] = "cmesh.msh";
      args = { { "path", meshed }, { "dim", dim }, { "name", args["name"] }, { "use_cad", use_cad } };
      return true;
    }
    /* cmesh.msh: convert anything t8code cannot read directly. */
    const json sniff = app.files->sniff (path);
    if (!args.contains ("dim")) {
      args["dim"] = sniff.value ("suggested_dim", 3);
    }
    if (args.value ("use_cad", false)) {
      /* Converting would lose the parametric coordinates, and the .brep would not be next to the result. */
      if (!sniff.value ("readable", false)) {
        error = "CAD geometry needs a file that t8code reads directly (ASCII MSH 4.1, first-order elements); save it "
                "from gmsh with Mesh.MshFileVersion = 4.1, Mesh.Binary = 0 and Mesh.SaveParametric = 1";
        return false;
      }
      if (!sniff.value ("msh", json::object ()).value ("parametric", false)) {
        error = "CAD geometry needs parametric node coordinates; save the mesh from gmsh with Mesh.SaveParametric = 1";
        return false;
      }
    }
    if (!sniff.value ("readable", false)) {
      if (!sniff.value ("needs_conversion", false)) {
        error = sniff.value ("reason", std::string ("the file cannot be read"));
        return false;
      }
      std::string converted;
      if (!app.files->gmsh_convert (path, sniff.value ("first_order", false), converted, error)) {
        error += " (" + sniff.value ("reason", std::string ()) + ")";
        return false;
      }
      path = converted;
    }
    args["path"] = path;
    return true;
  }
  if (cmd == "object.export_vtk") {
    std::string directory = app.files->export_directory ();
    if (args.contains ("directory") && args["directory"].is_string ()) {
      if (!app.files->resolve (args["directory"].get<std::string> (), directory, error)) {
        return false;
      }
    }
    const std::string name
      = sanitize_name (args.value ("name", std::string ("object") + std::to_string (args.value ("id", 0))));
    args = { { "id", args.value ("id", 0) }, { "prefix", (fs::path (directory) / name).string () } };
    return true;
  }
  return true;
}

}  // namespace

void
t8gui_app::refresh_objects ()
{
  const t8gui_command_result result = session->execute ({ { "cmd", "object.list" } }, false);
  json list = result.ok ? result.reply["result"] : json::array ();
  {
    std::lock_guard<std::mutex> lock (objects_mutex);
    objects = list;
  }
  events.publish ("objects", { { "objects", list } });
}

json
t8gui_app::status ()
{
  json objects_copy;
  {
    std::lock_guard<std::mutex> lock (objects_mutex);
    objects_copy = objects;
  }
  return { { "server",
             { { "version", T8GUI_VERSION },
               { "hostname", hostname },
               { "cores", cores },
               { "max_np", config.max_np },
               { "launcher", config.launcher },
               { "mpi", config.mpi_flavor },
               { "gmsh", files->gmsh_version () },
               { "data_roots", files->roots () },
               { "max_upload_mb", config.max_upload_mb },
               { "max_elements", config.max_elements } } },
           { "session", session->status () },
           { "objects", objects_copy } };
}

void
t8gui_install_routes (httplib::Server &server, t8gui_app &app)
{
  const bool loopback = is_loopback (app.config.host);

  /* ---- Access control ------------------------------------------------------------------------------ */
  server.set_pre_routing_handler ([&app, loopback] (const httplib::Request &req, httplib::Response &res) {
    /* DNS rebinding: a loopback server only answers to loopback (or explicitly allowed) host names. */
    if (loopback) {
      const std::string host = host_without_port (req.get_header_value ("Host"));
      bool allowed = is_loopback (host) || host == app.hostname;
      for (const std::string &extra : app.config.allowed_hosts) {
        allowed = allowed || host == extra;
      }
      if (!allowed) {
        send_error (res, "host not allowed", 403);
        return httplib::Server::HandlerResponse::Handled;
      }
    }
    if (app.config.token.empty ()) {
      return httplib::Server::HandlerResponse::Unhandled;
    }
    /* Opening the printed URL (…/?token=…) stores the token in a cookie. */
    if (req.method == "GET" && req.has_param ("token")) {
      if (same_secret (req.get_param_value ("token"), app.config.token)) {
        res.set_header ("Set-Cookie", "t8gui_token=" + app.config.token + "; Path=/; HttpOnly; SameSite=Strict");
        res.set_redirect (req.path.empty () ? "/" : req.path);
      }
      else {
        send_error (res, "invalid token", 401);
      }
      return httplib::Server::HandlerResponse::Handled;
    }
    if (req.path.rfind ("/api/", 0) != 0) {
      return httplib::Server::HandlerResponse::Unhandled; /* the static UI itself is public */
    }
    std::string presented = cookie_value (req, "t8gui_token");
    const std::string authorization = req.get_header_value ("Authorization");
    if (authorization.rfind ("Bearer ", 0) == 0) {
      presented = authorization.substr (7);
    }
    if (!same_secret (presented, app.config.token)) {
      send_error (res, "authentication required: open the URL with the token printed by the server", 401);
      return httplib::Server::HandlerResponse::Handled;
    }
    if (req.method != "GET" && req.method != "HEAD") {
      /* CSRF: browsers can only send this header after a CORS preflight, which we never allow. */
      if (req.get_header_value ("X-T8GUI") != "1") {
        send_error (res, "missing X-T8GUI header", 403);
        return httplib::Server::HandlerResponse::Handled;
      }
      const std::string origin = req.get_header_value ("Origin");
      if (!origin.empty () && origin != "http://" + req.get_header_value ("Host")) {
        send_error (res, "cross-origin request rejected", 403);
        return httplib::Server::HandlerResponse::Handled;
      }
    }
    return httplib::Server::HandlerResponse::Unhandled;
  });

  /* ---- Status and session ---------------------------------------------------------------------------- */
  server.Get ("/api/status",
              [&app] (const httplib::Request &, httplib::Response &res) { send_result (res, app.status ()); });

  server.Get ("/api/sources", [&app] (const httplib::Request &, httplib::Response &res) {
    const json hello = app.session->hello ();
    if (!hello.is_object ()) {
      send_error (res, "no t8code worker is running");
      return;
    }
    send_result (res, { { "examples", hello.value ("examples", json::array ()) },
                        { "p4est", hello.value ("p4est", json::array ()) },
                        { "schemes", hello.value ("schemes", json::array ()) },
                        { "log_levels", hello.value ("log_levels", json::array ()) },
                        { "capabilities", hello.value ("capabilities", json::object ()) },
                        { "gmsh", !app.files->gmsh_version ().empty () } });
  });

  const auto start_worker = [&app] (int np, bool replay, std::string &error) {
    if (np < 1 || np > app.config.max_np) {
      error = "the number of processes must be between 1 and " + std::to_string (app.config.max_np);
      return false;
    }
    app.session->stop ();
    if (!app.session->start (np, error)) {
      return false;
    }
    bool ok = true;
    if (replay) {
      ok = app.session->replay (error);
    }
    else {
      app.session->set_journal (json::array ());
    }
    app.refresh_objects ();
    return ok;
  };

  server.Post ("/api/session/start", [&app, start_worker] (const httplib::Request &req, httplib::Response &res) {
    json body;
    if (!parse_body (req, body)) {
      send_error (res, "invalid JSON", 400);
      return;
    }
    std::string error;
    const bool replay = body.value ("replay", true);
    if (!start_worker (body.value ("np", 1), replay, error)) {
      send_error (res, error);
      return;
    }
    send_result (res, app.status ());
  });

  server.Post ("/api/session/stop", [&app] (const httplib::Request &, httplib::Response &res) {
    app.session->stop ();
    send_result (res, app.status ());
  });

  server.Post ("/api/session/kill", [&app] (const httplib::Request &, httplib::Response &res) {
    app.session->kill ();
    send_result (res, json::object ());
  });

  server.Get ("/api/logs", [&app] (const httplib::Request &, httplib::Response &res) {
    send_result (res, app.events.recent_logs (2000));
  });

  /* The report about the last worker crash (report.md; its directory also has replay.json and input files). */
  server.Get ("/api/crash-report", [&app] (const httplib::Request &, httplib::Response &res) {
    const std::string directory = app.session->status ().value ("crash_report", std::string ());
    const fs::path report = fs::path (directory) / "report.md";
    std::error_code ec;
    if (directory.empty () || !fs::is_regular_file (report, ec)) {
      send_error (res, "there is no crash report", 404);
      return;
    }
    res.set_header ("Content-Disposition",
                    "attachment; filename=\"" + fs::path (directory).filename ().string () + ".md\"");
    res.set_file_content (report.string (), "text/markdown; charset=utf-8");
  });

  server.Get ("/api/events", [&app] (const httplib::Request &, httplib::Response &res) {
    const int subscriber = app.events.subscribe ();
    res.set_header ("Cache-Control", "no-cache");
    res.set_header ("X-Accel-Buffering", "no");
    res.set_chunked_content_provider (
      "text/event-stream",
      [&app, subscriber] (size_t, httplib::DataSink &sink) {
        if (app.events.closed ()) {
          return false;
        }
        std::string message = app.events.next (subscriber, std::chrono::milliseconds (15000));
        if (message.empty ()) {
          message = ": keepalive\n\n";
        }
        return sink.write (message.data (), message.size ());
      },
      [&app, subscriber] (bool) { app.events.unsubscribe (subscriber); });
  });

  /* ---- Files ----------------------------------------------------------------------------------------- */
  server.Get ("/api/fs/roots",
              [&app] (const httplib::Request &, httplib::Response &res) { send_result (res, app.files->roots ()); });

  server.Get ("/api/fs/list", [&app] (const httplib::Request &req, httplib::Response &res) {
    json listing;
    std::string error;
    if (!app.files->list (req.get_param_value ("path"), listing, error)) {
      send_error (res, error);
      return;
    }
    send_result (res, listing);
  });

  server.Get ("/api/fs/sniff", [&app] (const httplib::Request &req, httplib::Response &res) {
    std::string path, error;
    if (!app.files->resolve (req.get_param_value ("path"), path, error)) {
      send_error (res, error);
      return;
    }
    if (!fs::is_regular_file (path)) {
      send_error (res, "not a file: " + path);
      return;
    }
    send_result (res, app.files->sniff (path));
  });

  server.Post ("/api/fs/upload", [&app] (const httplib::Request &req, httplib::Response &res) {
    if (!req.form.has_file ("file")) {
      send_error (res, "expected a multipart field 'file'", 400);
      return;
    }
    const auto &file = req.form.get_file ("file");
    std::string path, error;
    if (!app.files->store_upload (file.filename, file.content, path, error)) {
      send_error (res, error);
      return;
    }
    /* A Gmsh file may come with its CAD geometry. */
    if (req.form.has_file ("brep")) {
      const auto &brep = req.form.get_file ("brep");
      std::string brep_path;
      app.files->store_upload (fs::path (path).stem ().string () + ".brep", brep.content, brep_path, error);
    }
    app.events.log ("server", "Uploaded " + path);
    send_result (res, { { "path", path }, { "sniff", app.files->sniff (path) } });
  });

  server.Get ("/api/fs/download", [&app] (const httplib::Request &req, httplib::Response &res) {
    std::string path, error;
    if (!app.files->resolve (req.get_param_value ("path"), path, error) || !fs::is_regular_file (path)) {
      send_error (res, error.empty () ? "not a file" : error, 404);
      return;
    }
    res.set_header ("Content-Disposition", "attachment; filename=\"" + fs::path (path).filename ().string () + "\"");
    res.set_file_content (path, "application/octet-stream");
  });

  /* ---- Commands -------------------------------------------------------------------------------------- */
  server.Post ("/api/command", [&app] (const httplib::Request &req, httplib::Response &res) {
    json request;
    if (!parse_body (req, request) || !request.contains ("cmd") || !request["cmd"].is_string ()) {
      send_error (res, "expected {\"cmd\": ..., \"args\": {...}}", 400);
      return;
    }
    const std::string cmd = request["cmd"].get<std::string> ();
    if (cmd == "shutdown" || cmd == "object.mesh") {
      send_error (res, "command not available here", 400);
      return;
    }
    std::string error;
    if (!prepare_command (app, request, error)) {
      send_json (res, { { "ok", false }, { "error", error } });
      return;
    }
    const t8gui_command_result result
      = app.session->execute ({ { "cmd", request["cmd"] }, { "args", request["args"] } }, is_mutating (cmd));
    if (result.ok && is_mutating (cmd)) {
      app.refresh_objects ();
    }
    if (!result.ok) {
      send_json (res, { { "ok", false }, { "error", result.error } });
      return;
    }
    send_result (res, result.reply["result"]);
  });

  server.Get ("/api/objects", [&app] (const httplib::Request &, httplib::Response &res) {
    std::lock_guard<std::mutex> lock (app.objects_mutex);
    send_result (res, app.objects);
  });

  server.Get (R"(/api/objects/(\d+)/mesh)", [&app] (const httplib::Request &req, httplib::Response &res) {
    const int id = std::stoi (req.matches[1].str ());
    t8gui_command_result result
      = app.session->execute ({ { "cmd", "object.mesh" }, { "args", { { "id", id } } } }, false);
    if (!result.ok) {
      send_error (res, result.error, 404);
      return;
    }
    auto payload = std::make_shared<std::vector<char>> (std::move (result.payload));
    res.set_header ("Cache-Control", "no-store");
    res.set_content_provider (payload->size (), "application/octet-stream",
                              [payload] (size_t offset, size_t length, httplib::DataSink &sink) {
                                const size_t chunk = std::min<size_t> (length, size_t { 1 } << 22);
                                return sink.write (payload->data () + offset, chunk);
                              });
  });

  /* ---- Pipeline state -------------------------------------------------------------------------------- */
  server.Get ("/api/state", [&app] (const httplib::Request &, httplib::Response &res) {
    send_result (res, { { "format", "t8gui-state" }, { "version", 1 }, { "journal", app.session->journal () } });
  });

  server.Put ("/api/state", [&app, start_worker] (const httplib::Request &req, httplib::Response &res) {
    json body;
    if (!parse_body (req, body) || body.value ("format", "") != "t8gui-state" || !body.contains ("journal")
        || !body["journal"].is_array ()) {
      send_error (res, "not a t8gui state file", 400);
      return;
    }
    const int np = std::max (1, app.session->status ().value ("np", 1));
    app.session->stop ();
    app.session->set_journal (body["journal"]);
    std::string error;
    if (!start_worker (np, true, error)) {
      send_error (res, error);
      return;
    }
    send_result (res, app.status ());
  });

  /* ---- The web UI ------------------------------------------------------------------------------------ */
  if (!app.config.static_dir.empty () && fs::is_regular_file (fs::path (app.config.static_dir) / "index.html")) {
    server.set_mount_point ("/", app.config.static_dir);
  }
  else {
    server.Get (
      "/", [] (const httplib::Request &, httplib::Response &res) { res.set_content (fallback_page, "text/html"); });
  }
}
