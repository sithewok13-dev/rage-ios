#import "GameFolder.h"

#include "engine/formats/game_files.h"
#include "engine/formats/installation.h"
#include "engine/formats/wrong_folder.h"
#include "engine/formats/zip_unpack.h"
#include "engine/game/app/first_start.h"
#include "engine/render/run_log.h"

@implementation GameFolder

+ (NSURL*)documents {
    return [NSFileManager.defaultManager URLsForDirectory:NSDocumentDirectory inDomains:NSUserDomainMask].firstObject;
}

+ (void)prepareDocuments {
    NSURL* note = [[self documents] URLByAppendingPathComponent:@"Put the Rage folder here.txt"];
    if ([NSFileManager.defaultManager fileExistsAtPath:note.path]) return;
    NSString* text = @"Copy the folder of your own copy of RAGE (2011, for Windows) here. The folders \"base\"\n"
                     @"and \"virtualtextures\" must be inside it. A zip of it can be put here as it is: the app\n"
                     @"unpacks it. It sees by itself when the files are there.\n";
    [text writeToURL:note atomically:YES encoding:NSUTF8StringEncoding error:nil];
}

// Who copies by hand may have put it one folder deeper, or left it its own name.
static NSURL* inside(NSURL* folder) {
    const std::string game = rage::findInstallation(folder.fileSystemRepresentation);
    NSString* path = game.empty() ? nil : [NSFileManager.defaultManager stringWithFileSystemRepresentation:game.c_str() length:game.size()];
    return path ? [NSURL fileURLWithPath:path isDirectory:YES] : nil;
}

+ (NSURL*)find {
    // For the check in the simulator: a made-up game, where it lies.
    if (NSString* path = [NSUserDefaults.standardUserDefaults stringForKey:@"RageTestGame"]) {
        NSURL* there = [NSURL fileURLWithPath:path isDirectory:YES];
        return inside(there) ?: there;
    }
    NSURL* docs = [self documents];
    NSArray<NSURL*>* entries = [NSFileManager.defaultManager contentsOfDirectoryAtURL:docs
                                                           includingPropertiesForKeys:@[ NSURLIsDirectoryKey ]
                                                                              options:NSDirectoryEnumerationSkipsHiddenFiles
                                                                                error:nil];
    NSURL* found = nil;
    for (NSURL* u in entries) {
        NSNumber* dir = nil;
        [u getResourceValue:&dir forKey:NSURLIsDirectoryKey error:nil];
        if (!dir.boolValue) continue;
        if ([u.lastPathComponent caseInsensitiveCompare:@"Rage"] == NSOrderedSame) {
            found = u;
            break;
        }
        if ([u.lastPathComponent caseInsensitiveCompare:@"base"] == NSOrderedSame) found = docs;
    }
    // A folder of that name may be left over from another try, and the game lie beside it.
    found = (found ? inside(found) : nil) ?: inside(docs) ?: found;
    // Tens of gigabytes the user already has elsewhere: keep them out of iCloud backups.
    if (found) [found setResourceValue:@YES forKey:NSURLIsExcludedFromBackupKey error:nil];
    return found;
}

+ (NSString*)insteadOfTheGame {
    // Zips of ours are told about by themselves.
    std::vector<std::string> besides;
    for (NSURL* pack in [self packs]) besides.push_back(pack.lastPathComponent.lowercaseString.UTF8String ?: "");
    NSURL* const folder = [self find];
    rage::WrongFolder what;
    if (folder) what = rage::whatIsInstead(folder.fileSystemRepresentation, besides);
    if (what.kind == rage::WrongFolder::Kind::Nothing) what = rage::whatIsInstead([self documents].fileSystemRepresentation, besides);
    if (what.kind == rage::WrongFolder::Kind::Nothing) return nil;
    rage::runlog::line("Instead of the game: %s", rage::nameOf(what.kind));
    return [NSString stringWithUTF8String:rage::app::wrongFolderText(what, true).c_str()];
}

static NSString* const kUnpacked = @"RageUnpackedZips";

// So that one that stays is not unpacked again. If it is exchanged for another, it is.
static NSString* markOf(NSURL* zip) {
    NSNumber* size = nil;
    NSDate* date = nil;
    NSURL* const fresh = [NSURL fileURLWithPath:zip.path];  // the other one remembers what it was asked before
    [fresh getResourceValue:&size forKey:NSURLFileSizeKey error:nil];
    [fresh getResourceValue:&date forKey:NSURLContentModificationDateKey error:nil];
    return [NSString stringWithFormat:@"%@ %@ %.0f", zip.lastPathComponent, size, date.timeIntervalSince1970];
}

static void remember(NSURL* zip) {
    NSArray* const known = [NSUserDefaults.standardUserDefaults stringArrayForKey:kUnpacked] ?: @[];
    if (![known containsObject:markOf(zip)]) [NSUserDefaults.standardUserDefaults setObject:[known arrayByAddingObject:markOf(zip)] forKey:kUnpacked];
}

static NSURL* unpackTo() { return [GameFolder find] ?: [[GameFolder documents] URLByAppendingPathComponent:@"Rage" isDirectory:YES]; }

static BOOL isNamedAsOurs(NSURL* zip) { return [zip.lastPathComponent.lowercaseString hasPrefix:@"rage-"]; }

+ (NSArray<NSURL*>*)packs {
    NSMutableArray<NSURL*>* packs = [NSMutableArray array];
    NSArray<NSString*>* const known = [NSUserDefaults.standardUserDefaults stringArrayForKey:kUnpacked] ?: @[];
    for (const std::string& path : rage::findGameZips([self documents].fileSystemRepresentation)) {
        NSURL* const zip = [NSURL fileURLWithPath:[NSFileManager.defaultManager stringWithFileSystemRepresentation:path.c_str() length:path.size()]];
        // Unless the game was deleted since, and the zip is there to bring it back.
        if ([known containsObject:markOf(zip)] && !rage::findInstallation(unpackTo().fileSystemRepresentation).empty()) continue;
        // All of it is there, perhaps copied in another way.
        if (![self isOurs:zip] && rage::lookIntoZip(path, unpackTo().fileSystemRepresentation).left == 0) {
            remember(zip);
            continue;
        }
        [packs addObject:zip];
    }
    [packs sortUsingComparator:^(NSURL* a, NSURL* b) {
        if (isNamedAsOurs(a) != isNamedAsOurs(b)) return isNamedAsOurs(a) ? NSOrderedAscending : NSOrderedDescending;
        return [a.lastPathComponent localizedStandardCompare:b.lastPathComponent];
    }];
    return packs;
}

+ (BOOL)isOurs:(NSURL*)pack {
    return isNamedAsOurs(pack) && rage::lookIntoZip(pack.fileSystemRepresentation, unpackTo().fileSystemRepresentation).others == 0;
}

+ (NSString*)unpack:(NSURL*)pack progress:(void (^)(float))progress {
    std::string error;
    const bool done = rage::unpackGameZip(pack.fileSystemRepresentation, unpackTo().fileSystemRepresentation, error, [progress](float share) { return progress(share), true; });
    [self find];  // keeps it out of backups
    if (!done) return [NSString stringWithUTF8String:error.c_str()];
    if ([self isOurs:pack]) [NSFileManager.defaultManager removeItemAtURL:pack error:nil];
    else remember(pack);
    return nil;
}

@end
