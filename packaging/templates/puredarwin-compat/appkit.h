// What Godot uses of AppKit, Core Graphics and Core Animation that PureDarwin
// does not declare yet.
#import <QuartzCore/QuartzCore.h>

@protocol NSUserInterfaceItemSearching <NSObject>
@optional
- (void)searchForItemsWithSearchString:(NSString *)string resultLimit:(NSInteger)limit matchedItemHandler:(void (^)(NSArray *items))handler;
- (NSArray<NSString *> *)localizedTitlesForItem:(id)item;
- (void)performActionForItem:(id)item;
- (void)showAllHelpTopicsForSearchString:(NSString *)string;
@end

@protocol NSMenuItemValidation <NSObject>
- (BOOL)validateMenuItem:(NSMenuItem *)item;
@end

@interface NSApplication (PDCompat)
- (void)registerUserInterfaceItemSearchHandler:(id<NSUserInterfaceItemSearching>)handler;
@end

@interface NSScreen (PDCompat)
@property (nonatomic, readonly) CGDirectDisplayID CGDirectDisplayID;
@end

@interface CALayer (PDCompat)
@property (nonatomic) BOOL needsDisplayOnBoundsChange;
@end

#ifdef __cplusplus
extern "C" {
#endif
CFArrayRef CGWindowListCreate(CGWindowListOption option, CGWindowID relativeToWindow);
#ifdef __cplusplus
}
#endif
