#!/bin/sh
# Builds the editor and packs it as an RPM in packaging/rpm/out.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
# The Arch recipe holds the version for all three packages.
version=$(sed -n 's/^pkgver=//p' "$root/packaging/godot-blood/PKGBUILD")
release=$(sed -n 's/^pkgrel=//p' "$root/packaging/godot-blood/PKGBUILD")
rpmbuild -bb "$here/godot-blood.spec" \
	--define "_topdir $here/out/work" \
	--define "_rpmdir $here/out" \
	--define "checkout $root" \
	--define "pkg_version $version" \
	--define "pkg_release $release"
