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
@end
