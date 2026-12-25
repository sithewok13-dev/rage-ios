// What the player carries and the jobs under way, as a list. Tapping a weapon, something to throw or a bandage
// takes it into the hand or uses it.
#pragma once
#import <UIKit/UIKit.h>

#include "engine/game/play/game.h"

@interface ThingsView : UITableViewController
// `use` gets the name of the item, once the list is gone.
- (instancetype)initWithGame:(rage::game::Game&)game use:(void (^)(const std::string& item))use;
@end
