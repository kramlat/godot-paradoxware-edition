#!/bin/sh
# Builds the editor and packs it as a .deb in packaging/deb/out.
#
# Build requirements:
#   build-essential git python3 python3-zstandard scons pkg-config libx11-dev libxcursor-dev
#   libxinerama-dev libxi-dev libxrandr-dev libwayland-dev libgl1-mesa-dev
#   libglu1-mesa-dev libasound2-dev libpulse-dev libudev-dev dotnet-sdk-10.0
# Debian itself does not ship .NET 10; take it from Microsoft's repository:
# https://learn.microsoft.com/dotnet/core/install/linux-debian
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
# The Arch recipe holds the version for all three packages.
version=$(sed -n 's/^pkgver=//p' "$root/packaging/godot-paradoxware/PKGBUILD")
# Debian and Fedora need the tilde to sort a developer build before its release.
version=$(printf %s "$version" | sed 's/dev$/~dev/')
release=$(sed -n 's/^pkgrel=//p' "$root/packaging/godot-paradoxware/PKGBUILD")
name=$("$root/packaging/name.sh")
# Set by CI to tell builds for different distributions apart, e.g. "+debian13".
suffix=${PKG_SUFFIX:-}

"$root/build.sh"

tree=$here/out/tree
rm -rf "$tree"
"$root/packaging/install.sh" "$tree" "/usr/share/doc/$name"
mkdir -p "$tree/DEBIAN"
cat > "$tree/DEBIAN/control" <<CONTROL
Package: $name
Version: $version-$release$suffix
Architecture: amd64
Section: devel
Priority: optional
Maintainer: kramlat <6082355+kramlat@users.noreply.github.com>
Homepage: https://github.com/kramlat/godot-paradoxware-edition
Installed-Size: $(du -sk "$tree/usr" | cut -f1)
Depends: libasound2t64 | libasound2, clang, dotnet-sdk-10.0, libdbus-1-3, libfontconfig1, libgl1, libpulse0, libstdc++6, libudev1, libvulkan1, libx11-6, libxcursor1, libxi6, libxinerama1, libxrandr2
Recommends: libspeechd2
Description: Godot editor with C#, Blood scripting and Claude Code support
 A build of the Godot editor, with C#, that also runs node scripts written in
 Blood, edits code in Scintilla with C# completion and error marking, and lets
 Claude Code work with the open project.
CONTROL
dpkg-deb --root-owner-group --build "$tree" "$here/out/${name}_$version-$release${suffix}_amd64.deb"
