#import "GameFolder.h"

#include "engine/formats/game_files.h"
#include "engine/formats/installation.h"
#include "engine/formats/wrong_folder.h"
#include "engine/formats/zip_unpack.h"
#include "engine/game/app/first_start.h"
#include "engine/render/run_log.h"

@implementation GameFolder

+ (NSURL*)documents {
    // For the check in the simulator, as if that were it.
    if (NSString* path = [NSUserDefaults.standardUserDefaults stringForKey:@"RageTestDocuments"]) return [NSURL fileURLWithPath:path isDirectory:YES];
    return [NSFileManager.defaultManager URLsForDirectory:NSDocumentDirectory inDomains:NSUserDomainMask].firstObject;
}

+ (void)prepareDocuments {
    NSURL* note = [[self documents] URLByAppendingPathComponent:@"Put the Rage folder here.txt"];
    if ([NSFileManager.defaultManager fileExistsAtPath:note.path]) return;
    NSString* text = @"Copy the folder of your own copy of RAGE (2011, for Windows) here. The folders \"base\"\n"
                     @"and \"virtualtextures\" must be inside it. You can also put a zip of it here: the app\n"
                     @"unpacks it. It notices when the files are here.\n";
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

+ (NSArray<NSString*>*)insteadOfTheGame {
    // Zips of ours are told about by themselves.
    std::vector<std::string> besides;
    for (NSURL* pack in [self packs]) besides.push_back(pack.lastPathComponent.lowercaseString.UTF8String ?: "");
    NSURL* const folder = [self find];
    rage::WrongFolder what;
    if (folder) what = rage::whatIsInstead(folder.fileSystemRepresentation, besides);
    if (what.kind == rage::WrongFolder::Kind::Nothing) what = rage::whatIsInstead([self documents].fileSystemRepresentation, besides);
    if (what.kind == rage::WrongFolder::Kind::Nothing) return nil;
    rage::runlog::line("Instead of the game: %s", rage::nameOf(what.kind));
    NSString* const title = [NSString stringWithUTF8String:rage::app::notHereTitle(what).c_str()];
    NSString* const text = [NSString stringWithUTF8String:rage::app::wrongFolderText(what, true).c_str()];
    return title && text ? @[ title, text ] : nil;  // the name of somebody's file may be written in any way
}

static NSString* const kUnpacked = @"RageUnpackedZips";
static NSString* const kKept = @"RageKeptZips";

// So that one that stays is not unpacked again. If it is exchanged for another, it is.
static NSString* markOf(NSURL* zip) {
    NSNumber* size = nil;
    NSDate* date = nil;
    NSURL* const fresh = [NSURL fileURLWithPath:zip.path];  // the other one remembers what it was asked before
    [fresh getResourceValue:&size forKey:NSURLFileSizeKey error:nil];
    [fresh getResourceValue:&date forKey:NSURLContentModificationDateKey error:nil];
    return [NSString stringWithFormat:@"%@ %@ %.0f", zip.lastPathComponent, size, date.timeIntervalSince1970];
}

static BOOL isIn(NSString* list, NSURL* zip) { return [[NSUserDefaults.standardUserDefaults stringArrayForKey:list] containsObject:markOf(zip)]; }

static void put(NSURL* zip, NSString* list, BOOL in) {
    NSMutableArray* const all = [([NSUserDefaults.standardUserDefaults stringArrayForKey:list] ?: @[]) mutableCopy];
    [all removeObject:markOf(zip)];
    if (in) [all addObject:markOf(zip)];
    [NSUserDefaults.standardUserDefaults setObject:all forKey:list];
}

static NSArray<NSURL*>* zipsHere() {
    NSMutableArray<NSURL*>* zips = [NSMutableArray array];
    for (const std::string& path : rage::findGameZips([GameFolder documents].fileSystemRepresentation))
        [zips addObject:[NSURL fileURLWithPath:[NSFileManager.defaultManager stringWithFileSystemRepresentation:path.c_str() length:path.size()]]];
    return zips;
}

static NSURL* unpackTo() { return [GameFolder find] ?: [[GameFolder documents] URLByAppendingPathComponent:@"Rage" isDirectory:YES]; }

static BOOL isNamedAsOurs(NSURL* zip) { return [zip.lastPathComponent.lowercaseString hasPrefix:@"rage-"]; }

+ (NSArray<NSURL*>*)packs {
    NSMutableArray<NSURL*>* packs = [NSMutableArray array];
    for (NSURL* zip in zipsHere()) {
        // Unless the game was deleted since, and the zip is there to bring it back.
        if (isIn(kUnpacked, zip) && !rage::findInstallation(unpackTo().fileSystemRepresentation).empty()) continue;
        // All of it is there, perhaps copied in another way.
        if (rage::lookIntoZip(zip.fileSystemRepresentation, unpackTo().fileSystemRepresentation).left == 0) {
            put(zip, kUnpacked, YES);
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

+ (NSString*)uselessZips {
    std::vector<rage::UselessZip> useless;
    rage::findGameZips([self documents].fileSystemRepresentation, &useless);
    return useless.empty() ? nil : [NSString stringWithUTF8String:rage::app::uselessZipsText(useless).c_str()];
}

+ (NSArray<NSURL*>*)spareZips {
    NSMutableArray<NSURL*>* spare = [NSMutableArray array];
    for (NSURL* zip in zipsHere())
        if (isIn(kUnpacked, zip) && !isIn(kKept, zip)) [spare addObject:zip];
    return spare;
}

+ (size_t)othersIn:(NSURL*)zip { return rage::lookIntoZip(zip.fileSystemRepresentation, unpackTo().fileSystemRepresentation).others; }

+ (void)keepZip:(NSURL*)zip { put(zip, kKept, YES); }

+ (BOOL)deleteZip:(NSURL*)zip progress:(void (^)(float))progress {
    if (!rage::isUnpacked(zip.fileSystemRepresentation, unpackTo().fileSystemRepresentation, [progress](float share) { return progress(share), true; })) {
        rage::runlog::line("The zip was not deleted: not all of it is here as it should be");
        return NO;
    }
    NSError* error = nil;
    const BOOL done = [NSFileManager.defaultManager removeItemAtURL:zip error:&error];
    if (done) rage::runlog::line("The zip was deleted, as the player wished");
    else rage::runlog::line("The zip was not deleted: error %ld", long(error.code));
    return done;
}

+ (NSString*)unpack:(NSURL*)pack progress:(void (^)(float))progress {
    std::string error;
    const bool done = rage::unpackGameZip(pack.fileSystemRepresentation, unpackTo().fileSystemRepresentation, error, [progress](float share) { return progress(share), true; });
    [self find];  // keeps it out of backups
    if (!done) return [NSString stringWithUTF8String:error.c_str()];
    put(pack, kUnpacked, YES), put(pack, kKept, NO);
    return nil;
}

@end
