#import <UIKit/UIKit.h>

#import "Diagnostics.h"
#import "GameViewController.h"

#include "engine/render/run_log.h"

@interface SceneDelegate : UIResponder <UIWindowSceneDelegate>
@property(nonatomic, strong) UIWindow* window;
@end

@implementation SceneDelegate {
    GameViewController* _game;
}
- (void)scene:(UIScene*)scene willConnectToSession:(UISceneSession*)session options:(UISceneConnectionOptions*)options {
    if (![scene isKindOfClass:UIWindowScene.class]) return;
    _game = [GameViewController new];
    self.window = [[UIWindow alloc] initWithWindowScene:(UIWindowScene*)scene];
    self.window.rootViewController = _game;
    [self.window makeKeyAndVisible];
}
// Swiping the app away starts with it being inactive, so an end from then on is nothing unusual.
- (void)sceneDidBecomeActive:(UIScene*)scene {
    rage::runlog::background(false);
    [_game setActive:YES];
}
- (void)sceneWillResignActive:(UIScene*)scene {
    [_game setActive:NO];
    rage::runlog::background(true);
}
// Also from one side to the other, where nothing else changes that the app is told of.
- (void)windowScene:(UIWindowScene*)scene
    didUpdateCoordinateSpace:(id<UICoordinateSpace>)space
        interfaceOrientation:(UIInterfaceOrientation)before
             traitCollection:(UITraitCollection*)traits {
    if (scene.interfaceOrientation != before) [_game turned];
}
- (void)sceneWillEnterForeground:(UIScene*)scene { [_game setInBackground:NO]; }
- (void)sceneDidEnterBackground:(UIScene*)scene { [_game setInBackground:YES]; }
@end

@interface AppDelegate : UIResponder <UIApplicationDelegate>
@end

@implementation AppDelegate
- (UISceneConfiguration*)application:(UIApplication*)app
    configurationForConnectingSceneSession:(UISceneSession*)session
                                   options:(UISceneConnectionOptions*)options {
    UISceneConfiguration* c = [[UISceneConfiguration alloc] initWithName:@"Default" sessionRole:session.role];
    c.delegateClass = SceneDelegate.class;
    return c;
}
- (void)applicationWillTerminate:(UIApplication*)app { rage::runlog::closed(); }
@end

int main(int argc, char* argv[]) {
    @autoreleasepool {
        [Diagnostics start];
        return UIApplicationMain(argc, argv, nil, NSStringFromClass(AppDelegate.class));
    }
}
