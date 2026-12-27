#import "GameImport.h"

#import "GameFolder.h"

#include <algorithm>
#include <chrono>
#include <thread>

#include "engine/formats/installation.h"
#include "engine/formats/wrong_folder.h"
#include "engine/game/app/first_start.h"
#include "engine/render/run_log.h"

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

+ (NSURL*)target {
    return [GameFolder find] ?: [[GameFolder documents] URLByAppendingPathComponent:@"Rage" isDirectory:YES];
}

+ (void)forget {
    [NSUserDefaults.standardUserDefaults removeObjectForKey:kUnfinished];
    rage::removeUnfinished([self target].fileSystemRepresentation);
}

- (NSString*)look {
    if (!_folder) return @"The app cannot reach the folder any more. Plug in the drive, or make sure that the computer is awake and in the same network. Then choose the folder again.";
    NSURLRelationship relation = NSURLRelationshipOther;
    [NSFileManager.defaultManager getRelationship:&relation ofDirectoryAtURL:[GameFolder documents] toItemAtURL:_folder error:nil];
    if (relation != NSURLRelationshipOther)
        return @"This folder already is in the app's own folder, so nothing has to be copied. To add what is missing, choose the game's folder on a drive or on your computer.";
    _root = rage::findInstallation(_folder.fileSystemRepresentation);
    if (rage::isMultiplayerHalf(_folder.fileSystemRepresentation) || (_root.empty() && rage::isInsideInstallation(_folder.fileSystemRepresentation)))
        return @"This is one of the folders inside the game. Please choose the one around it. Steam calls it “RAGE”.";
    // The one for consoles may have files of the same names.
    const rage::WrongFolder what = rage::whatIsInstead(_root.empty() ? _folder.fileSystemRepresentation : _root);
    using Kind = rage::WrongFolder::Kind;
    if (what.kind == Kind::Console || (_root.empty() && what.kind != Kind::Nothing)) {
        rage::runlog::line("In the folder that was chosen: %s", rage::nameOf(what.kind));
        return text(rage::app::wrongFolderText(what, false));
    }
    if (_root.empty())
        return @"The game is not in this folder. Please choose the one that contains the folder “base”. Steam calls it “RAGE”, and keeps it in “steamapps”, then “common”.\n\n"
               @"It has to be RAGE from 2011 for Windows; RAGE 2 is another game.";
    std::string error;
    if (!rage::readInstallation(_root, {}, _everything, error)) {
        rage::runlog::line("The game in the folder that was chosen cannot be read: %s", rage::runlog::withoutPlaces(error).c_str());
        return text(rage::app::unreadableText(_root, error, false));
    }
    if (!rage::readFirstPart(_root, "english", _beginning, error)) _beginning = _everything;
    NSURL* target = [GameImport target];
    _all = _everything.bytesLeft(target.fileSystemRepresentation), _first = _beginning.bytesLeft(target.fileSystemRepresentation);
    NSNumber* room = nil;
    [[GameFolder documents] getResourceValue:&room forKey:NSURLVolumeAvailableCapacityKey error:nil];
    _room = room.unsignedLongLongValue;
    // For the check in the simulator, as if the device were that full.
    if (NSString* bytes = [NSUserDefaults.standardUserDefaults stringForKey:@"RageTestRoom"]) _room = uint64_t(bytes.longLongValue);
    _speed = _all ? rage::readSpeed(_root, _everything, 1) : 0;
    _voices = std::count(_everything.languages.begin(), _everything.languages.end(), "english") > 0;
    NSMutableArray<NSString*>* names = [NSMutableArray array];
    for (const std::string& f : _everything.missing())
        if (f != "base/english.streamed") [names addObject:text(f)];
    _missing = names;
    NSMutableArray<NSString*>* parts = [NSMutableArray array];
    for (const std::string& f : _everything.partly()) [parts addObject:text(f)];
    _partly = parts;
    _files = _everything.files.size();
    return nil;
}

- (BOOL)firstPartHolds:(const std::vector<std::string>&)maps { return rage::holdsAll(_beginning, _everything, maps); }

- (NSString*)bring:(BOOL (^)(uint64_t, uint64_t))progress {
    NSData* where = [_folder bookmarkDataWithOptions:0 includingResourceValuesForKeys:nil relativeToURL:nil error:nil];
    if (where) [NSUserDefaults.standardUserDefaults setObject:where forKey:kUnfinished];
    const rage::Installation& what = _onlyFirst ? _beginning : _everything;
    const std::string target = [GameImport target].fileSystemRepresentation;
    const uint64_t left = what.bytesLeft(target), total = what.bytes();
    std::string error;
    // For the check in the simulator, as if the drive were pulled out half way.
    if ([NSUserDefaults.standardUserDefaults boolForKey:@"RageTestBreak"]) {
        rage::Installation half = what;
        half.files.resize(half.files.size() / 2);
        if (rage::copyInstallation(_root, half, target, error)) error = "virtualtextures/a_file.pages cannot be read to its end";
        return text(error);
    }
    const BOOL slow = [NSUserDefaults.standardUserDefaults boolForKey:@"RageTestSlow"];  // for the check in the simulator
    // Its share counts what was there before as done.
    const bool done = rage::copyInstallation(_root, what, target, error, [&](float share) {
        if (slow) std::this_thread::sleep_for(std::chrono::seconds(3));
        const double bytes = double(share) * double(total) - double(total - left);
        return bool(progress(uint64_t(std::clamp(bytes, 0.0, double(left))), left));
    });
    [GameFolder find];  // keeps it out of backups
    if (!done) return text(error);
    [GameImport forget];
    return nil;
}

@end
