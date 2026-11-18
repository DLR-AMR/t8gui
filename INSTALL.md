# Installing t8gui

This guide builds t8gui on **Ubuntu 24.04 or 22.04**, also under WSL2 on Windows. It takes about five minutes.

You don't need a t8code installation: the build downloads t8code (the release or commit named in `cmake/t8code-version.txt`) with libsc and p4est and builds them into t8gui.

## 1. Install the packages

**Ubuntu 24.04:**

```sh
sudo apt install build-essential cmake ninja-build git python3 zlib1g-dev \
  libopenmpi-dev openmpi-bin nodejs npm
```

This uses Open MPI. Ubuntu 24.04's mpich package does not work: it cannot start parallel jobs, so every process runs alone ([Launchpad bug 2072338](https://bugs.launchpad.net/ubuntu/+source/mpich/+bug/2072338)).

**Ubuntu 22.04:**

```sh
sudo apt install build-essential cmake ninja-build git python3 zlib1g-dev curl \
  libmpich-dev mpich
```

This uses MPICH. Open MPI works as well (`libopenmpi-dev openmpi-bin` instead of `libmpich-dev mpich`).

Ubuntu 22.04's Node.js is too old, so install a current one, as described next.

### Node.js

On Ubuntu 22.04, unpack the official Node.js into your home directory. This needs no root rights and changes nothing in the system:

```sh
mkdir -p ~/.local && cd ~/.local
curl -fsSL https://nodejs.org/dist/v22.23.3/node-v22.23.3-linux-x64.tar.xz | tar -xJ
echo 'export PATH=~/.local/node-v22.23.3-linux-x64/bin:$PATH' >> ~/.bashrc
```

Then open a new terminal. `node --version` should print `v22.23.3`.

Node.js is only needed for building t8gui, not for running it. Any version from 18 on works.

### Notes

- **MPICH and Open MPI both installed:** `mpicc` and `mpiexec` then point to Open MPI. To build with MPICH, add `-DMPI_EXECUTABLE_SUFFIX=.mpich` to the first `cmake` command in step 2.
- **Browser:** t8gui needs WebGL 2, which all current versions of Chrome, Edge, Firefox and Safari have.
- **Python:** element data from Python functions runs with `python3` from the `PATH`, or the interpreter given with `--python` (any Python 3). Modules such as numpy or pandas come from that interpreter's environment.

## 2. Build and install

In the t8gui source directory:

```sh
cmake -S . -B build -G Ninja
cmake --build build
cmake --install build --prefix ~/.local
```

- The first command downloads t8code and other dependencies, and the second downloads the packages of the web interface. If either one stops because of a certificate, see [Downloads and certificates](#downloads-and-certificates).
- The configure output names the MPI in its `Found MPI_C:` line.
- The install puts `t8gui` and `t8gui-worker` into `~/.local/bin` and the web interface into `~/.local/share/t8gui`. You can also skip it and run t8gui from the build directory.

## 3. Start t8gui

```sh
~/.local/bin/t8gui
```

Without installing, run `./build/t8gui` instead. The file browser in the Open dialog starts in the directory you started t8gui in.

t8gui prints a link. Open it in your browser. The browser then asks how many MPI processes t8code should use. Under WSL2, open the link in a browser on Windows.

The [README](README.md#running) describes the options, and how to use t8gui on a remote machine.

## 4. Check the build (optional)

```sh
ctest --test-dir build
```

This tests the worker on 1, 2 and 4 MPI processes, the server and, if its browser is installed, the whole application in a headless browser. To install that browser:

```sh
cd frontend && npx playwright install --with-deps chromium
```

## Optional: OpenCASCADE and VTK

Two optional libraries add features to t8code:
- **OpenCASCADE:** curved geometry from CAD files (see the README).
- **Eigen and Gmsh:** the mesh deformation methods of t8code (RBF with Eigen, Delaunay graph mapping with Gmsh). Both need OpenCASCADE.
- **VTK:** reading `.vtu`, `.vtp`, `.pvtu` and `.pvtp` files.

**OpenCASCADE.** Ubuntu's packages work (tested on 22.04):

```sh
sudo apt install libocct-foundation-dev libocct-modeling-data-dev libocct-modeling-algorithms-dev
cmake -S . -B build -G Ninja -DT8GUI_T8CODE_ENABLE_OCC=ON
cmake --build build
```

**Eigen and Gmsh.** t8code downloads Eigen 5.0.1 and Gmsh 4.15.2 itself (shallow clones from `gitlab.com` and `gitlab.onelab.info`), so you install nothing. Ubuntu's Gmsh is too old, so don't use a system package.

```sh
cmake -S . -B build -G Ninja -DT8GUI_T8CODE_ENABLE_OCC=ON -DT8GUI_T8CODE_ENABLE_EIGEN=ON -DT8GUI_T8CODE_ENABLE_GMSH=ON
cmake --build build
```

- t8code builds Gmsh as a shared library. `cmake --install` puts it into `<prefix>/lib` and the installed `t8gui-worker` finds it there.
- Eigen contains one Apache-2.0 header (`BFloat16.h`), so a binary built with Eigen can only be passed on under GPL-3.

**VTK.** Don't use Ubuntu's `libvtk9-dev`: it cannot read most VTK files. A security update of the XML library expat changed how expat stops before the data block of a VTK file, which Ubuntu's VTK 9.1 does not expect, so it finds no cells.

Build VTK from source instead (tested with 9.2.6), with MPI enabled and the same MPI as t8gui. Then point t8gui at it:

```sh
cmake -S . -B build -G Ninja -DT8GUI_T8CODE_ENABLE_VTK=ON -DVTK_DIR=<vtk>/lib/cmake/vtk-9.2 \
  -DCMAKE_INSTALL_RPATH_USE_LINK_PATH=ON
cmake --build build
```

- `VTK_DIR` is the directory that contains `vtk-config.cmake`.
- `-DCMAKE_INSTALL_RPATH_USE_LINK_PATH=ON` lets the installed `t8gui-worker` find the VTK libraries.
- To check that the worker finds all libraries, run `ldd build/src/worker/t8gui-worker | grep "not found"`. It should print nothing.

**Checking the result:** the configure output prints `Found OpenCASCADE` or `Found VTK`. In the GUI, VTK files become readable, and the CAD option in the Open dialog can be switched on.

## Updating and uninstalling

To update:

```sh
git pull
cmake --build build
cmake --install build --prefix ~/.local
```

If the new version uses another t8code release, build in a new build directory.

To uninstall:

```sh
rm -r ~/.local/bin/t8gui ~/.local/bin/t8gui-worker ~/.local/share/t8gui
```

## Downloads and certificates

All downloads check the server's certificate, so nothing can be swapped on the way. This can fail behind a company proxy that inspects encrypted connections. The build then stops and says that the certificate of github.com cannot be verified.

To fix that, add your organization's root certificate to the system's certificate store:

```sh
sudo cp <certificate>.crt /usr/local/share/ca-certificates/
sudo update-ca-certificates
```

Under WSL2, Linux does not see the Windows certificate store. Export the certificate in Windows first: `certmgr.msc` → Trusted Root Certification Authorities → the certificate → All Tasks → Export, as "Base-64 encoded X.509".

Without root rights, pass a file that contains the certificate instead: `-DCMAKE_TLS_CAINFO=<file>`. t8gui uses the same file for git and npm.

Do not set `CMAKE_TLS_VERIFY=0`, which CMake's own error message suggests. It switches the check off for every download.

## Troubleshooting

| Problem | Solution |
|---|---|
| The browser shows "t8gui was built without its web interface" | Run `cmake --build build` again and fix the errors it shows. Then install again and restart t8gui. |
| Configure stops with `The web interface needs Node.js >= 18 with npm` | Install Node.js (see [Node.js](#nodejs)) and configure again. |
| A download fails with a certificate error | See [Downloads and certificates](#downloads-and-certificates). |
| `t8code runs on 1 MPI process(es) instead of 4` | On Ubuntu 24.04, use Open MPI, not mpich (see [step 1](#1-install-the-packages)). Otherwise, the worker was started with the `mpiexec` of another MPI: build again in a new build directory. |
| `Found MPI_C:` names another MPI than the one you installed | Environment variables like `CMAKE_PREFIX_PATH` or `CMAKE_LIBRARY_PATH`, for example from an active conda environment, make CMake pick another MPI. Unset them and configure in a new build directory. |
| The printed link uses another port than 8080 | Port 8080 was taken, so t8gui used the next free one. Choose a port with `--port`. |
| The interface asks for a token | Open the full printed link once. |
| The 3D view stays empty | The browser needs WebGL 2. Enable hardware acceleration in its settings and check <https://get.webgl.org/webgl2/>. |
