// Copies what is needed of the game from a folder that the player chose: a drive, a shared folder, or anywhere else
// that the Files app reaches. The folder is only read. A copy that was interrupted can go on, also after the app ended.
#pragma once
#import <Foundation/Foundation.h>

@interface GameImport : NSObject
- (instancetype)initWithFolder:(NSURL*)folder;
// The one that is not finished, or nil. Its folder may be out of reach by now: `look` tells.
+ (GameImport*)unfinished;
+ (void)forget;

// Off the main thread. What is wrong with the folder, or nil.
- (NSString*)look;
// After that: sizes in bytes of what is still to be copied, for all levels and for the first part of the story.
@property(nonatomic, readonly) uint64_t all, first, room;
@property(nonatomic, readonly) NSString* missing;   // files that the folder does not have, one per line, or nil
@property(nonatomic) BOOL onlyFirst;

// Off the main thread. Returns what went wrong, or nil. `progress` gets the bytes done of those that were left, and
// stops it by NO.
- (NSString*)bring:(BOOL (^)(uint64_t done, uint64_t of))progress;
@end
