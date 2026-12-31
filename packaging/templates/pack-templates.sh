#!/bin/sh
# Makes one installable .tpz per platform out of what build-templates.sh built.
#
#   pack-templates.sh VERSION BUILT_DIR OUTPUT_DIR
#
# BUILT_DIR holds a <platform>-<arch> folder for each build. Editor > Manage
# Export Templates > Install from File adds a pack to the ones already there.
set -eu
version=$1
built=$(cd "$2" && pwd)
mkdir -p "$3"
out=$(cd "$3" && pwd)
root=$(cd "$(dirname "$0")/../.." && pwd)
name=$("$root/packaging/name.sh")

for platform in linux windows macos ios android web; do
	ls "$built/$platform"-* >/dev/null 2>&1 || continue
	work=$(mktemp -d)
	mkdir "$work/templates"
	cp "$built/$platform"-*/* "$work/templates/"
	# The folder the editor files them under, and the text data for all of them.
	echo 4.8.stable.mono >"$work/templates/version.txt"
	cp "$root/engine/thirdparty/icu4c/icudt_godot.dat" "$work/templates/"
	rm -f "$out/$name-$version-templates-$platform.tpz"
	(cd "$work" && zip -q -r "$out/$name-$version-templates-$platform.tpz" templates)
	rm -rf "$work"
done
ls -l "$out"
