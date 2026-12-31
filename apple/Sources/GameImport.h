// Copies what is needed of the game from a folder that the player chose: a drive, a shared folder, or anywhere else
// that the Files app reaches. The folder is only read. A copy that was interrupted can go on, also after the app ended.
#pragma once
#import <Foundation/Foundation.h>

#include <string>
#include <vector>

#include "engine/formats/zip_unpack.h"

@interface GameImport : NSObject
- (instancetype)initWithFolder:(NSURL*)folder;
// The one that is not finished, or nil. Its folder may be out of reach by now: `look` tells.
+ (GameImport*)unfinished;
+ (void)forget;  // also what is left of the file it was at

// Off the main thread. What is wrong with the folder, or nil.
- (NSString*)look;
// After that: sizes in bytes of what is still to be copied, for all levels and for the first part of the story.
@property(nonatomic, readonly) uint64_t all, first, room;
@property(nonatomic, readonly) NSArray<NSString*>* missing;  // files that the folder does not have; empty at best
@property(nonatomic, readonly) NSArray<NSString*>* partly;   // of those, the ones that are there, but not to their end
@property(nonatomic, readonly) BOOL zip;                      // it is packed, and has to be unpacked all at once
@property(nonatomic, readonly) NSUInteger zips;               // in so many
@property(nonatomic, readonly) std::vector<rage::UselessZip> useless;  // beside those that can be unpacked
@property(nonatomic, readonly) BOOL noPictures;               // not one of the files with pictures is there
@property(nonatomic, readonly) std::string stray;             // the folder where they are instead
@property(nonatomic, readonly) NSUInteger files;             // that a whole game has
@property(nonatomic, readonly) double speed;  // bytes a second, as fast as the folder was read; 0: not known
@property(nonatomic, readonly) std::vector<std::string> languages;  // whose voices are there
@property(nonatomic) BOOL onlyFirst;
@property(nonatomic, readonly) BOOL outOfReach;  // its folder was, at the last look or when the copy broke off
- (uint64_t)state;  // of the folder; see rage::folderState

// Off the main thread. Returns what went wrong, or nil. `progress` gets the bytes done of those that were left, and
// stops it by NO.
- (NSString*)bring:(BOOL (^)(uint64_t done, uint64_t of))progress;
@end
