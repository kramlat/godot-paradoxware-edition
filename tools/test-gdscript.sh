#!/bin/sh
# Runs the tests for our GDScript additions. Pass an editor binary to test one
# other than the build in engine/bin.
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
godot=${1:-$root/engine/bin/godot.linuxbsd.editor.x86_64.paradoxware}
status=0
for test in "$root"/tests/gdscript/*.gd "$root"/tests/gdscript/*.gdp "$root"/tests/gdscript/compat/*.gd; do
	name=$(basename "$test")
	[ "$name" = test_case.gd ] && continue
	dir=$(dirname "$test")
	# Some tests compile bad scripts on purpose, so errors are expected on stderr.
	result=$(timeout 120 "$godot" --headless --path "$dir" --script "res://$name" 2>/dev/null |
		grep '^PASS\|^FAIL\|^  FAIL') || true
	printf '%s: %s\n' "$name" "${result:-FAIL, no result}"
	case $result in PASS*) ;; *) status=1 ;; esac
done
exit $status
