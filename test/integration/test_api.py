#!/usr/bin/env python3
# This file is part of t8gui, a web-based GUI for t8code. GPL-2.0-or-later.
"""End-to-end test of the t8gui server API (standard library only).

Usage: test_api.py --server <t8gui> --worker <t8gui-worker> --data <dir>
"""

import argparse
import io
import json
import os
import shutil
import signal
import socket
import struct
import subprocess
import sys
import tarfile
import tempfile
import threading
import time
import urllib.error
import urllib.parse
import urllib.request

TOKEN = "integration-test-token"


class Client:
    def __init__(self, base):
        self.base = base

    def request(self, method, path, body=None, auth=True, extra_headers=None, data=None):
        """Send \a body as JSON, or \a data as it is."""
        headers = {"Content-Type": "application/json"}
        if auth:
            headers["Authorization"] = "Bearer " + TOKEN
            headers["X-T8GUI"] = "1"
        headers.update(extra_headers or {})
        if data is None and body is not None:
            data = json.dumps(body).encode()
        req = urllib.request.Request(self.base + path, data=data, method=method, headers=headers)
        try:
            with urllib.request.urlopen(req, timeout=300) as response:
                return response.status, response.read()
        except urllib.error.HTTPError as error:
            return error.code, error.read()
        except urllib.error.URLError:
            return 0, b""

    def json(self, method, path, body=None, **kwargs):
        status, data = self.request(method, path, body, **kwargs)
        return status, json.loads(data)

    def multipart(self, path, fields, files):
        """POST multipart/form-data: fields {name: text}, files {name: (filename, bytes)}."""
        boundary = "t8gui-test-boundary"
        data = b""
        for name, value in fields.items():
            data += f'--{boundary}\r\nContent-Disposition: form-data; name="{name}"\r\n\r\n{value}\r\n'.encode()
        for name, (filename, content) in files.items():
            data += (f'--{boundary}\r\nContent-Disposition: form-data; name="{name}"; filename="{filename}"\r\n'
                     "Content-Type: application/octet-stream\r\n\r\n").encode() + content + b"\r\n"
        data += f"--{boundary}--\r\n".encode()
        headers = {"Content-Type": "multipart/form-data; boundary=" + boundary}
        status, reply = self.request("POST", path, extra_headers=headers, data=data)
        return status, json.loads(reply)

    def command(self, cmd, **args):
        status, reply = self.json("POST", "/api/command", {"cmd": cmd, "args": args})
        if not reply.get("ok"):
            raise AssertionError(f"{cmd} failed: {reply.get('error')}")
        return reply["result"]


def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def check(condition, message):
    if not condition:
        raise AssertionError(message)
    print("ok:", message)


def wait_for(predicate, timeout, message):
    deadline = time.time() + timeout
    while time.time() < deadline:
        if predicate():
            return
        time.sleep(0.2)
    raise AssertionError("timed out: " + message)


def read_report(directory):
    """report.md and replay.json of the report in \a directory."""
    with open(os.path.join(directory, "report.md"), encoding="utf-8") as f:
        report = f.read()
    with open(os.path.join(directory, "replay.json"), encoding="utf-8") as f:
        return report, json.load(f)


def archive_files(data):
    """The files in a report's .tar.gz, by their path inside it."""
    with tarfile.open(fileobj=io.BytesIO(data), mode="r:gz") as archive:
        return {m.name: archive.extractfile(m).read() for m in archive.getmembers() if m.isfile()}


def decode_payload(data):
    magic, version, header_size = struct.unpack("<4sII", data[:12])
    header = json.loads(data[16:16 + header_size])
    return magic, version, header


def data_array(client, object_id, name):
    """Header entry and raw bytes of the element data array \a name in an object's mesh payload."""
    status, data = client.request("GET", f"/api/objects/{object_id}/mesh")
    check(status == 200, "mesh payload")
    _, _, header = decode_payload(data)
    start = 16 + struct.unpack("<I", data[8:12])[0]
    entry = next((d for d in header["arrays"] if d["name"] == "data:" + name), None)
    if entry is None:
        return None, b""
    return entry, data[start + entry["offset"]:start + entry["offset"] + 8 * entry["count"] * entry["components"]]


def hanging_edges(client, object_id):
    """Edges of a 2D mesh in the unit square that belong to one cell but are not on the boundary."""
    status, data = client.request("GET", f"/api/objects/{object_id}/mesh")
    check(status == 200, "mesh payload")
    _, _, header = decode_payload(data)
    start = 16 + struct.unpack("<I", data[8:12])[0]
    arrays = {}
    for d in header["arrays"]:
        code = {"u8": "B", "u16": "H", "u32": "I", "f32": "f", "f64": "d"}[d["dtype"]]
        arrays[d["name"]] = struct.unpack_from(f"<{d['count'] * d['components']}{code}", data, start + d["offset"])
    origin, points = header["origin"], arrays["points"]
    corners = {2: 4, 3: 3}  # quad, triangle (VTK corner order: edges between consecutive corners)
    uses, position = {}, 0
    for shape in arrays["cell_types"]:
        cell = arrays["connectivity"][position:position + corners[shape]]
        for k in range(len(cell)):
            edge = tuple(sorted((cell[k], cell[(k + 1) % len(cell)])))
            uses[edge] = uses.get(edge, 0) + 1
        position += corners[shape]

    def coordinate(point, c):
        return points[3 * point + c] + origin[c]

    def on_boundary(a, b):
        return any(abs(coordinate(a, c) - side) < 1e-9 and abs(coordinate(b, c) - side) < 1e-9
                   for c in (0, 1) for side in (0.0, 1.0))

    return sum(1 for (a, b), n in uses.items() if n == 1 and not on_boundary(a, b))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--server", required=True)
    parser.add_argument("--worker", required=True)
    parser.add_argument("--data", required=True)
    args = parser.parse_args()

    port = free_port()
    reports = tempfile.mkdtemp(prefix="t8gui-test-reports-")
    server = subprocess.Popen(
        [args.server, "--port", str(port), "--strict-port", "--token", TOKEN, "--worker", args.worker,
         "--report-dir", reports],
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    client = Client(f"http://127.0.0.1:{port}")
    rank_pids = []
    try:
        wait_for(lambda: client.request("GET", "/api/status", auth=False)[0] == 401, 30, "server up")
        check(client.request("GET", "/api/status", auth=False)[0] == 401, "API requires the token")
        status, _ = client.request("POST", "/api/command", {"cmd": "hello"},
                                   extra_headers={"X-T8GUI": ""})
        check(status == 403, "mutating requests need the X-T8GUI header")
        check(client.request("GET", "/api/status", extra_headers={"Host": "evil.example"})[0] == 403,
              "foreign Host headers are rejected")

        # A second server on the taken port: --strict-port fails, otherwise the next free port is used.
        second = [args.server, "--port", str(port), "--token", TOKEN, "--worker", args.worker]
        strict = subprocess.run(second + ["--strict-port"], capture_output=True, text=True, timeout=30)
        check(strict.returncode != 0 and "cannot listen" in strict.stderr, "--strict-port fails on a taken port")
        single = subprocess.run(second + ["--mpi-launcher", "none", "--np", "2"], capture_output=True, text=True,
                                timeout=30)
        check(single.returncode != 0 and "runs on one process" in single.stderr,
              "without an MPI launcher, --np 2 is refused")
        fallback = subprocess.Popen(second, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        try:
            banner = next((line for line in fallback.stdout if "Open in your browser" in line), "")
            check(banner and f":{port}/" not in banner, "the next free port is used if the port is taken")
        finally:
            fallback.terminate()
            fallback.wait(timeout=30)

        _, reply = client.json("POST", "/api/session/start", {"np": 2})
        check(reply["ok"] and reply["result"]["session"]["state"] == "running", "worker starts on 2 processes")
        check(bool(reply["result"]["session"]["t8code_version"]), "worker reports its t8code version")
        _, reply = client.json("POST", "/api/session/start", {"np": 0})
        check(not reply["ok"] and "at least 1" in reply["error"], "0 processes are refused")

        _, sources = client.json("GET", "/api/sources")
        check(len(sources["result"]["examples"]) == 33, "example catalog is available")
        check([o["name"] for o in sources["result"]["cmesh_options"]] == ["negative_volume_check"],
              "cmesh options are available")

        cmesh = client.command("cmesh.example", example="hypercube", params={"eclass": "quad"},
                               options={"negative_volume_check": False})
        forest = client.command("forest.uniform", cmesh=cmesh["id"], level=3)
        check(forest["info"]["num_elements"] == 64 and forest["info"]["elements_per_rank"] == [32, 32],
              "uniform level 3 quad forest on two ranks")
        status, data = client.request("GET", f"/api/objects/{forest['id']}/mesh")
        magic, version, header = decode_payload(data)
        check(status == 200 and magic == b"T8GM" and header["num_cells"] == 64 and header["num_points"] == 81,
              "binary mesh payload")
        adapted = client.command("forest.adapt", forest=forest["id"],
                                 criterion={"type": "selection", "action": "refine", "elements": [0, 63]})
        check(adapted["info"]["num_elements"] == 70, "refine two selected elements")
        element = client.command("object.element", id=adapted["id"], element=0)
        check(element["level"] == 4 and element["shape"] == "quad", "element details")
        # Corners in t8code's order (z-order for a quad, VTK's would put the third corner diagonally opposite), the
        # corners of each face, and the local coordinate system (origin and the ends of the x and y axes).
        c = element["corners"]
        check(c[1][0] > c[0][0] and c[1][1] == c[0][1] and c[2][0] == c[0][0] and c[2][1] > c[0][1],
              "element corners are in t8code order")
        check(element["face_corners"] == [[0, 2], [1, 3], [0, 1], [2, 3]], "element face corners")
        check(element["frame"] == [c[0], c[1], c[2]], "element local coordinate system")

        msh = client.command("cmesh.msh", path=os.path.join(os.path.abspath(args.data),
                                                            "circlesquare_hybrid_hole.msh"))
        check(msh["info"]["num_trees"] == 196, "Gmsh file is read")
        # The cells of a cmesh are drawn on the ranks that own its trees, as its info counts them. A replicated cmesh
        # (every rank holds every tree) has no ranks at all.
        cells_per_rank = {}
        for c in (cmesh, msh):
            _, data = client.request("GET", f"/api/objects/{c['id']}/mesh")
            cells_per_rank[c["id"]] = decode_payload(data)[2]["cells_per_rank"]
        check(not cmesh["info"]["partitioned"] and cmesh["info"]["trees_per_rank"] == cells_per_rank[cmesh["id"]] == []
              and msh["info"]["partitioned"] and sum(msh["info"]["trees_per_rank"]) == 196
              and msh["info"]["trees_per_rank"] == cells_per_rank[msh["id"]],
              "the ranks of a cmesh's cells are those of its trees, and a replicated cmesh has none")
        # t8gui hands every .msh file to t8code, which reports what it cannot read.
        old_format = tempfile.mkdtemp(prefix="t8gui-test-msh-")
        with open(os.path.join(old_format, "quad.msh"), "w") as f:
            f.write("$MeshFormat\n2.2 0 8\n$EndMeshFormat\n$Nodes\n4\n1 0 0 0\n2 1 0 0\n3 1 1 0\n4 0 1 0\n"
                    "$EndNodes\n$Elements\n1\n1 3 2 0 1 1 2 3 4\n$EndElements\n")
        _, reply = client.json("POST", "/api/command",
                               {"cmd": "cmesh.msh", "args": {"path": os.path.join(old_format, "quad.msh"), "dim": 2}})
        check(not reply["ok"] and "t8code could not read" in reply["error"]
              and client.json("GET", "/api/status")[1]["result"]["session"]["state"] == "running",
              "t8code reports a Gmsh 2.2 file itself")
        shutil.rmtree(old_format)
        _, reply = client.json("POST", "/api/command", {"cmd": "cmesh.msh", "args": {"path": "data/x.msh"}})
        check(not reply["ok"] and "not an absolute path" in reply["error"], "relative paths are refused")

        _, reply = client.json("GET", "/api/status")
        kinds = [location["kind"] for location in reply["result"]["server"]["locations"]]
        check(kinds[0] == "start" and "root" in kinds and kinds[-1] == "uploads", "file browser locations")
        data_dir = os.path.abspath(args.data)
        _, reply = client.json("GET", "/api/fs/list?path=" + urllib.parse.quote(data_dir))
        names = [entry["name"] for entry in reply["result"]["entries"]] if reply["ok"] else []
        check("circlesquare_hybrid_hole.msh" in names and reply["result"]["parent"] == os.path.dirname(data_dir),
              "a directory is listed with its parent")
        _, reply = client.json("GET", "/api/fs/list?path=/")
        check(reply["ok"] and reply["result"]["parent"] is None, "/ has no parent")

        # Element data lives on the forest, comes with its mesh and is written to VTK files.
        kinds = ["constant", "linear", "gaussian", "sine", "constant_vector", "vortex", "source", "gaussian_gradient", "python"]
        check([kind["id"] for kind in sources["result"]["element_data"]] == kinds
              and bool(sources["result"]["capabilities"]["python"].get("version")),
              "element data kinds and Python are available")
        with_data = client.command("forest.add_data", forest=forest["id"], name="Gaussian", kind="gaussian", params={})
        entry, gaussian = data_array(client, forest["id"], "Gaussian")
        check(entry is not None and entry["dtype"] == "f64" and entry["count"] == 64 and entry["components"] == 1
              and with_data["info"]["data_revision"] == 1, "the mesh payload holds the element data")
        exported = tempfile.mkdtemp(prefix="t8gui-test-vtk-")
        client.command("object.export_vtk", id=forest["id"], directory=exported, name="gaussian")
        written = b"".join(open(os.path.join(exported, name), "rb").read() for name in os.listdir(exported)
                           if name.endswith((".pvtu", ".vtu")))
        check(b"Gaussian" in written, "the VTK files hold the element data")
        shutil.rmtree(exported)

        # The view of one process: its elements, then its ghosts with the data t8code exchanged to them.
        status, data = client.request("GET", f"/api/objects/{forest['id']}/mesh?rank=1")
        _, _, header = decode_payload(data)
        start = 16 + struct.unpack("<I", data[8:12])[0]
        view = {}
        for d in header["arrays"]:
            code = {"u8": "B", "u16": "H", "u32": "I", "f32": "f", "f64": "d"}[d["dtype"]]
            view[d["name"]] = struct.unpack_from(f"<{d['count'] * d['components']}{code}", data, start + d["offset"])
        full = struct.unpack(f"<{len(gaussian) // 8}d", gaussian)
        ids = [int(i) for i in view["element_id"]]
        check(status == 200 and header["rank"] == 1 and header["num_local"] == 32 and ids[:32] == list(range(32, 64))
              and sum(view["ghost"]) == header["num_cells"] - 32 > 0
              and all(view["mpi_rank"][c] == (0 if view["ghost"][c] else 1) for c in range(header["num_cells"]))
              and all(view["data:Gaussian"][c] == full[ids[c]] for c in range(header["num_cells"])),
              "the view of a process holds its elements and its ghosts with their data")
        check(client.request("GET", f"/api/objects/{forest['id']}/mesh?rank=2")[0] == 404
              and client.request("GET", f"/api/objects/{cmesh['id']}/mesh?rank=0")[0] == 404,
              "only processes that exist and only forests have a view")

        # The gradient criterion needs the neighbors' values from other processes; replay below compares the result.
        by_gradient = client.command("forest.adapt", forest=forest["id"], criterion={
            "type": "gradient", "field": "Gaussian", "threshold_coarsen": 0.15, "threshold_refine": 0.3})
        check(by_gradient["info"]["num_elements"] == 100, "adapt by the gradient of element data")

        _, before = client.json("GET", "/api/objects")
        counts = [o["info"]["num_elements"] for o in before["result"]]

        _, reply = client.json("POST", "/api/session/start", {"np": 3, "replay": True})
        check(reply["ok"] and reply["result"]["session"]["np"] == 3, "restart on 3 processes")
        after = [o["info"]["num_elements"] for o in reply["result"]["objects"]]
        check(after == counts, "replay reproduces the pipeline on another number of processes")
        replayed = next(o for o in reply["result"]["objects"] if o["id"] == cmesh["id"])
        check(replayed["source"]["args"]["options"] == {"negative_volume_check": False},
              "replay keeps the cmesh options")
        check(data_array(client, forest["id"], "Gaussian")[1] == gaussian,
              "replay on another number of processes gives the same element data")
        client.command("forest.remove_data", forest=forest["id"], name="Gaussian")
        check(data_array(client, forest["id"], "Gaussian")[0] is None, "element data can be removed")

        # A rank crashes while the worker is idle: the job dies, the server notices, writes a crash report (libsc
        # prints a backtrace for SIGSEGV) and can restart and replay.
        pipeline = ["cmesh.example", "forest.uniform", "forest.adapt", "cmesh.msh", "forest.add_data", "forest.adapt",
                    "forest.remove_data"]
        pids = reply["result"]["session"]["pids"]
        os.kill(pids[-1], signal.SIGSEGV)
        wait_for(lambda: client.json("GET", "/api/status")[1]["result"]["session"]["state"] == "crashed", 30,
                 "crash detected")
        session = client.json("GET", "/api/status")[1]["result"]["session"]
        print("ok: crash detected:", session["message"])
        report, replay = read_report(session["crash_report"])
        check("None: the worker died while it was idle." in report and '"Unit hypercube"' in report
              and "circlesquare_hybrid_hole.msh" in report and [step["cmd"] for step in replay] == pipeline,
              "the crash report has the pipeline, and replay.json its steps")
        check("Caught signal SEGV" in report and (shutil.which("addr2line") is None or "sc_signal_handler" in report),
              "the crash report has the log with the backtrace")
        words = set(report.replace("[", " ").replace(":", " ").split())
        check(os.path.expanduser("~") not in report and socket.gethostname() not in words
              and "circlesquare_hybrid_hole.msh" in [step["args"].get("path") for step in replay],
              "the crash report names neither the user nor the machine, nor the directories of input files")
        check("Caught signal SEGV" in session.get("crash_output", "") and "] Stack " in session["crash_output"],
              "the session has what the worker printed before the crash")
        name = os.path.basename(session["crash_report"])
        status, data = client.request("GET", "/api/reports/" + name)
        check(session.get("crash_archive") == session["crash_report"] + ".tar.gz" and status == 200
              and archive_files(data).get(name + "/report.md", b"").decode() == report
              and name + "/replay.json" in archive_files(data),
              "the crash report is packed into one file, which can be downloaded")
        _, reply = client.json("POST", "/api/session/start", {"np": 2, "replay": True})
        check(reply["ok"] and [o["info"]["num_elements"] for o in reply["result"]["objects"]] == counts,
              "restart after a crash replays the pipeline")
        rank_pids = reply["result"]["session"]["pids"]

        _, state = client.json("GET", "/api/state")
        check([e["cmd"] for e in state["result"]["journal"]] == pipeline, "journal holds the pipeline steps")

        # A report about a problem that did not crash the worker: what a crash report has except the command, and
        # what the user describes, with a screenshot.
        png = b"\x89PNG\r\n\x1a\n" + bytes(16)
        _, reply = client.multipart("/api/report", {"description": "The refined elements look wrong."},
                                    {"screenshot": ("screenshot.png", png)})
        directory = reply["result"]["path"] if reply["ok"] else ""
        check(os.path.basename(directory).startswith("t8gui-report-"), "a report is written on request")
        report, replay = read_report(directory)
        with open(os.path.join(directory, "screenshot.png"), "rb") as f:
            screenshot = f.read()
        check(report.startswith("# t8gui report\n") and "The refined elements look wrong." in report
              and "## Command" not in report and "## Backtrace" not in report
              and [step["cmd"] for step in replay] == pipeline and screenshot == png,
              "the report has the description, the screenshot and the pipeline, but no command")
        name = os.path.basename(directory)
        status, data = client.request("GET", "/api/reports/" + name)
        files = archive_files(data) if status == 200 else {}
        check(reply["result"]["archive"] == directory + ".tar.gz" and files.get(name + "/report.md", b"").decode() == report
              and files.get(name + "/screenshot.png") == png, "the report is packed into one file, which can be downloaded")
        _, reply = client.multipart("/api/report", {}, {"screenshot": ("screenshot.png", b"not an image")})
        check(not reply["ok"] and "PNG" in reply["error"], "a screenshot must be a PNG image")
        status, _ = client.request("GET", "/api/reports/t8gui-report-missing")
        check(status == 404, "an unknown report is not found")

        # A rank dies while a command runs; it is stopped first, so that the command cannot finish. The crash report
        # names the command, and replay.json ends with it.
        os.kill(rank_pids[1], signal.SIGSTOP)
        replies = []
        sender = threading.Thread(target=lambda: replies.append(client.json(
            "POST", "/api/command", {"cmd": "forest.uniform", "args": {"cmesh": cmesh["id"], "level": 5}})[1]))
        sender.start()
        wait_for(lambda: client.json("GET", "/api/status")[1]["result"]["session"]["busy"], 30, "command running")
        os.kill(rank_pids[1], signal.SIGKILL)
        sender.join(60)
        session = client.json("GET", "/api/status")[1]["result"]["session"]
        check(replies and not replies[0]["ok"] and "while running 'forest.uniform'" in replies[0]["error"]
              and session["state"] == "crashed", "a crash during a command fails the command")
        report, replay = read_report(session["crash_report"])
        check([step["cmd"] for step in replay[:-1]] == pipeline
              and replay[-1] == {"id": len(pipeline) + 1, "cmd": "forest.uniform",
                                 "args": {"cmesh": cmesh["id"], "level": 5}}
              and json.dumps({"args": replay[-1]["args"], "cmd": "forest.uniform"}, separators=(",", ":"),
                             sort_keys=True) in report,
              "the crash report names the command, and replay.json ends with it")
        check("## Backtrace" not in report, "the report has no backtrace of the previous worker")
        _, reply = client.json("POST", "/api/session/start", {"np": 2, "replay": True})
        check(reply["ok"] and not {"crash_report", "crash_output"} & reply["result"]["session"].keys(),
              "a new worker has no crash report")
        rank_pids = reply["result"]["session"]["pids"]

        # Subelement scheme: adapting keeps a quad mesh conforming, also when it has subelements already. t8code can
        # not resolve hanging nodes of hexahedra; that must be refused instead of aborting the worker.
        sub = client.command("forest.uniform", cmesh=cmesh["id"], level=2, scheme="subelement")
        sphere = {"type": "sphere", "center": [0.5, 0.5, 0], "radius": 0.3, "region": "surface"}
        resolved = client.command("forest.adapt", forest=sub["id"], criterion=sphere, recursive=True, max_level=4)
        check(resolved["info"]["subelements"] and hanging_edges(client, resolved["id"]) == 0,
              "adapting in the subelement scheme resolves the hanging nodes")
        again = client.command("forest.adapt", forest=resolved["id"],
                               criterion={"type": "selection", "action": "refine", "elements": [0, 5]})
        check(again["info"]["subelements"] and hanging_edges(client, again["id"]) == 0,
              "adapting a forest with subelements keeps it conforming")
        plain = client.command("forest.adapt", forest=sub["id"], criterion=sphere, recursive=True, max_level=4,
                               resolve_hanging_nodes=False)
        check(hanging_edges(client, plain["id"]) > 0, "without resolving, the hanging nodes remain")
        hexes = client.command("cmesh.example", example="hypercube", params={"eclass": "hex"})
        hex_forest = client.command("forest.uniform", cmesh=hexes["id"], level=1, scheme="subelement")
        _, reply = client.json("POST", "/api/command",
                               {"cmd": "forest.remove_hanging_nodes", "args": {"forest": hex_forest["id"]}})
        check(not reply["ok"] and "quadrilaterals and triangles" in reply["error"]
              and client.json("GET", "/api/status")[1]["result"]["session"]["state"] == "running",
              "hanging nodes of hexahedra are refused without crashing the worker")

        # Curved elements: the middle of each edge, mapped through the geometry, follows the corners of a cell.
        disk = client.command("cmesh.example", example="disk", params={})
        disk_forest = client.command("forest.uniform", cmesh=disk["id"], level=1)
        _, straight = client.request("GET", f"/api/objects/{disk_forest['id']}/mesh")
        status, data = client.request("GET", f"/api/objects/{disk_forest['id']}/mesh?curved=1")
        _, _, header = decode_payload(data)
        connectivity = next(d for d in header["arrays"] if d["name"] == "connectivity")
        check(status == 200 and header["curved"] and connectivity["count"] == 8 * header["num_cells"]
              and header["num_points"] > decode_payload(straight)[2]["num_points"]
              and disk_forest["info"]["curved_geometry"] and not forest["info"]["curved_geometry"],
              "curved elements come with the middles of their edges")
        check(not json.loads(client.request("GET", f"/api/objects/{disk_forest['id']}/mesh?curved=2")[1])["ok"],
              "curved must be 0 or 1")
        client.command("object.delete", id=disk["id"])

        # Optional t8code features: VTK files and CAD geometry are read when t8code has them, refused otherwise.
        capabilities = client.json("GET", "/api/status")[1]["result"]["session"]["capabilities"]
        _, reply = client.json("POST", "/api/command",
                               {"cmd": "cmesh.vtk", "args": {"path": os.path.join(data_dir, "test_vtk_tri.vtu")}})
        if capabilities["vtk"]:
            check(reply["ok"] and reply["result"]["info"]["num_trees"] == 200, "VTK file is read")
        else:
            check(not reply["ok"] and "VTK" in reply["error"], "VTK files are refused without VTK")
        _, reply = client.json("POST", "/api/command", {"cmd": "cmesh.msh", "args": {
            "path": os.path.join(data_dir, "cad_component_quad.msh"), "dim": 2, "use_cad": True}})
        if capabilities["occ"]:
            check(reply["ok"] and reply["result"]["info"]["num_trees"] == 24, "Gmsh file with CAD geometry is read")
        else:
            check(not reply["ok"] and "OpenCASCADE" in reply["error"], "CAD geometry is refused without OpenCASCADE")

        # OpenFOAM cases are opened through their .foam file; the sniff reports the polyMesh files next to it.
        foam = os.path.join(data_dir, "openfoam_cube", "case.foam")
        _, reply = client.json("GET", "/api/fs/sniff?path=" + urllib.parse.quote(foam))
        sniff = reply["result"]
        check(sniff["format"] == "openfoam" and sniff["openfoam"]["complete"] and sniff["openfoam"]["num_cells"] == 8
              and not sniff["openfoam"]["binary"], "the sniff recognizes a complete OpenFOAM case")
        incomplete = os.path.join(data_dir, "openfoam_incomplete", "case.foam")
        _, reply = client.json("GET", "/api/fs/sniff?path=" + urllib.parse.quote(incomplete))
        sniff = reply["result"]
        check(not sniff["openfoam"]["complete"]
              and sniff["openfoam"]["missing"] == ["points", "faces", "owner", "neighbour", "boundary"],
              "the sniff reports the missing polyMesh files")
        _, reply = client.json("POST", "/api/command", {"cmd": "cmesh.openfoam", "args": {"path": incomplete}})
        check(not reply["ok"] and "could not read" in reply["error"]
              and client.json("GET", "/api/status")[1]["result"]["session"]["state"] == "running",
              "t8code's reader reports an incomplete OpenFOAM case without crashing the worker")

        # t8code repartitions a cmesh evenly, or by the first tree of each process. Those ranges are given per process,
        # so a replay on another number of processes stops at them and says why.
        even = client.command("cmesh.partition", cmesh=msh["id"], mode="uniform", level=1)
        ranges = client.command("cmesh.partition", cmesh=msh["id"], mode="ranges", first_trees=[0, 150])
        check(even["parent"] == msh["id"] and even["info"]["partitioned"] and even["info"]["trees_per_rank"] == [98, 98]
              and ranges["parent"] == msh["id"] and ranges["info"]["trees_per_rank"] == [150, 46],
              "a cmesh is repartitioned evenly or by the first tree of each process")
        _, reply = client.json("POST", "/api/session/start", {"np": 3, "replay": True})
        _, status = client.json("GET", "/api/status")
        replayed = {o["id"]: o for o in client.json("GET", "/api/objects")[1]["result"]}
        check(not reply["ok"] and "(cmesh.partition) failed" in reply["error"]
              and "partition the cmesh again for this number of processes" in reply["error"]
              and status["result"]["session"]["state"] == "running"
              and replayed[even["id"]]["info"]["trees_per_rank"] == [66, 65, 65] and ranges["id"] not in replayed,
              "ranges for two processes are refused on three, after the steps before them are replayed")
        rank_pids = status["result"]["session"]["pids"]
    finally:
        server.send_signal(signal.SIGTERM)
        try:
            output, _ = server.communicate(timeout=30)
        except subprocess.TimeoutExpired:
            server.kill()
            output, _ = server.communicate()
            print(output)
            raise AssertionError("server did not shut down")
    shutil.rmtree(reports, ignore_errors=True)
    check(server.returncode == 0, "server shuts down cleanly")
    alive = [pid for pid in rank_pids if os.path.exists(f"/proc/{pid}")]
    check(not alive, "no worker processes are left behind")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except AssertionError as error:
        print("FAIL:", error)
        sys.exit(1)
