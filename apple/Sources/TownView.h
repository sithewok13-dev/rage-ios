// Shows a shop, the workbench or a game for money: every widget of its page is a native control at its place. See
// engine/game/town/screen.h.
#pragma once
#import <GameController/GameController.h>
#import <UIKit/UIKit.h>

#include "engine/game/app/pad_names.h"
#include "engine/game/town/screen.h"

@interface TownView : UIView
// Where the pictures of things come from: the folder with the game's files.
- (void)setGameFolder:(NSString*)folder;
// They are read again when they are next shown. All of them together take 20 MB.
- (void)forgetPictures;
// Every frame, with null while there is no screen; the view comes and goes by itself. `pad` may be null.
- (void)show:(rage::game::Screen*)screen pad:(GCExtendedGamepad*)pad dt:(float)dt;
// What is held now was for something else: it counts once it has been let go.
- (void)holdKeys;
@property(nonatomic, readonly) BOOL showing;
@property(nonatomic) BOOL usingPad;  // marks what the controller is on
@property(nonatomic) rage::app::PadKind padKind;
@property(nonatomic, copy) void (^onTouch)(void);
@end
