#import "GameViewController.h"

#import <GameController/GameController.h>
#import <MetalKit/MetalKit.h>
#import <mach/mach.h>
#import <os/proc.h>

#import "ControlsView.h"
#import "GameFolder.h"
#import "LevelPicker.h"
#import "MetalRenderer.h"
#import "PanelView.h"
#include "engine/core/camera.h"
#include "engine/scene/level_provider.h"
#include "engine/scene/test_level.h"

using namespace rage;

namespace {

double megabytesInUse() {
    task_vm_info_data_t info;
    mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
    if (task_info(mach_task_self(), TASK_VM_INFO, reinterpret_cast<task_info_t>(&info), &count) != KERN_SUCCESS) return 0;
    return double(info.phys_footprint) / 1e6;
}

// Everything that belongs to one loaded level.
struct Level {
    std::string name;
    std::shared_ptr<GpuScene> gpu;
    TriangleBvh collision;
    SpawnPoint spawn;
    CameraTuning tuning;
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
    UILabel* _hud;
    UIStackView* _topButtons;
    UIStackView* _actionButtons;
    UIButton* _modeButton;
    UIButton* _upButton;
    UIButton* _downButton;

    std::unique_ptr<MetalRenderer> _renderer;
    std::unique_ptr<LevelRegistry> _registry;
    std::vector<LevelRegistry::Entry> _levels;
    NSURL* _gameFolder;
    std::shared_ptr<Level> _level;
    CameraController _camera;
    dispatch_queue_t _loader;
    BOOL _loading, _panelBlocksPlay;

    BOOL _upHeld, _downHeld, _jumpQueued;
    BOOL _padModeWasDown, _padMenuWasDown;
    BOOL _usingPad;  // the last input came from a game controller

    CFTimeInterval _lastFrame, _hudTime;
    int _hudFrames;
    double _cpuMs, _fps;
    uint64_t _frames;

    // Automation, driven by launch arguments; see apple/README.md.
    BOOL _writeStatus, _wantCapture;
    double _autoWalk;
}

// ---- Setup ----------------------------------------------------------------------------------

- (void)viewDidLoad {
    [super viewDidLoad];
    self.view.backgroundColor = UIColor.blackColor;
    _loader = dispatch_queue_create("level loader", dispatch_queue_attr_make_with_qos_class(nil, QOS_CLASS_USER_INITIATED, 0));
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
    [self.view addSubview:_view];

    _controls = [[ControlsView alloc] initWithFrame:self.view.bounds];
    _controls.autoresizingMask = _view.autoresizingMask;
    [self.view addSubview:_controls];
    __weak GameViewController* weak = self;
    _controls.onTouch = ^{ [weak setUsingPad:NO]; };
    [self addHud];
    [self addButtons];

    _panel = [[PanelView alloc] initWithFrame:self.view.bounds];
    _panel.autoresizingMask = _view.autoresizingMask;
    _panel.hidden = YES;
    [self.view addSubview:_panel];

    if (!_renderer) {
        [self showPanel:@"Cannot start" body:str(error)];
        return;
    }
    _view.delegate = self;

    NSNotificationCenter* nc = NSNotificationCenter.defaultCenter;
    [nc addObserver:self selector:@selector(controllerLeft) name:GCControllerDidDisconnectNotification object:nil];

    NSUserDefaults* args = NSUserDefaults.standardUserDefaults;
    _writeStatus = [args boolForKey:@"RageStatus"];
    _wantCapture = [args boolForKey:@"RageCapture"];
    _autoWalk = [args doubleForKey:@"RageWalk"];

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
    _topButtons = [[UIStackView alloc] initWithArrangedSubviews:@[ _modeButton, menu ]];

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

- (void)setActive:(BOOL)active {
    _view.paused = !active;
    _lastFrame = 0;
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
        NSURL* folder = [GameFolder find];
        std::string note;
        std::vector<LevelRegistry::Entry> levels;
        if (folder) levels = registry->list(folder.fileSystemRepresentation, &note);
        dispatch_async(dispatch_get_main_queue(), ^{
            self->_gameFolder = folder;
            self->_levels = levels;
            if (self->_loading || !self->_panelBlocksPlay) return;
            [self showFolderPanel:str(note)];
        });
    });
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
                        @"3.  Put the folder there and name it “Rage”. It should contain a folder called “base”.\n\n"
                        @"Then come back here. Until then you can walk around a built-in test level."];
    } else if (readable) {
        [self showPanel:@"Your game files are ready"
                   body:[NSString stringWithFormat:@"%zu levels found in “%@”.", _levels.size(), _gameFolder.lastPathComponent]];
        [_panel addButton:@"Choose a level" primary:YES action:^{ [weak openPicker]; }];
    } else {
        NSString* why = note.length ? note
                        : _registry->hasReaders()
                            ? @"No levels were found in it. Check that it contains the game's “base” folder and that copying has finished."
                            : @"This version of the app cannot read the game's levels yet, so only the test level is available.";
        [self showPanel:@"Found your Rage folder" body:why];
    }
    [_panel addButton:@"Explore the test level" primary:!readable action:^{ [weak playTestLevel]; }];
    if (!readable) [_panel addButton:@"Check again" primary:NO action:^{ [weak checkFolder]; }];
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
    NSMutableArray<NSString*>* titles = [NSMutableArray array];
    for (auto& e : _levels) [titles addObject:str(e.info.title)];
    __weak GameViewController* weak = self;
    LevelPicker* picker = [[LevelPicker alloc] initWithTitles:titles picked:^(NSInteger i) { [weak pick:i]; }];
    UINavigationController* nav = [[UINavigationController alloc] initWithRootViewController:picker];
    nav.overrideUserInterfaceStyle = UIUserInterfaceStyleDark;
    [_controls input].cancelAll();
    [self presentViewController:nav animated:YES completion:nil];
}

- (void)pick:(NSInteger)index {
    if (index < 0) return [self playTestLevel];
    if (size_t(index) >= _levels.size()) return;
    LevelRegistry::Entry e = _levels[size_t(index)];
    [self loadLevel:&e then:^{ [self hidePanel]; }];
}

// Null `entry` means the built-in level. On failure the previous level stays.
- (void)loadLevel:(const LevelRegistry::Entry*)entry then:(void (^)(void))done {
    if (_loading) return;
    _loading = YES;
    [self showPanel:@"Loading" body:entry ? str(entry->info.title) : @"Test level"];
    BOOL builtIn = !entry;
    LevelRegistry::Entry e = entry ? *entry : LevelRegistry::Entry{};
    std::string folder = _gameFolder ? _gameFolder.fileSystemRepresentation : "";
    MetalRenderer* renderer = _renderer.get();
    dispatch_async(_loader, ^{
        auto level = std::make_shared<Level>();
        std::string error;
        bool ok = true;
        @autoreleasepool {
            Scene scene;
            if (builtIn) {
                scene = makeTestLevel();
                ok = validate(scene, &error);
            } else {
                LoadOptions options;
                // Leave room for the GPU copy that exists alongside the scene during upload.
                options.memoryBudget = size_t(os_proc_available_memory()) / 3;
                options.progress = [self](float f, const char* what) {
                    NSString* text = [NSString stringWithFormat:@"%.0f%%  %s", f * 100, what ? what : ""];
                    dispatch_async(dispatch_get_main_queue(), ^{
                        if (self->_loading) [self->_panel setTitle:@"Loading" body:text];
                    });
                    return true;
                };
                ok = LevelRegistry::load(e, folder, options, scene, error);
            }
            if (ok) {
                level->gpu = renderer->upload(scene, error);
                ok = level->gpu != nullptr;
            }
            if (ok) {
                level->name = scene.name;
                level->spawn = scene.spawn;
                level->tuning = CameraTuning::forUnits(scene.unitsPerMeter);
                level->collision.build(std::move(scene.collision.vertices), std::move(scene.collision.indices));
            }
        }
        dispatch_async(dispatch_get_main_queue(), ^{
            self->_loading = NO;
            if (ok) {
                [self enterLevel:level];
                done();
                return;
            }
            __weak GameViewController* weak = self;
            [self showPanel:@"Could not load the level" body:str(error)];
            [self->_panel addButton:@"OK" primary:YES action:^{ [weak hidePanel]; }];
        });
    });
}

- (void)enterLevel:(std::shared_ptr<Level>)level {
    _level = level;
    auto mode = level->collision.empty() ? CameraController::Mode::Fly : CameraController::Mode::Walk;
    _camera.reset(level->spawn.position, level->spawn.yaw, level->spawn.pitch, level->tuning, mode);
    // Automation: start flying at a given eye position, "x,y,z,yaw,pitch" in degrees.
    float p[5];
    NSString* pose = [NSUserDefaults.standardUserDefaults stringForKey:@"RagePose"];
    if (pose && sscanf(pose.UTF8String, "%f,%f,%f,%f,%f", p, p + 1, p + 2, p + 3, p + 4) == 5)
        _camera.reset(Vec3{p[0], p[1], p[2] - level->tuning.eyeHeight}, radians(p[3]), radians(p[4]), level->tuning,
                      CameraController::Mode::Fly);
    [self updateModeButton];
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
    BOOL panel = _panel && !_panel.hidden;
    _hud.hidden = panel;
    _controls.hidden = panel;
    _controls.stickHidden = _usingPad;
    _actionButtons.hidden = panel || _usingPad;
    _topButtons.hidden = panel;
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
}

- (void)drawInMTKView:(MTKView*)view {
    CFTimeInterval now = CACurrentMediaTime();
    float dt = _lastFrame > 0 ? float(std::min(now - _lastFrame, 0.1)) : 1 / 60.0f;
    _lastFrame = now;

    FrameCamera cam;
    if (_level) {
        BOOL playing = _panel.hidden && !self.presentedViewController;
        MoveInput in;
        if (playing) in = [self gatherInput:dt];
        if (playing && _autoWalk > 0) in.forward = 1, _autoWalk -= dt;
        _camera.update(dt, in, &_level->collision);
        cam.nearPlane = _level->tuning.nearPlane;
    }
    cam.view = _camera.view();
    cam.eye = _camera.eye();
    std::shared_ptr<GpuScene> gpu = _level ? _level->gpu : nullptr;
    _renderer->draw(view, gpu, cam);
    double cpu = (CACurrentMediaTime() - now) * 1000;
    _cpuMs += (cpu - _cpuMs) * 0.05;
    ++_frames;
    ++_hudFrames;

    if (_wantCapture && gpu) {
        _wantCapture = NO;
        [self writeCapture:gpu camera:cam];
    }
    if (now - _hudTime >= 0.5) {
        if (_hudTime > 0) _fps = _hudFrames / (now - _hudTime);
        _hudTime = now;
        _hudFrames = 0;
        [self updateHud];
    }
}

- (void)updateHud {
    const FrameStats& s = _renderer->stats();
    double used = megabytesInUse(), left = double(os_proc_available_memory()) / 1e6;
    NSString* memory = left > 0 ? [NSString stringWithFormat:@"%.0f MB used, %.0f MB free", used, left]
                                : [NSString stringWithFormat:@"%.0f MB used", used];
    // The CPU figure includes waiting for a free frame when the GPU or display is the limit.
    _hud.text = [NSString stringWithFormat:@"%.0f fps   frame %.1f ms   gpu %.1f ms\n%@\n%zu of %zu parts, %.1fk triangles",
                                           _fps, _cpuMs, s.gpuMs, memory, s.drawsVisible, s.drawsTotal, double(s.triangles) / 1000];
    std::string error = _renderer->lastGpuError();
    if (!error.empty()) _hud.text = [_hud.text stringByAppendingFormat:@"\n%@", str(error)];
    if (!_writeStatus) return;
    Vec3 f = _camera.feet();
    NSDictionary* status = @{
        @"frames" : @(_frames), @"fps" : @(_fps), @"gpuMs" : @(s.gpuMs), @"memoryMB" : @(used),
        @"drawsVisible" : @(s.drawsVisible), @"drawsTotal" : @(s.drawsTotal), @"drawCalls" : @(s.drawCalls),
        @"triangles" : @(s.triangles), @"level" : _level ? str(_level->name) : @"", @"gpuError" : str(error),
        @"feet" : @[ @(f.x), @(f.y), @(f.z) ], @"grounded" : @(_camera.grounded()),
        @"device" : _view.device.name, @"nativeBC" : @(_renderer->nativeBC()), @"panel" : @(!_panel.hidden),
        @"yaw" : @(_camera.yaw()), @"pitch" : @(_camera.pitch()), @"flying" : @(_camera.mode() == CameraController::Mode::Fly),
        @"controller" : [self gamepad].controller.vendorName ?: @"",
        @"folderFound" : @(_gameFolder != nil),
    };
    NSData* json = [NSJSONSerialization dataWithJSONObject:status options:NSJSONWritingPrettyPrinted error:nil];
    _hud.accessibilityValue = [[NSString alloc] initWithData:json encoding:NSUTF8StringEncoding];
    [json writeToURL:[GameFolder.documents URLByAppendingPathComponent:@"status.json"] atomically:YES];
}

- (void)writeCapture:(const std::shared_ptr<GpuScene>&)gpu camera:(const FrameCamera&)cam {
    const size_t w = 640, h = 360;
    std::vector<uint8_t> px = _renderer->capture(gpu, cam, w, h);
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
