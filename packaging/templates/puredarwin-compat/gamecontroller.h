// What SDL uses of GameController that PureDarwin does not declare yet.
@interface GCControllerButtonInput (PDCompat)
@property (nonatomic, readonly) BOOL isBoundToSystemGesture;
@end

@interface GCController (PDCompat)
@property (nonatomic, copy) void (^controllerPausedHandler)(GCController *controller);
@end
