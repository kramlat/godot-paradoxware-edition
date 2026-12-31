// The Core Haptics engine and player, which PureDarwin does not declare yet.
typedef NS_ENUM(NSInteger, CHHapticEngineStoppedReason) {
	CHHapticEngineStoppedReasonAudioSessionInterrupt = 1,
	CHHapticEngineStoppedReasonApplicationSuspended = 2,
	CHHapticEngineStoppedReasonIdleTimeout = 3,
	CHHapticEngineStoppedReasonNotifyWhenFinished = 4,
	CHHapticEngineStoppedReasonEngineDestroyed = 5,
	CHHapticEngineStoppedReasonGameControllerDisconnect = 6,
	CHHapticEngineStoppedReasonSystemError = -1,
};

@protocol CHHapticPatternPlayer <NSObject>
- (BOOL)startAtTime:(NSTimeInterval)time error:(NSError **)error;
- (BOOL)stopAtTime:(NSTimeInterval)time error:(NSError **)error;
- (BOOL)cancelAndReturnError:(NSError **)error;
- (BOOL)sendParameters:(NSArray *)parameters atTime:(NSTimeInterval)time error:(NSError **)error;
@end

@interface CHHapticEngine : NSObject
@property (nonatomic, copy) void (^stoppedHandler)(CHHapticEngineStoppedReason reason);
@property (nonatomic, copy) void (^resetHandler)(void);
- (BOOL)startAndReturnError:(NSError **)error;
- (void)stopWithCompletionHandler:(void (^)(NSError *error))handler;
- (id<CHHapticPatternPlayer>)createPlayerWithPattern:(CHHapticPattern *)pattern error:(NSError **)error;
@end
