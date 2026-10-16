# Installing t8gui

One CMake build produces the three parts of t8gui:

| Part | Installed as | Purpose |
|---|---|---|
| Server | `bin/t8gui` | Serves the web interface and the API, and starts the worker |
| Worker | `bin/t8gui-worker` | The t8code program, started by the server through `mpiexec` |
| Web interface | `share/t8gui/www/` | Static files, built with npm |

The build downloads and compiles t8code v4.0.0-26.10 together with libsc and p4est and links them into the worker statically. You don't need a t8code installation.

## Requirements

t8gui runs on **Linux with glibc 2.34 or newer**, for example Ubuntu 22.04, Debian 12, RHEL 9 or later. On Windows, use WSL2.

| Tool | Version | Needed for |
|---|---|---|
| CMake | ≥ 3.19 | |
| C and C++ compiler | C++20 | |
| MPI with development files | MPICH recommended; Open MPI works too | building and running the worker |
| Git | | downloading t8code, libsc and p4est |
| Node.js with npm | ≥ 18 | building the web interface |
| Python 3 | | the tests; configure with `-DT8GUI_BUILD_TESTS=OFF` to skip them |
| zlib development files | optional | without them, libsc downloads and builds zlib-ng |
| Ninja | optional | faster builds; Make works too (leave out `-G Ninja`) |
| gmsh | optional | opening `.msh` files that t8code can't read, and geometry files (see below) |
| VTK | optional | reading `.vtu`, `.vtp`, `.pvtu` and `.pvtp` files (see [VTK and OpenCASCADE](#vtk-and-opencascade)) |
| OpenCASCADE | optional | curved geometry from CAD files (see [VTK and OpenCASCADE](#vtk-and-opencascade)) |

Tested with only the distributions' own packages, except Node.js on Ubuntu 22.04:

| System | Compiler | CMake | MPI | Node.js | gmsh |
|---|---|---|---|---|---|
| Ubuntu 24.04 (also WSL2), CI | GCC 13.3 | 3.28 | Open MPI 4.1 | 18 | 4.12 |
| Debian 13, CI | GCC 14.2 | 3.31 | MPICH 4.2 | 20 | 4.13 |
| Ubuntu 22.04 | GCC 11.4 | 3.22 | MPICH 4.0, Open MPI 4.1 | 22 from nodejs.org | 4.8 |

On Ubuntu 22.04, everything else works too, including its OpenCASCADE 7.5 package; Ubuntu's VTK package does not, see [VTK and OpenCASCADE](#vtk-and-opencascade). The browser needs WebGL 2, which all current versions of Chrome, Edge, Firefox and Safari have.

**gmsh** is optional:
- **What t8code reads itself:** ASCII `.msh` files in format 4.1 with first-order elements.
- **What t8gui uses gmsh for:**
  - converting all other `.msh` files: format 2.2 or 4.0, binary, or higher-order elements
  - meshing geometry files (`.geo`, `.step`, `.brep`, …)
- **Without gmsh:** these files can't be opened. Everything else works, including all built-in example meshes.

**Debian and Ubuntu:**

```sh
sudo apt install build-essential cmake ninja-build git libmpich-dev mpich zlib1g-dev python3
sudo apt install gmsh     # optional
sudo apt install libvtk9-dev libocct-foundation-dev libocct-modeling-data-dev libocct-modeling-algorithms-dev     # optional, see below
```

If Open MPI is installed as well, `mpicc` and `mpiexec` may still point to it, because Debian prefers Open MPI. Then configure with `-DMPI_EXECUTABLE_SUFFIX=.mpich`, which selects `mpicc.mpich` and `mpiexec.mpich`.

**Ubuntu 24.04:** install `libopenmpi-dev openmpi-bin` instead of `libmpich-dev mpich`. Ubuntu 24.04's mpich package cannot start parallel jobs: its library expects PMIx, which its own `mpiexec` does not provide, so every process runs as a job of its own ([Launchpad bug 2072338](https://bugs.launchpad.net/ubuntu/+source/mpich/+bug/2072338)). Debian and other Ubuntu releases are not affected.

**Node.js** is only needed for building t8gui, not for running it.
- **Ubuntu 24.04:** its Node.js 18 works: `sudo apt install nodejs npm`.
- **Ubuntu 22.04:** its Node.js 12 is too old. Unpack the official prebuilt binaries into your home directory instead, which needs no root rights:
  ```sh
  mkdir -p ~/.local && cd ~/.local
  curl -fsSL https://nodejs.org/dist/v22.23.3/node-v22.23.3-linux-x64.tar.xz | tar -xJ
  export PATH=~/.local/node-v22.23.3-linux-x64/bin:$PATH     # add this line to ~/.bashrc
  ```
  The current file name is listed at <https://nodejs.org/dist/latest-v22.x/>, or on the [download page](https://nodejs.org/en/download) under "Prebuilt Binaries".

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

The server finds the worker and the web interface relative to its own location, so you can move the installed directory. At run time, the worker needs the MPI library it was built with. t8gui starts it with the `mpiexec` that CMake found for that MPI; it is shown as `launcher:` when t8gui starts, and `--mpi-launcher` overrides it.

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
mpiexec -n 2 build/src/worker/t8gui-worker --selftest test/data/circlesquare_hybrid_hole.msh 2 2
```

It reads the mesh, refines it uniformly to level 2 and prints `selftest: 196 trees, level 2, 3136 global elements on 2 ranks`.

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
| `T8GUI_BUILD_FRONTEND` | `ON` | build the web interface; without npm and Node.js ≥ 18, configure stops with an error |
| `T8GUI_NPM` | `npm` on the `PATH` | npm used for the web interface |
| `T8GUI_BUILD_TESTS` | `ON` | build the tests (needs Python 3) |

**Choosing the MPI.**
- **Default:** CMake uses the MPI whose `mpicc` comes first on the `PATH`, for example after `module load mpich`.
- **Explicit choice:** pass all three of `-DMPI_C_COMPILER=<dir>/mpicc -DMPI_CXX_COMPILER=<dir>/mpicxx -DMPIEXEC_EXECUTABLE=<dir>/mpiexec`.
- **Checking:** the `Found MPI_C:` line of the configure output names the library. t8gui starts the worker with the `mpiexec` of the same MPI.

**Installed t8code.** To build against your own t8code installation, for example a development version:

```sh
cmake -S . -B build -G Ninja -DT8GUI_T8CODE_PROVIDER=SYSTEM -DT8CODE_DIR=<t8code-prefix>/cmake
```

- **Requirements:** that t8code must be built with MPI (the same MPI as t8gui) and have the API of v4.0.0-26.10.
- **libsc and p4est** are taken from the same directory.
- **Shared libraries:** if t8code is a shared library outside the default library path, add `-DCMAKE_INSTALL_RPATH_USE_LINK_PATH=ON` so the installed worker finds it.

**No network access.** Prepare on a machine that has network access, then build on the other one:
1. Configure there once and copy the downloaded sources in `build/_deps/<name>-src`.
2. Pass them with `-DFETCHCONTENT_SOURCE_DIR_<NAME>=<dir>` for `T8CODE`, `SC`, `P4EST`, `GOOGLETEST`, `NLOHMANN_JSON` and `HTTPLIB`.
3. Build the web interface on the first machine as well (`npm ci && npm run build` in `frontend/`).
4. Configure with `-DT8GUI_BUILD_FRONTEND=OFF`, and after installing, copy `frontend/dist/` to `<prefix>/share/t8gui/www/`.

### Downloads and certificates

Every download checks the server's TLS certificate, so nothing can be swapped on the way. CMake, git and npm all check against the same CA file, the first of:
1. `-DCMAKE_TLS_CAINFO=<file>`
2. the `SSL_CERT_FILE` environment variable
3. the system's CA bundle, for example `/etc/ssl/certs/ca-certificates.crt`

This matters behind a company proxy that inspects TLS. Its root certificate is usually only in the system's store, not in the lists that CMake, git or Node.js from conda, pip or nvm bring along.

If configure stops because the certificate of github.com cannot be verified, the CA file lacks that root certificate. Either:
- **Add it to the system's store.** On Debian and Ubuntu, copy it as a `.crt` file to `/usr/local/share/ca-certificates/`, then run `sudo update-ca-certificates`. On WSL, Linux does not see the Windows certificate store: export the certificate in Windows (`certmgr.msc` → Trusted Root Certification Authorities → the certificate → All Tasks → Export, "Base-64 encoded X.509"), then add it as above.
- **Pass a file that contains it:** `-DCMAKE_TLS_CAINFO=<file>`. This needs no administrator rights.

Do not set `CMAKE_TLS_VERIFY=0`, which CMake's own error message suggests: it switches the check off for every download, and t8gui warns about it.

### VTK and OpenCASCADE

Two optional libraries add features to t8code:
- **VTK:** reading `.vtu`, `.vtp`, `.pvtu` and `.pvtp` files. VTK exports are then also written through the VTK library.
- **OpenCASCADE:** curved geometry from CAD files (see the README).

To use them, switch them on and point t8code at the installations:

```sh
cmake -S . -B build -G Ninja \
  -DT8GUI_T8CODE_ENABLE_VTK=ON -DVTK_DIR=<vtk>/lib/cmake/vtk-9.2 \
  -DT8GUI_T8CODE_ENABLE_OCC=ON \
  -DOpenCASCADE_INCLUDE_DIR=<occ>/include/opencascade -DOpenCASCADE_LINK_DIRECTORY=<occ>/lib \
  -DCMAKE_INSTALL_RPATH_USE_LINK_PATH=ON
```

- **Finding VTK:** `VTK_DIR` is the directory that contains `vtk-config.cmake`. System packages need no path.
- **Finding OpenCASCADE:** t8code uses its own `FindOpenCASCADE.cmake`.
  - **System packages:** found in `/usr/include/opencascade` without help.
  - **Other installations:** give the include and library directories as above. `OpenCASCADE_DIR`, `CASROOT` and `CMAKE_PREFIX_PATH` don't work for OpenCASCADE 7, which puts its headers in `include/opencascade`.
- **Linking:** t8code, libsc and p4est are linked into the worker statically, but VTK and OpenCASCADE stay shared libraries. The worker must find them when it starts:
  - **Direct dependencies:** the worker's RPATH lists the directories of the libraries it links directly. This holds in the build tree and, with `-DCMAKE_INSTALL_RPATH_USE_LINK_PATH=ON`, also after installing.
  - **Their dependencies** are only found through those libraries' own RPATH. VTK's libraries have one (`$ORIGIN`). OpenCASCADE built from source usually has none, so put its `lib` directory into `LD_LIBRARY_PATH`, or build OpenCASCADE with an RPATH.
  - **`LIBRARY_PATH`:** if it contains these directories while configuring, CMake treats them as system directories and adds no RPATH at all. Then `LD_LIBRARY_PATH` must contain them.
  - **Checking:** run `ldd build/src/worker/t8gui-worker | grep "not found"` in a shell without `LD_LIBRARY_PATH`. It should print nothing.
- **Same MPI:** VTK's MPI module must use the same MPI as t8gui. Ubuntu's `libvtk9-dev` is built with Open MPI, so use Open MPI for t8gui as well, or build VTK yourself with MPICH. Check with `ldd <vtk>/lib/libvtkParallelMPI-*.so | grep libmpi`.
- **Checking the result:**
  - The configure output prints `Found VTK` and `Found OpenCASCADE`.
  - In the GUI, VTK files become readable and the CAD option in the Open dialog can be switched on.
- **Tested** with VTK 9.2.6 and OpenCASCADE 7.7.0, both built from source, and with Ubuntu 22.04's OpenCASCADE 7.5 package.
- **Ubuntu's VTK package** (9.1, in 22.04 and 24.04) cannot read most VTK files: those that keep their data in an appended block (`<AppendedData>`), as VTK and ParaView write by default, once the file is larger than about 10 kB. VTK's reader stops the XML library expat right before that block and reads it itself. A security fix in Ubuntu's expat (CVE-2023-52425) makes expat read ahead, past the start of the block, so the reader fails and finds no cells. Files with the data inside the XML elements (VTK's "binary" or "ascii" mode) are read. A VTK built from source uses its own copy of expat by default and reads all files.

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
- **Launcher:** `--mpi-launcher` replaces the default `mpiexec` command, with `{np}` standing for the number of processes, e.g. `--mpi-launcher "srun -n {np}"`.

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
| The browser shows "t8gui was built without its web interface", and the start output says `web UI: not built` | The server was built, but not the web interface. Run `cmake --build build` again and fix the errors it shows (see the next rows), install again if you use an installed t8gui, and restart t8gui. |
| Configure stops with `The web interface needs Node.js >= 18 with npm` | Install Node.js ≥ 18 (see [Requirements](#requirements)) and configure again, or pass the npm of a newer Node.js with `-DT8GUI_NPM=<path to npm>`. `-DT8GUI_BUILD_FRONTEND=OFF` builds t8gui without its web interface. |
| `npm ci` or `npm run build` fails | npm's error messages in the build output name the cause. For certificate errors, see the next row; without network access, see [No network access](#build-options). |
| `the TLS certificate of github.com cannot be verified`, `SSL certificate problem`, `server certificate verification failed`, or npm's `UNABLE_TO_VERIFY_LEAF_SIGNATURE` | The CA file used for downloads lacks the root certificate of your network's proxy; see [Downloads and certificates](#downloads-and-certificates). Do not set `CMAKE_TLS_VERIFY=0`. |
| `Could NOT find Python3` | Install Python 3 or configure with `-DT8GUI_BUILD_TESTS=OFF`. |
| `Cannot find OCC include dir` | t8code's `FindOpenCASCADE.cmake` does not find an OpenCASCADE outside `/usr`. Pass `-DOpenCASCADE_INCLUDE_DIR` and `-DOpenCASCADE_LINK_DIRECTORY`, see [VTK and OpenCASCADE](#vtk-and-opencascade). |
| `Could not find a package configuration file provided by "VTK"` | Pass `-DVTK_DIR=<vtk>/lib/cmake/vtk-<version>`. |
| `Could NOT find MPI` | Install the MPI development files (`libmpich-dev`), or load your MPI module before configuring. |
| `Found MPI_C:` names the library of another MPI | `CMAKE_LIBRARY_PATH` or `CMAKE_PREFIX_PATH` in the environment contain system library directories, which CMake searches before the directory of the MPI. Unset them and configure in a new build directory. |
| `'close_range' was not declared` | glibc is older than 2.34, see [Requirements](#requirements). |
| `t8code runs on 1 MPI process(es) instead of 4`, or the console shows `MPI_Init` failing (e.g. `unsupported PMI version`) | Either the launcher belongs to another MPI than the one t8gui was built with: configure with the right MPI (see [Choosing the MPI](#build-options)), or pass a matching `--mpi-launcher`. Or the MPI cannot start parallel jobs, like the mpich package of Ubuntu 24.04: use Open MPI there (see [Requirements](#requirements)). |
| `the worker did not connect within … s` | Run the self-test with the same launcher to see MPI's error. On clusters, rank 0 must run on the node of the server. |
| Open MPI reports `There are not enough slots available` | Add `--oversubscribe` to your `--mpi-launcher`. The default launcher for Open MPI already includes it. |
| The printed link uses another port than 8080 | Port 8080 was taken, so t8gui used the next free one. Choose a port with `--port`, or add `--strict-port` to get an error instead. |
| The interface asks for a token | Open the full printed link once; it stores the token in a cookie. A restart creates a new token unless you pass `--token`. |
| The start output says `gmsh: not available` | Install gmsh, or pass `--gmsh <path>` if it isn't on the `PATH`. See [Requirements](#requirements) for what needs it. |
| The 3D view stays empty | The browser needs WebGL 2. Enable hardware acceleration in its settings and check <https://get.webgl.org/webgl2/>. |
