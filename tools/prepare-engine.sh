#!/bin/sh
# Fetches Godot 4.8 into engine/ and applies our changes to its own source.
# build.sh and the export templates both start here.
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
[ -d "$root/engine" ] || git clone --depth 1 --branch 4.8-stable https://github.com/godotengine/godot.git "$root/engine"
cd "$root/engine"
# Our own splash screen, shown by the editor and by games without one.
cp "$root/branding/splash.png" main/splash.png
# SCons can miss that this is out of date after a build of another target was
# stopped, and would then leave modules out without saying so.
rm -f modules/modules_enabled.gen.h
# The patches: the editor colours and the GDScript additions. A copy of what was
# applied is kept, so that an updated patch replaces the old one.
mkdir -p .applied-patches
for patch in "$root"/patches/*.patch; do
	applied=.applied-patches/$(basename "$patch")
	if [ -f "$applied" ]; then
		cmp -s "$patch" "$applied" && continue
		git apply --reverse "$applied"
	elif git apply --reverse --check "$patch" 2>/dev/null; then
		cp "$patch" "$applied"
		continue
	fi
	git apply "$patch"
	cp "$patch" "$applied"
done
