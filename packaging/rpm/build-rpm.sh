#!/bin/sh
# Builds the editor and packs it as an RPM in packaging/rpm/out.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
# The Arch recipe holds the version for all three packages.
version=$(sed -n 's/^pkgver=//p' "$root/packaging/godot-paradoxware/PKGBUILD")
# Debian and Fedora need the tilde to sort a developer build before its release.
version=$(printf %s "$version" | sed 's/dev$/~dev/')
release=$(sed -n 's/^pkgrel=//p' "$root/packaging/godot-paradoxware/PKGBUILD")
name=$("$root/packaging/name.sh")
rpmbuild -bb "$here/godot-paradoxware.spec" \
	--define "_topdir $here/out/work" \
	--define "_rpmdir $here/out" \
	--define "checkout $root" \
	--define "pkg_version $version" \
	--define "pkg_release $release" \
	--define "pkg_name $name"
