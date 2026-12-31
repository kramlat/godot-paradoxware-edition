# Sourced by puredarwin-toolchain.sh: adds to the SDK in $sdk what Godot needs
# and PureDarwin's headers lack. $compat is this folder.

# edit <header> <sed script>: fails if nothing changed, so that a newer
# PureDarwin cannot silently leave a fix unapplied.
edit() {
	before=$(cksum <"$sdk/$1")
	sed -i "$2" "$sdk/$1"
	[ "$(cksum <"$sdk/$1")" != "$before" ] || {
		echo "puredarwin-compat: nothing to change in $1" >&2
		exit 1
	}
}

# add <header> <file in PDCompat>
add() {
	printf '\n#import <PDCompat/%s>\n' "$2" >>"$sdk/$1"
}

mkdir -p "$sdk/usr/include/PDCompat"
cp --no-preserve=mode "$compat"/*.h "$sdk/usr/include/PDCompat/"
frameworks=System/Library/Frameworks

add usr/include/Foundation/Foundation.h foundation.h
add usr/include/AppKit/AppKit.h appkit.h
add usr/include/MacTypes.h process.h
mkdir -p "$sdk/$frameworks/AVFAudio.framework/Headers"
printf '#import <PDCompat/speech.h>\n' \
	>"$sdk/$frameworks/AVFAudio.framework/Headers/AVSpeechSynthesis.h"
add $frameworks/AVFoundation.framework/Headers/AVFoundation.h speech.h
add $frameworks/AVFoundation.framework/Headers/AVFoundation.h capture.h
add $frameworks/GameController.framework/Headers/GameController.h gamecontroller.h
add $frameworks/CoreHaptics.framework/Headers/CoreHaptics.h haptics.h

# CGFloat comes with Core Foundation on macOS.
printf '\n#include <CoreFoundation/CFCGTypes.h>\n' \
	>>"$sdk/$frameworks/CoreFoundation.framework/Headers/CoreFoundation.h"
# The atomic operations are declared in a header OSAtomic.h leaves out.
printf '\n#include <libkern/OSAtomicDeprecated.h>\n' >>"$sdk/usr/include/libkern/OSAtomic.h"
edit usr/include/Foundation/NSDictionary.h \
	's/(nullable id)objectForKeyedSubscript:/(nullable ObjectType)objectForKeyedSubscript:/'
# NSEventSubtype is defined further down, so declare it first.
edit usr/include/AppKit/NSEvent.h 's/^- (short)subtype;/- (enum NSEventSubtype)subtype;/;0,/^@interface/s/^@interface/enum NSEventSubtype : short;\n\n&/'
edit usr/include/AppKit/NSBitmapImageRep.h \
	'/10.12 spellings/,/^};/{s/^enum {$//;s/^};$//;s/^ *\(NSBitmapImageFileType[A-Z0-9]*\) = \([A-Za-z0-9]*\),/static const NSBitmapImageFileType \1 = \2;/}'
