#!/bin/sh
# Builds the export templates for one platform, with GDScript++ and Blood, into
# packaging/templates/out/<platform>-<arch>/, named as Godot expects them.
#
#   build-templates.sh linux   x86_64|x86_32|arm64|arm32
#   build-templates.sh windows x86_64|x86_32|arm64
#   build-templates.sh ios     arm64
#   build-templates.sh macos   x86_64|arm64     then  macos universal
#   build-templates.sh android arm32|arm64|x86_32|x86_64   then  android all
#   build-templates.sh web     threads|nothreads|dlink|dlink_nothreads
#   build-templates.sh puredarwin x86_64|arm64  (a macOS template, built on Linux)
#
# macOS and Android are too long for one CI job, so each architecture is built
# into packaging/templates/parts/ and the second command puts them together.
# Each needs what Godot itself needs to build for that platform.
set -eu
platform=$1
arch=$2
root=$(cd "$(dirname "$0")/../.." && pwd)
# SCons is a Windows program there and does not know the shell's /c/ paths.
! command -v cygpath >/dev/null || root=$(cygpath -m "$root")
out=$root/packaging/templates/out/$platform-$arch
parts=$root/packaging/templates/parts

"$root/tools/prepare-engine.sh"
cd "$root/engine"
export BUILD_NAME=blood
python=python3
$python -c '' 2>/dev/null || python=python

# build <platform> <arch> <debug|release> [more options]
build() {
	p=$1
	a=$2
	t=$3
	shift 3
	scons platform="$p" arch="$a" target="template_$t" module_mono_enabled=yes \
		custom_modules="$root/modules" production=yes lto=none -j"${JOBS:-4}" "$@"
}

# The optional SDKs that Godot's own builds download. Prints the option that
# uses one, saying no if it could not be fetched.
sdk() { # <option> <install script>
	if $python "misc/scripts/$2" >&2; then
		echo "$1=yes"
	else
		echo "Building without $1: $2 failed." >&2
		echo "$1=no"
	fi
}

# MoltenVK is Vulkan for Apple systems. Godot's installer takes the newest Vulkan
# SDK, where the library was not found; MoltenVK's own release, pinned here, has
# every slice in one place. Prints the option that points the build at it.
moltenvk() {
	version=v1.4.2
	sum=562a15a29bc358446a56a4091c5f7e08f604184187c1d34f712148b61ef17276
	dir=$root/engine/bin/build_deps/moltenvk
	mkdir -p "$dir" &&
		curl -fsSL -o "$dir/MoltenVK-all.tar" \
			"https://github.com/KhronosGroup/MoltenVK/releases/download/$version/MoltenVK-all.tar" &&
		echo "$sum  $dir/MoltenVK-all.tar" | shasum -a 256 -c - >&2 &&
		tar -xf "$dir/MoltenVK-all.tar" -C "$dir" &&
		echo "vulkan_sdk_path=$dir/MoltenVK/MoltenVK/static/MoltenVK.xcframework"
}

case $platform-$arch in
linux-*)
	mkdir -p "$out"
	cross=
	[ "$arch" != arm32 ] || cross="CC=arm-linux-gnueabihf-gcc CXX=arm-linux-gnueabihf-g++"
	for t in debug release; do
		# shellcheck disable=SC2086 # the options are separate words
		build linuxbsd "$arch" "$t" $cross
		cp "bin/godot.linuxbsd.template_$t.$arch.paradoxware" "$out/linux_$t.$arch"
	done
	;;
windows-*)
	mkdir -p "$out"
	options="$(sdk accesskit install_accesskit.py) $(sdk angle install_angle.py) $(sdk d3d12 install_d3d12_sdk_windows.py)"
	for t in debug release; do
		# shellcheck disable=SC2086
		build windows "$arch" "$t" $options
		for exe in bin/godot.windows.template_"$t"."$arch"*.exe; do
			case $exe in
				*console*) cp "$exe" "$out/windows_${t}_${arch}_console.exe" ;;
				*) cp "$exe" "$out/windows_${t}_${arch}.exe" ;;
			esac
		done
	done
	;;
ios-arm64)
	mkdir -p "$out"
	option=$(sdk accesskit install_accesskit.py)
	mvk=$(moltenvk)
	build ios arm64 debug "$option" "$mvk"
	build ios arm64 release "$option" "$mvk" generate_bundle=yes
	cp bin/godot_ios*.zip "$out/ios.zip"
	;;
macos-universal)
	mkdir -p "$out"
	app=bin/macos_template.app
	rm -rf "$app"
	cp -R misc/dist/macos_template.app "$app"
	mkdir -p "$app/Contents/MacOS"
	for t in debug release; do
		lipo -create "$parts"/macos-x86_64/godot."$t" "$parts"/macos-arm64/godot."$t" \
			-output "$app/Contents/MacOS/godot_macos_$t.universal"
		chmod +x "$app/Contents/MacOS/godot_macos_$t.universal"
	done
	(cd bin && zip -q -r "$out/macos.zip" macos_template.app)
	;;
macos-*)
	mkdir -p "$parts/$platform-$arch"
	mvk=$(moltenvk)
	options="$mvk $(sdk accesskit install_accesskit.py) $(sdk angle install_angle.py)"
	[ "$arch" != x86_64 ] || options="$options metal=no"
	for t in debug release; do
		# shellcheck disable=SC2086
		build macos "$arch" "$t" $options
		cp "bin/godot.macos.template_$t.$arch.paradoxware" "$parts/$platform-$arch/godot.$t"
	done
	;;
android-all)
	mkdir -p "$out"
	for part in "$parts"/android-*; do
		cp -R "$part"/. platform/android/java/lib/libs/
	done
	(cd platform/android/java && ./gradlew generateGodotMonoTemplates)
	# Gradle names the .NET APKs apart; the editor looks for the plain names.
	cp bin/android_monoDebug.apk "$out/android_debug.apk"
	cp bin/android_monoRelease.apk "$out/android_release.apk"
	cp bin/android_source.zip "$out/"
	;;
android-*)
	options="$(sdk accesskit install_accesskit.py) $(sdk swappy install_swappy_android.py)"
	rm -rf platform/android/java/lib/libs/debug platform/android/java/lib/libs/release
	for t in debug release; do
		# shellcheck disable=SC2086
		build android "$arch" "$t" $options
	done
	mkdir -p "$parts/$platform-$arch"
	cp -R platform/android/java/lib/libs/debug platform/android/java/lib/libs/release "$parts/$platform-$arch/"
	;;
web-*)
	mkdir -p "$out"
	case $arch in
	threads) options="threads=yes"; suffix= ;;
	nothreads) options="threads=no"; suffix=_nothreads ;;
	dlink) options="threads=yes dlink_enabled=yes"; suffix=_dlink ;;
	dlink_nothreads) options="threads=no dlink_enabled=yes"; suffix=_dlink_nothreads ;;
	*) echo "Unknown web kind: $arch" >&2; exit 2 ;;
	esac
	for t in debug release; do
		# Godot has no C# on the web.
		# Only this build's zip may match below.
		rm -f bin/godot.web.template_"$t".wasm32*.zip
		# shellcheck disable=SC2086
		scons platform=web target="template_$t" module_mono_enabled=no \
			custom_modules="$root/modules" production=yes lto=none -j"${JOBS:-4}" $options
		cp bin/godot.web.template_"$t".wasm32*.zip "$out/web${suffix}_$t.zip"
	done
	;;
puredarwin-x86_64 | puredarwin-arm64)
	# A macOS template that runs on PureDarwin, not on a Mac: it uses their
	# libraries. Built on Linux with Nix; see puredarwin-toolchain.sh. OpenGL,
	# ANGLE and AccessKit are not there yet, which leaves Vulkan.
	dir=${PUREDARWIN_TOOLCHAIN:-${XDG_DATA_HOME:-$HOME/.local/share}/puredarwin-toolchain}
	"$root/packaging/templates/puredarwin-toolchain.sh" "$arch" "$dir"
	export OSXCROSS_ROOT="$dir/$arch"
	mkdir -p "$out"
	app=bin/macos_template.app
	rm -rf "$app"
	cp -R misc/dist/macos_template.app "$app"
	mkdir -p "$app/Contents/MacOS"
	for t in debug release; do
		build macos "$arch" "$t" osxcross_sdk=darwin20.4 use_volk=yes opengl3=no \
			angle=no accesskit=no metal=no linkflags=-lpdcompat
		cp "bin/godot.macos.template_$t.$arch.paradoxware" "$app/Contents/MacOS/godot_macos_$t.$arch"
	done
	rm -f "$out/macos.zip"
	(cd bin && zip -q -r "$out/macos.zip" macos_template.app)
	;;
*)
	echo "Unknown platform: $platform $arch" >&2
	exit 2
	;;
esac
