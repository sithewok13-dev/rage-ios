#import "GameImport.h"

#import "GameFolder.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <thread>

#include "engine/formats/game_files.h"
#include "engine/formats/installation.h"
#include "engine/formats/wrong_folder.h"
#include "engine/formats/zip_unpack.h"
#include "engine/game/app/first_start.h"
#include "engine/render/run_log.h"

static NSString* const kUnfinished = @"RageUnfinishedCopy";

static NSString* text(const std::string& s) { return [NSString stringWithUTF8String:s.c_str()] ?: @"?"; }

@implementation GameImport {
    NSURL* _folder;
    BOOL _open;
    std::string _root;
    rage::Installation _everything, _beginning;
    std::vector<std::string> _zips;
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

- (uint64_t)state { return _folder ? rage::folderState(_folder.fileSystemRepresentation) : 0; }

// Its names may be anybody's, so the log gets only what kind of trouble it is.
static NSString* told(const char* what, NSString* text) {
    rage::runlog::line("In the folder that was chosen: %s", what);
    return text;
}

- (NSString*)look {
    if (!_folder) return @"The app cannot reach the folder anymore. Plug in the drive, or make sure that the computer is awake and on the same network. Then choose the folder again.";
    NSURLRelationship relation = NSURLRelationshipOther;
    [NSFileManager.defaultManager getRelationship:&relation ofDirectoryAtURL:[GameFolder documents] toItemAtURL:_folder error:nil];
    if (relation != NSURLRelationshipOther)
        return told("it is the app's own", @"This folder is already in the app's own folder, so nothing needs to be copied. To add what is missing, choose the game's folder on a drive or on your computer.");
    if (const rage::NotLoaded away = rage::notLoaded(_folder.fileSystemRepresentation); away.files) {
        rage::runlog::line("In the folder that was chosen: %zu files are not on this device, %.0f MB", away.files, double(away.bytes) / 1e6);
        return text(rage::app::notLoadedText(away.files, away.bytes));
    }
    _zips.clear();
    _root = rage::findInstallation(_folder.fileSystemRepresentation);
    if (rage::isMultiplayerHalf(_folder.fileSystemRepresentation) || (_root.empty() && rage::isInsideInstallation(_folder.fileSystemRepresentation)))
        return told("one inside the game", @"This is one of the folders inside the game. Please choose the one around it. Steam calls it “RAGE”.");
    if (_root.empty()) _zips = rage::findGameZips(_folder.fileSystemRepresentation);
    if (!_zips.empty()) return [self lookIntoZips], nil;
    // The one for consoles may have files of the same names.
    const rage::WrongFolder what = rage::whatIsInstead(_root.empty() ? _folder.fileSystemRepresentation : _root);
    using Kind = rage::WrongFolder::Kind;
    if (what.kind == Kind::Console || (_root.empty() && what.kind != Kind::Nothing)) {
        rage::runlog::line("In the folder that was chosen: %s", rage::nameOf(what.kind));
        return text(rage::app::wrongFolderText(what, false));
    }
    if (_root.empty())
        return told("nothing known", @"The game is not in this folder. Please choose the one that contains the folder “base”. Steam calls it “RAGE”, and keeps it in “steamapps”, then “common”.\n\n"
               @"It has to be RAGE from 2011 for Windows; RAGE 2 is another game.");
    std::string error;
    if (!rage::readInstallation(_root, {}, _everything, error)) {
        rage::runlog::line("The game in the folder that was chosen cannot be read: %s", rage::runlog::withoutPlaces(error).c_str());
        return text(rage::app::unreadableText(_root, error, false));
    }
    rage::runlog::line("In the folder that was chosen: %s", rage::summaryOf(_everything).c_str());
    if (!rage::hasStory(_everything)) return told("no place of the story", text(rage::app::otherEditionText()));
    _noPictures = !rage::hasPictures(_everything);
    _stray = _noPictures ? rage::strayPictures(_root) : std::string();
    if (!rage::readFirstPart(_root, {}, _beginning, error)) _beginning = _everything;
    NSURL* target = [GameImport target];
    _all = _everything.bytesLeft(target.fileSystemRepresentation), _first = _beginning.bytesLeft(target.fileSystemRepresentation);
    [self lookForRoom];
    _speed = _all ? rage::readSpeed(_root, _everything, 1) : 0;
    _languages = _everything.languages;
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

- (void)lookForRoom {
    NSNumber* room = nil;
    // Of a new one: the other remembers what it was asked before.
    [[NSURL fileURLWithPath:[GameFolder documents].path] getResourceValue:&room forKey:NSURLVolumeAvailableCapacityKey error:nil];
    _room = room.unsignedLongLongValue;
    // For the check in the simulator, as if the device were that full.
    if (NSString* bytes = [NSUserDefaults.standardUserDefaults stringForKey:@"RageTestRoom"]) {
        if ([bytes hasPrefix:@"/"]) bytes = [NSString stringWithContentsOfFile:bytes encoding:NSUTF8StringEncoding error:nil];  // so that it can change meanwhile
        _room = uint64_t(bytes.longLongValue);
    }
}

- (BOOL)zip { return !_zips.empty(); }

// Which places are in there is only known once it is unpacked.
- (void)lookIntoZips {
    _all = _files = 0, _languages.clear(), _noPictures = NO, _missing = _partly = @[];
    _everything = _beginning = rage::Installation();
    NSURL* const target = [GameImport target];
    bool archive = !rage::findInstallation(target.fileSystemRepresentation).empty();
    rage::Installation packed;
    for (const std::string& path : _zips) {
        const rage::GameZip z = rage::lookIntoZip(path, target.fileSystemRepresentation);
        _all += z.left, archive |= z.archive;
        _languages.insert(_languages.end(), z.languages.begin(), z.languages.end());
        rage::InstallationFile f;
        f.path = path.substr(path.rfind('/') + 1), f.size = z.bytes, f.there = true;
        packed.files.push_back(f);
        if (_speed <= 0) _speed = rage::readSpeed(path.substr(0, path.rfind('/')), packed, 1);
        rage::runlog::line("In the folder that was chosen: a zip with %zu files of the game and %zu others, %.0f MB, %.0f MB of them not here", z.files, z.others, double(z.bytes) / 1e6, double(z.left) / 1e6);
    }
    _first = _all;
    if (!archive) _missing = @[ @"base/gameresources.resources" ];
    // Those that are here already count too.
    for (const std::string& l : rage::voiceLanguages())
        if (std::error_code none; std::filesystem::exists(std::string(target.fileSystemRepresentation) + "/base/" + l + ".streamed", none)) _languages.push_back(l);
    [self lookForRoom];
}

- (NSString*)bringZips:(BOOL (^)(uint64_t, uint64_t))progress {
    const std::string target = [GameImport target].fileSystemRepresentation;
    std::vector<uint64_t> sizes;
    uint64_t total = 0, before = 0;
    const BOOL slow = [NSUserDefaults.standardUserDefaults boolForKey:@"RageTestSlow"];  // for the check in the simulator
    for (const std::string& path : _zips) sizes.push_back(rage::lookIntoZip(path, target).bytes), total += sizes.back();
    for (size_t i = 0; i < _zips.size(); ++i) {
        std::string error;
        const uint64_t size = sizes[i], had = before;
        if (!rage::unpackGameZip(_zips[i], target, error, [&](float share) {
            if (slow) std::this_thread::sleep_for(std::chrono::seconds(3));
            return bool(progress(had + uint64_t(double(share) * double(size)), total));
            })) return text("the zip file: " + error);
        before += size;
    }
    return nil;
}

- (BOOL)firstPartHolds:(const std::vector<std::string>&)maps { return rage::holdsAll(_beginning, _everything, maps); }

- (NSString*)bring:(BOOL (^)(uint64_t, uint64_t))progress {
    NSData* where = [_folder bookmarkDataWithOptions:0 includingResourceValuesForKeys:nil relativeToURL:nil error:nil];
    if (where) [NSUserDefaults.standardUserDefaults setObject:where forKey:kUnfinished];
    if (!_zips.empty()) {
        NSString* const problem = [self bringZips:progress];
        [GameFolder find];  // keeps it out of backups
        if (!problem) [GameImport forget];
        return problem;
    }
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
