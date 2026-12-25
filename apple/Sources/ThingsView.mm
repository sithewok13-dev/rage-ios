#import "ThingsView.h"

using namespace rage::game;

namespace {
struct Row {
    NSString* title;
    NSString* detail;
    bool on = false, usable = false;
    std::string item;
};
struct Section {
    NSString* title;
    std::vector<Row> rows;
};
NSString* str(const std::string& s) {
    return [[NSString alloc] initWithBytes:s.data() length:s.size() encoding:NSUTF8StringEncoding] ?: @"";
}
}  // namespace

@implementation ThingsView {
    std::vector<Section> _sections;
    void (^_use)(const std::string&);
}

- (instancetype)initWithGame:(Game&)game use:(void (^)(const std::string&))use {
    if ((self = [super initWithStyle:UITableViewStyleInsetGrouped])) {
        _use = use;
        self.title = @"Inventory";
        Section jobs{@"Jobs", {}}, weapons{@"Weapons", {}}, thrown{@"To throw", {}}, rest{@"Everything else", {}};
        const bool hands = !game.driving() && game.playerAlive();
        for (const Game::OpenJob& j : game.openJobs()) {
            Row r;
            r.title = str(j.title);
            r.detail = j.done ? @"Done. Hand it in." : str(j.text);
            jobs.rows.push_back(r);
        }
        for (const Game::Thing& t : game.things()) {
            Row r;
            r.title = str(t.name);
            r.detail = t.count > 1 ? [NSString stringWithFormat:@"%d", t.count] : @"";
            r.on = t.held;
            r.item = t.item;
            if (isWeapon(t.item)) {
                r.usable = hands && !t.held;
                weapons.rows.push_back(r);
            } else if (isThrowable(t.item)) {
                r.usable = hands && !t.held;
                thrown.rows.push_back(r);
            } else {
                r.usable = hands && isBandage(t.item);
                rest.rows.push_back(r);
            }
        }
        for (Section* s : {&jobs, &weapons, &thrown, &rest})
            if (!s->rows.empty()) _sections.push_back(std::move(*s));
    }
    return self;
}

- (void)viewDidLoad {
    [super viewDidLoad];
    [self.tableView registerClass:UITableViewCell.class forCellReuseIdentifier:@"thing"];
    __weak ThingsView* weak = self;
    self.navigationItem.rightBarButtonItem =
        [[UIBarButtonItem alloc] initWithBarButtonSystemItem:UIBarButtonSystemItemClose
                                               primaryAction:[UIAction actionWithHandler:^(UIAction*) { [weak dismissViewControllerAnimated:YES completion:nil]; }]];
}

- (NSInteger)numberOfSectionsInTableView:(UITableView*)t {
    return NSInteger(_sections.size());
}

- (NSInteger)tableView:(UITableView*)t numberOfRowsInSection:(NSInteger)s {
    return NSInteger(_sections[size_t(s)].rows.size());
}

- (NSString*)tableView:(UITableView*)t titleForHeaderInSection:(NSInteger)s {
    return _sections[size_t(s)].title;
}

- (UITableViewCell*)tableView:(UITableView*)t cellForRowAtIndexPath:(NSIndexPath*)p {
    UITableViewCell* cell = [t dequeueReusableCellWithIdentifier:@"thing" forIndexPath:p];
    const Row& r = _sections[size_t(p.section)].rows[size_t(p.row)];
    UIListContentConfiguration* c = [UIListContentConfiguration subtitleCellConfiguration];
    c.text = r.title;
    c.secondaryText = r.detail;
    cell.contentConfiguration = c;
    cell.accessoryType = r.on ? UITableViewCellAccessoryCheckmark : UITableViewCellAccessoryNone;
    cell.selectionStyle = r.usable ? UITableViewCellSelectionStyleDefault : UITableViewCellSelectionStyleNone;
    return cell;
}

- (void)tableView:(UITableView*)t didSelectRowAtIndexPath:(NSIndexPath*)p {
    const Row r = _sections[size_t(p.section)].rows[size_t(p.row)];
    if (!r.usable) return;
    void (^use)(const std::string&) = _use;
    [self.navigationController.presentingViewController dismissViewControllerAnimated:YES completion:^{ use(r.item); }];
}

@end
