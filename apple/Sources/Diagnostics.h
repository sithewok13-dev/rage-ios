// The log in Documents that tells what the app did and how it ended last time; see engine/render/run_log.h.
// It holds the device model, the system version, level names, timings and memory. Nothing personal, and nothing
// leaves the device unless the user shares the file.
#pragma once
#import <UIKit/UIKit.h>

@interface Diagnostics : NSObject
+ (void)start;                     // first thing in main()
+ (NSURL*)logFile;
+ (NSString*)version;              // "Version 0.1 (431), 27 Dec 2026, 3a4a8de", as built
+ (NSString*)lastEnd;              // a sentence about the previous run, or nil when this is the first
+ (BOOL)endedBadly;
+ (void)shareFrom:(UIViewController*)controller source:(UIView*)source;

+ (size_t)bytesInUse;
+ (size_t)bytesFree;               // before iOS ends the app; 0 if unknown (simulator)

@property(class, nonatomic) BOOL overlay;  // whether to show measurements while playing; remembered

+ (void)crashForTesting:(NSString*)how;  // "signal" or "exception"
@end
