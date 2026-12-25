// A centred card with a title, text and buttons, used for instructions, progress and errors.
#pragma once
#import <UIKit/UIKit.h>

@interface PanelView : UIView
- (void)setTitle:(NSString*)title body:(NSString*)body;
- (void)appendBody:(NSString*)text;
- (void)removeButtons;
- (void)addButton:(NSString*)title primary:(BOOL)primary action:(void (^)(void))action;
@end
