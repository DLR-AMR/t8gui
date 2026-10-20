#!/usr/bin/env python3
# This file is part of t8gui, a web-based GUI for t8code. GPL-2.0-or-later.
"""Run a worker command script under MPI and compare the replies with expected values.

Usage: run_script_test.py --worker <t8gui-worker> --script <commands.json> --expected <expected.json>
                          --data <dir> [--np N] [--mpiexec <cmd>] [--mpiexec-flags "<flags>"]
"""

import argparse
import json
import os
import shlex
import subprocess
import sys
import tempfile


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--worker", required=True)
    parser.add_argument("--script", required=True)
    parser.add_argument("--expected", required=True)
    parser.add_argument("--data", required=True)
    parser.add_argument("--np", type=int, default=1)
    parser.add_argument("--mpiexec", default="mpirun")
    parser.add_argument("--mpiexec-flags", default="")
    args = parser.parse_args()

    with open(args.script) as f:
        script = f.read().replace("@DATA@", os.path.abspath(args.data))
    with open(args.expected) as f:
        expected = json.load(f)

    with tempfile.NamedTemporaryFile("w", suffix=".json", delete=False) as f:
        f.write(script)
        script_path = f.name
    try:
        command = [args.mpiexec, "-n", str(args.np)] + shlex.split(args.mpiexec_flags)
        command += [args.worker, "--script", script_path]
        run = subprocess.run(command, capture_output=True, text=True, timeout=600)
    finally:
        os.unlink(script_path)
    if run.returncode != 0:
        print(run.stdout[-4000:], run.stderr[-4000:])
        print(f"worker exited with {run.returncode}")
        return 1

    replies = {}
    for line in run.stdout.splitlines():
        if line.startswith("T8GUI_REPLY "):
            reply = json.loads(line[len("T8GUI_REPLY "):])
            if reply.get("id") is not None:
                replies[str(reply["id"])] = reply

    failures = []

    def check(rid, what, actual, wanted):
        if actual != wanted:
            failures.append(f"request {rid}: {what} is {actual!r}, expected {wanted!r}")

    for rid, want in expected.items():
        reply = replies.get(rid)
        if reply is None:
            failures.append(f"request {rid}: no reply")
            continue
        if "error" in want:
            if reply["ok"] or want["error"] not in reply.get("error", ""):
                failures.append(f"request {rid}: expected error containing {want['error']!r}, got {reply}")
            continue
        if not reply["ok"]:
            failures.append(f"request {rid}: failed with {reply.get('error')!r}")
            continue
        result = reply.get("result")
        info = result.get("info", {}) if isinstance(result, dict) else {}
        for key in ("num_elements", "levels", "conforming", "subelements"):
            if key in want:
                check(rid, key, info.get(key), want[key])
        for key in ("num_cells", "num_points"):
            if key in want:
                payload = reply.get("payload", {})
                check(rid, key, payload.get(key), want[key])
                if key == "num_cells":
                    check(rid, "sum(cells_per_rank)", sum(payload.get("cells_per_rank", [])), want[key])
                    check(rid, "len(cells_per_rank)", len(payload.get("cells_per_rank", [])), args.np)
        if "element" in want:
            check(rid, "element id", result.get("id"), want["element"])
            check(rid, "level", result.get("level"), want["level"])
            if "volume" in want:
                if abs(result.get("volume", 0) - want["volume"]) > 1e-12:
                    failures.append(f"request {rid}: volume {result.get('volume')} != {want['volume']}")
            if "neighbor_counts" in want:
                counts = [len(face["neighbors"]) for face in (result.get("faces") or [])]
                check(rid, "neighbor counts", counts, want["neighbor_counts"])
        if "hello" in want:
            # Any t8code release or commit can be built (cmake/t8code-version.txt), so only check that it is reported.
            if not result.get("t8code_version"):
                failures.append(f"request {rid}: no t8code_version")
            check(rid, "examples", len(result.get("examples", [])), want["hello"]["num_examples"])
            check(rid, "cmesh options", len(result.get("cmesh_options", [])), want["hello"]["num_cmesh_options"])
            check(rid, "mpi_size", result.get("mpi_size"), args.np)
        if "options" in want:
            check(rid, "options", result.get("source", {}).get("args", {}).get("options"), want["options"])
        if "deleted" in want:
            check(rid, "deleted", result.get("deleted"), want["deleted"])
        if "num_objects" in want:
            check(rid, "objects", len(result), want["num_objects"])

    for failure in failures:
        print("FAIL:", failure)
    print(f"{len(expected) - len(failures)} of {len(expected)} checks passed on {args.np} process(es)")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
