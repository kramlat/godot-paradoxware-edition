// What Godot uses of Foundation that PureDarwin does not declare yet.
extern NSURLResourceKey const NSURLVolumeURLKey;
extern NSURLResourceKey const NSURLIsSystemImmutableKey;
extern NSURLResourceKey const NSURLVolumeSupportsCaseSensitiveNamesKey;

@interface NSURL (PDCompat)
@property (nonatomic, readonly) NSURL *URLByStandardizingPath;
@property (nonatomic, readonly) NSURL *URLByResolvingSymlinksInPath;
+ (instancetype)URLByResolvingBookmarkData:(NSData *)data options:(NSURLBookmarkResolutionOptions)options relativeToURL:(NSURL *)url bookmarkDataIsStale:(BOOL *)stale error:(NSError **)error;
- (NSData *)bookmarkDataWithOptions:(NSURLBookmarkCreationOptions)options includingResourceValuesForKeys:(NSArray *)keys relativeToURL:(NSURL *)url error:(NSError **)error;
- (BOOL)startAccessingSecurityScopedResource;
- (void)stopAccessingSecurityScopedResource;
@end
