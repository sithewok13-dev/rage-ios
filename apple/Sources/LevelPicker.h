#pragma once
#import <UIKit/UIKit.h>

// A searchable list. Calls `picked` with the index into `titles`; -1 for the test level.
@interface LevelPicker : UITableViewController <UISearchResultsUpdating>
- (instancetype)initWithTitles:(NSArray<NSString*>*)titles picked:(void (^)(NSInteger index))picked;
@end
