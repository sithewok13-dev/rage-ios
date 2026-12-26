#import "GameViewController.h"

#import <GameController/GameController.h>
#import <MetalKit/MetalKit.h>

#import "ArmsView.h"
#import "ControlsView.h"
#import "Diagnostics.h"
#import "GameButtonsView.h"
#import "GameFolder.h"
#import "GameHudView.h"
#import "LevelPicker.h"
#import "MetalRenderer.h"
#import "PanelView.h"
#import "PlaySession.h"
#import "ThingsView.h"
#include "engine/core/camera.h"
#include "engine/render/effects.h"
#include "engine/render/resolution_scaler.h"
#include "engine/render/run_log.h"
#include "engine/scene/level_provider.h"
#include "engine/scene/test_level.h"

using namespace rage;

namespace {

constexpr size_t kMegabyte = 1 << 20;
constexpr size_t kLowMemory = 160 * kMegabyte;     // left, below which pages are given up
constexpr size_t kSmallestPool = 24 * kMegabyte;   // for pages
constexpr size_t kRoomForTwo = 1400 * kMegabyte;   // needed to keep the old level while the next one loads
constexpr double kLogEvery = 30;                   // seconds

// Everything that belongs to one loaded level.
struct Level {
    std::string name;
    std::shared_ptr<GpuScene> gpu;
    TriangleBvh collision;
    SpawnPoint spawn;
    CameraTuning tuning;
    std::unique_ptr<PlaySession> play;  // only for levels with a mission; the others are for looking around
    std::shared_ptr<game::Campaign> campaign;  // that the level is played in, if it is not by itself
    std::vector<std::string> missing;   // files that would make it look better
};

NSString* str(const std::string& s) {
    return [[NSString alloc] initWithBytes:s.data() length:s.size() encoding:NSUTF8StringEncoding] ?: @"(unreadable text)";
}

}  // namespace

@interface GameViewController () <MTKViewDelegate>
@end

@implementation GameViewController {
    MTKView* _view;
    ControlsView* _controls;
    PanelView* _panel;
    GameHudView* _gameHud;
    GameButtonsView* _gameButtons;
    ArmsView* _arms;
    BOOL _scoped;  // the picture is seen through a scope
    UILabel* _hud;
    UIStackView* _topButtons;
    UIStackView* _actionButtons;
    UIButton* _modeButton;
    UIButton* _upButton;
    UIButton* _downButton;
    UIButton* _restartButton;
    UIButton* _infoButton;
    UIButton* _thingsButton;

    std::unique_ptr<MetalRenderer> _renderer;
    std::unique_ptr<LevelRegistry> _registry;
    std::vector<LevelRegistry::Entry> _levels;
    NSURL* _gameFolder;
    std::shared_ptr<Level> _level;
    std::shared_ptr<game::Campaign> _campaign;  // null until the game folder was read
    CameraController _camera;
    dispatch_queue_t _loader;
    dispatch_queue_t _saver;  // writes saved games, one after the other
    BOOL _loading, _panelBlocksPlay;

    BOOL _upHeld, _downHeld, _jumpQueued;
    BOOL _padModeWasDown, _padMenuWasDown;
    BOOL _padCrouchWasDown, _padThingsWasDown, _padBackWasDown, _sprinting;
    BOOL _padHeld;      // buttons that answered an offer do nothing else until they are let go
    BOOL _healQueued;   // from the inventory
    CFTimeInterval _savedTime;  // when "Saved" came up
    std::string _missingTold;   // the last list of missing files that was shown
    BOOL _usingPad;  // the last input came from a game controller

    CFTimeInterval _lastFrame, _hudTime;
    int _hudFrames;
    double _cpuMs, _fps;
    uint64_t _frames;
    double _worstMs, _worstShown;  // longest time between two frames of late
    double _time;                  // seconds of drawing, for what moves by itself
    ResolutionScaler _resolution;
    CFTimeInterval _poolTime, _logTime;
    double _logWorst, _logFrames;
    std::string _gpuErrorTold;
    BOOL _inBackground, _giveUpLater;  // later: a memory warning came in the background
    DynamicFrame _show;  // see RageEffects

    BOOL _endShown;  // the panel at the end of the mission
    double _completeFor;
    game::HudState _preview;  // see RageHudPreview
    int _previewTaps[4];      // fire, reload, jump, use
    int _previewMore[7];      // next weapon, throw, strike, boost, handbrake, accept, decline
    game::GameInput _previewBefore;

    // Automation, driven by launch arguments; see apple/README.md.
    BOOL _writeStatus, _wantCapture, _hudPreview, _effects;
    double _autoWalk;
}

// ---- Setup ----------------------------------------------------------------------------------

- (void)viewDidLoad {
    [super viewDidLoad];
    self.view.backgroundColor = UIColor.blackColor;
    _loader = dispatch_queue_create("level loader", dispatch_queue_attr_make_with_qos_class(nil, QOS_CLASS_USER_INITIATED, 0));
    _saver = dispatch_queue_create("saved games", dispatch_queue_attr_make_with_qos_class(nil, QOS_CLASS_UTILITY, 0));
    _registry = std::make_unique<LevelRegistry>();

    id<MTLDevice> device = MTLCreateSystemDefaultDevice();
    std::string error;
    _renderer = MetalRenderer::create(device, error);

    _view = [[MTKView alloc] initWithFrame:self.view.bounds device:device];
    _view.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    _view.colorPixelFormat = MetalRenderer::kColorFormat;
    _view.depthStencilPixelFormat = MetalRenderer::kDepthFormat;
    _view.sampleCount = MetalRenderer::kSamples;
    _view.preferredFramesPerSecond = 60;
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
    _arms.onChoose = ^(const std::string& weapon, const std::string& ammo) { [weak chooseArm:weapon with:ammo]; };
    [self.view addSubview:_arms];

    _panel = [[PanelView alloc] initWithFrame:self.view.bounds];
    _panel.autoresizingMask = _view.autoresizingMask;
    _panel.hidden = YES;
    [self.view addSubview:_panel];

    if (!_renderer) {
        runlog::line("Metal cannot start: %s", error.c_str());
        [self showPanel:@"Cannot start" body:str(error)];
        return;
    }
    _view.delegate = self;

    NSNotificationCenter* nc = NSNotificationCenter.defaultCenter;
    [nc addObserver:self selector:@selector(heatChanged) name:NSProcessInfoThermalStateDidChangeNotification object:nil];
    [nc addObserver:self selector:@selector(controllerLeft) name:GCControllerDidDisconnectNotification object:nil];

    NSUserDefaults* args = NSUserDefaults.standardUserDefaults;
    _writeStatus = [args boolForKey:@"RageStatus"];
    _wantCapture = [args boolForKey:@"RageCapture"];
    _autoWalk = [args doubleForKey:@"RageWalk"];
    _hudPreview = [args boolForKey:@"RageHudPreview"];
    _effects = [args boolForKey:@"RageEffects"];
    if (NSString* how = [args stringForKey:@"RageTestCrash"])
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 3 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{ [Diagnostics crashForTesting:how]; });
    runlog::line("GPU: %s, %s textures", device.name.UTF8String,
                 _renderer->blockFormats() == BlockFormats::BC ? "BC" : _renderer->blockFormats() == BlockFormats::ETC2 ? "ETC2" : "plain");
    if (_hudPreview) {
        _preview.clip = 12, _preview.reserve = 38, _preview.health = 72, _preview.bandages = 2, _preview.spread = 0.02f;
        _preview.objective = "What the mission asks for", _preview.prompt = "Open";
        _preview.title = "Title of the mission", _preview.text = "A message of a few lines that tells what it is all about and what to do first.";
        _preview.weapon = "Pistol", _preview.ammo = "Rounds", _preview.weapons = 2, _preview.ammoKinds = 2;
        _preview.throwable = "Grenades", _preview.throwables = 3, _preview.throwableKinds = 2, _preview.money = 120;
        _preview.way = true, _preview.wayYaw = 0.6f, _preview.wayMeters = 340;
        NSString* scene = [args stringForKey:@"RageHudScene"];
        if ([scene isEqualToString:@"drive"]) {
            _preview.driving = _preview.stuck = true, _preview.speed = 64, _preview.boost = 0.5f, _preview.prompt = "Get out";
            _preview.title.clear(), _preview.text.clear();
        } else if ([scene isEqualToString:@"offer"]) {
            _preview.offer = true, _preview.offerTitle = "Name of the job", _preview.offerGiver = "Somebody";
            _preview.offerText = "What there is to do, in a few sentences, and what it is good for. It can be longer than one line, and then it goes on in the next.";
        } else if ([scene isEqualToString:@"talk"]) {
            _preview.title.clear(), _preview.text.clear();
            _preview.speaker = "Somebody", _preview.subtitle = "A sentence that is long enough to need more than a single line of the picture.";
        }
    }

    [GameFolder prepareDocuments];
    BOOL autoStart = [args boolForKey:@"RageAutoStart"];
    [self loadLevel:nil then:^{
        if (autoStart) [self hidePanel];
        else [self checkFolder];
    }];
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
    b.accessibilityLabel = label;
    [b.widthAnchor constraintEqualToConstant:size].active = YES;
    [b.heightAnchor constraintEqualToConstant:size].active = YES;
    return b;
}

- (void)addButtons {
    UIButton* menu = [self roundButton:@"list.bullet" label:@"Levels" size:44];
    [menu addTarget:self action:@selector(openMenu) forControlEvents:UIControlEventTouchUpInside];
    _modeButton = [self roundButton:@"airplane" label:@"Fly" size:44];
    [_modeButton addTarget:self action:@selector(toggleMode) forControlEvents:UIControlEventTouchUpInside];
    _restartButton = [self roundButton:@"arrow.counterclockwise" label:@"Restart mission" size:44];
    [_restartButton addTarget:self action:@selector(askToRestart) forControlEvents:UIControlEventTouchUpInside];
    _infoButton = [self roundButton:@"info.circle" label:@"Diagnostics" size:44];
    [_infoButton addTarget:self action:@selector(openDiagnostics) forControlEvents:UIControlEventTouchUpInside];
    _thingsButton = [self roundButton:@"bag.fill" label:@"Inventory" size:44];
    [_thingsButton addTarget:self action:@selector(openThings) forControlEvents:UIControlEventTouchUpInside];
    _topButtons = [[UIStackView alloc] initWithArrangedSubviews:@[ _infoButton, _restartButton, _thingsButton, _modeButton, menu ]];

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
        [s.trailingAnchor constraintEqualToAnchor:safe.trailingAnchor constant:-16].active = YES;
    }
    [_topButtons.topAnchor constraintEqualToAnchor:safe.topAnchor constant:12].active = YES;
    [_actionButtons.bottomAnchor constraintEqualToAnchor:safe.bottomAnchor constant:-24].active = YES;
    [self updateControlsVisibility];
}

- (UIInterfaceOrientationMask)supportedInterfaceOrientations { return UIInterfaceOrientationMaskLandscape; }
- (BOOL)prefersStatusBarHidden { return YES; }
- (BOOL)prefersHomeIndicatorAutoHidden { return YES; }
- (UIRectEdge)preferredScreenEdgesDeferringSystemGestures { return UIRectEdgeAll; }

// ---- Diagnostics ----------------------------------------------------------------------------

- (void)openDiagnostics {
    if (self.presentedViewController) return;
    [_gameButtons releaseAll];
    [_controls input].cancelAll();
    NSString* last = [Diagnostics lastEnd];
    UIAlertController* a = [UIAlertController alertControllerWithTitle:@"Diagnostics"
                                                               message:last ? [@"Last time: " stringByAppendingString:last] : nil
                                                        preferredStyle:UIAlertControllerStyleActionSheet];
    __weak GameViewController* weak = self;
    [a addAction:[UIAlertAction actionWithTitle:Diagnostics.overlay ? @"Hide measurements" : @"Show measurements"
                                          style:UIAlertActionStyleDefault
                                        handler:^(UIAlertAction*) {
                                            Diagnostics.overlay = !Diagnostics.overlay;
                                            [weak updateHud];
                                        }]];
    [a addAction:[UIAlertAction actionWithTitle:@"Share the log" style:UIAlertActionStyleDefault handler:^(UIAlertAction*) { [weak shareLog]; }]];
    [a addAction:[UIAlertAction actionWithTitle:@"Cancel" style:UIAlertActionStyleCancel handler:nil]];
    a.popoverPresentationController.sourceView = _infoButton;  // iPad
    a.popoverPresentationController.sourceRect = _infoButton.bounds;
    [self presentViewController:a animated:YES completion:nil];
}

- (void)shareLog {
    [Diagnostics shareFrom:self source:_infoButton.window && !_topButtons.hidden ? _infoButton : _panel];
}

- (void)heatChanged {
    static const char* const names[] = {"normal", "fair", "serious", "critical"};
    const NSInteger state = NSProcessInfo.processInfo.thermalState;
    runlog::line("Heat: %s", state >= 0 && state < 4 ? names[state] : "unknown");
}

- (void)didReceiveMemoryWarning {
    [super didReceiveMemoryWarning];
    runlog::memoryWarning();
    [self giveUpPages];
}

// Everything else is needed, but with fewer pages the picture only gets less sharp.
- (void)giveUpPages {
    if (!_level || !_level->gpu || !_level->gpu->streamer || !_renderer) return;
    if (_inBackground) {
        _giveUpLater = YES;  // iOS lets nobody use the GPU there
        return;
    }
    size_t now = 0;
    for (const PagePool& p : _level->gpu->streamer->pools()) now += p.bytes();
    const size_t wanted = std::max(kSmallestPool, now * 3 / 5), left = [Diagnostics bytesFree];
    if (wanted >= now) return;
    // Copying needs both for a moment.
    const bool keep = left == 0 || left > wanted + 48 * kMegabyte;
    _poolTime = CACurrentMediaTime();
    if (_renderer->shrinkPages(_level->gpu, wanted, keep))
        runlog::line("Room for pages cut from %zu to %zu MB, %s, %zu MB free before", now / kMegabyte, wanted / kMegabyte,
                     keep ? "keeping what fits" : "starting empty", left / kMegabyte);
}

// ---- Size of the picture --------------------------------------------------------------------

- (void)updateResolution {
    // Until the view is on a screen it does not know how fine that is.
    if (UIScreen* screen = self.view.window.windowScene.screen) _view.contentScaleFactor = screen.nativeScale;
    const CGFloat scale = _view.contentScaleFactor * CGFloat(_resolution.scale());
    const CGSize s = _view.bounds.size;
    const CGSize wanted = CGSizeMake(std::max<CGFloat>(16, std::round(s.width * scale)), std::max<CGFloat>(16, std::round(s.height * scale)));
    if (!CGSizeEqualToSize(_view.drawableSize, wanted)) _view.drawableSize = wanted;
}

- (void)viewDidLayoutSubviews {
    [super viewDidLayoutSubviews];
    [self updateResolution];
}

- (void)setInBackground:(BOOL)background {
    _inBackground = background;
    if (_renderer) _renderer->setInBackground(background);
    if (!background && _giveUpLater) {
        _giveUpLater = NO;
        [self giveUpPages];
    }
}

- (void)setActive:(BOOL)active {
    _view.paused = !active;
    [self updateResolution];
    _lastFrame = 0;
    if (!active && _level && _level->play) {
        _level->play->setPaused(true);  // drawing goes on with playing
        if (_level->campaign && _level->play->game().canLeave()) [self save], [self finishSaving];
    }
    [_gameButtons releaseAll];
    [_controls input].cancelAll();
    [_controls setNeedsLayout];
    _upHeld = _downHeld = NO;
    UIApplication.sharedApplication.idleTimerDisabled = active;
    // Coming back from Files: the folder may have appeared.
    if (active && _panelBlocksPlay && !_loading && _renderer) [self checkFolder];
}

// ---- Levels ---------------------------------------------------------------------------------

- (void)showPanel:(NSString*)title body:(NSString*)body {
    [_panel setTitle:title body:body];
    [_panel removeButtons];
    _panel.hidden = NO;
    [self updateControlsVisibility];
}

- (void)hidePanel {
    _panel.hidden = YES;
    _panelBlocksPlay = NO;
    [self updateControlsVisibility];
}

// Looks for the game folder off the main thread and shows whichever panel fits.
- (void)checkFolder {
    _panelBlocksPlay = YES;
    LevelRegistry* registry = _registry.get();
    dispatch_async(_loader, ^{
        if (NSString* problem = [self unpackPacks]) {
            dispatch_async(dispatch_get_main_queue(), ^{
                __weak GameViewController* weak = self;
                [self showPanel:@"Could not unpack a zip" body:problem];
                [self->_panel addButton:@"Try again" primary:YES action:^{ [weak checkFolder]; }];
                [self->_panel addButton:@"Explore the test level" primary:NO action:^{ [weak playTestLevel]; }];
            });
            return;
        }
        NSURL* folder = [GameFolder find];
        std::string note;
        std::vector<LevelRegistry::Entry> levels;
        std::shared_ptr<game::Campaign> campaign;
        if (folder) levels = registry->list(folder.fileSystemRepresentation, &note);
        if (!levels.empty()) {
            campaign = std::make_shared<game::Campaign>();
            std::string error;
            if (!campaign->open(folder.fileSystemRepresentation, [self saveFile], error)) {
                runlog::line("No campaign: %s", error.c_str());
                campaign = nullptr;
            }
        }
        dispatch_async(dispatch_get_main_queue(), ^{
            self->_gameFolder = folder;
            self->_levels = levels;
            self->_campaign = campaign;  // a level that is still there keeps its own
            if (self->_loading || !self->_panelBlocksPlay) return;
            [self showFolderPanel:str(note)];
        });
    });
}

// Unpacks zips of game files the user put next to the game folder. Off the main thread. Returns
// what went wrong, or nil.
- (NSString*)unpackPacks {
    NSArray<NSURL*>* packs = [GameFolder packs];
    for (NSUInteger i = 0; i < packs.count; ++i) {
        NSString* title = [NSString stringWithFormat:@"Unpacking %lu of %lu", (unsigned long)i + 1, (unsigned long)packs.count];
        dispatch_async(dispatch_get_main_queue(), ^{ [self showPanel:title body:@"Keep the app open. This happens once."]; });
        __block int shown = -1;
        NSString* problem = [GameFolder unpack:packs[i] progress:^(float done) {
            const int percent = int(done * 100);
            if (percent == shown) return;
            shown = percent;
            NSString* text = [NSString stringWithFormat:@"%d%%\n\nKeep the app open. This happens once.", percent];
            dispatch_async(dispatch_get_main_queue(), ^{ [self->_panel setTitle:title body:text]; });
        }];
        if (problem) return problem;
    }
    return nil;
}

- (void)showFolderPanel:(NSString*)note {
    __weak GameViewController* weak = self;
    BOOL readable = !_levels.empty();
    if (!_gameFolder) {
        [self showPanel:@"Add your game files"
                   body:@"This app shows levels from your own copy of RAGE. It does not come with any.\n\n"
                        @"1.  Get the game's install folder from your computer onto this device, for example by "
                        @"cable, AirDrop or a USB drive.\n"
                        @"2.  In the Files app, open On My iPhone, then Rage.\n"
                        @"3.  Put the folder there and name it “Rage”. It should contain a folder called “base”. "
                        @"Zips named “rage-…” can go there as they are.\n\n"
                        @"Then come back here. Until then you can walk around a built-in test level."];
    } else if (readable) {
        NSString* body = [NSString stringWithFormat:@"%zu levels found in “%@”.", _levels.size(), _gameFolder.lastPathComponent];
        game::SaveInfo info;
        std::string error;
        const bool saved = _campaign && _campaign->saved(info, error);
        if (saved) {
            NSString* when = [NSDateFormatter localizedStringFromDate:[NSDate dateWithTimeIntervalSince1970:NSTimeInterval(info.savedAt)]
                                                            dateStyle:NSDateFormatterMediumStyle
                                                            timeStyle:NSDateFormatterShortStyle];
            const int minutes = int(info.playSeconds / 60);
            body = [body stringByAppendingFormat:@"\n\nSaved game: %@, %d:%02d played, %@.", str([self titleOf:info.map]), minutes / 60, minutes % 60, when];
        } else if (!error.empty()) {
            body = [body stringByAppendingFormat:@"\n\nThe saved game cannot be read: %@", str(error)];
        }
        if (_campaign) {
            const std::string missing = _campaign->missingFor(saved ? info.map : _campaign->map());
            if (!missing.empty()) body = [body stringByAppendingFormat:@"\n\nTo play the story from the start: %@", str(game::Campaign::missingText(missing))];
        }
        [self showPanel:@"Your game files are ready" body:body];
        if (saved) [_panel addButton:@"Continue" primary:YES action:^{ [weak continueCampaign]; }];
        if (_campaign) [_panel addButton:@"New game" primary:!saved action:^{ [weak askForNewGame]; }];
        [_panel addButton:@"Choose a level" primary:!_campaign action:^{ [weak openPicker]; }];
    } else {
        NSString* why = note.length ? note
                        : _registry->hasReaders()
                            ? @"No levels were found in it. Check that it contains the game's “base” folder and that copying has finished."
                            : @"This version of the app cannot read the game's levels yet, so only the test level is available.";
        [self showPanel:@"Found your Rage folder" body:why];
    }
    // Otherwise it is at the end of the list of levels.
    if (!readable || !_campaign) [_panel addButton:@"Explore the test level" primary:!readable action:^{ [weak playTestLevel]; }];
    if (!readable) [_panel addButton:@"Check again" primary:NO action:^{ [weak checkFolder]; }];
    if ([Diagnostics endedBadly]) {
        [_panel appendBody:[NSString stringWithFormat:@"\n\nThe app ended unexpectedly last time. %@", [Diagnostics lastEnd]]];
        [_panel addButton:@"Share the log" primary:NO action:^{ [weak shareLog]; }];
    }
}

- (void)playTestLevel {
    if (_level && _level->name == "Test level") [self hidePanel];
    else [self loadLevel:nil then:^{ [self hidePanel]; }];
}

- (void)openMenu {
    if (_loading || self.presentedViewController) return;
    if (_levels.empty()) [self checkFolder];
    else [self openPicker];
}

- (void)openPicker {
    [self finishSaving];
    NSMutableArray<NSString*>* titles = [NSMutableArray array];
    for (auto& e : _levels) [titles addObject:str(e.info.title)];
    __weak GameViewController* weak = self;
    NSMutableArray<NSString*>* first = [NSMutableArray array];
    if (_campaign) {
        game::SaveInfo info;
        std::string error;
        [first addObject:@"New game"];
        if (_campaign->saved(info, error)) [first addObject:[NSString stringWithFormat:@"Continue the saved game: %@", str([self titleOf:info.map])]];
    }
    LevelPicker* picker = [[LevelPicker alloc] initWithTitles:titles
                                                              first:first
                                                             picked:^(NSInteger i) { [weak pick:i]; }];
    UINavigationController* nav = [[UINavigationController alloc] initWithRootViewController:picker];
    nav.overrideUserInterfaceStyle = UIUserInterfaceStyleDark;
    [_controls input].cancelAll();
    [_gameButtons releaseAll];
    [self presentViewController:nav animated:YES completion:nil];
}

// ---- The campaign ---------------------------------------------------------------------------

- (std::string)saveFile {
    return [GameFolder.documents URLByAppendingPathComponent:@"Rage saved game.dat"].fileSystemRepresentation;
}

- (std::string)titleOf:(const std::string&)map {
    for (auto& e : _levels)
        if (e.info.id == "sp:" + map) return e.info.title;
    return map;
}

- (void)askForNewGame {
    if (!_campaign) return;
    [self finishSaving];
    game::SaveInfo info;
    std::string error;
    const bool saved = _campaign->saved(info, error);
    if (!saved && error.empty()) return [self newCampaign];
    UIAlertController* a = [UIAlertController alertControllerWithTitle:@"Start a new game?"
                                                               message:saved ? @"It takes the place of the saved one."
                                                                     : @"There is a saved game that cannot be read. It is kept as “Rage saved game (old)” in the app's folder."
                                                        preferredStyle:UIAlertControllerStyleAlert];
    __weak GameViewController* weak = self;
    [a addAction:[UIAlertAction actionWithTitle:@"Cancel" style:UIAlertActionStyleCancel handler:nil]];
    [a addAction:[UIAlertAction actionWithTitle:@"New game" style:UIAlertActionStyleDestructive handler:^(UIAlertAction*) { [weak newCampaign]; }]];
    [self presentViewController:a animated:YES completion:nil];
}

// The level that is played now holds on to the story. True if it was a part of the campaign, and is over.
- (BOOL)endCampaignLevel:(BOOL)keepScene {
    if (!_level || !_level->campaign) return NO;
    _level->play->setPaused(true);
    if (keepScene) _level->play->stop();
    else _level.reset();
    return YES;
}

- (void)newCampaign {
    if (_loading || !_campaign) return;
    [self endCampaignLevel:NO];
    _campaign->newGame();
    [self loadCampaignLevel];
}

- (void)continueCampaign {
    if (_loading || !_campaign) return;
    std::string error;
    game::SaveInfo info;
    [self finishSaving];
    // The same level again needs no loading.
    const BOOL same = _campaign->saved(info, error) && _level && _level->campaign == _campaign && _level->play->map() == info.map;
    [self endCampaignLevel:same];
    if (!_campaign->resume(error)) {
        _level.reset();
        __weak GameViewController* weak = self;
        [self showPanel:@"Could not go on from the saved game" body:str(error)];
        [_panel addButton:@"OK" primary:YES action:^{ [weak checkFolder]; }];
        return;
    }
    if (!same) return [self loadCampaignLevel];
    if (!_level->play->start(error, _campaign.get())) return [self campaignFailed:error];
    [self enterLevel:_level];
    [self hidePanel];
}

- (void)campaignFailed:(const std::string&)why {
    [self endCampaignLevel:NO];
    __weak GameViewController* weak = self;
    [self showPanel:@"Could not load the level" body:str(why)];
    [_panel addButton:@"Share the log" primary:NO action:^{ [weak shareLog]; }];
    [_panel addButton:@"OK" primary:YES action:^{ [weak checkFolder]; }];
}

- (void)loadCampaignLevel {
    const std::string missing = _campaign->missingFor(_campaign->map());
    __weak GameViewController* weak = self;
    if (!missing.empty()) {
        runlog::line("Missing for \"%s\": %s", _campaign->map().c_str(), missing.c_str());
        [self showPanel:@"A file is missing" body:str(game::Campaign::missingText(missing))];
        [_panel addButton:@"Choose a level" primary:NO action:^{ [weak openPicker]; }];
        [_panel addButton:@"Check again" primary:YES action:^{ [weak checkFolder]; }];
        return;
    }
    for (const LevelRegistry::Entry& e : _levels) {
        if (e.info.id != _campaign->level()) continue;
        const LevelRegistry::Entry copy = e;
        [self loadLevel:&copy campaign:_campaign then:^{ [weak hidePanelUnlessMissing]; }];
        return;
    }
    [self campaignFailed:"The level \"" + _campaign->map() + "\" is not in the game files."];
}

- (void)save {
    [self write:_level->campaign->pack(_level->play->game()) of:_level->campaign];
}

- (void)write:(std::vector<uint8_t>)packed of:(std::shared_ptr<game::Campaign>)campaign {
    dispatch_async(_saver, ^{
        std::string error;
        const bool ok = campaign->write(packed, error);
        dispatch_async(dispatch_get_main_queue(), ^{
            if (ok) self->_savedTime = CACurrentMediaTime();
            else [self couldNotSave:error];
        });
    });
}

// Before the file is read, or the app may be gone.
- (void)finishSaving {
    dispatch_sync(_saver, ^{});
}

- (void)couldNotSave:(const std::string&)error {
    runlog::line("Could not save: %s", error.c_str());
    if (self.presentedViewController || !_panel.hidden) return;
    __weak GameViewController* weak = self;
    [self showPanel:@"Could not save" body:str(error)];
    [_panel addButton:@"OK" primary:YES action:^{ [weak hidePanel]; }];
}

// The player took a way out, and the picture is black.
- (void)travel {
    if (_loading || !_level || !_level->campaign) return;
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
               body:[@"Parts of this level are drawn in a plain colour without these files. To see them as they are, copy them from the game's folder "
                     @"to the same place in the Rage folder here.\n" stringByAppendingString:str(list)]];
    [_panel addButton:@"Play" primary:YES action:^{ [weak hidePanel]; }];
}

- (void)openThings {
    if (_loading || self.presentedViewController || !_level || !_level->play || !_panel.hidden) return;
    [_gameButtons releaseAll];
    [_controls input].cancelAll();
    __weak GameViewController* weak = self;
    ThingsView* list = [[ThingsView alloc] initWithGame:_level->play->game() use:^(const std::string& item) { [weak useThing:item]; }];
    UINavigationController* nav = [[UINavigationController alloc] initWithRootViewController:list];
    nav.overrideUserInterfaceStyle = UIUserInterfaceStyleDark;
    [self presentViewController:nav animated:YES completion:nil];
}

- (void)openArms {
    if (_loading || self.presentedViewController || !_panel.hidden) return;
    std::vector<game::Game::Choice> all;
    if (_hudPreview) all = {{"a", "First weapon", true, {{"a1", "Rounds", 38, true}, {"a2", "Other rounds", 6, false}}}, {"b", "Second weapon", false, {{"b1", "Bolts", 12, true}}}};
    else if (_level && _level->play && _level->play->game().playerAlive() && !_level->play->game().driving()) all = _level->play->game().choices();
    [_gameButtons releaseAll];
    [_arms open:std::move(all)];
}

- (void)chooseArm:(const std::string&)weapon with:(const std::string&)ammo {
    if (_hudPreview) _preview.weapon = weapon, _preview.ammo = ammo;
    else if (_level && _level->play) _level->play->game().choose(weapon, ammo);
}

- (void)useThing:(const std::string&)item {
    if (!_level || !_level->play) return;
    game::Game& g = _level->play->game();
    if (game::isWeapon(item)) g.selectWeapon(item);
    else if (game::isThrowable(item)) g.selectThrowable(item);
    else if (game::isBandage(item)) _healQueued = YES;
}

// A controller cannot move through the lists, but it can close them again.
- (void)closeListWithPad {
    GCExtendedGamepad* pad = [self gamepad];
    if (!pad) return;
    const BOOL things = pad.buttonOptions.isPressed, menu = pad.buttonMenu.isPressed, back = pad.buttonB.isPressed;
    if (([self.presentedViewController isKindOfClass:UINavigationController.class]) && !self.presentedViewController.isBeingDismissed &&
        ((things && !_padThingsWasDown) || (menu && !_padMenuWasDown) || (back && !_padBackWasDown)))
        [self dismissViewControllerAnimated:YES completion:nil];
    _padThingsWasDown = things, _padMenuWasDown = menu, _padBackWasDown = back;
    _padHeld = YES;
}

- (void)pick:(NSInteger)index {
    if (index == -2) return [self askForNewGame];
    if (index == -3) return [self continueCampaign];
    if (index < 0) return [self playTestLevel];
    if (size_t(index) >= _levels.size()) return;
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
    if (_level && _level->campaign && _level->play->game().canLeave()) [self save];
    [self showPanel:@"Loading" body:entry ? str(entry->info.title) : @"Test level"];
    const std::string title = entry ? entry->info.title : "Test level";
    runlog::level(title);
    runlog::phase("Loading \"" + title + "\"");
    // A large level needs the memory of the one before it.
    const size_t left = [Diagnostics bytesFree];
    if (entry && left && left < kRoomForTwo && _level) {
        runlog::line("Letting go of \"%s\" first, %zu MB free", _level->name.c_str(), left / kMegabyte);
        _level.reset();
    }
    const BOOL effects = _effects;
    BOOL builtIn = !entry;
    LevelRegistry::Entry e = entry ? *entry : LevelRegistry::Entry{};
    std::string folder = _gameFolder ? _gameFolder.fileSystemRepresentation : "";
    MetalRenderer* renderer = _renderer.get();
    dispatch_async(_loader, ^{
        runlog::guardThread();
        auto level = std::make_shared<Level>();
        std::string error;
        bool ok = true;
        @autoreleasepool {
            Scene scene;
            if (builtIn) {
                scene = makeTestLevel();
                if (effects) showWater(scene, {9, 6, 0.06f});
                ok = validate(scene, &error);
            } else {
                LoadOptions options;
                options.memoryBudget = [Diagnostics bytesFree] / 2;
                options.blockFormats = renderer->blockFormats();
                std::string phase;
                options.progress = [self, phase](float f, const char* what) mutable {
                    if (what && phase != what) runlog::phase("Loading: " + (phase = what));
                    NSString* text = [NSString stringWithFormat:@"%.0f%%  %s", f * 100, what ? what : ""];
                    dispatch_async(dispatch_get_main_queue(), ^{
                        if (self->_loading) [self->_panel setTitle:@"Loading" body:text];
                    });
                    return true;
                };
                if (campaign || game::isPlayable(e.info.id)) {
                    level->play = std::make_unique<PlaySession>();
                    ok = level->play->load(folder, e.info.id, error);
                    if (ok) level->play->addTo(options);
                }
                ok = ok && LevelRegistry::load(e, folder, options, scene, error);
                if (ok && level->play) ok = level->play->bind(scene, error);
            }
            if (ok) {
                runlog::phase("Loading: copying to the GPU");
                level->gpu = renderer->uploadAndRelease(scene, error);
                ok = level->gpu != nullptr;
            }
            if (ok) {
                runlog::phase("Loading: collision");
                level->name = scene.name;
                level->spawn = scene.spawn;
                level->tuning = CameraTuning::forUnits(scene.unitsPerMeter);
                level->missing = scene.missingFiles;
                level->campaign = campaign;
                level->collision.build(std::move(scene.collision.vertices), std::move(scene.collision.indices));
            }
        }
        dispatch_async(dispatch_get_main_queue(), ^{
            self->_loading = NO;
            std::string why = error;
            const bool good = ok && (!level->play || level->play->start(why, campaign.get()));
            if (good) {
                runlog::phase("Playing");
                [self enterLevel:level];
                done();
                return;
            }
            __weak GameViewController* weak = self;
            runlog::level(self->_level ? self->_level->name : "");
            runlog::phase("Loading failed: " + why);
            if (campaign) return [self campaignFailed:why];
            [self showPanel:@"Could not load the level" body:str(why)];
            [self->_panel addButton:@"Share the log" primary:NO action:^{ [weak shareLog]; }];
            [self->_panel addButton:@"OK" primary:YES action:^{ [weak hidePanel]; }];
        });
    });
}

- (void)enterLevel:(std::shared_ptr<Level>)level {
    _level = level;
    _resolution.reset();
    [self updateResolution];
    if (level->gpu) runlog::line("On the GPU: %zu MB, %zu draws", level->gpu->bytes / kMegabyte, level->gpu->draws.items().size());
    _endShown = NO, _completeFor = 0, _sprinting = NO;
    _gameButtons.aiming = NO;
    if (_gameButtons.crouching) [_gameButtons toggleCrouch];
    auto mode = level->collision.empty() ? CameraController::Mode::Fly : CameraController::Mode::Walk;
    _camera.reset(level->spawn.position, level->spawn.yaw, level->spawn.pitch, level->tuning, mode);
    // Automation: start flying at a given eye position, "x,y,z,yaw,pitch" in degrees.
    float p[5];
    NSString* pose = [NSUserDefaults.standardUserDefaults stringForKey:@"RagePose"];
    if (pose && sscanf(pose.UTF8String, "%f,%f,%f,%f,%f", p, p + 1, p + 2, p + 3, p + 4) == 5)
        _camera.reset(Vec3{p[0], p[1], p[2] - level->tuning.eyeHeight}, radians(p[3]), radians(p[4]), level->tuning,
                      CameraController::Mode::Fly);
    if (_effects) {
        const Vec3 feet = _camera.feet(), forward{std::cos(_camera.yaw()), std::sin(_camera.yaw()), 0};
        _show.clear();
        showEffects(_show, feet + forward * (4 * level->tuning.eyeHeight / 1.65f), level->tuning.eyeHeight / 1.65f);
    }
    [self updateModeButton];
}

// ---- The mission ----------------------------------------------------------------------------

- (void)askToRestart {
    if (_loading || self.presentedViewController || !_level || !_level->play) return;
    const BOOL campaign = _level->campaign != nullptr;
    UIAlertController* a = [UIAlertController alertControllerWithTitle:campaign ? @"Go back to the last save?" : @"Start the mission over?"
                                                               message:nil
                                                        preferredStyle:UIAlertControllerStyleAlert];
    __weak GameViewController* weak = self;
    [a addAction:[UIAlertAction actionWithTitle:@"Cancel" style:UIAlertActionStyleCancel handler:nil]];
    [a addAction:[UIAlertAction actionWithTitle:campaign ? @"Go back" : @"Start over" style:UIAlertActionStyleDestructive handler:^(UIAlertAction*) { [weak restart]; }]];
    [_gameButtons releaseAll];
    [_controls input].cancelAll();
    [self presentViewController:a animated:YES completion:nil];
}

- (void)restart {
    if (!_level || !_level->play) return;
    if (_level->campaign) {
        _campaign = _level->campaign;
        return [self continueCampaign];
    }
    std::string error;
    if (!_level->play->start(error)) return [self showPanel:@"Could not start the mission" body:str(error)];
    [self enterLevel:_level];
    [self hidePanel];
}

// The story is over. The save from before its end stays.
- (void)leaveFinishedGame {
    if (!_panel.hidden || self.presentedViewController) return;
    runlog::phase("The game is finished");
    [self finishSaving];
    [self showFolderPanel:nil];
}

// Once the end has sunk in.
- (void)showEnd {
    _endShown = YES;
    game::Game& g = _level->play->game();
    const int seconds = int(g.seconds());
    [self showPanel:@"Mission complete"
               body:[NSString stringWithFormat:@"%d bandits down in %d minutes and %d seconds.", g.hud().kills, seconds / 60, seconds % 60]];
    __weak GameViewController* weak = self;
    [_panel addButton:@"Look around" primary:NO action:^{ [weak hidePanel]; }];
    [_panel addButton:@"Play again" primary:NO action:^{ [weak restart]; }];
    [_panel addButton:@"Choose a level" primary:YES action:^{ [weak hidePanel]; [weak openMenu]; }];
}

- (BOOL)playing {
    return _hudPreview || (_level && _level->play);
}

- (game::GameInput)gatherGameInput:(float)dt {
    game::GameInput in;
    TouchInput& touch = [_controls input];
    Vec2 move = touch.move(), look = touch.takeLook();
    [_gameButtons addTo:in];
    if (GCExtendedGamepad* pad = [self gamepad]) {
        const Vec2 l = applyDeadZone({pad.leftThumbstick.xAxis.value, pad.leftThumbstick.yAxis.value}, 0.12f);
        const Vec2 r = applyDeadZone({pad.rightThumbstick.xAxis.value, pad.rightThumbstick.yAxis.value}, 0.10f);
        move = move + l;
        const float speed = 3.0f * length(r) * dt;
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
            in.throttle = pad.rightTrigger.value - pad.leftTrigger.value;
            if (!_padHeld) in.boost |= a, in.handbrake |= x || b, in.use |= y;
            in.recover |= pad.dpad.up.isPressed;
        } else {
            in.fire |= pad.rightTrigger.value > 0.4f;
            in.aim |= pad.leftTrigger.value > 0.4f;
            if (!_padHeld) {
                in.jump |= a, in.reload |= x, in.use |= y;
                if (b && !_padCrouchWasDown) [_gameButtons toggleCrouch], in.crouch = _gameButtons.crouching;
            }
            in.heal |= pad.dpad.up.isPressed;
            in.previousWeapon |= pad.dpad.down.isPressed;
            (_scoped ? in.nextScope : in.nextAmmo) |= pad.dpad.left.isPressed;
            in.nextThrowable |= pad.dpad.right.isPressed;
            in.nextWeapon |= pad.rightShoulder.isPressed;
            in.throwItem |= pad.leftShoulder.isPressed;
            in.melee |= pad.rightThumbstickButton.isPressed;
        }
        if (menu && !_padMenuWasDown) [self openMenu];
        if (things && !_padThingsWasDown) [self openThings];
        // Pressing the stick starts a run that lasts until it is let go.
        if (pad.leftThumbstickButton.isPressed) _sprinting = YES;
        if (length(l) > 0 || length(r) > 0 || pad.rightTrigger.value > 0.4f || pad.leftTrigger.value > 0.4f || a || b || x || y || pad.rightShoulder.isPressed ||
            pad.leftShoulder.isPressed)
            [self setUsingPad:YES];
        _padCrouchWasDown = _padBackWasDown = b, _padMenuWasDown = menu, _padThingsWasDown = things;
    }
    if (move.y < 0.3f) _sprinting = NO;
    in.right = clampf(move.x, -1, 1);
    in.forward = clampf(move.y, -1, 1);
    // On the glass the stick pushed all the way forward runs.
    in.sprint = _sprinting || (!_usingPad && in.forward > 0.96f);
    in.yaw = look.x;
    in.pitch = look.y;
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
    BOOL panel = _panel && !_panel.hidden, playing = [self playing];
    _hud.hidden = panel;
    _controls.hidden = panel;
    _controls.stickHidden = _usingPad;
    _actionButtons.hidden = panel || _usingPad || playing;
    _topButtons.hidden = panel;
    _modeButton.hidden = playing;
    _restartButton.hidden = _thingsButton.hidden = !_level || !_level->play;
    _restartButton.accessibilityLabel = _level && _level->campaign ? @"Go back to the last save" : @"Restart mission";
    _gameHud.usingPad = _usingPad;
    _gameHud.hidden = panel || !playing;
    _gameButtons.hidden = panel || !playing || _usingPad;
    if (_gameButtons.hidden) [_gameButtons releaseAll], _gameButtons.aiming = NO;
    if (_gameButtons.hidden && !_arms.hidden) [_arms close];
    if (_controls.hidden) [_controls input].cancelAll();
    if (_actionButtons.hidden) _upHeld = _downHeld = _jumpQueued = NO;
}

// On-screen controls step aside once a controller is used, not merely connected, and come back at
// the first touch.
- (void)setUsingPad:(BOOL)pad {
    if (pad == _usingPad) return;
    _usingPad = pad;
    [self updateControlsVisibility];
}
- (void)controllerLeft {
    [self setUsingPad:NO];
}

- (GCExtendedGamepad*)gamepad {
    GCExtendedGamepad* current = GCController.current.extendedGamepad;
    if (current) return current;
    for (GCController* c in GCController.controllers)
        if (c.extendedGamepad) return c.extendedGamepad;
    return nil;
}

- (MoveInput)gatherInput:(float)dt {
    MoveInput in;
    TouchInput& touch = [_controls input];
    Vec2 move = touch.move(), look = touch.takeLook();
    in.jump = _jumpQueued;
    _jumpQueued = NO;
    in.up = (_upHeld ? 1.0f : 0.0f) - (_downHeld ? 1.0f : 0.0f);

    if (GCExtendedGamepad* pad = [self gamepad]) {
        Vec2 l = applyDeadZone({pad.leftThumbstick.xAxis.value, pad.leftThumbstick.yAxis.value}, 0.12f);
        Vec2 r = applyDeadZone({pad.rightThumbstick.xAxis.value, pad.rightThumbstick.yAxis.value}, 0.10f);
        move = move + l;
        float speed = 3.0f * length(r) * dt;  // gentle near the centre, 3 rad/s at the edge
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
    in.pitch = look.y;
    return in;
}

// ---- Frame ----------------------------------------------------------------------------------

- (void)mtkView:(MTKView*)view drawableSizeWillChange:(CGSize)size {
    runlog::line("Picture: %.0f x %.0f", size.width, size.height);
}

- (void)drawInMTKView:(MTKView*)view {
    CFTimeInterval now = CACurrentMediaTime();
    float dt = _lastFrame > 0 ? float(std::min(now - _lastFrame, 0.1)) : 1 / 60.0f;
    if (_lastFrame > 0) _worstMs = std::max(_worstMs, (now - _lastFrame) * 1000);
    _lastFrame = now;

    FrameCamera cam;
    BOOL playing = _panel.hidden && !self.presentedViewController;
    const DynamicFrame* moving = nullptr;
    if (self.presentedViewController) [self closeListWithPad];
    if (_level && _level->play) {
        PlaySession& play = *_level->play;
        play.setPaused(!playing);
        play.update(dt, playing ? [self gatherGameInput:dt] : game::GameInput());
        const game::GameView v = play.game().view();
        const game::HudState hud = play.game().hud();
        cam.view = game::viewMatrix(v);
        cam.eye = v.eye, cam.fovY = v.fovY, cam.nearPlane = _level->tuning.nearPlane;
        moving = &play.frame();
        [_gameHud show:hud fovY:v.fovY];
        [_gameButtons show:hud];
        _scoped = hud.scope;
        if (!_arms.hidden && (hud.dead || hud.driving || hud.film || hud.offer)) [_arms close];
        if (_level->campaign && playing) {
            if (play.game().leaving()) dispatch_async(dispatch_get_main_queue(), ^{ [self travel]; });
            else if (play.game().takeSaveWish()) [self save];
        }
        if (playing && play.game().failed() && !_loading) dispatch_async(dispatch_get_main_queue(), ^{ [self restart]; });
        if (playing && play.game().finished() && !_loading) dispatch_async(dispatch_get_main_queue(), ^{ [self leaveFinishedGame]; });
        if (hud.complete && !_level->campaign && !_endShown && playing && (_completeFor += dt) > 7) [self showEnd];
    } else if (_level) {
        MoveInput in;
        if (playing) in = _hudPreview ? [self previewInput:dt] : [self gatherInput:dt];
        if (playing && _autoWalk > 0) in.forward = 1, _autoWalk -= dt;
        _camera.update(dt, in, &_level->collision);
        cam.nearPlane = _level->tuning.nearPlane;
        if (_hudPreview) {
            [_gameHud show:_preview fovY:cam.fovY];
            [_gameButtons show:_preview];
        }
    }
    if (!moving) {
        cam.view = _camera.view();
        cam.eye = _camera.eye();
    }
    if (!moving && _effects) moving = &_show;
    // The capture is taken in the first frame, at time 0.
    cam.time = float(std::fmod(_time, 3600));
    _time += dt;
    std::shared_ptr<GpuScene> gpu = _level ? _level->gpu : nullptr;
    if (gpu && playing && !_loading && _resolution.add(float(_renderer->stats().gpuMs), dt)) [self updateResolution];
    _renderer->draw(view, gpu, cam, moving);
    double cpu = (CACurrentMediaTime() - now) * 1000;
    _cpuMs += (cpu - _cpuMs) * 0.05;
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
        if (left && left < kLowMemory && now - _poolTime > 3) [self giveUpPages];
        if (playing) [self logFrames:now];
        else _logTime = _logWorst = _logFrames = 0;
        _hudTime = now;
        _hudFrames = 0;
        [self updateHud];
    }
}

// Now and then a line about how it runs.
- (void)logFrames:(CFTimeInterval)now {
    _logWorst = std::max(_logWorst, _worstShown), _logFrames += _hudFrames;
    if (_logTime == 0) _logTime = now;
    if (now - _logTime < kLogEvery) return;
    const FrameStats& s = _renderer->stats();
    Vec3 f = _level && _level->play ? _level->play->game().playerFeet() : _camera.feet();
    runlog::line("%.0f fps, worst frame %.0f ms, gpu %.1f ms, picture %.0f%%, %zu draws, %zuk triangles, pages %zu + %zu waiting, "
                 "%zu MB used, %zu free, at %.0f %.0f %.0f",
                 _logFrames / (now - _logTime), _logWorst, s.gpuMs, double(_resolution.scale()) * 100, s.drawCalls, s.triangles / 1000,
                 s.pagesLoaded, s.pagesWaiting, [Diagnostics bytesInUse] / kMegabyte, [Diagnostics bytesFree] / kMegabyte, double(f.x),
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
                                               _view.drawableSize.width, _view.drawableSize.height, double(_resolution.scale()) * 100,
                                               s.drawCalls, double(s.triangles) / 1000, s.sprites, s.pagesLoaded, s.pagesWaiting,
                                               double(s.poolBytes) / 1e6];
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
        @"device" : _view.device.name, @"nativeBC" : @(_renderer->nativeBC()), @"panel" : @(!_panel.hidden),
        @"yaw" : @(_camera.yaw()), @"pitch" : @(_camera.pitch()), @"flying" : @(_camera.mode() == CameraController::Mode::Fly),
        @"controller" : [self gamepad].controller.vendorName ?: @"",
        @"folderFound" : @(_gameFolder != nil),
        @"scale" : @(_resolution.scale()), @"pagesWaiting" : @(s.pagesWaiting), @"sprites" : @(s.sprites),
        @"lastEnd" : [Diagnostics lastEnd] ?: @"",
        @"playing" : @([self playing]), @"aiming" : @(_gameButtons.aiming), @"crouching" : @(_gameButtons.crouching),
        @"taps" : @[ @(_previewTaps[0]), @(_previewTaps[1]), @(_previewTaps[2]), @(_previewTaps[3]) ],
        @"more" : @[
            @(_previewMore[0]), @(_previewMore[1]), @(_previewMore[2]), @(_previewMore[3]), @(_previewMore[4]), @(_previewMore[5]), @(_previewMore[6])
        ],
    };
    NSData* json = [NSJSONSerialization dataWithJSONObject:status options:NSJSONWritingPrettyPrinted error:nil];
    _hud.accessibilityValue = [[NSString alloc] initWithData:json encoding:NSUTF8StringEncoding];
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
