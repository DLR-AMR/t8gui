# Self-hosting image for t8gui.
#
#   docker build -f docker/Dockerfile -t t8gui .
#   docker run --rm -p 127.0.0.1:8080:8080 --shm-size=1g -v "$HOME/meshes:/data" t8gui
#
# Open the printed link; INSTALL.md has the details. Pass --np, --max-np, --token, ... after the image name;
# they are appended to the server's command line. If you publish another host port, adjust the port in the link.

# ---- Web interface ----
FROM node:24-bookworm-slim AS frontend
WORKDIR /src/frontend
COPY frontend/package.json frontend/package-lock.json ./
RUN npm ci --no-audit --no-fund
COPY frontend/ ./
RUN npm run build

# ---- Server and worker (t8code release built from source) ----
FROM ubuntu:24.04 AS build
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
      build-essential cmake ninja-build git ca-certificates libopenmpi-dev openmpi-bin zlib1g-dev python3 \
    && rm -rf /var/lib/apt/lists/*
COPY . /src
RUN cmake -S /src -B /build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/opt/t8gui \
      -DT8GUI_BUILD_FRONTEND=OFF -DT8GUI_BUILD_TESTS=OFF \
    && cmake --build /build \
    && cmake --install /build --component t8gui
COPY --from=frontend /src/frontend/dist /opt/t8gui/share/t8gui/www

# ---- Runtime ----
FROM ubuntu:24.04
ARG WITH_GMSH=1
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
      openmpi-bin libopenmpi3t64 zlib1g ca-certificates \
    && if [ "$WITH_GMSH" = "1" ]; then apt-get install -y --no-install-recommends gmsh; fi \
    && rm -rf /var/lib/apt/lists/*
COPY --from=build /opt/t8gui /opt/t8gui
RUN useradd --create-home --shell /bin/bash t8gui && mkdir -p /data && chown t8gui /data
USER t8gui
# Shared-memory transport inside containers; ranks may outnumber the container's cores.
ENV OMPI_MCA_btl_vader_single_copy_mechanism=none \
    OMPI_MCA_rmaps_base_oversubscribe=1
EXPOSE 8080
VOLUME ["/data"]
ENTRYPOINT ["/opt/t8gui/bin/t8gui", "--host", "0.0.0.0", "--port", "8080", "--strict-port", "--url-host", "localhost", "--data-dir", "/data"]
