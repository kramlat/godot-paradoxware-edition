#!/bin/sh
# Build requirements on Ubuntu 24.04 and later (run as root).
set -eu
export DEBIAN_FRONTEND=noninteractive
apt-get update
apt-get install -y --no-install-recommends \
	build-essential ca-certificates git python3 python3-zstandard scons pkg-config \
	libx11-dev libxcursor-dev libxinerama-dev libxi-dev libxrandr-dev libwayland-dev libwayland-bin \
	libgl1-mesa-dev libglu1-mesa-dev libasound2-dev libpulse-dev libudev-dev \
	dotnet-sdk-10.0
