// An update as testers do it: a version of today goes over one of before, and once the other way round. The workflow builds
// both, each with this file, and runs one method after the other: with the old app before(), with the new one after(), the
// old one back(), the new one again(). So it uses only what both have, and nothing of ours is included.
#import <XCTest/XCTest.h>

@interface UpdateUITests : XCTestCase
@end

@implementation UpdateUITests {
    XCUIApplication* _app;
    NSString* _here;  // a folder that outlives the app: the made-up game, and what is copied of it
}

static const NSTimeInterval kPatience = 90;

- (void)setUp {
    self.continueAfterFailure = NO;
    _here = NSProcessInfo.processInfo.environment[@"RAGE_UPDATE"];
    XCUIDevice.sharedDevice.orientation = UIDeviceOrientationLandscapeLeft;
}

// What was on the screen then.
- (void)recordIssue:(XCTIssue*)issue {
    if (_here && _app) [self picture:@"failed"];
    [super recordIssue:issue];
}

- (NSString*)in:(NSString*)name { return [_here stringByAppendingPathComponent:name]; }

- (void)launch:(NSArray<NSString*>*)arguments {
    _app = [XCUIApplication new];
    _app.launchArguments = [@[ @"-RageStatus", @"YES" ] arrayByAddingObjectsFromArray:arguments];
    [_app launch];
}
// The saves and settings are where they always are, only the game is somewhere else.
- (void)launchTheGame { [self launch:@[ @"-RageTestGame", [self in:@"playable"] ]]; }
- (void)launchTheCopy:(NSString*)slow {
    [self launch:@[ @"-RageTestDocuments", [self in:@"own"], @"-RageTestFolder", [self in:@"drive"], @"-RageTestSlow", slow ]];
}

- (void)picture:(NSString*)name {
    [NSThread sleepForTimeInterval:1];
    if (NSString* dir = NSProcessInfo.processInfo.environment[@"RAGE_SCREENSHOTS"])
        [XCUIScreen.mainScreen.screenshot.PNGRepresentation writeToFile:[dir stringByAppendingPathComponent:[NSString stringWithFormat:@"update-%@.png", name]] atomically:YES];
}

- (NSDictionary*)status {
    XCUIElement* const e = [_app.staticTexts matchingPredicate:[NSPredicate predicateWithFormat:@"identifier IN %@", @[ @"menu", @"hud" ]]].firstMatch;
    const id value = e.exists ? e.value : nil;
    NSData* const json = [value isKindOfClass:NSString.class] ? [(NSString*)value dataUsingEncoding:NSUTF8StringEncoding] : nil;
    const id s = json.length ? [NSJSONSerialization JSONObjectWithData:json options:0 error:nil] : nil;
    return [s isKindOfClass:NSDictionary.class] ? s : nil;
}

- (BOOL)comes:(BOOL (^)(void))what {
    NSDate* const begun = [NSDate date];
    while (!what()) {
        if (-begun.timeIntervalSinceNow > kPatience) return NO;
        [NSThread sleepForTimeInterval:0.3];
    }
    return YES;
}

- (XCUIElement*)button:(NSString*)beginning {
    XCUIElement* const b = [_app.buttons matchingPredicate:[NSPredicate predicateWithFormat:@"label BEGINSWITH %@", beginning]].firstMatch;
    XCTAssertTrue([b waitForExistenceWithTimeout:kPatience], @"%@", beginning);
    for (int i = 0; i < 4 && !b.isHittable; ++i)
        [[_app coordinateWithNormalizedOffset:CGVectorMake(0.45, 0.8)] pressForDuration:0.05 thenDragToCoordinate:[_app coordinateWithNormalizedOffset:CGVectorMake(0.45, 0.4)]];
    [NSThread sleepForTimeInterval:0.5];
    return b;
}

// Once more if nothing came of it: a slow machine loses a touch now and then.
- (void)press:(NSString*)beginning until:(BOOL (^)(void))came {
    for (int i = 0; i < 2 && !came(); ++i) {
        [[self button:beginning] tap];
        for (int k = 0; k < 40 && !came(); ++k) [NSThread sleepForTimeInterval:0.5];
    }
    XCTAssertTrue([self comes:came], @"\"%@\" was pressed, and nothing came of it", beginning);
}

- (void)untilPlaying {
    XCTAssertTrue([self comes:^BOOL {
        NSDictionary* const s = [self status];
        if ([s[@"playing"] boolValue] && [s[@"ownGame"] boolValue]) return YES;
        if (self->_app.buttons[@"Resume"].exists) [self->_app.buttons[@"Resume"] tap];
        return NO;
    }]);
}

- (BOOL)leftHanded { return [[self status][@"settings"] containsString:@"left_handed 100"]; }

- (NSString*)differenceOf:(NSString*)from and:(NSString*)to {
    NSData *const a = [NSData dataWithContentsOfFile:from options:NSDataReadingMappedAlways error:nil], *const b = [NSData dataWithContentsOfFile:to options:NSDataReadingMappedAlways error:nil];
    if (!b) return @"missing";
    const char *const x = (const char*)a.bytes, *const y = (const char*)b.bytes;
    const NSUInteger n = MIN(a.length, b.length);
    NSUInteger at = 0;
    while (at < n && x[at] == y[at]) ++at;
    return [NSString stringWithFormat:@"%lu bytes, and %lu of the copy, the same up to %lu", (unsigned long)a.length, (unsigned long)b.length, (unsigned long)at];
}

- (void)playOn:(NSString*)name {
    [self launchTheGame];
    [self button:@"Continue"];
    XCTAssertTrue([self comes:^BOOL { return [self status] != nil; }]);
    XCTAssertTrue([self leftHanded], @"%@", [self status][@"settings"]);
    [self picture:name];
    [self press:@"Continue" until:^BOOL { return !self->_app.buttons[@"New game"].exists; }];
    [self untilPlaying];
    XCTAssertEqualObjects([self status][@"level"], [NSString stringWithContentsOfFile:[self in:@"level.txt"] encoding:NSUTF8StringEncoding error:nil]);
    // It saves when the app is left.
    [XCUIDevice.sharedDevice pressButton:XCUIDeviceButtonHome];
    [NSThread sleepForTimeInterval:3];
    [_app terminate];
}

- (void)testBefore {
    if (!_here) return;
    NSFileManager* const files = NSFileManager.defaultManager;
    XCTAssertTrue([files createDirectoryAtPath:[self in:@"own"] withIntermediateDirectories:YES attributes:nil error:nil] && [files copyItemAtPath:[self in:@"playable"] toPath:[self in:@"drive"] error:nil]);
    // As long as a real one, so that the copy is broken off in the middle of it. Each piece is different, or one in the wrong
    // place would not be noticed.
    NSFileHandle* const large = [NSFileHandle fileHandleForWritingAtPath:[self in:@"drive/virtualtextures/wellspring.pages"]];
    XCTAssertTrue(large && [large seekToEndReturningOffset:nil error:nil]);
    NSMutableData* const piece = [NSMutableData dataWithLength:1000000];
    arc4random_buf(piece.mutableBytes, piece.length);
    for (uint32_t i = 0; i < 900; ++i) {
        [piece replaceBytesInRange:NSMakeRange(i, sizeof(i)) withBytes:&i];
        XCTAssertTrue([large writeData:piece error:nil]);
    }
    XCTAssertTrue([large closeAndReturnError:nil]);

    // A game of one's own, a setting, and away.
    [self launchTheGame];
    [self press:@"New game" until:^BOOL { return self->_app.buttons[@"Slot 1"].exists || [self->_app.buttons matchingPredicate:[NSPredicate predicateWithFormat:@"label BEGINSWITH 'Slot 1'"]].firstMatch.exists; }];
    [self press:@"Slot 1" until:^BOOL { return [self->_app.buttons matchingPredicate:[NSPredicate predicateWithFormat:@"label BEGINSWITH 'Gentle'"]].firstMatch.exists; }];
    [[self button:@"Play the opening"] tap];
    [self press:@"Gentle" until:^BOOL { return ![self->_app.buttons matchingPredicate:[NSPredicate predicateWithFormat:@"label BEGINSWITH 'Gentle'"]].firstMatch.exists; }];
    [self untilPlaying];
    XCTAssertTrue([[self status][@"level"] writeToFile:[self in:@"level.txt"] atomically:YES encoding:NSUTF8StringEncoding error:nil]);
    [self press:@"Pause" until:^BOOL { return self->_app.buttons[@"Settings"].exists; }];
    [self press:@"Settings" until:^BOOL { return self->_app.buttons[@"Controls"].exists; }];
    [self press:@"Controls" until:^BOOL { return self->_app.sliders[@"Look speed"].exists; }];
    [self press:@"Left-handed" until:^BOOL { return [self leftHanded]; }];
    [XCUIDevice.sharedDevice pressButton:XCUIDeviceButtonHome];
    [NSThread sleepForTimeInterval:3];
    [_app terminate];

    // A copy that is broken off after a few of its 900 MB. The old version only knows YES: three seconds for each MB.
    [self launchTheCopy:@"YES"];
    [self press:@"Choose the game's folder" until:^BOOL { return self->_app.buttons[@"Copy everything"].exists; }];
    [self press:@"Copy everything" until:^BOOL { return self->_app.staticTexts[@"Copying your game"].exists; }];
    // What is on the disk counts, not what the app says.
    unsigned long long (^const half)(void) = ^{
        unsigned long long n = 0;
        for (NSString* name in [files subpathsAtPath:[self in:@"own"]])
            if ([name hasSuffix:@".part"]) n += [files attributesOfItemAtPath:[[self in:@"own"] stringByAppendingPathComponent:name] error:nil].fileSize;
        return n;
    };
    XCTAssertTrue([self comes:^BOOL { return half() >= 8000000; }], @"%llu: %@", half(), [files subpathsAtPath:[self in:@"own"]]);
    [self picture:@"0-half-a-copy"];
    [_app terminate];
    XCTAssertTrue(half() >= 8000000 && half() < 100000000, @"%llu", half());
}

- (void)testAfter {
    if (!_here) return;
    NSFileManager* const files = NSFileManager.defaultManager;
    XCUIElement* (^const news)(void) = ^{ return [self->_app.buttons matchingPredicate:[NSPredicate predicateWithFormat:@"label BEGINSWITH 'New in this version'"]].firstMatch; };
    // The half copy comes first, wherever the game is. Not now: what is new is told once.
    void (^const later)(void) = ^{
        [self launchTheGame];
        XCTAssertTrue([self->_app.staticTexts[@"Continue copying your game?"] waitForExistenceWithTimeout:kPatience]);
        [self press:@"Not now" until:^BOOL { return !self->_app.buttons[@"Not now"].exists; }];
    };
    later();
    [self button:@"New in this version"];
    [self picture:@"1-news"];
    [self press:@"New in this version" until:^BOOL { return self->_app.buttons[@"Back"].exists; }];
    [self picture:@"2-what-is-new"];
    [_app terminate];
    later();
    [self button:@"New game"];
    XCTAssertFalse(news().exists);
    [_app terminate];

    // The copy goes on where it broke off.
    [self launchTheCopy:@"0"];
    XCTAssertTrue([_app.staticTexts[@"Continue copying your game?"] waitForExistenceWithTimeout:kPatience]);
    [self picture:@"4-half-a-copy"];
    XCUIElement* (^const all)(void) = ^{ return [self->_app.buttons matchingPredicate:[NSPredicate predicateWithFormat:@"label IN %@", @[ @"Copy everything", @"Copy the rest" ]]].firstMatch; };
    [self press:@"Continue" until:^BOOL { return all().exists; }];
    [self picture:@"5-the-rest"];
    [self press:all().label until:^BOOL { return !all().exists; }];
    [self button:@"New game"];
    NSMutableArray<NSString*>* const wrong = [NSMutableArray array];
    for (NSString* name in [files subpathsAtPath:[self in:@"drive"]]) {
        NSString *const from = [[self in:@"drive"] stringByAppendingPathComponent:name], *const to = [[self in:@"own/Rage"] stringByAppendingPathComponent:name];
        // Of a folder it would say no without saying why.
        if ([[files attributesOfItemAtPath:from error:nil].fileType isEqualToString:NSFileTypeRegular] && ![files contentsEqualAtPath:from andPath:to]) [wrong addObject:[NSString stringWithFormat:@"%@: %@", name, [self differenceOf:from and:to]]];
    }
    XCTAssertEqual(wrong.count, 0u, @"%@", [wrong componentsJoinedByString:@"; "]);
    for (NSString* name in [files subpathsAtPath:[self in:@"own"]]) XCTAssertFalse([name hasSuffix:@".part"], @"%@", name);
    [_app terminate];

    [self playOn:@"3-goes-on"];
}

- (void)testBack {
    if (_here) [self playOn:@"6-back-in-the-old-one"];
}

- (void)testAgain {
    if (_here) [self playOn:@"7-and-up-again"];
}

@end
