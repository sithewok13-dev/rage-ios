// The settings of the player, kept in the user defaults as one text; see engine/game/app/settings.h. The launch argument
// -RageSettings "left_handed 100" stands in for what is kept.
#pragma once
#import <Foundation/Foundation.h>

#include "engine/game/app/questions.h"
#include "engine/game/app/settings.h"
#include "engine/game/play/deeds.h"

rage::app::Settings loadAppSettings();
// Whether the system asks for less flashing: Reduce Motion, or Dim Flashing Lights where there is that.
bool systemWantsCalm();
void saveAppSettings(const rage::app::Settings& settings);

// What was done over all games, for the achievements; only from the main thread. Writing does nothing if nothing is new.
rage::game::Deeds& appDeeds();
void saveAppDeeds();

// What the player answered to our questions. It stays here until he sends it by hand; see questions.h.
rage::app::Answers& appAnswers();
void saveAppAnswers(const rage::app::Answers& answers);
