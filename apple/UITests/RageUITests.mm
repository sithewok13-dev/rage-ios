// Plays the test level with real touches and checks the outcome through the status the app
// publishes on its overlay when launched with -RageStatus YES.
#import <XCTest/XCTest.h>

@interface RageUITests : XCTestCase
@end

@implementation RageUITests {
    XCUIApplication* _app;
}

- (void)setUp {
    self.continueAfterFailure = NO;
    XCUIDevice.sharedDevice.orientation = UIDeviceOrientationLandscapeLeft;
}

// What was to be seen when something was not as it should be.
- (void)recordIssue:(XCTIssue*)issue {
    NSString* dir = NSProcessInfo.processInfo.environment[@"RAGE_SCREENSHOTS"];
    if (dir) [XCUIScreen.mainScreen.screenshot.PNGRepresentation writeToFile:[dir stringByAppendingPathComponent:@"look-failed.png"] atomically:YES];
    if (_app) NSLog(@"What there was: %@", _app.debugDescription);
    [super recordIssue:issue];
}

- (void)launch:(NSArray<NSString*>*)arguments {
    _app = [XCUIApplication new];
    _app.launchArguments = [@[ @"-RageStatus", @"YES" ] arrayByAddingObjectsFromArray:arguments];
    [_app launch];
}

- (NSDictionary*)status {
    [NSThread sleepForTimeInterval:1.2];  // the app refreshes it twice a second
    XCUIElement* hud = _app.staticTexts[@"menu"].exists ? _app.staticTexts[@"menu"] : _app.staticTexts[@"hud"];
    XCTAssertTrue([hud waitForExistenceWithTimeout:10]);
    NSData* json = [(NSString*)hud.value dataUsingEncoding:NSUTF8StringEncoding];
    NSDictionary* s = json ? [NSJSONSerialization JSONObjectWithData:json options:0 error:nil] : nil;
    XCTAssertNotNil(s);
    NSLog(@"status %@", s);
    return s;
}

- (void)screenshot:(NSString*)name {
    NSString* dir = NSProcessInfo.processInfo.environment[@"RAGE_SCREENSHOTS"];
    if (!dir) return;
    NSString* path = [dir stringByAppendingPathComponent:[name stringByAppendingString:@".png"]];
    XCTAssertTrue([XCUIScreen.mainScreen.screenshot.PNGRepresentation writeToFile:path atomically:YES]);
}

// They are round.
- (void)checkApart:(NSArray<NSString*>*)names {
    for (NSUInteger i = 0; i < names.count; ++i)
        for (NSUInteger j = 0; j < i; ++j) {
            const CGRect a = _app.buttons[names[i]].frame, b = _app.buttons[names[j]].frame;
            const CGFloat apart = hypot(CGRectGetMidX(a) - CGRectGetMidX(b), CGRectGetMidY(a) - CGRectGetMidY(b));
            XCTAssertGreaterThan(apart, (a.size.width + b.size.width) / 2, @"%@ and %@", names[i], names[j]);
        }
}

// Nothing that can be pressed is under it.
- (void)checkClear:(XCUIElement*)box {
    const CGRect r = box.frame;
    for (XCUIElement* b in _app.buttons.allElementsBoundByIndex)
        XCTAssertFalse(CGRectIntersectsRect(r, b.frame), @"%@ is over the button %@", box.label, b.label);
    XCTAssertTrue(CGRectContainsRect(_app.windows.firstMatch.frame, r));
}

- (void)dragFrom:(CGVector)a to:(CGVector)b hold:(NSTimeInterval)hold {
    [[_app coordinateWithNormalizedOffset:a] pressForDuration:0.05
                                         thenDragToCoordinate:[_app coordinateWithNormalizedOffset:b]
                                                 withVelocity:XCUIGestureVelocityDefault
                                          thenHoldForDuration:hold];
}

// adjustToNormalizedSliderPosition goes by what the slider says of itself: percent of the normal speed, not of its way.
- (void)slide:(NSString*)name from:(CGFloat)a to:(CGFloat)b {
    XCUIElement* slider = _app.sliders[name];
    XCTAssertTrue(slider.isHittable);
    const CGFloat w = slider.frame.size.width, knob = 28;
    const auto at = [&](CGFloat f) { return [slider coordinateWithNormalizedOffset:CGVectorMake((knob / 2 + f * (w - knob)) / w, 0.5)]; };
    [at(a) pressForDuration:0.3 thenDragToCoordinate:at(b) withVelocity:XCUIGestureVelocitySlow thenHoldForDuration:0.2];
}

- (void)testPlayingWithTouches {
    [self launch:@[]];
    XCUIElement* start = _app.buttons[@"Explore the test level"];
    XCTAssertTrue([start waitForExistenceWithTimeout:60]);
    XCTAssertTrue(_app.buttons[@"Check again"].exists);
    [start tap];

    NSDictionary* s = [self status];
    XCTAssertEqualWithAccuracy([s[@"feet"][0] doubleValue], 2, 0.05);
    XCTAssertTrue([s[@"grounded"] boolValue]);
    XCTAssertFalse([s[@"panel"] boolValue]);
    [self screenshot:@"touch-controls"];

    // Left side, up the screen: walk forward (+x). Nothing else may change.
    [self dragFrom:CGVectorMake(0.2, 0.75) to:CGVectorMake(0.2, 0.45) hold:1.5];
    s = [self status];
    double x = [s[@"feet"][0] doubleValue];
    XCTAssertGreaterThan(x, 5);
    XCTAssertEqualWithAccuracy([s[@"yaw"] doubleValue], 0, 0.001);
    [NSThread sleepForTimeInterval:1];
    XCTAssertEqualWithAccuracy([[self status][@"feet"][0] doubleValue], x, 0.05);  // let go: stops

    // Right side: drag left turns left (positive yaw), drag down looks down.
    [self dragFrom:CGVectorMake(0.8, 0.4) to:CGVectorMake(0.65, 0.55) hold:0];
    s = [self status];
    XCTAssertGreaterThan([s[@"yaw"] doubleValue], 0.2);
    XCTAssertLessThan([s[@"pitch"] doubleValue], -0.1);

    // Fly up; the button swaps to its opposite.
    [_app.buttons[@"Fly"] tap];
    XCTAssertTrue([_app.buttons[@"Walk"] waitForExistenceWithTimeout:5]);
    [_app.buttons[@"Up"] pressForDuration:0.3];
    s = [self status];
    XCTAssertTrue([s[@"flying"] boolValue]);
    XCTAssertGreaterThan([s[@"feet"][2] doubleValue], 0.5);
    [self screenshot:@"touch-flying"];

    // Back to walking: falls to the floor again.
    [_app.buttons[@"Walk"] tap];
    s = [self status];
    XCTAssertTrue([s[@"grounded"] boolValue]);

    // The menu leads back to the instructions while there is no game folder.
    [_app.buttons[@"Pause"] tap];
    XCTAssertTrue([_app.buttons[@"Resume"] waitForExistenceWithTimeout:10]);
    XCTAssertTrue([[self status][@"panel"] boolValue]);
    [self screenshot:@"menu"];
    [_app.buttons[@"Resume"] tap];
    XCTAssertFalse([[self status][@"panel"] boolValue]);
    [_app.buttons[@"Pause"] tap];
    [_app.buttons[@"Add your game files"] tap];
    XCTAssertTrue([_app.buttons[@"Check again"] waitForExistenceWithTimeout:10]);
    XCTAssertTrue(_app.staticTexts[@"Add your game files"].exists);
    [_app.buttons[@"Explore the test level"] tap];
    XCTAssertTrue([_app.buttons[@"Pause"] waitForExistenceWithTimeout:10]);
}

// Through the pages of the menu, and settings that take effect.
- (void)testMenuAndSettings {
    [self launch:@[ @"-RageHudPreview", @"YES", @"-RageAutoStart", @"YES" ]];
    XCUIElement* pause = _app.buttons[@"Pause"];
    XCTAssertTrue([pause waitForExistenceWithTimeout:60]);
    const CGFloat right = CGRectGetMidX(_app.buttons[@"Fire"].frame), all = _app.frame.size.width;
    XCTAssertGreaterThan(right, all / 2);
    [pause tap];
    for (NSString* tab in @[ @"Jobs", @"Map", @"Inventory", @"Settings" ]) {
        [_app.buttons[tab] tap];
        XCTAssertEqualObjects([self status][@"menu"], tab);
        [self screenshot:[@"menu-" stringByAppendingString:tab.lowercaseString]];
    }
    [_app.buttons[@"Controls"] tap];
    [self slide:@"Look speed" from:0.32 to:1];
    [self screenshot:@"menu-slider"];
    NSLog(@"slider status: %@ says %@", NSStringFromCGRect(_app.sliders[@"Look speed"].frame), _app.sliders[@"Look speed"].value);
    XCUIElement* left = _app.buttons[@"Left-handed"];
    for (int i = 0; i < 3 && !left.isHittable; ++i) [self dragFrom:CGVectorMake(0.45, 0.8) to:CGVectorMake(0.45, 0.4) hold:0.2];
    [left tap];
    NSString* settings = [self status][@"settings"];
    XCTAssertTrue([settings containsString:@"left_handed 100"], @"%@", settings);
    XCTAssertFalse([settings containsString:@"touch_speed 100\n"], @"%@", settings);
    [self screenshot:@"menu-controls"];
    [_app.buttons[@"Back"] tap];
    XCTAssertEqualObjects([self status][@"menu"], @"Settings");
    [_app.buttons[@"Resume the game"] tap];
    XCTAssertFalse([[self status][@"panel"] boolValue]);
    XCTAssertLessThan(CGRectGetMidX(_app.buttons[@"Fire"].frame), all / 2);
    [self screenshot:@"left-handed"];
    // They are kept: put them back for the other tests.
    [pause tap];
    [_app.buttons[@"Settings"] tap];
    [_app.buttons[@"Controls"] tap];
    [self slide:@"Look speed" from:1 to:0.32];
    for (int i = 0; i < 3 && !left.isHittable; ++i) [self dragFrom:CGVectorMake(0.45, 0.8) to:CGVectorMake(0.45, 0.4) hold:0.2];
    [left tap];
    XCTAssertTrue([[self status][@"settings"] containsString:@"left_handed 0"]);
}

// The controls of a mission, shown over the test level.
- (void)testMissionControls {
    [self launch:@[ @"-RageHudPreview", @"YES", @"-RageAutoStart", @"YES" ]];
    XCUIElement* fire = _app.buttons[@"Fire"];
    XCTAssertTrue([fire waitForExistenceWithTimeout:60]);
    XCTAssertTrue(_app.staticTexts[@"What the mission asks for"].exists);
    XCTAssertFalse(_app.buttons[@"Fly"].exists);
    for (NSString* name in @[ @"Fire", @"Aim", @"Reload", @"Jump", @"Crouch", @"Use", @"Heal", @"Pause", @"Next weapon", @"Throw Grenades", @"Next throwable", @"Next ammunition", @"Strike" ]) XCTAssertTrue(_app.buttons[name].isHittable, @"%@", name);
    [self screenshot:@"mission-controls"];
    [self checkApart:@[ @"Fire", @"Aim", @"Reload", @"Jump", @"Crouch", @"Use", @"Heal", @"Next weapon", @"Throw Grenades", @"Next throwable", @"Next ammunition", @"Strike" ]];

    // Firing, and looking around with the finger that fires.
    [fire tap];
    [fire tap];
    NSDictionary* s = [self status];
    XCTAssertEqual([s[@"taps"][0] intValue], 2);
    XCTAssertEqualWithAccuracy([s[@"yaw"] doubleValue], 0, 0.02);
    XCTAssertTrue(_app.staticTexts[@"10 / 38"].exists);
    XCUICoordinate* from = [fire coordinateWithNormalizedOffset:CGVectorMake(0.5, 0.5)];
    [from pressForDuration:0.05 thenDragToCoordinate:[from coordinateWithOffset:CGVectorMake(-80, 0)] withVelocity:XCUIGestureVelocityDefault thenHoldForDuration:0];
    s = [self status];
    XCTAssertEqual([s[@"taps"][0] intValue], 3);
    XCTAssertGreaterThan([s[@"yaw"] doubleValue], 0.2);

    // Aiming and crouching stay on; jumping stands up first.
    [_app.buttons[@"Aim"] tap];
    [_app.buttons[@"Crouch"] tap];
    s = [self status];
    XCTAssertTrue([s[@"aiming"] boolValue] && [s[@"crouching"] boolValue]);
    XCTAssertTrue(_app.buttons[@"Scope"].isHittable);
    [self checkApart:@[ @"Scope", @"Aim", @"Fire", @"Next ammunition", @"Heal", @"Pause" ]];
    [self screenshot:@"scope"];
    [_app.buttons[@"Jump"] tap];
    [_app.buttons[@"Aim"] tap];
    s = [self status];
    XCTAssertFalse([s[@"aiming"] boolValue] || [s[@"crouching"] boolValue]);
    XCTAssertEqual([s[@"taps"][2] intValue], 0);
    [_app.buttons[@"Jump"] tap];
    [_app.buttons[@"Reload"] tap];
    [_app.buttons[@"Use"] tap];
    s = [self status];
    XCTAssertEqual([s[@"taps"][1] intValue], 1);
    XCTAssertEqual([s[@"taps"][2] intValue], 1);
    XCTAssertEqual([s[@"taps"][3] intValue], 1);
    XCTAssertTrue(_app.staticTexts[@"12 / 38"].exists);
    [_app.buttons[@"Heal"] tap];
    [self status];
    XCTAssertFalse(_app.buttons[@"Heal"].exists);
    for (NSString* name in @[ @"Next weapon", @"Throw Grenades", @"Strike" ]) [_app.buttons[name] tap];
    s = [self status];
    for (int i = 0; i < 3; ++i) XCTAssertEqual([s[@"more"][i] intValue], 1);
    XCTAssertFalse(_app.buttons[@"Boost"].exists || _app.buttons[@"Accept"].exists);
    // All weapons at once; holding the button does not go on to the next one.
    [_app.buttons[@"Next weapon"] pressForDuration:0.8];
    XCTAssertTrue([_app.buttons[@"Second weapon"] waitForExistenceWithTimeout:5]);
    XCTAssertTrue(_app.buttons[@"First weapon"].isHittable && _app.buttons[@"Other rounds"].isHittable && _app.buttons[@"Bolts"].isHittable);
    [self screenshot:@"weapons"];
    [_app.buttons[@"Bolts"] tap];
    s = [self status];
    XCTAssertEqual([s[@"more"][0] intValue], 1);
    XCTAssertFalse(_app.buttons[@"Second weapon"].exists);
}

- (void)testDrivingControls {
    [self launch:@[ @"-RageHudPreview", @"YES", @"-RageAutoStart", @"YES", @"-RageHudScene", @"drive" ]];
    XCTAssertTrue([_app.buttons[@"Boost"] waitForExistenceWithTimeout:60]);
    for (NSString* name in @[ @"Boost", @"Handbrake", @"Back on the wheels", @"Use", @"Fire", @"Next weapon", @"Heal", @"Use Grenades", @"Next throwable" ]) XCTAssertTrue(_app.buttons[name].isHittable, @"%@", name);
    XCTAssertFalse(_app.buttons[@"Aim"].exists || _app.buttons[@"Reload"].exists);
    XCTAssertTrue(_app.staticTexts[@"64 km/h"].exists && _app.staticTexts[@"340 m"].exists);
    XCTAssertEqualObjects(_app.staticTexts[@"hint"].label, @"Press the boost button to boost.");
    [self screenshot:@"driving-controls"];
    [self checkApart:@[ @"Boost", @"Handbrake", @"Back on the wheels", @"Use", @"Fire", @"Next weapon", @"Heal", @"Use Grenades", @"Next throwable" ]];
    [_app.buttons[@"Boost"] pressForDuration:0.4];
    [_app.buttons[@"Handbrake"] tap];
    NSDictionary* s = [self status];
    XCTAssertEqual([s[@"more"][3] intValue], 1);
    XCTAssertEqual([s[@"more"][4] intValue], 1);
    XCTAssertEqual([s[@"taps"][0] intValue], 0);
}

// Pictures of what is tight on a small screen and lost on a large one. The workflow runs it on several devices.
- (void)testLooksOnThisDevice {
    NSArray* const driving = @[ @"Boost", @"Handbrake", @"Back on the wheels", @"Use", @"Fire", @"Next weapon", @"Heal", @"Use Grenades", @"Next throwable" ];
    // The right hand last, for what follows.
    for (NSString* left in @[ @"YES", @"NO" ]) {
        NSArray* const preview = @[ @"-RageHudPreview", @"YES", @"-RageAutoStart", @"YES", @"-RageLeftHanded", left ];
        NSString* const look = left.boolValue ? @"look-left-" : @"look-";
        [self launch:[preview arrayByAddingObjectsFromArray:@[ @"-RageHudScene", @"drive" ]]];
        XCUIElement* hint = _app.staticTexts[@"hint"];
        XCTAssertTrue([hint waitForExistenceWithTimeout:60]);
        [self screenshot:[look stringByAppendingString:@"drive"]];
        for (NSString* name in driving) XCTAssertTrue(_app.buttons[name].isHittable, @"%@", name);
        XCTAssertEqual(CGRectGetMidX(_app.buttons[@"Fire"].frame) < CGRectGetMidX(_app.windows.firstMatch.frame), left.boolValue);
        [self checkApart:driving];
        [self checkClear:hint];

        [self launch:[preview arrayByAddingObjectsFromArray:@[ @"-RageHudScene", @"hint" ]]];
        XCTAssertTrue([hint waitForExistenceWithTimeout:60]);
        [self screenshot:[look stringByAppendingString:@"foot"]];
        [self checkClear:hint];

        [self launch:preview];
        XCUIElement* message = _app.staticTexts[@"message"];
        XCTAssertTrue([message waitForExistenceWithTimeout:60]);
        [self screenshot:[look stringByAppendingString:@"message"]];
        [self checkClear:message];
        XCTAssertFalse(CGRectIntersectsRect(_app.staticTexts[@"title"].frame, _app.staticTexts[@"objective"].frame));
        XCUIElement* distance = _app.staticTexts[@"distance"];
        if (distance.exists && distance.label.length) XCTAssertFalse(CGRectIntersectsRect(_app.staticTexts[@"title"].frame, distance.frame));
    }

    [_app.buttons[@"Pause"] tap];
    XCTAssertTrue([_app.buttons[@"Achievements"] waitForExistenceWithTimeout:20]);
    [self screenshot:@"look-menu"];
    XCUIElement* tryOut = [_app.buttons matchingPredicate:[NSPredicate predicateWithFormat:@"label BEGINSWITH 'Try something'"]].firstMatch;
    for (int i = 0; i < 3 && !tryOut.isHittable; ++i) [self dragFrom:CGVectorMake(0.45, 0.8) to:CGVectorMake(0.45, 0.4) hold:0.2];
    [tryOut tap];
    [NSThread sleepForTimeInterval:1];
    [self screenshot:@"look-try"];
    [_app.buttons[@"Back"] tap];
    [_app.buttons[@"Achievements"] tap];
    [NSThread sleepForTimeInterval:1];
    [self screenshot:@"look-achievements"];
    [_app.buttons[@"Back"] tap];
    [_app.buttons[@"Settings"] tap];
    [_app.buttons[@"Controls"] tap];
    [NSThread sleepForTimeInterval:1];
    [self screenshot:@"look-controls"];
    [_app.buttons[@"Back"] tap];
    [_app.buttons[@"Game"] tap];
    XCUIElement* help = _app.buttons[@"Help and log"];
    for (int i = 0; i < 3 && !help.isHittable; ++i) [self dragFrom:CGVectorMake(0.45, 0.8) to:CGVectorMake(0.45, 0.4) hold:0.2];
    [help tap];
    XCUIElement* version = [_app.buttons matchingPredicate:[NSPredicate predicateWithFormat:@"label BEGINSWITH 'Version '"]].firstMatch;
    XCTAssertTrue([version waitForExistenceWithTimeout:10]);
    [self screenshot:@"look-help"];
    [version tap];
    [[_app.buttons matchingPredicate:[NSPredicate predicateWithFormat:@"label BEGINSWITH 'Getting started'"]].firstMatch tap];
    [NSThread sleepForTimeInterval:1];
    [self screenshot:@"look-guide"];
    [self dragFrom:CGVectorMake(0.45, 0.85) to:CGVectorMake(0.45, 0.25) hold:0.2];
    [self screenshot:@"look-guide-2"];
    [_app.buttons[@"Back"] tap];
    [[_app.buttons matchingPredicate:[NSPredicate predicateWithFormat:@"label BEGINSWITH 'Send feedback'"]].firstMatch tap];
    XCUIElement* where = _app.alerts.buttons[@"Next"];
    XCTAssertTrue([where waitForExistenceWithTimeout:10] && where.isHittable && _app.alerts.buttons[@"Cancel"].isHittable);
    [NSThread sleepForTimeInterval:1];  // the keyboard comes up
    [self screenshot:@"look-feedback"];
    [_app.alerts.buttons[@"Cancel"] tap];
    XCUIElement* credits = _app.buttons[@"Credits"];
    for (int i = 0; i < 3 && !credits.isHittable; ++i) [self dragFrom:CGVectorMake(0.45, 0.8) to:CGVectorMake(0.45, 0.4) hold:0.2];
    [credits tap];
    [NSThread sleepForTimeInterval:1];
    [self screenshot:@"look-credits"];
}

- (XCUIElement*)rowOf:(NSString*)beginning {
    XCUIElement* row = [_app.buttons matchingPredicate:[NSPredicate predicateWithFormat:@"label BEGINSWITH %@", beginning]].firstMatch;
    XCTAssertTrue([row waitForExistenceWithTimeout:60], @"%@", beginning);
    for (int i = 0; i < 3 && !row.isHittable; ++i) [self dragFrom:CGVectorMake(0.45, 0.8) to:CGVectorMake(0.45, 0.4) hold:0.2];
    return row;
}

// Until the app says so in its status.
- (void)waitFor:(NSString*)what toBe:(id)value {
    NSDictionary* s = nil;
    for (int i = 0; i < 40; ++i)
        if (s = [self status]; [s[what] isEqual:value] && ![s[@"loading"] boolValue]) return;
    XCTFail(@"%@ is %@, not %@", what, s[what], value);
}

// "Try something" in a made-up game, see tests/stand_in_game.h: beside a game of one's own, closed in the middle of it, and
// to its end, which a race without a course comes to at once. Each of them leads back to the game of one's own.
- (void)testTryingInTheMadeUpGame {
    NSString* const game = NSProcessInfo.processInfo.environment[@"RAGE_PLAYABLE"];
    if (!game) return;
    NSArray* const start = @[ @"-RageTestGame", game ];
    [self launch:start];
    [[self rowOf:@"New game"] tap];
    [[self rowOf:@"Slot 1"] tap];
    [[self rowOf:@"With the opening"] tap];
    [[self rowOf:@"Gentle"] tap];
    [self waitFor:@"ownGame" toBe:@YES];
    [self waitFor:@"playing" toBe:@YES];
    NSString* const own = [self status][@"level"];

    [_app.buttons[@"Pause"] tap];
    [[self rowOf:@"Try something"] tap];
    [[self rowOf:@"Mutant Bash TV"] tap];
    [self waitFor:@"tried" toBe:@"show"];
    [self waitFor:@"playing" toBe:@YES];
    XCTAssertNotEqualObjects([self status][@"level"], own);
    [_app.buttons[@"Pause"] tap];
    [self rowOf:@"Back to my game"];
    [self screenshot:@"look-trying-menu"];

    // Away in the middle of it.
    [XCUIDevice.sharedDevice pressButton:XCUIDeviceButtonHome];
    [NSThread sleepForTimeInterval:1];
    [_app terminate];
    [self launch:start];
    XCUIElement* const on = [self rowOf:@"Continue"];
    [self screenshot:@"look-continue"];
    [on tap];
    // Away once more, while it loads or just after.
    [XCUIDevice.sharedDevice pressButton:XCUIDeviceButtonHome];
    [NSThread sleepForTimeInterval:2];
    [_app activate];
    [self waitFor:@"ownGame" toBe:@YES];
    if (_app.buttons[@"Resume"].exists) [_app.buttons[@"Resume"] tap];
    [self waitFor:@"playing" toBe:@YES];
    XCTAssertEqualObjects([self status][@"level"], own);
    [self screenshot:@"look-continued"];

    // To its end, twice, and back.
    [_app.buttons[@"Pause"] tap];
    [[self rowOf:@"Try something"] tap];
    [[self rowOf:@"A race against the clock"] tap];
    XCUIElement* const again = _app.buttons[@"Once more"];
    XCUIElement* const back = _app.buttons[@"Back to my game"];
    XCTAssertTrue([again waitForExistenceWithTimeout:60]);
    XCTAssertTrue(again.isHittable && back.isHittable && _app.buttons[@"Something else"].isHittable);
    [self screenshot:@"look-try-over"];
    [again tap];
    [NSThread sleepForTimeInterval:3];
    XCTAssertTrue([again waitForExistenceWithTimeout:60]);
    [_app.buttons[@"Something else"] tap];
    [[self rowOf:@"A race against the clock"] tap];
    XCTAssertTrue([back waitForExistenceWithTimeout:60]);
    [back tap];
    [self waitFor:@"ownGame" toBe:@YES];
    [self waitFor:@"playing" toBe:@YES];
    XCTAssertEqualObjects([self status][@"level"], own);
}

// Getting up again: an arrow for each thumb, and then both hold on.
- (void)testDefibrillator {
    [self launch:@[ @"-RageHudPreview", @"YES", @"-RageAutoStart", @"YES", @"-RageHudScene", @"rise" ]];
    XCUIElement* message = _app.staticTexts[@"message"];
    XCTAssertTrue([message waitForExistenceWithTimeout:60]);
    XCTAssertTrue([message.label hasPrefix:@"Swipe"]);
    XCTAssertFalse(_app.buttons[@"Fire"].exists || _app.buttons[@"Aim"].exists || _app.buttons[@"Jump"].exists);
    [self screenshot:@"defibrillator"];
    const auto swipe = [&](CGFloat x, CGFloat toX, CGFloat toY) {
        XCUICoordinate* from = [_app coordinateWithNormalizedOffset:CGVectorMake(x, 0.6)];
        [from pressForDuration:0.05 thenDragToCoordinate:[from coordinateWithOffset:CGVectorMake(toX, toY)]];
    };
    swipe(0.2, 0, 90);  // the wrong way
    swipe(0.8, 90, 0);
    XCTAssertTrue([message.label hasPrefix:@"Swipe"]);
    swipe(0.2, 0, -90);
    XCTAssertTrue([message.label hasPrefix:@"Hold"]);
    [self screenshot:@"defibrillator-hold"];
}

// What somebody says, and the answer to an offer.
- (void)testConversation {
    [self launch:@[ @"-RageHudPreview", @"YES", @"-RageAutoStart", @"YES", @"-RageHudScene", @"talk" ]];
    XCUIElement* speech = _app.staticTexts[@"speech"];
    XCTAssertTrue([speech waitForExistenceWithTimeout:60]);
    XCTAssertTrue([speech.label hasPrefix:@"Somebody: "]);
    [self screenshot:@"conversation"];

    [self launch:@[ @"-RageHudPreview", @"YES", @"-RageAutoStart", @"YES", @"-RageHudScene", @"offer" ]];
    XCTAssertTrue([_app.buttons[@"Accept"] waitForExistenceWithTimeout:60]);
    XCTAssertTrue(_app.buttons[@"Accept"].isHittable && _app.buttons[@"Decline"].isHittable);
    XCTAssertTrue(_app.staticTexts[@"Name of the job"].exists);
    XCTAssertFalse(_app.buttons[@"Fire"].exists);
    [self screenshot:@"offer"];
    [_app.buttons[@"Accept"] tap];
    NSDictionary* s = [self status];
    XCTAssertEqual([s[@"more"][5] intValue], 1);
    XCTAssertEqual([s[@"more"][6] intValue], 0);
    XCTAssertFalse(_app.buttons[@"Accept"].exists);
    XCTAssertTrue(_app.buttons[@"Fire"].exists);
}

// What somebody meets who has never seen this: every way the first start can go wrong, one after the other, each with
// words that say what to do. On one device after the other, and for looking at.
- (void)testWelcomeToAStranger {
    NSString* const game = NSProcessInfo.processInfo.environment[@"RAGE_STRANGER"];
    NSString* const playable = NSProcessInfo.processInfo.environment[@"RAGE_PLAYABLE"];
    if (!game || !playable) return;
    NSFileManager* const files = NSFileManager.defaultManager;
    NSString* const here = [NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString];
    [files createDirectoryAtPath:here withIntermediateDirectories:YES attributes:nil error:nil];
    const auto copyOf = [&](NSString* from, NSString* name) {
        NSString* to = [here stringByAppendingPathComponent:name];
        XCTAssertTrue([files copyItemAtPath:from toPath:to error:nil]);
        return to;
    };
    const auto cut = [&](NSString* folder, NSString* file, NSUInteger left) {
        NSString* path = [folder stringByAppendingPathComponent:file];
        NSData* all = [NSData dataWithContentsOfFile:path];
        XCTAssertGreaterThan(all.length, left);
        XCTAssertTrue([[all subdataWithRange:NSMakeRange(0, left)] writeToFile:path atomically:YES]);
    };
    const auto press = [&](NSString* name) {
        XCUIElement* b = self->_app.buttons[name];
        XCTAssertTrue([b waitForExistenceWithTimeout:60], @"%@", name);
        XCTAssertTrue(b.isHittable, @"%@", name);
        [b tap];
    };
    // The title of the panel, and a picture of it.
    const auto told = [&](NSString* title, NSString* picture) {
        XCTAssertTrue([self->_app.staticTexts[title] waitForExistenceWithTimeout:60], @"%@", title);
        for (XCUIElement* b in self->_app.buttons.allElementsBoundByIndex) XCTAssertTrue(b.isHittable, @"%@", b.label);
        [self screenshot:[@"look-first-" stringByAppendingString:picture]];
    };
    NSString* const choose = @"Choose the game's folder";

    [self launch:@[]];
    told(@"Add your game files", @"1-nothing");

    NSString* const empty = [here stringByAppendingPathComponent:@"empty"];
    [files createDirectoryAtPath:empty withIntermediateDirectories:YES attributes:nil error:nil];
    [self launch:@[ @"-RageTestFolder", empty ]];
    press(choose);
    told(@"This folder cannot be used", @"2-wrong");
    [self launch:@[ @"-RageTestFolder", [game stringByAppendingPathComponent:@"virtualtextures"] ]];
    press(choose);
    told(@"This folder cannot be used", @"3-inside");

    NSString* const half = copyOf(game, @"half");
    cut(half, @"base/gameresources.resources", 100);
    [self launch:@[ @"-RageTestFolder", half ]];
    press(choose);
    told(@"This folder cannot be used", @"4-half");

    NSString* const without = copyOf(game, @"without");
    XCTAssertTrue([files removeItemAtPath:[without stringByAppendingPathComponent:@"virtualtextures/town.pages"] error:nil]);
    XCTAssertTrue([NSData.data writeToFile:[without stringByAppendingPathComponent:@"virtualtextures/pit.pages"] atomically:YES]);
    [self launch:@[ @"-RageTestFolder", without ]];
    press(choose);
    told(@"This copy of the game is not complete", @"5-without");
    XCTAssertTrue(_app.buttons[@"Look again"].exists);

    [self launch:@[ @"-RageTestFolder", game, @"-RageTestRoom", @"1000" ]];
    press(choose);
    told(@"Not enough free space", @"6-full");

    // Away in the middle, as when the screen is locked, and back.
    NSArray* const slowly = @[ @"-RageTestFolder", game, @"-RageTestSlow", @"YES" ];
    [self launch:slowly];
    press(choose);
    told(@"Copy your game?", @"7-offer");
    press(@"Copy everything");
    XCTAssertTrue([_app.staticTexts[@"Copying your game"] waitForExistenceWithTimeout:20]);
    [NSThread sleepForTimeInterval:2];
    told(@"Copying your game", @"8-copying");
    [XCUIDevice.sharedDevice pressButton:XCUIDeviceButtonHome];
    [NSThread sleepForTimeInterval:1];
    [_app activate];
    XCTAssertTrue([_app.staticTexts[@"Copying your game"] waitForExistenceWithTimeout:20]);
    // And ended by the system meanwhile.
    [_app terminate];
    [self launch:@[ @"-RageTestFolder", game, @"-RageTestBreak", @"YES" ]];
    told(@"Go on copying your game?", @"9-go-on");
    press(@"Go on");
    press(@"Copy everything");
    told(@"The copy broke off", @"10-broken-off");

    // What is on the device already is no game, or half of one.
    [self launch:@[ @"-RageTestGame", empty ]];
    press(@"Do not ask again");
    told(@"The game is not here yet", @"11-empty");
    [self launch:@[ @"-RageTestGame", half ]];
    told(@"The game is not complete", @"12-half-here");

    // One that can be played, but for two places, and one folder too deep.
    NSString* const deep = [here stringByAppendingPathComponent:@"deep"];
    [files createDirectoryAtPath:deep withIntermediateDirectories:YES attributes:nil error:nil];
    NSString* const some = copyOf(playable, @"deep/RAGE");
    XCTAssertTrue([files removeItemAtPath:[some stringByAppendingPathComponent:@"virtualtextures/wellspring.pages"] error:nil]);
    cut(some, @"virtualtextures/bash_tv.pages", 1000);
    [self launch:@[ @"-RageTestGame", deep ]];
    [[self rowOf:@"Copy more of the game"] tap];
    XCTAssertTrue([_app.staticTexts[@"Wellspring"] waitForExistenceWithTimeout:20] && _app.staticTexts[@"Bash Tv"].exists);
    [NSThread sleepForTimeInterval:1];
    [self screenshot:@"look-first-13-not-here"];
    [files removeItemAtPath:here error:nil];
}

// The system's folder picker opens, and what is needed of a stand-in for the game is copied. The last test, by its name:
// afterwards the app has a game folder. The workflow looks at the files.
- (void)testTheFolderOfTheGame {
    [self launch:@[]];
    XCUIElement* choose = _app.buttons[@"Choose the game's folder"];
    XCTAssertTrue([choose waitForExistenceWithTimeout:60]);
    [choose tap];
    XCUIElement* cancel = _app.buttons[@"Cancel"];
    XCTAssertTrue([cancel waitForExistenceWithTimeout:60]);
    [self screenshot:@"folder-picker"];
    [cancel tap];
    XCTAssertTrue([choose waitForExistenceWithTimeout:20]);

    NSString* game = NSProcessInfo.processInfo.environment[@"RAGE_STAND_IN"];
    if (!game) return;
    // Not a game.
    [self launch:@[ @"-RageTestFolder", [game stringByAppendingPathComponent:@"virtualtextures"] ]];
    XCTAssertTrue([choose waitForExistenceWithTimeout:60]);
    [choose tap];
    XCTAssertTrue([_app.buttons[@"Choose another folder"] waitForExistenceWithTimeout:20]);
    [self screenshot:@"folder-wrong"];

    // One that is inside the game.
    [self launch:@[ @"-RageTestFolder", [game stringByAppendingPathComponent:@"base"] ]];
    XCTAssertTrue([choose waitForExistenceWithTimeout:60]);
    [choose tap];
    XCTAssertTrue([_app.buttons[@"Choose another folder"] waitForExistenceWithTimeout:20]);

    // The device is full.
    XCUIElement* const first = _app.buttons[@"Only the first part"];
    XCUIElement* const later = _app.buttons[@"Not now"];
    [self launch:@[ @"-RageTestFolder", game, @"-RageTestRoom", @"1000" ]];
    XCTAssertTrue([choose waitForExistenceWithTimeout:60]);
    [choose tap];
    XCTAssertTrue([_app.buttons[@"Look again"] waitForExistenceWithTimeout:20]);
    XCTAssertTrue(!first.exists && !_app.buttons[@"Copy everything"].exists && later.isHittable);
    [self screenshot:@"copy-no-room"];

    // The drive is pulled out half way, and the app is opened again without it being asked for.
    [self launch:@[ @"-RageTestFolder", game, @"-RageTestBreak", @"YES" ]];
    XCTAssertTrue([choose waitForExistenceWithTimeout:60]);
    [choose tap];
    XCTAssertTrue([first waitForExistenceWithTimeout:20]);
    XCTAssertTrue(_app.buttons[@"Copy everything"].isHittable && first.isHittable && later.isHittable);
    [self screenshot:@"copy-offer"];
    [first tap];
    XCTAssertTrue([_app.buttons[@"Try again"] waitForExistenceWithTimeout:20]);
    [self screenshot:@"copy-broken-off"];
    [self launch:@[]];
    XCUIElement* const on = _app.buttons[@"Go on"];
    XCTAssertTrue([on waitForExistenceWithTimeout:60]);
    [self screenshot:@"copy-go-on"];
    [on tap];
    XCTAssertTrue([first waitForExistenceWithTimeout:20]);
    [first tap];
    XCTAssertTrue([first waitForNonExistenceWithTimeout:20]);
    [NSThread sleepForTimeInterval:3];
    [self screenshot:@"copied"];

    // The end of what was copied: the way on is the same folder again.
    [self launch:@[ @"-RageTestFolder", game, @"-RageTestNotHere", @"virtualtextures/pit.pages" ]];
    XCTAssertTrue([choose waitForExistenceWithTimeout:60]);
    XCTAssertTrue([_app.staticTexts[@"This place is not here yet"] waitForExistenceWithTimeout:20]);
    [NSThread sleepForTimeInterval:2];  // and it stays
    XCTAssertTrue(_app.staticTexts[@"This place is not here yet"].exists);
    [self screenshot:@"not-here-yet"];
    [choose tap];
    XCTAssertTrue([_app.buttons[@"Copy the rest"] waitForExistenceWithTimeout:20]);
    XCTAssertTrue(!first.exists);
    [self screenshot:@"copy-the-rest"];
    [later tap];
}

@end
