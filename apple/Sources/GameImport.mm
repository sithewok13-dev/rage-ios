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
    NSData* _mark;  // leads to the folder again when the drive was pulled out and put back in
    BOOL _open, _had, _again;
    std::string _root;
    rage::Installation _everything, _beginning;
    std::vector<std::string> _zips;
}

- (instancetype)initWithFolder:(NSURL*)folder {
    if ((self = [super init])) {
        _folder = folder;
        // Outside the app's own folder nothing can be read without this; elsewhere it says NO and does not matter.
        _open = [folder startAccessingSecurityScopedResource];
        _mark = [folder bookmarkDataWithOptions:0 includingResourceValuesForKeys:nil relativeToURL:nil error:nil];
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
    GameImport* const copy = [[GameImport alloc] initWithFolder:folder];
    copy->_mark = where, copy->_had = YES;
    return copy;
}

+ (NSURL*)target {
    return [GameFolder find] ?: [[GameFolder documents] URLByAppendingPathComponent:@"Rage" isDirectory:YES];
}

+ (void)forget {
    [NSUserDefaults.standardUserDefaults removeObjectForKey:kUnfinished];
    rage::removeUnfinished([self target].fileSystemRepresentation);
}

// Where the folder is now, or nothing. One that had something in it and is empty is what a drive or a computer leaves behind.
// Two threads may ask.
- (std::string)place {
    @synchronized(self) {
        const auto there = [&] {
            const rage::Reach r = self->_folder ? rage::reachOf(self->_folder.fileSystemRepresentation) : rage::Reach::Gone;
            return r == rage::Reach::There || (r == rage::Reach::Empty && !self->_had);
        };
        if (!there() && _mark) {
            BOOL old = NO;
            NSURL* const again = [NSURL URLByResolvingBookmarkData:_mark options:0 relativeToURL:nil bookmarkDataIsStale:&old error:nil];
            if (again) {
                if (_open) [_folder stopAccessingSecurityScopedResource];
                _folder = again, _open = [again startAccessingSecurityScopedResource];
            }
        }
        return there() ? std::string(_folder.fileSystemRepresentation) : std::string();
    }
}

- (uint64_t)state {
    const std::string at = [self place];
    return at.empty() ? 0 : rage::folderState(at);
}

// Its names may be anybody's, so the log gets only what kind of trouble it is.
static NSString* told(const char* what, NSString* text) {
    rage::runlog::line("In the folder that was chosen: %s", what);
    return text;
}

- (NSString*)gone {
    _outOfReach = YES;
    return told("out of reach", text(rage::app::outOfReachText()));
}

- (NSString*)look {
    _outOfReach = NO;
    if ([self place].empty()) return [self gone];
    NSString* const problem = [self lookAround];
    // It may have been pulled out just now: then everything seems to be missing.
    return [self place].empty() ? [self gone] : problem;
}

- (NSString*)lookAround {
    NSURLRelationship relation = NSURLRelationshipOther;
    [NSFileManager.defaultManager getRelationship:&relation ofDirectoryAtURL:[GameFolder documents] toItemAtURL:_folder error:nil];
    if (relation != NSURLRelationshipOther)
        return told("it is the app's own", @"This folder is already in the app's own folder, so nothing needs to be copied. To add what is missing, choose the game's folder on a drive or on your computer.");
    if (const rage::NotLoaded away = rage::notLoaded(_folder.fileSystemRepresentation);
        away.files > away.zips || (away.files && rage::findInstallation(_folder.fileSystemRepresentation).empty() && rage::findGameZips(_folder.fileSystemRepresentation).empty())) {  // others may have nothing to do with the game
        rage::runlog::line("In the folder that was chosen: %zu files are not on this device, %.0f MB", away.files, double(away.bytes) / 1e6);
        return text(rage::app::notLoadedText(away.files, away.bytes));
    }
    _zips.clear(), _useless.clear();
    _root = rage::findInstallation(_folder.fileSystemRepresentation);
    if (rage::isMultiplayerHalf(_folder.fileSystemRepresentation) || (_root.empty() && rage::isInsideInstallation(_folder.fileSystemRepresentation)))
        return told("one inside the game", @"This is one of the folders inside the game. Please choose the one around it. Steam calls it “RAGE”.");
    if (_root.empty()) _zips = rage::findGameZips(_folder.fileSystemRepresentation, &_useless);
    if (!_zips.empty() || !_root.empty()) _had = YES;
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
    // The old ones stay until the new ones are complete, so both take room.
    if (const size_t damaged = rage::markDamaged(_root, _everything, target.fileSystemRepresentation)) rage::runlog::line("Of the game on this device %zu files are damaged", damaged);
    rage::markDamaged(_root, _beginning, target.fileSystemRepresentation);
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
- (NSUInteger)zips { return _zips.size(); }

// Which places are in there is only known once it is unpacked.
- (void)lookIntoZips {
    _all = _files = 0, _languages.clear(), _noPictures = NO, _missing = _partly = @[];
    _everything = _beginning = rage::Installation();
    NSURL* const target = [GameImport target];
    if (!_useless.empty()) rage::runlog::line("In the folder that was chosen: %zu other zips cannot be used", _useless.size());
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

// For the check in the simulator: seconds for each piece; three if it only says YES.
static void dawdle() {
    static const double seconds = [] {
        NSUserDefaults* const args = NSUserDefaults.standardUserDefaults;
        const double says = [args stringForKey:@"RageTestSlow"].doubleValue;
        return says > 0 ? says : [args boolForKey:@"RageTestSlow"] ? 3.0 : 0.0;
    }();
    if (seconds > 0) std::this_thread::sleep_for(std::chrono::duration<double>(seconds));
}

- (NSString*)bringZips:(BOOL (^)(uint64_t, uint64_t))progress {
    const std::string target = [GameImport target].fileSystemRepresentation;
    std::vector<uint64_t> sizes;
    uint64_t total = 0, before = 0;
    NSString* problem = nil;  // of the first: one that is no good does not keep the others back
    for (const std::string& path : _zips) sizes.push_back(rage::lookIntoZip(path, target).bytes), total += sizes.back();
    for (size_t i = 0; i < _zips.size(); ++i) {
        std::string error;
        const uint64_t size = sizes[i], had = before;
        if (!rage::unpackGameZip(_zips[i], target, error, [&](float share) {
            dawdle();
            return bool(progress(had + uint64_t(double(share) * double(size)), total));
            })) {
            problem = problem ?: text("the zip file: " + error);
            if (rage::app::copyEnd(error, true) != rage::app::CopyEnd::DamagedZip) return problem;
        }
        before += size;
    }
    return problem;
}

- (NSString*)bring:(BOOL (^)(uint64_t, uint64_t))progress {
    if (_mark) [NSUserDefaults.standardUserDefaults setObject:_mark forKey:kUnfinished];
    _outOfReach = NO;
    const std::string target = [GameImport target].fileSystemRepresentation;
    const uint64_t all = [self leftBelow:target];
    // While the phone was locked or another app open, the drive or the network let go of the file. If they are still there it
    // goes on by itself: always once, and again for as long as that brings more.
    for (uint64_t before = all;;) {
        NSString* const problem = _zips.empty() ? [self bringFiles:progress of:all] : [self bringZips:progress];
        [GameFolder find];  // keeps it out of backups
        if (!problem) {
            [GameImport forget];
            return nil;
        }
        _outOfReach = [self place].empty();
        const uint64_t left = [self leftBelow:target];
        if (_outOfReach || rage::app::copyEnd(problem.UTF8String, true) != rage::app::CopyEnd::Unreadable || (_again && left >= before)) {
            _again = NO;
            return problem;
        }
        rage::runlog::line("Copying the game: it broke off, and goes on: %s", problem.UTF8String);
        _again = YES, before = left;
    }
}

- (uint64_t)leftBelow:(const std::string&)target {
    if (_zips.empty()) {
        rage::Installation& what = _onlyFirst ? _beginning : _everything;
        rage::markDamaged(_root, what, target);  // those that were brought are good now
        return what.bytesLeft(target);
    }
    uint64_t sum = 0;
    for (const std::string& path : _zips) sum += rage::lookIntoZip(path, target).left;
    return sum;
}

// `left` is what there was to do before the first time.
- (NSString*)bringFiles:(BOOL (^)(uint64_t, uint64_t))progress of:(uint64_t)left {
    const rage::Installation& what = _onlyFirst ? _beginning : _everything;
    const std::string target = [GameImport target].fileSystemRepresentation;
    const uint64_t total = what.bytes();
    std::string error;
    // For the check in the simulator, as if the drive were pulled out half way.
    if ([NSUserDefaults.standardUserDefaults boolForKey:@"RageTestBreak"]) {
        rage::Installation half = what;
        half.files.resize(half.files.size() / 2);
        if (rage::copyInstallation(_root, half, target, error)) error = "virtualtextures/a_file.pages cannot be read to its end";
        return text(error);
    }
    // Its share counts what was there before as done.
    const bool done = rage::copyInstallation(_root, what, target, error, [&](float share) {
        dawdle();
        const double bytes = double(share) * double(total) - double(total - left);
        return bool(progress(uint64_t(std::clamp(bytes, 0.0, double(left))), left));
    });
    return done ? nil : text(error);
}

@end
