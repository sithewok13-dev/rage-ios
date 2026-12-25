#import "AppSettings.h"

static NSString* const kKey = @"RageSettings";

rage::app::Settings loadAppSettings() {
    NSString* text = [NSUserDefaults.standardUserDefaults stringForKey:kKey];
    return rage::app::Settings::parse(text ? text.UTF8String : "");
}

void saveAppSettings(const rage::app::Settings& settings) {
    [NSUserDefaults.standardUserDefaults setObject:@(settings.text().c_str()) forKey:kKey];
}
