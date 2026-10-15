# t8gui

A self-hosted, browser-based GUI for [t8code](https://github.com/DLR-AMR/t8code). You can:

- load meshes
- inspect cmeshes and forests in a ParaView-like pipeline
- create, adapt, partition and balance forests
- color and select elements in a 3D view

`t8gui` is an application you run yourself, not a website. A small C++ server serves the interface on `localhost`. It starts t8code with the number of MPI processes you choose in the browser.

```
browser (Svelte + three.js) ──HTTP/SSE──▶ t8gui (C++ server) ──Unix socket──▶ mpirun -n N t8gui-worker (t8code)
```

## Features

- **Sources:**
  - Gmsh files. t8code itself reads ASCII MSH 4.1; older, binary and higher-order files are converted with gmsh automatically.
  - Geometry files (`.geo`, `.step`, `.brep`, …), meshed with gmsh.
  - All 33 t8code example cmeshes, with parameter forms.
  - The p4est/p8est built-in connectivities.
  - VTK files, if t8code was built with VTK.
- **Forests:**
  - Uniform refinement with the default, standalone or subelement scheme.
  - Adaptation by sphere, plane, level, random or the selected elements (refine, coarsen or delete).
  - Partition and 2:1 balance.
  - Hanging-node removal with subelements.
- **Pipeline browser:**
  - Every object is shown in a tree with eye toggles, renaming, deletion and VTK export.
  - Creating an object hides its input, as in ParaView.
- **View:**
  - **Representations:** surface with edges, surface, wireframe and points.
  - **Rendering options:** opacity, shrink, clipping of whole elements, and thresholds on any field.
  - **Camera and export:** ±X/±Y/±Z/isometric views, perspective or orthographic projection, PNG screenshots.
- **Coloring:**
  - **Fields:** refinement level, tree, MPI rank, element shape, element id (the space-filling-curve order) or volume.
  - **Neighbor-distinct coloring:** touching trees, ranks or elements never share a color.
  - **Palettes:** categorical colors come from a palette checked for color-vision deficiencies, and the sequential maps are perceptually uniform.
  - **Legend:** shown in the viewport for the active object.
- **Mouse:**
  - A rotate / pan / zoom / select toggle (keys R/P/Z/S) changes what the left button does. The middle button always pans, and the right button and wheel always zoom.
  - Double-click rotates about an element.
- **Selection:**
  - Click, add or toggle single elements, or drag a box.
  - Per-element details: corners, volume, linear id and face neighbors (including ghosts).
  - Actions on the selection: refine, coarsen, delete, hide and isolate.
- **MPI:**
  - Pick the number of processes at start; you can restart with a different number at any time.
  - The pipeline is replayed exactly, because element ids follow the space-filling curve and don't depend on the partition.
  - A crashed worker (e.g. a t8code abort) does not take the GUI down.
- **Interface:**
  - Light and dark themes, following the system or set explicitly.
  - A console with the t8code output of all ranks.

## Building

**Requirements:**
- CMake ≥ 3.19
- a C++20 compiler
- MPI
- Node.js ≥ 22.12 for the web interface
- Network access during the first configure, to download t8code v4.0.0-26.10, libsc, p4est, cpp-httplib and nlohmann/json
- Optional: gmsh, for converting and meshing files

```sh
cmake -S . -B build -G Ninja
cmake --build build
ctest --test-dir build              # protocol, worker on 1/2/4 ranks, server API, browser end to end
```

**CMake options:**

| Option | Default | Meaning |
|---|---|---|
| `T8GUI_T8CODE_PROVIDER` | `FETCH` | `FETCH` builds the pinned t8code release; `SYSTEM` uses an installed t8code (`find_package(T8CODE)`) |
| `T8GUI_T8CODE_GIT_TAG` | `v4.0.0-26.10` | t8code release for `FETCH` |
| `FETCHCONTENT_SOURCE_DIR_T8CODE` | — | build against a local t8code checkout instead of downloading it |
| `T8GUI_T8CODE_ENABLE_VTK`, `T8GUI_T8CODE_ENABLE_OCC` | `OFF` | build t8code with VTK (VTK reader) or OpenCASCADE (CAD geometry) |
| `T8GUI_BUILD_FRONTEND` | `ON` | build the web interface with npm (skipped if npm is missing) |

## Running

```sh
./build/src/server/t8gui --data-dir ~/meshes
```

**What happens on start:**
- The server prints a link like `http://127.0.0.1:8080/?token=…`. Open it.
- The browser asks how many MPI processes t8code should use.
- The file browser only sees the `--data-dir` directories (default: the current directory) and uploaded files.

**On a remote machine:** run `t8gui` on the cluster or workstation, then forward the port, for example `ssh -L 8080:localhost:8080 host`, and open the printed link locally.

**Useful options** (all in `t8gui --help`):
- `--np N` starts t8code right away.
- `--max-np N` limits the number of processes.
- `--mpi-launcher "srun -n {np}"` uses another launcher.
- `--max-elements N` caps uniform refinements.
- `--host 0.0.0.0` listens on all interfaces. The token is always required.

**Security:**
- Every API request needs the token. It is stored in a cookie when you open the link.
- Requests with foreign `Host` or `Origin` headers are rejected.
- `.geo` files are gmsh scripts and are only run after you confirm that you trust them.

## Docker

```sh
docker build -f docker/Dockerfile -t t8gui .
docker run --rm -p 8080:8080 --shm-size=1g -v "$PWD/meshes:/data" t8gui --max-np 8
```

**Using the image:**
- Open the printed link. If you publish a host port other than 8080, adjust the port in it.
- Meshes in the mounted `/data` directory appear in the file browser.
- Arguments after the image name are passed on to `t8gui`.

## Development

```sh
./build/src/server/t8gui --token dev --port 8080      # terminal 1
cd frontend && T8GUI_TOKEN=dev npm run dev            # terminal 2, then open http://localhost:5173
npm run check && npm test                             # type check and unit tests
npx playwright install chromium && npm run e2e        # browser test against the real server (also run by ctest)
```

C++ code follows t8code's style; format it with t8code's `.clang-format` (clang-format 17).

## License

GPL-2.0-or-later, like t8code. See [LICENSE](LICENSE).
