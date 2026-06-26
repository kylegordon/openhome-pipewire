# Portable build/packaging environment for openhome-pipewire.
#
# This image is a TOOLCHAIN only: it carries every build dependency but no
# project source. The repo (with its pinned OpenHome submodules) is bind-mounted
# at build time and compiled inside the container. Output is a Debian .deb that
# is run on the host. See the Makefile for the docker invocations.
ARG DEBIAN_CODENAME=trixie
FROM debian:${DEBIAN_CODENAME}-slim

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update && apt-get install -y --no-install-recommends \
        build-essential \
        g++ \
        make \
        cmake \
        pkg-config \
        meson \
        ninja-build \
        python3 \
        python-is-python3 \
        rsync \
        git \
        ca-certificates \
        libpipewire-0.3-dev \
        libspa-0.2-dev \
        debhelper \
        devscripts \
        dh-make \
        fakeroot \
        gdb \
        pipewire \
    && rm -rf /var/lib/apt/lists/*

# Allow git operations on the bind-mounted repo regardless of host UID.
RUN git config --system --add safe.directory '*'

# /work is writable by any UID so dpkg-buildpackage (which writes the .deb to
# the source's parent dir) works when the repo is mounted at /work/src.
RUN mkdir -p /work && chmod 1777 /work

WORKDIR /work
