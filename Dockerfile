FROM ubuntu:24.04

ARG VERSION=latest

# Runtime system deps only (X11, Mesa GL, virtual framebuffer)
RUN apt-get update && apt-get install -y --no-install-recommends \
    ca-certificates \
    xvfb x11-utils libxcb-cursor0 libxcb-xinerama0 libx11-6 libxrandr2 \
    libgl1-mesa-dri libegl-mesa0 libgbm1 libglx-mesa0 \
    libglut3.12 libcurl4t64 libopengl0 libgomp1 \
    libxkbcommon0 libegl1 libglib2.0-0t64 libdbus-1-3 \
    libxcb-icccm4 libxcb-keysyms1 libxcb-render-util0 \
    libxcb-shape0 libxcb-xkb1 libxkbcommon-x11-0 \
    libfontconfig1 libfreetype6 \
    libsecret-1-0 \
    libpulse0 libasound2t64 libva2 libva-drm2 \
    libavformat60 libavcodec60 libavutil58 libswscale7 libswresample4 \
    && rm -rf /var/lib/apt/lists/*

# Qt Multimedia (linked by the mocap build, epic #869) pulls in libpulse /
# ALSA and, for its FFmpeg backend plugin, the libav* runtime libs. Without
# these, the qtmesheditor binary aborts at load with
# "libQt6Multimedia.so.6: cannot open shared object file" — even for CLI/scan
# runs that never touch video. (The .deb bundles libQt6Multimedia itself.)

# Multi-arch: buildx sets TARGETARCH to "amd64" or "arm64" for each platform in
# the manifest. Each build stage copies + installs the matching .deb so the
# image runs NATIVELY on Intel and Apple Silicon Macs (no QEMU). The build
# context must contain both qtmesheditor_amd64.deb and qtmesheditor_arm64.deb.
ARG TARGETARCH
COPY qtmesheditor_${TARGETARCH}.deb /tmp/qtmesheditor.deb
# Skip declared Qt package deps — libs are bundled in /usr/lib/qtmesheditor.
RUN dpkg --install --force-depends /tmp/qtmesheditor.deb \
    && rm /tmp/qtmesheditor.deb

# The .deb installs /usr/bin/qtmesheditor (launcher script that sets
# LD_LIBRARY_PATH, QT_QPA_PLATFORM, etc.) and /usr/bin/qtmesh (symlink).
# If the .deb predates the qtmesh symlink, create it here as a fallback.
RUN [ -e /usr/bin/qtmesh ] || ln -sf qtmesheditor /usr/bin/qtmesh

COPY docker-entrypoint.sh /usr/local/bin/docker-entrypoint.sh
RUN chmod +x /usr/local/bin/docker-entrypoint.sh

# Create non-root runtime user
RUN useradd --create-home --uid 10001 --shell /usr/sbin/nologin qtmesh \
    && mkdir -p /workspace \
    && chown -R qtmesh:qtmesh /workspace

LABEL org.opencontainers.image.source="https://github.com/fernandotonon/QtMeshEditor"
LABEL org.opencontainers.image.description="qtmesh CLI - 3D mesh conversion, optimization, and animation tools"
LABEL org.opencontainers.image.version="${VERSION}"

# Suppress Qt locale warning and Mesa EGL/DRI3 warnings
ENV LANG=C.UTF-8
ENV LIBGL_ALWAYS_SOFTWARE=1
ENV MESA_LOG_LEVEL=0
# Suppress first-run telemetry notice (QSettings is ephemeral in containers)
ENV QTMESH_NO_TELEMETRY_NOTICE=1

WORKDIR /workspace
USER qtmesh
ENTRYPOINT ["docker-entrypoint.sh"]
CMD ["--help"]
