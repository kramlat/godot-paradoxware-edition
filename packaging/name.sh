#!/bin/sh
# Prints the name this checkout is packaged under. The three install side by side.
#   godot-paradoxware      a stable release: built from a v* tag
#   godot-paradoxware-dev  an unstable developer release: built from a v*-dev tag
#   godot-blood            anything else: nightly snapshots and raw git pulls
root=$(cd "$(dirname "$0")/.." && pwd)
if [ "${GITHUB_REF_TYPE:-}" = tag ]; then
	ref=$GITHUB_REF_NAME
else
	# safe.directory: makepkg asks again from under fakeroot, as another user.
	ref=$(git -c safe.directory="$root" -C "$root" describe --tags --exact-match --match 'v*' --dirty 2>/dev/null)
fi
case $ref in
	*-dirty) echo godot-blood ;;
	v*-dev*) echo godot-paradoxware-dev ;;
	v*) echo godot-paradoxware ;;
	*) echo godot-blood ;;
esac
