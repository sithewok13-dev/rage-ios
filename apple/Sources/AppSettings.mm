#import "AppSettings.h"

#import <MediaAccessibility/MediaAccessibility.h>
#import <UIKit/UIKit.h>

static NSString* const kKey = @"RageSettings";
static NSString* const kDeedsKey = @"RageDeeds";
static NSString* const kAnswersKey = @"RageAnswers";

rage::app::Settings loadAppSettings() {
    NSString* text = [NSUserDefaults.standardUserDefaults stringForKey:kKey];
    return rage::app::Settings::parse(text ? text.UTF8String : "");
}

bool systemWantsCalm() {
    if (UIAccessibilityIsReduceMotionEnabled()) return true;
    if (@available(iOS 16.4, *)) return MADimFlashingLightsEnabled();
    return false;
}

void saveAppSettings(const rage::app::Settings& settings) {
    [NSUserDefaults.standardUserDefaults setObject:@(settings.text().c_str()) forKey:kKey];
}

rage::game::Deeds& appDeeds() {
    static rage::game::Deeds deeds = [] {
        NSString* text = [NSUserDefaults.standardUserDefaults stringForKey:kDeedsKey];
        return rage::game::Deeds::parse(text ? text.UTF8String : "");
    }();
    return deeds;
}

void saveAppDeeds() {
    if (appDeeds().takeChanged()) [NSUserDefaults.standardUserDefaults setObject:@(appDeeds().text().c_str()) forKey:kDeedsKey];
}

rage::app::Answers& appAnswers() {
    static rage::app::Answers answers = [] {
        NSString* text = [NSUserDefaults.standardUserDefaults stringForKey:kAnswersKey];
        return rage::app::Answers::parse(text ? text.UTF8String : "");
    }();
    return answers;
}

void saveAppAnswers(const rage::app::Answers& answers) {
    appAnswers() = answers;
    [NSUserDefaults.standardUserDefaults setObject:@(answers.text().c_str()) forKey:kAnswersKey];
}
