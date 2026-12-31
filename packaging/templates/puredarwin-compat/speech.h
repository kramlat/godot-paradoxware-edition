// AVSpeech, for Godot's text to speech. PureDarwin has no speech synthesizer.
#import <Foundation/Foundation.h>

typedef NS_ENUM(NSInteger, AVSpeechBoundary) {
	AVSpeechBoundaryImmediate,
	AVSpeechBoundaryWord,
};

extern const float AVSpeechUtteranceMinimumSpeechRate;
extern const float AVSpeechUtteranceMaximumSpeechRate;
extern const float AVSpeechUtteranceDefaultSpeechRate;

@interface AVSpeechSynthesisVoice : NSObject
+ (NSArray<AVSpeechSynthesisVoice *> *)speechVoices;
+ (AVSpeechSynthesisVoice *)voiceWithIdentifier:(NSString *)identifier;
@property (nonatomic, readonly) NSString *identifier;
@property (nonatomic, readonly) NSString *language;
@property (nonatomic, readonly) NSString *name;
@end

@interface AVSpeechUtterance : NSObject
- (instancetype)initWithString:(NSString *)string;
@property (nonatomic, readonly) NSString *speechString;
@property (nonatomic, strong) AVSpeechSynthesisVoice *voice;
@property (nonatomic) float rate;
@property (nonatomic) float pitchMultiplier;
@property (nonatomic) float volume;
@end

@class AVSpeechSynthesizer;

@protocol AVSpeechSynthesizerDelegate <NSObject>
@optional
- (void)speechSynthesizer:(AVSpeechSynthesizer *)synthesizer willSpeakRangeOfSpeechString:(NSRange)range utterance:(AVSpeechUtterance *)utterance;
- (void)speechSynthesizer:(AVSpeechSynthesizer *)synthesizer didCancelSpeechUtterance:(AVSpeechUtterance *)utterance;
- (void)speechSynthesizer:(AVSpeechSynthesizer *)synthesizer didFinishSpeechUtterance:(AVSpeechUtterance *)utterance;
@end

@interface AVSpeechSynthesizer : NSObject
@property (nonatomic, weak) id<AVSpeechSynthesizerDelegate> delegate;
@property (nonatomic, readonly, getter=isSpeaking) BOOL speaking;
@property (nonatomic, readonly, getter=isPaused) BOOL paused;
- (void)speakUtterance:(AVSpeechUtterance *)utterance;
- (BOOL)pauseSpeakingAtBoundary:(AVSpeechBoundary)boundary;
- (BOOL)continueSpeaking;
- (BOOL)stopSpeakingAtBoundary:(AVSpeechBoundary)boundary;
@end
