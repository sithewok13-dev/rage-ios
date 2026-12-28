// Finds the user's game files in the app's Documents folder.
#pragma once
#import <Foundation/Foundation.h>

@interface GameFolder : NSObject
+ (NSURL*)documents;
// Makes sure the app's folder shows up in Files (which hides empty ones) with a note inside.
+ (void)prepareDocuments;
// The "Rage" folder (any letter case), or Documents itself if the game's "base" folder was put
// there directly. Nil when there is neither.
+ (NSURL*)find;
// What there is instead of the game, for the player; nil if nothing says so. Off the main thread.
+ (NSString*)insteadOfTheGame;
// Zip files in Documents with files of the game in them that were not unpacked yet, by name. Those named "rage-..." first.
+ (NSArray<NSURL*>*)packs;
// Unpacks one of them into the game folder. Returns what went wrong, or nil.
+ (NSString*)unpack:(NSURL*)pack progress:(void (^)(float))progress;
// Whether it is made for this app, with nothing in it but what was unpacked. Others belong to the player: they are asked.
+ (BOOL)isOurs:(NSURL*)pack;
@end
