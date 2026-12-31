#!/bin/sh
# Builds a macOS cross-compiler and SDK from PureDarwin's open sources with Nix,
# and lays them out the way Godot's OSXCross build looks for them. Nothing of
# Apple's SDK is used.
#
#   puredarwin-toolchain.sh x86_64|arm64 [dir]
#
# Then, in the engine tree:
#
#   OSXCROSS_ROOT=<dir>/<arch> scons platform=macos arch=<arch> osxcross_sdk=darwin20.4 \
#       linkflags=-lpdcompat ...
#
# libpdcompat holds stand-ins for functions no PureDarwin library exports.
# build-templates.sh puredarwin does all of this.
#
# Needs Nix with flakes enabled. The first run compiles LLVM and Mesa among other
# things, so it takes a long time and about 15 GB in /nix.
set -eu
arch=$1
dir=${2:-${XDG_DATA_HOME:-$HOME/.local/share}/puredarwin-toolchain}
out=$dir/$arch

# PureDarwin v2026.12.1. corecrypto is a submodule, hence git+https.
rev=111aea1a549e8a7df05f2bad6e38790393281016
flake="git+https://github.com/PureDarwin/PureDarwin?ref=refs/tags/v2026.12.1&rev=$rev&submodules=1&shallow=1"
set_=legacyPackages.x86_64-linux
case $arch in
x86_64) cross=darwin-cross-toolchain ;;
arm64) cross=arm64-cross-toolchain ;;
*) echo "usage: $0 x86_64|arm64 [dir]" >&2; exit 2 ;;
esac
triple=$arch-apple-darwin20.4

# nix_build <out link> <attribute>...
nix_build() {
	link=$1
	shift
	for a; do
		shift
		set -- "$@" "$flake#$set_.$a"
	done
	nix build -L --out-link "$link" "$@"
}

mkdir -p "$out/roots"
nix_build "$out/roots/sdk" toolchain.apple-sdk-xcode
nix_build "$out/roots/cross" "toolchain.$cross"

frameworks=
for p in libSystem libobjc corefoundation foundation security coreservices \
	coregraphics coretext quartzcore corevideo applicationservices appkit \
	cocoa coredata carbon iokit iosurface audiotoolbox openglFrameworkNox mesaNox \
	appFrameworks metalPd metalObjcPdNox; do
	frameworks="$frameworks pd.$arch.$p"
done
rm -f "$out"/roots/fw "$out"/roots/fw-*
# shellcheck disable=SC2086 # the attributes are separate words
nix_build "$out/roots/fw" $frameworks

# One SDK: the small one that compiles PureDarwin, then every framework over it.
sdk=$out/target/SDK/MacOSX.sdk
[ ! -e "$out/target" ] || chmod -R u+w "$out/target"
rm -rf "$out/target"
mkdir -p "$sdk" "$out/target/bin"
cp -a "$out/roots/sdk/Platforms/MacOSX.platform/Developer/SDKs/MacOSX.sdk/." "$sdk/"
chmod -R u+w "$sdk"
aside=$out/target/headers-aside

# merge <from> <to>: links in <to> that lead to folders are written through.
merge() {
	mkdir -p "$2"
	rsync -rlK --chmod=u+w "$1/" "$2/"
}

for root in "$out"/roots/fw "$out"/roots/fw-*; do
	for from in "$root"/System/Library/Frameworks/*.framework; do
		[ -d "$from" ] || continue
		to=$sdk/System/Library/Frameworks/${from##*/}
		# A versioned framework's Headers is a link, which cannot take the
		# place of a folder: set the folder aside and add its files after.
		if [ -L "$from/Headers" ] && [ -d "$to/Headers" ] && [ ! -L "$to/Headers" ]; then
			mv "$to/Headers" "$aside"
		fi
		merge "$from" "$to"
		if [ -d "$aside" ]; then
			rsync -rlK --ignore-existing "$aside/" "$to/Headers/"
			rm -rf "$aside"
		fi
	done
	for part in usr/include usr/lib; do
		[ ! -d "$root/$part" ] || merge "$root/$part" "$sdk/$part"
	done
	# CoreFoundation keeps its headers beside usr, not inside its framework.
	if [ -d "$root/include/CoreFoundation" ]; then
		cp --no-preserve=mode --remove-destination "$root"/include/*.h \
			"$sdk/System/Library/Frameworks/CoreFoundation.framework/Headers/"
	fi
done

# Two headers no package installs: one is in PureDarwin's source, and its
# Quartz has no umbrella header, so write one.
source=$(nix eval --raw --impure --expr "(builtins.getFlake \"$flake\").outPath")
mkdir -p "$sdk/System/Library/Frameworks/IOKit.framework/Headers/hidsystem" \
	"$sdk/System/Library/Frameworks/Quartz.framework/Headers"
cp --no-preserve=mode \
	"$source/src/Kernel/Extensions/IOHIDFamily/IOHIDSystem/IOKit/hidsystem/ev_keymap.h" \
	"$sdk/System/Library/Frameworks/IOKit.framework/Headers/hidsystem/"
printf '#import <%s>\n' AppKit/AppKit.h QuartzCore/QuartzCore.h PDFKit/PDFKit.h \
	>"$sdk/System/Library/Frameworks/Quartz.framework/Headers/Quartz.h"

# Declarations Godot needs that PureDarwin does not have yet.
compat=$(cd "$(dirname "$0")" && pwd)/puredarwin-compat
. "$compat/apply.sh"

# Stand-ins for the few functions no PureDarwin library has.
cross_bin=$out/roots/cross/bin
"$cross_bin/$triple-clang" -isysroot "$sdk" -mmacosx-version-min=11.0 -O2 \
	-c "$compat/stubs.c" -o "$out/target/stubs.o"
"$cross_bin/$triple-ar" rcs "$sdk/usr/lib/libpdcompat.a" "$out/target/stubs.o"
rm "$out/target/stubs.o"

# Godot asks OSXCross for these names.
# macOS brings these in through Cocoa; here they have to be named.
implied="-lobjc -framework CoreGraphics -framework CoreText"
for t in cc:clang c++:clang++ as:clang; do
	name=${t%:*}
	real=${t#*:}
	printf '#!/bin/sh\nexec "%s" -isysroot "%s" -Qunused-arguments "$@" %s\n' \
		"$cross_bin/$triple-$real" "$sdk" "$implied" >"$out/target/bin/$triple-$name"
	chmod +x "$out/target/bin/$triple-$name"
done
for t in ar ranlib strip lipo nm otool install_name_tool dsymutil ld; do
	ln -s "$cross_bin/$triple-$t" "$out/target/bin/$triple-$t"
done

echo "OSXCROSS_ROOT=$out"
