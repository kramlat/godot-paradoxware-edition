#!/bin/sh
# Copies a finished build (engine/bin) into a package root. The Arch, RPM and
# Debian recipes all use this, so they cannot drift apart.
#   install.sh DESTDIR [LICENSEDIR]
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
dest=$1
licenses=$dest${2:-/usr/share/licenses/godot-paradoxware}
lib=$dest/usr/lib/godot-paradoxware
third=$root/modules/scintilla/thirdparty

install -Dm755 "$root/engine/bin/godot.linuxbsd.editor.x86_64.mono" "$lib/godot-paradoxware"
cp -r --no-preserve=ownership "$root/engine/bin/GodotSharp" "$lib/"
# The C# language server; the editor looks for it beside itself.
cp -r --no-preserve=ownership "$root/engine/bin/csharp-ls" "$lib/"
install -d "$dest/usr/bin"
ln -sf ../lib/godot-paradoxware/godot-paradoxware "$dest/usr/bin/godot-paradoxware"
install -Dm755 "$root/tools/godot-paradoxware-claude" "$dest/usr/bin/godot-paradoxware-claude"

install -Dm644 "$root/packaging/godot-paradoxware/godot-paradoxware.desktop" "$dest/usr/share/applications/godot-paradoxware.desktop"
install -Dm644 "$root/engine/misc/logo/icon.svg" "$dest/usr/share/icons/hicolor/scalable/apps/godot-paradoxware.svg"

install -Dm644 "$root/LICENSE" "$licenses/LICENSE"
install -Dm644 "$root/engine/LICENSE.txt" "$licenses/GODOT_LICENSE.txt"
install -Dm644 "$root/engine/COPYRIGHT.txt" "$licenses/GODOT_COPYRIGHT.txt"
install -Dm644 "$third/scintilla/License.txt" "$licenses/SCINTILLA_LICENSE.txt"
install -Dm644 "$third/lexilla/License.txt" "$licenses/LEXILLA_LICENSE.txt"
