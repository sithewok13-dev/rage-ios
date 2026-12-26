// The settings of the player, kept in the user defaults as one text; see engine/game/app/settings.h. The launch argument
// -RageSettings "left_handed 100" stands in for what is kept.
#pragma once
#import <Foundation/Foundation.h>

#include "engine/game/app/settings.h"

rage::app::Settings loadAppSettings();
void saveAppSettings(const rage::app::Settings& settings);
