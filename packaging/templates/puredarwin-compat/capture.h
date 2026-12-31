// Camera configuration calls Godot's camera module makes.
@interface AVCaptureSession (PDCompat)
- (void)beginConfiguration;
- (void)commitConfiguration;
@end

@interface AVCaptureDevice (PDCompat)
- (BOOL)lockForConfiguration:(NSError **)error;
- (void)unlockForConfiguration;
@end
