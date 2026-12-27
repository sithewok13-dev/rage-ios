// All weapons side by side with what they can be loaded with, over the picture while the game goes on. A tap takes a
// weapon into the hand, or loads it with something else; one beside them closes it.
#pragma once
#import <UIKit/UIKit.h>

#include <string>
#include <vector>

#include "engine/game/app/pad_keys.h"
#include "engine/game/play/game.h"

@interface ArmsView : UIView
// `ammo` is empty when the weapon itself was tapped.
// Without a weapon: something else, `ammo`, that is thrown or used.
@property(nonatomic, copy) void (^onChoose)(const std::string& weapon, const std::string& ammo);
- (void)open:(std::vector<rage::game::Game::Choice>)choices;
- (void)key:(rage::app::MenuKey)key;  // of a controller
@property(nonatomic) BOOL showsFocus;
- (void)close;
@end
