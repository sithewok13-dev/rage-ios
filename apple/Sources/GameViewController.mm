#import "GameViewController.h"
#import "FilmView.h"

#import <GameController/GameController.h>
#import <MediaAccessibility/MediaAccessibility.h>
#import <MetalKit/MetalKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

#import "ArmsView.h"
#import "AppSettings.h"
#import "AudioOutput.h"
#import "ControlsView.h"
#import "Diagnostics.h"
#import "GameButtonsView.h"
#import "GameFolder.h"
#import "GameHudView.h"
#import "GameImport.h"
#import "LoadingView.h"
#import "MenuView.h"
#import "MetalRenderer.h"
#import "PanelView.h"
#import "PhoneHaptics.h"
#import "PlaySession.h"
#import "PressLog.h"
#import "TownView.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <thread>
#include <tuple>

#include "engine/core/camera.h"
#include "engine/core/memory.h"
#include "engine/formats/installation.h"
#include "engine/formats/game_files.h"
#include "engine/formats/wrong_folder.h"
#include "engine/formats/rage_level.h"
#include "engine/game/app/app_name.h"
#include "engine/game/app/doings.h"
#include "engine/game/app/feedback.h"
#include "engine/game/app/film_file.h"
#include "engine/game/app/first_start.h"
#include "engine/game/app/news.h"
#include "engine/game/app/menu_facts.h"
#include "engine/game/app/stuck.h"
#include "engine/game/play/contest.h"
#include "engine/game/race/race_part.h"
#include "engine/game/story/save_history.h"
#include "engine/render/effects.h"
#include "engine/render/frame_times.h"
#include "engine/render/page_room.h"
#include "engine/render/resolution_scaler.h"
#include "engine/render/wall_switch.h"
#include "engine/render/run_log.h"
#include "engine/render/run_report.h"
#include "engine/render/screen.h"
#include "engine/scene/level_provider.h"
#include "engine/scene/test_level.h"

using namespace rage;

namespace {

constexpr size_t kMegabyte = 1 << 20;
constexpr size_t kLowMemory = 160 * kMegabyte;     // left, below which pages are given up
constexpr bool kPagesComeBack = true;              // off: they stay few until the next level
constexpr size_t kRoomForTwo = 1400 * kMegabyte;   // needed to keep the old level while the next one loads
constexpr float kRunsFrom = 0.96f;                  // of the stick's way ahead
constexpr double kLogEvery = 30;                   // seconds
constexpr double kQuiet = 0.8;                     // seconds, see waitForPlayer

// Everything that belongs to one loaded level.
struct Level {
    std::string name;
    std::shared_ptr<GpuScene> gpu;
    TriangleBvh collision;
    SpawnPoint spawn;
    ScreenEffects glass;  // see RageScreen
    MovingPicture film, console;  // see RageEffects
    uint32_t hurt = kNone;        // the same
    MadeUpBlasts blasts;          // see RageBlasts
    uint32_t air = kNone;         // see RageAir
    CameraTuning tuning;
    std::unique_ptr<PlaySession> play;  // only for levels with a mission; the others are for looking around
    std::shared_ptr<game::Campaign> campaign;  // that the level is played in, if it is not by itself
    std::vector<std::string> missing;   // files that would make it look better
};

NSString* str(const std::string& s) {
    return [[NSString alloc] initWithBytes:s.data() length:s.size() encoding:NSUTF8StringEncoding] ?: @"(unreadable text)";
}

NSString* const kEndTold = @"RageEndTold";  // the bad end that was told last, see app::endKey
NSString* endKeyNow() { return str(app::endKey(Diagnostics.version.UTF8String, [Diagnostics lastEnd].UTF8String ?: "")); }

UIImage* imageOf(const app::AreaMap& map) {
    CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef c = CGBitmapContextCreate(const_cast<uint8_t*>(map.rgba.data()), size_t(map.width), size_t(map.height), 8, size_t(map.width) * 4, space,
                                           uint32_t(kCGImageAlphaNoneSkipLast) | uint32_t(kCGBitmapByteOrder32Big));
    CGImageRef image = c ? CGBitmapContextCreateImage(c) : nullptr;  // with a copy of the pixels
    UIImage* out = image ? [UIImage imageWithCGImage:image] : nil;
    CGImageRelease(image);
    CGContextRelease(c);
    CGColorSpaceRelease(space);
    return out;
}

// A save that the player asked for in the menu.
struct SavingTo {
    int slot = 0;
    std::shared_ptr<game::Campaign> campaign;
    std::string file, error;
    bool ok = false;
};

}  // namespace

@interface GameViewController () <MTKViewDelegate, UIDocumentPickerDelegate>
@end

@implementation GameViewController {
    MTKView* _view;
    ControlsView* _controls;
    TownView* _townView;
    PanelView* _panel;
    MenuView* _menuView;
    int _menuWaits;  // how often it was put off, see refreshMenuUnasked
    LoadingView* _loadingView;
    PhoneHaptics* _phoneHaptics;
    GameHudView* _gameHud;
    GameButtonsView* _gameButtons;
    ArmsView* _arms;
    BOOL _scoped;  // the picture is seen through a scope
    BOOL _seated, _remote;  // see HudState
    UILabel* _hud;
    UIStackView* _topButtons;
    UIStackView* _actionButtons;
    UIButton* _modeButton;
    UIButton* _upButton;
    UIButton* _downButton;
    UIButton* _thingsButton;
    NSArray<NSLayoutConstraint*>* _actionsRight;  // where the buttons for flying are, for either hand
    NSArray<NSLayoutConstraint*>* _actionsLeft;

    std::unique_ptr<MetalRenderer> _renderer;
    // For the tests in the simulator: the way out for sound over the test level, which has none of its own.
    std::unique_ptr<Mixer> _testMixer;
    AudioOutput* _testSound;
    BOOL _testSounding;
    int _testLosses;  // -1: not yet to come
    uint32_t _testHeard;
    std::unique_ptr<LevelRegistry> _registry;
    std::vector<LevelRegistry::Entry> _levels;
    NSURL* _gameFolder;
    std::shared_ptr<Level> _level;
    std::shared_ptr<game::Campaign> _campaign;  // null until the game folder was read
    CameraController _camera;
    BOOL _inTown;     // a shop, a game for money or the workbench is open
    BOOL _aimingNow;  // as the last frame showed it
    dispatch_queue_t _loader;
    dispatch_queue_t _saver;  // writes saved games, one after the other
    BOOL _loading, _panelBlocksPlay;

    app::Settings _settings;
    app::Haptics _haptics;
    app::PadKeys _padKeys;   // in the menu and on the panel
    int _slot;               // of the campaign that is played, or was last
    std::array<std::string, app::Settings::kDifficulties> _difficultyNames;
    std::vector<std::string> _languages;          // whose voices are there
    std::vector<app::MenuFacts::Place> _notHere;  // what is missing of the game on this device
    std::string _storyProblem;  // why the campaign cannot be played from the start
    std::string _mapOf;      // the level that _areaMap is of, or will be
    app::AreaMap _areaMap;   // without its pixels, which are in the image
    UIImage* _areaImage;
    BOOL _justSaved;         // from the menu
    std::shared_ptr<SavingTo> _savingTo;  // while that is being written
    app::SaveSlots _menuSlots;            // as last read for the menu

    BOOL _upHeld, _downHeld, _jumpQueued;
    BOOL _padModeWasDown, _padMenuWasDown;
    BOOL _padCrouchWasDown, _padThingsWasDown, _sprinting;
    app::PadKeys _armsKeys;   // in the quick choice
    float _weaponFor;         // how long the button for the next weapon is down; below 0: the choice has come of it
    BOOL _padAimWasDown;
    std::vector<app::MenuKey> _scripted;  // see RagePadKeys
    std::vector<std::string> _script;     // what is left of them
    float _scriptWait;
    void (^_acceptDialog)(NSString* words);  // what the button for "yes" does in front of a dialog of the system
    BOOL _padHeld;      // buttons that answered an offer do nothing else until they are let go
    BOOL _healQueued;   // from the inventory
    CFTimeInterval _savedTime;  // when "Saved" came up
    CFTimeInterval _toldNotSaved;  // when somebody was last told; 0: nothing to tell
    std::string _missingTold;   // the last list of missing files that was shown
    BOOL _usingPad;  // the last input came from a game controller

    CFTimeInterval _lastFrame, _hudTime;
    int _hudFrames;
    double _cpuMs, _fps;
    uint64_t _frames;
    double _worstMs, _worstShown;  // longest time between two frames of late
    double _time;                  // seconds of drawing, for what moves by itself
    ResolutionScaler _resolution;
    ExtraEffects _extras;
    BOOL _calm;  // less flashing, see Settings::isCalm
    WallSwitch _walls;
    CFTimeInterval _poolTime, _logTime;
    PageRoom _pageRoom;
    double _logWorst, _logFrames;
    RunReport _report;
    BOOL _reported;   // the frame before counted for it
    std::vector<std::string> _speedsBefore;  // of the time before
    BOOL _lowPower;
    FrameTimes _cpuTimes;  // without waiting for the GPU and the display
    std::string _gpuErrorTold;
    BOOL _onePassTrial, _onePassSettled, _onePassLate;
    BOOL _copying, _copyLater;  // files of the game
    BOOL _inBackground, _giveUpLater;  // later: a memory warning came in the background
    DynamicFrame _show;  // see RageEffects and RageScreen

    app::Deaths _deaths;
    game::TryOutWatch _tryWatch;  // of what is tried, see tryOut:
    BOOL _endShown;  // the panel at the end of the mission
    BOOL _endFilmed;  // the film before the names of the makers
    FilmView* _film;
    double _completeFor;
    game::HudState _preview;  // see RageHudPreview
    std::unique_ptr<game::Screen> _previewScreen;
    int _previewTaps[4];      // fire, reload, jump, use
    int _previewMore[7];      // next weapon, throw, strike, boost, handbrake, accept, decline
    game::GameInput _previewBefore;

    // Automation, driven by launch arguments; see apple/README.md.
    NSString* _uselessZips;  // those in the app's folder that cannot be used, while the game is not complete
    uint64_t _uselessState;  // of the folder, when they were seen
    NSArray<NSURL*>* _spareZips;  // what was in them is unpacked, and they take room
    size_t _othersInZips;         // files in them that are not of the game
    GameImport* _lookedAt;       // the folder that the panel is about, as long as that asks for something
    FolderWatch _watch;          // of it, or of the app's own
    dispatch_queue_t _watcher;   // reads it
    CFTimeInterval _watchTime;
    BOOL _watching;              // a look is on its way
    BOOL _wasActive;             // the app has been in front already
    std::vector<std::string> _happens;  // for the check in the simulator, see happen:
    NSString *_happened, *_pagesTold;  // the last that was said of the room for pages
    int _pagesCopied;                  // how often into larger ones
    NSString* _pagesKept;              // why there is no less room for them, the last that was said of it
    NSString* _pagesSeen;              // what the simulator's GPU reads out of them
    CFTimeInterval _warned;            // when the system wanted memory back
    float _happensIn;
    double _loadTakes;                 // so many seconds longer, for the check in the simulator
    std::vector<std::string> _inLoad;  // what comes in the middle of the first one, see meddle
    dispatch_semaphore_t _meddled;     // which waits until that is over
    NSString* _meddledWith;            // what has come of it
    int _loadsBegun;
    BOOL _loadedAway;                  // the last one was over while the app was not in front
    int _loadsLeft, _loadsWait;           // see loadAgain
    NSMutableArray<NSNumber*>* _loads;    // MB in use after each
    GCVirtualController* _virtualPad;
    BOOL _unasked;               // the menu is open, and not because the player wanted it
    app::Pause _pausedBy;        // what the menu says of that
    CFTimeInterval _quietUntil;  // the menu came unasked: a thumb may still be at work where it is now
    CFTimeInterval _checkedAt;   // when the last look at the whole folder began
    int _checks;                 // of the whole folder, that are not over: they may unpack for minutes
    std::string _filesTold;      // to the log
    uint64_t _withoutZips;  // how the folder was when the player went on without one that cannot be used; a new one counts again
    __weak GCController* _padInUse;  // the one that was used last, as there may be several
    BOOL _awake;  // the screen is kept on, see updateSleep
    BOOL _writeStatus, _wantCapture, _hudPreview, _effects, _onGlass, _blasts, _air;
    BOOL _copied;  // the version, a moment ago
    unsigned _looks;  // of watchRun
    BOOL _reportCopied;  // since the menu was opened
    std::array<bool, app::kSaveSlots> _begun;  // a game of that slot was gone on with, or begun, since the app started
    BOOL _tellEnd;       // the app ended badly the last time, and that was not told yet
    app::Doings _doings;
    std::vector<std::string> _doingsKept;  // of the last half minute of playing before the menu was opened
    double _autoWalk;
}

// ---- Setup ----------------------------------------------------------------------------------

static NSString* const kSpeeds = @"RageSpeeds";  // the lines of RunReport::levels, for a later start of the app

- (void)viewDidLoad {
    [super viewDidLoad];
    for (id line in [NSUserDefaults.standardUserDefaults arrayForKey:kSpeeds])
        if ([line isKindOfClass:NSString.class]) _speedsBefore.push_back([line UTF8String] ?: "");
    self.view.backgroundColor = UIColor.blackColor;
    _loader = dispatch_queue_create("level loader", dispatch_queue_attr_make_with_qos_class(nil, QOS_CLASS_USER_INITIATED, 0));
    _watcher = dispatch_queue_create("folder of the game", dispatch_queue_attr_make_with_qos_class(nil, QOS_CLASS_UTILITY, 0));
    _saver = dispatch_queue_create("saved games", dispatch_queue_attr_make_with_qos_class(nil, QOS_CLASS_UTILITY, 0));
    // The test puts another number there, to have a save from a newer version.
    const int asked = int([NSUserDefaults.standardUserDefaults integerForKey:@"RageBuild"]);
    game::Story::setBuild(asked > 0 ? asked : [[NSBundle.mainBundle objectForInfoDictionaryKey:@"CFBundleVersion"] intValue]);
    _registry = std::make_unique<LevelRegistry>();

    id<MTLDevice> device = MTLCreateSystemDefaultDevice();
    std::string error;
    _settings = loadAppSettings();
    [self createRenderer:device error:error];

    _view = [[MTKView alloc] initWithFrame:self.view.bounds device:device];
    _view.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    _view.colorPixelFormat = MetalRenderer::kColorFormat;
    _view.depthStencilPixelFormat = MetalRenderer::kDepthFormat;
    _view.sampleCount = MetalRenderer::kSamples;
    _view.autoResizeDrawable = NO;  // see updateResolution
#if !TARGET_OS_SIMULATOR
    if (@available(iOS 16.0, *)) _view.depthStencilStorageMode = MTLStorageModeMemoryless;  // never leaves the GPU's tiles
#endif
    [self.view addSubview:_view];

    _controls = [[ControlsView alloc] initWithFrame:self.view.bounds];
    _controls.autoresizingMask = _view.autoresizingMask;
    [self.view addSubview:_controls];
    __weak GameViewController* weak = self;
    _controls.onTouch = ^{ [weak setUsingPad:NO]; };
    _gameHud = [[GameHudView alloc] initWithFrame:self.view.bounds];
    _gameButtons = [[GameButtonsView alloc] initWithFrame:self.view.bounds];
    for (UIView* v in @[ _gameHud, _gameButtons ]) {
        v.autoresizingMask = _view.autoresizingMask;
        v.hidden = YES;
        [self.view addSubview:v];
    }
    _gameButtons.onTouch = ^{ [weak setUsingPad:NO]; };
    _gameButtons.onDrag = ^(CGPoint d) {
        GameViewController* me = weak;
        if (me) [me->_controls input].drag({float(d.x), float(d.y)});
    };
    _gameButtons.onChoose = ^{ [weak openArms]; };
    [self addHud];
    [self addButtons];
    _arms = [[ArmsView alloc] initWithFrame:self.view.bounds];
    _arms.autoresizingMask = _view.autoresizingMask;
    _arms.onChoose = ^(const std::string& weapon, const std::string& ammo) { weapon.empty() ? [weak useThing:ammo] : [weak chooseArm:weapon with:ammo]; };
    [self.view addSubview:_arms];

    _townView = [[TownView alloc] initWithFrame:self.view.bounds];
    _townView.autoresizingMask = _view.autoresizingMask;
    _townView.hidden = YES;
    _townView.onTouch = ^{ [weak setUsingPad:NO]; };
    [self.view addSubview:_townView];
    _panel = [[PanelView alloc] initWithFrame:self.view.bounds];
    _panel.autoresizingMask = _view.autoresizingMask;
    _panel.hidden = YES;
    [self.view addSubview:_panel];
    _loadingView = [[LoadingView alloc] initWithFrame:self.view.bounds];
    _menuView = [[MenuView alloc] initWithFrame:self.view.bounds];
    for (UIView* v in @[ _loadingView, _menuView ]) {
        v.autoresizingMask = _view.autoresizingMask;
        v.hidden = YES;
        [self.view addSubview:v];
    }
    _menuView.onTouch = ^{ [weak setUsingPad:NO]; };
    _menuView.onCommand = ^(const app::MenuCommand& c) { [weak obey:c]; };
    _menuView.onPage = ^{ [weak menuTurned]; };
    _film = [[FilmView alloc] initWithFrame:self.view.bounds];
    _film.autoresizingMask = _view.autoresizingMask;
    [self.view addSubview:_film];
    _phoneHaptics = [PhoneHaptics new];
    [self applySettings];

    if (!_renderer) {
        runlog::line("Metal cannot start: %s", error.c_str());
        [self showPanel:@"Cannot start" body:str(error)];
        return;
    }
    _view.delegate = self;

    NSNotificationCenter* nc = NSNotificationCenter.defaultCenter;
    [nc addObserver:self selector:@selector(memoryIsShort) name:UIApplicationDidReceiveMemoryWarningNotification object:nil];
    [nc addObserver:self selector:@selector(heatChanged) name:NSProcessInfoThermalStateDidChangeNotification object:nil];
    UIDevice.currentDevice.batteryMonitoringEnabled = YES;  // for the report on how it runs
    _lowPower = NSProcessInfo.processInfo.lowPowerModeEnabled;
    [nc addObserver:self selector:@selector(controllerCame) name:GCControllerDidConnectNotification object:nil];
    [nc addObserver:self selector:@selector(controllerCame) name:GCControllerDidBecomeCurrentNotification object:nil];
    [nc addObserver:self selector:@selector(applySettings) name:UIAccessibilityReduceMotionStatusDidChangeNotification object:nil];
    [nc addObserver:self selector:@selector(applySettings) name:UIContentSizeCategoryDidChangeNotification object:nil];
    if (@available(iOS 16.4, *)) [nc addObserver:self selector:@selector(applySettings) name:(__bridge NSString*)kMADimFlashingLightsChangedNotification object:nil];
    [nc addObserver:self selector:@selector(controllerLeft:) name:GCControllerDidDisconnectNotification object:nil];

    NSUserDefaults* args = NSUserDefaults.standardUserDefaults;
    _tellEnd = [Diagnostics endedBadly] && ![[args stringForKey:kEndTold] isEqualToString:endKeyNow()];
    _writeStatus = [args boolForKey:@"RageStatus"];
    _wantCapture = [args boolForKey:@"RageCapture"];
    _autoWalk = [args doubleForKey:@"RageWalk"];
    for (NSString* what in [[args stringForKey:@"RageTestHappens"] componentsSeparatedByString:@","]) _happens.push_back(what.UTF8String);
    _happened = _meddledWith = @"";
    _loadTakes = std::clamp([args doubleForKey:@"RageTestLoadTakes"], 0.0, 60.0);
    for (NSString* what in [[args stringForKey:@"RageTestInLoad"] componentsSeparatedByString:@","]) _inLoad.push_back(what.UTF8String);
    if (!_inLoad.empty()) _meddled = dispatch_semaphore_create(0);
    _loadsLeft = int([args integerForKey:@"RageTestLoads"]), _loads = [NSMutableArray array];
    for (NSString* key in [[args stringForKey:@"RagePadKeys"] componentsSeparatedByString:@","]) _script.push_back(key.UTF8String);
    _scriptWait = 2;
    if ([args stringForKey:@"RagePadKind"]) _usingPad = YES;
    _hudPreview = [args boolForKey:@"RageHudPreview"];
    _effects = [args boolForKey:@"RageEffects"], _onGlass = [args boolForKey:@"RageScreen"], _blasts = [args boolForKey:@"RageBlasts"], _air = [args boolForKey:@"RageAir"];
    if ([args stringForKey:@"RageTestSound"]) [self testSound];
    if (NSString* how = [args stringForKey:@"RageTestCrash"])
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 3 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{ [Diagnostics crashForTesting:how]; });
    runlog::line("GPU: %s, %s textures", device.name.UTF8String,
                 _renderer->blockFormats() == BlockFormats::BC ? "BC" : _renderer->blockFormats() == BlockFormats::ETC2 ? "ETC2" : "plain");
    if (_hudPreview) {
        _preview.clip = 12, _preview.reserve = 38, _preview.health = 72, _preview.bandages = 2, _preview.spread = 0.02f;
        _preview.objective = "What the mission asks for", _preview.prompt = "Open";
        _preview.title = "Title of the mission", _preview.text = "A message of a few lines that tells what it is all about and what to do first.";
        _preview.weapon = "Pistol", _preview.ammo = "Rounds", _preview.weapons = 2, _preview.ammoKinds = 2;
        _preview.throwable = "Grenades", _preview.throwables = 3, _preview.throwableKinds = 2, _preview.gadget = "Sentry Turret", _preview.gadgets = 1, _preview.money = 120;
        _preview.way = true, _preview.wayYaw = 0.6f, _preview.wayMeters = 340;
        NSString* scene = [args stringForKey:@"RageHudScene"];
        if ([scene isEqualToString:@"drive"]) {
            _preview.driving = _preview.stuck = true, _preview.speed = 64, _preview.boost = 0.5f, _preview.vehicleHealth = 1340, _preview.vehicleMaxHealth = 2000, _preview.vehicleWeapons = 2, _preview.vehicleAmmo = 640, _preview.vehicleWeapon = "Minigun Ammo", _preview.repairs = 1, _preview.prompt = "Get out";
            _preview.title.clear(), _preview.text.clear();
            _preview.hintTouch = "Push the stick forward to drive. Pull it back to brake. The use button (hand) gets you out.", _preview.hintPad = "[RT] drives, [LT] brakes. Steer with the left stick. [Y] gets you out.";
        } else if ([scene isEqualToString:@"hint"]) {
            // On foot. A message would have the picture to itself.
            _preview.title.clear(), _preview.text.clear();
            _preview.hintTitle = "Name of a hint", _preview.hintTouch = "The longest of the hints takes about as many words as this one: hold the button with the crosshair to aim, and press the trigger to fire what is in the hands.";
            _preview.hintPad = _preview.hintTouch;
        } else if ([scene isEqualToString:@"walk"]) {
            // The first of all, while somebody speaks.
            _preview.title.clear(), _preview.text.clear();
            _preview.hintTouch = "Your left thumb walks: put it down at the lower left and push. Your right thumb looks around.", _preview.hintPad = "The left stick walks. The right stick looks around.";
            _preview.speaker = "Somebody", _preview.subtitle = "A sentence that is long enough to need more than a single line of the picture.";
        } else if ([scene isEqualToString:@"long"]) {
            // All at once, and each as long as they get.
            _preview.text = "The game tells of a new job in as many words as this. It takes all of the lines there are.\n\nWhere to go first is said here, and whom to ask for there. Then comes what to look out for on the way, and what to bring back. Of all this only whole sentences are shown, as many as there is room for. The last one would tell who waits for it.";
            _preview.prompt = "Take something that has quite a long name";
            _preview.speaker = "Somebody", _preview.subtitle = "A sentence that is long enough to need more than a single line of the picture.";
        } else if ([scene isEqualToString:@"gun"]) {
            // At a gun that stands there: it is all he has in his hands.
            _preview.title.clear(), _preview.text.clear();
            _preview.seated = _preview.fists = true, _preview.weapon = "Overheated", _preview.ammo.clear(), _preview.weapons = _preview.ammoKinds = _preview.clip = _preview.reserve = 0;
            _preview.throwable.clear(), _preview.throwables = _preview.throwableKinds = 0, _preview.heat = 0.8f, _preview.prompt = "Leave the gun";
        } else if ([scene isEqualToString:@"offer"]) {
            _preview.offer = true, _preview.offerTitle = "Name of the job", _preview.offerGiver = "Somebody";
            _preview.offerText = "What there is to do, in a few sentences, and what it is good for. It can be longer than one line, and then it goes on in the next.";
        } else if ([scene isEqualToString:@"round"]) {
            // After a round of a show, with every line that its card can have.
            _preview.title.clear(), _preview.text.clear();
            game::Contest show;
            for (const char* name : {"Name of the first round", "Name of the second round"}) {
                show.start(name, 105, 3, 5, "");
                for (int i = 0; i < 14; ++i) show.scored();
                show.aimed(40, 31), show.prize(200), show.tick(62), show.stop();
            }
            _previewScreen = std::make_unique<game::ContestScreen>(game::roundCard(show, [](const std::string& key) { return key; }));
        } else if ([scene isEqualToString:@"rise"]) {
            _preview.dead = true, _preview.health = 0, _preview.prompt.clear(), _preview.way = false;
            _preview.title = "Defibrillator", _preview.text = "Swipe with both thumbs the way the arrows point", _preview.textPad = "Push both sticks the way the arrows point";
            _preview.rise.on = _preview.rise.arrows = true, _preview.rise.left = 1, _preview.rise.right = 2, _preview.rise.charge = 0.4f, _preview.rise.time = 0.7f;
        } else if ([scene isEqualToString:@"talk"]) {
            _preview.title.clear(), _preview.text.clear();
            _preview.speaker = "Somebody", _preview.subtitle = "A sentence that is long enough to need more than a single line of the picture.";
        }
    }

    [GameFolder prepareDocuments];
    BOOL autoStart = [args boolForKey:@"RageAutoStart"];
    [self loadLevel:nil then:^{
        if (autoStart) [self hidePanel];
        else if (NSString* film = [NSUserDefaults.standardUserDefaults stringForKey:@"RageTestFilm"]) [self hidePanel], [self playTestFilm:film];
        else [self checkFolder];
    }];
}

// The app is still starting when it asks for this one, and a film that begins then waits for the player at once.
- (void)playTestFilm:(NSString*)film {
    if (UIApplication.sharedApplication.applicationState != UIApplicationStateActive) {
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC / 10), dispatch_get_main_queue(), ^{ [self playTestFilm:film]; });
        return;
    }
    _film.shown = 60;
    [self playFilm:film.UTF8String then:^{ [self hidePanel]; }];
}

- (void)testSound {
    _testMixer = std::make_unique<Mixer>();
    _testSound = [[AudioOutput alloc] initWithMixer:_testMixer.get()];
    _testSound.ignoresSilentSwitch = YES;
    __weak GameViewController* weak = self;
    _testSound.onLost = ^(BOOL unplugged) { [weak waitForPlayer:unplugged ? app::Pause::Headphones : app::Pause::Call]; };
    _testLosses = -1;
}

- (void)setTestSounding:(BOOL)on {
    _testSounding = on;
    on ? [_testSound start] : [_testSound stop];
    if (!on || _testLosses >= 0) return;
    _testLosses = 0;
    __weak GameViewController* weak = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 6 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{ [weak loseTestSound]; });
}

- (void)loseTestSound {
    ++_testLosses, _testHeard = _testMixer->rendered();
    [_testSound pretend:[NSUserDefaults.standardUserDefaults stringForKey:@"RageTestSound"]];
}

- (void)addHud {
    _hud = [UILabel new];
    _hud.font = [UIFont monospacedDigitSystemFontOfSize:12 weight:UIFontWeightMedium];
    _hud.textColor = UIColor.whiteColor;
    _hud.numberOfLines = 0;
    _hud.shadowColor = [UIColor colorWithWhite:0 alpha:0.8];
    _hud.shadowOffset = CGSizeMake(0, 1);
    _hud.userInteractionEnabled = NO;
    _hud.accessibilityIdentifier = @"hud";
    _hud.translatesAutoresizingMaskIntoConstraints = NO;
    [self.view addSubview:_hud];
    UILayoutGuide* safe = self.view.safeAreaLayoutGuide;
    [NSLayoutConstraint activateConstraints:@[
        [_hud.leadingAnchor constraintEqualToAnchor:safe.leadingAnchor constant:12],
        [_hud.topAnchor constraintEqualToAnchor:safe.topAnchor constant:12],
    ]];
}

- (UIButton*)roundButton:(NSString*)symbol label:(NSString*)label size:(CGFloat)size {
    UIButton* b = [UIButton buttonWithType:UIButtonTypeSystem];
    b.tintColor = UIColor.whiteColor;
    b.backgroundColor = [UIColor colorWithWhite:0.1 alpha:0.45];
    b.layer.cornerRadius = size / 2;
    b.layer.borderColor = [UIColor colorWithWhite:1 alpha:0.35].CGColor;
    b.layer.borderWidth = 1;
    [b setImage:[UIImage systemImageNamed:symbol] forState:UIControlStateNormal];
    // The button does not grow with the text size of the system, so its symbol must not either.
    [b setPreferredSymbolConfiguration:[UIImageSymbolConfiguration configurationWithPointSize:17] forImageInState:UIControlStateNormal];
    b.accessibilityLabel = label;
    [b.widthAnchor constraintEqualToConstant:size].active = YES;
    [b.heightAnchor constraintEqualToConstant:size].active = YES;
    return b;
}

- (void)addButtons {
    UIButton* menu = [self roundButton:@"pause.fill" label:@"Pause" size:44];
    [menu addTarget:self action:@selector(openMenu) forControlEvents:UIControlEventTouchUpInside];
    _modeButton = [self roundButton:@"airplane" label:@"Fly" size:44];
    [_modeButton addTarget:self action:@selector(toggleMode) forControlEvents:UIControlEventTouchUpInside];
    _thingsButton = [self roundButton:@"bag.fill" label:@"Inventory" size:44];
    [_thingsButton addTarget:self action:@selector(openThings) forControlEvents:UIControlEventTouchUpInside];
    _topButtons = [[UIStackView alloc] initWithArrangedSubviews:@[ _thingsButton, _modeButton, menu ]];

    _downButton = [self roundButton:@"arrow.down" label:@"Down" size:60];
    _upButton = [self roundButton:@"arrow.up" label:@"Jump" size:60];
    for (UIButton* b in @[ _upButton, _downButton ]) {
        [b addTarget:self action:@selector(actionDown:) forControlEvents:UIControlEventTouchDown];
        [b addTarget:self action:@selector(actionUp:)
            forControlEvents:UIControlEventTouchUpInside | UIControlEventTouchUpOutside | UIControlEventTouchCancel];
    }
    _actionButtons = [[UIStackView alloc] initWithArrangedSubviews:@[ _downButton, _upButton ]];

    UILayoutGuide* safe = self.view.safeAreaLayoutGuide;
    for (UIStackView* s in @[ _topButtons, _actionButtons ]) {
        s.spacing = 14;
        s.translatesAutoresizingMaskIntoConstraints = NO;
        [self.view addSubview:s];
    }
    [_topButtons.trailingAnchor constraintEqualToAnchor:safe.trailingAnchor constant:-16].active = YES;
    _actionsRight = @[ [_actionButtons.trailingAnchor constraintEqualToAnchor:safe.trailingAnchor constant:-16] ];
    _actionsLeft = @[ [_actionButtons.leadingAnchor constraintEqualToAnchor:safe.leadingAnchor constant:16] ];
    [_topButtons.topAnchor constraintEqualToAnchor:safe.topAnchor constant:12].active = YES;
    [_actionButtons.bottomAnchor constraintEqualToAnchor:safe.bottomAnchor constant:-24].active = YES;
    [self updateControlsVisibility];
}

// How the scene, the window and the device lie, each as it says itself: for the tests, see `launch:` there.
- (NSString*)wayUp {
    UIWindow* const window = self.view.window;
    const CGRect in = window.bounds, on = window.screen.bounds, fixed = window.screen.fixedCoordinateSpace.bounds;
    return [NSString stringWithFormat:@"scene %ld, device %ld, window %.0fx%.0f, screen %.0fx%.0f, fixed %.0fx%.0f, state %ld", long(window.windowScene.interfaceOrientation), long(UIDevice.currentDevice.orientation),
                                      in.size.width, in.size.height, on.size.width, on.size.height, fixed.size.width, fixed.size.height, long(window.windowScene.activationState)];
}

// The thumbs are somewhere else on the picture then, and what they hold is not where it was.
- (void)turned {
    runlog::line("Turned round");
    [_gameButtons releaseAll];
    [_controls input].cancelAll();
    [_controls setNeedsLayout];
    _upHeld = _downHeld = NO;
}

- (UIInterfaceOrientationMask)supportedInterfaceOrientations { return UIInterfaceOrientationMaskLandscape; }
- (BOOL)prefersStatusBarHidden { return YES; }
- (BOOL)prefersHomeIndicatorAutoHidden { return YES; }
- (UIRectEdge)preferredScreenEdgesDeferringSystemGestures { return UIRectEdgeAll; }

// ---- Diagnostics ----------------------------------------------------------------------------

static NSString* const kRanBefore = @"RageRanBefore";  // the words of RunReport, for a later start of the app

static const char* deviceWord() {
    return UIDevice.currentDevice.userInterfaceIdiom == UIUserInterfaceIdiomPad ? "iPad" : "iPhone";
}

// Asks what happened, puts it into one file with the rest, and lets the player choose where that goes.
- (void)sendFeedback {
    if (self.presentedViewController) return;
    // Short, with the buttons side by side: above the keyboard of an iPhone there is little room. The menu says the rest.
    UIAlertController* ask = [UIAlertController alertControllerWithTitle:@"Send a report"
                                                                 message:@"What happened, or could be better?"
                                                          preferredStyle:UIAlertControllerStyleAlert];
    [ask addTextFieldWithConfigurationHandler:^(UITextField* field) { field.placeholder = @"In a few words"; }];
    __weak GameViewController* weak = self;
    [ask addAction:[UIAlertAction actionWithTitle:@"Cancel" style:UIAlertActionStyleCancel handler:nil]];
    void (^const next)(NSString*) = ^(NSString* words) {
        GameViewController* me = weak;
        if (!me) return;
        const std::string text = app::feedbackText([me feedbackWith:words]);
        [Diagnostics share:str(text) from:me source:me->_menuView.hidden ? me->_panel : me->_menuView];
    };
    [self ask:ask yes:@"Next" then:next];
}

// A dialog of the system with a line to write in. It knows nothing of controllers, so what "yes" does is kept for them;
// "no" only closes it.
- (void)ask:(UIAlertController*)dialog yes:(NSString*)title then:(void (^)(NSString* words))action {
    __weak UIAlertController* asked = dialog;
    UIAlertAction* yes = [UIAlertAction actionWithTitle:title style:UIAlertActionStyleDefault handler:^(UIAlertAction*) { action(asked.textFields.firstObject.text); }];
    [dialog addAction:yes];
    dialog.preferredAction = yes;
    _acceptDialog = action;
    [self presentViewController:dialog animated:YES completion:nil];
}

// A line of the player's own beside the answer to one of our questions.
- (void)addWordsTo:(const std::string&)question {
    const app::Answer* const now = appAnswers().find(question);
    if (self.presentedViewController || !now) return;
    std::string more;
    for (const app::Question& q : app::questions())
        if (q.id == question) more = q.more;
    UIAlertController* ask = [UIAlertController alertControllerWithTitle:@"Add a comment" message:str(more) preferredStyle:UIAlertControllerStyleAlert];
    NSString* const before = str(now->words);
    [ask addTextFieldWithConfigurationHandler:^(UITextField* field) {
        field.placeholder = @"In a few words";
        field.text = before;
    }];
    __weak GameViewController* weak = self;
    const std::string id = question;
    [ask addAction:[UIAlertAction actionWithTitle:@"Cancel" style:UIAlertActionStyleCancel handler:nil]];
    void (^const keep)(NSString*) = ^(NSString* words) {
        const app::Answer* const old = appAnswers().find(id);
        if (!old) return;
        app::Answers all = appAnswers();
        all.set(id, {old->answer, words.UTF8String ?: "", old->version});
        saveAppAnswers(all);
        [weak refreshMenu];
    };
    [self ask:ask yes:@"Keep" then:keep];
}

// All that is needed when something is wrong, ready to be pasted.
- (void)copyReport {
    const std::string text = app::reportText([self feedbackWith:nil]);
    UIPasteboard.generalPasteboard.string = str(text);
    if (_writeStatus) [str(text) writeToURL:[GameFolder.documents URLByAppendingPathComponent:@"report.txt"] atomically:YES encoding:NSUTF8StringEncoding error:nil];
    _reportCopied = YES;
    [self refreshMenu];
    UIAccessibilityPostNotification(UIAccessibilityAnnouncementNotification, @"Copied");
}

// Told once: neither at every start until the next good end, nor again when the same comes back.
- (NSString*)endToTell {
    if (!_tellEnd) return nil;
    [NSUserDefaults.standardUserDefaults setObject:endKeyNow() forKey:kEndTold];
    return str(app::endedText());
}

- (app::FeedbackFacts)feedbackWith:(NSString*)words {
    app::FeedbackFacts f;
    f.heat = heatName();
    f.difficulty = app::MenuFacts().difficulties[size_t(std::clamp(_settings.difficulty, 0, 3))];
    if (const std::string& named = _difficultyNames[size_t(std::clamp(_settings.difficulty, 0, 3))]; !named.empty()) f.difficulty = named;
    f.doings = [self mission] && !_menuView.hidden && !_doingsKept.empty() ? _doingsKept : runlog::doings();
    f.doingsThen = [Diagnostics doingsThen];
    f.words = words.UTF8String ?: "";
    f.about = Diagnostics.about.UTF8String;
    f.lastEnd = [Diagnostics lastEnd].UTF8String ?: "";
    f.levels = int(_levels.size());
    f.settings = _settings;
    f.answers = appAnswers().told();
    f.running = _report.words(deviceWord());
    f.speeds = _report.levels();
    f.speedsBefore = _speedsBefore;
    if (f.running.empty())  // what is wrong may have ended the app
        if (NSString* before = [NSUserDefaults.standardUserDefaults stringForKey:kRanBefore]) f.running = std::string("the time before: ") + (before.UTF8String ?: "");
    f.log = Diagnostics.log;
    if (!_level) return f;
    f.place = _level->name;
    if (_level->campaign) f.place += " (" + _level->campaign->map() + (_level->campaign->keeps() ? ", story)" : ", tried)");
    f.missing = _level->missing;
    const Vec3 at = _level->play ? _level->play->game().playerFeet() : _camera.feet();
    char where[96];
    std::snprintf(where, sizeof where, "%.0f %.0f %.0f, facing %.0f", double(at.x), double(at.y), double(at.z), double(_camera.yaw()) * 180 / M_PI);
    f.where = where;
    if (_level->play) f.next = _level->play->game().hud().objective;
    return f;
}

- (RunReport::State)runState {
    static constexpr const char* kDetails[] = {"low", "medium", "high"};
    RunReport::State s;
    s.heat = int(std::clamp<NSInteger>(NSProcessInfo.processInfo.thermalState, 0, 3));
    s.lowPower = _lowPower;
    UIDevice* device = UIDevice.currentDevice;
    s.battery = device.batteryLevel;
    s.charging = device.batteryState == UIDeviceBatteryStateCharging || device.batteryState == UIDeviceBatteryStateFull;
    s.wanted = int(_view.preferredFramesPerSecond);
    s.picture = [self pictureScale], s.chosen = _settings.pictureScale() > 0;
    s.effects = s.chosen ? 1 : _resolution.effectShare();
    s.detail = kDetails[std::clamp(int(_settings.detail), 0, 2)];
    s.memoryMost = runlog::recentPeak();
    if (const size_t left = [Diagnostics bytesFree]) s.memoryLimit = left + [Diagnostics bytesInUse];
    return s;
}

// Twice a second while something is played.
- (void)watchRun {
    const BOOL low = NSProcessInfo.processInfo.lowPowerModeEnabled;
    if (low != _lowPower) runlog::line("Low power mode: %s", low ? "on" : "off");
    _lowPower = low;
    if (_report.look([self runState])) [self tellRun:_report.part()];
    // iOS may end the app without a word, just where memory is short.
    if (++_looks % 120 == 0) [self keepSpeeds];
}

- (void)tellRun:(const std::string&)line {
    if (line.empty()) return;
    runlog::line("%s", line.c_str());
    const std::string words = _report.words(deviceWord());
    if (!words.empty()) [NSUserDefaults.standardUserDefaults setObject:str(words) forKey:kRanBefore];
    [self keepSpeeds];
}

- (void)keepSpeeds {
    NSMutableArray<NSString*>* lines = [NSMutableArray array];
    for (const std::string& l : _report.levels()) [lines addObject:str(l)];
    if (lines.count) [NSUserDefaults.standardUserDefaults setObject:lines forKey:kSpeeds];
}

static const char* heatName() {
    static const char* const names[] = {"normal", "fair", "serious", "critical"};
    const NSInteger state = NSProcessInfo.processInfo.thermalState;
    return state >= 0 && state < 4 ? names[state] : "unknown";
}

- (void)heatChanged {
    runlog::line("Heat: %s", heatName());
}

// The system says so in two ways, and in the simulator the notification alone did not come to didReceiveMemoryWarning.
- (void)didReceiveMemoryWarning {
    [super didReceiveMemoryWarning];
    [self memoryIsShort];
}

- (void)memoryIsShort {
    if (_warned > 0 && CACurrentMediaTime() - _warned < 1) return;  // the same one, told the other way
    _warned = CACurrentMediaTime();
    runlog::memoryWarning();
    [self giveUpPages:[Diagnostics bytesFree]];
}

// Everything else is needed, but with fewer pages the picture only gets less sharp.
- (void)giveUpPages:(size_t)left {
    if (!_level || !_level->gpu || !_level->gpu->streamer || !_renderer) return [self keepPages:@"there is no level with pages"];
    if (_inBackground) {
        _giveUpLater = YES;  // iOS lets nobody use the GPU there
        return [self keepPages:@"in the background, so it waits"];
    }
    const size_t now = [self bytesOfPages], wanted = _pageRoom.cut(CACurrentMediaTime(), now);
    if (!wanted) return [self keepPages:[NSString stringWithFormat:@"%zu MB are as few as can be", now / kMegabyte]];
    // Copying needs both for a moment.
    const bool keep = left == 0 || left > wanted + 48 * kMegabyte;
    _poolTime = CACurrentMediaTime();
    if (!_renderer->shrinkPages(_level->gpu, wanted, keep)) return [self keepPages:[NSString stringWithFormat:@"%zu MB cannot be made %zu", now / kMegabyte, wanted / kMegabyte]];
    _pagesKept = nil;
    _pagesTold = [NSString stringWithFormat:@"Room for pages cut from %zu to %zu MB, %@, %zu MB free before", now / kMegabyte, [self bytesOfPages] / kMegabyte,
                                            keep ? @"keeping what fits" : @"starting empty", left / kMegabyte];
    runlog::line("%s", _pagesTold.UTF8String);
}

// Once for each reason: with little memory left it is tried again and again.
- (void)keepPages:(NSString*)why {
    if ([why isEqualToString:_pagesKept]) return;
    _pagesKept = why;
    runlog::line("Room for pages not cut: %s", why.UTF8String);
}

- (size_t)bytesOfPages {
    size_t n = 0;
    if (_level && _level->gpu && _level->gpu->streamer)
        for (const PagePool& p : _level->gpu->streamer->pools()) n += p.bytes();
    return n;
}

// And back, step by step, once there is plenty of memory for a good while.
- (void)takePagesBack:(size_t)left at:(double)now {
    if (!_level || !_level->gpu || !_level->gpu->streamer || !_renderer || _inBackground) return;
    if (const size_t wanted = _pageRoom.more(now, [self bytesOfPages], left)) [self growPages:wanted free:left];
}

- (void)growPages:(size_t)wanted free:(size_t)left {
    const size_t now = [self bytesOfPages];
    const CFTimeInterval from = CACurrentMediaTime();
    __weak GameViewController* weak = self;
    if (!_renderer->growPages(_level->gpu, wanted, ^(double gpuMs) {
            runlog::line("Copying the pages took the GPU %.1f ms", gpuMs);
            dispatch_async(dispatch_get_main_queue(), ^{
                if (GameViewController* me = weak) me->_pagesCopied += 1;
            });
        })) return;
    _pagesTold = [NSString stringWithFormat:@"Room for pages back from %zu to %zu MB in %.1f ms, %zu MB free before", now / kMegabyte, [self bytesOfPages] / kMegabyte,
                                            (CACurrentMediaTime() - from) * 1000, left / kMegabyte];
    runlog::line("%s", _pagesTold.UTF8String);
}

// ---- Size of the picture --------------------------------------------------------------------

// What the player wants, or what the device manages.
- (float)pictureScale {
    const float chosen = _settings.pictureScale();
    return chosen > 0 ? chosen : _resolution.scale();
}

- (void)updateQuality {
    // Where the phone cannot keep up, less smoke as well.
    if (_renderer) {
        RenderQuality q = RenderQuality::of(EffectLevel(std::clamp(int(_settings.detail), 0, 2))).with(_settings.pictureScale() > 0 ? 1 : _resolution.effectShare()).spared(!(_extras.share() > 0), _extras.least());
        q.calm = _calm, q.extras = _extras.share(), q.brightness = _settings.brightness;
        if (UIAccessibilityIsReduceMotionEnabled()) q.sways = false;
        // What is far out of focus: only with this launch argument, not for players yet.
        static const bool focus = [NSUserDefaults.standardUserDefaults boolForKey:@"RageFocus"];
        q.focus = focus && _extras.on() && _renderer->prepareFocus();
        _renderer->setQuality(q);
    }
}

- (void)updateResolution {
    [self updateQuality];
    // Until the view is on a screen it does not know how fine that is.
    if (UIScreen* screen = self.view.window.windowScene.screen) {
        _view.contentScaleFactor = screen.nativeScale;
        [self updateFrameRate];
    }
    const CGFloat scale = _view.contentScaleFactor * CGFloat([self pictureScale]);
    const CGSize s = _view.bounds.size;
    const CGSize wanted = CGSizeMake(std::max<CGFloat>(16, std::round(s.width * scale)), std::max<CGFloat>(16, std::round(s.height * scale)));
    if (!CGSizeEqualToSize(_view.drawableSize, wanted)) _view.drawableSize = wanted;
}

- (void)updateFrameRate {
    UIScreen* screen = self.view.window.windowScene.screen;
    const int rate = _settings.frameRate(screen ? int(screen.maximumFramesPerSecond) : 60);
    if (_view.preferredFramesPerSecond == rate) return;
    _view.preferredFramesPerSecond = rate;
    _resolution.setBudget(1000.0f / float(rate));
    _walls.setBudget(1000.0f / float(rate));
    _resolution.reset();
}

- (void)viewDidLayoutSubviews {
    [super viewDidLayoutSubviews];
    [self updateResolution];
}

// ---- Settings -------------------------------------------------------------------------------

// One pass is only tried where it has not failed before. While it is on trial a note is kept, so that even a crash
// happens once at most. Another version of the app or of iOS may do better and starts afresh.
static NSString* const kOnePassFailed = @"RageOnePassFailed";
static NSString* const kOnePassTrial = @"RageOnePassTrial";
static NSString* const kNewsRead = @"RageNewsRead";  // see newsKey

static NSString* onePassVersion() {
    // The version's number is always the same; the date of the program is not.
    NSDate* built = [NSFileManager.defaultManager attributesOfItemAtPath:NSBundle.mainBundle.executablePath error:nil].fileModificationDate;
    return [NSString stringWithFormat:@"%.0f, %@", built.timeIntervalSince1970, NSProcessInfo.processInfo.operatingSystemVersionString];
}

- (void)onePassTrial:(BOOL)on {
    NSUserDefaults* kept = NSUserDefaults.standardUserDefaults;
    _onePassTrial = on;
    if (on) [kept setObject:onePassVersion() forKey:kOnePassTrial];
    else [kept removeObjectForKey:kOnePassTrial];
    [kept synchronize];  // before anything can go wrong
}

- (void)onePassFailed:(const std::string&)why {
    _onePassSettled = YES;
    runlog::line("Drawing: one pass does not work here (%s); two passes from now on", why.c_str());
    [NSUserDefaults.standardUserDefaults setObject:onePassVersion() forKey:kOnePassFailed];
    [self onePassTrial:NO];
}

- (void)createRenderer:(id<MTLDevice>)device error:(std::string&)error {
    NSUserDefaults* kept = NSUserDefaults.standardUserDefaults;
    auto passes = MetalRenderer::Passes::Try;
    NSString* const test = [kept stringForKey:@"RageTestDrawing"];
    if (test) [kept removeObjectForKey:kOnePassFailed];
    if ([test isEqualToString:@"fail"]) {
        passes = MetalRenderer::Passes::TestFail;
    } else if ([test isEqualToString:@"late"]) {
        passes = MetalRenderer::Passes::TestLate;
    } else if (_settings.twoPasses) {
        runlog::line("Drawing: two passes, as set");
        passes = MetalRenderer::Passes::Two;
    } else if ([[kept stringForKey:kOnePassFailed] isEqualToString:onePassVersion()]) {
        runlog::line("Drawing: two passes, as one did not work before");
        passes = MetalRenderer::Passes::Two;
    } else if ([[kept stringForKey:kOnePassTrial] isEqualToString:onePassVersion()]) {
        [self onePassFailed:"the app ended while it was tried"];
        passes = MetalRenderer::Passes::Two;
    }
    _onePassSettled = passes == MetalRenderer::Passes::Two;
    if (_onePassSettled) {
        _renderer = MetalRenderer::create(device, passes, error);
        return;
    }
    runlog::line("Drawing: trying one pass");
    [self onePassTrial:YES];
    if ([test isEqualToString:@"die"]) _exit(1);
    _renderer = MetalRenderer::create(device, passes, error);
    if (_renderer && _renderer->twoPasses()) [self onePassFailed:_renderer->onePassFailure()];
    else [self onePassTrial:NO];
}

// Before each frame: whether the first one with a level is known to be good or bad, and whether a later one failed.
- (void)watchOnePass:(BOOL)drawing {
    if (_onePassSettled && !_onePassLate && !_renderer->twoPasses()) {
        if (const std::string why = _renderer->onePassLateError(); !why.empty()) {
            _onePassLate = YES;
            runlog::line("Drawing: an error in one pass, after it had worked (%s); two passes from the next start on", why.c_str());
            [NSUserDefaults.standardUserDefaults setObject:onePassVersion() forKey:kOnePassFailed];
            [NSUserDefaults.standardUserDefaults synchronize];
        }
    }
    if (_onePassSettled) return;
    if (!_renderer->onePassFailure().empty()) return [self onePassFailed:_renderer->onePassFailure()];
    if (_renderer->onePassProven()) {
        _onePassSettled = YES;
        runlog::line("Drawing: one pass works");
        [self onePassTrial:NO];
    } else if (drawing && !_renderer->twoPasses() && !_onePassTrial) {
        [self onePassTrial:YES];
    }
}

// The United States and the United Kingdom, or who chose their units in the settings of the system.
static bool regionHasMiles() {
    NSString* const system = [NSLocale.currentLocale objectForKey:NSLocaleMeasurementSystem];
    return [system isEqualToString:@"U.S."] || [system isEqualToString:@"U.K."];
}

- (void)applySettings {
    NSUserDefaults* args = NSUserDefaults.standardUserDefaults;
    const BOOL left = _settings.leftHanded || ([args boolForKey:@"RageHudPreview"] && [args boolForKey:@"RageLeftHanded"]);
    _controls.leftHanded = _gameHud.leftHanded = left;
    [_gameButtons setSize:_settings.buttonSize leftHanded:left];
    _gameButtons.aimHolds = _settings.aimHolds(false), _gameButtons.crouchHolds = _settings.crouchHolds();
    _gameHud.textScale = CGFloat(_settings.textScale(float([UIFontMetrics.defaultMetrics scaledValueForValue:100] / 100)));
    _menuView.textScale = _panel.textScale = _gameHud.textScale;
    _gameHud.miles = _settings.miles(regionHasMiles());
    [NSLayoutConstraint deactivateConstraints:left ? _actionsRight : _actionsLeft];
    [NSLayoutConstraint activateConstraints:left ? _actionsLeft : _actionsRight];
    if (_level && _level->play) _level->play->apply(_settings);
    if (_renderer) _renderer->useTwoPasses(_settings.twoPasses);
    _calm = _settings.isCalm(systemWantsCalm());
    [self updateFrameRate];
    [self updateResolution];
    [self updateHud];
}

- (void)setInBackground:(BOOL)background {
    _inBackground = background;
    if (background) [self tellRun:_report.part(60)];  // the app may be ended there without another word
    if (_renderer) _renderer->setInBackground(background);
    if (!background && _giveUpLater) {
        _giveUpLater = NO;
        [self giveUpPages:[Diagnostics bytesFree]];
    }
}

- (void)setActive:(BOOL)active {
    [PressLog.shared note:active ? @"(app to the front)" : @"(app leaves the front)"];
    runlog::did(active ? "the app comes to the front" : "the app leaves the front");
    _view.paused = !active;
    [self updateResolution];
    _lastFrame = 0;
    if (!active && _level && _level->play) {
        _level->play->setPaused(true);  // drawing goes on with playing
        if (_level->campaign && _level->play->game().canLeave()) [self save], [self finishSaving];
        if (!_loading && !_hudPreview && [self uncovered]) [self openMenu], _unasked = !_menuView.hidden;  // nobody is ready the moment the app comes back
    }
    [_gameButtons releaseAll];
    [_controls input].cancelAll();
    [_controls setNeedsLayout];
    _upHeld = _downHeld = NO;
    [self updateSleep];
    // At the start the folder may have been looked at a moment before the app came to the front: once is enough.
    const BOOL justStarted = active && !_wasActive && _checkedAt > 0 && CACurrentMediaTime() - _checkedAt < 10;
    if (active) _wasActive = YES;
    // Coming back from Files: the folder may have appeared.
    if (active && !justStarted && !_panel.pressed && _panelBlocksPlay && !_loading && !_copying && _renderer && !self.presentedViewController) _lookedAt ? [self offerCopy:_lookedAt] : [self checkFolder];
}

// The screen stays on while something is played, loaded or copied, and while files may arrive. In front of a menu it goes
// dark as usual, or a phone that was put down would be empty in the morning. A controller in use does not count as a touch.
- (void)updateSleep {
    const BOOL lacks = _lookedAt || _levels.empty() || !_notHere.empty();
    const BOOL idle = _menuView && !_menuView.hidden && !_loading && !_copying && _checks == 0 && !(_panelBlocksPlay && lacks) && !_usingPad;
    _awake = !_view.paused && !idle;
    if (UIApplication.sharedApplication.idleTimerDisabled != _awake) UIApplication.sharedApplication.idleTimerDisabled = _awake;
}

// The app's own folder, as it is now.
static uint64_t ownState(uint64_t* bytes) {
    NSString* const test = [NSUserDefaults.standardUserDefaults stringForKey:@"RageTestGame"];
    return rage::folderState((test ? [NSURL fileURLWithPath:test] : GameFolder.documents).fileSystemRepresentation, bytes);
}

// While the game is not here, or not all of it: somebody may be copying it, by cable or in the Files app, or be mending what
// the panel told about. Once nothing changes any more, the app looks again by itself.
- (void)watchFolder {
    const BOOL lacks = _lookedAt || _levels.empty() || !_notHere.empty();
    if (!lacks || _watching || _checks > 0 || !_panelBlocksPlay || _loading || _copying || !_renderer || _view.paused || self.presentedViewController || _panel.pressed) return;
    // The check in the simulator exchanges the files itself, and presses the buttons.
    NSUserDefaults* const args = NSUserDefaults.standardUserDefaults;
    if (([args stringForKey:@"RageTestFolder"] || [args stringForKey:@"RageTestGame"]) && ![args boolForKey:@"RageTestWatch"]) return;
    _watching = YES;
    GameImport* const about = _lookedAt;
    __weak GameViewController* weak = self;
    dispatch_async(_watcher, ^{
        uint64_t bytes = 0;
        const uint64_t state = about ? about.state : ownState(&bytes);
        dispatch_async(dispatch_get_main_queue(), ^{
            GameViewController* me = weak;
            if (!me) return;
            me->_watching = NO;
            if (me->_loading || me->_copying || me->_checks > 0 || !me->_panelBlocksPlay || me->_lookedAt != about || me->_panel.pressed) return;
            if (me->_watch.settled(state)) return about ? [me offerCopy:about] : [me checkFolder];
            if (me->_watch.moving() && !about && !me->_panel.hidden) [me->_panel setTitle:@"Files are arriving" body:str(app::arrivingText(bytes))];
        });
    });
}

// ---- Levels ---------------------------------------------------------------------------------

// Nothing is in front of the game.
- (BOOL)uncovered {
    return _panel.hidden && _menuView.hidden && _loadingView.hidden && _film.hidden;
}

- (void)showPanel:(NSString*)title body:(NSString*)body {
    [self closeMenu];
    _loadingView.hidden = YES;
    runlog::did("the app says \"" + std::string(title.UTF8String ?: "") + "\"");
    if (_panel.hidden) _padKeys.hold();
    [_panel setTitle:title body:body];
    [_panel removeButtons];
    _panel.hidden = NO;
    [_panel showTop];
    [self updateControlsVisibility];
}

- (void)showLoading {
    [self closeMenu];
    _panel.hidden = YES;
    _loadingView.hidden = NO;
    [self updateControlsVisibility];
}

- (void)hidePanel {
    _panel.hidden = _loadingView.hidden = YES;
    [self closeMenu];
    _panelBlocksPlay = _tellEnd = NO;
    // What is held now was for what was in front.
    _padHeld = _padCrouchWasDown = _padMenuWasDown = _padThingsWasDown = _padModeWasDown = YES, _weaponFor = -1;
    [self updateControlsVisibility];
}

// Looks for the game folder off the main thread and shows whichever panel fits.
- (void)checkFolder {
    _panelBlocksPlay = YES, _lookedAt = nil, ++_checks;
    _checkedAt = CACurrentMediaTime();
    _watch.restart();
    LevelRegistry* registry = _registry.get();
    if ([self ownGame]) {
        // From the menu of a level that is played: it goes on where it is, in its own slot.
        if (_level->play->game().canLeave()) [self save], [self finishSaving];
    } else if (const int latest = app::latestSlot(app::readSlots([self saveFolder]), [self lastSlot]); latest >= 0) {
        _slot = latest;
    }
    const std::string saveFile = app::slotFile([self saveFolder], _slot);
    const uint64_t wentOnAt = _withoutZips;
    const std::string language = [self language];
    dispatch_async(_loader, ^{
        // What changes from here on may not be seen below, so it is looked at again.
        const uint64_t before = ownState(nullptr);
        const BOOL withoutZips = wentOnAt && wentOnAt == before;
        if (NSString* problem = withoutZips ? nil : [self unpackPacks]) {
            const uint64_t after = ownState(nullptr);  // the others are unpacked by now
            dispatch_async(dispatch_get_main_queue(), ^{
                --self->_checks;
                self->_watch = FolderWatch(before);
                __weak GameViewController* weak = self;
                [self showPanel:@"Could not unpack a zip" body:problem];
                [self->_panel addButton:@"Try again" primary:YES action:^{ [weak checkFolder]; }];
                // The game may be there without it, or the zip still be on its way.
                [self->_panel addButton:@"Continue without it" primary:NO action:^{
                    GameViewController* me = weak;
                    if (!me) return;
                    me->_withoutZips = after;
                    [me checkFolder];
                }];
                [self->_panel addButton:@"Explore the test level" primary:NO action:^{ [weak playTestLevel]; }];
            });
            return;
        }
        const uint64_t state = ownState(nullptr);
        NSURL* folder = [GameFolder find];
        NSArray<NSURL*>* const spare = [GameFolder spareZips];
        NSString* const useless = withoutZips ? nil : [GameFolder uselessZips];
        size_t others = 0;
        for (NSURL* zip in spare) others += [GameFolder othersIn:zip];
        std::string note;
        std::vector<LevelRegistry::Entry> levels;
        std::shared_ptr<game::Campaign> campaign;
        if (folder) levels = registry->list(folder.fileSystemRepresentation, &note);
        if (!levels.empty()) {
            campaign = std::make_shared<game::Campaign>();
            std::string error;
            if (!campaign->open(folder.fileSystemRepresentation, saveFile, error)) {
                runlog::line("No campaign: %s", error.c_str());
                campaign = nullptr;
            }
        }
        if (campaign) campaign->setLanguage(language);
        std::string storyProblem;
        std::vector<app::MenuFacts::Place> notHere;
        rage::Installation here;
        if (std::string error; campaign && rage::readInstallation(folder.fileSystemRepresentation, {}, here, error)) {
            notHere = app::missingPlaces(here);
            const std::string files = rage::summaryOf(here);
            dispatch_async(dispatch_get_main_queue(), ^{
                if (files != self->_filesTold) runlog::line("The game on this device: %s", (self->_filesTold = files).c_str());
            });
        }
        // What is there, but no game that can be read.
        NSString *problem = nil, *problemTitle = nil;
        if (folder && levels.empty() && registry->hasReaders()) {
            const std::string root = folder.fileSystemRepresentation;
            const bool half = !rage::findInstallation(root).empty();
            problemTitle = half ? @"The game is not complete" : @"The game is not here yet";
            problem = str(half ? app::unreadableText(root, note.empty() ? "no levels" : note, true) : app::nothingInItText());
            runlog::line("The game's folder cannot be used: %s", note.c_str());
        }
        // The one for consoles may have files of the same names.
        if (levels.empty() && registry->hasReaders() && (!folder || rage::findInstallation(folder.fileSystemRepresentation).empty() ||
                                                         rage::whatIsInstead(folder.fileSystemRepresentation).kind == rage::WrongFolder::Kind::Console))
            if (NSArray<NSString*>* const instead = [GameFolder insteadOfTheGame]) problemTitle = instead[0], problem = instead[1];
        std::array<std::string, app::Settings::kDifficulties> names;
        if (campaign) {
            const std::string missing = campaign->missingFor(campaign->map());
            if (!missing.empty()) storyProblem = "To play the story from the start: " + game::Campaign::missingText(campaign->map(), missing);
            if (!here.files.empty() && !rage::hasPictures(here)) storyProblem = app::picturesText(rage::strayPictures(folder.fileSystemRepresentation), true);
            for (size_t i = 0; i < names.size(); ++i) names[i] = campaign->text("#str_difficulty_desc" + std::to_string(i));  // reads the words, for later too
        }
        dispatch_async(dispatch_get_main_queue(), ^{
            --self->_checks;
            self->_watch = FolderWatch(state);
            self->_gameFolder = folder;
            [self->_townView setGameFolder:folder ? @(folder.fileSystemRepresentation) : nil];
            self->_levels = levels;
            self->_campaign = campaign;  // a level that is still there keeps its own
            self->_storyProblem = storyProblem;
            self->_notHere = notHere;
            self->_languages = here.languages;
            self->_uselessZips = notHere.empty() ? nil : useless, self->_uselessState = state;  // with nothing missing it does not matter
            self->_spareZips = spare, self->_othersInZips = others;
            self->_difficultyNames = names;
            [self showFolderPanel:problem titled:problemTitle checks:self->_checks waits:0];
        });
    });
}

// Unpacks zips of game files the user put next to the game folder. Off the main thread. Returns
// what went wrong, or nil. One that cannot be used does not keep the others back.
- (NSString*)unpackPacks {
    NSMutableArray<NSString*>* problems = [NSMutableArray array];
    NSArray<NSURL*>* packs = [GameFolder packs];
    for (NSUInteger i = 0; i < packs.count; ++i) {
        NSString* title = [NSString stringWithFormat:@"Unpacking %lu of %lu", (unsigned long)i + 1, (unsigned long)packs.count];
        NSString* note = @"Keep the app open. If it stops, it continues when you open the app again.";
        dispatch_async(dispatch_get_main_queue(), ^{
            [self showLoading];
            [self->_loadingView showTitle:title note:note fraction:0];
        });
        __block int shown = -1;
        NSString* problem = [GameFolder unpack:packs[i] progress:^(float done) {
            const int percent = int(done * 100);
            if (percent == shown) return;
            shown = percent;
            dispatch_async(dispatch_get_main_queue(), ^{ [self->_loadingView showTitle:title note:note fraction:done]; });
        }];
        // Without its name, which is the player's.
        runlog::line("Unpacking %lu of %lu: %s", (unsigned long)i + 1, (unsigned long)packs.count, problem ? problem.UTF8String : "done");
        if (problem) [problems addObject:str(app::zipFailedText(packs[i].lastPathComponent.UTF8String ?: "?", problem.UTF8String))];
    }
    return problems.count ? [problems componentsJoinedByString:@"\n\n"] : nil;
}

// ---- Copying the game from a folder that the player chooses

- (void)chooseGameFolder {
    // For the check in the simulator, as if it had been chosen.
    if (NSString* path = [NSUserDefaults.standardUserDefaults stringForKey:@"RageTestFolder"])
        return [self offerCopy:[[GameImport alloc] initWithFolder:[NSURL fileURLWithPath:path isDirectory:YES]]];
    UIDocumentPickerViewController* picker = [[UIDocumentPickerViewController alloc] initForOpeningContentTypes:@[ UTTypeFolder ]];
    picker.delegate = self;
    [self presentViewController:picker animated:YES completion:nil];
}

- (void)documentPicker:(UIDocumentPickerViewController*)picker didPickDocumentsAtURLs:(NSArray<NSURL*>*)urls {
    if (urls.count) [self offerCopy:[[GameImport alloc] initWithFolder:urls.firstObject]];
}

- (void)copyLater {
    _copyLater = YES;
    [self checkFolder];
}

// How much it is, and whether to.
- (void)offerCopy:(GameImport*)copy {
    // From the menu of a level that is played.
    if (_level && _level->campaign && _level->play && _level->play->game().canLeave()) [self save], [self finishSaving];
    _panelBlocksPlay = _copying = YES, _lookedAt = copy;
    _watch.restart();
    __weak GameViewController* weak = self;
    [self showPanel:@"Looking at the folder" body:@"One moment."];
    dispatch_async(_loader, ^{
        const uint64_t state = copy.state;
        NSString* problem = [copy look];
        dispatch_async(dispatch_get_main_queue(), ^{
            GameViewController* me = weak;
            if (!me) return;
            me->_copying = NO;
            me->_watch = FolderWatch(state);
            if (problem && copy.outOfReach) {
                [me showPanel:@"The folder is out of reach" body:problem];
                [me->_panel addButton:@"Try again" primary:YES action:^{ [weak offerCopy:copy]; }];
                [me->_panel addButton:@"Choose the folder" primary:NO action:^{ [weak chooseGameFolder]; }];
                [me->_panel addButton:@"Not now" primary:NO action:^{ [weak copyLater]; }];
                [me->_panel lastButtonGoesBack];
                return;
            }
            if (problem) {
                [me showPanel:@"This folder cannot be used" body:problem];
                [me->_panel addButton:@"Choose another folder" primary:YES action:^{ [weak chooseGameFolder]; }];
                [me->_panel addButton:@"Check again" primary:NO action:^{ [weak offerCopy:copy]; }];
                [me->_panel addButton:@"Not now" primary:NO action:^{ [weak copyLater]; }];
                [me->_panel lastButtonGoesBack];
                return;
            }
            runlog::line("Copying the game: %.1f MB for all, %.1f MB for the first part, %.0f MB free", double(copy.all) / 1e6, double(copy.first) / 1e6, double(copy.room) / 1e6);
            app::CopyFacts facts;
            facts.all = copy.all, facts.first = copy.first, facts.room = copy.room, facts.bytesPerSecond = copy.speed, facts.languages = copy.languages;
            for (NSString* f in copy.missing) facts.missing.push_back(f.UTF8String);
            for (NSString* f in copy.partly) facts.partly.push_back(f.UTF8String);
            facts.files = copy.files, facts.device = deviceWord(), facts.zip = copy.zip, facts.noPictures = copy.noPictures, facts.stray = copy.stray, facts.useless = copy.useless;
            if (const size_t left = [Diagnostics bytesFree]) facts.memory = left + [Diagnostics bytesInUse];
            const app::CopyOffer offer = app::copyOffer(facts);
            [me showPanel:str(offer.title) body:str(offer.body)];
            if (copy.all == 0) {
                [GameImport forget];
                [me->_panel addButton:@"OK" primary:YES action:^{ [weak checkFolder]; }];
                return;
            }
            const auto first = ^{ [me->_panel addButton:@"Only the first part" primary:offer.firstIsBest action:^{ [weak startCopy:copy first:YES]; }]; };
            if (offer.firstIsBest) first();
            if (offer.everything) [me->_panel addButton:copy.zip ? @"Unpack it" : copy.first ? @"Copy everything" : @"Copy the rest" primary:!offer.firstIsBest action:^{ [weak startCopy:copy first:NO]; }];
            if (offer.first && !offer.firstIsBest) first();
            if (!offer.whole || (!offer.everything && !offer.first)) [me->_panel addButton:@"Check again" primary:!offer.everything && !offer.first action:^{ [weak offerCopy:copy]; }];
            [me->_panel addButton:@"Not now" primary:NO action:^{ [weak copyLater]; }];
            [me->_panel lastButtonGoesBack];
        });
    });
}

- (void)startCopy:(GameImport*)copy first:(BOOL)first {
    copy.onlyFirst = first;
    _copying = YES, _copyLater = NO, _lookedAt = nil;
    const auto stop = std::make_shared<std::atomic<bool>>(false);
    __weak GameViewController* weak = self;
    NSString* const title = copy.zip ? @"Unpacking your game" : @"Copying your game";
    [self showPanel:title body:@"Keep the app open, and do not lock the screen."];
    const auto pieces = std::make_shared<std::atomic<uint64_t>>(0);
    [_panel addButton:@"Stop" primary:NO action:^{
        *stop = true;
        GameViewController* me = weak;
        if (me && me->_copying) [me->_panel setTitle:title body:@"It stops as soon as the drive or the computer answers. What is already here stays."];
    }];
    // For half a minute it goes on when another app is opened.
    UIApplication* const phone = UIApplication.sharedApplication;
    __block UIBackgroundTaskIdentifier away = [phone beginBackgroundTaskWithName:@"copy" expirationHandler:^{
        [phone endBackgroundTask:away];
        away = UIBackgroundTaskInvalid;
    }];
    // A network that is gone may keep a read waiting for minutes. This counts only while the app is awake.
    __block uint64_t before = 0;
    __block int quiet = 0;
    [NSTimer scheduledTimerWithTimeInterval:5 repeats:YES block:^(NSTimer* timer) {
        GameViewController* me = weak;
        if (!me || !me->_copying || *stop) return [timer invalidate];
        const uint64_t now = *pieces;
        quiet = now == before ? quiet + 5 : 0, before = now;
        if (quiet >= 20) [me->_panel setTitle:title body:str(app::noAnswerText(quiet))];
    }];
    dispatch_async(_loader, ^{
        const CFTimeInterval begun = CACurrentMediaTime();
        __block CFTimeInterval told = begun, last = begun, slept = 0;
        NSString* problem = [copy bring:^BOOL(uint64_t done, uint64_t of) {
            const CFTimeInterval now = CACurrentMediaTime();
            ++*pieces;
            if (now - last > 5) slept += now - last;  // the app was asleep
            last = now;
            if (now - told < 0.5) return !*stop;
            told = now;
            NSMutableString* body = [NSMutableString stringWithFormat:@"%.0f%%, %@ of %@.", 100 * double(done) / double(std::max<uint64_t>(of, 1)), str(app::sizeText(done)), str(app::sizeText(of))];
            // As fast as so far. At the start that says nothing yet.
            if (now - begun > 10 && done) [body appendFormat:@" It takes %@ more.", str(app::roughTime(double(of - done) / double(done) * (now - begun - slept)))];
            [body appendString:@"\n\nKeep the app open, and do not lock the screen."];
            dispatch_async(dispatch_get_main_queue(), ^{
                GameViewController* me = weak;
                if (me && me->_copying && !*stop) [me->_panel setTitle:title body:body];
            });
            return !*stop;
        }];
        const bool stopped = *stop;
        dispatch_async(dispatch_get_main_queue(), ^{
            if (away != UIBackgroundTaskInvalid) [phone endBackgroundTask:away];
            away = UIBackgroundTaskInvalid;
            GameViewController* me = weak;
            if (!me) return;
            me->_copying = NO;
            runlog::line("Copying the game: %s after %.0f s", problem ? problem.UTF8String : "complete", CACurrentMediaTime() - begun);
            if (!problem || stopped) return [me checkFolder];
            // Once the drive is back, the app notices.
            if (copy.outOfReach) me->_lookedAt = copy, me->_watch = FolderWatch(0);
            [me showPanel:@"The copy stopped" body:str(app::copyFailedText(problem.UTF8String, !copy.outOfReach, deviceWord()))];
            [me->_panel addButton:@"Try again" primary:YES action:^{ [weak offerCopy:copy]; }];
            [me->_panel addButton:@"Not now" primary:NO action:^{ [weak copyLater]; }];
            [me->_panel lastButtonGoesBack];
        });
    });
}

// The story leads to a place that was not copied.
- (void)showNotHere:(const std::string&)map file:(const std::string&)file {
    __weak GameViewController* weak = self;
    [self showPanel:@"This place is not here yet"
               body:[NSString stringWithFormat:@"“%@” was not copied. It is part of %@ of the game. Choose the game's folder on the drive or the computer again: only what is missing is copied. Your game is saved, and you can continue afterwards.\n\nThe missing file is %@.",
                                               str(levelTitle(map)), game::Campaign::inFirstPart(map) ? @"the first part" : @"the rest", str(file)]];
    [_panel addButton:@"Choose the game's folder" primary:YES action:^{ [weak chooseGameFolder]; }];
    [_panel addButton:@"Menu" primary:NO action:^{ [weak checkFolder]; }];
}

// Nothing of somebody's is deleted unless all that came from it is there, to the last byte.
- (void)deleteZips:(NSArray<NSURL*>*)zips {
    _copying = YES;
    NSString* const title = @"Checking the files";
    NSString* const note = zips.count == 1 ? @"The app deletes the zip file only if every file from it is on this device and correct." : @"The app deletes a zip file only if every file from it is on this device and correct.";
    [self showPanel:title body:note];
    __weak GameViewController* weak = self;
    dispatch_async(_loader, ^{
        __block int shown = -1;
        NSUInteger left = 0;
        for (NSUInteger i = 0; i < zips.count; ++i) {
            const BOOL done = [GameFolder deleteZip:zips[i] progress:^(float share) {
                const int percent = int((float(i) + share) * 100 / float(zips.count));
                if (percent == shown) return;
                shown = percent;
                dispatch_async(dispatch_get_main_queue(), ^{
                    GameViewController* me = weak;
                    if (me && me->_copying) [me->_panel setTitle:title body:[NSString stringWithFormat:@"%d%%\n\n%@", percent, note]];
                });
            }];
            if (!done) ++left, [GameFolder keepZip:zips[i]];
        }
        dispatch_async(dispatch_get_main_queue(), ^{
            GameViewController* me = weak;
            if (!me) return;
            me->_copying = NO;
            if (left == 0) return [me checkFolder];
            [me showPanel:zips.count == 1 ? @"The zip file was not deleted" : [NSString stringWithFormat:@"%lu of %lu zip files were not deleted", (unsigned long)left, (unsigned long)zips.count]
                     body:[NSString stringWithFormat:@"A file that came from a zip is missing or damaged on this device, or the zip file could not be removed. The app keeps such a zip file.\n\nYou can delete it yourself in the Files app: open %@.", str(app::appFolder(deviceWord()))]];
            [me->_panel addButton:@"OK" primary:YES action:^{ [weak checkFolder]; }];
        });
    });
}

- (void)showFolderPanel:(NSString*)problem titled:(NSString*)problemTitle {
    __weak GameViewController* weak = self;
    // For the check in the simulator. The folder is looked at more than once at the start.
    if ([NSUserDefaults.standardUserDefaults boolForKey:@"RageTestStuck"]) return [self offerWayOutTo:"Name of a Level" lost:2000];
    if (NSString* file = [NSUserDefaults.standardUserDefaults stringForKey:@"RageTestNotHere"]) return [self showNotHere:"game/wasteland2/pit" file:file.UTF8String];
    BOOL readable = !_levels.empty();
    if (NSString* const useless = readable ? _uselessZips : nil) {
        [self showPanel:@"The game is not complete" body:useless];
        [_panel addButton:@"Check again" primary:YES action:^{ [weak checkFolder]; }];
        [_panel addButton:@"Continue without it" primary:NO action:^{
            GameViewController* me = weak;
            if (!me) return;
            me->_withoutZips = me->_uselessState;
            [me checkFolder];
        }];
        [_panel lastButtonGoesBack];
        return;
    }
    if (NSArray<NSURL*>* const zips = readable && _spareZips.count ? _spareZips : nil) {
        unsigned long long bytes = 0;
        for (NSURL* zip in zips) {
            NSNumber* size = nil;
            [zip getResourceValue:&size forKey:NSURLFileSizeKey error:nil];
            bytes += size.unsignedLongLongValue;
        }
        const BOOL one = zips.count == 1;
        [self showPanel:one ? @"Delete the zip file?" : @"Delete the zip files?" body:str(app::zipDoneText(zips.count, zips[0].lastPathComponent.UTF8String ?: "?", bytes, _othersInZips))];
        [_panel addButton:one ? @"Keep it" : @"Keep them" primary:YES action:^{
            for (NSURL* zip in zips) [GameFolder keepZip:zip];
            [weak checkFolder];
        }];
        [_panel addButton:one ? @"Delete the zip" : @"Delete the zips" primary:NO action:^{ [weak deleteZips:zips]; }];
        return;
    }
    if (!_copyLater)
        if (GameImport* copy = [GameImport unfinished]) {
            [self showPanel:@"Continue copying your game?" body:@"It is not complete yet. A copy stops when the app is closed or the screen is locked. What is already here stays, and the copy continues from there.\n\nIf the game is on a drive, connect it first. If it is on a computer, make sure that it is awake."];
            [_panel addButton:@"Continue" primary:YES action:^{ [weak offerCopy:copy]; }];
            [_panel addButton:@"Not now" primary:NO action:^{ [weak copyLater]; }];
            [_panel lastButtonGoesBack];
            [_panel addButton:@"Do not ask again" primary:NO action:^{
                [GameImport forget];
                [weak checkFolder];
            }];
            return;
        }
    if (readable) {
        // Coming back from Files, the menu stays where it was.
        if (!_menuView.hidden && !_menuView.menu.facts().playing) {
            [self refreshMenuUnasked];
        } else {
            [self openMenuAt:app::MenuPage::Game];
            [_menuView settle];
        }
        return;
    }
    if (!_gameFolder && !problem) {
        [self showPanel:@"Add your game files"
                   body:str(app::addFilesText(deviceWord()))];
    } else {
        [self showPanel:problemTitle ?: @"The game cannot be read" body:problem ?: @"This version of the app cannot read this copy of the game."];
    }
    [_panel addButton:@"Choose the game's folder" primary:YES action:^{ [weak chooseGameFolder]; }];
    if (!_gameFolder) [_panel addButton:@"How do I get the files?" primary:NO action:^{ [weak openMenuAt:app::MenuPage::Guide]; }];
    [_panel addButton:@"Explore the test level" primary:NO action:^{ [weak playTestLevel]; }];
    [_panel addButton:@"Check again" primary:NO action:^{ [weak checkFolder]; }];
    if (NSString* told = [self endToTell]) {
        [_panel appendBody:[@"\n\n" stringByAppendingString:told]];
        [_panel addButton:@"Copy a report" primary:NO action:^{
            GameViewController* me = weak;
            if (!me) return;
            [me copyReport];
            me->_tellEnd = NO;
            [me showPanel:@"Copied" body:str(app::copiedText())];
            [me->_panel addButton:@"OK" primary:YES action:^{ [weak checkFolder]; }];
        }];
    }
}

// The folder is looked at again when something in it changes, and when the app comes back. A finger may be on a button
// that would be taken away: its press counts first, and may lead elsewhere. A later look brings its own panel.
- (void)showFolderPanel:(NSString*)problem titled:(NSString*)problemTitle checks:(int)checks waits:(int)waits {
    if (_loading || _copying || !_panelBlocksPlay || (waits && _checks != checks)) return;
    if (!_panel.pressed || waits > 40) return [self showFolderPanel:problem titled:problemTitle];
    __weak GameViewController* weak = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC / 10), dispatch_get_main_queue(), ^{
        [weak showFolderPanel:problem titled:problemTitle checks:checks waits:waits + 1];
    });
}

- (void)playTestLevel {
    if (_level && _level->name == "Test level") [self hidePanel];
    else [self loadLevel:nil then:^{ [self hidePanel]; }];
}

// ---- The menu -------------------------------------------------------------------------------

- (void)openMenu {
    [self openMenuAt:app::MenuPage::Game];
}

- (void)openThings {
    if ([self mission]) [self openMenuAt:app::MenuPage::Things];
}

- (BOOL)mission {
    return _level && _level->play && !_panelBlocksPlay;
}

- (void)openMenuAt:(app::MenuPage)page {
    if (_loading || self.presentedViewController || !_renderer) return;
    [self finishSaving];
    if (_menuView.hidden) {
        if ([self mission]) _doingsKept = runlog::doings();
        _reportCopied = NO;
    }
    runlog::did("the menu opens");
    [_gameButtons releaseAll];
    [_controls input].cancelAll();
    _justSaved = NO;
    _panel.hidden = _loadingView.hidden = YES;
    _menuView.hidden = NO;
    _menuView.showsFocus = _usingPad;
    _padKeys.hold();
    _menuView.menu.open([self facts], _settings, page);
    [_menuView refresh];
    [self updateControlsVisibility];
}

- (void)closeMenu {
    if (!_menuView || _menuView.hidden) return;
    _menuView.hidden = YES;
    _unasked = NO, _pausedBy = app::Pause::None;
    _menuView.menu.close();
    [_menuView setNeedsLayout];
}

- (app::MenuFacts)facts {
    app::MenuFacts f;
    f.playing = !_panelBlocksPlay && _level;
    f.paused = _pausedBy;
    f.notHere = _notHere;
    f.languages = _languages, f.miles = regionHasMiles();
    f.place = _level ? _level->name : "";
    if ([self mission]) {
        app::tellOfGame(f, _level->play->game());
        f.campaign = [self ownGame];
        f.trying = _level->campaign && !f.campaign;
        f.canSave &= f.campaign;
        f.place = [self titleOf:_level->play->map()];
    } else if (_hudPreview) {
        f.mission = true, f.place = "Name of the level";
        f.journal.next = _preview.objective;
        f.journal.jobs = {{"Name of a job", "What there is to do, in a few sentences, and what it is good for.", app::JournalJob::State::Open}, {"Another one", "It is over.", app::JournalJob::State::Done}};
        for (int i = 0; i < 12; ++i) {
            const bool counts = i % 3 != 0;
            f.feats.push_back({counts ? "An achievement with a long name" : "A short one", "What there is to do for it, about as long as the longest of the game are", i * 7, 100, i < 4});
            if (!counts) f.feats.back().have = 0, f.feats.back().need = 1;
        }
        for (const game::TryOut& t : game::tryOuts()) f.tryOuts.push_back({t.title, t.text, t.name == "show" ? "virtualtextures/a_file.pages" : ""});
        f.credits = {{"A part of the work", ""}, {"What somebody did there", "First Name Lastname"}, {"Something else, with a long title", "Another Name With Many Parts"}, {"One more", "Somebody"}};
        f.things = {{"weapon/one", "Pistol", "", "Weapons", true, false}, {"weapon/two", "Shotgun", "", "Weapons", false, false}, {"throwable/one", "Grenades", "3", "To throw", false, false}};
    }
    f.slot = _slot;
    f.justSaved = _justSaved;
    f.savingTo = _savingTo ? _savingTo->slot : -1;
    f.story = _campaign != nullptr;
    f.storyProblem = _storyProblem;
    if (!_savingTo) [self finishSaving], _menuSlots = [self readSlots];  // or their numbers change under the menu
    f.slots = _menuSlots;
    f.lastSlot = [self lastSlot];
    const auto tell = [&](const app::SaveSlot& s) {
        const game::SaveInfo& info = s.info;
        std::pair<std::string, std::string> of{[self titleOf:info.map], app::playedFor(info.playSeconds)};
        const std::string job = s.over ? "the end of the story" : _campaign ? _campaign->text(info.jobKey) : "";
        if (!job.empty()) of.first += ": " + job;
        NSString* when = [NSDateFormatter localizedStringFromDate:[NSDate dateWithTimeIntervalSince1970:NSTimeInterval(info.savedAt)]
                                                        dateStyle:NSDateFormatterMediumStyle
                                                        timeStyle:NSDateFormatterShortStyle];
        of.second += std::string(", ") + when.UTF8String;
        return of;
    };
    for (size_t i = 0; i < f.slots.size(); ++i) {
        if (f.slots[i].good) std::tie(f.slotTitle[i], f.slotDetail[i]) = tell(f.slots[i]);
        for (const app::SaveSlot& e : f.slots[i].earlier) f.earlier[i].push_back(tell(e));
        for (const app::SaveSlot& e : f.slots[i].entrances) f.entrances[i].push_back(e.good ? tell(e) : std::pair<std::string, std::string>());
    }
    for (size_t i = 0; i < f.difficulties.size(); ++i)
        if (!_difficultyNames[i].empty()) f.difficulties[i] = _difficultyNames[i];
    for (const auto& e : _levels) f.levels.push_back(e.info.title);
    if (_campaign)
        for (const game::TryOut& t : game::tryOuts()) {
            const bool known = std::any_of(_levels.begin(), _levels.end(), [&t](const LevelRegistry::Entry& e) { return e.info.id == "sp:" + t.map; });
            f.tryOuts.push_back({t.title, t.text, known ? _campaign->missingFor(t.map) : t.map});
        }
    f.measurements = Diagnostics.overlay;
    f.device = deviceWord();
    f.version = Diagnostics.version.UTF8String, f.copied = _copied;
    f.news = [self newsWaiting];
    f.answers = appAnswers();
    if (!_hudPreview) f.met = app::questionsFor(appDeeds());
    else for (const app::Question& q : app::questions()) f.met.push_back(q.id);  // so that they can be looked at
    if (UIScreen* screen = self.view.window.windowScene.screen) f.displayRate = int(screen.maximumFramesPerSecond);
    f.controller = [self gamepad] != nil;
    f.pad = [self padKind], f.lessMotion = UIAccessibilityIsReduceMotionEnabled(), f.lessFlashing = systemWantsCalm();
    if (NSString* told = f.playing ? nil : [self endToTell]) f.notice = told.UTF8String;
    f.reportCopied = _reportCopied;
    if (_gameFolder) f.help = [NSString stringWithFormat:@"%zu places found in “%@”.", _levels.size(), _gameFolder.lastPathComponent].UTF8String;
    return f;
}

- (void)refreshMenu {
    if (_menuView.hidden) return;
    _menuView.menu.update([self facts]);
    [_menuView refresh];
}

// Not because of what the player pressed. While a finger is on something the rows under it stay where they are, or it would
// choose another one. A press that never ends does not hold it up for long.
- (void)refreshMenuUnasked {
    if (_menuView.hidden) return;
    if (!_menuView.pressed || ++_menuWaits > 40) {
        _menuWaits = 0;
        return [self refreshMenu];
    }
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(refreshMenuUnasked) object:nil];
    [self performSelector:@selector(refreshMenuUnasked) withObject:nil afterDelay:0.1];
}

// Only for somebody who has played an earlier version: whoever is new here has no use for it.
- (BOOL)newsWaiting {
    NSUserDefaults* kept = NSUserDefaults.standardUserDefaults;
    NSString* const read = [kept stringForKey:kNewsRead];
    if (!read && ![kept objectForKey:@"RageLastSlot"]) {
        [self newsRead];
        return NO;
    }
    return ![str(app::newsKey()) isEqualToString:read ?: @""];
}

- (void)newsRead {
    [NSUserDefaults.standardUserDefaults setObject:str(app::newsKey()) forKey:kNewsRead];
}

- (std::string)language { return rage::voiceLanguages()[size_t(_settings.language)]; }

- (void)forgetCopy {
    _copied = NO;
    [self refreshMenuUnasked];
}

// What the menu asks for. It has already moved on by itself.
- (void)obey:(const app::MenuCommand&)c {
    using Do = app::MenuCommand::Kind;
    if (_menuView.menu.settings() != _settings) {
        _settings = _menuView.menu.settings();
        saveAppSettings(_settings);
        [self applySettings];
        // Not that of a level which is played: that has read its own words.
        if (_campaign) _campaign->setLanguage([self language]);
    }
    switch (c.kind) {
    case Do::None:
    case Do::Settings: return;
    case Do::Resume: return [self hidePanel];
    case Do::Continue: return c.entrance >= 0 ? [self backToEntrance:c.entrance of:c.slot] : [self continueCampaign:c.slot earlier:c.earlier];
    case Do::NewGame: return [self newCampaign:c.slot];
    case Do::SaveNow: return [self saveTo:_slot];
    case Do::SaveTo: return [self saveTo:c.slot];
    case Do::Delete: {
        std::string error;
        [self finishSaving];
        if (!app::deleteSlot([self saveFolder], c.slot, error)) runlog::line("Could not delete slot %d: %s", c.slot + 1, error.c_str());
        return [self refreshMenu];
    }
    case Do::LastSave:
    case Do::Restart: return [self restart];
    case Do::Level: return [self pick:c.number];
    case Do::TryOut:
        if (c.number >= 0 && size_t(c.number) < game::tryOuts().size()) [self tryOut:game::tryOuts()[size_t(c.number)].name];
        return;
    case Do::TestLevel: return [self playTestLevel];
    case Do::UseThing:
        [self useThing:c.item];
        return [self hidePanel];
    case Do::FollowJob:
        if ([self mission])
            if (game::Story* story = _level->play->game().story()) story->follow(c.item);
        return [self hidePanel];
    case Do::Workbench:
        [self hidePanel];
        if ([self mission]) _level->play->game().openWorkbench();
        return;
    case Do::RaceAgain:
    case Do::LeaveRace:
        [self hidePanel];
        if (![self mission]) return;
        if (game::Race* race = game::Race::of(_level->play->game())) c.kind == Do::RaceAgain ? race->restart(_level->play->game()) : race->leave(_level->play->game());
        return;
    case Do::Feedback: return [self sendFeedback];
    case Do::CopyReport: return [self copyReport];
    case Do::Measurements:
        Diagnostics.overlay = !Diagnostics.overlay;
        [self updateHud];
        return [self refreshMenu];
    case Do::CheckFiles: return [self checkFolder];
    case Do::CopyMore: return [self chooseGameFolder];
    case Do::Answer:
        saveAppAnswers(_menuView.menu.facts().answers);
        return [self refreshMenu];
    case Do::AnswerWords: return [self addWordsTo:c.item];
    case Do::NewsRead:
        [self newsRead];
        return [self refreshMenu];
    case Do::CopyVersion:
        UIPasteboard.generalPasteboard.string = Diagnostics.version;
        [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(forgetCopy) object:nil];
        [self performSelector:@selector(forgetCopy) withObject:nil afterDelay:2];
        _copied = YES;
        return [self refreshMenu];
    }
}

// Several MB, also in the menu that showed it. Whoever looks at it again waits a moment.
- (void)forgetMap {
    if (_mapOf.empty()) return;
    _mapOf.clear(), _areaMap = {}, _areaImage = nil;
    [_menuView setMapImage:nil map:_areaMap marks:app::MapMarks()];
}

// The map is read when it is first looked at.
- (void)menuTurned {
    if (_menuView.menu.page() != app::MenuPage::Map || ![self mission]) return;
    PlaySession& play = *_level->play;
    const app::MapMarks marks = app::readMarks(play.game());
    if (_mapOf == play.map()) return [_menuView setMapImage:_areaImage map:_areaMap marks:marks];
    _mapOf = play.map(), _areaImage = nil, _areaMap = {};
    [_menuView setMapImage:nil map:_areaMap marks:marks];
    if (!app::hasAreaMap(_mapOf)) return;
    const std::string name = _mapOf;
    std::shared_ptr<const GameData> files = play.game().assets().game;
    dispatch_async(_loader, ^{
        app::AreaMap map;
        std::string error;
        UIImage* image = files && app::loadAreaMap(*files, name, map, error) ? imageOf(map) : nil;
        map.rgba.clear(), map.rgba.shrink_to_fit();
        dispatch_async(dispatch_get_main_queue(), ^{
            if (!image) runlog::line("No map of %s: %s", name.c_str(), error.c_str());
            if (self->_mapOf != name) return;
            self->_areaMap = map, self->_areaImage = image;
            if (image && !self->_menuView.hidden) [self menuTurned];
        });
    });
}

// The controller while the menu or the panel is up.
// For the tests: no simulator has a controller, so its keys come from "-RagePadKeys down,accept", one after the other as
// soon as there is something in front that takes them. "weapons" holds the button for the quick choice,
// "dialog" waits for one of the system, "sheet" for what comes after it to share something with.
- (void)playScript:(float)dt {
    if (_script.empty() || _loading) return;
    const std::string name = _script.front();
    if (name == "dialog") {
        if ([self.presentedViewController isKindOfClass:UIAlertController.class] && !self.presentedViewController.isBeingPresented) _script.erase(_script.begin()), _scriptWait = 1.5f;
        return;
    }
    if (name == "sheet") {
        UIViewController* const other = self.presentedViewController;
        if (other && ![other isKindOfClass:UIAlertController.class] && !other.isBeingPresented) _script.erase(_script.begin()), _scriptWait = 1.5f;
        return;
    }
    const BOOL opens = name == "weapons", takes = self.presentedViewController || !_menuView.hidden || !_panel.hidden || !_arms.hidden || !_film.hidden;
    if (opens == takes || (_scriptWait -= dt) > 0) return;
    _scriptWait = 0.7f;
    _script.erase(_script.begin());
    [self setUsingPad:YES];
    if (opens) return [self openArms];
    static const std::pair<const char*, app::MenuKey> kKeys[] = {{"up", app::MenuKey::Up}, {"down", app::MenuKey::Down}, {"left", app::MenuKey::Left}, {"right", app::MenuKey::Right}, {"accept", app::MenuKey::Accept},
                                                                 {"back", app::MenuKey::Back}, {"next", app::MenuKey::NextTab}, {"previous", app::MenuKey::PreviousTab}, {"close", app::MenuKey::Close}};
    for (const auto& k : kKeys) {
        if (name != k.first) continue;
        if (!_arms.hidden) [_arms key:k.second];
        else _scripted.push_back(k.second);
    }
}

// What can come between while somebody plays, once a thumb has been on the stick for a second. Only for the check in the
// simulator: the next one comes when the thumb was off in between.
- (void)watchForThumb:(float)dt playing:(BOOL)playing {
    if (!playing || ![_controls input].stickActive()) return void(_happensIn = 1);
    if (_happensIn <= 0 || (_happensIn -= dt) > 0) return;
    NSString* const what = str(_happens.front());
    _happens.erase(_happens.begin());
    PlaySession& play = *_level->play;
    __weak GameViewController* weak = self;
    if (_renderer && _level) {
        NSString* const seen = str(_renderer->lookAtPages(_level->gpu));
        if (seen.length && ![seen isEqualToString:_pagesSeen]) runlog::line("Pages: %s", seen.UTF8String);
        _pagesSeen = seen;
    }
    if ([what isEqualToString:@"memory"]) {
        [NSNotificationCenter.defaultCenter postNotificationName:UIApplicationDidReceiveMemoryWarningNotification object:UIApplication.sharedApplication];
    } else if ([what isEqualToString:@"scarce"]) {
        [self giveUpPages:1];
    } else if ([what isEqualToString:@"plenty"]) {
        [self pretendPlenty:1];
    } else if ([what isEqualToString:@"controller"]) {
        return [self pretendController];
    } else if ([what isEqualToString:@"call"] || [what isEqualToString:@"alarm"]) {
        play.pretend(@"call");
        NSString* const end = [what isEqualToString:@"call"] ? @"ended" : @"resume";
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 2 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{
            GameViewController* me = weak;
            if (me && me->_level && me->_level->play) me->_level->play->pretend(end);
        });
    } else {
        play.pretend(what);
    }
    _happened = what;
}

// What nobody can press while a level loads, as nothing of it is shown, but two presses at once or a controller could ask for.
// None of it may do anything: no second load, no other slot, nothing in front of the bar.
- (void)meddle {
    if (_inLoad.empty()) return;
    const std::string what = _inLoad.front();
    _inLoad.erase(_inLoad.begin());
    const int slot = _slot, other = _slot == 0 ? 1 : 0, begun = _loadsBegun;
    const auto campaign = _campaign;
    const BOOL loads = _loading;
    if (what == "again") [self continueCampaign:slot earlier:-1];
    else if (what == "slot") [self continueCampaign:other earlier:-1];
    else if (what == "new") [self newCampaign:other];
    else if (what == "try") [self tryOut:"show"];
    else if (what == "stuck") [self backToEntrance:0 of:slot];
    else if (what == "menu") [self openMenu];
    else if (what == "memory") [NSNotificationCenter.defaultCenter postNotificationName:UIApplicationDidReceiveMemoryWarningNotification object:UIApplication.sharedApplication];
    const BOOL same = loads && _loading && _loadsBegun == begun && _slot == slot && _campaign == campaign && !_loadingView.hidden && _panel.hidden && _menuView.hidden && _film.hidden;
    _meddledWith = [_meddledWith stringByAppendingFormat:@"%@%@%@", _meddledWith.length ? @"," : @"", @(what.c_str()), same ? @"" : loads ? @" CHANGED SOMETHING" : @" CAME TOO LATE"];
    if (_inLoad.empty()) return void(dispatch_semaphore_signal(_meddled));
    __weak GameViewController* weak = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC / 5), dispatch_get_main_queue(), ^{ [weak meddle]; });
}

// The simulator does not say how much memory is free, so nothing would ever come back. Half a second passes for a minute.
- (void)pretendPlenty:(int)minutes {
    [self takePagesBack:SIZE_MAX / 2 at:CACurrentMediaTime() + 60 * minutes];
    __weak GameViewController* weak = self;
    if (minutes < 12) dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC / 2), dispatch_get_main_queue(), ^{ [weak pretendPlenty:minutes + 1]; });
}

// One that iOS makes itself comes, pushes its stick, and goes with the stick pushed.
- (void)pretendController {
    GCVirtualControllerConfiguration* const how = [GCVirtualControllerConfiguration new];
    how.elements = [NSSet setWithObjects:GCInputLeftThumbstick, GCInputButtonA, nil];
    _virtualPad = [GCVirtualController virtualControllerWithConfiguration:how];
    __weak GameViewController* weak = self;
    [_virtualPad connectWithReplyHandler:^(NSError* error) {
        dispatch_async(dispatch_get_main_queue(), ^{
            GameViewController* me = weak;
            if (!me) return;
            const BOOL there = !error && [me gamepad];
            runlog::line("A controller for the test: %s", error ? error.localizedDescription.UTF8String : there ? "there" : "not there");
            [me setUsingPad:YES];
            // Before iOS 17 nothing can push its stick, so it would never be the one in use.
            if (GCController* mine = me->_virtualPad.controller) me->_padInUse = mine;
            if (@available(iOS 17.0, *)) [me->_virtualPad setPosition:CGPointMake(0, 1) forDirectionPadElement:GCInputLeftThumbstick];
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC), dispatch_get_main_queue(), ^{ [weak endController:there]; });
        });
    }];
}

- (void)endController:(BOOL)there {
    const float pushed = [self gamepad].leftThumbstick.yAxis.value;
    if (there) [_virtualPad disconnect];
    else [NSNotificationCenter.defaultCenter postNotificationName:GCControllerDidDisconnectNotification object:nil];
    _virtualPad = nil;
    _happened = there ? pushed > 0.5f ? @"controller, a real one, its stick pushed" : @"controller, a real one" : @"controller, only told of";
}

- (void)driveMenuWithPad:(float)dt {
    GCExtendedGamepad* pad = [self gamepad];
    if (!pad && _scripted.empty()) return;
    app::PadState s;
    s.x = pad.leftThumbstick.xAxis.value, s.y = pad.leftThumbstick.yAxis.value;
    s.up = pad.dpad.up.isPressed, s.down = pad.dpad.down.isPressed, s.left = pad.dpad.left.isPressed, s.right = pad.dpad.right.isPressed;
    s.accept = pad.buttonA.isPressed, s.back = pad.buttonB.isPressed, s.close = pad.buttonMenu.isPressed || pad.buttonOptions.isPressed;
    s.nextTab = pad.rightShoulder.isPressed, s.previousTab = pad.leftShoulder.isPressed;
    const Vec2 push = applyDeadZone({pad.rightThumbstick.xAxis.value, pad.rightThumbstick.yAxis.value}, 0.15f);
    std::vector<app::MenuKey> keys = _padKeys.update(s, dt);
    if (CACurrentMediaTime() < _quietUntil) keys.clear();
    keys.insert(keys.end(), _scripted.begin(), _scripted.end());
    _scripted.clear();
    if (!keys.empty() || length(push) > 0) [self setUsingPad:YES];
    // Something else may be in front: whatever the user shares the log with.
    if (UIViewController* other = self.presentedViewController) {
        if (other.isBeingDismissed || other.isBeingPresented) return;
        const auto has = [&](app::MenuKey k) { return std::find(keys.begin(), keys.end(), k) != keys.end(); };
        if (has(app::MenuKey::Back)) _acceptDialog = nil, [self dismissViewControllerAnimated:YES completion:nil];
        else if (has(app::MenuKey::Accept) && _acceptDialog && [other isKindOfClass:UIAlertController.class]) {
            void (^const action)(NSString*) = _acceptDialog;
            NSString* const words = ((UIAlertController*)other).textFields.firstObject.text;
            _acceptDialog = nil;
            [self dismissViewControllerAnimated:YES completion:^{ action(words); }];
        }
        return;
    }
    if (!_film.hidden) {
        for (const app::MenuKey k : keys) [_film key:k];
        return;
    }
    const CGPoint stick = CGPointMake(push.x, push.y);
    if (!_menuView.hidden) {
        if (length(push) > 0) [_menuView push:stick dt:dt];
        for (const app::MenuKey k : keys) {
            if (_menuView.hidden) break;  // the one before closed it
            [_menuView key:k];
        }
        if (!keys.empty() && _settings.vibration && _menuView.hidden == NO && !pad.controller.haptics) [_phoneHaptics tick];
    } else if (!_panel.hidden) {
        if (length(push) > 0) [_panel push:stick dt:dt];
        for (const app::MenuKey k : keys) {
            if (_panel.hidden) break;
            [_panel key:k];
        }
    }
}

// ---- The campaign ---------------------------------------------------------------------------

- (std::string)saveFolder {
    return GameFolder.documents.fileSystemRepresentation;
}

- (std::string)titleOf:(const std::string&)map {
    for (auto& e : _levels)
        if (e.info.id == "sp:" + map) return e.info.title;
    return map;
}

// The clock may be set back, so the dates of the saves do not tell which game was played last.
- (int)lastSlot {
    NSNumber* n = [NSUserDefaults.standardUserDefaults objectForKey:@"RageLastSlot"];
    return n ? n.intValue : -1;
}

- (void)rememberSlot:(int)slot {
    if ([self lastSlot] != slot) [NSUserDefaults.standardUserDefaults setInteger:slot forKey:@"RageLastSlot"];
}

// Another file from now on. What is played now is saved to its own before, if this is a moment for it.
- (void)useSlot:(int)slot {
    if (_level && _level->campaign && _level->play->game().canLeave()) [self save];
    [self finishSaving];
    _slot = slot, _deaths = {};
    _campaign->setSaveFile(app::slotFile([self saveFolder], slot));
}

// The menu says "Saved" once it is on the disk, and goes on meanwhile.
- (void)saveTo:(int)slot {
    if (_savingTo || ![self ownGame] || !_level->play->game().calm()) return [self refreshMenu];
    const auto saving = std::make_shared<SavingTo>();
    saving->slot = slot, saving->campaign = _level->campaign, saving->file = app::slotFile([self saveFolder], slot);
    const std::string before = saving->campaign->saveFile();
    const auto entrances = saving->campaign->story().entrances();
    const auto packed = std::make_shared<const std::vector<uint8_t>>(saving->campaign->pack(_level->play->game()));
    _savingTo = saving;
    [self refreshMenu];
    dispatch_async(_saver, ^{
        saving->ok = saving->campaign->write(*packed, saving->error, saving->file);
        if (saving->ok && saving->file != before) {
            game::copyEntrances(before, saving->file, entrances);
            game::deleteSudden(before);  // the game goes on in the other slot, and nothing of it was lost
        }
        dispatch_async(dispatch_get_main_queue(), ^{ [self savedTo:saving]; });
    });
}

// It has been written, or not. finishSaving may have been here before.
- (void)savedTo:(std::shared_ptr<SavingTo>)saving {
    if (_savingTo != saving) return;
    _savingTo.reset();
    if (saving->ok) {
        saving->campaign->setSaveFile(saving->file);
        _slot = saving->slot;
        [self rememberSlot:_slot];
        _justSaved = YES, _toldNotSaved = 0;
        return [self refreshMenuUnasked];
    }
    _justSaved = NO;
    runlog::line("Could not save: %s", saving->error.c_str());
    [self refreshMenu];
    if (_loading || self.presentedViewController) return;
    [self showPanel:@"Could not save" body:str(app::saveFailedText(saving->error))];
    __weak GameViewController* weak = self;
    [_panel addButton:@"OK" primary:YES action:^{ [weak hidePanel]; }];
}

// The level that is played now holds on to the story. True if it was a part of the campaign, and is over.
- (BOOL)endCampaignLevel:(BOOL)keepScene {
    if (!_level || !_level->campaign) return NO;
    _level->play->setPaused(true);
    [_townView show:nullptr pad:nil dt:0];  // it goes with the game, and a panel may come before the next level
    _inTown = NO;
    if (keepScene) _level->play->stop();
    else _level.reset();
    return YES;
}

- (void)newCampaign:(int)slot {
    if (_loading || !_campaign) return;
    [self useSlot:slot];
    [self endCampaignLevel:NO];
    _campaign->newGame(_settings.opening ? game::Campaign::Beginning::Ark : game::Campaign::Beginning::Hagar);
    _begun[size_t(slot)] = true;
    // Who begins at the first settlement wants to be spared the opening.
    const std::string film = _settings.opening ? [self filmNamed:app::kOpeningFilm] : std::string();
    if (film.empty()) return [self loadCampaignLevel];
    [self hidePanel];
    __weak GameViewController* weak = self;
    [self playFilm:film then:^{ [weak loadCampaignLevel]; }];
}

- (std::string)filmNamed:(const char*)name {
    return _gameFolder ? app::findFilm(_gameFolder.fileSystemRepresentation, name) : std::string();
}

// Over all else; the game waits behind it. Without the file nobody should get here: nothing is missing then.
- (void)playFilm:(const std::string&)file then:(void (^)(void))over {
    if (_level && _level->play) _level->play->setPaused(true);  // its sound first, or it would take that of the film away
    _padKeys.hold();
    _film.usingPad = _usingPad;
    __weak GameViewController* weak = self;
    [_film play:[NSURL fileURLWithPath:str(file)] volume:app::filmVolume(_settings) then:^{
        [weak updateFrameRate];
        over();
    }];
    if (!_film.hidden) _view.preferredFramesPerSecond = 30;  // there is nothing else to see
    [self updateControlsVisibility];
}

// What the menu shows and what it leads to have to be the same.
- (app::SaveSlots)readSlots {
    app::SaveSlots slots = app::readSlots([self saveFolder]);
    if ([self ownGame]) app::readEntrances(slots[size_t(_slot)], _level->campaign->story().entrances());
    return slots;
}

- (void)continueCampaign:(int)slot earlier:(int)earlier {
    if (_loading || !_campaign) return;
    if (slot != _slot) [self useSlot:slot];
    [self finishSaving];
    const app::SaveSlot from = [self readSlots][size_t(slot)];
    if (from.fromEarlier()) runlog::line("The last save cannot be used: %s", from.problem.c_str());
    const BOOL back = earlier >= 0 && earlier < int(from.earlier.size());
    if (const app::SaveSlot sudden = !back && !_begun[size_t(slot)] ? app::suddenOf(from) : app::SaveSlot(); sudden.good) return [self offer:sudden or:from];
    [self continueFrom:back ? from.earlier[size_t(earlier)].file : from.goOnWith() back:back];
}

// The app ended where nothing could be saved, and there is something newer than the last save. Asked until one is chosen, but
// never of who has played since: it would undo a death.
- (void)offer:(app::SaveSlot)sudden or:(app::SaveSlot)last {
    NSString* when = [NSDateFormatter localizedStringFromDate:[NSDate dateWithTimeIntervalSince1970:NSTimeInterval(sudden.info.savedAt)]
                                                    dateStyle:NSDateFormatterNoStyle
                                                    timeStyle:NSDateFormatterShortStyle];
    const std::string file = last.goOnWith();
    __weak GameViewController* weak = self;
    [self showPanel:@"The app ended before it could save"
               body:[NSString stringWithFormat:@"You can go on from %@. That may be in the middle of a fight. With your last save you lose %@ more of playing time.", when,
                                               str(app::roughTime(sudden.info.playSeconds - last.info.playSeconds))]];
    [_panel addButton:[@"Go on from " stringByAppendingString:when] primary:YES action:^{ [weak continueFrom:sudden.file back:YES]; }];
    [_panel addButton:@"Last save" primary:NO action:^{ [weak continueFrom:file back:NO]; }];
}

// For whoever is stuck: to where they came into this level, 0, or into the one before it, 1.
- (void)backToEntrance:(int)which of:(int)slot {
    if (_loading || !_campaign) return;
    [self finishSaving];
    const app::SaveSlot from = [self readSlots][size_t(slot)];
    if (size_t(which) >= from.entrances.size() || !from.entrances[size_t(which)].good) return [self continueCampaign:slot earlier:-1];
    const app::SaveSlot& to = from.entrances[size_t(which)];
    if (slot == _slot && [self ownGame]) runlog::line("%s", app::stuckLine(_level->play->game(), to.info).c_str());
    if (slot != _slot) [self useSlot:slot];
    [self continueFrom:to.file back:YES];
}

// `back`: to an earlier one, which is the last save from then on.
- (void)continueFrom:(const std::string&)file back:(BOOL)back {
    std::string error;
    game::SaveInfo info;
    // The same level again needs no loading.
    const BOOL same = _campaign->saved(info, error, file) && _level && _level->campaign == _campaign && _level->play->map() == info.map;
    [self endCampaignLevel:same];
    if (!(back ? _campaign->goBack(file, error) : _campaign->resume(error, file))) {
        _level.reset();
        __weak GameViewController* weak = self;
        [self showPanel:@"Could not load the saved game" body:str(error)];
        [_panel addButton:@"OK" primary:YES action:^{ [weak checkFolder]; }];
        return;
    }
    _begun[size_t(_slot)] = true;
    // Without them the vehicles of the opening are missing, or are not those of the garage.
    if (!same || !_campaign->fits(_level->play->assets())) {
        [self endCampaignLevel:NO];
        return [self loadCampaignLevel];
    }
    if (!_level->play->start(error, _campaign.get())) return [self campaignFailed:error];
    [self enterLevel:_level];
    [self hidePanel];
}

- (void)campaignFailed:(const std::string&)why {
    [self endCampaignLevel:NO];
    __weak GameViewController* weak = self;
    [self showPanel:@"Could not load this place" body:str(why)];
    [_panel addButton:@"Send a report" primary:NO action:^{ [weak sendFeedback]; }];
    [_panel addButton:@"OK" primary:YES action:^{ [weak checkFolder]; }];
}

- (void)loadCampaignLevel {
    const std::string missing = _campaign->missingFor(_campaign->map());
    __weak GameViewController* weak = self;
    if (!missing.empty()) {
        runlog::line("Missing for \"%s\": %s", _campaign->map().c_str(), missing.c_str());
        return [self showNotHere:_campaign->map() file:missing];
    }
    for (const LevelRegistry::Entry& e : _levels) {
        if (e.info.id != _campaign->level()) continue;
        const LevelRegistry::Entry copy = e;
        [self loadLevel:&copy campaign:_campaign then:^{ [weak hidePanelUnlessMissing]; }];
        return;
    }
    [self campaignFailed:"The place \"" + _campaign->map() + "\" is not in this copy of the game."];
}

// ---- Something to try, beside the game. Its campaign keeps nothing, see Campaign::trying.

// A game of the player's is played, and not only looked at or tried.
- (BOOL)ownGame {
    return _level && _level->campaign && _level->campaign->keeps();
}

- (void)tryOut:(std::string)name {
    if (_loading || !_campaign) return;
    __weak GameViewController* weak = self;
    // On disk before anything else happens, so that it is there to go back to whatever comes.
    if ([self ownGame] && _level->play->game().canLeave()) [self save];
    [self finishSaving];
    std::shared_ptr<game::Campaign> c = _campaign->trying(name, arc4random());
    if (!c) {
        [self showPanel:@"This cannot start" body:@"It needs files that are missing from your copy of the game."];
        [_panel addButton:@"OK" primary:YES action:^{ [weak checkFolder]; }];
        return;
    }
    runlog::line("Trying \"%s\"", name.c_str());
    const std::string missing = c->missingFor(c->map());
    if (!missing.empty()) return [self showNotHere:c->map() file:missing];
    _tryWatch = game::TryOutWatch(*game::findTryOut(name));
    // Once more the same, with the level still there.
    if (_level && _level->campaign && !_level->campaign->keeps() && _level->play->map() == c->map() && c->fits(_level->play->assets())) {
        std::string error;
        [self endCampaignLevel:YES];
        _level->campaign = c;
        if (!_level->play->start(error, c.get())) return [self campaignFailed:error];
        [self enterLevel:_level];
        return [self hidePanel];
    }
    for (const LevelRegistry::Entry& e : _levels) {
        if (e.info.id != c->level()) continue;
        const LevelRegistry::Entry copy = e;
        [self endCampaignLevel:NO];
        [self loadLevel:&copy campaign:c then:^{ [weak hidePanelUnlessMissing]; }];
        return;
    }
    [self campaignFailed:"The place \"" + c->map() + "\" is not in this copy of the game."];
}

- (void)tryOver {
    if (_loading || !_level || !_level->campaign || _level->campaign->keeps() || !_panel.hidden || self.presentedViewController) return;
    const std::string name = _level->campaign->tried();
    const game::TryOut* const what = game::findTryOut(name);
    const int latest = app::latestSlot(app::readSlots([self saveFolder]), [self lastSlot]);
    [self endCampaignLevel:NO];
    _panelBlocksPlay = YES;
    __weak GameViewController* weak = self;
    [self showPanel:what ? str(what->title) : @"" body:@"That was it. Nothing from this is saved."];
    [_panel addButton:@"Play again" primary:YES action:^{ [weak tryOut:name]; }];
    [_panel addButton:@"Try something else" primary:NO action:^{ [weak openMenuAt:app::MenuPage::TryOut]; }];
    if (latest >= 0) [_panel addButton:@"Back to my game" primary:NO action:^{ [weak continueCampaign:latest earlier:-1]; }];
    else [_panel addButton:@"To the menu" primary:NO action:^{ [weak openMenuAt:app::MenuPage::Game]; }];
}

- (void)save {
    if (![self ownGame]) return;
    [self write:[self packed] of:_level->campaign];
}

// The part of saving that the game has to wait for. The log tells how long, where it was long enough to be noticed.
- (std::vector<uint8_t>)packed {
    const CFTimeInterval begun = CACurrentMediaTime();
    std::vector<uint8_t> packed = _level->campaign->pack(_level->play->game());
    if (const double ms = (CACurrentMediaTime() - begun) * 1000; ms > 5) runlog::line("Packing a save took %.1f ms", ms);
    return packed;
}

- (void)write:(std::vector<uint8_t>)packed of:(std::shared_ptr<game::Campaign>)campaign {
    if (!campaign->keeps()) return;
    if (_savingTo) [self finishSaving];  // it may be another file from then on
    const int slot = _slot;  // by the time it is written another game may have been begun
    dispatch_async(_saver, ^{
        std::string error;
        const bool ok = campaign->write(packed, error);
        dispatch_async(dispatch_get_main_queue(), ^{
            if (ok) self->_savedTime = CACurrentMediaTime(), self->_toldNotSaved = 0, [self rememberSlot:slot];
            else [self couldNotSave:error];
        });
    });
}

// Beside the real save and more often, see game::suddenSave. Nobody is told if it fails.
- (void)saveForSuddenEnd {
    if (![self ownGame] || _savingTo) return;
    const std::shared_ptr<game::Campaign> campaign = _level->campaign;
    const std::vector<uint8_t> packed = [self packed];
    dispatch_async(_saver, ^{
        std::string error;
        if (!campaign->writeSudden(packed, error)) runlog::line("Could not save for a sudden end: %s", error.c_str());
    });
}

// Before the file is read, or the app may be gone.
- (void)finishSaving {
    dispatch_sync(_saver, ^{});
    if (const std::shared_ptr<SavingTo> done = _savingTo) [self savedTo:done];
}

- (void)couldNotSave:(const std::string&)error {
    runlog::line("Could not save: %s", error.c_str());
    if (self.presentedViewController || ![self uncovered]) return;
    __weak GameViewController* weak = self;
    // Not each time that it tries.
    if (_toldNotSaved > 0 && CACurrentMediaTime() - _toldNotSaved < 600) return;
    _toldNotSaved = CACurrentMediaTime();
    [self showPanel:@"Could not save" body:str(app::saveFailedText(error))];
    [_panel addButton:@"OK" primary:YES action:^{ [weak hidePanel]; }];
}

// The player took a way out, and the picture is black.
- (void)travel {
    if (_loading || !_level || !_level->campaign) return;
    if (![self ownGame]) return [self tryOver];
    if (!_level->play->game().leaving()) return;  // asked for by a frame before the game was begun anew
    _campaign = _level->campaign;
    _campaign->leave(_level->play->game());
    // Loading takes the most memory of all. Should the app end there, the way is not lost.
    [self write:_campaign->pack() of:_campaign];
    [self endCampaignLevel:NO];
    [self finishSaving];
    [self loadCampaignLevel];
}

// The level can be played, but some of it has no picture. Says so once.
- (void)hidePanelUnlessMissing {
    std::string list;
    for (const std::string& f : _level->missing) list += "\n" + f;
    if (list.empty() || list == _missingTold) return [self hidePanel];
    _missingTold = list;
    _panelBlocksPlay = NO;
    runlog::line("Missing files:%s", list.c_str());
    __weak GameViewController* weak = self;
    [self showPanel:@"Some files are missing"
               body:[@"Without these files, parts of this place have a plain color. To add them, choose “Copy more of the game” in the menu.\n" stringByAppendingString:str(list)]];
    [_panel addButton:@"Play" primary:YES action:^{ [weak hidePanel]; }];
}

- (void)openArms {
    if (_loading || self.presentedViewController || !_panel.hidden) return;
    std::vector<game::Game::Choice> all;
    if (_hudPreview) all = {{"a", "First weapon", true, {{"a1", "Rounds", 38, true}, {"a2", "Other rounds", 6, false}}}, {"b", "Second weapon", false, {{"b1", "Bolts", 12, true}}}, {"", "To throw", false, {{"c1", "Grenades", 3, true}, {"c2", "Wingsticks", 5, false}}}, {"", "To use", false, {{"d1", "Bandages", 2, false}, {"d2", "Sentry Turret", 1, false}}}};
    else if (_level && _level->play && _level->play->game().playerAlive() && !_level->play->game().driving()) all = app::quickChoices(_level->play->game());
    [_gameButtons releaseAll];
    _arms.showsFocus = _usingPad;
    _armsKeys.hold();
    [_arms open:std::move(all)];
}

- (void)chooseArm:(const std::string&)weapon with:(const std::string&)ammo {
    if (_hudPreview) _preview.weapon = weapon, _preview.ammo = ammo;
    else if (_level && _level->play) _level->play->game().choose(weapon, ammo);
}

- (void)useThing:(const std::string&)item {
    if (_hudPreview) return;
    if (!_level || !_level->play) return;
    game::Game& g = _level->play->game();
    if (game::isWeapon(item)) g.selectWeapon(item);
    else if (game::isThrowable(item)) g.selectThrowable(item);
    else if (!g.usable(item).empty()) g.useItem(item);
    else if (game::isBandage(item)) _healQueued = YES;
}

- (void)pick:(NSInteger)index {
    if (index < 0 || size_t(index) >= _levels.size()) return;
    LevelRegistry::Entry e = _levels[size_t(index)];
    [self loadLevel:&e campaign:nullptr then:^{ [self hidePanelUnlessMissing]; }];
}

// Null `entry` means the built-in level. On failure the previous level stays.
- (void)loadLevel:(const LevelRegistry::Entry*)entry then:(void (^)(void))done {
    [self loadLevel:entry campaign:nullptr then:done];
}

- (void)loadLevel:(const LevelRegistry::Entry*)entry campaign:(std::shared_ptr<game::Campaign>)campaign then:(void (^)(void))done {
    if (_loading) return;
    _loading = YES;
    _loadedAway = NO;
    // The checks mean the levels of a game, not the room behind the menu, which comes first at every start.
    if (campaign) ++_loadsBegun;
    const double longer = campaign ? _loadTakes : 0;
    dispatch_semaphore_t const meddled = campaign && !_inLoad.empty() ? _meddled : nil;
    if (_level && _level->campaign && _level->play->game().canLeave()) [self save];
    [self tellRun:_report.end()];
    runlog::forgetPeak();  // what is loaded now counts for the new level
    [_loadingView beginTitle:entry ? str(entry->info.title) : @"Test level" pad:_usingPad kind:[self padKind]];
    [self showLoading];
    const std::string title = entry ? entry->info.title : "Test level";
    runlog::level(title);
    runlog::did("on the way to \"" + title + "\"");
    runlog::phase("Loading \"" + title + "\"");
    // A large level needs the memory of the one before it, and every one does where pages are not compressed.
    const size_t left = [Diagnostics bytesFree];
    if (entry && left && (left < kRoomForTwo || _renderer->blockFormats() == BlockFormats::None) && _level) {
        runlog::line("Letting go of \"%s\" first, %zu MB free", _level->name.c_str(), left / kMegabyte);
        _level.reset();
        [_townView forgetPictures];
        [self forgetMap];
    }
    const size_t before = _level && _level->gpu ? _level->gpu->bytes : 0;
    const int kept = before ? 1 : 0;
    const BOOL effects = _effects, onGlass = _onGlass, blasts = _blasts, air = _air;
    const bool haze = [NSUserDefaults.standardUserDefaults boolForKey:@"RageHaze"];  // hot air bends what is behind it; not for players yet
    const game::CarWishes wishes = campaign ? campaign->carWishes() : game::CarWishes();
    const std::string language = [self language];
    BOOL builtIn = !entry;
    const bool opening = campaign && campaign->opening();
    const std::set<std::string> tripLayers = campaign ? campaign->tripLayers() : std::set<std::string>{};
    LevelRegistry::Entry e = entry ? *entry : LevelRegistry::Entry{};
    std::string folder = _gameFolder ? _gameFolder.fileSystemRepresentation : "";
    MetalRenderer* renderer = _renderer.get();
    using Part = app::LoadProgress::Part;
    void (^tell)(Part, float) = ^(Part part, float done) {
        dispatch_async(dispatch_get_main_queue(), ^{
            if (self->_loading) [self->_loadingView setPart:part done:done];
        });
    };
    if (meddled) {
        __weak GameViewController* weak = self;
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC / 2), dispatch_get_main_queue(), ^{ [weak meddle]; });
    }
    dispatch_async(_loader, ^{
        runlog::guardThread();
        auto level = std::make_shared<Level>();
        std::string error;
        const bool ok = withMemory([&] {
        bool ok = true;
        @autoreleasepool {
            Scene scene;
            if (builtIn) {
                scene = makeTestLevel();
                if (effects) level->hurt = showWounded(scene), showWater(scene, {9, 6, 0.06f}), level->film = showFilm(scene), level->console = showFilm(scene, "tiles", true);
                if (blasts) level->blasts = showBlasts(scene);
                if (air) level->air = showAir(scene);
                if (onGlass) showScreen(scene, level->glass);
                ok = validate(scene, &error);
            } else {
                LoadOptions options;
                // The frames under way hold on to the level that was let go of: what it has would count as taken.
                const CFTimeInterval from = CACurrentMediaTime();
                while (GpuScene::there() > kept && CACurrentMediaTime() - from < 2) std::this_thread::sleep_for(std::chrono::milliseconds(5));
                if (const double waited = CACurrentMediaTime() - from; waited > 0.004) runlog::line("The level before was gone after %.0f ms", waited * 1000);
                // What the level before still holds is free again soon.
                options.memoryBudget = ([Diagnostics bytesFree] + before) / 2;
                options.blockFormats = renderer->blockFormats();
                std::string phase;
                options.progress = [tell, phase](float f, const char* what) mutable {
                    if (what && phase != what) runlog::phase("Loading: " + (phase = what));
                    tell(Part::Level, f);
                    return true;
                };
                if (campaign || game::isPlayable(e.info.id)) {
                    tell(Part::Mission, 0);
                    level->play = std::make_unique<PlaySession>();
                    ok = level->play->load(folder, e.info.id, wishes, opening, tripLayers, language, error);
                    options.bends = haze;
                    if (ok) level->play->addTo(options);
                    options.collision = false;  // that is for looking around
                }
                ok = ok && LevelRegistry::load(e, folder, options, scene, error);
                if (ok && level->play) ok = level->play->bind(scene, error);
                if (ok && level->play) runlog::line("Loading took: %s", level->play->loadTimes().c_str());
                if (ok) runlog::line("Loading took: %s", scene.loadTimes.c_str());
                if (!ok) level->play.reset();  // here, as it may have to wait for a thread of its own
            }
            // Here, so that the app may be away when the GPU has its turn.
            if (longer > 0) std::this_thread::sleep_for(std::chrono::duration<double>(longer));
            if (meddled) dispatch_semaphore_wait(meddled, dispatch_time(DISPATCH_TIME_NOW, 60 * NSEC_PER_SEC));
            if (ok) {
                runlog::phase("Loading: copying to the GPU");
                tell(Part::Graphics, 0);
                level->gpu = renderer->uploadAndRelease(scene, error, [tell](float f) { tell(Part::Graphics, f); });
                ok = level->gpu != nullptr;
            }
            if (ok) {
                runlog::phase("Loading: collision");
                tell(Part::Collision, 0);
                level->name = scene.name;
                level->spawn = scene.spawn;
                level->tuning = CameraTuning::forUnits(scene.unitsPerMeter);
                level->missing = scene.missingFiles;
                level->campaign = campaign;
                level->collision.build(std::move(scene.collision.vertices), std::move(scene.collision.indices));
            }
        }
        return ok;
        }, error);
        if (!ok) level->play.reset(), level->gpu.reset();
        dispatch_async(dispatch_get_main_queue(), ^{
            self->_loading = NO, self->_loadedAway = self->_view.paused;
            std::string why = error;
            [self->_loadingView finish];
            if (level->play) level->play->apply(self->_settings);
            const bool good = ok && (!level->play || level->play->start(why, campaign.get()));
            if (good) {
                runlog::phase("Playing");
                [self enterLevel:level];
                done();
                // Finished while the app was away: nobody is ready then, see setActive.
                if (self->_view.paused && level->play && !self->_hudPreview && [self uncovered]) {
                    level->play->setPaused(true);
                    [self openMenu];
                    self->_unasked = !self->_menuView.hidden;
                }
                return;
            }
            __weak GameViewController* weak = self;
            runlog::level(self->_level ? self->_level->name : "");
            runlog::phase("Loading failed: " + why);
            if (campaign) return [self campaignFailed:why];
            [self showPanel:@"Could not load this place" body:str(why)];
            [self->_panel addButton:@"Send a report" primary:NO action:^{ [weak sendFeedback]; }];
            [self->_panel addButton:@"OK" primary:YES action:^{ [weak hidePanel]; }];
        });
    });
}

- (void)enterLevel:(std::shared_ptr<Level>)level {
    [_townView show:nullptr pad:nil dt:0];  // what it showed belongs to the level before
    _inTown = NO;
    if (level != _level) [_townView forgetPictures];
    _level = level;
    _resolution.reset(), _extras.reset();
    [self updateResolution];
    _report.begin(level->name, [self runState]);
    _reported = NO;
    _pageRoom.begin([self bytesOfPages]);
    if (level->gpu) runlog::line("On the GPU: %zu MB, %zu draws", level->gpu->bytes / kMegabyte, level->gpu->draws.items().size());
    _endShown = _endFilmed = NO, _completeFor = 0, _sprinting = NO, _aimingNow = NO;
    _haptics.reset(), _doings.reset(), _doingsKept.clear();
    _healQueued = NO;
    if (!level->play || level->play->map() != _mapOf) [self forgetMap];
    if (level->play) {
        __weak GameViewController* weak = self;
        level->play->onSoundLost(^(BOOL unplugged) { [weak waitForPlayer:unplugged ? app::Pause::Headphones : app::Pause::Call]; });
    }
    _gameButtons.aiming = NO;
    if (_gameButtons.crouching) [_gameButtons toggleCrouch];
    auto mode = level->collision.empty() && !level->play ? CameraController::Mode::Fly : CameraController::Mode::Walk;
    _camera.reset(level->spawn.position, level->spawn.yaw, level->spawn.pitch, level->tuning, mode);
    // Automation: start flying at a given eye position, "x,y,z,yaw,pitch" in degrees.
    float p[5];
    NSString* pose = [NSUserDefaults.standardUserDefaults stringForKey:@"RagePose"];
    if (pose && sscanf(pose.UTF8String, "%f,%f,%f,%f,%f", p, p + 1, p + 2, p + 3, p + 4) == 5)
        _camera.reset(Vec3{p[0], p[1], p[2] - level->tuning.eyeHeight}, radians(p[3]), radians(p[4]), level->tuning,
                      CameraController::Mode::Fly);
    _show.clear();
    if (_onGlass) _show.screen = level->glass;
    if (_blasts) showBlasts(_show, level->blasts);
    if (_effects) {
        showWounded(_show, level->hurt, {5.5f, 6.4f, 0});
        if (level->film.pixels) _show.pictures.push_back(level->film);
        if (level->console.pixels) _show.pictures.push_back(level->console);
        const Vec3 feet = _camera.feet(), forward{std::cos(_camera.yaw()), std::sin(_camera.yaw()), 0};
        showEffects(_show, feet + forward * (4 * level->tuning.eyeHeight / 1.65f), level->tuning.eyeHeight / 1.65f);
    }
    [self updateModeButton];
}

// ---- The mission ----------------------------------------------------------------------------

- (void)restart {
    if (!_level || !_level->play) return;
    if (_level->campaign && !_level->campaign->keeps()) return [self tryOut:_level->campaign->tried()];
    if (_level->campaign) {
        _campaign = _level->campaign;
        return [self continueCampaign:_slot earlier:-1];
    }
    std::string error;
    if (!_level->play->start(error)) return [self showPanel:@"Could not start this place" body:str(error)];
    [self enterLevel:_level];
    [self hidePanel];
}

// Back to the last save, by itself. If that leads to the same death again and again, there is another way.
- (void)died {
    if (_loading || !_level || !_level->play || ![self uncovered] || self.presentedViewController) return;
    if (!_level->play->game().failed()) return;  // two frames asked for it, and the first was heard
    if (![self ownGame]) return [self restart];
    const game::Story& story = _level->campaign->story();
    if (!_deaths.died(story.map(), story.playSeconds())) return [self restart];
    [self finishSaving];
    const std::vector<app::SaveSlot> to = [self readSlots][size_t(_slot)].entrances;
    if (to.empty() || !to[0].good) return [self restart];
    [self offerWayOutTo:[self titleOf:to[0].info.map] lost:std::max(0.0, story.playSeconds() - to[0].info.playSeconds)];
}

- (void)offerWayOutTo:(std::string)place lost:(double)seconds {
    __weak GameViewController* weak = self;
    const int slot = _slot;
    [self showPanel:@"You keep dying here"
               body:[NSString stringWithFormat:@"If you cannot get any further from the last save, go back to where you entered “%@”. You lose what you did and picked up since then: %@ of playing time.\n\nIn the menu you can also go back further, or change the difficulty.",
                                               str(place), str(app::roughTime(seconds))]];
    [_panel addButton:@"Try again" primary:YES action:^{ [weak restart]; }];
    [_panel addButton:@"Go back" primary:NO action:^{ [weak backToEntrance:0 of:slot]; }];
    [_panel addButton:@"Menu" primary:NO action:^{ [weak openMenu]; }];
}

// The story is over. The save from before its end stays.
- (void)leaveFinishedGame {
    if (!_panel.hidden || self.presentedViewController) return;
    runlog::phase("The game is finished");
    [self finishSaving];
    [self showFolderPanel:nil titled:nil];
}

// Once the end has sunk in.
- (void)showEnd {
    _endShown = YES;
    game::Game& g = _level->play->game();
    const int seconds = int(g.seconds());
    [self showPanel:@"Job complete"
               body:[NSString stringWithFormat:@"Enemies killed: %d. Time: %d min %d s.", g.hud().kills, seconds / 60, seconds % 60]];
    __weak GameViewController* weak = self;
    [_panel addButton:@"Keep exploring" primary:NO action:^{ [weak hidePanel]; }];
    [_panel lastButtonGoesBack];
    [_panel addButton:@"Play again" primary:NO action:^{ [weak restart]; }];
    [_panel addButton:@"Choose a place" primary:YES action:^{ [weak openMenuAt:app::MenuPage::Levels]; }];
}

- (BOOL)playing {
    return _hudPreview || (_level && _level->play);
}

- (game::GameInput)gatherGameInput:(float)dt {
    game::GameInput in;
    if (_inTown) {
        // The controller works the shop; only the menu comes before it.
        GCExtendedGamepad* pad = [self gamepad];
        const BOOL menu = pad && pad.buttonMenu.isPressed;
        if (menu && !_padMenuWasDown) [self setUsingPad:YES], [self openMenu];
        _padMenuWasDown = menu, _padHeld = _padCrouchWasDown = _padThingsWasDown = YES;
        return in;
    }
    TouchInput& touch = [_controls input];
    Vec2 move = touch.move(), look = touch.takeLook();
    [_gameButtons addTo:in stickAtEnd:move.y > kRunsFrom];
    look = look * _settings.lookScale(false, _aimingNow);
    const game::HudState::Rise rise = _hudPreview ? _preview.rise : _level->play->game().rising() ? _level->play->game().hud().rise : game::HudState::Rise();
    if (_controls.stickHidden != (_usingPad || rise.on)) _controls.stickHidden = _usingPad || rise.on;  // it would lie under an arrow
    if (rise.on) {
        // Fallen, with the defibrillator to get up again: nothing else counts.
        in.riseLeft = touch.takeSwipe(0), in.riseRight = touch.takeSwipe(1), in.riseHold = touch.bothDown(), in.riseHalf = touch.oneDown();
        if (GCExtendedGamepad* pad = [self gamepad]) {
            const uint8_t l = fourWay({pad.leftThumbstick.xAxis.value, pad.leftThumbstick.yAxis.value}, 0.6f), r = fourWay({pad.rightThumbstick.xAxis.value, pad.rightThumbstick.yAxis.value}, 0.6f);
            if (l) in.riseLeft = l;
            if (r) in.riseRight = r;
            in.riseHold |= pad.leftTrigger.value > 0.4f && pad.rightTrigger.value > 0.4f;
            in.riseHalf |= pad.leftTrigger.value > 0.4f || pad.rightTrigger.value > 0.4f;
            if (l || r || pad.leftTrigger.value > 0.4f || pad.rightTrigger.value > 0.4f) [self setUsingPad:YES];
            const BOOL menu = pad.buttonMenu.isPressed;
            if (menu && !_padMenuWasDown) [self openMenu];
            _padMenuWasDown = menu, _padHeld = _padCrouchWasDown = _padThingsWasDown = YES;
        }
        return in;
    }
    touch.forgetSwipes();
    if (GCExtendedGamepad* pad = [self gamepad]) {
        const Vec2 l = applyDeadZone({pad.leftThumbstick.xAxis.value, pad.leftThumbstick.yAxis.value}, 0.12f);
        const Vec2 r = applyDeadZone({pad.rightThumbstick.xAxis.value, pad.rightThumbstick.yAxis.value}, 0.10f);
        move = move + l;
        if (!_arms.hidden) {
            // The quick choice has the controller, but for the stick that walks.
            app::PadState s;
            s.x = pad.rightThumbstick.xAxis.value, s.y = pad.rightThumbstick.yAxis.value;
            s.up = pad.dpad.up.isPressed, s.down = pad.dpad.down.isPressed, s.left = pad.dpad.left.isPressed, s.right = pad.dpad.right.isPressed;
            s.accept = pad.buttonA.isPressed, s.back = pad.buttonB.isPressed, s.close = pad.buttonMenu.isPressed;
            s.nextTab = pad.rightShoulder.isPressed, s.previousTab = pad.leftShoulder.isPressed;
            const std::vector<app::MenuKey> keys = _armsKeys.update(s, dt);
            if (!keys.empty()) [self setUsingPad:YES];
            for (const app::MenuKey k : keys) [_arms key:k];
            _padHeld = _padCrouchWasDown = _padMenuWasDown = _padThingsWasDown = _padAimWasDown = YES, _weaponFor = -1;
            in.right = clampf(move.x, -1, 1), in.forward = clampf(move.y, -1, 1);
            in.yaw = look.x, in.pitch = look.y * _settings.pitchSign();
            return in;
        }
        const float speed = 3.0f * length(r) * dt * _settings.lookScale(true, _aimingNow);
        look = look + Vec2{-r.x * speed, r.y * speed * 0.7f};
        const BOOL a = pad.buttonA.isPressed, b = pad.buttonB.isPressed, x = pad.buttonX.isPressed, y = pad.buttonY.isPressed;
        const BOOL menu = pad.buttonMenu.isPressed, things = pad.buttonOptions.isPressed;
        const bool driving = _hudPreview ? _preview.driving : _level->play->game().driving();
        const bool offer = _hudPreview ? _preview.offer : _level->play->game().people() && _level->play->game().people()->offer();
        if (!a && !b && !x && !y) _padHeld = NO;
        if (offer) {
            if (!_padHeld) in.accept |= a, in.decline |= b;
            if (a || b) _padHeld = YES;
        } else if (driving) {
            _weaponFor = -1;  // the button is the trigger here
            in.throttle = pad.rightTrigger.value - pad.leftTrigger.value;
            if (!_padHeld) in.boost |= a, in.handbrake |= x || b, in.use |= y;
            in.recover |= pad.dpad.up.isPressed;
            in.fire |= pad.rightShoulder.isPressed;
            in.nextWeapon |= pad.leftShoulder.isPressed;
            in.throwItem |= pad.dpad.left.isPressed || pad.rightThumbstickButton.isPressed;
            in.nextThrowable |= pad.dpad.right.isPressed;
            in.heal |= pad.dpad.down.isPressed;
        } else {
            in.fire |= pad.rightTrigger.value > 0.4f;
            const BOOL aim = pad.leftTrigger.value > 0.4f;
            if (_settings.aimHolds(true)) in.aim |= aim;
            else if (aim && !_padAimWasDown) _gameButtons.aiming = !_gameButtons.aiming, in.aim = _gameButtons.aiming;
            _padAimWasDown = aim;
            if (_padHeld) {
                // meant for something else
            } else if (_remote) {
                in.boost |= a, in.handbrake |= x || b, in.use |= y;
            } else if (_seated) {
                in.use |= y;
            } else {
                in.reload |= x, in.use |= y;
                if (_settings.crouchHolds()) in.crouch |= b;
                else if (b && !_padCrouchWasDown) [_gameButtons toggleCrouch], in.crouch = _gameButtons.crouching;
                // Up first; the next press jumps. As on the glass.
                if (a && _gameButtons.crouching) [_gameButtons toggleCrouch], in.crouch = NO, _padHeld = YES;
                else in.jump |= a;
            }
            in.heal |= pad.dpad.up.isPressed;
            in.previousWeapon |= pad.dpad.down.isPressed;
            (_scoped ? in.nextScope : in.nextAmmo) |= pad.dpad.left.isPressed;
            (in.aim ? in.gadget : in.nextThrowable) |= pad.dpad.right.isPressed;
            // Short: the next one. Held: all of them to choose from.
            if (pad.rightShoulder.isPressed) {
                if (_weaponFor >= 0 && (_weaponFor += dt) > 0.35f) _weaponFor = -1, [self setUsingPad:YES], [self openArms];
            } else {
                in.nextWeapon |= _weaponFor > 0;
                _weaponFor = 0;
            }
            in.throwItem |= pad.leftShoulder.isPressed;
            in.melee |= pad.rightThumbstickButton.isPressed;
        }
        if (menu && !_padMenuWasDown) [self openMenu];
        if (things && !_padThingsWasDown) [self openThings];
        // Pressing the stick starts a run that lasts until it is let go.
        if (pad.leftThumbstickButton.isPressed) _sprinting = YES;
        if (length(l) > 0 || length(r) > 0 || pad.rightTrigger.value > 0.4f || pad.leftTrigger.value > 0.4f || a || b || x || y || pad.rightShoulder.isPressed ||
            pad.leftShoulder.isPressed || menu || things || pad.dpad.up.isPressed || pad.dpad.down.isPressed || pad.dpad.left.isPressed || pad.dpad.right.isPressed)
            [self setUsingPad:YES];
        _padCrouchWasDown = b, _padMenuWasDown = menu, _padThingsWasDown = things;
    }
    if (move.y < 0.3f) _sprinting = NO;
    in.right = clampf(move.x, -1, 1);
    in.forward = clampf(move.y, -1, 1);
    // On the glass the stick pushed all the way forward runs.
    in.sprint = _sprinting || (!_usingPad && in.forward > kRunsFrom);
    in.yaw = look.x;
    in.pitch = look.y * _settings.pitchSign();
    in.heal |= _healQueued;
    _healQueued = NO;
    return in;
}

// The controls and what they show, over the test level: for checking them without game files.
- (MoveInput)previewInput:(float)dt {
    const game::GameInput g = [self gatherGameInput:dt];
    const bool now[4] = {g.fire, g.reload, g.jump, g.use};
    const bool before[4] = {_previewBefore.fire, _previewBefore.reload, _previewBefore.jump, _previewBefore.use};
    for (int i = 0; i < 4; ++i) _previewTaps[i] += now[i] && !before[i];
    if (now[0] && !before[0] && _preview.clip > 0) --_preview.clip;
    if (now[1]) _preview.clip = 12;
    if (g.heal) _preview.health = 100, _preview.bandages = 0;
    _preview.aim = g.aim, _preview.crouching = g.crouch;
    _preview.scope = g.aim, _preview.scopeLevels = 2;
    static constexpr bool game::GameInput::* const more[7] = {&game::GameInput::nextWeapon, &game::GameInput::throwItem, &game::GameInput::melee, &game::GameInput::boost,
                                                              &game::GameInput::handbrake,  &game::GameInput::accept,    &game::GameInput::decline};
    for (int i = 0; i < 7; ++i) _previewMore[i] += g.*more[i] && !(_previewBefore.*more[i]);
    if (g.accept || g.decline) _preview.offer = false;
    if (game::HudState::Rise& r = _preview.rise; r.on) {
        r.leftDone |= g.riseLeft == r.left, r.rightDone |= g.riseRight == r.right;
        if (r.arrows && r.leftDone && r.rightDone) {
            r.arrows = false, r.aiming = true, r.charge = 0.8f, r.light = 0.35f, r.mark = 0.7f;
            _preview.text = "Tap when the light is in the ring", _preview.textPad = "Pull a trigger when the light is in the ring";
        }
    }
    _previewBefore = g;
    MoveInput in;
    in.forward = g.forward, in.right = g.right, in.yaw = g.yaw, in.pitch = g.pitch, in.jump = g.jump, in.fast = g.sprint;
    return in;
}

// ---- Input ----------------------------------------------------------------------------------

- (void)actionDown:(UIButton*)b {
    if (b == _downButton) _downHeld = YES;
    else _upHeld = _jumpQueued = YES;
}
- (void)actionUp:(UIButton*)b {
    if (b == _downButton) _downHeld = NO;
    else _upHeld = NO;
}

- (void)toggleMode {
    bool fly = _camera.mode() == CameraController::Mode::Fly;
    if (fly && _level && _level->collision.empty()) return;  // nothing to walk on
    _camera.setMode(fly ? CameraController::Mode::Walk : CameraController::Mode::Fly);
    [self updateModeButton];
}

- (void)updateModeButton {
    bool fly = _camera.mode() == CameraController::Mode::Fly;
    [_modeButton setImage:[UIImage systemImageNamed:fly ? @"figure.walk" : @"airplane"] forState:UIControlStateNormal];
    _modeButton.accessibilityLabel = fly ? @"Walk" : @"Fly";
    _upButton.accessibilityLabel = fly ? @"Up" : @"Jump";
    _downButton.hidden = !fly;
    _downHeld = _upHeld = _jumpQueued = NO;
}

- (void)updateControlsVisibility {
    BOOL panel = _panel && _menuView && ![self uncovered], playing = [self playing];
    if (_inTown) panel = YES;  // it has its own buttons
    _hud.hidden = panel;
    _controls.hidden = panel;
    _controls.stickHidden = _usingPad;
    _actionButtons.hidden = panel || _usingPad || playing;
    _topButtons.hidden = panel;
    _modeButton.hidden = playing;
    _thingsButton.hidden = !_level || !_level->play;
    _townView.usingPad = _usingPad;
    _menuView.showsFocus = _panel.showsFocus = _film.usingPad = _usingPad;
    _gameHud.usingPad = _arms.showsFocus = _usingPad;
    _gameHud.padKind = _townView.padKind = [self padKind];
    _gameHud.hidden = panel || !playing;
    _gameButtons.hidden = panel || !playing || _usingPad;
    if (_gameButtons.hidden) [_gameButtons releaseAll], _gameButtons.aiming = NO;
    if ((panel || !playing) && !_arms.hidden) [_arms close];
    if (_controls.hidden) [_controls input].cancelAll();
    if (_actionButtons.hidden) _upHeld = _downHeld = _jumpQueued = NO;
}

// On-screen controls step aside once a controller is used, not merely connected, and come back at
// the first touch.
- (void)setUsingPad:(BOOL)pad {
    if (pad) _padInUse = [self gamepad].controller;
    if (pad == _usingPad) return;
    _usingPad = pad;
    [self updateControlsVisibility];
}
// Its batteries may be empty in the middle of a fight.
- (void)controllerLeft:(NSNotification*)note {
    // Another one that only lay there: nothing changes. But if it was the one in use, the game waits even if there is
    // another: that one is in nobody's hands.
    GCController* const used = _padInUse;
    const BOOL there = used && [GCController.controllers containsObject:used];
    if (note.object && note.object != used && there) return;
    runlog::line("The controller in use is gone");
    if (_usingPad) [self waitForPlayer:app::Pause::Controller];
    [self setUsingPad:NO];
}

// Something took the game out of the player's hands: it waits in its menu.
- (void)waitForPlayer:(app::Pause)why {
    // With a call that fills the screen, the app has left the front before it is told why.
    if (_unasked && !_menuView.hidden) {
        if (_pausedBy == app::Pause::None) _pausedBy = why, [self refreshMenuUnasked];
        return;
    }
    if (_loading || _hudPreview || !_level || (!_level->play && !_testSound) || ![self uncovered] || self.presentedViewController) return;
    runlog::line("%s", app::pauseText(why));
    _pausedBy = why;
    [self openMenu];
    _unasked = YES;
    // Whoever was just shooting would press what is under the thumb now.
    _quietUntil = CACurrentMediaTime() + kQuiet;
    _menuView.userInteractionEnabled = NO;
    __weak GameViewController* weak = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, int64_t(kQuiet * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        GameViewController* me = weak;
        if (me && CACurrentMediaTime() >= me->_quietUntil - 0.05) me->_menuView.userInteractionEnabled = YES;
    });
}

- (app::PadKind)padKind {
    NSString* category = [NSUserDefaults.standardUserDefaults stringForKey:@"RagePadKind"] ?: [self gamepad].controller.productCategory;
    return app::padKind(category.UTF8String ?: "");
}

// Another one, or the first: its buttons may have other names. iOS keeps some of them for itself, unless asked.
- (void)controllerCame {
    if (GCExtendedGamepad* pad = [self gamepad]) {
        pad.buttonMenu.preferredSystemGestureState = GCSystemGestureStateAlwaysReceive;
        pad.buttonOptions.preferredSystemGestureState = GCSystemGestureStateAlwaysReceive;
    }
    [self updateControlsVisibility];
    [self refreshMenuUnasked];
}

- (GCExtendedGamepad*)gamepad {
    // One that is gone may still be the current one for a while, with its stick where it was.
    NSArray<GCController*>* const all = GCController.controllers;
    GCController* const current = GCController.current;
    if (current.extendedGamepad && [all containsObject:current]) return current.extendedGamepad;
    for (GCController* c in all)
        if (c.extendedGamepad) return c.extendedGamepad;
    return nil;
}

- (MoveInput)gatherInput:(float)dt {
    MoveInput in;
    TouchInput& touch = [_controls input];
    Vec2 move = touch.move(), look = touch.takeLook();
    look = look * _settings.lookScale(false, false);
    in.jump = _jumpQueued;
    _jumpQueued = NO;
    in.up = (_upHeld ? 1.0f : 0.0f) - (_downHeld ? 1.0f : 0.0f);

    if (GCExtendedGamepad* pad = [self gamepad]) {
        Vec2 l = applyDeadZone({pad.leftThumbstick.xAxis.value, pad.leftThumbstick.yAxis.value}, 0.12f);
        Vec2 r = applyDeadZone({pad.rightThumbstick.xAxis.value, pad.rightThumbstick.yAxis.value}, 0.10f);
        move = move + l;
        float speed = 3.0f * length(r) * dt * _settings.lookScale(true, false);  // gentle near the centre, 3 rad/s at the edge
        look = look + Vec2{-r.x * speed, r.y * speed * 0.7f};
        in.jump = in.jump || pad.buttonA.isPressed;
        in.up += (pad.buttonA.isPressed ? 1.0f : 0.0f) - (pad.buttonB.isPressed ? 1.0f : 0.0f);
        in.fast = pad.leftThumbstickButton.isPressed || pad.leftShoulder.isPressed || pad.rightTrigger.value > 0.5f;
        BOOL mode = pad.buttonY.isPressed, menu = pad.buttonMenu.isPressed;
        if (mode && !_padModeWasDown) [self toggleMode];
        if (menu && !_padMenuWasDown) [self openMenu];
        if (length(l) > 0 || length(r) > 0 || pad.buttonA.isPressed || pad.buttonB.isPressed || mode) [self setUsingPad:YES];
        _padModeWasDown = mode;
        _padMenuWasDown = menu;
    }
    in.right = clampf(move.x, -1, 1);
    in.forward = clampf(move.y, -1, 1);
    in.up = clampf(in.up, -1, 1);
    in.yaw = look.x;
    in.pitch = look.y * _settings.pitchSign();
    return in;
}

// ---- Frame ----------------------------------------------------------------------------------

- (void)mtkView:(MTKView*)view drawableSizeWillChange:(CGSize)size {
    runlog::line("Picture: %.0f x %.0f", size.width, size.height);
}

- (void)drawInMTKView:(MTKView*)view {
    CFTimeInterval now = CACurrentMediaTime();
    float dt = _lastFrame > 0 ? float(std::min(now - _lastFrame, 0.1)) : 1 / 60.0f;
    const double since = _lastFrame > 0 ? (now - _lastFrame) * 1000 : 0;
    _worstMs = std::max(_worstMs, since);
    _lastFrame = now;

    FrameCamera cam;
    if (!_loadingView.hidden) [_loadingView advance:dt];
    if (!_script.empty()) [self playScript:dt];
    if (!_film.hidden) [_film step:dt];
    if (self.presentedViewController || !_menuView.hidden || !_panel.hidden || !_film.hidden) [self driveMenuWithPad:dt];
    BOOL playing = [self uncovered] && !self.presentedViewController;
    if (_testSound && _testSounding != playing) [self setTestSounding:playing];
    if (_testSounding) [_testSound look];
    const DynamicFrame* moving = nullptr;
    if (_level && _level->play) {
        PlaySession& play = *_level->play;
        if (!_happens.empty()) [self watchForThumb:dt playing:playing];
        play.setPaused(!playing);
        const game::GameInput in = playing ? [self gatherGameInput:dt] : game::GameInput();
        play.update(dt, in);
        game::Screen* screen = playing ? play.game().screen() : nullptr;
        if ((screen != nullptr) != _inTown) {
            _inTown = screen != nullptr;
            [self updateControlsVisibility];
        }
        [_townView show:screen pad:[self gamepad] dt:dt];
        const game::GameView v = play.game().picture();
        game::HudState hud = play.game().hud();
        _aimingNow = hud.aim > 0.5f;
        if (playing)
            for (const std::string& d : _doings.look(hud, in, play.game().playerFeet(), dt)) runlog::did(d);
        if (playing && _settings.vibration) {
            GCController* shaking = _usingPad ? [self gamepad].controller : nil;
            for (const app::Haptic& h : _haptics.update(hud, dt)) [_phoneHaptics play:h controller:shaking];
        } else {
            _haptics.reset();
        }
        if (!_settings.hints) hud.hintTitle.clear(), hud.hintTouch.clear(), hud.hintPad.clear();
        else if (_settings.leftHanded) hud.hintTouch = app::forHand(std::move(hud.hintTouch), true);
        if (!_settings.subtitles) hud.subtitle.clear(), hud.speaker.clear();
        cam.view = game::viewMatrix(v);
        cam.eye = v.eye, cam.fovY = v.fovY, cam.nearPlane = _level->tuning.nearPlane;
        moving = &play.frame();
        [_gameHud keepClearOf:_gameButtons.hidden ? nullptr : &[_gameButtons layout]];
        [_gameHud show:hud fovY:v.fovY];
        [_gameButtons show:hud];
        _scoped = hud.scope, _seated = hud.seated, _remote = hud.remote;
        if (!_arms.hidden && (hud.dead || hud.driving || hud.film || hud.offer)) [_arms close];
        if (_level->campaign && playing) {
            if (!_level->campaign->keeps()) {
                if (_tryWatch.step(play.game()) && !_loading) dispatch_async(dispatch_get_main_queue(), ^{ [self tryOver]; });
            } else if (play.game().leaving()) dispatch_async(dispatch_get_main_queue(), ^{ [self travel]; });
            else if (play.game().takeSaveWish()) [self save];
            else if (play.game().takeSpareWish()) [self saveForSuddenEnd];
        }
        if (hud.theEnd && playing && !_endFilmed && !_loading) {
            _endFilmed = YES;
            if (const std::string film = [self filmNamed:app::kClosingFilm]; !film.empty()) dispatch_async(dispatch_get_main_queue(), ^{ [self playFilm:film then:^{ [self hidePanel]; }]; });
        }
        if (playing && play.game().failed() && !_loading) dispatch_async(dispatch_get_main_queue(), ^{ [self died]; });
        if (playing && play.game().finished() && !_loading) dispatch_async(dispatch_get_main_queue(), ^{ [self leaveFinishedGame]; });
        if (hud.complete && !_level->campaign && !_endShown && playing && (_completeFor += dt) > 7) [self showEnd];
    } else if (_level) {
        MoveInput in;
        if (playing) in = _hudPreview ? [self previewInput:dt] : [self gatherInput:dt];
        if (playing && _autoWalk > 0) in.forward = 1, _autoWalk -= dt;
        _camera.update(dt, in, &_level->collision);
        cam.nearPlane = _level->tuning.nearPlane;
        if (_hudPreview) {
            [_gameHud keepClearOf:_gameButtons.hidden ? nullptr : &[_gameButtons layout]];
            [_gameHud show:_preview fovY:cam.fovY];
            [_gameButtons show:_preview];
            if (_previewScreen && _previewScreen->closed()) _previewScreen.reset();
            game::Screen* screen = playing ? _previewScreen.get() : nullptr;
            if ((screen != nullptr) != _inTown) {
                _inTown = screen != nullptr;
                [self updateControlsVisibility];
            }
            [_townView show:screen pad:[self gamepad] dt:dt];
        }
    }
    if (!moving) {
        cam.view = _camera.view();
        cam.eye = _camera.eye();
    }
    if (!moving && _air && _level && _level->air != kNone) _show.screen.clear(), showAir(_level->air, cam.view, cam.eye, cam.fovY, _show.screen);
    if (!moving && (_effects || _onGlass || _blasts || _air)) moving = &_show;
    // The capture is taken in the first frame, at time 0.
    cam.time = pictureTime(_time);
    _time += dt;
    std::shared_ptr<GpuScene> gpu = _level ? _level->gpu : nullptr;
    if (gpu && playing && !_loading) {
        const bool warm = NSProcessInfo.processInfo.thermalState >= NSProcessInfoThermalStateSerious;
        const bool fading = _extras.fading();
        if (_extras.add(float(_renderer->stats().gpuMs), _resolution.budget(), _settings.pictureScale() == 0 && _resolution.behind(), _settings.pictureScale() == 0 && _resolution.farBehind(), warm, dt)) {
            [self updateResolution];
            runlog::line("Effects %s, heat %s, gpu %.1f ms of %.1f, this frame %.1f ms, picture %.0f%%",
                         _extras.on() ? "up: all that is set" : _extras.least() ? "down to the least: little smoke, no shadows" : "down: no glare, reflections, lights on walls",
                         heatName(), _renderer->stats().gpuMs, double(_resolution.budget()), double(dt) * 1000, double([self pictureScale]) * 100);
        } else if (fading) [self updateQuality];
    }
    if (gpu && playing && !_loading && _settings.pictureScale() == 0 && !_extras.mayHelp(float(_renderer->stats().gpuMs), _resolution.budget()) && _resolution.add(float(_renderer->stats().gpuMs), dt)) [self updateResolution];
    [self watchOnePass:gpu != nullptr];
    _renderer->skipBehindWalls(_settings.walls == app::Walls::Automatic ? _walls.on() : _settings.walls == app::Walls::On);
    _renderer->draw(view, gpu, cam, moving);
    double cpu = (CACurrentMediaTime() - now) * 1000;
    _cpuMs += (cpu - _cpuMs) * 0.05;
    if (playing) _cpuTimes.add(cpu - _renderer->waitedMs());
    // The first one after a menu took as long as that did.
    const BOOL counts = playing && gpu && !_loading;
    if (counts && _reported) _report.frame(since, cpu - _renderer->waitedMs(), _renderer->stats().gpuMs);
    _reported = counts;
    if (playing && gpu && !_loading) _walls.add(float(cpu - _renderer->waitedMs()), float(_renderer->stats().gpuMs), dt);
    ++_frames;
    ++_hudFrames;

    if (_wantCapture && gpu) {
        _wantCapture = NO;
        cam.time = 0;
        [self writeCapture:gpu camera:cam moving:moving];
    }
    if (now - _hudTime >= 0.5) {
        if (_hudTime > 0) _fps = _hudFrames / (now - _hudTime);
        _worstShown = _worstMs, _worstMs = 0;
        // Before iOS says anything: its warning can come too late.
        const size_t left = [Diagnostics bytesFree];
        if (left && left < kLowMemory && now - _poolTime > 3) [self giveUpPages:left];
        else if (kPagesComeBack) [self takePagesBack:left at:CACurrentMediaTime()];
        if (counts) [self watchRun];
        if (_loadsLeft > 0) [self loadAgain];
        [self updateSleep];
        if (now - _watchTime > 4) _watchTime = now, [self watchFolder];
        if (playing) [self logFrames:now];
        else [self startLogLine:0];
        _hudTime = now;
        _hudFrames = 0;
        [self updateHud];
    }
}

// For the check in the simulator: a new game again and again, each with its level loaded anew. What is in use after each must
// not climb. Twice a second.
- (void)loadAgain {
    if (_loading || _checks > 0 || !_campaign) return;
    if ([self ownGame]) {
        if (++_loadsWait < 2) return;  // the first pages come
        _loadsWait = 0;
        [_loads addObject:@(std::round(double([Diagnostics bytesInUse]) / 1e6))];
        if (--_loadsLeft == 0) return;
    }
    [self newCampaign:0];
}

- (void)startLogLine:(CFTimeInterval)now {
    _logTime = now, _logWorst = _logFrames = 0;
    _cpuTimes.take(), _renderer->takeGpuTimes(), _renderer->takeWallTimes();
}

// Now and then a line about how it runs.
- (void)logFrames:(CFTimeInterval)now {
    _logWorst = std::max(_logWorst, _worstShown), _logFrames += _hudFrames;
    if (_logTime == 0) return [self startLogLine:now];
    if (now - _logTime < kLogEvery) return;
    const FrameStats& s = _renderer->stats();
    Vec3 f = _level && _level->play ? _level->play->game().playerFeet() : _camera.feet();
    const FrameTimes::Result cpu = _cpuTimes.take(), gpu = _renderer->takeGpuTimes(), walls = _renderer->takeWallTimes();
    const bool chosen = _settings.pictureScale() > 0;
    runlog::line("%s: %.0f of %ld fps, worst frame %.0f ms, cpu %.1f to %.0f ms, gpu %.1f to %.0f ms, picture %.0f%%%s, effects %.0f%%%s, glare %s, reflections %s, lights on walls %s, heat %s, "
                 "walls %s %.1f to %.0f ms in %zu of %.0f pictures, %zu draws left out, %zu draws, %zuk triangles, %zu sprites, pages %zu + %zu waiting, %zu of them in view, in %zu MB, %.1f pixels for each texel or better, %zu MB used, %zu free, at %.0f %.0f %.0f",
                 _level ? _level->name.c_str() : "-", _logFrames / (now - _logTime), long(_view.preferredFramesPerSecond), _logWorst, cpu.mean, cpu.worst,
                 gpu.mean, gpu.worst, double([self pictureScale]) * 100, chosen ? " as set" : "", double(chosen ? 1 : _resolution.effectShare()) * 100,
                 _settings.places ? "" : " without places", s.glare ? "on" : "off", s.reflections ? "on" : "off", s.thrown ? "on" : "off", heatName(),
                 _settings.walls == app::Walls::Automatic ? _walls.trying() ? "on trial" : _walls.on() ? "on" : "off" : _settings.walls == app::Walls::On ? "on as set" : "off as set",
                 walls.mean, walls.worst, walls.count, _logFrames, s.behindWalls, s.drawCalls, s.triangles / 1000, s.sprites, s.pagesLoaded, s.pagesWaiting, s.pagesMissing, s.poolBytes / kMegabyte, double(s.sharpness), [Diagnostics bytesInUse] / kMegabyte, [Diagnostics bytesFree] / kMegabyte, double(f.x),
                 double(f.y), double(f.z));
    _logTime = now, _logWorst = _logFrames = 0;
}

- (void)updateHud {
    if (!_renderer) return;
    const FrameStats& s = _renderer->stats();
    double used = double([Diagnostics bytesInUse]) / 1e6, left = double([Diagnostics bytesFree]) / 1e6;
    NSString* memory = left > 0 ? [NSString stringWithFormat:@"%.0f MB used, %.0f MB free", used, left]
                                : [NSString stringWithFormat:@"%.0f MB used", used];
    // The CPU figure includes waiting for a free frame when the GPU or display is the limit.
    _hud.text = [NSString stringWithFormat:@"%.0f fps   frame %.1f ms   gpu %.1f ms\n%@\n%zu of %zu parts, %.1fk triangles",
                                           _fps, _cpuMs, s.gpuMs, memory, s.drawsVisible, s.drawsTotal, double(s.triangles) / 1000];
    if (Diagnostics.overlay)
        _hud.text = [NSString stringWithFormat:@"%.0f fps   worst frame %.0f ms   cpu %.1f ms   gpu %.1f ms\n%@, at most %.0f MB\n"
                                                "picture %.0f x %.0f (%.0f%%)\n%zu draws, %.0fk triangles, %zu sprites\n"
                                                "pages: %zu loaded, %zu waiting, room %.0f MB",
                                               _fps, _worstShown, _cpuMs, s.gpuMs, memory, double(runlog::peakBytes()) / 1e6,
                                               _view.drawableSize.width, _view.drawableSize.height, double([self pictureScale]) * 100,
                                               s.drawCalls, double(s.triangles) / 1000, s.sprites, s.pagesLoaded, s.pagesWaiting,
                                               double(s.poolBytes) / 1e6];
    else if (!_settings.showFrameRate) _hud.text = @"";
    else if ([self playing]) _hud.text = [NSString stringWithFormat:@"%.0f fps", _fps];
    if (_savedTime > 0 && CACurrentMediaTime() - _savedTime < 2.5) _hud.text = [_hud.text stringByAppendingString:@"\nSaved"];
    std::string error = _renderer->lastGpuError();
    if (error != _gpuErrorTold) runlog::line("GPU error: %s", (_gpuErrorTold = error).c_str());
    if (!error.empty()) _hud.text = [_hud.text stringByAppendingFormat:@"\n%@", str(error)];
    if (!_writeStatus) return;
    Vec3 f = _camera.feet();
    if (_level && _level->play) f = _level->play->game().playerFeet();
    NSDictionary* status = @{
        @"frames" : @(_frames), @"fps" : @(_fps), @"gpuMs" : @(s.gpuMs), @"memoryMB" : @(used),
        @"drawsVisible" : @(s.drawsVisible), @"drawsTotal" : @(s.drawsTotal), @"drawCalls" : @(s.drawCalls),
        @"triangles" : @(s.triangles), @"level" : _level ? str(_level->name) : @"", @"gpuError" : str(error),
        @"feet" : @[ @(f.x), @(f.y), @(f.z) ], @"grounded" : @(_camera.grounded()),
        @"twoPasses" : @(_renderer->twoPasses()), @"onePassFailure" : str(_renderer->onePassFailure()),
        @"device" : _view.device.name, @"nativeBC" : @(_renderer->nativeBC()), @"panel" : @(![self uncovered]), @"menu" : _menuView.hidden ? @"" : str(_menuView.menu.title()), @"settings" : str(_settings.text()),
        @"yaw" : @(_camera.yaw()), @"pitch" : @(_camera.pitch()), @"flying" : @(_camera.mode() == CameraController::Mode::Fly),
        @"controller" : [self gamepad].controller.vendorName ?: @"",
        @"folderFound" : @(_gameFolder != nil),
        @"scale" : @([self pictureScale]), @"pages" : @([self bytesOfPages]), @"pagesTold" : _pagesTold ?: @"", @"pagesKept" : _pagesKept ?: @"", @"pagesSeen" : _pagesSeen ?: @"", @"pagesCopied" : @(_pagesCopied), @"pagesWaiting" : @(s.pagesWaiting), @"sprites" : @(s.sprites),
        @"sound" : _testSound ? @[ @(_testSound.running), @(_testMixer->rendered()), @(_testLosses), @(_testHeard) ] : @[],
        @"lastEnd" : [Diagnostics lastEnd] ?: @"", @"presses" : PressLog.shared.text, @"cancelledBy" : PressLog.shared.why ?: @"", @"film" : @(_film.seconds), @"filmWaits" : @(_film.waiting), @"pausedBy" : @(app::pauseText(_pausedBy)),
        @"tried" : _level && _level->campaign ? str(_level->campaign->tried()) : @"", @"ownGame" : @([self ownGame]), @"loading" : @(_loading),
        @"keysLeft" : @(_script.size()), @"happened" : _happened ?: @"", @"thumb" : @([_controls input].stickActive()), @"sounding" : @(_level && _level->play && _level->play->sounding()),
        // What was asked for, what the system says, and what may be in the way of going dark.
        @"awake" : @(_awake), @"systemAwake" : @(UIApplication.sharedApplication.idleTimerDisabled),
        @"busy" : @[ @(_loading), @(_copying), @(_checks), @(_panelBlocksPlay), @(_usingPad) ],
        @"meddled" : _meddledWith ?: @"", @"loadsBegun" : @(_loadsBegun), @"loadedAway" : @(_loadedAway), @"slot" : @(_slot),
        @"way" : [self wayUp], @"loads" : _loads ?: @[],
        @"playing" : @([self playing]), @"aiming" : @(_gameButtons.aiming), @"crouching" : @(_gameButtons.crouching),
        @"taps" : @[ @(_previewTaps[0]), @(_previewTaps[1]), @(_previewTaps[2]), @(_previewTaps[3]) ],
        @"more" : @[
            @(_previewMore[0]), @(_previewMore[1]), @(_previewMore[2]), @(_previewMore[3]), @(_previewMore[4]), @(_previewMore[5]), @(_previewMore[6])
        ],
    };
    NSData* json = [NSJSONSerialization dataWithJSONObject:status options:NSJSONWritingPrettyPrinted error:nil];
    _hud.accessibilityValue = _menuView.status = _film.status = [[NSString alloc] initWithData:json encoding:NSUTF8StringEncoding];
    [json writeToURL:[GameFolder.documents URLByAppendingPathComponent:@"status.json"] atomically:YES];
}

- (void)writeCapture:(const std::shared_ptr<GpuScene>&)gpu camera:(const FrameCamera&)cam moving:(const DynamicFrame*)moving {
    const size_t w = 640, h = 360;
    std::vector<uint8_t> px = _renderer->capture(gpu, cam, w, h, moving);
    if (px.empty()) return;
    CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef ctx = CGBitmapContextCreate(px.data(), w, h, 8, w * 4, space,
                                             uint32_t(kCGImageAlphaNoneSkipFirst) | uint32_t(kCGBitmapByteOrder32Little));
    CGImageRef image = CGBitmapContextCreateImage(ctx);
    NSData* png = UIImagePNGRepresentation([UIImage imageWithCGImage:image]);
    [png writeToURL:[GameFolder.documents URLByAppendingPathComponent:@"capture.png"] atomically:YES];
    CGImageRelease(image);
    CGContextRelease(ctx);
    CGColorSpaceRelease(space);
}

@end
