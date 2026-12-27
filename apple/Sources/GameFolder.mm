#import "GameFolder.h"

#include "engine/formats/installation.h"
#include "engine/formats/zip_unpack.h"

@implementation GameFolder

+ (NSURL*)documents {
    return [NSFileManager.defaultManager URLsForDirectory:NSDocumentDirectory inDomains:NSUserDomainMask].firstObject;
}

+ (void)prepareDocuments {
    NSURL* note = [[self documents] URLByAppendingPathComponent:@"Put the Rage folder here.txt"];
    if ([NSFileManager.defaultManager fileExistsAtPath:note.path]) return;
    NSString* text = @"Copy the game folder from your own copy of RAGE (2011) here and name it \"Rage\".\n"
                     @"It should contain the game's \"base\" folder. Zip files named \"rage-...\" can be put\n"
                     @"here as they are; the app unpacks them. Then open the app again.\n";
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
    found = inside(found ?: docs) ?: found;
    // Tens of gigabytes the user already has elsewhere: keep them out of iCloud backups.
    if (found) [found setResourceValue:@YES forKey:NSURLIsExcludedFromBackupKey error:nil];
    return found;
}

+ (NSArray<NSURL*>*)packs {
    NSArray<NSURL*>* entries = [NSFileManager.defaultManager contentsOfDirectoryAtURL:[self documents]
                                                           includingPropertiesForKeys:nil
                                                                              options:NSDirectoryEnumerationSkipsHiddenFiles
                                                                                error:nil];
    NSMutableArray<NSURL*>* packs = [NSMutableArray array];
    for (NSURL* u in entries) {
        NSString* name = u.lastPathComponent.lowercaseString;
        if ([name hasPrefix:@"rage-"] && [name hasSuffix:@".zip"]) [packs addObject:u];
    }
    [packs sortUsingComparator:^(NSURL* a, NSURL* b) {
        return [a.lastPathComponent localizedStandardCompare:b.lastPathComponent];
    }];
    return packs;
}

+ (NSString*)unpack:(NSURL*)pack progress:(void (^)(float))progress {
    NSURL* folder = [self find] ?: [[self documents] URLByAppendingPathComponent:@"Rage" isDirectory:YES];
    std::string error;
    if (!rage::unpackStoredZip(pack.fileSystemRepresentation, folder.fileSystemRepresentation, error,
                               [progress](float done) { progress(done); }))
        return [NSString stringWithFormat:@"%@: %s.", pack.lastPathComponent, error.c_str()];
    [NSFileManager.defaultManager removeItemAtURL:pack error:nil];
    return nil;
}

@end
