# Recorded x86-64 Linux environment for the gate, packaging and frontend check.
# run.sh builds it for linux/amd64. The frontends are never part of the image.
FROM ubuntu:22.04@sha256:b000e69a50ff940390233025e7a337fb8469b509e2334fa4d018ac30f3e18cdb

RUN apt-get update \
    && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
        build-essential ca-certificates cmake curl git imagemagick libegl1 \
        libfribidi0 libgl1 libgl1-mesa-dri libharfbuzz0b p7zip-full pulseaudio \
        pulseaudio-utils python3 squashfs-tools x11-utils xauth xdotool xvfb \
    && rm -rf /var/lib/apt/lists/*

# JW_UID lets the container user own the files it writes into mounted folders.
ARG JW_UID=1000
RUN useradd --non-unique --uid "$JW_UID" --create-home jw \
    && install -d -o jw /jwrun
USER jw
WORKDIR /jwrun
