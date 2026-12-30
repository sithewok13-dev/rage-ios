// Shows the menu of engine/game/app/menu.h over the picture and moves it by touch. A controller moves it through key:.
#pragma once
#import <UIKit/UIKit.h>

#include "engine/game/app/area_map.h"
#include "engine/game/app/menu.h"

@interface MenuView : UIView
- (rage::app::Menu&)menu;
- (void)refresh;                                     // after the menu was changed from outside
- (void)key:(rage::app::MenuKey)key;
- (void)push:(CGPoint)stick dt:(float)dt;            // the right stick: through a long text or over the map
- (BOOL)pressed;                                     // a finger is on something: what is under it may not change now
- (void)settle;                                      // it takes the place of something else unasked: no touch and no key for a moment
@property(nonatomic) CGFloat textScale;              // how much larger than usual the rows write
@property(nonatomic) BOOL showsFocus;                // with a controller
@property(nonatomic, copy) void (^onCommand)(const rage::app::MenuCommand& command);
@property(nonatomic, copy) void (^onPage)(void);     // another page came up
@property(nonatomic, copy) void (^onTouch)(void);

// The picture may come later than the page. Its places are in pixels of `map`, which needs no pixels itself.
- (void)setMapImage:(UIImage*)image map:(const rage::app::AreaMap&)map marks:(const rage::app::MapMarks&)marks;
@property(nonatomic, copy) NSString* status;        // for automation: the value of the title
@end
