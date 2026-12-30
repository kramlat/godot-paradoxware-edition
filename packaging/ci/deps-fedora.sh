#!/bin/sh
# Build requirements on Fedora (run as root).
set -eu
dnf install -y git python3 python3-zstandard scons pkgconfig gcc-c++ libstdc++-static libatomic-static rpm-build \
	libX11-devel libXcursor-devel libXrandr-devel libXinerama-devel libXi-devel wayland-devel \
	mesa-libGL-devel mesa-libGLU-devel alsa-lib-devel pulseaudio-libs-devel libudev-devel \
	dotnet-sdk-10.0
