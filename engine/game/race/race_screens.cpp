#include "engine/game/race/race_screens.h"

#include <algorithm>
#include <cmath>

#include "engine/game/town/goods.h"

namespace rage::game {
namespace {

using Tone = Widget::Tone;
constexpr const char* kErrorSound = "gui/menu/merchants/purchase_error";
constexpr const char* kFitSound = "ui/tools/item_engineer";
constexpr const char* kSelectSound = "gui/menu/shared/menu_item_select";

std::string certificates(int n) { return std::to_string(n) + (n == 1 ? " certificate" : " certificates"); }

class RaceBoard : public ListScreen {
public:
    RaceBoard(std::vector<RaceEntry> races, int have, TextSource text, std::string name, std::function<std::string(const RaceEntry&)> start)
        : races_(std::move(races)), have_(have), text_(std::move(text)), name_(std::move(name)), start_(std::move(start)) {}

protected:
    std::string title() const override { return name_.empty() ? "Races" : name_ + ": races"; }
    std::string money() const override { return certificates(have_); }
    std::vector<Tab> tabs() const override { return {}; }
    std::string nothing(const std::string&) const override { return "There are no races for you now."; }
    std::vector<Line> lines(const std::string&) override {
        std::vector<Line> out;
        for (const RaceEntry& e : races_) {
            Line l;
            l.id = e.race.name, l.group = clean(text_(e.circuit)), l.title = clean(text_(e.race.kind)), l.detail = clean(text_(e.race.track));
            l.side = e.race.certificates[0] > 0 ? std::to_string(e.race.certificates[0]) : "", l.sideTone = Tone::Accent, l.dim = !e.why.empty();
            out.push_back(std::move(l));
        }
        return out;
    }
    About about(const std::string&, const std::string& line) override {
        About a;
        const RaceEntry* e = entry(line);
        if (!e) return a;
        const RaceDef& r = e->race;
        a.title = clean(text_(r.kind)), a.text = clean(text_(r.description));
        a.facts.push_back({"Track", clean(text_(r.track)), Tone::Plain, ""});
        const std::string far = r.type == RaceDef::Type::Rally ? "first to " + std::to_string(r.points) + " points" : r.laps == 1 ? "one lap" : r.laps == 3 ? "three laps" : std::to_string(r.laps) + " laps";
        if (r.type == RaceDef::Type::TimeTrial && r.par > 0) a.facts.push_back({"Time to beat, " + far, raceTime(r.par), Tone::Plain, ""});
        if (r.opponents > 0) a.facts.push_back({"Against, " + far, std::to_string(r.opponents), Tone::Plain, ""});
        for (int i = 0; i < 3; ++i)
            if (r.certificates[i] > 0) a.facts.push_back({ordinal(i + 1) + " place", certificates(r.certificates[i]), Tone::Good, ""});
        if (!r.ownVehicle) a.facts.push_back({"Vehicle", "From the sponsor", Tone::Plain, ""});
        a.note = !why_.empty() ? why_ : e->why;
        a.actions.push_back({"race", "Race", "A", e->why.empty()});
        return a;
    }
    void act(const std::string&, const std::string& line, const std::string&) override {
        const RaceEntry* e = entry(line);
        if (!e || !e->why.empty()) return sound(kErrorSound);
        why_ = start_(*e);
        if (!why_.empty()) return sound(kErrorSound);
        sound(kSelectSound);
        closed_ = true;
    }
    void focused(const std::string& id) override { why_.clear(), ListScreen::focused(id); }

private:
    const RaceEntry* entry(const std::string& name) const {
        for (const RaceEntry& e : races_)
            if (e.race.name == name) return &e;
        return nullptr;
    }
    std::vector<RaceEntry> races_;
    int have_;
    TextSource text_;
    std::string name_, why_;
    std::function<std::string(const RaceEntry&)> start_;
};

const char* tabOf(const std::string& key) {
    return key == "inventory/keys/jetter" ? "ATV" : key == "inventory/keys/dunebuster" ? "Buggy" : key == "inventory/keys/cuprino" ? "Cuprino" : "Monarch";
}
const char* kindName(CarPart::Kind k) {
    static const char* const names[CarPart::kKinds] = {"Tires", "Suspension", "Boost", "Engine", "Paint", "Armor", "Grill"};
    return names[size_t(k)];
}

class GarageScreen : public ListScreen {
public:
    GarageScreen(DeclLibrary& decls, Story& story, TextSource text, std::function<void()> leave) : decls_(decls), story_(story), text_(std::move(text)), leave_(std::move(leave)), garage_(story) {
        for (const char* key : {"inventory/keys/jetter", "inventory/keys/dunebuster", "inventory/keys/cuprino", "inventory/keys/monarch"})
            if (story.count(key) > 0) keys_.push_back(key);
        tab_ = garage_.car();
        if (std::find(keys_.begin(), keys_.end(), tab_) == keys_.end()) tab_ = keys_.empty() ? "" : keys_.back();  // the best, as if he had not been here
    }

protected:
    std::string title() const override { return "Garage"; }
    std::string money() const override { return certificates(story_.count(kCertificates)); }
    std::vector<Tab> tabs() const override {
        std::vector<Tab> out;
        for (const std::string& k : keys_) out.push_back({k, tabOf(k)});
        return out;
    }
    std::string nothing(const std::string&) const override { return keys_.empty() ? "You have no vehicle for the garage yet." : "Nothing on this vehicle can be changed."; }

    std::vector<Line> lines(const std::string& key) override {
        if (key != read_) read_ = key, parts_ = carParts(decls_, key);
        std::vector<Line> out;
        for (const CarPart& p : parts_) {
            if (!p.standard && story_.count(p.item) <= 0) continue;
            const bool on = fitted(p);
            // Where there is only what came with it there is nothing to do either, but one sees what could be.
            out.push_back({p.item, kindName(p.kind), p.icon, clean(text_(p.name)), p.standard ? "Standard" : "", on ? "Installed" : "", Tone::Good, false});
        }
        // One drives out in what nothing can be fitted to, too: the field goals want the quad.
        if (out.empty() && leave_ && !key.empty()) out.push_back({key, "", icon(key), nameOf(key), "Standard", "", Tone::Good, false});
        return out;
    }
    About about(const std::string& key, const std::string& line) override {
        About a;
        if (line == key) a.picture = icon(key), a.title = nameOf(key), a.text = "Nothing on this vehicle can be changed.";
        for (const CarPart& p : parts_) {
            if (p.item != line) continue;
            a.picture = p.icon, a.title = clean(text_(p.name)), a.text = clean(text_(p.description));
            a.facts.push_back({"Part", kindName(p.kind), Tone::Plain, ""});
            const bool on = fitted(p);
            a.actions.push_back({"fit", on ? "Installed" : p.kind == CarPart::Kind::Paint ? "Paint it" : "Install it", "A", !on});
        }
        if (leave_ && !key.empty()) a.actions.push_back({"leave", "Leave", "X", true});
        return a;
    }
    void act(const std::string& key, const std::string& line, const std::string& action) override {
        if (action == "leave" && leave_) {
            garage_.setCar(key), garage_.keep(story_);
            sound(kSelectSound);
            closed_ = true;
            return leave_();
        }
        for (const CarPart& p : parts_)
            if (p.item == line && !fitted(p)) {
                garage_.fit(key, p), garage_.keep(story_);
                return sound(kFitSound);
            }
        sound(kErrorSound);
    }

private:
    std::string nameOf(const std::string& key) const {
        const Field* k = decls_.find("key", key);
        const std::string name = k ? clean(text_(k->text("edit.displayName"))) : "";
        return name.empty() ? tabOf(key) : name;
    }
    std::string icon(const std::string& key) const {
        const Field* k = decls_.find("key", key);
        return k ? lowerName(k->text("edit.icon")) : "";
    }
    bool fitted(const CarPart& p) const {
        const CarPart* on = garage_.fitted(parts_, read_, p.kind, story_);
        return on && on->item == p.item;
    }
    DeclLibrary& decls_;
    Story& story_;
    TextSource text_;
    std::function<void()> leave_;
    Garage garage_;
    std::vector<std::string> keys_;
    std::string read_;
    std::vector<CarPart> parts_;
};

}  // namespace

std::string clean(std::string s) {
    for (size_t i = 0; (i = s.find("\\n", i)) != std::string::npos;) s.replace(i, 2, " ");
    for (size_t i = 0; (i = s.find('^', i)) != std::string::npos && i + 1 < s.size();) s.erase(i, 2);
    std::replace(s.begin(), s.end(), '\n', ' ');
    return s;
}

void raceTexts(HudState& hud, const std::string& name, const std::string& tip, float running) {
    const HudState::Race& r = hud.race;
    std::string& o = hud.objective;
    if (r.needed > 0) o = std::to_string(r.points) + " of " + std::to_string(r.needed) + " points     best of the others: " + std::to_string(r.most);
    else o = "Lap " + std::to_string(r.lap) + " of " + std::to_string(r.laps);
    if (r.racers > 1) o += "     " + ordinal(r.place) + " of " + std::to_string(r.racers);
    o += "     " + raceTime(r.seconds);
    if (r.par > 0) o += "     to beat: " + raceTime(r.par);
    hud.title.clear(), hud.text.clear();
    if (r.over) hud.title = "Finish";
    else if (r.countdown > 0) hud.title = std::to_string(r.countdown);
    else if (r.wrongWay) hud.title = "Wrong way";
    else if (running >= 0 && running < 1.2f) hud.title = "Go!";
    else if (running < 0) hud.title = name, hud.text = tip;
}

std::string raceTime(float seconds) {
    const int tenths = std::max(0, int(std::floor(seconds * 10 + 1e-3f)));
    char text[32];
    std::snprintf(text, sizeof text, "%d:%02d.%d", tenths / 600, tenths / 10 % 60, tenths % 10);
    return text;
}

std::string ordinal(int n) {
    const int last = n % 10, two = n % 100;
    return std::to_string(n) + (two >= 11 && two <= 13 ? "th" : last == 1 ? "st" : last == 2 ? "nd" : last == 3 ? "rd" : "th");
}

Page ResultScreen::page(const ScreenSize& size) {
    Page p;
    const float edge = 16, top = std::max(size.top, 10.0f), bottom = size.height - std::max(size.bottom, 12.0f);
    const float width = std::min(560.0f, size.width - std::max(size.left, edge) - std::max(size.right, edge)), x = (size.width - width) / 2;
    struct Fact {
        std::string name, value;
        Tone tone = Tone::Plain;
    };
    std::vector<Fact> facts;
    if (r_.trial) {
        facts.push_back({"Your time", raceTime(r_.seconds), r_.place == 1 ? Tone::Good : Tone::Plain});
        if (r_.par > 0) facts.push_back({"Time to beat", raceTime(r_.par), Tone::Plain});
    }
    for (size_t i = 0; i < r_.field.size() && i < 8; ++i)
        facts.push_back({ordinal(int(i) + 1) + "  " + r_.field[i].name, r_.rally ? std::to_string(r_.field[i].points) + " points" : r_.field[i].seconds > 0 ? raceTime(r_.field[i].seconds) : "still racing", r_.field[i].player ? Tone::Accent : Tone::Plain});
    if (r_.bestLap > 0) facts.push_back({"Best lap", raceTime(r_.bestLap), Tone::Plain});
    if (r_.certificates > 0) facts.push_back({"Certificates won", std::to_string(r_.certificates) + ", you have " + std::to_string(r_.haveCertificates), Tone::Good});
    for (const std::string& prize : r_.prizes) facts.push_back({"Prize", clean(prize), Tone::Good});
    const float head = 76, line = std::min(26.0f, (bottom - top - head - 48 - 40) / float(std::max<size_t>(1, facts.size())));
    const float height = head + line * float(facts.size()) + 14 + 48 + 14, y = std::max(top, (size.height - height) / 2);
    Widget card;
    card.kind = Widget::Kind::Card, card.id = "card", card.at = {x, y, width, height};
    p.widgets.push_back(card);
    const float in = 18, left = x + in, w = width - 2 * in;
    const bool counts = r_.place >= 1 && r_.place <= 3;
    const std::string title = r_.place == 1 ? "You won" : r_.trial && !counts ? "Too slow" : ordinal(r_.place) + " place";
    p.widgets.push_back(textAt("title", {left, y + 12, w, 32}, title, 26, 2, r_.place == 1 ? Tone::Good : counts ? Tone::Accent : Tone::Bad));
    p.widgets.push_back(textAt("track", {left, y + 44, w, 22}, clean(r_.kind) + (r_.track.empty() ? "" : ", " + clean(r_.track)), 15, 0, Tone::Dim));
    for (size_t i = 0; i < facts.size(); ++i) {
        const float at = y + head + line * float(i);
        const std::string id = "fact " + std::to_string(i);
        p.widgets.push_back(textAt(id, {left, at, w * 0.6f, line}, facts[i].name, 15, facts[i].tone == Tone::Accent ? 1 : 0, facts[i].tone == Tone::Accent ? Tone::Accent : Tone::Plain));
        p.widgets.push_back(textAt(id + " value", {left + w * 0.6f, at, w * 0.4f, line}, facts[i].value, 15, 1, facts[i].tone, 1));
    }
    const float buttons = y + height - 14 - 48;
    p.widgets.push_back(buttonAt("go", {left + w * 0.42f + 5, buttons, w * 0.58f - 5, 48}, "Go back", "A"));
    p.widgets.push_back(buttonAt("again", {left, buttons, w * 0.42f - 5, 48}, "Race again", "X", true, Tone::Dim));
    return finish(std::move(p), "go");
}

void ResultScreen::pressed(const std::string& id) {
    if (id != "go" && id != "again") return;
    again_ = id == "again";
    sound(kSelectSound);
    closed_ = true;
}

bool ResultScreen::shortcut(PadKey key) {
    if (key != PadKey::X) return false;
    pressed("again");
    return true;
}

std::unique_ptr<Screen> makeRaceBoard(std::vector<RaceEntry> races, int certificates, TextSource text, const std::string& name, std::function<std::string(const RaceEntry&)> start) {
    return std::make_unique<RaceBoard>(std::move(races), certificates, std::move(text), name, std::move(start));
}

std::unique_ptr<Screen> makeGarageScreen(DeclLibrary& decls, Story& story, TextSource text, std::function<void()> leave) {
    return std::make_unique<GarageScreen>(decls, story, std::move(text), std::move(leave));
}

}  // namespace rage::game
