// The log in Documents that tells what the app did and how it ended last time; see engine/render/run_log.h.
// It holds the device model, the system version, level names, timings and memory. Nothing personal, and nothing
// leaves the device unless the user shares the file.
#pragma once
#import <UIKit/UIKit.h>

#include <string>
#include <vector>

@interface Diagnostics : NSObject
+ (void)start;                     // first thing in main()
+ (NSURL*)logFile;
+ (NSString*)version;              // "Version 0.1 (431), 27 Dec 2026, 3a4a8de", as built
+ (NSString*)lastEnd;              // a sentence about the previous run, or nil when this is the first
+ (BOOL)endedBadly;
+ (std::vector<std::string>)doingsThen;  // of the last half minute before a bad end
+ (NSString*)about;                // version, device model, iOS, memory
+ (std::string)log;                // what is in the file, whether it is text or not; empty if it cannot be read
// Lets the player choose where a file with this text goes.
+ (void)share:(NSString*)text from:(UIViewController*)controller source:(UIView*)source;

+ (size_t)bytesInUse;
+ (size_t)bytesFree;               // before iOS ends the app; 0 if unknown (simulator)

@property(class, nonatomic) BOOL overlay;  // whether to show measurements while playing; remembered

+ (void)crashForTesting:(NSString*)how;  // "signal" or "exception"
@end
