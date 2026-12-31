// The functions Godot and SDL call that no PureDarwin library exports.
#include <CoreFoundation/CoreFoundation.h>
#include <stdbool.h>
#include <stdint.h>

// No window server query: report no windows, so screen colour picking finds none.
CFArrayRef CGWindowListCreate(uint32_t option, uint32_t relative_to_window) {
	return CFArrayCreate(kCFAllocatorDefault, NULL, 0, &kCFTypeArrayCallBacks);
}

// A real implementation.
bool OSAtomicCompareAndSwap64Barrier(int64_t old_value, int64_t new_value, volatile int64_t *value) {
	return __sync_bool_compare_and_swap(value, old_value, new_value);
}

// errSecUnimplemented: Godot then falls back to its own certificate bundle.
int32_t SecTrustCopyAnchorCertificates(CFArrayRef *anchors) {
	*anchors = NULL;
	return -4;
}

// Switching between foreground and background application does nothing.
OSStatus TransformProcessType(const ProcessSerialNumber *process, UInt32 state) {
	return 0;
}
