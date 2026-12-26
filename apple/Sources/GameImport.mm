#import "GameImport.h"

#import "GameFolder.h"

#include <algorithm>

#include "engine/formats/installation.h"

static NSString* const kUnfinished = @"RageUnfinishedCopy";

static NSString* text(const std::string& s) { return [NSString stringWithUTF8String:s.c_str()] ?: @"?"; }

@implementation GameImport {
    NSURL* _folder;
    BOOL _open;
    std::string _root;
    rage::Installation _everything, _beginning;
}

- (instancetype)initWithFolder:(NSURL*)folder {
    if ((self = [super init])) {
        _folder = folder;
        // Outside the app's own folder nothing can be read without this; elsewhere it says NO and does not matter.
        _open = [folder startAccessingSecurityScopedResource];
    }
    return self;
}

- (void)dealloc {
    if (_open) [_folder stopAccessingSecurityScopedResource];
}

+ (GameImport*)unfinished {
    NSData* where = [NSUserDefaults.standardUserDefaults dataForKey:kUnfinished];
    if (!where) return nil;
    BOOL old = NO;
    NSURL* folder = [NSURL URLByResolvingBookmarkData:where options:0 relativeToURL:nil bookmarkDataIsStale:&old error:nil];
    return [[GameImport alloc] initWithFolder:folder];
}

+ (void)forget {
    [NSUserDefaults.standardUserDefaults removeObjectForKey:kUnfinished];
}

- (NSURL*)target {
    return [GameFolder find] ?: [[GameFolder documents] URLByAppendingPathComponent:@"Rage" isDirectory:YES];
}

- (NSString*)look {
    if (!_folder) return @"The folder cannot be reached any more. If it is on a drive, connect it and choose it again.";
    NSURLRelationship relation = NSURLRelationshipOther;
    [NSFileManager.defaultManager getRelationship:&relation ofDirectoryAtURL:[GameFolder documents] toItemAtURL:_folder error:nil];
    if (relation != NSURLRelationshipOther)
        return @"This folder already is in the app's own folder, so nothing has to be copied. In the Files app, name the one that holds “base” “Rage”.";
    _root = rage::findInstallation(_folder.fileSystemRepresentation);
    if (_root.empty()) return @"The game is not in this folder, or it cannot be read. Choose the one that contains the folder “base”; Steam calls it “RAGE”.";
    std::string error;
    if (!rage::readInstallation(_root, {}, _everything, error)) return text(error);
    // Levels are in folders by the part of the world. In a game without the first one there is only everything.
    if (!rage::readInstallation(_root, {"english", {"wasteland1/"}}, _beginning, error)) _beginning = _everything;
    NSURL* target = [self target];
    _all = _everything.bytesLeft(target.fileSystemRepresentation), _first = _beginning.bytesLeft(target.fileSystemRepresentation);
    NSNumber* room = nil;
    [[GameFolder documents] getResourceValue:&room forKey:NSURLVolumeAvailableCapacityKey error:nil];
    _room = room.unsignedLongLongValue;
    NSMutableArray<NSString*>* names = [NSMutableArray array];
    for (const std::string& f : _everything.missing()) [names addObject:text(f)];
    _missing = names.count ? [names componentsJoinedByString:@"\n"] : nil;
    return nil;
}

- (NSString*)bring:(BOOL (^)(uint64_t, uint64_t))progress {
    NSData* where = [_folder bookmarkDataWithOptions:0 includingResourceValuesForKeys:nil relativeToURL:nil error:nil];
    if (where) [NSUserDefaults.standardUserDefaults setObject:where forKey:kUnfinished];
    const rage::Installation& what = _onlyFirst ? _beginning : _everything;
    const std::string target = [self target].fileSystemRepresentation;
    const uint64_t left = what.bytesLeft(target), total = what.bytes();
    std::string error;
    // Its share counts what was there before as done.
    const bool done = rage::copyInstallation(_root, what, target, error, [&](float share) {
        const double bytes = double(share) * double(total) - double(total - left);
        return bool(progress(uint64_t(std::clamp(bytes, 0.0, double(left))), left));
    });
    [GameFolder find];  // keeps it out of backups
    if (!done) return text(error);
    [GameImport forget];
    return nil;
}

@end
