#!/bin/sh
# Builds the editor and packs it as an AppImage in packaging/appimage/out: one
# file that runs without being installed. Export templates are separate downloads
# (see packaging/templates). TEMPLATES=1 packs Godot's official ones in as well
# (about 1.2 GB), but those run neither GDScript++ nor Blood.
#
# It needs what the other packages need to build, plus curl, file and unzip. The oldest
# system it runs on is the one it was built on, so CI builds it on Ubuntu 24.04.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
# The Arch recipe holds the version for all the packages.
version=$(sed -n 's/^pkgver=//p' "$root/packaging/godot-paradoxware/PKGBUILD")
release=$(sed -n 's/^pkgrel=//p' "$root/packaging/godot-paradoxware/PKGBUILD")
name=$("$root/packaging/name.sh")

# The AppImage tool and the runtime it puts in front of the files, pinned.
tool_url=https://github.com/AppImage/appimagetool/releases/download/1.9.1/appimagetool-x86_64.AppImage
tool_sha=ed4ce84f0d9caff66f50bcca6ff6f35aae54ce8135408b3fa33abfc3cb384eb0
runtime_url=https://github.com/AppImage/type2-runtime/releases/download/20251108/runtime-x86_64
runtime_sha=2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d

# Godot's export templates, for the release this is built from.
templates_url=https://github.com/godotengine/godot/releases/download/4.8-stable/Godot_v4.8-stable_mono_export_templates.tpz
templates_sha=f2c760514f465d963bd50a213e3f13c8eac1dd225cd2ed1985f854e80ff79cfd

out=$here/out
mkdir -p "$out/tools"

# fetch URL SHA256 FILE
fetch() {
	[ -f "$3" ] && echo "$2  $3" | sha256sum -c --status && return 0
	curl -fL --retry 3 -o "$3.part" "$1"
	echo "$2  $3.part" | sha256sum -c --status || {
		echo "$1 does not have the expected checksum." >&2
		exit 1
	}
	mv "$3.part" "$3"
	chmod +x "$3"
}

fetch "$tool_url" "$tool_sha" "$out/tools/appimagetool"
fetch "$runtime_url" "$runtime_sha" "$out/tools/runtime"

"$root/build.sh"

appdir=$out/AppDir
rm -rf "$appdir"
"$root/packaging/install.sh" "$appdir"
# A CI runner is short of disk space, and the object files have done their job.
[ -z "${CI:-}" ] || rm -rf "$root/engine/bin/obj"

# The editor looks for templates beside itself after looking in the user's folder.
if [ "${TEMPLATES:-0}" != 0 ]; then
	fetch "$templates_url" "$templates_sha" "$out/tools/templates.tpz"
	beside=$appdir/usr/lib/$name/export_templates
	mkdir -p "$beside"
	unzip -q "$out/tools/templates.tpz" -d "$beside"
	templates_version=$(cat "$beside/templates/version.txt")
	editor_version=$("$appdir/usr/lib/$name/$name" --headless --version | tail -n 1)
	case $editor_version in
		"$templates_version".*) ;;
		*)
			echo "The templates are for $templates_version, but the editor is $editor_version." >&2
			exit 1
			;;
	esac
	mv "$beside/templates" "$beside/$templates_version"
	[ -z "${CI:-}" ] || rm "$out/tools/templates.tpz"
fi

cp "$appdir/usr/share/applications/$name.desktop" "$appdir/"
cp "$appdir/usr/share/icons/hicolor/scalable/apps/$name.svg" "$appdir/"
cat > "$appdir/AppRun" <<'APPRUN'
#!/bin/sh
here=$(dirname "$(readlink -f "$0")")
# "--claude-setup", run in a project folder, connects Claude Code to the editor.
if [ "${1:-}" = --claude-setup ]; then
	exec "$here/usr/bin/godot-paradoxware-claude"
fi
exec "$here/usr/lib/godot-paradoxware/godot-paradoxware" "$@"
APPRUN
sed -i "s/godot-paradoxware/$name/g" "$appdir/AppRun"
chmod +x "$appdir/AppRun"

# Extract-and-run: build containers have no FUSE to mount the tool with.
ARCH=x86_64 VERSION="$version-$release" APPIMAGE_EXTRACT_AND_RUN=1 \
	"$out/tools/appimagetool" --no-appstream --runtime-file "$out/tools/runtime" \
	"$appdir" "$out/$name-$version-$release-x86_64.AppImage"
