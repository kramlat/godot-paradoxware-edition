// Process Manager constants.
enum { kCurrentProcess = 2 };
enum {
	kProcessTransformToForegroundApplication = 1,
	kProcessTransformToBackgroundApplication = 2,
};

#ifdef __cplusplus
extern "C" {
#endif
OSStatus TransformProcessType(const ProcessSerialNumber *psn, UInt32 transformState);
#ifdef __cplusplus
}
#endif
