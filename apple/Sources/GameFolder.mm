#import "GameFolder.h"

@implementation GameFolder

+ (NSURL*)documents {
    return [NSFileManager.defaultManager URLsForDirectory:NSDocumentDirectory inDomains:NSUserDomainMask].firstObject;
}

+ (void)prepareDocuments {
    NSURL* note = [[self documents] URLByAppendingPathComponent:@"Put the Rage folder here.txt"];
    if ([NSFileManager.defaultManager fileExistsAtPath:note.path]) return;
    NSString* text = @"Copy the game folder from your own copy of RAGE (2011) here and name it \"Rage\".\n"
                     @"It should contain the game's \"base\" folder. Then open the Rage app again.\n";
    [text writeToURL:note atomically:YES encoding:NSUTF8StringEncoding error:nil];
}

+ (NSURL*)find {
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
    // Tens of gigabytes the user already has elsewhere: keep them out of iCloud backups.
    if (found) [found setResourceValue:@YES forKey:NSURLIsExcludedFromBackupKey error:nil];
    return found;
}

@end
