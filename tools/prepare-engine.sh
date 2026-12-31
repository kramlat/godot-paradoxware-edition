#!/bin/sh
# Fetches Godot 4.9-dev into engine/ and applies our changes to its own source.
# build.sh and the export templates both start here.
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
# Upstream has no 4.9 tag yet, so the commit our patches fit is pinned here.
pinned=b729a56c899680fdc5093270d727c5c8f31479a9
if [ ! -d "$root/engine" ]; then
	git init -q "$root/engine"
	git -C "$root/engine" fetch --depth 1 https://github.com/godotengine/godot.git "$pinned"
	git -C "$root/engine" checkout -q FETCH_HEAD
fi
cd "$root/engine"
if [ "$(git -c safe.directory="$root/engine" rev-parse HEAD)" != "$pinned" ]; then
	echo "engine/ is not at Godot $pinned. Move it out of the way and run this again." >&2
	exit 1
fi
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
