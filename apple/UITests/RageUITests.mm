// Plays the test level with real touches and checks the outcome through the status the app
// publishes on its overlay when launched with -RageStatus YES.
#import <XCTest/XCTest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>
#include "app/app_name.h"

@interface RageUITests : XCTestCase
@end

@implementation RageUITests {
    XCUIApplication* _app;
    NSDate* _begun;
    int _launches;
    NSTimeInterval _launching, _waiting;  // in all, for the note at the end
}

// Where the time went. What is left is the test's own: touches, questions, pictures, and rests of a fixed length.
- (void)tearDown {
    [self note:[NSString stringWithFormat:@"time: %.0f s, of these %.0f s for %d starts of the app, %.0f s of waiting for something to come", -_begun.timeIntervalSinceNow, _launching, _launches, _waiting]];
    [super tearDown];
}

- (void)setUp {
    _begun = [NSDate date];
    self.continueAfterFailure = NO;
    XCUIDevice.sharedDevice.orientation = UIDeviceOrientationLandscapeLeft;
}

- (void)launch:(NSArray<NSString*>*)arguments {
    _app = [XCUIApplication new];
    _app.launchArguments = [@[ @"-RageStatus", @"YES" ] arrayByAddingObjectsFromArray:arguments];
    NSDate* const asked = [NSDate date];
    [_app launch];
    ++_launches, _launching -= asked.timeIntervalSinceNow;
    // It happens that the simulator goes on to say where things are as if the device stood upright, while the app and the
    // picture lie on their side: then all that is measured or dragged is turned by a quarter. The app has no upright view.
    const auto lies = [&]() -> BOOL {
        if (self->_app.state != XCUIApplicationStateRunningForeground) return YES;  // nothing to ask
        XCUIElement* const window = self->_app.windows.firstMatch;
        if (!window.exists) return NO;
        const CGRect all = window.frame;
        return all.size.width > all.size.height;
    };
    for (int i = 0; i < 2 && ![self within:5 comes:^BOOL { return lies(); }]; ++i) {
        XCUIElement* const window = _app.windows.firstMatch;
        const CGRect all = window.exists ? window.frame : CGRectZero;
        [self note:[NSString stringWithFormat:@"TURNED: the test sees a window of %.0fx%.0f, the device is told to lie %ld; the app says: %@", all.size.width, all.size.height, long(XCUIDevice.sharedDevice.orientation), [self statusNow][@"way"] ?: @"nothing yet"]];
        XCUIDevice.sharedDevice.orientation = UIDeviceOrientationPortrait;
        [NSThread sleepForTimeInterval:1];
        XCUIDevice.sharedDevice.orientation = UIDeviceOrientationLandscapeLeft;
    }
}

// For whoever reads the results, next to the pictures. The workflow shows it.
- (void)note:(NSString*)what {
    NSLog(@"%@", what);
    NSString* dir = NSProcessInfo.processInfo.environment[@"RAGE_SCREENSHOTS"];
    if (!dir) return;
    NSString* path = [dir stringByAppendingPathComponent:@"notes.txt"];
    NSString* all = [NSString stringWithContentsOfFile:path encoding:NSUTF8StringEncoding error:nil] ?: @"";
    [[all stringByAppendingFormat:@"%@: %@\n", self.name, what] writeToFile:path atomically:YES encoding:NSUTF8StringEncoding error:nil];
}

- (NSString*)stateOfTheApp {
    switch (_app.state) {
    case XCUIApplicationStateNotRunning: return @"has ended";
    case XCUIApplicationStateRunningBackgroundSuspended: return @"is asleep in the background";
    case XCUIApplicationStateRunningBackground: return @"is in the background";
    case XCUIApplicationStateRunningForeground: return @"runs";
    default: return @"is in an unknown state";
    }
}

// What there was when something was not as it should be: whether the app runs, all that is on the screen, and a picture.
- (void)recordIssue:(XCTIssue*)issue {
    if (_app) {
        [self note:[NSString stringWithFormat:@"FAILED, and the app %@: %@", [self stateOfTheApp], issue.compactDescription]];
        if (NSString* dir = NSProcessInfo.processInfo.environment[@"RAGE_SCREENSHOTS"]) {
            NSString* path = [dir stringByAppendingPathComponent:@"look-failed"];
            [XCUIScreen.mainScreen.screenshot.PNGRepresentation writeToFile:[path stringByAppendingString:@".png"] atomically:YES];
            if (_app.state == XCUIApplicationStateRunningForeground)
                [_app.debugDescription writeToFile:[path stringByAppendingString:@".txt"] atomically:YES encoding:NSUTF8StringEncoding error:nil];
        }
    }
    [super recordIssue:issue];
}

// The menu has it while it is open, otherwise the corner of the screen. While a level loads nothing has it, and between
// two looks the menu may have closed: so nil is no failure.
- (NSDictionary*)statusNow {
    // One question for both: with one after the other, the menu could open in between, and what was there is gone.
    XCUIElement* e = [_app.staticTexts matchingPredicate:[NSPredicate predicateWithFormat:@"identifier IN %@", @[ @"menu", @"hud", @"film" ]]].firstMatch;
    // Asked of the element itself: its snapshot did not give the text in a way that could be read.
    const id value = e.exists ? e.value : nil;
    NSData* json = [value isKindOfClass:NSString.class] ? [(NSString*)value dataUsingEncoding:NSUTF8StringEncoding] : nil;
    id s = json.length ? [NSJSONSerialization JSONObjectWithData:json options:0 error:nil] : nil;
    return [s isKindOfClass:NSDictionary.class] ? s : nil;
}

// The machines that run this can be very slow, so whatever is waited for gets that long. It costs nothing when all is well.
static const NSTimeInterval kPatience = 90;

- (BOOL)within:(NSTimeInterval)seconds comes:(BOOL (^)(void))what {
    NSDate* const begun = [NSDate date];
    BOOL came = what();
    while (!came && _app.state != XCUIApplicationStateNotRunning && -begun.timeIntervalSinceNow <= seconds) {
        [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.3]];  // news of the app's state come this way
        came = what();
    }
    _waiting -= begun.timeIntervalSinceNow;
    if (!came) return NO;
    if (-begun.timeIntervalSinceNow > 15) [self note:[NSString stringWithFormat:@"slow: waited %.0f s", -begun.timeIntervalSinceNow]];
    return YES;
}

- (NSDictionary*)status {
    [NSThread sleepForTimeInterval:1.2];  // the app refreshes it twice a second
    __block NSDictionary* s = nil;
    const BOOL came = [self within:kPatience comes:^BOOL { return (s = [self statusNow]) != nil; }];
    XCTAssertTrue(came, @"the app says nothing of its status, and it %@", [self stateOfTheApp]);
    NSLog(@"status %@", s);
    return s;
}

// Presses a button until what it is for has come. On a machine that is too busy a touch can get lost: then once more, and
// that is written down, so that one that the app itself swallows is noticed, as it happens every time.
- (void)press:(XCUIElement*)button until:(BOOL (^)(void))came {
    const BOOL there = [button waitForExistenceWithTimeout:kPatience];
    XCTAssertTrue(there, @"%@", button);
    if (!there) return;  // or the test ends here, see testInterruptions
    NSString* const name = button.label;
    [button tap];
    if ([self within:20 comes:came]) return;
    if (button.exists && button.isHittable && !came()) {
        [self note:[NSString stringWithFormat:@"LOST TAP on \"%@\", pressing it again; before that %@; %@", name, [self statusNow][@"presses"], [self statusNow][@"cancelledBy"]]];
        [button tap];
    }
    XCTAssertTrue([self within:kPatience comes:came], @"\"%@\" was pressed, and nothing came of it; the app %@; %@", name, [self stateOfTheApp], [self statusNow][@"presses"]);
}

- (void)press:(XCUIElement*)button for:(XCUIElement*)next {
    [self press:button until:^BOOL { return next.exists; }];
}

// One that is not there any more once it has done its work.
- (void)pressAway:(XCUIElement*)button {
    [self press:button until:^BOOL { return !button.exists; }];
}

- (void)openMenu {
    [self press:_app.buttons[@"Pause"] for:_app.staticTexts[@"menu"]];
}

// Until the app is really in the background: while it is on its way there, the simulator may fail to end it.
- (void)goHome {
    [XCUIDevice.sharedDevice pressButton:XCUIDeviceButtonHome];
    XCTAssertTrue([self within:kPatience comes:^BOOL {
        return _app.state == XCUIApplicationStateRunningBackgroundSuspended || [_app waitForState:XCUIApplicationStateRunningBackground timeout:2];
    }]);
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
    [self slide:name from:a to:b hold:0.2];
}

- (void)slide:(NSString*)name from:(CGFloat)a to:(CGFloat)b hold:(NSTimeInterval)hold {
    XCUIElement* slider = _app.sliders[name];
    XCTAssertTrue(slider.isHittable);
    const CGFloat w = slider.frame.size.width, knob = 28;
    const auto at = [&](CGFloat f) { return [slider coordinateWithNormalizedOffset:CGVectorMake((knob / 2 + f * (w - knob)) / w, 0.5)]; };
    [at(a) pressForDuration:0.3 thenDragToCoordinate:at(b) withVelocity:XCUIGestureVelocitySlow thenHoldForDuration:hold];
}

- (void)testPlayingWithTouches {
    [self launch:@[]];
    XCUIElement* start = _app.buttons[@"Explore the test level"];
    XCTAssertTrue([start waitForExistenceWithTimeout:kPatience]);
    XCTAssertTrue(_app.buttons[@"Check again"].exists);
    [self pressAway:start];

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
    [self press:_app.buttons[@"Fly"] for:_app.buttons[@"Walk"]];
    XCTAssertTrue([_app.buttons[@"Walk"] waitForExistenceWithTimeout:kPatience]);
    [_app.buttons[@"Up"] pressForDuration:0.3];
    s = [self status];
    XCTAssertTrue([s[@"flying"] boolValue]);
    XCTAssertGreaterThan([s[@"feet"][2] doubleValue], 0.5);
    [self screenshot:@"touch-flying"];

    // Back to walking: falls to the floor again.
    [self press:_app.buttons[@"Walk"] for:_app.buttons[@"Fly"]];
    s = [self status];
    XCTAssertTrue([s[@"grounded"] boolValue]);

    // The menu leads back to the instructions while there is no game folder.
    [self openMenu];
    XCTAssertTrue([_app.buttons[@"Resume"] waitForExistenceWithTimeout:kPatience]);
    XCTAssertTrue([[self status][@"panel"] boolValue]);
    [self screenshot:@"menu"];
    [self pressAway:_app.buttons[@"Resume"]];
    XCTAssertFalse([[self status][@"panel"] boolValue]);
    [self openMenu];
    [self press:_app.buttons[@"Add your game files"] for:_app.buttons[@"Check again"]];
    XCTAssertTrue([_app.buttons[@"Check again"] waitForExistenceWithTimeout:kPatience]);
    XCTAssertTrue(_app.staticTexts[@"Add your game files"].exists);
    [self pressAway:_app.buttons[@"Explore the test level"]];
    XCTAssertTrue([_app.buttons[@"Pause"] waitForExistenceWithTimeout:kPatience]);
}

// The middle of the screen, 64 x 64 points of it from 0 to 1, the same ones each time.
- (std::vector<double>)middleOfTheScreen {
    constexpr size_t n = 64;
    std::vector<uint8_t> px(n * n * 4);
    UIImage* const picture __attribute__((objc_precise_lifetime)) = XCUIScreen.mainScreen.screenshot.image;  // has what follows
    CGImageRef const all = picture.CGImage;
    const CGFloat w = CGImageGetWidth(all), h = CGImageGetHeight(all);
    CGImageRef const middle = CGImageCreateWithImageInRect(all, CGRectMake(w * 0.3, h * 0.3, w * 0.4, h * 0.4));
    CGColorSpaceRef const colors = CGImageGetColorSpace(all);  // as they are, not made into others
    CGContextRef const c = CGBitmapContextCreate(px.data(), n, n, 8, n * 4, colors, uint32_t(kCGImageAlphaNoneSkipLast) | uint32_t(kCGBitmapByteOrder32Big));
    XCTAssertTrue(middle && c);
    if (c && middle) CGContextDrawImage(c, CGRectMake(0, 0, n, n), middle);
    CGContextRelease(c);
    CGImageRelease(middle);
    std::vector<double> out;
    for (size_t i = 0; i < n * n; ++i) out.push_back((px[i * 4] + px[i * 4 + 1] + px[i * 4 + 2]) / 765.0);
    return out;
}

// The brightness that the player chooses, in numbers: more is brighter, and what is dark gains most.
- (void)testBrightnessInNumbers {
    std::vector<double> at[3];
    const int percent[3] = {70, 100, 150};
    for (int i = 0; i < 3; ++i) {
        [self launch:@[ @"-RageAutoStart", @"YES", @"-RageSettings", [NSString stringWithFormat:@"brightness %d", percent[i]] ]];
        [self status];
        [NSThread sleepForTimeInterval:3];
        at[i] = [self middleOfTheScreen];
        [self screenshot:[NSString stringWithFormat:@"brightness-%d", percent[i]]];
    }
    // The darker and the brighter half of it, as it is at 100.
    std::vector<double> order = at[1];
    std::nth_element(order.begin(), order.begin() + long(order.size() / 2), order.end());
    const double half = order[order.size() / 2];
    double mean[3][2] = {}, count[2] = {};
    for (size_t k = 0; k < at[1].size(); ++k) {
        const int side = at[1][k] > half;
        ++count[side];
        for (int i = 0; i < 3; ++i) mean[i][side] += at[i][k];
    }
    XCTAssertTrue(count[0] > 0 && count[1] > 0);
    for (auto& m : mean) m[0] /= count[0], m[1] /= count[1];
    [self note:[NSString stringWithFormat:@"brightness 70, 100, 150: the dark half %.3f %.3f %.3f, the bright half %.3f %.3f %.3f", mean[0][0], mean[1][0], mean[2][0], mean[0][1], mean[1][1], mean[2][1]]];
    for (int side = 0; side < 2; ++side) XCTAssertTrue(mean[0][side] < mean[1][side] && mean[1][side] < mean[2][side]);
    XCTAssertGreaterThan(mean[2][0] / mean[1][0], mean[2][1] / mean[1][1]);
    XCTAssertLessThan(mean[0][0] / mean[1][0], mean[0][1] / mean[1][1]);
}

// Through the pages of the menu, and settings that take effect.
- (void)testMenuAndSettings {
    [self launch:@[ @"-RageHudPreview", @"YES", @"-RageAutoStart", @"YES" ]];
    XCUIElement* pause = _app.buttons[@"Pause"];
    XCTAssertTrue([pause waitForExistenceWithTimeout:kPatience]);
    const CGFloat right = CGRectGetMidX(_app.buttons[@"Fire"].frame), all = _app.frame.size.width;
    XCTAssertGreaterThan(right, all / 2);
    [self openMenu];
    for (NSString* tab in @[ @"Jobs", @"Map", @"Inventory", @"Settings" ]) {
        [self press:_app.buttons[tab] until:^BOOL { return [[self statusNow][@"menu"] isEqual:tab]; }];
        [self screenshot:[@"menu-" stringByAppendingString:tab.lowercaseString]];
        if (![tab isEqual:@"Jobs"]) continue;
        // What is done is folded under one row.
        XCUIElement* const over = _app.staticTexts[@"Another one"];
        XCTAssertFalse(over.exists);
        [self press:_app.buttons[@"Done"] for:over];
        [self screenshot:@"menu-jobs-done"];
    }
    [self press:_app.buttons[@"Controls"] for:_app.sliders[@"Look speed"]];
    [self slide:@"Look speed" from:0.32 to:1];
    [self screenshot:@"menu-slider"];
    NSLog(@"slider status: %@ says %@", NSStringFromCGRect(_app.sliders[@"Look speed"].frame), _app.sliders[@"Look speed"].value);
    XCUIElement* left = _app.buttons[@"Left-handed"];
    for (int i = 0; i < 3 && !left.isHittable; ++i) [self dragFrom:CGVectorMake(0.45, 0.8) to:CGVectorMake(0.45, 0.4) hold:0.2];
    [self press:left until:^BOOL { return [[self statusNow][@"settings"] containsString:@"left_handed 100"]; }];
    NSString* settings = [self status][@"settings"];
    XCTAssertTrue([settings containsString:@"left_handed 100"], @"%@", settings);
    XCTAssertFalse([settings containsString:@"touch_speed 100\n"], @"%@", settings);
    [self screenshot:@"menu-controls"];
    [self pressAway:_app.buttons[@"Back"]];
    XCTAssertEqualObjects([self status][@"menu"], @"Settings");
    [self pressAway:_app.buttons[@"Resume the game"]];
    XCTAssertFalse([[self status][@"panel"] boolValue]);
    XCTAssertLessThan(CGRectGetMidX(_app.buttons[@"Fire"].frame), all / 2);
    [self screenshot:@"left-handed"];
    // They are kept: put them back for the other tests.
    [self openMenu];
    [self press:_app.buttons[@"Settings"] for:_app.buttons[@"Controls"]];
    [self press:_app.buttons[@"Controls"] for:_app.sliders[@"Look speed"]];
    [self slide:@"Look speed" from:1 to:0.32];
    for (int i = 0; i < 3 && !left.isHittable; ++i) [self dragFrom:CGVectorMake(0.45, 0.8) to:CGVectorMake(0.45, 0.4) hold:0.2];
    [self press:left until:^BOOL { return [[self statusNow][@"settings"] containsString:@"left_handed 0"]; }];
    XCTAssertTrue([[self status][@"settings"] containsString:@"left_handed 0"]);
}

// The controls of a mission, shown over the test level.
- (void)testMissionControls {
    [self launch:@[ @"-RageHudPreview", @"YES", @"-RageAutoStart", @"YES" ]];
    XCUIElement* fire = _app.buttons[@"Fire"];
    XCTAssertTrue([fire waitForExistenceWithTimeout:kPatience]);
    XCTAssertTrue(_app.staticTexts[@"What the mission asks for"].exists);
    XCTAssertFalse(_app.buttons[@"Fly"].exists);
    for (NSString* name in @[ @"Fire", @"Aim", @"Reload", @"Jump", @"Crouch", @"Use", @"Bandage", @"Pause", @"Next weapon", @"Throw Grenades", @"Choose what to throw", @"Next ammo", @"Melee attack" ]) XCTAssertTrue(_app.buttons[name].isHittable, @"%@", name);
    [self screenshot:@"mission-controls"];
    [self checkApart:@[ @"Fire", @"Aim", @"Reload", @"Jump", @"Crouch", @"Use", @"Bandage", @"Next weapon", @"Throw Grenades", @"Choose what to throw", @"Next ammo", @"Melee attack" ]];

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
    [self checkApart:@[ @"Scope", @"Aim", @"Fire", @"Next ammo", @"Bandage", @"Pause" ]];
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
    [_app.buttons[@"Bandage"] tap];
    [self status];
    XCTAssertFalse(_app.buttons[@"Bandage"].exists);
    for (NSString* name in @[ @"Next weapon", @"Throw Grenades", @"Melee attack" ]) [_app.buttons[name] tap];
    s = [self status];
    for (int i = 0; i < 3; ++i) XCTAssertEqual([s[@"more"][i] intValue], 1);
    XCTAssertFalse(_app.buttons[@"Boost"].exists || _app.buttons[@"Accept"].exists);
    // All weapons at once; holding the button does not go on to the next one.
    [_app.buttons[@"Next weapon"] pressForDuration:0.8];
    XCTAssertTrue([_app.buttons[@"Second weapon"] waitForExistenceWithTimeout:kPatience]);
    XCTAssertTrue(_app.buttons[@"First weapon"].isHittable && _app.buttons[@"Other rounds"].isHittable && _app.buttons[@"Bolts"].isHittable);
    [self screenshot:@"weapons"];
    [_app.buttons[@"Bolts"] tap];
    s = [self status];
    XCTAssertEqual([s[@"more"][0] intValue], 1);
    XCTAssertFalse(_app.buttons[@"Second weapon"].exists);
}

- (void)testDrivingControls {
    [self launch:@[ @"-RageHudPreview", @"YES", @"-RageAutoStart", @"YES", @"-RageHudScene", @"drive", @"-AppleLocale", @"en_US" ]];
    XCTAssertTrue([_app.buttons[@"Boost"] waitForExistenceWithTimeout:kPatience]);
    for (NSString* name in @[ @"Boost", @"Handbrake", @"Back on the wheels", @"Use", @"Fire", @"Next weapon", @"Repair", @"Use Grenades", @"Choose what to throw" ]) XCTAssertTrue(_app.buttons[name].isHittable, @"%@", name);
    XCTAssertFalse(_app.buttons[@"Aim"].exists || _app.buttons[@"Reload"].exists);
    XCTAssertTrue(_app.staticTexts[@"40 mph"].exists && _app.staticTexts[@"0.2 mi"].exists);
    XCTAssertEqualObjects(_app.staticTexts[@"hint"].label, @"Push the stick forward to drive. Pull it back to brake. The use button (hand) gets you out.");
    [self screenshot:@"driving-controls"];
    [self checkApart:@[ @"Boost", @"Handbrake", @"Back on the wheels", @"Use", @"Fire", @"Next weapon", @"Repair", @"Use Grenades", @"Choose what to throw" ]];
    [_app.buttons[@"Boost"] pressForDuration:0.4];
    [_app.buttons[@"Handbrake"] tap];
    NSDictionary* s = [self status];
    XCTAssertEqual([s[@"more"][3] intValue], 1);
    XCTAssertEqual([s[@"more"][4] intValue], 1);
    XCTAssertEqual([s[@"taps"][0] intValue], 0);
}

// Pictures of what is tight on a small screen and lost on a large one. The workflow runs it on several devices.
- (void)testLooksOnThisDevice {
    NSArray* const driving = @[ @"Boost", @"Handbrake", @"Back on the wheels", @"Use", @"Fire", @"Next weapon", @"Repair", @"Use Grenades", @"Choose what to throw" ];
    // The right hand last, for what follows.
    for (NSString* left in @[ @"YES", @"NO" ]) {
        NSArray* const preview = @[ @"-RageHudPreview", @"YES", @"-RageAutoStart", @"YES", @"-RageLeftHanded", left ];
        NSString* const look = left.boolValue ? @"look-left-" : @"look-";
        // Once as chosen, once as the region has it.
        [self launch:[preview arrayByAddingObjectsFromArray:left.boolValue ? @[ @"-RageHudScene", @"drive", @"-RageSettings", @"units 200" ] : @[ @"-RageHudScene", @"drive", @"-AppleLocale", @"en_US" ]]];
        XCUIElement* hint = _app.staticTexts[@"hint"];
        XCTAssertTrue([hint waitForExistenceWithTimeout:kPatience]);
        [self screenshot:[look stringByAppendingString:@"drive"]];
        XCTAssertTrue(_app.staticTexts[left.boolValue ? @"64 km/h" : @"40 mph"].exists && _app.staticTexts[left.boolValue ? @"340 m" : @"0.2 mi"].exists);
        for (NSString* name in driving) XCTAssertTrue(_app.buttons[name].isHittable, @"%@", name);
        XCTAssertEqual(CGRectGetMidX(_app.buttons[@"Fire"].frame) < CGRectGetMidX(_app.windows.firstMatch.frame), left.boolValue);
        [self checkApart:driving];
        [self checkClear:hint];

        [self launch:[preview arrayByAddingObjectsFromArray:@[ @"-RageHudScene", @"hint" ]]];
        XCTAssertTrue([hint waitForExistenceWithTimeout:kPatience]);
        [self screenshot:[look stringByAppendingString:@"foot"]];
        [self checkClear:hint];

        [self launch:preview];
        XCUIElement* message = _app.staticTexts[@"message"];
        XCTAssertTrue([message waitForExistenceWithTimeout:kPatience]);
        [self screenshot:[look stringByAppendingString:@"message"]];
        [self checkClear:message];
        XCTAssertFalse(CGRectIntersectsRect(_app.staticTexts[@"title"].frame, _app.staticTexts[@"objective"].frame));
        XCUIElement* distance = _app.staticTexts[@"distance"];
        if (distance.exists && distance.label.length) XCTAssertFalse(CGRectIntersectsRect(_app.staticTexts[@"title"].frame, distance.frame));

        [self launch:[preview arrayByAddingObjectsFromArray:@[ @"-RageHudScene", @"long" ]]];
        XCTAssertTrue([message waitForExistenceWithTimeout:kPatience]);
        [self screenshot:[look stringByAppendingString:@"long"]];
        for (NSString* text in @[ @"message", @"speech", @"prompt" ]) [self checkClear:_app.staticTexts[text]];
        XCTAssertTrue([message.label hasPrefix:@"The game tells"] && [message.label hasSuffix:@"."] && ![message.label containsString:@"The last one"], @"%@", message.label);
    }
    // The largest buttons with all of the text at once.
    NSArray* const preview = @[ @"-RageHudPreview", @"YES", @"-RageAutoStart", @"YES" ];
    for (NSString* left in @[ @"YES", @"NO" ]) {
        [self launch:[preview arrayByAddingObjectsFromArray:@[ @"-RageHudScene", @"long", @"-RageSettings", @"button_size 140", @"-RageLeftHanded", left ]]];
        XCTAssertTrue([_app.staticTexts[@"message"] waitForExistenceWithTimeout:kPatience]);
        [self screenshot:left.boolValue ? @"look-left-long-buttons" : @"look-long-buttons"];
        XCTAssertEqual(CGRectGetMidX(_app.buttons[@"Fire"].frame) < CGRectGetMidX(_app.windows.firstMatch.frame), left.boolValue);
        [self checkApart:@[ @"Fire", @"Aim", @"Reload", @"Jump", @"Crouch", @"Use", @"Bandage", @"Next weapon", @"Throw Grenades", @"Choose what to throw", @"Next ammo", @"Melee attack", @"Use Sentry Turret" ]];
        for (NSString* text in @[ @"message", @"speech", @"prompt", @"gear", @"ammo" ]) [self checkClear:_app.staticTexts[text]];
        XCTAssertGreaterThan(CGRectGetMinY(_app.staticTexts[@"prompt"].frame), CGRectGetMaxY(_app.staticTexts[@"speech"].frame));
        XCTAssertGreaterThanOrEqual(CGRectGetMinY(_app.staticTexts[@"gear"].frame), CGRectGetMaxY(_app.staticTexts[@"prompt"].frame));
    }
    // At a gun that stands there nobody jumps or crouches.
    [self launch:[preview arrayByAddingObjectsFromArray:@[ @"-RageHudScene", @"gun" ]]];
    XCTAssertTrue([_app.buttons[@"Use"] waitForExistenceWithTimeout:kPatience]);
    [self screenshot:@"look-gun"];
    XCTAssertTrue(_app.buttons[@"Fire"].isHittable && !_app.buttons[@"Jump"].exists && !_app.buttons[@"Crouch"].exists);

    [self openMenu];
    XCTAssertTrue([_app.buttons[@"Achievements"] waitForExistenceWithTimeout:kPatience]);
    [self screenshot:@"look-menu"];
    XCUIElement* tryOut = [_app.buttons matchingPredicate:[NSPredicate predicateWithFormat:@"label BEGINSWITH 'Try something'"]].firstMatch;
    for (int i = 0; i < 3 && !tryOut.isHittable; ++i) [self dragFrom:CGVectorMake(0.45, 0.8) to:CGVectorMake(0.45, 0.4) hold:0.2];
    [self pressAway:tryOut];
    [NSThread sleepForTimeInterval:1];
    [self screenshot:@"look-try"];
    [self pressAway:_app.buttons[@"Back"]];
    [self press:_app.buttons[@"Achievements"] for:_app.buttons[@"Back"]];
    [NSThread sleepForTimeInterval:1];
    [self screenshot:@"look-achievements"];
    [self pressAway:_app.buttons[@"Back"]];
    [self press:_app.buttons[@"Settings"] for:_app.buttons[@"Controls"]];
    [self press:_app.buttons[@"Controls"] for:_app.sliders[@"Look speed"]];
    [NSThread sleepForTimeInterval:1];
    [self screenshot:@"look-controls"];
    [self pressAway:_app.buttons[@"Back"]];
    [self press:_app.buttons[@"Sound and text"] for:_app.buttons[@"Text size"]];
    for (int i = 0; i < 3 && !_app.buttons[@"Speed and distance"].isHittable; ++i) [self dragFrom:CGVectorMake(0.45, 0.8) to:CGVectorMake(0.45, 0.4) hold:0.2];
    [NSThread sleepForTimeInterval:1];
    [self screenshot:@"look-sound"];
    [self pressAway:_app.buttons[@"Back"]];
    XCUIElement* walls = _app.buttons[@"Skip what walls hide"];
    [self press:_app.buttons[@"Graphics"] for:walls];
    [NSThread sleepForTimeInterval:1];
    [self screenshot:@"look-picture"];
    // The menu steps aside while the finger is on it. The gesture keeps this thread, so the pictures come from another one.
    if (NSString* dir = NSProcessInfo.processInfo.environment[@"RAGE_SCREENSHOTS"])
        for (int i = 1; i <= 3; ++i)
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, int64_t(2 * i * NSEC_PER_SEC)), dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
                [XCUIScreen.mainScreen.screenshot.PNGRepresentation writeToFile:[dir stringByAppendingPathComponent:[NSString stringWithFormat:@"look-brightness-%d.png", i]] atomically:YES];
            });
    [self slide:@"Brightness" from:0.5 to:0.9 hold:6];
    XCTAssertFalse([[self status][@"settings"] containsString:@"brightness 100\n"], @"%@", [self status][@"settings"]);
    XCTAssertTrue(_app.buttons[@"Back"].isHittable && walls.exists);  // and everything is there again
    [self screenshot:@"look-brightness-after"];
    [self slide:@"Brightness" from:0.9 to:0.5];
    // All of the row, not only its upper edge: as far up as a small screen lets it come.
    const CGFloat below = CGRectGetMaxY(_app.windows.firstMatch.frame) - walls.frame.size.height / 2;
    for (int i = 0; i < 3 && CGRectGetMaxY(walls.frame) > below; ++i) [self dragFrom:CGVectorMake(0.45, 0.8) to:CGVectorMake(0.45, 0.5) hold:0.2];
    XCTAssertTrue(walls.isHittable);
    [self screenshot:@"look-picture-walls"];
    [self pressAway:_app.buttons[@"Back"]];
    [self press:_app.buttons[@"Game"] for:_app.buttons[@"Achievements"]];
    XCUIElement* help = _app.buttons[@"Help"];
    for (int i = 0; i < 3 && !help.isHittable; ++i) [self dragFrom:CGVectorMake(0.45, 0.8) to:CGVectorMake(0.45, 0.4) hold:0.2];
    [self pressAway:help];
    XCUIElement* version = [_app.buttons matchingPredicate:[NSPredicate predicateWithFormat:@"label BEGINSWITH 'Version '"]].firstMatch;
    XCTAssertTrue([version waitForExistenceWithTimeout:kPatience]);
    [self screenshot:@"look-help"];
    [version tap];
    // The app was not updated here, so these wait in the help only.
    [self pressAway:[_app.buttons matchingPredicate:[NSPredicate predicateWithFormat:@"label BEGINSWITH 'New in this version'"]].firstMatch];
    [NSThread sleepForTimeInterval:1];
    [self screenshot:@"look-news"];
    [self press:_app.buttons[@"Back"] for:version];
    [self pressAway:[_app.buttons matchingPredicate:[NSPredicate predicateWithFormat:@"label BEGINSWITH 'Getting started'"]].firstMatch];
    [NSThread sleepForTimeInterval:1];
    [self screenshot:@"look-guide"];
    [self dragFrom:CGVectorMake(0.45, 0.85) to:CGVectorMake(0.45, 0.25) hold:0.2];
    [self screenshot:@"look-guide-2"];
    XCUIElement* const feedback = [_app.buttons matchingPredicate:[NSPredicate predicateWithFormat:@"label BEGINSWITH 'Send a report'"]].firstMatch;
    [self press:_app.buttons[@"Back"] for:feedback];
    XCUIElement* where = _app.alerts.buttons[@"Next"];
    [self press:feedback for:where];
    XCTAssertTrue([where waitForExistenceWithTimeout:kPatience] && where.isHittable && _app.alerts.buttons[@"Cancel"].isHittable);
    [NSThread sleepForTimeInterval:1];  // the keyboard comes up
    [self screenshot:@"look-feedback"];
    [self pressAway:_app.alerts.buttons[@"Cancel"]];
    [self lookAtTheQuestions];
    XCUIElement* credits = _app.buttons[@"Credits"];
    for (int i = 0; i < 3 && !credits.isHittable; ++i) [self dragFrom:CGVectorMake(0.45, 0.8) to:CGVectorMake(0.45, 0.4) hold:0.2];
    [self pressAway:credits];
    [NSThread sleepForTimeInterval:1];
    [self screenshot:@"look-credits"];
    [self press:_app.buttons[@"Back"] for:_app.buttons[@"Notices"]];
    [self lookAtTheNotices:@"look-notices"];
    [self lookAtLargeText];
    [self lookAtARoundsCard];
    [self lookWithAController];
}

// From the help. All of it can be reached.
- (void)lookAtTheNotices:(NSString*)name {
    XCUIElement* const notices = _app.buttons[@"Notices"];
    for (int i = 0; i < 20 && !notices.isHittable; ++i) [self dragFrom:CGVectorMake(0.45, 0.7) to:CGVectorMake(0.45, 0.4) hold:0.2];
    [self pressAway:notices];
    [NSThread sleepForTimeInterval:1];
    [self screenshot:name];
    XCUIElement* const last = [_app.staticTexts matchingPredicate:[NSPredicate predicateWithFormat:@"label BEGINSWITH 'Letters and symbols'"]].firstMatch;
    for (int i = 0; i < 40 && !last.isHittable; ++i) {
        [self dragFrom:CGVectorMake(0.45, 0.7) to:CGVectorMake(0.45, 0.3) hold:0.1];
        if (i == 1) [self screenshot:[name stringByAppendingString:@"-2"]];
    }
    XCTAssertTrue(last.isHittable);
    [self screenshot:[name stringByAppendingString:@"-end"]];
}

// A hint and who speaks, at the same time.
- (void)checkBeside {
    XCUIElement *const hint = _app.staticTexts[@"hint"], *const speech = _app.staticTexts[@"speech"];
    XCTAssertFalse(CGRectIntersectsRect(CGRectInset(hint.frame, -8, -8), speech.frame));
    [self checkClear:speech];
}

- (void)lookAtARoundsCard {
    [self launch:@[ @"-RageHudPreview", @"YES", @"-RageAutoStart", @"YES", @"-RageHudScene", @"round" ]];
    XCUIElement* const on = _app.buttons[@"go"];
    XCTAssertTrue([on waitForExistenceWithTimeout:kPatience] && on.isHittable);
    [self screenshot:@"look-round"];
    CGFloat above = 0;
    for (int i = 0; i < 7; ++i) {
        XCUIElement *const name = _app.staticTexts[[NSString stringWithFormat:@"fact %d", i]], *const value = _app.staticTexts[[NSString stringWithFormat:@"fact %d value", i]];
        XCTAssertTrue(name.exists && value.exists, @"line %d", i);
        XCTAssertGreaterThanOrEqual(CGRectGetMinY(value.frame), above - 1);
        above = CGRectGetMaxY(value.frame);
    }
    XCTAssertLessThanOrEqual(above, CGRectGetMinY(on.frame));
    [self pressAway:on];
}

- (void)lookAtLargeText {
    NSArray* const preview = @[ @"-RageHudPreview", @"YES", @"-RageAutoStart", @"YES" ];
    for (NSArray<NSString*>* what in @[ @[ @"hint", @"hint" ], @[ @"talk", @"speech" ], @[ @"message", @"message" ], @[ @"walk", @"hint" ], @[ @"drive", @"hint" ] ]) {
        [self launch:[preview arrayByAddingObjectsFromArray:@[ @"-RageHudScene", what[0], @"-RageSettings", @"text_size 200" ]]];
        XCUIElement* text = _app.staticTexts[what[1]];
        XCTAssertTrue([text waitForExistenceWithTimeout:kPatience]);
        [self screenshot:[@"look-large-" stringByAppendingString:what[0]]];
        [self checkClear:text];
        if ([what[0] isEqualToString:@"walk"]) [self checkBeside];
    }
    [self launch:[preview arrayByAddingObjectsFromArray:@[ @"-RageHudScene", @"walk" ]]];
    XCTAssertTrue([_app.staticTexts[@"hint"] waitForExistenceWithTimeout:kPatience]);
    [self screenshot:@"look-walk"];
    [self checkBeside];
    // And one in the usual size, which is in the middle.
    [self launch:[preview arrayByAddingObjectsFromArray:@[ @"-RageHudScene", @"talk" ]]];
    XCUIElement* speech = _app.staticTexts[@"speech"];
    XCTAssertTrue([speech waitForExistenceWithTimeout:kPatience]);
    [self screenshot:@"look-talk"];
    [self checkClear:speech];
    const CGFloat usual = CGRectGetHeight(speech.frame);
    // As large as the system writes, without a choice in the app.
    [self launch:[preview arrayByAddingObjectsFromArray:@[ @"-RageHudScene", @"talk", @"-UIPreferredContentSizeCategoryName", @"UICTContentSizeCategoryAccessibilityL" ]]];
    XCTAssertTrue([speech waitForExistenceWithTimeout:kPatience]);
    [self screenshot:@"look-system-talk"];
    XCTAssertGreaterThan(CGRectGetHeight(speech.frame), usual);
    [self checkClear:speech];
}

// Nobody can press the simulator's controller. The app presses the keys itself, see playScript, and names the buttons as asked.
- (void)lookWithAController {
    NSArray* const pad = @[ @"-RageHudPreview", @"YES", @"-RageAutoStart", @"YES", @"-RagePadKind", @"DualSense" ];
    [self launch:[pad arrayByAddingObjectsFromArray:@[ @"-RageHudScene", @"offer" ]]];
    XCUIElement* offer = _app.staticTexts[@"offer-text"];
    XCTAssertTrue([offer waitForExistenceWithTimeout:kPatience]);
    XCTAssertTrue([offer.label containsString:@"Cross: accept"], @"%@", offer.label);
    [self screenshot:@"look-pad-offer"];

    [self launch:[pad arrayByAddingObjectsFromArray:@[ @"-RageHudScene", @"foot", @"-RagePadKeys", @"weapons,right,down" ]]];
    XCTAssertTrue([_app.buttons[@"Second weapon"] waitForExistenceWithTimeout:kPatience]);
    [NSThread sleepForTimeInterval:3];
    [self screenshot:@"look-pad-weapons"];

    // To the brightness and up and down again: the menu steps aside meanwhile, and comes back with the focus where it was.
    [self launch:[pad arrayByAddingObjectsFromArray:@[ @"-RagePadKeys", @"previous,down,down,accept,right,right,right,left,left,left" ]]];
    [self openMenu];
    // Away with all else is the status too, so what is seen counts. Nothing is asked whether it can be hit meanwhile: that asks the
    // menu as a finger does, and for a finger it comes back at once.
    XCUIElement* const slider = _app.sliders[@"Brightness"];
    XCTAssertTrue([slider waitForExistenceWithTimeout:kPatience]);
    std::vector<std::vector<double>> seen;
    for (NSDate* till = [NSDate dateWithTimeIntervalSinceNow:9]; till.timeIntervalSinceNow > 0;) {
        seen.push_back([self middleOfTheScreen]);
        if (seen.size() == 3) [self screenshot:@"look-pad-brightness"];
        [NSThread sleepForTimeInterval:0.2];
    }
    // At the end it is back.
    double most = 0;
    for (const std::vector<double>& then : seen) most = std::max(most, [self changedSince:then]);
    NSLog(@"the menu for the slider: %zu looks, at most %.2f of the middle was different", seen.size(), most);
    XCTAssertGreaterThan(most, 0.3);
    XCTAssertTrue(slider.exists);
    XCTAssertTrue([self within:kPatience comes:^BOOL { return [[self statusNow][@"settings"] containsString:@"brightness 100\n"]; }]);
    XCTAssertTrue([self within:kPatience comes:^BOOL { return self->_app.buttons[@"Back"].exists && self->_app.buttons[@"Back"].isHittable; }]);
    [NSThread sleepForTimeInterval:1];
    [self screenshot:@"look-pad-brightness-after"];

    // The dialog is opened by hand, and answered by the controller.
    [self launch:@[ @"-RageHudPreview", @"YES", @"-RageAutoStart", @"YES", @"-RagePadKeys", @"dialog,accept,sheet,back" ]];
    [self openMenu];
    XCUIElement* help = _app.buttons[@"Help"];
    for (int i = 0; i < 3 && !help.isHittable; ++i) [self dragFrom:CGVectorMake(0.45, 0.8) to:CGVectorMake(0.45, 0.4) hold:0.2];
    [self pressAway:help];
    XCUIElement* const feedback = [_app.buttons matchingPredicate:[NSPredicate predicateWithFormat:@"label BEGINSWITH 'Send a report'"]].firstMatch;
    [self press:feedback for:_app.alerts.firstMatch];
    // Between the dialog and the sheet the menu is free for a moment too: only when no key is left is it over.
    XCTAssertTrue([self within:kPatience comes:^BOOL { return [[self statusNow][@"keysLeft"] isEqual:@0]; }]);
    XCTAssertTrue([self within:kPatience comes:^BOOL { return !self->_app.alerts.firstMatch.exists && feedback.isHittable; }]);
    [self screenshot:@"look-pad-help"];
    // What each button on the glass is for. On a tablet the menu ends above the lower fifth.
    [self pressAway:[self upTo:@"Buttons on the screen"]];
    XCUIElement* const top = [_app.staticTexts matchingPredicate:[NSPredicate predicateWithFormat:@"label CONTAINS 'Left thumb, right thumb'"]].firstMatch;
    for (int i = 0; i < 14 && !top.isHittable; ++i) [self dragFrom:CGVectorMake(0.45, 0.7) to:CGVectorMake(0.45, 0.4) hold:0.2];
    XCTAssertTrue(top.isHittable);
    [self screenshot:@"look-help-top"];
    XCUIElement* const glass = [_app.staticTexts matchingPredicate:[NSPredicate predicateWithFormat:@"label CONTAINS 'Stack, plus and minus, tools'"]].firstMatch;
    for (int i = 0; i < 14 && !glass.isHittable; ++i) [self dragFrom:CGVectorMake(0.45, 0.7) to:CGVectorMake(0.45, 0.4) hold:0.2];
    XCTAssertTrue(glass.isHittable);
    [self screenshot:@"look-help-touch"];
    // Those of a controller, to the end: the bomb car, and what they do anywhere.
    [self press:_app.buttons[@"Back"] for:feedback];
    [self pressAway:[self upTo:@"Buttons on a controller"]];
    [NSThread sleepForTimeInterval:1];
    [self screenshot:@"look-help-pad"];
    XCUIElement* const end = [_app.staticTexts matchingPredicate:[NSPredicate predicateWithFormat:@"value CONTAINS 'offers you a job: accept'"]].firstMatch;
    for (int i = 0; i < 20 && !end.isHittable; ++i) [self dragFrom:CGVectorMake(0.45, 0.7) to:CGVectorMake(0.45, 0.4) hold:0.2];
    XCTAssertTrue(end.isHittable);
    [self screenshot:@"look-help-end"];
    [self launch:@[ @"-RageHudPreview", @"YES", @"-RageAutoStart", @"YES", @"-UIPreferredContentSizeCategoryName", @"UICTContentSizeCategoryAccessibilityL" ]];
    [self openMenu];
    for (int i = 0; i < 10 && !help.isHittable; ++i) [self dragFrom:CGVectorMake(0.45, 0.8) to:CGVectorMake(0.45, 0.4) hold:0.2];
    [self pressAway:help];
    [self lookAtTheNotices:@"look-notices-large"];
    [self press:_app.buttons[@"Back"] for:_app.buttons[@"Notices"]];
    [self pressAway:[self upTo:@"Buttons on the screen"]];
    for (int i = 0; i < 30 && !glass.isHittable; ++i) [self dragFrom:CGVectorMake(0.45, 0.7) to:CGVectorMake(0.45, 0.4) hold:0.2];
    XCTAssertTrue(glass.isHittable);
    [self screenshot:@"look-help-touch-large"];
}

// From the help and back to it. Only what is on the device is touched: nothing is sent.
- (void)lookAtTheQuestions {
    [self pressAway:[self rowOf:@"Played the original?"]];
    XCTAssertTrue([_app.buttons[@"Start"] waitForExistenceWithTimeout:kPatience]);
    [NSThread sleepForTimeInterval:1];
    [self screenshot:@"look-questions"];
    [self pressAway:_app.buttons[@"Start"]];
    XCUIElement* const slower = _app.buttons[@"Slower"];
    XCTAssertTrue([slower waitForExistenceWithTimeout:kPatience]);
    [NSThread sleepForTimeInterval:1];
    XCTAssertTrue(slower.isHittable && _app.buttons[@"I don't remember"].exists);
    [self screenshot:@"look-question"];
    [self pressAway:slower];
    XCUIElement* const next = _app.buttons[@"Next question"];
    XCTAssertTrue([next waitForExistenceWithTimeout:kPatience]);
    [NSThread sleepForTimeInterval:1];
    XCTAssertTrue(next.isHittable);
    [self screenshot:@"look-answered"];
    [self press:_app.buttons[@"Back"] for:_app.buttons[@"Continue"]];
    [NSThread sleepForTimeInterval:1];
    [self screenshot:@"look-answers"];
    [self pressAway:[self rowOf:@"Delete my answers"]];
    [self press:_app.buttons[@"Delete"] for:_app.buttons[@"Start"]];
    [self press:_app.buttons[@"Back"] for:[_app.buttons matchingPredicate:[NSPredicate predicateWithFormat:@"label BEGINSWITH 'Send a report'"]].firstMatch];
}

// "sound" of the status: whether it runs, how much the device has asked for, how often it was taken away, and how much it
// had asked for before that.
- (void)checkSounding:(NSString*)when {
    __block NSArray *first = nil, *now = nil;
    const BOOL came = [self within:kPatience comes:^BOOL {
        now = [self statusNow][@"sound"] ?: now;
        if (!first) first = now;
        return [now[0] boolValue] && [now[1] longLongValue] > [first[1] longLongValue];
    }];
    XCTAssertTrue(came, @"no sound %@: %@, then %@; the app %@", when, first, now, [self stateOfTheApp]);
}

// Whatever takes the sound away, it comes back; and the game waits if the player cannot have wanted that.
- (void)testTheSoundComesBack {
    NSDictionary<NSString*, NSNumber*>* const waits = @{@"call" : @YES, @"unplugged" : @YES, @"suspended" : @NO, @"reset" : @NO, @"stuck" : @NO};
    for (NSString* what in waits) {
        [self launch:@[ @"-RageAutoStart", @"YES", @"-RageTestSound", what ]];
        __block NSDictionary* s = nil;
        XCTAssertTrue([self within:kPatience comes:^BOOL { return [(s = [self statusNow] ?: s)[@"sound"][2] intValue] == 1; }], @"%@: %@", what, s[@"sound"]);
        XCTAssertGreaterThan([s[@"sound"][3] longLongValue], 0, @"no sound before %@", what);
        s = [self status];
        XCTAssertEqual([s[@"panel"] boolValue], waits[what].boolValue, @"%@", what);
        if (waits[what].boolValue) {
            XCTAssertFalse([s[@"sound"][0] boolValue], @"%@", what);
            [self pressAway:_app.buttons[@"Resume"]];
        }
        [self checkSounding:[@"after " stringByAppendingString:what]];
    }
    // Away and back.
    [self goHome];
    [NSThread sleepForTimeInterval:3];
    [_app activate];
    XCTAssertTrue([_app waitForState:XCUIApplicationStateRunningForeground timeout:kPatience]);
    [self checkSounding:@"after a while away"];
}

- (XCUIElement*)rowOf:(NSString*)beginning {
    XCUIElement* row = [_app.buttons matchingPredicate:[NSPredicate predicateWithFormat:@"label BEGINSWITH %@", beginning]].firstMatch;
    XCTAssertTrue([row waitForExistenceWithTimeout:kPatience], @"%@", beginning);
    for (int i = 0; i < 6 && !row.isHittable; ++i) [self dragFrom:CGVectorMake(0.45, 0.8) to:CGVectorMake(0.45, 0.4) hold:0.2];
    return row;
}

// The same for one that is further up in the list.
- (XCUIElement*)upTo:(NSString*)title {
    XCUIElement* const row = _app.buttons[title];
    XCTAssertTrue([row waitForExistenceWithTimeout:kPatience], @"%@", title);
    for (int i = 0; i < 30 && !row.isHittable; ++i) [self dragFrom:CGVectorMake(0.45, 0.35) to:CGVectorMake(0.45, 0.7) hold:0.1];
    return row;
}

// Until the app says so in its status.
- (void)waitFor:(NSString*)what toBe:(id)value {
    __block NSDictionary* s = nil;
    const BOOL came = [self within:kPatience comes:^BOOL {
        s = [self statusNow] ?: s;
        return [s[what] isEqual:value] && ![s[@"loading"] boolValue];
    }];
    XCTAssertTrue(came, @"%@ is %@, not %@; the app %@", what, s[what], value, [self stateOfTheApp]);
}

// "Try something" in a made-up game, see tests/stand_in_game.h: beside a game of one's own, closed in the middle of it, and
// to its end, which a race without a course comes to at once. Each of them leads back to the game of one's own.
- (void)testTryingInTheMadeUpGame {
    NSString* const game = NSProcessInfo.processInfo.environment[@"RAGE_PLAYABLE"];
    XCTSkipIf(!game, @"without the made up game");
    NSArray* const start = @[ @"-RageTestGame", game ];
    [self launch:start];
    [self pressAway:[self rowOf:@"New game"]];
    [self pressAway:[self rowOf:@"Slot 1"]];
    [[self rowOf:@"Play the opening"] tap];
    [self pressAway:[self rowOf:@"Gentle"]];
    [self waitFor:@"ownGame" toBe:@YES];
    [self waitFor:@"playing" toBe:@YES];
    NSString* const own = [self status][@"level"];

    [self openMenu];
    [self pressAway:[self rowOf:@"Try something"]];
    [self pressAway:[self rowOf:@"Mutant Bash TV"]];
    [self waitFor:@"tried" toBe:@"show"];
    [self waitFor:@"playing" toBe:@YES];
    XCTAssertNotEqualObjects([self status][@"level"], own);
    [self openMenu];
    [self rowOf:@"Back to my game"];
    [self screenshot:@"look-trying-menu"];

    // Away in the middle of it.
    [self goHome];
    [NSThread sleepForTimeInterval:1];
    [_app terminate];
    // As after an update: what is new was not read yet.
    [self launch:[start arrayByAddingObjectsFromArray:@[ @"-RageNewsRead", @"older" ]]];
    [self rowOf:@"New in this version"];
    XCUIElement* const on = [self rowOf:@"Continue"];
    [self screenshot:@"look-continue"];
    [self pressAway:on];
    // Away once more, while it loads or just after.
    [XCUIDevice.sharedDevice pressButton:XCUIDeviceButtonHome];
    [NSThread sleepForTimeInterval:2];
    [_app activate];
    [self waitFor:@"ownGame" toBe:@YES];
    if (_app.buttons[@"Resume"].exists) [self pressAway:_app.buttons[@"Resume"]];
    [self waitFor:@"playing" toBe:@YES];
    XCTAssertEqualObjects([self status][@"level"], own);
    [self screenshot:@"look-continued"];

    // To its end, twice, and back.
    [self openMenu];
    [self pressAway:[self rowOf:@"Try something"]];
    [self pressAway:[self rowOf:@"A race against the clock"]];
    XCUIElement* const again = _app.buttons[@"Play again"];
    XCUIElement* const back = _app.buttons[@"Back to my game"];
    XCTAssertTrue([again waitForExistenceWithTimeout:kPatience]);
    XCTAssertTrue(again.isHittable && back.isHittable && _app.buttons[@"Try something else"].isHittable);
    [self screenshot:@"look-try-over"];
    [again tap];  // it is over at once, so the panel may be back before anyone has seen it gone
    [NSThread sleepForTimeInterval:3];
    XCTAssertTrue([again waitForExistenceWithTimeout:kPatience]);
    [self pressAway:_app.buttons[@"Try something else"]];
    [self pressAway:[self rowOf:@"A race against the clock"]];
    XCTAssertTrue([back waitForExistenceWithTimeout:kPatience]);
    [self pressAway:back];
    [self waitFor:@"ownGame" toBe:@YES];
    [self waitFor:@"playing" toBe:@YES];
    XCTAssertEqualObjects([self status][@"level"], own);

    // Stuck: back to where the level was entered, with a question before.
    [self openMenu];
    XCUIElement* const stuck = [self rowOf:@"Stuck? Back to the start of this place"];
    [self screenshot:@"look-stuck-menu"];
    [self press:stuck for:_app.buttons[@"Cancel"]];
    [self screenshot:@"look-stuck-question"];
    [self pressAway:_app.buttons[@"Go back"]];
    [self waitFor:@"ownGame" toBe:@YES];
    [self waitFor:@"playing" toBe:@YES];
    XCTAssertEqualObjects([self status][@"level"], own);
    [NSThread sleepForTimeInterval:1];  // to stand on the ground
    [self openMenu];
    // On the disk before it says so.
    XCUIElement* const save = [self rowOf:@"Save now"];
    [save tap];
    NSPredicate* const saved = [NSPredicate predicateWithFormat:@"value == 'Saved'"];
    XCTAssertEqual([XCTWaiter waitForExpectations:@[ [[XCTNSPredicateExpectation alloc] initWithPredicate:saved object:save] ] timeout:kPatience], XCTWaiterResultCompleted);
    [self screenshot:@"look-saved"];
    [self pressAway:[self rowOf:@"Saved games"]];
    [self pressAway:[self rowOf:@"Slot 1"]];
    // A heading is no static text to the system, so whatever kind it is.
    XCUIElement* const came = [_app descendantsMatchingType:XCUIElementTypeAny][@"Places you entered"];
    XCTAssertTrue([came waitForExistenceWithTimeout:kPatience]);
    [self screenshot:@"look-stuck-saves"];
}

// Race after race in the made-up game, as whoever likes them drives: to the end, once more, over again from the menu, with the
// app put away in between, left in the middle, and home. The levels, the vehicles and the board all come and go with it.
- (void)testRaceAfterRace {
    NSString* const game = NSProcessInfo.processInfo.environment[@"RAGE_PLAYABLE"];
    XCTSkipIf(!game, @"without the made up game");
    // In a folder of its own: what it leaves in Slot 1 would have the next test asked whether it is sure.
    NSString* const mine = [NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString];
    XCTAssertTrue([NSFileManager.defaultManager createDirectoryAtPath:mine withIntermediateDirectories:YES attributes:nil error:nil]);
    [self launch:@[ @"-RageTestGame", game, @"-RageTestDocuments", mine ]];
    [self pressAway:[self rowOf:@"New game"]];
    [self pressAway:[self rowOf:@"Slot 1"]];
    [[self rowOf:@"Play the opening"] tap];
    [self pressAway:[self rowOf:@"Gentle"]];
    [self waitFor:@"ownGame" toBe:@YES];
    [self waitFor:@"playing" toBe:@YES];
    NSString* const own = [self status][@"level"];
    XCUIElement* const once = _app.buttons[@"Race again"];
    XCUIElement* const over = _app.buttons[@"Go back"];
    XCUIElement* const again = _app.buttons[@"Play again"];
    // Who only holds the stick forward wins, and who is too late for that has lost after 20 seconds: the board comes either way.
    void (^const drive)(void) = ^{
        [self dragFrom:CGVectorMake(0.2, 0.7) to:CGVectorMake(0.2, 0.4) hold:9];
        XCTAssertTrue([self within:kPatience comes:^BOOL { return once.exists && over.isHittable; }], @"no result; the app %@", [self stateOfTheApp]);
    };

    [self openMenu];
    [self pressAway:[self rowOf:@"Try something"]];
    [self pressAway:[self rowOf:@"A race"]];
    [self waitFor:@"tried" toBe:@"race"];
    [self waitFor:@"playing" toBe:@YES];
    XCTAssertNotEqualObjects([self status][@"level"], own);
    [self screenshot:@"look-race"];
    drive();
    [self screenshot:@"look-race-over"];
    [self pressAway:once];

    // Away before it has begun, and over again.
    [self goHome];
    [NSThread sleepForTimeInterval:1];
    [_app activate];
    [self pressAway:[self rowOf:@"Resume"]];
    [self openMenu];
    [self pressAway:[self rowOf:@"Start the race over"]];
    drive();
    [self press:over for:again];
    XCTAssertFalse(once.exists);  // the board went with the race
    [self screenshot:@"look-race-left"];

    // A third one, in the level that is still there or loaded anew, is left in the middle.
    [self pressAway:again];
    [self waitFor:@"tried" toBe:@"race"];
    [self waitFor:@"playing" toBe:@YES];
    [self dragFrom:CGVectorMake(0.2, 0.7) to:CGVectorMake(0.2, 0.4) hold:2];
    [self openMenu];
    [self press:[self rowOf:@"Leave the race"] for:_app.buttons[@"Leave"]];
    [self press:_app.buttons[@"Leave"] for:again];
    [self pressAway:_app.buttons[@"Back to my game"]];
    [self waitFor:@"ownGame" toBe:@YES];
    [self waitFor:@"playing" toBe:@YES];
    XCTAssertEqualObjects([self status][@"level"], own);
    [NSFileManager.defaultManager removeItemAtPath:mine error:nil];
}

// Where somebody stands in the made-up game, and that he does not go on walking: no thumb may stay held.
- (void)checkStanding:(NSString*)when {
    NSDictionary* const first = [self status];
    XCTAssertFalse([first[@"panel"] boolValue], @"%@: %@", when, first);
    XCTAssertFalse([first[@"thumb"] boolValue], @"%@", when);
    XCTAssertGreaterThan([first[@"feet"][2] doubleValue], -5, @"%@: he walked over the edge of the floor, which is the test's own fault", when);
    [NSThread sleepForTimeInterval:1];
    NSDictionary* const then = [self status];
    for (int i = 0; i < 2; ++i) XCTAssertEqualWithAccuracy([then[@"feet"][i] doubleValue], [first[@"feet"][i] doubleValue], 0.5, @"%@", when);
    XCTAssertTrue([self within:kPatience comes:^BOOL { return [[self statusNow][@"sounding"] boolValue]; }], @"no sound %@", when);
}

// The part of the middle of the screen that looks different now from what it was, 0 to 1. The floor of the made-up game is
// like a chess board without order, a page a field: one in the wrong place, black or lost shows.
- (double)changedSince:(const std::vector<double>&)before {
    const std::vector<double> now = [self middleOfTheScreen];
    size_t n = 0;
    for (size_t i = 0; i < now.size(); ++i) n += std::abs(now[i] - before[i]) > 0.05;
    return double(n) / double(now.size());
}

// A warning that there is little memory takes textures away, and later they come back. He stands still, so all looks the same.
- (void)checkPagesComeBack {
    const auto pages = [&] { return [[self status][@"pages"] doubleValue]; };
    const auto next = [&](NSString* what) {
        [[_app coordinateWithNormalizedOffset:CGVectorMake(0.2, 0.6)] pressForDuration:3];  // a thumb that does not push
        XCTAssertTrue([self within:kPatience comes:^BOOL { return [[self statusNow][@"happened"] isEqual:what]; }], @"%@: %@", what, [self statusNow]);
    };
    const auto told = [&](NSString* beginning) {
        NSString* const line = [self status][@"pagesTold"];
        [self note:[NSString stringWithFormat:@"pages: %@", line]];
        XCTAssertTrue([line hasPrefix:beginning], @"%@", line);
    };
    const NSTimeInterval rest = 4 * kPatience;  // some 400 pictures until all of one was looked at, and the simulator is slow
    __block std::vector<double> last = [self middleOfTheScreen];
    __block NSDate* since = [NSDate date];
    XCTAssertTrue([self within:rest comes:^BOOL {
        const BOOL still = [[self statusNow][@"pagesAtRest"] boolValue] && [self changedSince:last] == 0;
        if (!still) {  // no comma here: this stands in a macro, which would take it for its own
            last = [self middleOfTheScreen];
            since = [NSDate date];
        }
        return -since.timeIntervalSinceNow > 2;
    }], @"the picture never comes to rest");
    const std::vector<double> first = last;
    const std::vector<double>* const before = &first;
    double mean = 0, spread = 0;
    for (const double v : first) mean += v / double(first.size());
    for (const double v : first) spread += (v - mean) * (v - mean) / double(first.size());
    [self note:[NSString stringWithFormat:@"pages: the middle of the picture is %.3f bright, spread %.3f, %@ draws, %@ pages waiting", mean, std::sqrt(spread), [self status][@"drawCalls"], [self status][@"pagesWaiting"]]];
    XCTAssertGreaterThan(std::sqrt(spread), 0.03, @"there is nothing to be seen that could change");
    const auto same = [&](NSString* when) {
        __block double changed = 1;
        const BOOL came = [self within:rest comes:^BOOL { return [[self statusNow][@"pagesAtRest"] boolValue] && (changed = [self changedSince:*before]) < 0.01; }];
        [self note:[NSString stringWithFormat:@"pages: %@ %.2f%% of the picture is different", when, changed * 100]];
        XCTAssertTrue(came, @"%@ %.1f%% of the picture is different", when, changed * 100);
    };
    const double all = pages();
    [self screenshot:@"pages-before"];

    next(@"memory");
    const double fewer = pages();
    [self note:[NSString stringWithFormat:@"pages: %@. Not cut: %@", [self status][@"pagesSeen"], [self status][@"pagesKept"]]];
    XCTAssertLessThan(fewer, all * 0.7);
    XCTAssertGreaterThan(fewer, 0);
    told(@"Room for pages cut");
    same(@"with fewer pages");

    next(@"plenty");
    XCTAssertTrue([self within:kPatience comes:^BOOL { return [[self statusNow][@"pages"] doubleValue] == all; }], @"%.0f of %.0f bytes: %@", pages(), all, [self statusNow]);
    told(@"Room for pages back");
    [NSThread sleepForTimeInterval:10];  // what comes back is read by now, and a new warning is no longer the same one
    const int copied = [[self status][@"pagesCopied"] intValue];
    XCTAssertGreaterThan(copied, 0);
    [self note:[NSString stringWithFormat:@"pages: copied by the GPU %d times", copied]];
    same(@"with all of them back");
    [self screenshot:@"pages-back"];

    // With hardly any memory left the old ones go before there are new ones.
    next(@"scarce");
    XCTAssertLessThan(pages(), all * 0.7);
    told(@"Room for pages cut");
    XCTAssertTrue([[self status][@"pagesTold"] containsString:@"starting empty"]);
    same(@"begun again from nothing");
    XCTAssertEqualObjects([self status][@"gpuError"], @"");
}

// What can come between while somebody walks, in the made-up game: the app acts it out as the system would tell of it, see
// watchForThumb. It waits where the player cannot go on, the sound comes back, and nothing stays held.
- (void)testInterruptions {
    NSString* const game = NSProcessInfo.processInfo.environment[@"RAGE_PLAYABLE"];
    XCTSkipIf(!game, @"without the made up game");
    self.continueAfterFailure = YES;  // one of them says nothing about the next
    NSArray<NSString*>* const all = @[ @"plugged", @"call", @"alarm", @"unplugged" ];
    [self launch:@[ @"-RageTestGame", game, @"-RageTestHappens", [@"memory,plenty,scarce," stringByAppendingString:[all componentsJoinedByString:@","]] ]];
    [self pressAway:[self rowOf:@"New game"]];
    [self pressAway:[self rowOf:@"Slot 3"]];  // the first one is for the other test
    [[self rowOf:@"Play the opening"] tap];
    [self pressAway:[self rowOf:@"Gentle"]];
    [self waitFor:@"playing" toBe:@YES];
    XCTAssertTrue([[self status][@"awake"] boolValue]);
    [self checkPagesComeBack];
    for (NSString* what in all) {
        const NSUInteger n = [all indexOfObject:what];
        const BOOL waits = n >= 1;
        NSArray* const before = [self status][@"feet"];
        [self dragFrom:CGVectorMake(0.25, n % 2 ? 0.5 : 0.7) to:CGVectorMake(0.25, n % 2 ? 0.7 : 0.5) hold:5];
        __block NSDictionary* s = nil;
        XCTAssertTrue([self within:kPatience comes:^BOOL { return [(s = [self statusNow] ?: s)[@"happened"] hasPrefix:what]; }], @"%@: %@", what, s);
        s = [self status];
        XCTAssertGreaterThan(fabs([s[@"feet"][0] doubleValue] - [before[0] doubleValue]) + fabs([s[@"feet"][1] doubleValue] - [before[1] doubleValue]), 5, @"%@: nobody walked", what);
        XCTAssertEqual([(NSString*)s[@"menu"] length] > 0, waits, @"%@: %@", what, s);
        XCTAssertFalse([s[@"thumb"] boolValue], @"%@", what);
        if (waits) {
            XCTAssertFalse([s[@"sounding"] boolValue], @"%@", what);
            XCTAssertEqualObjects(s[@"pausedBy"], n == 3 ? @"Paused: headphones or speaker disconnected" : @"Paused: a call, an alarm or Siri", @"%@", what);
            if (n != 2) [self screenshot:n == 1 ? @"look-paused-call" : @"look-paused-headphones"];
            // A phone that is put down may go dark.
            XCTAssertFalse([s[@"awake"] boolValue], @"%@", what);
            [self note:[NSString stringWithFormat:@"interruptions: %@, the app keeps the screen on: %@, the system: %@, busy: %@", what, s[@"awake"], s[@"systemAwake"], [s[@"busy"] componentsJoinedByString:@" "]]];
            [self pressAway:_app.buttons[@"Resume"]];
        }
        [self checkStanding:[@"after " stringByAppendingString:what]];
    }

    // Turned to its other side, and back.
    const UIDeviceOrientation ways[] = {UIDeviceOrientationLandscapeRight, UIDeviceOrientationLandscapeLeft};
    for (const UIDeviceOrientation way : ways) {
        XCUIDevice.sharedDevice.orientation = way;
        [NSThread sleepForTimeInterval:3];
        [self checkStanding:@"after a turn"];
        NSArray* const before = [self status][@"feet"];
        const BOOL back = way == ways[1];  // so that he does not come to the edge of the floor
        [self dragFrom:CGVectorMake(0.25, back ? 0.5 : 0.7) to:CGVectorMake(0.25, back ? 0.7 : 0.5) hold:1.5];
        NSArray* const now = [self status][@"feet"];
        XCTAssertGreaterThan(fabs([now[0] doubleValue] - [before[0] doubleValue]) + fabs([now[1] doubleValue] - [before[1] doubleValue]), 5, @"the stick after a turn");
    }

    // Away for a while.
    NSArray* const before = [self status][@"feet"];
    [self goHome];
    [NSThread sleepForTimeInterval:40];  // longer than the half minute after which iOS puts to sleep whatever is still busy
    [_app activate];
    [self waitFor:@"panel" toBe:@YES];
    [self screenshot:@"look-interrupted"];
    NSArray* const now = [self status][@"feet"];
    for (int i = 0; i < 2; ++i) XCTAssertEqualWithAccuracy([now[i] doubleValue], [before[i] doubleValue], 0.5);
    [self pressAway:_app.buttons[@"Resume"]];
    [self checkStanding:@"after a while away"];

    // Control center, where the simulator has it: a first swipe only brings the handle, as in every game. It may not come.
    for (int i = 0; i < 2; ++i) [self dragFrom:CGVectorMake(0.96, 0.002) to:CGVectorMake(0.96, 0.7) hold:0.2];
    [NSThread sleepForTimeInterval:2];
    [self screenshot:@"look-control-center"];
    NSDictionary* const s = [self statusNow];  // after the picture, as it can take its time to come
    [self note:[NSString stringWithFormat:@"interruptions: after a swipe from the upper corner %@", !s ? @"the app says nothing" : [(NSString*)s[@"menu"] length] ? @"the game waits" : @"it goes on: no control center came"]];

    // A call that began while the level was loading: the game waits, once.
    [self launch:@[ @"-RageTestGame", game, @"-RageTestRings", @"YES", @"-RageTestHappens", @"controller" ]];
    [self pressAway:[self rowOf:@"Continue"]];
    XCUIElement* const resume = _app.buttons[@"Resume"];
    // The app was ended in the middle of the game just now. If that was long enough after its last save, it asks.
    XCUIElement* const last = _app.buttons[@"Last save"];
    [self within:kPatience comes:^BOOL { return resume.exists || last.exists; }];
    if (last.exists) [self pressAway:last];
    XCTAssertTrue([resume waitForExistenceWithTimeout:kPatience], @"a call while loading");
    [NSThread sleepForTimeInterval:1.5];  // it takes no press at once
    if (resume.exists) [self pressAway:resume];
    [self checkStanding:@"after a call while loading"];

    // The controller in use goes. The simulator has another one all the time, which is in nobody's hands.
    // The thumb walks back, as the controller pushes forward, and the floor ends there.
    [self dragFrom:CGVectorMake(0.25, 0.5) to:CGVectorMake(0.25, 0.7) hold:5];
    __block NSDictionary* t = nil;
    XCTAssertTrue([self within:kPatience comes:^BOOL { return [(t = [self statusNow] ?: t)[@"happened"] hasPrefix:@"controller"]; }], @"%@", t);
    [self note:[NSString stringWithFormat:@"interruptions: %@", t[@"happened"]]];
    t = [self status];
    XCTAssertGreaterThan([(NSString*)t[@"menu"] length], 0, @"controller: %@", t);
    XCTAssertEqualObjects(t[@"pausedBy"], @"Paused: controller disconnected");
    [self screenshot:@"look-paused-controller"];
    XCTAssertFalse([t[@"thumb"] boolValue] || [t[@"sounding"] boolValue], @"controller: %@", t);
    if (resume.exists) [self pressAway:resume];
    [self checkStanding:@"after the controller"];
}

// The seconds while a level loads, made longer: the app is ended in the first of all, everything asks for something at once in
// the next, it is put away in the third and comes back when that is over, and it is ended once more with a game to go on with.
- (void)testWhileALevelLoads {
    NSString* const game = NSProcessInfo.processInfo.environment[@"RAGE_PLAYABLE"];
    XCTSkipIf(!game, @"without the made up game");
    NSFileManager* const files = NSFileManager.defaultManager;
    NSString* const own = [NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString];
    XCTAssertTrue([files createDirectoryAtPath:own withIntermediateDirectories:YES attributes:nil error:nil]);
    NSString* const first = [own stringByAppendingPathComponent:@"Rage saved game.dat"];
    NSString* const second = [own stringByAppendingPathComponent:@"Rage saved game 2.dat"];
    const auto start = [&](NSArray* more) {
        [self launch:[@[ @"-RageTestGame", game, @"-RageTestDocuments", own, @"-RageSettings", @"opening 0" ] arrayByAddingObjectsFromArray:more]];
    };
    const auto begin = [&] {
        [self pressAway:[self rowOf:@"New game"]];
        [self pressAway:[self rowOf:@"Slot 1"]];
        [self pressAway:[self rowOf:@"Gentle"]];
    };
    XCUIElement* (^const bar)(void) = ^{ return self->_app.staticTexts[@"loading"]; };

    // Ended while the very first place loads: there is nothing yet to go on with, and nothing that looks like it.
    start(@[ @"-RageTestLoadTakes", @"60" ]);
    begin();
    XCTAssertTrue([bar() waitForExistenceWithTimeout:kPatience]);
    [_app terminate];
    XCTAssertFalse([files fileExistsAtPath:first]);

    start(@[ @"-RageTestLoadTakes", @"6", @"-RageTestInLoad", @"again,slot,new,try,stuck,menu,memory" ]);
    [self rowOf:@"New game"];
    XCTAssertFalse([_app.buttons matchingPredicate:[NSPredicate predicateWithFormat:@"label BEGINSWITH 'Continue'"]].firstMatch.exists);
    begin();
    [self waitFor:@"ownGame" toBe:@YES];
    [self waitFor:@"playing" toBe:@YES];
    NSDictionary* s = [self status];
    XCTAssertEqualObjects(s[@"meddled"], @"again,slot,new,try,stuck,menu,memory");
    [self note:[NSString stringWithFormat:@"loading: ended in the middle of it, the app says of that: %@", s[@"lastEnd"]]];
    XCTAssertEqualObjects(s[@"loadsBegun"], @1);
    XCTAssertEqualObjects(s[@"slot"], @0);
    XCTAssertEqualObjects(s[@"gpuError"], @"");
    XCTAssertFalse([files fileExistsAtPath:second]);
    NSString* const level = s[@"level"];

    // Put away while the next one loads, until long after that is over.
    [self openMenu];
    [self pressAway:[self rowOf:@"Try something"]];
    [self pressAway:[self rowOf:@"Mutant Bash TV"]];
    [self goHome];
    [NSThread sleepForTimeInterval:9];
    [_app activate];
    XCUIElement* const resume = _app.buttons[@"Resume"];
    XCTAssertTrue([resume waitForExistenceWithTimeout:kPatience], @"nobody is ready the moment the app comes back");
    s = [self status];
    [self note:[NSString stringWithFormat:@"loading: the app was put away, and the level came %@", [s[@"loadedAway"] boolValue] ? @"while it was away" : @"before that or after"]];
    XCTAssertFalse([s[@"sounding"] boolValue], @"%@", s);  // "playing" only says that there is a game, also behind the menu
    XCTAssertNotEqualObjects(s[@"menu"], @"");
    [self pressAway:resume];
    [self waitFor:@"tried" toBe:@"show"];
    [self checkStanding:@"after a load that ended while the app was away"];
    XCTAssertEqualObjects([self status][@"gpuError"], @"");

    // Ended on the way back to the game of one's own: that is as it was.
    [self openMenu];
    [self pressAway:[self rowOf:@"Back to my game"]];
    XCTAssertTrue([bar() waitForExistenceWithTimeout:kPatience]);
    [_app terminate];
    XCTAssertTrue([files fileExistsAtPath:first]);
    start(@[]);
    [self pressAway:[self rowOf:@"Continue"]];
    [self waitFor:@"ownGame" toBe:@YES];
    [self waitFor:@"playing" toBe:@YES];  // without a question before
    s = [self status];
    XCTAssertEqualObjects(s[@"level"], level);
    XCTAssertEqualObjects(s[@"slot"], @0);
    XCTAssertFalse([files fileExistsAtPath:second]);

    // The controller in use goes while it loads: the level comes, and waits.
    start(@[ @"-RageTestLoadTakes", @"8", @"-RageTestInLoad", @"controller" ]);
    [self pressAway:[self rowOf:@"Continue"]];
    XCUIElement* const waits = _app.buttons[@"Resume"];  // of the app that runs now
    XCUIElement* const last = _app.buttons[@"Last save"];  // it asks if that is long ago
    [self within:kPatience comes:^BOOL { return waits.exists || last.exists; }];
    if (last.exists) [self pressAway:last];
    XCTAssertTrue([waits waitForExistenceWithTimeout:kPatience], @"the controller went while loading");
    XCTAssertEqualObjects([self status][@"pausedBy"], @"Paused: controller disconnected");
    [NSThread sleepForTimeInterval:1.5];  // it takes no press at once
    if (waits.exists) [self pressAway:waits];
    [self checkStanding:@"after the controller went while loading"];
    [files removeItemAtPath:own error:nil];
}

// Getting up again: an arrow for each thumb, and then a light to tap at.
- (void)testDefibrillator {
    [self launch:@[ @"-RageHudPreview", @"YES", @"-RageAutoStart", @"YES", @"-RageHudScene", @"rise" ]];
    XCUIElement* message = _app.staticTexts[@"message"];
    XCTAssertTrue([message waitForExistenceWithTimeout:kPatience]);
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
    XCTAssertTrue([message.label hasPrefix:@"Tap"]);
    [self screenshot:@"defibrillator-light"];
}

// Whether the name fits below the symbol can only be seen: the label that a test reads is never cut off.
- (void)testNameOnTheHomeScreen {
    NSString* name = @(rage::app::kAppName);
    XCUIApplication* home = [[XCUIApplication alloc] initWithBundleIdentifier:@"com.apple.springboard"];
    [XCUIDevice.sharedDevice pressButton:XCUIDeviceButtonHome];
    XCUIElement* icon = home.icons[name].firstMatch;
    XCTAssertTrue([icon waitForExistenceWithTimeout:20]);
    for (int i = 0; i < 4 && !icon.hittable; ++i) [home swipeLeft];
    XCTAssertTrue(icon.hittable);
    [self screenshot:@"look-home-screen"];
}

// A made-up one: it plays, waits for who was away, and is skipped only on purpose.
- (void)testFilm {
    NSString* const film = NSProcessInfo.processInfo.environment[@"RAGE_FILM"];
    if (!film) return [self note:@"no film to play"];
    [self launch:@[ @"-RageTestFilm", film, @"-RageTestFilmReset", @"6" ]];
    XCTAssertTrue([self within:kPatience comes:^BOOL { return [[self statusNow][@"film"] doubleValue] > 1; }]);
    XCUIElement *skip = _app.buttons[@"Skip"], *goOn = _app.buttons[@"Continue"];
    XCTAssertFalse(skip.isHittable || goOn.isHittable);
    [self screenshot:@"look-film"];
    [XCUIDevice.sharedDevice pressButton:XCUIDeviceButtonHome];
    [NSThread sleepForTimeInterval:2];
    [_app activate];
    XCTAssertTrue([goOn waitForExistenceWithTimeout:kPatience]);
    // A slow machine stayed on the home screen though it had been asked for the app: ask once more, and say so.
    if (![self within:15 comes:^BOOL { return skip.isHittable; }]) {
        [self note:@"the app did not come to the front, asking for it again"];
        [_app activate];
    }
    XCTAssertTrue([self within:kPatience comes:^BOOL { return skip.isHittable; }]);
    XCTAssertTrue([self within:kPatience comes:^BOOL { NSDictionary* now = [self statusNow]; return [now[@"filmWaits"] boolValue] && [now[@"film"] doubleValue] > 0; }]);
    [self screenshot:@"look-film-waits"];
    const double stoodAt = [[self status][@"film"] doubleValue];
    [NSThread sleepForTimeInterval:2];
    XCTAssertEqualWithAccuracy([[self status][@"film"] doubleValue], stoodAt, 0.1);
    [self press:goOn until:^BOOL { return !goOn.isHittable; }];
    // The player of the system dies: the film waits where it was, with a new one.
    XCTAssertTrue([self within:kPatience comes:^BOOL { return [[self statusNow][@"filmWaits"] boolValue]; }], @"the player died");
    XCTAssertGreaterThan([[self status][@"film"] doubleValue], stoodAt - 0.1);
    [self press:goOn until:^BOOL { return !goOn.isHittable; }];
    XCTAssertTrue([self within:kPatience comes:^BOOL { NSDictionary* now = [self statusNow]; return now && ![now[@"filmWaits"] boolValue] && [now[@"film"] doubleValue] > stoodAt + 1; }]);
    XCUICoordinate* const middle = [_app.windows.firstMatch coordinateWithNormalizedOffset:CGVectorMake(0.3, 0.5)];
    [middle tap];
    if (![self within:20 comes:^BOOL { return skip.exists; }]) {
        [self note:[NSString stringWithFormat:@"LOST TAP on the film, touching it again; before that %@", [self statusNow][@"presses"]]];
        [middle tap];
    }
    XCTAssertTrue([self within:kPatience comes:^BOOL { return skip.exists; }], @"the film was touched, and nothing came of it; %@", [self statusNow][@"presses"]);
    // Who is impatient touches it twice more, and the button stays.
    [middle doubleTap];
    [NSThread sleepForTimeInterval:1];
    XCTAssertTrue(skip.isHittable, @"%@", [self statusNow][@"presses"]);
    [self screenshot:@"look-film-skip"];
    [skip tap];
    XCTAssertTrue([self within:kPatience comes:^BOOL { NSDictionary* now = [self statusNow]; return now && [now[@"film"] doubleValue] < 0 && ![now[@"panel"] boolValue]; }]);
    XCTAssertFalse(skip.isHittable || goOn.isHittable);
    XCTAssertTrue([_app.buttons[@"Pause"] waitForExistenceWithTimeout:kPatience]);
    [self screenshot:@"look-film-over"];

    // With VoiceOver nobody can bring the button by touching just anywhere: it is there from the start.
    [self launch:@[ @"-RageTestFilm", film, @"-RageTestVoiceOver", @"YES" ]];
    XCTAssertTrue([self within:kPatience comes:^BOOL { return [[self statusNow][@"film"] doubleValue] > 1; }]);
    XCUIElement* const always = _app.buttons[@"Skip"];
    XCTAssertTrue(always.isHittable);
    [always tap];
    XCTAssertTrue([self within:kPatience comes:^BOOL { NSDictionary* now = [self statusNow]; return now && [now[@"film"] doubleValue] < 0; }]);
}

// Something is wrong, and we are to hear of it: after a bad end the app offers a report once, and the menu always does.
- (void)testTellingUsWhatWentWrong {
    NSString* const game = NSProcessInfo.processInfo.environment[@"RAGE_PLAYABLE"];
    XCTSkipIf(!game, @"without the made up game");
    NSFileManager* const files = NSFileManager.defaultManager;
    NSString* const own = [NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString];
    XCTAssertTrue([files createDirectoryAtPath:own withIntermediateDirectories:YES attributes:nil error:nil]);
    NSArray* const start = @[ @"-RageTestGame", game, @"-RageTestDocuments", own ];
    NSString* const file = [own stringByAppendingPathComponent:@"report.txt"];  // what went to the clipboard
    const auto copied = [&]() -> NSString* {
        [files removeItemAtPath:file error:nil];
        __block NSString* text = nil;
        [self press:[self rowOf:@"Copy a report"] until:^BOOL { return (text = [NSString stringWithContentsOfFile:file encoding:NSUTF8StringEncoding error:nil]).length > 0; }];
        XCUIElement* const row = self->_app.buttons[@"Copy a report"];
        XCTAssertTrue([self within:kPatience comes:^BOOL { return [row.value isEqual:@"Copied"]; }]);
        for (NSString* part in @[ @"1. Where were you?", @"2. What happened?", @"3. What did you expect?", @"App and device: Version ", @"Heat: ", @"Difficulty: ", @"Last time: ", @"The last half minute:", @"The log, the newest at the end" ])
            XCTAssertTrue([text containsString:part], @"%@", part);
        // Nothing of where things are on this computer.
        for (NSString* part in @[ NSUserName(), own.lastPathComponent, @"/Users/", @"~/" ]) XCTAssertFalse([text containsString:part], @"%@", part);
        return text;
    };
    [self launch:start];
    [self rowOf:@"New game"];
    [_app terminate];  // for the app that is a sudden end
    // As if nothing had been told before.
    [self launch:[start arrayByAddingObjectsFromArray:@[ @"-RageEndTold", @"nothing" ]]];
    [self rowOf:@"New game"];
    XCUIElement* const sorry = [_app.staticTexts matchingPredicate:[NSPredicate predicateWithFormat:@"label BEGINSWITH 'Sorry, the app stopped by itself'"]].firstMatch;
    XCTAssertTrue([sorry waitForExistenceWithTimeout:kPatience]);
    [self screenshot:@"look-report-1-sorry"];
    NSString* text = copied();
    XCTAssertTrue([text containsString:@"Last time: It ended suddenly"]);
    [self screenshot:@"look-report-2-copied"];
    // The same end again is not told again.
    [_app terminate];
    [self launch:start];
    [self rowOf:@"New game"];
    XCTAssertFalse([_app.buttons matchingPredicate:[NSPredicate predicateWithFormat:@"label BEGINSWITH 'Copy a report'"]].firstMatch.exists);

    // In the middle of a game.
    [self pressAway:[self rowOf:@"New game"]];
    [self pressAway:[self rowOf:@"Slot 1"]];
    [[self rowOf:@"Play the opening"] tap];
    [self pressAway:[self rowOf:@"Gentle"]];
    [self waitFor:@"ownGame" toBe:@YES];
    [self waitFor:@"playing" toBe:@YES];
    [NSThread sleepForTimeInterval:2];
    [self openMenu];
    // With what comes next, a long one: it is to be read whole.
    [self rowOf:@"Resume"];
    [NSThread sleepForTimeInterval:1];
    [self screenshot:@"look-pause-next"];
    [self pressAway:[self rowOf:@"Help"]];
    [NSThread sleepForTimeInterval:1];
    [self screenshot:@"look-report-3-help"];
    text = copied();
    XCTAssertTrue([text containsString:@"story)"] && [text containsString:@" s ago: at 4"], @"%@", [text substringToIndex:MIN(text.length, 2500u)]);
    XCTAssertFalse([text containsString:@"Place: no level"]);
    XCTAssertTrue([text containsString:@"Objective: Walk to the far edge of the made-up ground, and come back before the sun goes down"]);
    [self screenshot:@"look-report-4-help-copied"];
    [files removeItemAtPath:own error:nil];
}

// The app ends in the middle of the game, long after its last save: the next time it asks how to go on, once.
- (void)testGoingOnAfterASuddenEnd {
    NSString* const game = NSProcessInfo.processInfo.environment[@"RAGE_PLAYABLE"];
    XCTSkipIf(!game, @"without the made up game");
    NSFileManager* const files = NSFileManager.defaultManager;
    NSString* const own = [NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString];
    XCTAssertTrue([files createDirectoryAtPath:own withIntermediateDirectories:YES attributes:nil error:nil]);
    NSArray* const start = @[ @"-RageTestGame", game, @"-RageTestDocuments", own ];
    NSString* const sudden = [own stringByAppendingPathComponent:@"Rage saved game (sudden end).dat"];
    NSString* const earlier = [own stringByAppendingPathComponent:@"Rage saved game (earlier 1).dat"];
    XCUIElement* (^const goOn)(void) = ^{ return [self->_app.buttons matchingPredicate:[NSPredicate predicateWithFormat:@"label BEGINSWITH 'Go on from '"]].firstMatch; };
    // It is written after half a minute of play, and gone with the save after a whole one.
    const auto asked = [&](NSString* when) {
        [self launch:start];
        [self press:[self rowOf:@"Continue"] until:^BOOL { return goOn().exists; }];
        XCTAssertTrue(self->_app.staticTexts[@"The app ended before it could save"].exists && self->_app.buttons[@"Last save"].isHittable && goOn().isHittable, @"%@", when);
    };
    const auto breakOff = [&](NSString* when) {
        [self waitFor:@"ownGame" toBe:@YES];
        [self waitFor:@"playing" toBe:@YES];
        XCTAssertTrue([self within:4 * kPatience comes:^BOOL { return [files fileExistsAtPath:sudden]; }], @"%@: %@", when, [files contentsOfDirectoryAtPath:own error:nil]);
        [self->_app terminate];
        XCTAssertTrue([files fileExistsAtPath:sudden], @"%@: the app saved in the moment that it was ended", when);
        asked(when);
    };
    [self launch:start];
    [self pressAway:[self rowOf:@"New game"]];
    [self pressAway:[self rowOf:@"Slot 1"]];
    [[self rowOf:@"Play the opening"] tap];
    [self pressAway:[self rowOf:@"Gentle"]];

    breakOff(@"first");
    [self screenshot:@"look-sudden-end"];
    XCTAssertFalse([files fileExistsAtPath:earlier]);
    [self pressAway:goOn()];
    [self waitFor:@"playing" toBe:@YES];
    XCTAssertTrue([files fileExistsAtPath:earlier]);  // the last save from before is kept

    breakOff(@"second");
    // Put away without an answer: it asks again.
    [self goHome];
    [_app terminate];
    asked(@"once more");
    [self pressAway:_app.buttons[@"Last save"]];
    [self waitFor:@"playing" toBe:@YES];

    // Put away, it saves, and there is nothing to ask.
    [self goHome];
    [NSThread sleepForTimeInterval:1];
    [_app terminate];
    XCTAssertFalse([files fileExistsAtPath:sudden]);
    [self launch:start];
    [self pressAway:[self rowOf:@"Continue"]];
    [self waitFor:@"ownGame" toBe:@YES];
    XCTAssertFalse(goOn().exists || _app.buttons[@"Last save"].exists);
    [files removeItemAtPath:own error:nil];
}

// Who puts an older version of the app back on is told that the save is from a newer one, and can go on all the same. After the
// next save it is one of this version, and there is nothing to ask.
- (void)testSaveOfANewerVersion {
    NSString* const game = NSProcessInfo.processInfo.environment[@"RAGE_PLAYABLE"];
    XCTSkipIf(!game, @"without the made up game");
    NSFileManager* const files = NSFileManager.defaultManager;
    NSString* const own = [NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString];
    XCTAssertTrue([files createDirectoryAtPath:own withIntermediateDirectories:YES attributes:nil error:nil]);
    NSArray* const start = @[ @"-RageTestGame", game, @"-RageTestDocuments", own ];
    const auto saveAndEnd = [&] {
        [self waitFor:@"ownGame" toBe:@YES];
        [self waitFor:@"playing" toBe:@YES];
        [self goHome];
        [NSThread sleepForTimeInterval:2];
        [self->_app terminate];
        XCTAssertTrue([files fileExistsAtPath:[own stringByAppendingPathComponent:@"Rage saved game.dat"]]);
    };
    // On the way there: the page that begins a game, as large as it gets and as usual.
    for (NSArray<NSString*>* text in @[ @[ @"UICTContentSizeCategoryAccessibilityXXXL", @"look-difficulty-large" ], @[ @"UICTContentSizeCategoryL", @"look-difficulty" ] ]) {
        [self launch:[start arrayByAddingObjectsFromArray:@[ @"-RageBuild", @"999999", @"-UIPreferredContentSizeCategoryName", text[0] ]]];
        [self pressAway:[self rowOf:@"New game"]];
        [self pressAway:[self rowOf:@"Slot 1"]];
        [self rowOf:@"Play the opening"];
        [NSThread sleepForTimeInterval:1];
        [self screenshot:text[1]];
    }
    [[self rowOf:@"Play the opening"] tap];
    [self pressAway:[self rowOf:@"Gentle"]];
    saveAndEnd();

    XCUIElement* yes = nil;
    for (NSArray<NSString*>* size in @[ @[ @"UICTContentSizeCategoryAccessibilityXXXL", @"look-newer-save-large" ], @[ @"UICTContentSizeCategoryL", @"look-newer-save" ] ]) {
        [self launch:[start arrayByAddingObjectsFromArray:@[ @"-UIPreferredContentSizeCategoryName", size[0] ]]];
        yes = _app.buttons[@"Play it"];
        [self press:[self rowOf:@"Continue"] for:yes];
        XCTAssertTrue([_app.staticTexts matchingPredicate:[NSPredicate predicateWithFormat:@"label CONTAINS 'saved by a newer version'"]].firstMatch.exists);
        [NSThread sleepForTimeInterval:1];
        [self screenshot:size[1]];
        XCTAssertTrue(yes.isHittable);
    }
    XCTAssertTrue(_app.buttons[@"Cancel"].isHittable);
    [self pressAway:yes];
    saveAndEnd();

    [self launch:start];
    [self pressAway:[self rowOf:@"Continue"]];
    [self waitFor:@"ownGame" toBe:@YES];
    XCTAssertFalse(yes.exists);
    [files removeItemAtPath:own error:nil];
}

// What somebody says, and the answer to an offer.
- (void)testConversation {
    [self launch:@[ @"-RageHudPreview", @"YES", @"-RageAutoStart", @"YES", @"-RageHudScene", @"talk" ]];
    XCUIElement* speech = _app.staticTexts[@"speech"];
    XCTAssertTrue([speech waitForExistenceWithTimeout:kPatience]);
    XCTAssertTrue([speech.label hasPrefix:@"Somebody: "]);
    [self screenshot:@"conversation"];

    [self launch:@[ @"-RageHudPreview", @"YES", @"-RageAutoStart", @"YES", @"-RageHudScene", @"offer" ]];
    XCTAssertTrue([_app.buttons[@"Accept"] waitForExistenceWithTimeout:kPatience]);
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

// The same where all goes well, from a fresh install to the first steps: pictures for a guide. On the small phone only.
- (void)testAStrangerSetsItUp {
    NSString* const playable = NSProcessInfo.processInfo.environment[@"RAGE_PLAYABLE"];
    XCTSkipIf(!playable, @"without the made up game");
    NSFileManager* const files = NSFileManager.defaultManager;
    NSString* const here = [NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString];
    NSString *const drive = [here stringByAppendingPathComponent:@"RAGE"], *const own = [here stringByAppendingPathComponent:@"own"];
    XCTAssertTrue([files createDirectoryAtPath:own withIntermediateDirectories:YES attributes:nil error:nil] && [files copyItemAtPath:playable toPath:drive error:nil]);
    // One file as long as a real one, so that there is something to see of the copy. It takes no room on the drive.
    NSFileHandle* const large = [NSFileHandle fileHandleForWritingAtPath:[drive stringByAppendingPathComponent:@"virtualtextures/wellspring.pages"]];
    XCTAssertTrue(large && [large truncateAtOffset:900000000 error:nil] && [large closeAndReturnError:nil]);
    // An app without any file, and what was chosen on a drive.
    NSArray* const start = @[ @"-RageTestDocuments", own, @"-RageTestFolder", drive, @"-RageTestSlow", @"0.03" ];
    // Each start has an app of its own, and before the first there is none to ask.
    XCUIElement *choose = nil, *how = nil;
    // The first page and the guide behind it, on every device, with the largest text and with the usual one.
    for (NSArray<NSString*>* text in @[ @[ @"UICTContentSizeCategoryAccessibilityXXXL", @"-large" ], @[ @"UICTContentSizeCategoryL", @"" ] ]) {
        [self launch:[start arrayByAddingObjectsFromArray:@[ @"-UIPreferredContentSizeCategoryName", text[0] ]]];
        choose = _app.buttons[@"Choose the game's folder"], how = _app.buttons[@"How do I get the files?"];
        XCTAssertTrue([choose waitForExistenceWithTimeout:kPatience] && [how waitForExistenceWithTimeout:kPatience] && how.isHittable);
        [self screenshot:[@"look-setup-1-add" stringByAppendingString:text[1]]];
        [self press:how for:[_app.staticTexts matchingPredicate:[NSPredicate predicateWithFormat:@"label == 'Getting started'"]].firstMatch];
        [NSThread sleepForTimeInterval:1];
        [self screenshot:[@"look-setup-1-guide" stringByAppendingString:text[1]]];
    }
    [self launch:start];
    choose = _app.buttons[@"Choose the game's folder"];
    XCTAssertTrue([choose waitForExistenceWithTimeout:kPatience]);
    const CGSize size = _app.windows.firstMatch.frame.size;
    if (MIN(size.width, size.height) > 380) return;
    XCUIElement* const all = _app.buttons[@"Copy everything"];
    [self press:choose for:all];
    [self screenshot:@"look-setup-2-offer"];
    [self press:all for:_app.staticTexts[@"Copying your game"]];
    XCTAssertTrue([[_app.staticTexts matchingPredicate:[NSPredicate predicateWithFormat:@"label CONTAINS 'It takes'"]].firstMatch waitForExistenceWithTimeout:kPatience]);
    [self screenshot:@"look-setup-3-copying"];
    XCUIElement* const fresh = [self rowOf:@"New game"];
    [NSThread sleepForTimeInterval:1];
    [self screenshot:@"look-setup-4-ready"];
    [self pressAway:fresh];
    XCUIElement* const slot = [self rowOf:@"Slot 1"];
    [NSThread sleepForTimeInterval:1];
    [self screenshot:@"look-setup-4-slots"];
    [self pressAway:slot];
    XCUIElement* const easy = [self rowOf:@"Gentle"];
    [NSThread sleepForTimeInterval:1];
    [self screenshot:@"look-setup-5-new-game"];
    [self pressAway:easy];
    [self waitFor:@"playing" toBe:@YES];
    // The first hint of all, in a place where there is nothing.
    if (![_app.staticTexts[@"hint"] waitForExistenceWithTimeout:20]) [self note:@"no hint in the first 20 seconds"];
    [self screenshot:@"look-setup-6-first-steps"];
    [files removeItemAtPath:here error:nil];
}

// The copy breaks off, in every way that can be made up here. Each time the panel says what to do, and that leads on. On the
// small device: there the texts need the most room.
- (void)testWhatBreaksTheCopyOff {
    NSString* const playable = NSProcessInfo.processInfo.environment[@"RAGE_PLAYABLE"];
    XCTSkipIf(!playable, @"without the made up game");
    NSFileManager* const files = NSFileManager.defaultManager;
    NSString* const here = [NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString];
    NSString *const drive = [here stringByAppendingPathComponent:@"RAGE"], *const own = [here stringByAppendingPathComponent:@"own"], *const packed = [here stringByAppendingPathComponent:@"packed"];
    XCTAssertTrue([files createDirectoryAtPath:own withIntermediateDirectories:YES attributes:nil error:nil] && [files createDirectoryAtPath:packed withIntermediateDirectories:YES attributes:nil error:nil] && [files copyItemAtPath:playable toPath:drive error:nil]);
    const auto text = [&](NSString* beginning) { return [self->_app.staticTexts matchingPredicate:[NSPredicate predicateWithFormat:@"label BEGINSWITH %@", beginning]].firstMatch; };
    const auto told = [&](NSString* title, NSString* beginning, NSString* picture) {
        XCTAssertTrue([self->_app.staticTexts[title] waitForExistenceWithTimeout:kPatience], @"%@", title);
        XCTAssertTrue([text(beginning) waitForExistenceWithTimeout:kPatience], @"%@", beginning);
        for (XCUIElement* b in self->_app.buttons.allElementsBoundByIndex) XCTAssertTrue(b.isHittable, @"%@", b.label);
        [self screenshot:[@"look-broken-" stringByAppendingString:picture]];
    };
    // What is here is what was on the drive. One file there belongs to nothing, and is not needed.
    const auto whole = [&] {
        NSString* const copied = [own stringByAppendingPathComponent:@"Rage"];
        NSUInteger same = 0;
        for (NSString* name in [files subpathsAtPath:copied]) {
            NSData *const there = [NSData dataWithContentsOfFile:[playable stringByAppendingPathComponent:name]], *const now = [NSData dataWithContentsOfFile:[copied stringByAppendingPathComponent:name]];
            if (!now) continue;  // a folder
            XCTAssertEqualObjects(now, there, @"%@", name);
            ++same;
        }
        XCTAssertGreaterThanOrEqual(same, 8u);
    };
    // Asked for each time: an element belongs to the app that was started last when it was made. What is left of a copy that
    // broke off may be only "the rest".
    const auto button = [&](NSString* name) { return self->_app.buttons[name]; };
    const auto all = [&] { return [self->_app.buttons matchingPredicate:[NSPredicate predicateWithFormat:@"label IN %@", @[ @"Copy everything", @"Copy the rest" ]]].firstMatch; };
    NSString *const choose = @"Choose the game's folder", *const again = @"Try again", *const unpack = @"Unpack it";

    // The drive is pulled out, and is not back yet, and is.
    [self launch:@[ @"-RageTestDocuments", own, @"-RageTestFolder", drive, @"-RageTestSlow", @"2" ]];
    XCTAssertTrue([button(choose) waitForExistenceWithTimeout:kPatience]);
    const CGSize size = _app.windows.firstMatch.frame.size;
    if (MIN(size.width, size.height) > 380) return;
    [self press:button(choose) for:all()];
    [self press:all() for:_app.staticTexts[@"Copying your game"]];
    [NSThread sleepForTimeInterval:3];
    XCTAssertTrue([files removeItemAtPath:drive error:nil]);
    told(@"The copy stopped", @"The app cannot reach the folder", @"1-pulled-out");
    [self press:button(again) for:_app.staticTexts[@"The folder is out of reach"]];
    told(@"The folder is out of reach", @"The app cannot reach the folder", @"2-still-out");
    XCTAssertTrue([files copyItemAtPath:playable toPath:drive error:nil]);
    [self press:button(again) for:all()];
    [self pressAway:all()];
    [self rowOf:@"Help"];
    whole();

    // The computer does not answer. It is stopped, and asked about.
    XCTAssertTrue([files removeItemAtPath:[own stringByAppendingPathComponent:@"Rage"] error:nil]);
    [self launch:@[ @"-RageTestDocuments", own, @"-RageTestFolder", drive, @"-RageTestSlow", @"45" ]];
    XCTAssertTrue([button(choose) waitForExistenceWithTimeout:kPatience]);
    [self press:button(choose) for:all()];
    [self press:all() for:_app.staticTexts[@"Copying your game"]];
    XCTAssertTrue([text(@"The drive or the computer has not answered") waitForExistenceWithTimeout:40]);
    [self screenshot:@"look-broken-3-no-answer"];
    [self press:_app.buttons[@"Stop"] for:text(@"It stops as soon as")];
    XCTAssertTrue([_app.staticTexts[@"Continue copying your game?"] waitForExistenceWithTimeout:90]);

    // A zip with a damaged file. The others are unpacked, and a good one brings the rest.
    NSString* const zip = [packed stringByAppendingPathComponent:@"RAGE.zip"];
    __block NSData* good = nil;
    [[NSFileCoordinator new] coordinateReadingItemAtURL:[NSURL fileURLWithPath:drive] options:NSFileCoordinatorReadingForUploading error:nil byAccessor:^(NSURL* made) { good = [NSData dataWithContentsOfURL:made]; }];
    XCTAssertTrue(good.length > 1000);
    NSMutableData* const bad = [good mutableCopy];
    // In the packed bytes of the archive, a little after its name, which stands there before the list at the end.
    const NSRange name = [good rangeOfData:[@"gameresources.resources" dataUsingEncoding:NSUTF8StringEncoding] options:0 range:NSMakeRange(0, good.length)];
    XCTAssertTrue(name.location != NSNotFound && NSMaxRange(name) + 200 < good.length);
    if (name.location == NSNotFound || NSMaxRange(name) + 200 >= good.length) return;
    memset(static_cast<char*>(bad.mutableBytes) + NSMaxRange(name) + 60, 0x55, 100);
    XCTAssertTrue(![bad isEqual:good] && [bad writeToFile:zip atomically:YES]);
    [files removeItemAtPath:[own stringByAppendingPathComponent:@"Rage"] error:nil];
    [self launch:@[ @"-RageTestDocuments", own, @"-RageTestFolder", packed ]];
    [self pressAway:_app.buttons[@"Do not ask again"]];
    [self press:button(choose) for:button(unpack)];
    [self press:button(unpack) for:_app.staticTexts[@"The copy stopped"]];
    told(@"The copy stopped", @"The zip file is damaged", @"4-damaged-zip");
    XCTAssertTrue([[NSData dataWithContentsOfFile:zip] isEqual:bad] && [good writeToFile:zip atomically:YES]);
    [self press:button(again) for:button(unpack)];
    [self pressAway:button(unpack)];
    [self rowOf:@"Help"];
    whole();
    [files removeItemAtPath:here error:nil];
}

// What somebody meets who has never seen this: every way the first start can go wrong, one after the other, each with
// words that say what to do. On one device after the other, and for looking at. Starting the app takes the longest, so
// it stays open where it can, and what lies in the chosen folder is exchanged meanwhile.
- (void)testWelcomeToAStranger {
    NSString* const game = NSProcessInfo.processInfo.environment[@"RAGE_STRANGER"];
    NSString* const playable = NSProcessInfo.processInfo.environment[@"RAGE_PLAYABLE"];
    XCTSkipIf(!game || !playable, @"without the made up games");
    NSFileManager* const files = NSFileManager.defaultManager;
    NSString* const here = [NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString];
    NSString* const chosen = [here stringByAppendingPathComponent:@"chosen"];    // what the player picks
    NSString* const present = [here stringByAppendingPathComponent:@"present"];  // what is on the device already
    [files createDirectoryAtPath:here withIntermediateDirectories:YES attributes:nil error:nil];
    // Puts a copy of `from` there, or an empty folder.
    const auto put = [&](NSString* from, NSString* to) {
        [files removeItemAtPath:to error:nil];
        if (from) XCTAssertTrue([files copyItemAtPath:from toPath:to error:nil]);
        else XCTAssertTrue([files createDirectoryAtPath:to withIntermediateDirectories:YES attributes:nil error:nil]);
    };
    const auto cut = [&](NSString* folder, NSString* file, NSUInteger left) {
        NSString* path = [folder stringByAppendingPathComponent:file];
        NSData* all = [NSData dataWithContentsOfFile:path];
        XCTAssertGreaterThan(all.length, left);
        XCTAssertTrue([[all subdataWithRange:NSMakeRange(0, left)] writeToFile:path atomically:YES]);
    };
    const auto text = [&](NSString* beginning) {
        return [self->_app.staticTexts matchingPredicate:[NSPredicate predicateWithFormat:@"label BEGINSWITH %@", beginning]].firstMatch;
    };
    // Presses a button, until a title or a text that begins like that is there.
    const auto press = [&](NSString* name, NSString* then) {
        XCUIElement* const b = self->_app.buttons[name];
        XCUIElement* const next = text(then);
        XCTAssertTrue([b waitForExistenceWithTimeout:kPatience], @"%@", name);
        XCTAssertTrue(b.isHittable, @"%@", name);
        XCTAssertFalse(next.exists, @"%@", then);  // otherwise nothing would be waited for
        [self press:b for:next];
    };
    // The title of the panel, and a picture of it.
    const auto told = [&](NSString* title, NSString* picture) {
        XCTAssertTrue([self->_app.staticTexts[title] waitForExistenceWithTimeout:kPatience], @"%@", title);
        for (XCUIElement* b in self->_app.buttons.allElementsBoundByIndex) XCTAssertTrue(b.isHittable, @"%@", b.label);
        [self screenshot:[@"look-first-" stringByAppendingString:picture]];
    };
    NSString* const choose = @"Choose the game's folder";
    NSString* const another = @"Choose another folder";

    // On a device that is full.
    put(nil, chosen);
    [self launch:@[ @"-RageTestFolder", chosen, @"-RageTestRoom", @"1000" ]];
    told(@"Add your game files", @"1-nothing");
    press(choose, @"The game is not in this folder");
    told(@"This folder cannot be used", @"2-wrong");
    [NSData.data writeToFile:[chosen stringByAppendingPathComponent:@"Setup.exe"] atomically:YES];
    press(another, @"“Setup.exe” is a program");
    told(@"This folder cannot be used", @"2-installer");
    // Still in iCloud: as iOS up to 16 shows it. Nothing else can be made up here.
    put(nil, chosen);
    XCTAssertTrue([files createDirectoryAtPath:[chosen stringByAppendingPathComponent:@"base"] withIntermediateDirectories:YES attributes:nil error:nil]);
    [NSData.data writeToFile:[chosen stringByAppendingPathComponent:@"base/.gameresources.resources.icloud"] atomically:YES];
    press(another, @"1 file of the game is not on this device");
    told(@"This folder cannot be used", @"2-cloud");
    put([game stringByAppendingPathComponent:@"virtualtextures"], chosen);
    press(another, @"This is one of the folders inside");
    told(@"This folder cannot be used", @"3-inside");
    put(game, chosen);
    cut(chosen, @"base/gameresources.resources", 100);
    press(another, @"The game is in this folder, but");
    told(@"This folder cannot be used", @"4-half");
    put(game, chosen);
    press(another, @"Not enough free space");
    told(@"Not enough free space", @"6-full");

    // On one with room.
    XCTAssertTrue([files removeItemAtPath:[chosen stringByAppendingPathComponent:@"virtualtextures/town.pages"] error:nil]);
    XCTAssertTrue([NSData.data writeToFile:[chosen stringByAppendingPathComponent:@"virtualtextures/pit.pages"] atomically:YES]);
    [self launch:@[ @"-RageTestFolder", chosen, @"-RageTestSlow", @"YES" ]];
    press(choose, @"This copy of the game is not complete");
    told(@"This copy of the game is not complete", @"5-without");
    XCTAssertTrue(_app.buttons[@"Check again"].exists);
    press(@"Not now", @"Add your game files");
    // Only one of the two folders.
    XCTAssertTrue([files removeItemAtPath:[chosen stringByAppendingPathComponent:@"virtualtextures"] error:nil]);
    press(choose, @"The folder “virtualtextures” is missing");
    told(@"This copy of the game is not complete", @"5-base-only");
    press(@"Not now", @"Add your game files");
    put(game, chosen);
    press(choose, @"Copy your game?");
    told(@"Copy your game?", @"7-offer");
    press(@"Copy everything", @"Copying your game");
    [NSThread sleepForTimeInterval:2];
    told(@"Copying your game", @"8-copying");
    // Away in the middle, as when the screen is locked, and back.
    [XCUIDevice.sharedDevice pressButton:XCUIDeviceButtonHome];
    [NSThread sleepForTimeInterval:1];
    [_app activate];
    XCTAssertTrue([_app.staticTexts[@"Copying your game"] waitForExistenceWithTimeout:kPatience]);
    // And ended by the system meanwhile.
    [_app terminate];
    [self launch:@[ @"-RageTestFolder", chosen, @"-RageTestBreak", @"YES" ]];
    told(@"Continue copying your game?", @"9-go-on");
    press(@"Continue", @"Copy your game?");
    press(@"Copy everything", @"The copy stopped");
    told(@"The copy stopped", @"10-broken-off");

    // What is on the device already is no game, or half of one, or one that can be played, but for two places, and that
    // is one folder too deep.
    put(nil, present);
    [self launch:@[ @"-RageTestGame", present ]];
    press(@"Do not ask again", @"The game is not here yet");
    told(@"The game is not here yet", @"11-empty");
    [NSData.data writeToFile:[present stringByAppendingPathComponent:@"My game.zip"] atomically:YES];
    press(@"Check again", @"“My game.zip” is a zip file, but");
    told(@"The zip file is not complete", @"11-half-zip");
    put(game, present);
    cut(present, @"base/gameresources.resources", 100);
    press(@"Check again", @"The game is not complete");
    told(@"The game is not complete", @"12-half-here");
    put(nil, present);
    NSString* const deep = [present stringByAppendingPathComponent:@"RAGE"];
    put(playable, deep);
    XCTAssertTrue([files removeItemAtPath:[deep stringByAppendingPathComponent:@"virtualtextures/wellspring.pages"] error:nil]);
    cut(deep, @"virtualtextures/bash_tv.pages", 1000);
    [self pressAway:_app.buttons[@"Check again"]];
    [self pressAway:[self rowOf:@"Copy more of the game"]];
    XCTAssertTrue([_app.staticTexts[@"Wellspring"] waitForExistenceWithTimeout:kPatience] && _app.staticTexts[@"Bash TV"].exists);
    [NSThread sleepForTimeInterval:1];
    [self screenshot:@"look-first-13-not-here"];

    // Somebody copies it by hand while the app is open: nothing has to be pressed.
    put(nil, present);
    [self launch:@[ @"-RageTestGame", present, @"-RageTestWatch", @"YES" ]];
    XCTAssertTrue([_app.staticTexts[@"The game is not here yet"] waitForExistenceWithTimeout:kPatience]);
    [NSThread sleepForTimeInterval:2];
    put(playable, deep);
    if ([_app.staticTexts[@"Files are arriving"] waitForExistenceWithTimeout:20]) [self screenshot:@"look-first-13-arriving"];
    else [self note:@"the files arrived too fast to be told about"];
    XCTAssertTrue([_app.buttons[@"Help"] waitForExistenceWithTimeout:kPatience]);

    // What the panel tells about is mended meanwhile, or there is room when the player comes back. Nothing has to be pressed
    // either.
    put(game, chosen);
    cut(chosen, @"base/gameresources.resources", 100);
    NSString* const room = [here stringByAppendingPathComponent:@"room"];
    XCTAssertTrue([@"1000" writeToFile:room atomically:YES encoding:NSUTF8StringEncoding error:nil]);
    put(nil, present);
    [self launch:@[ @"-RageTestFolder", chosen, @"-RageTestGame", present, @"-RageTestWatch", @"YES", @"-RageTestRoom", room ]];
    press(choose, @"The game is in this folder, but");
    put(game, chosen);
    XCTAssertTrue([_app.staticTexts[@"Not enough free space"] waitForExistenceWithTimeout:kPatience]);
    XCTAssertTrue([@"60000000000" writeToFile:room atomically:YES encoding:NSUTF8StringEncoding error:nil]);
    [self goHome];
    [_app activate];
    XCTAssertTrue([_app.staticTexts[@"Copy your game?"] waitForExistenceWithTimeout:kPatience]);

    // A zip, made by the system itself as in the Files app, on what stands for a drive.
    put(nil, chosen);
    NSString* const packed = [here stringByAppendingPathComponent:@"RAGE"];
    put(playable, packed);
    __block BOOL zipped = NO;
    NSError* error = nil;
    [[NSFileCoordinator new] coordinateReadingItemAtURL:[NSURL fileURLWithPath:packed] options:NSFileCoordinatorReadingForUploading error:&error byAccessor:^(NSURL* zip) {
        zipped = [files copyItemAtPath:zip.path toPath:[chosen stringByAppendingPathComponent:@"My holiday.zip"] error:nil];
    }];
    XCTAssertTrue(zipped, @"%@", error);
    // The same in the app's own folder. It is asked about, also at the next start if there was no answer, but only once.
    NSString* const own = [here stringByAppendingPathComponent:@"own"];
    NSString* const zip = [own stringByAppendingPathComponent:@"My holiday.zip"];
    put(chosen, own);
    [self launch:@[ @"-RageTestDocuments", own, @"-RageTestFolder", own ]];
    told(@"Delete the zip file?", @"16-delete-zip");
    [self launch:@[ @"-RageTestDocuments", own, @"-RageTestFolder", own ]];
    XCTAssertTrue([_app.staticTexts[@"Delete the zip file?"] waitForExistenceWithTimeout:kPatience]);
    [self pressAway:_app.buttons[@"Keep it"]];
    XCTAssertTrue([_app.buttons[@"Help"] waitForExistenceWithTimeout:kPatience] && [files fileExistsAtPath:zip]);
    [self launch:@[ @"-RageTestDocuments", own, @"-RageTestFolder", own ]];
    XCTAssertTrue([_app.buttons[@"Help"] waitForExistenceWithTimeout:kPatience]);
    // The game is gone: the zip brings it back. Then somebody damages a file, and the zip stays; then it may go.
    NSString* const file = [own stringByAppendingPathComponent:@"Rage/virtualtextures/wellspring.pages"];
    NSData* const good = [NSData dataWithContentsOfFile:file];
    XCTAssertTrue(good.length && [files removeItemAtPath:[own stringByAppendingPathComponent:@"Rage"] error:nil]);
    [self launch:@[ @"-RageTestDocuments", own, @"-RageTestFolder", own ]];
    XCUIElement* const remove = _app.buttons[@"Delete the zip"];
    XCTAssertTrue([remove waitForExistenceWithTimeout:kPatience]);
    NSMutableData* const bad = [good mutableCopy];
    [bad resetBytesInRange:NSMakeRange(good.length / 2, good.length - good.length / 2)];
    XCTAssertTrue(![bad isEqual:good] && [bad writeToFile:file atomically:YES]);
    [self press:remove for:_app.staticTexts[@"The zip file was not deleted"]];
    [self screenshot:@"look-first-17-zip-stays"];
    XCTAssertTrue([files fileExistsAtPath:zip]);
    XCTAssertTrue([files removeItemAtPath:[own stringByAppendingPathComponent:@"Rage"] error:nil]);
    [self launch:@[ @"-RageTestDocuments", own, @"-RageTestFolder", own ]];
    [self pressAway:remove];
    XCTAssertTrue([_app.buttons[@"Help"] waitForExistenceWithTimeout:kPatience]);
    XCTAssertTrue(![files fileExistsAtPath:zip] && [[NSData dataWithContentsOfFile:file] isEqual:good]);

    // One of several zips is not whole, and the game lacks something: that is told, and it goes on without it.
    XCTAssertTrue([files removeItemAtPath:file error:nil] && [NSData.data writeToFile:[own stringByAppendingPathComponent:@"Part 2.zip"] atomically:YES]);
    [self launch:@[ @"-RageTestDocuments", own, @"-RageTestFolder", own ]];
    XCTAssertTrue([text(@"“Part 2.zip” cannot be used: it is not complete") waitForExistenceWithTimeout:kPatience]);
    told(@"The game is not complete", @"18-zip-beside");
    [self pressAway:_app.buttons[@"Continue without it"]];
    XCTAssertTrue([_app.buttons[@"Help"] waitForExistenceWithTimeout:kPatience]);

    // And on what stands for a drive. The app is closed in the middle of it.
    put(nil, present);  // where it is unpacked to
    [self launch:@[ @"-RageTestFolder", chosen, @"-RageTestGame", present, @"-RageTestSlow", @"YES" ]];
    press(choose, @"Unpack your game?");
    press(@"Unpack it", @"Unpacking your game");
    [NSThread sleepForTimeInterval:2];
    [_app terminate];
    XCTAssertTrue([NSData.data writeToFile:[chosen stringByAppendingPathComponent:@"Part 2.zip"] atomically:YES]);
    [self launch:@[ @"-RageTestFolder", chosen, @"-RageTestGame", present ]];
    XCTAssertTrue([_app.staticTexts[@"Continue copying your game?"] waitForExistenceWithTimeout:kPatience]);
    press(@"Continue", @"Unpack your game?");
    XCTAssertTrue([text(@"“Part 2.zip” cannot be used: it is not complete") waitForExistenceWithTimeout:kPatience]);
    told(@"Unpack your game?", @"14-zip");
    [self pressAway:_app.buttons[@"Unpack it"]];
    [self pressAway:[self rowOf:@"Help"]];
    [self pressAway:[self rowOf:@"What works so far"]];
    XCTAssertTrue([_app.staticTexts[@"The story"] waitForExistenceWithTimeout:kPatience]);
    [NSThread sleepForTimeInterval:1];
    [self screenshot:@"look-first-15-what-works"];
    [files removeItemAtPath:here error:nil];
}

// The system's folder picker opens, and what is needed of a stand-in for the game is copied. The last test, by its name:
// afterwards the app has a game folder. The workflow looks at the files.
- (void)testTheFolderOfTheGame {
    [self launch:@[]];
    XCUIElement* choose = _app.buttons[@"Choose the game's folder"];
    XCTAssertTrue([choose waitForExistenceWithTimeout:kPatience]);
    XCUIElement* cancel = _app.buttons[@"Cancel"];
    [self press:choose for:cancel];
    [self screenshot:@"folder-picker"];
    [self press:cancel for:choose];

    NSString* game = NSProcessInfo.processInfo.environment[@"RAGE_STAND_IN"];
    XCTSkipIf(!game, @"without the made up game");
    // Not a game.
    [self launch:@[ @"-RageTestFolder", [game stringByAppendingPathComponent:@"virtualtextures"] ]];
    XCTAssertTrue([choose waitForExistenceWithTimeout:kPatience]);
    [self press:choose for:_app.buttons[@"Choose another folder"]];
    [self screenshot:@"folder-wrong"];

    // One that is inside the game.
    [self launch:@[ @"-RageTestFolder", [game stringByAppendingPathComponent:@"base"] ]];
    XCTAssertTrue([choose waitForExistenceWithTimeout:kPatience]);
    [self press:choose for:_app.buttons[@"Choose another folder"]];

    // The device is full.
    XCUIElement* const first = _app.buttons[@"Only the first part"];
    XCUIElement* const later = _app.buttons[@"Not now"];
    [self launch:@[ @"-RageTestFolder", game, @"-RageTestRoom", @"1000" ]];
    XCTAssertTrue([choose waitForExistenceWithTimeout:kPatience]);
    [self press:choose for:_app.staticTexts[@"Not enough free space"]];
    XCTAssertTrue(!first.exists && !_app.buttons[@"Copy everything"].exists && later.isHittable);
    [self screenshot:@"copy-no-room"];

    // The drive is pulled out half way, and the app is opened again without it being asked for.
    [self launch:@[ @"-RageTestFolder", game, @"-RageTestBreak", @"YES" ]];
    XCTAssertTrue([choose waitForExistenceWithTimeout:kPatience]);
    [self press:choose for:first];
    XCTAssertTrue(_app.buttons[@"Copy everything"].isHittable && first.isHittable && later.isHittable);
    [self screenshot:@"copy-offer"];
    [self press:first for:_app.buttons[@"Try again"]];
    [self screenshot:@"copy-broken-off"];
    [self launch:@[]];
    XCUIElement* const on = _app.buttons[@"Continue"];
    XCTAssertTrue([on waitForExistenceWithTimeout:kPatience]);
    [self screenshot:@"copy-go-on"];
    [self pressAway:on];
    XCTAssertTrue([first waitForExistenceWithTimeout:kPatience]);
    [self pressAway:first];
    [NSThread sleepForTimeInterval:3];
    [self screenshot:@"copied"];

    // The end of what was copied: the way on is the same folder again.
    [self launch:@[ @"-RageTestFolder", game, @"-RageTestNotHere", @"virtualtextures/pit.pages" ]];
    XCTAssertTrue([choose waitForExistenceWithTimeout:kPatience]);
    XCTAssertTrue([_app.staticTexts[@"This place is not here yet"] waitForExistenceWithTimeout:kPatience]);
    [NSThread sleepForTimeInterval:2];  // and it stays
    XCTAssertTrue(_app.staticTexts[@"This place is not here yet"].exists);
    [self screenshot:@"not-here-yet"];
    [self press:choose for:_app.buttons[@"Copy the rest"]];
    XCTAssertTrue(!first.exists);
    [self screenshot:@"copy-the-rest"];
    [later tap];

    // Who dies at the same place again and again is asked.
    [self launch:@[ @"-RageTestFolder", game, @"-RageTestStuck", @"YES" ]];
    XCTAssertTrue([_app.staticTexts[@"You keep dying here"] waitForExistenceWithTimeout:kPatience]);
    XCTAssertTrue(_app.buttons[@"Try again"].isHittable && _app.buttons[@"Go back"].isHittable && _app.buttons[@"Menu"].isHittable);
    [self screenshot:@"stuck-panel"];
}

@end
