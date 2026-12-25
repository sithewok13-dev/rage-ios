#import "LevelPicker.h"

@implementation LevelPicker {
    NSArray<NSString*>* _titles;
    NSArray<NSString*>* _first;
    NSArray<NSNumber*>* _shown;
    void (^_picked)(NSInteger);
}

- (instancetype)initWithTitles:(NSArray<NSString*>*)titles first:(NSArray<NSString*>*)first picked:(void (^)(NSInteger))picked {
    if ((self = [super initWithStyle:UITableViewStyleInsetGrouped])) {
        _titles = titles;
        _first = first;
        _picked = picked;
        self.title = @"Levels";
        [self filter:@""];
    }
    return self;
}

- (void)viewDidLoad {
    [super viewDidLoad];
    [self.tableView registerClass:UITableViewCell.class forCellReuseIdentifier:@"level"];
    UISearchController* search = [[UISearchController alloc] initWithSearchResultsController:nil];
    search.searchResultsUpdater = self;
    search.obscuresBackgroundDuringPresentation = NO;
    self.navigationItem.searchController = search;
    __weak LevelPicker* weak = self;
    self.navigationItem.rightBarButtonItem =
        [[UIBarButtonItem alloc] initWithBarButtonSystemItem:UIBarButtonSystemItemClose
                                               primaryAction:[UIAction actionWithHandler:^(UIAction*) {
                                          [weak dismissViewControllerAnimated:YES completion:nil];
                                      }]];
}

- (void)filter:(NSString*)text {
    NSMutableArray* shown = [NSMutableArray array];
    if (!text.length)
        for (NSUInteger i = 0; i < _first.count; ++i) [shown addObject:@(-2 - NSInteger(i))];
    for (NSUInteger i = 0; i < _titles.count; ++i)
        if (!text.length || [_titles[i] localizedStandardContainsString:text]) [shown addObject:@(i)];
    if (!text.length) [shown addObject:@(-1)];
    _shown = shown;
}

- (void)updateSearchResultsForSearchController:(UISearchController*)c {
    [self filter:c.searchBar.text];
    [self.tableView reloadData];
}

- (NSInteger)tableView:(UITableView*)t numberOfRowsInSection:(NSInteger)s {
    return NSInteger(_shown.count);
}

- (UITableViewCell*)tableView:(UITableView*)t cellForRowAtIndexPath:(NSIndexPath*)p {
    UITableViewCell* cell = [t dequeueReusableCellWithIdentifier:@"level" forIndexPath:p];
    NSInteger i = _shown[NSUInteger(p.row)].integerValue;
    UIListContentConfiguration* c = [cell defaultContentConfiguration];
    c.text = i < -1 ? _first[NSUInteger(-2 - i)] : i < 0 ? @"Test level (built in)" : _titles[NSUInteger(i)];
    cell.contentConfiguration = c;
    cell.accessoryType = UITableViewCellAccessoryDisclosureIndicator;
    return cell;
}

- (void)tableView:(UITableView*)t didSelectRowAtIndexPath:(NSIndexPath*)p {
    NSInteger i = _shown[NSUInteger(p.row)].integerValue;
    void (^picked)(NSInteger) = _picked;
    // Dismiss from the presenter: an active search controller is itself presented on top.
    [self.navigationController.presentingViewController dismissViewControllerAnimated:YES completion:^{ picked(i); }];
}

@end
