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
    _app = [XCUIApplication new];
    _app.launchArguments = @[ @"-RageStatus", @"YES" ];
    [_app launch];
}

- (NSDictionary*)status {
    [NSThread sleepForTimeInterval:1.2];  // the app refreshes it twice a second
    XCUIElement* hud = _app.staticTexts[@"hud"];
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

- (void)dragFrom:(CGVector)a to:(CGVector)b hold:(NSTimeInterval)hold {
    [[_app coordinateWithNormalizedOffset:a] pressForDuration:0.05
                                         thenDragToCoordinate:[_app coordinateWithNormalizedOffset:b]
                                                 withVelocity:XCUIGestureVelocityDefault
                                          thenHoldForDuration:hold];
}

- (void)testPlayingWithTouches {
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
    [_app.buttons[@"Levels"] tap];
    XCTAssertTrue([_app.buttons[@"Check again"] waitForExistenceWithTimeout:10]);
    XCTAssertTrue(_app.staticTexts[@"Add your game files"].exists);
    [_app.buttons[@"Explore the test level"] tap];
    XCTAssertTrue([_app.buttons[@"Levels"] waitForExistenceWithTimeout:10]);
}

@end
