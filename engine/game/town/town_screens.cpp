#include "engine/game/town/town_screens.h"

#include <algorithm>
#include <cmath>

#include "engine/game/town/town_part.h"

namespace rage::game {
namespace {

using Kind = Widget::Kind;
using Tone = Widget::Tone;

constexpr const char* kBuySound = "gui/menu/merchants/purchase";
constexpr const char* kErrorSound = "gui/menu/merchants/purchase_error";
constexpr const char* kTabSound = "gui/menu/merchants/page_flip";
constexpr const char* kMakeSound = "ui/tools/item_engineer";
constexpr const char* kSelectSound = "gui/menu/shared/menu_item_select";

const char* groupOf(Goods::Kind k) {
    using K = Goods::Kind;
    switch (k) {
    case K::Weapon:
    case K::Upgrade: return "Weapons and upgrades";
    case K::Ammo: return "Ammo";
    case K::Armor:
    case K::Supply: return "Supplies";
    case K::Ingredient: return "Parts";
    case K::Recipe: return "Schematics";
    case K::Vehicle: return "Vehicle";
    case K::Card: return "Cards";
    default: return "Other things";
    }
}
int orderOf(Goods::Kind k) {
    using K = Goods::Kind;
    static constexpr K order[] = {K::Weapon, K::Upgrade, K::Ammo, K::Supply, K::Armor, K::Vehicle, K::Recipe, K::Ingredient, K::Card};
    return int(std::find(std::begin(order), std::end(order), k) - std::begin(order));
}

std::string times(int n) { return n > 1 ? " \xC3\x97" + std::to_string(n) : ""; }

// Texts of the game have marks for its own fonts in them.
std::string clean(std::string s) {
    for (size_t i = 0; (i = s.find("\\n", i)) != std::string::npos;) s.replace(i, 2, " ");
    for (size_t i = 0; (i = s.find('^', i)) != std::string::npos && i + 1 < s.size();) s.erase(i, 2);
    std::replace(s.begin(), s.end(), '\n', ' ');
    return s;
}

Widget card(const std::string& id, Box at) {
    Widget w;
    w.kind = Kind::Card, w.id = id, w.at = at;
    return w;
}
Widget picture(const std::string& id, Box at, const std::string& name, Kind kind = Kind::Picture, Tone tone = Tone::Plain) {
    Widget w;
    w.kind = kind, w.id = id, w.at = at, w.picture = name, w.tone = tone;
    return w;
}

}  // namespace

// ---- Lists.

Page ListScreen::page(const ScreenSize& size) {
    Box body;
    Page p = beginPage(size, title(), money(), body);
    const std::vector<Tab> all = tabs();
    if (tab_.empty() && !all.empty()) tab_ = all[0].id;
    const float tabWidth = body.w > 700 ? 104.0f : 84.0f, tabsAt = body.x + body.w * 0.46f - tabWidth * float(all.size()) / 2, tabsEnd = tabsAt + tabWidth * float(all.size());
    for (Widget& w : p.widgets) {
        const float right = w.at.right();
        if (w.id == "title") w.at.w = tabsAt - 8 - w.at.x;
        if (w.id == "money") w.at.x = tabsEnd + 8, w.at.w = right - w.at.x;
    }
    for (size_t i = 0; i < all.size(); ++i) {
        Widget t;
        t.kind = Kind::Tab, t.id = all[i].id, t.text = all[i].text, t.chosen = all[i].id == tab_, t.align = 0, t.weight = 1;
        t.at = {tabsAt + tabWidth * float(i), body.y - 54, tabWidth, 44};
        p.widgets.push_back(t);
    }
    lines_ = lines(tab_);
    const auto same = std::find_if(lines_.begin(), lines_.end(), [&](const Line& l) { return l.id == line_; });
    if (same != lines_.end()) at_ = size_t(same - lines_.begin());
    else if (lines_.empty()) line_.clear(), at_ = 0;
    else at_ = std::min(at_, lines_.size() - 1), line_ = lines_[at_].id;
    if (lines_.empty()) {
        actions_.clear();
        p.widgets.push_back(textAt("nothing", {body.x, body.y, body.w, body.h}, nothing(tab_), 17, 0, Tone::Dim, 0, 3));
        return finish(std::move(p), "");
    }
    const float gap = 14;
    p.list = {body.x, body.y, std::floor((body.w - gap) * 0.54f), body.h};
    float y = 0;
    std::string group;
    for (const Line& l : lines_) {
        if (l.group != group) {
            group = l.group;
            Widget h = textAt("group " + group, {12, y + (y > 0 ? 8 : 0), p.list.w - 24, 26}, group, 13, 1, Tone::Dim);
            h.scrolls = true, y = h.at.bottom();
            p.widgets.push_back(h);
        }
        Widget r;
        r.kind = Kind::Row, r.id = l.id, r.at = {0, y, p.list.w, 54}, r.scrolls = true;
        r.text = l.title, r.detail = l.detail, r.side = l.side, r.picture = l.picture, r.tone = l.sideTone, r.size = 16, r.weight = 1;
        r.chosen = l.id == line_, r.enabled = !l.dim;
        p.widgets.push_back(r);
        y = r.at.bottom() + 4;
    }
    p.listHeight = y;

    const Box c{p.list.right() + gap, body.y, body.right() - p.list.right() - gap, body.h};
    p.widgets.push_back(card("about", c));
    const About a = about(tab_, line_);
    const float in = 14, left = c.x + in, width = c.w - 2 * in;
    const bool shown = !a.picture.empty();
    if (shown) p.widgets.push_back(picture("about picture", {left, c.y + in, 56, 56}, a.picture));
    p.widgets.push_back(textAt("about title", {left + (shown ? 68.0f : 0), c.y + in, width - (shown ? 68.0f : 0), 56}, a.title, 19, 2, Tone::Plain, -1, 2));
    const float buttons = c.bottom() - in - 48, factsHeight = 24;
    float under = buttons - 10;
    if (!a.note.empty()) {
        p.widgets.push_back(textAt("note", {left, under - 20, width, 20}, a.note, 14, 1, Tone::Bad));
        under -= 24;
    }
    const float factsTop = under - factsHeight * float(a.facts.size());
    for (size_t i = 0; i < a.facts.size(); ++i) {
        const About::Fact& f = a.facts[i];
        const std::string id = "fact " + std::to_string(i);
        const float at = factsTop + factsHeight * float(i), push = f.picture.empty() ? 0.0f : 28.0f;
        if (push > 0) p.widgets.push_back(picture(id + " picture", {left, at + 1, 22, 22}, f.picture));
        // A number takes little room, "Minigun Ammo ×800" more than its name does.
        const float value = width * std::clamp(float(f.value.size()) * 8 / width, 0.28f, 0.68f);
        p.widgets.push_back(textAt(id, {left + push, at, width - value - push, factsHeight}, f.name, 14, 0, Tone::Dim));
        p.widgets.push_back(textAt(id + " value", {left + width - value, at, value, factsHeight}, f.value, 14, 1, f.tone, 1));
    }
    const float textTop = c.y + in + 56 + 8, textHeight = factsTop - 6 - textTop;
    const int lines = int(textHeight / 18);
    if (lines > 0 && !a.text.empty()) p.widgets.push_back(textAt("about text", {left, textTop, width, float(lines) * 18}, a.text, 14, 0, Tone::Plain, -1, lines));
    actions_ = a.actions;
    const size_t n = std::min<size_t>(actions_.size(), 2);
    for (size_t i = 0; i < n; ++i) {
        const float w = n == 1 ? width : i == 0 ? width * 0.58f - 5 : width * 0.42f - 5;
        p.widgets.push_back(buttonAt("do " + actions_[i].id, {i == 0 ? left : left + width - w, buttons, w, 48}, actions_[i].text, actions_[i].hint, actions_[i].enabled, i == 0 ? Tone::Accent : Tone::Dim));
    }
    // A controller starts on the line, not on the last button that was pressed and is now off.
    return finish(std::move(p), line_);
}

void ListScreen::focused(const std::string& id) {
    if (std::any_of(lines_.begin(), lines_.end(), [&](const Line& l) { return l.id == id; })) line_ = id;
}

void ListScreen::pressed(const std::string& id) {
    if (id.rfind("do ", 0) == 0) return act(tab_, line_, id.substr(3));
    for (const Tab& t : tabs())
        if (t.id == id) {
            if (tab_ == id) return;
            tab_ = id, at_ = 0, line_.clear(), focus_.clear();
            return sound(kTabSound);
        }
    if (line_ != id) sound("gui/menu/shared/grid_hop");
    focused(id);
}

bool ListScreen::shortcut(PadKey key) {
    const bool onLine = !focus_.empty() && focus_ == line_;
    const auto run = [&](size_t i) {
        if (i >= actions_.size()) return false;
        if (actions_[i].enabled) act(tab_, line_, std::string(actions_[i].id));
        else sound(kErrorSound);
        return true;
    };
    if (key == PadKey::A && onLine) return run(0);
    if (key == PadKey::X) return run(1);
    return false;
}

// ---- Shops.

namespace {

class ShopScreen : public ListScreen {
public:
    ShopScreen(DeclLibrary& decls, const JobLog& jobs, const Merchant& m, const Purse& purse, TextSource text, std::string name)
        : decls_(decls), shop_(decls, jobs, m, purse), text_(std::move(text)), name_(std::move(name)), upgrades_(m.vehicles), jobs_(jobs) {}

protected:
    std::string title() const override { return name_.empty() ? "Shop" : name_; }
    std::string money() const override {
        const int c = shop_.money(kCertificates);
        const std::string d = dollars(shop_.money());
        return upgrades_ ? std::to_string(c) + (c == 1 ? " certificate   " : " certificates   ") + d : d;
    }
    std::vector<Tab> tabs() const override { return {{"buy", "Buy"}, {"sell", "Sell"}}; }
    std::string nothing(const std::string& tab) const override {
        return tab == "sell" ? "You have nothing that " + (name_.empty() ? "the shop" : name_) + " wants to buy." : (name_.empty() ? "The shop" : name_) + " has nothing to sell now.";
    }
    static std::string price(const Offer& o) { return o.cost == 0 ? "free" : o.money == kCertificates ? std::to_string(o.cost) + (o.cost == 1 ? " certificate" : " certificates") : dollars(o.cost); }

    std::vector<Line> lines(const std::string& tab) override {
        const bool buy = tab == "buy";
        offers_ = buy ? shop_.buying() : shop_.selling();
        std::stable_sort(offers_.begin(), offers_.end(), [](const Offer& a, const Offer& b) {
            // The gun that he has the rounds for is the first.
            return std::pair(orderOf(a.goods.kind), a.rounds == 0) < std::pair(orderOf(b.goods.kind), b.rounds == 0);
        });
        std::vector<Line> out;
        for (const Offer& o : offers_) {
            // Nobody should pay for what does nothing in this version.
            if (buy && !hasUse(decls_, o.goods.item)) continue;
            Line l;
            l.id = o.goods.item, l.group = groupOf(o.goods.kind), l.picture = o.goods.icon;
            l.title = clean(text_(o.goods.name)) + times(o.count);
            using State = Offer::State;
            const bool done = o.state == State::Owned || o.state == State::Full;
            l.detail = o.state == State::Owned ? "You have it" : o.state == State::Full ? "You cannot carry more" : o.rounds > 0 ? "You have ammo for it: " + std::to_string(o.rounds) : o.have > 0 ? "You have " + std::to_string(o.have) : "";
            l.side = done ? "" : price(o);
            if (o.state == State::TooDear) l.detail += l.detail.empty() ? "Not enough money" : ". Not enough money";
            l.sideTone = o.state == State::TooDear ? Tone::Bad : buy ? Tone::Accent : Tone::Good;
            l.dim = done;
            out.push_back(std::move(l));
        }
        return out;
    }
    // What one gets on top of it: rounds with a gun, parts with a plan. See receive().
    std::string alongWith(const std::string& item) const {
        const Field* e = findGoods(decls_, item);
        std::vector<std::pair<std::string, int>> all;
        const auto add = [&](const std::string& more, int n) {
            Goods g;
            if (n <= 0 || !readGoods(decls_, more, g) || g.name.empty()) return;
            const std::string name = clean(text_(g.name));
            const auto same = std::find_if(all.begin(), all.end(), [&](const auto& x) { return x.first == name; });
            if (same != all.end()) same->second += n;
            else all.emplace_back(name, n);
        };
        if (e)
            for (const std::string& more : e->names("giveItemsOnReceive")) add(more, 1);
        if (e)
            for (const Field* more : e->list("giveItemsOnRecieveWithCount")) add(more->text("item"), int(clampf(float(more->number("count", 1)), 0, 9999)));
        std::string text;
        for (const auto& [name, n] : all) text += (text.empty() ? "" : ", ") + name + times(n);
        return text;
    }
    const Offer* offer(const std::string& item) const {
        for (const Offer& o : offers_)
            if (o.goods.item == item) return &o;
        return nullptr;
    }
    About about(const std::string& tab, const std::string& line) override {
        About a;
        const Offer* o = offer(line);
        if (!o) return a;
        a.picture = o->goods.icon, a.title = clean(text_(o->goods.name)), a.text = clean(text_(o->goods.description));
        using State = Offer::State;
        if (!o->goods.once) a.facts.push_back({"You have", std::to_string(o->have) + (o->goods.most < 9999 ? " of " + std::to_string(o->goods.most) : ""), Tone::Plain, ""});
        if (const std::string more = tab == "buy" ? alongWith(line) : std::string(); !more.empty()) a.facts.push_back({"Comes with", more, Tone::Good, ""});
        const std::string for_ = (o->count > 1 ? std::to_string(o->count) + " for " : "for ") + price(*o);
        if (tab == "buy") {
            if (o->state == State::Owned) a.note = o->cost == 0 && o->money == kCertificates ? "You have it. Install it in the garage" : "You have it already";
            else if (o->state == State::Full) a.note = "You cannot carry more";
            else if (o->state == State::TooDear) a.note = o->money == kCertificates ? "Win more certificates in races" : "Not enough money";
            a.actions.push_back({"buy", (o->cost == 0 ? "Take it" : "Buy " + for_), "A", o->state == State::Ok});
        } else {
            a.actions.push_back({"sell", "Sell " + for_, "A", true});
            if (o->have > o->count) a.actions.push_back({"all", "Sell all", "X", true});
            if (const int n = askedLater(line); n > 0) a.note = "Someone may ask you for " + (n == 1 ? std::string("one") : std::to_string(n)) + " of these later";
        }
        return a;
    }
    // There are few of those in the whole game, no shop has them, and nothing else says that they are for more than money.
    int askedLater(const std::string& item) const {
        for (const char* const name : {"jobs/wasteland1/wellspring/findingfeltrite", "jobs/wasteland2/subwaytown/comet_bloom"}) {
            const JobState is = jobs_.state(name);
            const Field* const job = is == JobState::Completed || is == JobState::Failed ? nullptr : decls_.find("job", name);
            if (!job) continue;
            for (const Field* f : job->list("edit.completion"))
                if (sameName(f->text("inventoryDecl"), item)) return int(clampf(float(f->number("count", 1)), 0, 9999));
        }
        return 0;
    }
    void act(const std::string&, const std::string& line, const std::string& action) override {
        const bool done = action == "buy" ? shop_.buy(line) : shop_.sell(line, action == "all");
        sound(done ? kBuySound : kErrorSound);
    }

private:
    DeclLibrary& decls_;
    Shop shop_;
    TextSource text_;
    std::string name_;
    bool upgrades_;
    const JobLog& jobs_;
    std::vector<Offer> offers_;
};

// ---- The workbench.

class WorkScreen : public ListScreen {
public:
    WorkScreen(DeclLibrary& decls, const Purse& purse, TextSource text, Uses uses) : decls_(decls), bench_(decls, purse), text_(std::move(text)), uses_(std::move(uses)) {}
    bool pauses() const override { return true; }

protected:
    std::string title() const override { return "Workbench"; }
    std::string money() const override { return ""; }
    std::vector<Tab> tabs() const override { return {{"make", "Make"}, {"use", "Use"}}; }
    std::string nothing(const std::string& tab) const override {
        return tab == "make" ? "You have no schematics yet. Shops sell them, and you get some as rewards for jobs." : "You have nothing to use. Make something, or buy it.";
    }
    std::vector<Line> lines(const std::string& tab) override {
        std::vector<Line> out;
        Goods g;
        if (tab == "use") {
            for (const std::string& i : bench_.purse().items()) {
                if (uses_.usable(i).empty() || !readGoods(decls_, i, g)) continue;
                const int n = bench_.purse().count(i);
                out.push_back({i, "", g.icon, clean(text_(g.name)), "", std::to_string(n), Tone::Plain, false});
            }
            return out;
        }
        recipes_ = bench_.recipes();
        for (const Recipe& r : recipes_) {
            if (!hasUse(decls_, r.makes)) continue;
            readGoods(decls_, r.makes, g);
            const int n = bench_.times(r);
            const bool full = bench_.full(r);
            const int have = bench_.purse().count(r.makes);
            out.push_back({r.item, "", g.icon, clean(text_(g.name)) + times(bench_.yields(r)), have > 0 ? "You have " + std::to_string(have) : "",
                           full ? "Full" : n > 0 ? "Ready" + times(n) : "Parts missing", n > 0 ? Tone::Good : Tone::Dim, false});
        }
        return out;
    }
    About about(const std::string& tab, const std::string& line) override {
        About a;
        Goods g;
        if (tab == "use") {
            if (!readGoods(decls_, line, g)) return a;
            a.picture = g.icon, a.title = clean(text_(g.name)), a.text = clean(text_(g.description));
            a.facts.push_back({"You have", std::to_string(bench_.purse().count(line)), Tone::Plain, ""});
            a.actions.push_back({"use", uses_.usable(line), "A", true});
            return a;
        }
        for (const Recipe& r : recipes_) {
            if (r.item != line) continue;
            readGoods(decls_, r.makes, g);
            a.picture = g.icon, a.title = clean(text_(g.name)), a.text = clean(text_(g.description));
            for (const Recipe::Part& part : r.parts) {
                Goods p;
                readGoods(decls_, part.item, p);
                const int have = bench_.purse().count(part.item);
                a.facts.push_back({clean(text_(p.name)), std::to_string(have) + " / " + std::to_string(part.count), have >= part.count ? Tone::Good : Tone::Bad, p.icon});
            }
            if (bench_.full(r)) a.note = "You cannot carry more";
            const int n = bench_.yields(r);
            a.actions.push_back({"make", n > 1 ? "Make " + std::to_string(n) : "Make", "A", bench_.times(r) > 0});
        }
        return a;
    }
    void act(const std::string&, const std::string& line, const std::string& action) override {
        if (action == "use") {
            if (uses_.use(line)) closed_ = true;
            else sound(kErrorSound);
            return;
        }
        for (const Recipe& r : recipes_)
            if (r.item == line) {
                const bool made = bench_.make(r);
                if (made) deed("RAGE_STAT_ITEMS_ENGINEERED");
                return sound(made ? kMakeSound : kErrorSound);
            }
    }

private:
    DeclLibrary& decls_;
    Workbench bench_;
    TextSource text_;
    Uses uses_;
    std::vector<Recipe> recipes_;
};

// ---- Games for money.

class Table : public Screen {
public:
    Table(const Purse& purse, TableRules rules, uint32_t seed) : purse_(purse), rules_(rules), rng_(seed) { bet_ = rules_.step; }

protected:
    int most() const { return std::min(rules_.limit, purse_.count(kDollars)) / rules_.step * rules_.step; }
    bool canBet() const { return most() >= rules_.step; }
    bool placeBet() {
        bet_ = std::clamp(bet_, rules_.step, std::max(rules_.step, most()));
        if (!purse_.take(kDollars, bet_)) return sound("gui/menu/shared/error"), false;
        staked_ = bet_;
        sound("games/dicegame/bet");
        return true;
    }
    void pay(int64_t n) {
        if (n > 0) purse_.give(kDollars, int(std::min<int64_t>(n, 1000000)));
    }
    void change(int way) {
        const int before = bet_;
        bet_ = std::clamp(bet_ + way * rules_.step, rules_.step, std::max(rules_.step, most()));
        if (bet_ != before) sound("gui/menu/shared/menu_item_scroll");
    }
    // The bet with less and more, and a button that begins.
    void betting(Page& p, Box at, const std::string& begin) {
        bet_ = std::clamp(bet_, rules_.step, std::max(rules_.step, most()));
        const float x = at.x, y = at.bottom() - 52;
        Widget less = buttonAt("less", {x, y, 52, 52}, "Less", "◀", bet_ > rules_.step, Tone::Dim), more = less;
        less.picture = "minus", more.id = "more", more.text = "More", more.hint = "▶", more.picture = "plus", more.at.x = x + 52 + 116, more.enabled = bet_ + rules_.step <= most();
        p.widgets.push_back(less), p.widgets.push_back(more);
        p.widgets.push_back(textAt("bet label", {x + 52, y, 116, 20}, "Your bet", 13, 0, Tone::Dim, 0));
        p.widgets.push_back(textAt("bet", {x + 52, y + 18, 116, 32}, dollars(bet_), 24, 2, Tone::Accent, 0));
        const float left = x + 52 * 2 + 116 + 16;
        p.widgets.push_back(buttonAt("begin", {left, y, at.right() - left, 52}, canBet() ? begin : "Not enough money", "A", canBet()));
    }
    bool shortcut(PadKey k) override {
        // The stick is for the bet while there is one to choose.
        if (!onBets() || (k != PadKey::Left && k != PadKey::Right)) return false;
        change(k == PadKey::Right ? 1 : -1);
        return true;
    }
    virtual bool onBets() const = 0;
    Purse purse_;
    TableRules rules_;
    std::mt19937 rng_;
    int bet_ = 5, staked_ = 0;  // what he would bet now, and what he did for the last game
};

class DiceScreen : public Table {
public:
    DiceScreen(const Purse& purse, TableRules rules, uint32_t seed) : Table(purse, atMost(std::move(rules), Tombstones::kMostBet), seed) {}
    Page page(const ScreenSize& size) override {
        using Phase = Tombstones::Phase;
        using Face = Tombstones::Face;
        Box body;
        Page p = beginPage(size, "Tombstones", dollars(purse_.count(kDollars)), body);
        const Phase phase = game_.phase();
        const bool busy = rolling_ > 0;
        // What it pays, at the right.
        const float side = std::min(230.0f, body.w * 0.32f), foot = 52 + 12;
        const Box pays{body.right() - side, body.y, side, body.h - foot}, table{body.x, body.y, body.w - side - 14, body.h - foot};
        p.widgets.push_back(card("table", table)), p.widgets.push_back(card("pays", pays));
        p.widgets.push_back(textAt("pays title", {pays.x + 14, pays.y + 8, side - 28, 24}, "You get back", 14, 1, Tone::Dim));
        static constexpr const char* const after[] = {"after 1 roll", "after 2 rolls", "after 3 rolls"};
        const float line = std::min(40.0f, (pays.h - 40) / 3);
        for (int i = 0; i < Tombstones::kRolls; ++i) {
            const float y = pays.y + 36 + line * float(i);
            // The roll that comes next is the one that counts.
            const bool now = phase == Phase::Won ? game_.rolls() == i + 1 && !busy : phase == Phase::Playing && !busy && game_.rolls() == i;
            const std::string id = std::to_string(i);
            p.widgets.push_back(textAt("after " + id, {pays.x + 14, y, side * 0.55f, line}, after[i], 15, now ? 1 : 0, now ? Tone::Plain : Tone::Dim));
            p.widgets.push_back(textAt("times " + id, {pays.x + side * 0.6f, y, side * 0.4f - 14, line}, std::to_string(Tombstones::kPays[size_t(i)]) + "\xC3\x97", 20, 2, now ? Tone::Accent : Tone::Dim, 1));
        }
        const float slot = table.w / 4, tall = std::min(table.h - 78, 200.0f), mark = std::min({slot * 0.62f, tall * 0.56f, 96.0f}), die = std::min(mark * 0.62f, tall - mark - 8);
        for (int i = 0; i < Tombstones::kMutants; ++i) {
            const float x = table.x + slot * (float(i) + 0.5f);
            // While the dice roll, everybody still stands who stood before.
            const bool down = busy ? i < Tombstones::kMutants - before_ : game_.down(i);
            const std::string id = std::to_string(i);
            p.widgets.push_back(picture("mutant " + id, {x - mark / 2, table.y + 14, mark, mark}, down ? "xmark" : "figure.walk", Kind::Symbol, down ? Tone::Dim : Tone::Bad));
            p.widgets.back().text = "Mutant " + std::to_string(i + 1) + (down ? ", down" : ", coming");
        }
        for (int i = 0; i < Tombstones::kDice; ++i) {
            const float x = table.x + slot * (float(i) + 0.5f);
            const std::string id = std::to_string(i);
            const Face f = game_.face(i);
            if (f == Face::None || phase == Phase::Betting || shaking()) continue;
            const char* shape = busy ? (int(rolling_ * 12) + i) % 3 == 0 ? "scope" : "circle.dotted" : f == Face::Hit ? "scope" : "circle.dotted";
            p.widgets.push_back(picture("die " + id, {x - die / 2, table.y + 14 + mark + 8, die, die}, shape, Kind::Symbol, busy ? Tone::Plain : f == Face::Hit ? Tone::Good : Tone::Dim));
        }
        std::string say = "Each crosshair kills one mutant. Get all four before they reach the sheriff.";
        Tone tone = Tone::Plain;
        if (busy) say = "";
        else if (phase == Phase::Won) say = game_.payout(staked_) > staked_ ? "All four are down. You get " + dollars(game_.payout(staked_)) + "." : "All four are down. You get your " + dollars(staked_) + " back.", tone = Tone::Good;
        else if (phase == Phase::Lost) say = "They got the sheriff. You lost your " + dollars(staked_) + ".", tone = Tone::Bad;
        else if (phase == Phase::Playing && game_.rolls() > 0) say = std::to_string(game_.standing()) + (game_.standing() == 1 ? " is" : " are") + " still coming. Roll " + std::to_string(game_.rolls() + 1) + " of 3.";
        else if (phase == Phase::Playing) say = "Roll 1 of 3.";
        p.widgets.push_back(textAt("say", {table.x + 14, table.bottom() - 52, table.w - 28, 44}, say, 15, 1, tone, 0, 2));
        const Box low{body.x, body.bottom() - 52, body.w, 52};
        if (phase == Phase::Betting || (!busy && phase != Phase::Playing)) betting(p, low, phase == Phase::Betting ? "Play" : "Play again");
        else p.widgets.push_back(buttonAt("roll", low, shaking() ? "Throw" : busy ? "Rolling" : "Roll", "A", !busy || shaking()));
        return finish(std::move(p), phase == Phase::Playing ? "roll" : "begin");
    }
    void step(float dt) override {
        if (rolling_ <= 0) return;
        const bool shook = shaking();
        rolling_ -= dt;
        if (shook && !shaking()) return throwNow();
        if (rolling_ > 0) return;
        rolling_ = 0;
        using Phase = Tombstones::Phase;
        sound("games/dicegame/endroll");
        // All or none has a sound of its own.
        const int hits = game_.hits();
        sound(hits == Tombstones::kDice ? "games/dicegame/four_dice_good" : hits > 0 ? "games/dicegame/dice_good" : "games/dicegame/four_dice_bad");
        if (game_.phase() == Phase::Won) {
            pay(game_.payout(staked_)), sound("games/dicegame/win"), deed("table/dice");
            if (game_.rolls() == 1) deed("RAGE_STAT_MINIGAME_ROLL_4_COMETS");
        }
        else if (game_.phase() == Phase::Lost) sound("games/dicegame/lose");
    }
    bool moving() const override { return rolling_ > 0; }
    bool closable() const override { return rolling_ <= 0 && game_.phase() != Tombstones::Phase::Playing; }
    int64_t onTable() const override { return closable() || game_.phase() == Tombstones::Phase::Lost ? 0 : std::max<int64_t>(staked_, game_.payout(staked_)); }

protected:
    bool onBets() const override { return closable(); }
    void pressed(const std::string& id) override {
        if (id == "less") change(-1);
        else if (id == "more") change(1);
        else if (id == "begin" && closable() && placeBet()) game_.start(), focus_.clear();
        else if (id == "roll" && rolling_ > rules_.roll) throwNow();  // enough of that
        else if (id == "roll" && rolling_ <= 0) {
            before_ = game_.standing();
            game_.roll(rng_);
            rolling_ = rules_.shake + rules_.roll;
            if (rules_.shake <= 0) throwNow();
            else if (!rules_.shakeSound.empty()) sound(rules_.shakeSound);
        }
    }

private:
    static TableRules atMost(TableRules r, int most) {
        r.limit = std::max(r.step, std::min(r.limit, most));
        return r;
    }
    void throwNow() { rolling_ = rules_.roll, sound("games/dicegame/roll"); }
    bool shaking() const { return rolling_ > rules_.roll; }
    Tombstones game_;
    float rolling_ = 0;  // seconds until the dice lie still; what they show is known already
    int before_ = 4;  // who stood before the last roll
};

class FilletScreen : public Table {
public:
    using Table::Table;
    Page page(const ScreenSize& size) override {
        using Phase = Fillet::Phase;
        Box body;
        Page p = beginPage(size, "Five Finger Fillet", dollars(purse_.count(kDollars)), body);
        const Phase phase = game_.phase();
        const float foot = 52 + 12;
        const Box table{body.x, body.y, body.w, body.h - foot};
        p.widgets.push_back(card("table", table));
        // Round, strikes and what is at stake.
        const float third = (table.w - 28) / 3, x = table.x + 14;
        if (phase != Phase::Betting) {
            p.widgets.push_back(textAt("round", {x, table.y + 8, third, 24}, "Round " + std::to_string(game_.round()) + " of " + std::to_string(Fillet::kRounds), 15, 1, Tone::Dim));
            for (int i = 0; i < Fillet::kStrikes; ++i)
                p.widgets.push_back(picture("strike " + std::to_string(i), {table.x + table.w / 2 - 36 + 26 * float(i), table.y + 10, 20, 20}, i < game_.strikes() ? "xmark" : "circle", Kind::Symbol, i < game_.strikes() ? Tone::Bad : Tone::Dim)),
                    p.widgets.back().text = i ? "" : std::to_string(game_.strikes()) + " of " + std::to_string(Fillet::kStrikes) + " strikes";
            p.widgets.push_back(textAt("pot", {x + 2 * third, table.y + 8, third, 24}, phase == Phase::Lost ? "Lost" : "Now " + dollars(game_.pot(staked_)), 15, 1, Tone::Accent, 1));
        }
        // Five fingers as bars, with the spaces around them, and the knife above.
        const float top = table.y + 40, bottom = table.bottom() - 44, height = bottom - top;
        const float step = std::min(table.w / float(Fillet::kSpaces + 1), 96.0f), first = table.x + table.w / 2 - step * float(Fillet::kSpaces - 1) / 2;
        const float knife = std::min(40.0f, height * 0.3f), hand = top + knife + 8;
        const bool on = phase == Phase::Playing || phase == Phase::Warmup;
        static constexpr float finger[] = {0.55f, 0.88f, 1, 0.9f, 0.66f};
        for (int i = 0; i + 1 < Fillet::kSpaces; ++i) {
            const float h = (bottom - hand) * finger[i];
            Widget f;
            f.kind = Kind::Bar, f.id = "finger " + std::to_string(i), f.at = {first + step * (float(i) + 0.5f) - step * 0.24f, bottom - h, step * 0.48f, h}, f.value = 0, f.tone = Tone::Plain;
            p.widgets.push_back(f);
        }
        for (int i = 0; i < Fillet::kSpaces; ++i) {
            const bool lit = on && game_.marked() == i;
            const float s = lit ? 30.0f : 14.0f;
            p.widgets.push_back(picture("space " + std::to_string(i), {first + step * float(i) - s / 2, bottom - 15 - s / 2, s, s}, lit ? "target" : "circle", Kind::Symbol, lit ? Tone::Accent : Tone::Dim));
        }
        if (on) p.widgets.push_back(picture("knife", {first + step * game_.knife() - knife / 2, top, knife, knife}, "arrowtriangle.down.fill", Kind::Symbol, hurt_ > 0 ? Tone::Bad : good_ > 0 ? Tone::Good : Tone::Plain));
        std::string say;
        Tone tone = Tone::Plain;
        if (phase == Phase::Betting) say = "Stab above the marked space, and in time. Three strikes in a round and you lose.";
        else if (phase == Phase::Warmup) say = count();
        else if (phase == Phase::Playing) say = std::to_string(Fillet::kStabs - game_.stabs()) + " to go";
        else if (phase == Phase::Choice) say = "Round won. The next one is faster and raises it to " + dollars(game_.next(staked_)) + ".", tone = Tone::Good;
        else if (phase == Phase::Won) say = "You take " + dollars(won_) + ".", tone = Tone::Good;
        else say = "Three strikes. You lost your bet.", tone = Tone::Bad;
        p.widgets.push_back(textAt("say", {x, table.bottom() - 34, table.w - 28, 26}, say, 15, 1, tone, 0));
        const Box low{body.x, body.bottom() - 52, body.w, 52};
        std::string start;
        if (phase == Phase::Choice) {
            p.widgets.push_back(buttonAt("ride", {low.x, low.y, low.w * 0.5f - 7, 52}, "Keep playing", "A"));
            p.widgets.push_back(buttonAt("take", {low.x + low.w * 0.5f + 7, low.y, low.w * 0.5f - 7, 52}, "Take " + dollars(game_.pot(staked_)), "X", true, Tone::Dim));
            start = "ride";
        } else if (on) {
            Widget stab = buttonAt("stab", low, "Stab", "A", phase == Phase::Playing);
            stab.quick = true;
            p.widgets.push_back(std::move(stab));
            start = "stab";
        } else {
            betting(p, low, phase == Phase::Betting ? "Play" : "Play again");
            start = "begin";
        }
        return finish(std::move(p), start);
    }
    void step(float dt) override {
        hurt_ = std::max(0.0f, hurt_ - dt), good_ = std::max(0.0f, good_ - dt);
        const std::string before = count();
        tell(game_.step(dt, rng_));
        if (const std::string now = count(); now != before && !now.empty()) sound(now == "Go!" ? rules_.go : rules_.count);
    }
    bool moving() const override { return game_.phase() == Fillet::Phase::Playing || game_.phase() == Fillet::Phase::Warmup; }
    bool closable() const override { return onBets(); }
    int64_t onTable() const override { return onBets() ? 0 : game_.phase() == Fillet::Phase::Choice ? game_.pot(staked_) : staked_; }

protected:
    bool onBets() const override {
        const Fillet::Phase f = game_.phase();
        return f == Fillet::Phase::Betting || f == Fillet::Phase::Won || f == Fillet::Phase::Lost;
    }
    bool shortcut(PadKey k) override {
        if (k == PadKey::A && game_.phase() == Fillet::Phase::Playing) return tell(game_.stab(rng_)), true;
        if (k == PadKey::X && game_.phase() == Fillet::Phase::Choice) return take(), true;
        return Table::shortcut(k);
    }
    // What is called before a round.
    std::string count() const {
        if (game_.phase() != Fillet::Phase::Warmup) return {};
        return game_.warmup() > 0.6f ? std::to_string(int(std::ceil((game_.warmup() - 0.6f) / 0.6f))) : "Go!";
    }
    void take() {
        won_ = game_.pot(staked_);
        game_.take();
        pay(won_), focus_.clear();
        sound("games/dicegame/win");
    }
    void tell(Fillet::Hit h) {
        using Hit = Fillet::Hit;
        if (h == Hit::Finger) hurt_ = 0.35f, good_ = 0, sound("ui/minigames/five_finger_filet/finger_hit"), sound(rules_.cry);
        else if (h != Hit::None) good_ = 0.2f, hurt_ = 0, sound("ui/minigames/five_finger_filet/table_hit");
        if (h == Hit::RoundOver) sound("ui/minigames/five_finger_filet/round_win");
        if (h == Hit::RoundOver) deed("table/fillet");
        if (game_.phase() == Fillet::Phase::Won && h == Hit::RoundOver) won_ = game_.pot(staked_), pay(won_), deed("RAGE_STAT_MINIGAME_FFF_HARDEST_PATTERN_COMPLETE");
        if (game_.phase() == Fillet::Phase::Lost && h == Hit::Finger) sound(rules_.lost);
    }
    void pressed(const std::string& id) override {
        if (id == "less") change(-1);
        else if (id == "more") change(1);
        else if (id == "begin" && onBets() && placeBet()) game_.start(rng_), focus_.clear();
        else if (id == "stab") tell(game_.stab(rng_));
        else if (id == "ride") game_.ride(rng_), sound(kSelectSound);
        else if (id == "take") take();
    }

private:
    Fillet game_;
    int64_t won_ = 0;
    float hurt_ = 0, good_ = 0;
};

class StrumScreen : public Table {
public:
    StrumScreen(const Purse& purse, TableRules rules, StrumSounds sounds, uint32_t seed) : Table(purse, rules, seed), sounds_(std::move(sounds)) {}
    Page page(const ScreenSize& size) override {
        using Phase = Strum::Phase;
        Box body;
        Page p = beginPage(size, "Strum", dollars(purse_.count(kDollars)), body);
        const Phase phase = game_.phase();
        const Box table{body.x, body.y, body.w, body.h - 52 - 12};
        p.widgets.push_back(card("table", table));
        const float third = (table.w - 28) / 3, x = table.x + 14;
        if (phase != Phase::Betting) {
            p.widgets.push_back(textAt("round", {x, table.y + 8, third, 24}, "Round " + std::to_string(game_.round()) + " of " + std::to_string(Strum::kRounds), 15, 1, Tone::Dim));
            p.widgets.push_back(textAt("notes", {x + third, table.y + 8, third, 24}, std::to_string(game_.done()) + " of " + std::to_string(game_.length()) + " notes", 15, 1, Tone::Dim, 0));
            p.widgets.push_back(textAt("pot", {x + 2 * third, table.y + 8, third, 24}, phase == Phase::Lost ? "Lost" : "Now " + dollars(game_.pot(staked_)), 15, 1, Tone::Accent, 1));
        }
        // The four strings: they light up as he plays them, and are there to be played.
        static constexpr const char* kKeys[] = {"X", "Y", "A", "B"};
        const float top = table.y + 40, bottom = table.bottom() - 44, wide = (table.w - 28 - 3 * 12) / Strum::kNotes;
        const int lit = phase == Phase::Listening ? game_.sounding() : struck_ > 0 ? last_ : -1;
        for (int i = 0; i < Strum::kNotes; ++i) {
            const bool on = lit == i;
            Widget n = buttonAt("note " + std::to_string(i), {x + (wide + 12) * float(i), top, wide, bottom - top}, std::to_string(i + 1), kKeys[i], phase == Phase::Playing || on, on ? Tone::Accent : Tone::Dim);
            n.size = 24, n.weight = 2, n.quick = true;
            if (on) n.picture = "music.note";
            p.widgets.push_back(std::move(n));
        }
        std::string say;
        Tone tone = Tone::Plain;
        if (phase == Phase::Betting) say = "Listen, then play the same. One wrong note, or too slow, and you lose your bet.";
        else if (phase == Phase::Listening) say = "Listen...";
        else if (phase == Phase::Playing) say = game_.left() < 0.4f ? "Hurry, your turn!" : "Your turn", tone = game_.left() < 0.4f ? Tone::Bad : Tone::Accent;
        else if (phase == Phase::Choice) say = "Round won. The same tune with more notes raises it to " + dollars(game_.next(staked_)) + ".", tone = Tone::Good;
        else if (phase == Phase::Won) say = "You take " + dollars(won_) + ".", tone = Tone::Good;
        else say = slow_ ? "Too slow. You lost your bet." : "That was number " + std::to_string(right_ + 1) + ". You lost your bet.", tone = Tone::Bad;
        p.widgets.push_back(textAt("say", {x, table.bottom() - 34, table.w - 28, 26}, say, 15, 1, tone, 0));
        const Box low{body.x, body.bottom() - 52, body.w, 52};
        std::string start;
        if (phase == Phase::Choice) {
            p.widgets.push_back(buttonAt("ride", {low.x, low.y, low.w * 0.5f - 7, 52}, "Keep playing", "A"));
            p.widgets.push_back(buttonAt("take", {low.x + low.w * 0.5f + 7, low.y, low.w * 0.5f - 7, 52}, "Take " + dollars(game_.pot(staked_)), "X", true, Tone::Dim));
            start = "ride";
        } else if (onBets()) {
            betting(p, low, phase == Phase::Betting ? "Play" : "Play again");
            start = "begin";
        }
        return finish(std::move(p), start);
    }
    void step(float dt) override {
        struck_ = std::max(0.0f, struck_ - dt);
        const bool played = game_.phase() == Strum::Phase::Playing;
        if (const int n = game_.step(dt); n >= 0) sound(sounds_.notes[size_t(n)]);
        if (played && game_.phase() == Strum::Phase::Lost) slow_ = true, sound("games/dicegame/lose");
    }
    bool moving() const override { return game_.phase() == Strum::Phase::Listening || game_.phase() == Strum::Phase::Playing || struck_ > 0; }
    bool closable() const override { return onBets(); }
    int64_t onTable() const override { return onBets() ? 0 : game_.phase() == Strum::Phase::Choice ? game_.pot(staked_) : staked_; }

protected:
    bool onBets() const override {
        const Strum::Phase f = game_.phase();
        return f == Strum::Phase::Betting || f == Strum::Phase::Won || f == Strum::Phase::Lost;
    }
    bool shortcut(PadKey k) override {
        if (game_.phase() == Strum::Phase::Playing || game_.phase() == Strum::Phase::Listening) {
            if (const int n = k == PadKey::X ? 0 : k == PadKey::Y ? 1 : k == PadKey::A ? 2 : k == PadKey::B ? 3 : -1; n >= 0) return play(n), true;
        }
        if (k == PadKey::X && game_.phase() == Strum::Phase::Choice) return take(), true;
        return Table::shortcut(k);
    }
    void take() {
        won_ = game_.pot(staked_);
        game_.take();
        pay(won_), focus_.clear();
        sound("games/dicegame/win");
    }
    void play(int n) {
        using Hit = Strum::Hit;
        const int right = game_.next();
        const Hit h = game_.play(n);
        if (h == Hit::None) return;
        last_ = n, struck_ = 0.2f;
        if (h == Hit::Wrong) return right_ = right, focus_.clear(), sound(sounds_.miss), sound("games/dicegame/lose");
        sound(sounds_.notes[size_t(n)]);
        if (h != Hit::RoundOver) return;
        focus_.clear(), sound(sounds_.round), deed("table/strum");
        if (game_.phase() == Strum::Phase::Won) won_ = game_.pot(staked_), pay(won_), deed("RAGE_STAT_MINIGAME_TWITCH_HARDEST_SONG_COMPLETE");
    }
    void pressed(const std::string& id) override {
        if (id == "less") change(-1);
        else if (id == "more") change(1);
        else if (id == "begin" && onBets() && placeBet()) game_.start(rng_), slow_ = false, focus_.clear();
        else if (id.size() == 6 && id.compare(0, 5, "note ") == 0) play(id[5] - '0');
        else if (id == "ride") game_.ride(rng_), focus_.clear(), sound(kSelectSound);
        else if (id == "take") take();
    }

private:
    Strum game_;
    StrumSounds sounds_;
    int64_t won_ = 0;
    int last_ = -1, right_ = 0;
    float struck_ = 0;  // seconds that the note just played is still to be seen
    bool slow_ = false;
};

}  // namespace

std::unique_ptr<Screen> makeShopScreen(DeclLibrary& decls, const JobLog& jobs, const Merchant& m, const Purse& purse, TextSource text, const std::string& name) {
    return std::make_unique<ShopScreen>(decls, jobs, m, purse, std::move(text), name);
}
std::unique_ptr<Screen> makeWorkScreen(DeclLibrary& decls, const Purse& purse, TextSource text, Uses uses) {
    return std::make_unique<WorkScreen>(decls, purse, std::move(text), std::move(uses));
}

TableRules readTable(const Field& f) {
    TableRules r;
    r.step = int(clampf(float(f.number("betIncrement", r.step)), 1, 1000));
    r.limit = int(clampf(float(f.number("tableLimit", r.limit)), float(r.step), 10000));
    // Taken as marks on one line of time: they leave the hand at the first and lie still at the second. As lengths one after
    // the other a roll would take six seconds.
    const double thrown = f.number("timeToWaitBeforeRolling"), still = f.number("timeToRoll");
    if (thrown > 0 && still > thrown && still < 20000) r.shake = float(thrown) / 1000, r.roll = float(still - thrown) / 1000;
    r.shakeSound = f.text("shakeSound");
    r.count = f.text("countdownSound"), r.go = f.text("goSound"), r.cry = f.text("stabReactionSound");
    if (!r.count.empty()) r.lost = f.text("loseSound", r.lost);
    return r;
}
std::unique_ptr<Screen> makeDiceScreen(const Purse& purse, TableRules rules, uint32_t seed) { return std::make_unique<DiceScreen>(purse, rules, seed); }
std::unique_ptr<Screen> makeFilletScreen(const Purse& purse, TableRules rules, uint32_t seed) { return std::make_unique<FilletScreen>(purse, rules, seed); }
StrumSounds readStrum(const Field& f) {
    StrumSounds s;
    const std::vector<std::string> notes = f.names("notes");
    for (size_t i = 0; i < s.notes.size(); ++i) s.notes[i] = i < notes.size() ? notes[i] : "gui/menu/shared/menu_item_scroll";
    s.miss = f.text("miss"), s.round = f.text("roundCompleteSound");
    return s;
}
std::unique_ptr<Screen> makeStrumScreen(const Purse& purse, TableRules rules, StrumSounds sounds, uint32_t seed) { return std::make_unique<StrumScreen>(purse, rules, std::move(sounds), seed); }

}  // namespace rage::game
