#!/bin/sh
# Copies a finished build (engine/bin) into a package root. The Arch, RPM and
# Debian recipes all use this, so they cannot drift apart.
#   install.sh DESTDIR [LICENSEDIR]
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
dest=$1
# Every installed name is the edition's, so that editions do not collide.
name=$("$root/packaging/name.sh")
case $name in
	*-dev) title="Godot ParadoxWare (dev)" ;;
	godot-blood) title="Godot Blood" ;;
	*) title="Godot ParadoxWare" ;;
esac
licenses=$dest${2:-/usr/share/licenses/$name}
lib=$dest/usr/lib/$name
third=$root/modules/scintilla/thirdparty

install -Dm755 "$root/engine/bin/godot.linuxbsd.editor.x86_64.paradoxware" "$lib/$name"
cp -r --no-preserve=ownership "$root/engine/bin/GodotSharp" "$lib/"
# The C# language server; the editor looks for it beside itself.
cp -r --no-preserve=ownership "$root/engine/bin/csharp-ls" "$lib/"
install -d "$dest/usr/bin"
ln -sf "../lib/$name/$name" "$dest/usr/bin/$name"
install -Dm755 "$root/tools/godot-paradoxware-claude" "$dest/usr/bin/$name-claude"

# The menu entry, under the edition's own names.
install -d "$dest/usr/share/applications"
sed "s/godot-paradoxware/$name/g; s/^Name=.*/Name=$title/" "$root/packaging/godot-paradoxware/godot-paradoxware.desktop" >"$dest/usr/share/applications/$name.desktop"
chmod 644 "$dest/usr/share/applications/$name.desktop"
install -Dm644 "$root/engine/misc/logo/icon.svg" "$dest/usr/share/icons/hicolor/scalable/apps/$name.svg"

install -Dm644 "$root/LICENSE" "$licenses/LICENSE"
install -Dm644 "$root/engine/LICENSE.txt" "$licenses/GODOT_LICENSE.txt"
install -Dm644 "$root/engine/COPYRIGHT.txt" "$licenses/GODOT_COPYRIGHT.txt"
install -Dm644 "$third/scintilla/License.txt" "$licenses/SCINTILLA_LICENSE.txt"
install -Dm644 "$third/lexilla/License.txt" "$licenses/LEXILLA_LICENSE.txt"
