#pragma once
#import <UIKit/UIKit.h>

// A searchable list. Calls `picked` with the index into `titles`; -1 for the test level.
@interface LevelPicker : UITableViewController <UISearchResultsUpdating>
// `first` come before the levels, as -2, -3 and so on.
- (instancetype)initWithTitles:(NSArray<NSString*>*)titles first:(NSArray<NSString*>*)first picked:(void (^)(NSInteger index))picked;
@end
