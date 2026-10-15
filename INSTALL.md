# Installing t8gui

One CMake build produces the three parts of t8gui:

| Part | Installed as | Purpose |
|---|---|---|
| Server | `bin/t8gui` | Serves the web interface and the API, and starts the worker |
| Worker | `bin/t8gui-worker` | The t8code program, started by the server through `mpirun` |
| Web interface | `share/t8gui/www/` | Static files, built with npm |

The build downloads and compiles t8code v4.0.0-26.10 together with libsc and p4est and links them into the worker statically. You don't need a t8code installation.

## Requirements

t8gui runs on **Linux with glibc 2.34 or newer**, for example Ubuntu 22.04, Debian 12, RHEL 9 or later. On Windows, use WSL2. On macOS, use the [Docker image](#docker).

| Tool | Version | Needed for |
|---|---|---|
| CMake | ≥ 3.19 | |
| C and C++ compiler | C++20 | |
| MPI with development files | e.g. Open MPI or MPICH | building and running the worker |
| Git | | downloading t8code, libsc and p4est |
| Node.js with npm | ≥ 22.12 (LTS 22 or 24) | building the web interface |
| Python 3 | | the tests; configure with `-DT8GUI_BUILD_TESTS=OFF` to skip them |
| zlib development files | optional | without them, libsc downloads and builds zlib-ng |
| Ninja | optional | faster builds; Make works too (leave out `-G Ninja`) |
| gmsh | optional | converting older, binary and higher-order `.msh` files and meshing geometry files, at run time |

Tested with Ubuntu 24.04 (also under WSL2), GCC 13.3, Open MPI 4.1.6, CMake 3.28, Node.js 24 and gmsh 4.12. The browser needs WebGL 2, which all current versions of Chrome, Edge, Firefox and Safari have.

**Debian and Ubuntu:**

```sh
sudo apt install build-essential cmake ninja-build git libopenmpi-dev openmpi-bin zlib1g-dev python3 gmsh
```

**Fedora:**

```sh
sudo dnf install gcc-c++ cmake ninja-build git openmpi-devel zlib-devel python3 gmsh
module load mpi/openmpi-x86_64     # in a new shell; puts mpicc and mpirun on the PATH
```

**Node.js:** distributions often ship an older version (Ubuntu 24.04 has 18). Install a current LTS release from [nodejs.org](https://nodejs.org), with [nvm](https://github.com/nvm-sh/nvm) (`nvm install 24`), or from conda-forge (`conda create -n node -c conda-forge nodejs=24`, then `conda activate node`). Node.js is only needed for building, not for running t8gui.

## Build and install

From the source directory:

```sh
cmake -S . -B build -G Ninja
cmake --build build
cmake --install build --prefix ~/.local
```

- The first configure downloads t8code, libsc, p4est, cpp-httplib and nlohmann/json. The first build runs `npm ci`, which downloads the packages of the web interface. On a 16-core machine, configuring takes about 30 s and building about 70 s.
- The default build type is `Release`.
- `--prefix ~/.local` needs no root rights. For a system-wide installation, use for example `sudo cmake --install build --prefix /opt/t8gui`.

This installs:

```
<prefix>/bin/t8gui
<prefix>/bin/t8gui-worker
<prefix>/share/t8gui/www/
```

The server finds the worker and the web interface relative to its own location, so you can move the installed directory. At run time, the worker needs the MPI library and `mpirun` it was built with.

Start t8gui and open the link it prints:

```sh
~/.local/bin/t8gui --data-dir ~/meshes
```

The browser then asks how many MPI processes t8code should use. The [README](README.md#running) describes the options. You can also run t8gui from the build tree without installing it: `./build/src/server/t8gui`.

On WSL2, open the link in a browser on Windows. WSL forwards `localhost` to Linux.

### Checking the build

`ctest --test-dir build` runs the tests:
- the protocol
- the worker on 1, 2 and 4 MPI processes
- the server API
- the whole application in a headless browser

The browser test is skipped unless Playwright's Chromium is installed:

```sh
cd frontend && npx playwright install chromium    # --with-deps also installs the system libraries it needs (sudo)
```

To check only MPI and t8code, run the worker's self-test:

```sh
mpirun -n 2 build/src/worker/t8gui-worker --selftest test/data/circlesquare_hybrid_hole.msh 2 2
```

It reads the mesh, refines it uniformly to level 2 and prints `selftest: 196 trees, level 2, 3136 global elements on 2 ranks`.

## Docker

The image contains t8gui, Open MPI and gmsh, and runs t8gui as an unprivileged user.

```sh
docker build -f docker/Dockerfile -t t8gui .
docker run --rm -p 127.0.0.1:8080:8080 --shm-size=1g -v "$HOME/meshes:/data" t8gui
```

- **Link and port:** open the printed link. If you publish another host port, for example `-p 127.0.0.1:9000:8080`, change the port in the link.
- **Keeping it private:** `127.0.0.1:` keeps the port on your machine. Without it, Docker publishes the port on all network interfaces. The token is still required there, but it is sent unencrypted.
- **Your meshes:** the mounted directory appears in the file browser.
- **Shared memory:** `--shm-size=1g` gives Open MPI's shared-memory transport more room than Docker's default of 64 MB.
- **Server options:** arguments after the image name are passed to `t8gui`. Examples: `--max-np 8`, or `--token <secret>` for a link that stays the same across restarts.
- **Without gmsh:** `--build-arg WITH_GMSH=0` leaves gmsh out of the image.
- **Build time and size:** building takes a few minutes and needs network access. The image is about 750 MB.

## Build options

| Option | Default | Meaning |
|---|---|---|
| `CMAKE_BUILD_TYPE` | `Release` | |
| `CMAKE_INSTALL_PREFIX` | `/usr/local` | installation directory; `cmake --install --prefix` overrides it |
| `T8GUI_T8CODE_PROVIDER` | `FETCH` | `FETCH` builds the pinned t8code release; `SYSTEM` uses an installed t8code |
| `T8GUI_T8CODE_GIT_TAG` | `v4.0.0-26.10` | t8code release for `FETCH` |
| `FETCHCONTENT_SOURCE_DIR_T8CODE` | — | build this t8code checkout instead of downloading the release |
| `T8GUI_T8CODE_ENABLE_VTK` | `OFF` | build t8code with VTK, for the VTK reader |
| `T8GUI_T8CODE_ENABLE_OCC` | `OFF` | build t8code with OpenCASCADE, for CAD geometry |
| `T8GUI_BUILD_FRONTEND` | `ON` | build the web interface; skipped with a message if npm is missing |
| `T8GUI_NPM` | `npm` on the `PATH` | npm used for the web interface |
| `T8GUI_BUILD_TESTS` | `ON` | build the tests (needs Python 3) |

**Installed t8code.** To build against your own t8code installation, for example a development version:

```sh
cmake -S . -B build -G Ninja -DT8GUI_T8CODE_PROVIDER=SYSTEM -DT8CODE_DIR=<t8code-prefix>/cmake
```

- **Requirements:** that t8code must be built with MPI and have the API of v4.0.0-26.10.
- **libsc and p4est** are taken from the same directory.
- **Shared libraries:** if t8code is a shared library outside the default library path, add `-DCMAKE_INSTALL_RPATH_USE_LINK_PATH=ON` so the installed worker finds it.

**VTK and OpenCASCADE.** t8code looks for them with `find_package`. If they are installed in a non-default location, add `-DVTK_DIR=<dir>` or `-DOpenCASCADE_DIR=<dir>`, the directories that contain `vtk-config.cmake` and `OpenCASCADEConfig.cmake`.

**No network access.** Prepare on a machine that has network access, then build on the other one:
1. Configure there once and copy the downloaded sources in `build/_deps/<name>-src`.
2. Pass them with `-DFETCHCONTENT_SOURCE_DIR_<NAME>=<dir>` for `T8CODE`, `SC`, `P4EST`, `GOOGLETEST`, `NLOHMANN_JSON` and `HTTPLIB`.
3. Build the web interface on the first machine as well (`npm ci && npm run build` in `frontend/`).
4. Configure with `-DT8GUI_BUILD_FRONTEND=OFF`, and after installing, copy `frontend/dist/` to `<prefix>/share/t8gui/www/`.

## Remote machines and clusters

**SSH tunnel.** To use t8gui on a workstation or server from your own computer, forward the port:

```sh
ssh -L 8080:localhost:8080 <host>
t8gui --strict-port --data-dir ~/meshes        # on <host>
```

Then open the printed link on your computer. If port 8080 is taken, `--strict-port` makes t8gui stop with an error instead of moving to the next free port, which the tunnel would miss.

**Network access.** `--host 0.0.0.0` makes t8gui reachable from other machines. The token is still required, but t8gui speaks plain HTTP, so only do this on networks you trust. A server on `127.0.0.1` answers only to `localhost`, `127.0.0.1`, `[::1]` and the machine's host name. Add other names, for example for a reverse proxy, with `--allow-host <name>`.

**Clusters.** The worker connects to the server through a Unix socket, so MPI rank 0 must run on the node where `t8gui` runs.
- **Where to run it:** start t8gui inside a job, for example an interactive one.
- **Reaching it:** tunnel to that node, e.g. `ssh -L 8080:localhost:8080 -J <login-node> <compute-node>`, if your cluster allows SSH to the nodes of your jobs.
- **Launcher:** `--mpi-launcher` replaces the default `mpirun` command, with `{np}` standing for the number of processes, e.g. `--mpi-launcher "srun -n {np}"`.

## Updating and uninstalling

To update, pull and run the build and install commands again:

```sh
git pull
cmake --build build
cmake --install build --prefix ~/.local
```

When a new version of t8gui pins a different t8code release, use a new build directory, because an existing one keeps the old tag in its cache.

To uninstall, delete the installed files:

```sh
rm -r ~/.local/bin/t8gui ~/.local/bin/t8gui-worker ~/.local/share/t8gui
```

t8gui stores nothing else. Each run uses a temporary directory in `$TMPDIR` (default `/tmp`) that it deletes when it stops, and the browser keeps a few interface settings in its local storage.

## Troubleshooting

| Problem | Solution |
|---|---|
| Configure prints `npm not found, the web UI is not built`, and the browser shows "t8gui server is running" instead of the interface | Install Node.js ≥ 22.12 and configure again, or pass `-DT8GUI_NPM=<path to npm>`. |
| `npm ci` or `npm run build` fails | Check `node --version`: the build needs Node.js ≥ 22.12. |
| `Could NOT find Python3` | Install Python 3 or configure with `-DT8GUI_BUILD_TESTS=OFF`. |
| `Could NOT find MPI` | Install the MPI development files. On Fedora, run `module load mpi/openmpi-x86_64` first. |
| `'close_range' was not declared` | glibc is older than 2.34, see [Requirements](#requirements). |
| Starting a session fails, and the console shows `mpirun has detected an attempt to run as root` | Run t8gui as a normal user, or set `OMPI_ALLOW_RUN_AS_ROOT=1` and `OMPI_ALLOW_RUN_AS_ROOT_CONFIRM=1`. |
| `There are not enough slots available` | Add `--oversubscribe` to your `--mpi-launcher`. The default launcher for Open MPI already includes it. |
| `the worker did not connect within … s` | Run the self-test with the same launcher to see MPI's error. On clusters, rank 0 must run on the node of the server. |
| The printed link uses another port than 8080 | Port 8080 was taken, so t8gui used the next free one. Choose a port with `--port`, or add `--strict-port` to get an error instead. |
| The interface asks for a token | Open the full printed link once; it stores the token in a cookie. A restart creates a new token unless you pass `--token`. |
| The start output says `gmsh: not available` | Install gmsh or pass `--gmsh <path>`. Without gmsh, t8gui still reads ASCII MSH 4.1 files with first-order elements, and all built-in examples work. |
| The 3D view stays empty | The browser needs WebGL 2. Enable hardware acceleration in its settings and check <https://get.webgl.org/webgl2/>. |
