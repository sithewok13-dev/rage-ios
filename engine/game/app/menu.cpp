#include "engine/game/app/menu.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "engine/formats/game_files.h"
#include "engine/game/app/app_name.h"
#include "engine/game/app/feedback.h"
#include "engine/game/app/first_start.h"
#include "engine/game/app/guide.h"
#include "engine/game/app/news.h"
#include "engine/game/app/notices.h"

namespace rage::app {
namespace {

using Kind = MenuRow::Kind;
using Do = MenuCommand::Kind;

MenuRow row(Kind kind, std::string title, std::string detail = {}) {
    MenuRow r;
    r.kind = kind, r.title = std::move(title), r.detail = std::move(detail);
    return r;
}
MenuRow heading(std::string title) { return row(Kind::Heading, std::move(title)); }
MenuRow text(std::string title, std::string detail = {}) { return row(Kind::Text, std::move(title), std::move(detail)); }
MenuRow action(std::string title, Do what, std::string detail = {}) {
    MenuRow r = row(Kind::Action, std::move(title), std::move(detail));
    r.command.kind = what;
    return r;
}
MenuRow opens(std::string title, MenuPage page, std::string value = {}, int number = 0) {
    MenuRow r = row(Kind::Open, std::move(title));
    r.page = page, r.number = number, r.value = std::move(value);
    return r;
}
MenuRow toggle(std::string title, bool on, std::function<void(Settings&, bool)> set, std::string detail = {}) {
    MenuRow r = row(Kind::Toggle, std::move(title), std::move(detail));
    r.on = on, r.value = on ? "On" : "Off";
    r.change = [on, set](Settings& s, int step) { set(s, step == 0 ? !on : step > 0); };
    return r;
}
// In steps of `by` from low to high, shown as a percentage.
MenuRow slider(std::string title, float value, float low, float high, float by, std::function<void(Settings&, float)> set, std::string detail = {}) {
    MenuRow r = row(Kind::Slider, std::move(title), std::move(detail));
    r.fraction = clampf((value - low) / (high - low), 0, 1);
    r.value = std::to_string(int(std::lround(value * 100))) + "%";
    r.change = [=](Settings& s, int step) { set(s, clampf(std::round(value / by + float(step)) * by, low, high)); };
    r.slide = [=](Settings& s, float f) { set(s, clampf(std::round((low + (high - low) * clampf(f, 0, 1)) / by) * by, low, high)); };
    return r;
}
// With what is usual in the middle: each half goes to its own end.
MenuRow around(MenuRow r, float value, float low, float usual, float high, float by, std::function<void(Settings&, float)> set) {
    r.fraction = clampf(value < usual ? 0.5f * (value - low) / (usual - low) : 0.5f + 0.5f * (value - usual) / (high - usual), 0, 1);
    r.slide = [=](Settings& s, float f) {
        f = clampf(f, 0, 1);
        const float v = f < 0.5f ? low + (usual - low) * 2 * f : usual + (high - usual) * (2 * f - 1);
        set(s, clampf(std::round(v / by) * by, low, high));
    };
    return r;
}
MenuRow choice(std::string title, const std::vector<std::string>& names, int at, std::function<void(Settings&, int)> set, std::string detail = {}) {
    MenuRow r = row(Kind::Choice, std::move(title), std::move(detail));
    const int n = int(names.size());
    at = std::clamp(at, 0, n - 1);
    r.value = names[size_t(at)];
    // A touch goes round; a direction stops at the end.
    r.change = [=](Settings& s, int step) { set(s, step == 0 ? (at + 1) % n : std::clamp(at + step, 0, n - 1)); };
    return r;
}

std::string slotName(int slot) { return "Slot " + std::to_string(slot + 1); }

}  // namespace

const char* Menu::tabTitle(MenuPage page) {
    switch (page) {
    case MenuPage::Jobs: return "Jobs";
    case MenuPage::Map: return "Map";
    case MenuPage::Things: return "Inventory";
    case MenuPage::Settings: return "Settings";
    default: return "Game";
    }
}

const char* Menu::tabSymbol(MenuPage page) {
    switch (page) {
    case MenuPage::Jobs: return "list.bullet.rectangle";
    case MenuPage::Map: return "map.fill";
    case MenuPage::Things: return "bag.fill";
    case MenuPage::Settings: return "slider.horizontal.3";
    default: return "gamecontroller.fill";
    }
}

void Menu::open(MenuFacts facts, const Settings& settings, MenuPage at) {
    facts_ = std::move(facts);
    settings_ = settings;
    open_ = true;
    unfolded_.clear();
    tabs_.assign(1, MenuPage::Game);
    if (facts_.mission) tabs_.insert(tabs_.end(), {MenuPage::Jobs, MenuPage::Map, MenuPage::Things});
    tabs_.push_back(MenuPage::Settings);
    const bool tab = std::find(tabs_.begin(), tabs_.end(), at) != tabs_.end();
    stack_.clear();
    go(tab ? at : MenuPage::Game);
    if (!tab && at > MenuPage::Settings) go(at);
}

// To know a row again after others came or went.
static std::string nameOf(const MenuRow& r) {
    return r.title + "\n" + std::to_string(int(r.page)) + " " + std::to_string(r.number) + " " + std::to_string(int(r.command.kind)) + " " + std::to_string(r.command.slot) + " " + std::to_string(r.command.number) + " " + r.command.item;
}

void Menu::update(MenuFacts facts) {
    facts_ = std::move(facts);
    if (!open_) return;
    if (const int i = focus(); i >= 0 && i < int(rows_.size())) stack_.back().on = nameOf(rows_[size_t(i)]);
    build();
}

int Menu::tab() const {
    if (stack_.empty()) return 0;
    const auto it = std::find(tabs_.begin(), tabs_.end(), stack_.front().page);
    return it == tabs_.end() ? 0 : int(it - tabs_.begin());
}

void Menu::go(MenuPage page, int number) {
    stack_.push_back({page, number, -1});
    build();
}

// Back to where the player came into a level, with a question that says what it costs.
MenuRow Menu::entranceRow(int slot, size_t which) const {
    const SaveSlot& s = facts_.slots[size_t(slot)].entrances[which];
    const auto& said = facts_.entrances[size_t(slot)][which];
    MenuRow r = action(said.first, MenuCommand::Kind::Continue, said.second);
    r.command.slot = slot, r.command.entrance = int(which), r.enabled = facts_.story;
    r.ask = "Back to where you came into “" + said.first + "”?";
    const double lost = facts_.played - s.info.playSeconds;
    if (facts_.campaign && slot == facts_.slot && lost >= 0) r.ask += "\nWhat you did and picked up since then is undone: " + roughTime(lost) + " of playing time.";
    r.ask += "\nYour last save is kept among the earlier saves.", r.answer = "Go back";
    return r;
}

namespace {
const char* const kFromNewer = "This game was saved by a newer version of the app. This one may not know everything in it, so update the app first if you can.";
}

// `row` goes on with the game of `slot`. If its story is over there is nothing to do in its last save: then it leads to before
// the last mission, and another row to the end. What was the last save is kept among the earlier ones.
std::vector<MenuRow> Menu::goOn(MenuRow row, int slot) const {
    row.command.slot = slot;
    // Only until it has been saved here.
    if (facts_.slots[size_t(slot)].good && facts_.slots[size_t(slot)].newer) {
        row.ask += std::string(row.ask.empty() ? "" : "\n") + kFromNewer;
        if (row.answer.empty()) row.answer = "Play it";
    }
    const WayOn on = wayOn(facts_.slots[size_t(slot)]);
    if (!on.there()) return {row};
    MenuRow end = action("See the end again", MenuCommand::Kind::Continue, slotName(slot) + ": the last room, and the names");
    end.command.slot = slot, end.enabled = row.enabled;
    if (facts_.playing) end.ask = row.ask, end.answer = row.answer;
    row.command.entrance = on.entrance, row.command.earlier = on.earlier;
    const auto& said = on.entrance >= 0 ? facts_.entrances[size_t(slot)] : facts_.earlier[size_t(slot)];
    const size_t n = size_t(on.entrance >= 0 ? on.entrance : on.earlier);
    row.detail = slotName(slot) + ": the story is over. Go on before the last mission" + (n < said.size() ? ": " + said[n].first + ", " + said[n].second : "");
    return {row, end};
}

bool Menu::asks(size_t i) const {
    const std::string& id = questions()[i].id;
    return !facts_.answers.find(id) && std::find(facts_.met.begin(), facts_.met.end(), id) != facts_.met.end();
}

// The next one that is open, or back to the page of them all.
MenuRow Menu::nextQuestion(size_t after) const {
    const size_t n = questions().size();
    for (size_t k = 1; k <= n; ++k)
        if (const size_t i = (after + k) % n; asks(i)) return opens("Next question", MenuPage::Question, {}, int(i));
    return opens("Done", MenuPage::Questions);
}

const char* pauseText(Pause why) {
    switch (why) {
    case Pause::None: return "";
    case Pause::Call: return "Paused: a call, an alarm or Siri";
    case Pause::Headphones: return "Paused: headphones or speaker disconnected";
    case Pause::Controller: return "Paused: controller disconnected";
    }
    return "";
}

// The rows of the page on top, with the focus on one that can have it.
MenuRow Menu::report() const {
    MenuRow r = action("Copy a report", MenuCommand::Kind::CopyReport,
                       facts_.reportCopied ? copiedText()
                                           : std::string("App version, device, your place in the game, what you did last and the log, but not who you are"));
    if (facts_.reportCopied) r.value = "Copied";
    return r;
}

bool Menu::fold(const std::string& title, size_t rows) {
    MenuRow r = opens(title, page());
    r.value = std::to_string(rows), r.folds = true, r.on = unfolded_.count(title) > 0, r.onWord = "open";
    rows_.push_back(std::move(r));
    return rows_.back().on;
}

void Menu::build() {
    rows_.clear();
    const Place place = stack_.back();
    const auto add = [this](MenuRow r) { rows_.push_back(std::move(r)); };
    switch (place.page) {
    case MenuPage::Game: {
        title_ = facts_.playing ? (facts_.place.empty() ? "Paused" : facts_.place) : kAppName;
        const int latest = latestSlot(facts_.slots, facts_.lastSlot);
        if (facts_.playing) {
            add(action("Resume", Do::Resume, facts_.paused != Pause::None ? pauseText(facts_.paused) : facts_.journal.next.empty() ? "" : "Next: " + facts_.journal.next));
            rows_.back().primary = true;
        } else if (latest >= 0 && facts_.story) {
            MenuRow r = action("Continue", Do::Continue, slotName(latest) + ": " + facts_.slotTitle[size_t(latest)] + ", " + facts_.slotDetail[size_t(latest)]);
            r.primary = true;
            if (facts_.slots[size_t(latest)].fromEarlier()) r.detail += ". The last save cannot be used, so this is the one before.";
            for (MenuRow& way : goOn(std::move(r), latest)) add(std::move(way));
        }
        if (facts_.news && !facts_.playing && !news().empty()) {
            add(opens("New in this version", MenuPage::News));
            rows_.back().detail = "The app was updated. Your saved games are still here";
        }
        if (!facts_.notice.empty() && !facts_.playing) add(text(facts_.notice)), add(report());
        if (facts_.race) {
            add(action("Start the race over", Do::RaceAgain));
            add(action("Leave the race", Do::LeaveRace));
            rows_.back().ask = facts_.trying ? "Leave the race?" : "Leave the race?\nYou go back to where you started it.", rows_.back().answer = "Leave";
        }
        if (facts_.campaign) {
            add(action("Save now", Do::SaveNow, facts_.canSave ? "In " + slotName(facts_.slot) + ". The game also saves by itself." : "You cannot save right now, for example in a fight or in the air. Try again when things are quiet."));
            rows_.back().enabled = facts_.canSave;
            if (facts_.savingTo == facts_.slot) rows_.back().value = "Saving";
            else if (facts_.justSaved) rows_.back().value = "Saved";
            add(action("Go back to the last save", Do::LastSave));
            rows_.back().enabled = facts_.slots[size_t(facts_.slot)].good;
            rows_.back().ask = "Go back to the last save?", rows_.back().answer = "Go back";
            const std::vector<SaveSlot>& came = facts_.slots[size_t(facts_.slot)].entrances;
            if (!came.empty() && came[0].good) {
                MenuRow r = entranceRow(facts_.slot, 0);
                r.title = came[0].info.map == facts_.levelMap ? "Stuck? Back to the start of this place" : "Stuck? Back to the place before";
                r.detail = facts_.entrances[size_t(facts_.slot)][0].second;
                add(std::move(r));
            }
            if (!facts_.slots[size_t(facts_.slot)].earlier.empty() || (came.size() > 1 && came[1].good)) {
                add(opens("Go back further", MenuPage::Slot, {}, facts_.slot));
                rows_.back().detail = came.size() > 1 && came[1].good ? "To the place before this one, or to an earlier save" : "If you are stuck: earlier saves of this game";
            }
        } else if (facts_.trying) {
            if (!facts_.race) add(action("Start over", Do::Restart));
            if (latest >= 0 && facts_.story) {
                add(goOn(action("Back to my game", Do::Continue, slotName(latest) + ": " + facts_.slotTitle[size_t(latest)]), latest).front());
            }
        } else if (facts_.mission) {
            add(action("Start over", Do::Restart));
            rows_.back().ask = "Start this place over?", rows_.back().answer = "Start over";
        }
        if (facts_.story) {
            add(opens("New game", MenuPage::NewGame));
            rows_.back().primary = !facts_.playing && latest < 0;
            add(opens("Saved games", MenuPage::Slots));
        }
        if (!facts_.tryOuts.empty()) {
            add(opens("Try something", MenuPage::TryOut));
            rows_.back().detail = "A race, a TV show or a card game. Your saved games stay as they are";
        }
        if (!facts_.levels.empty()) add(opens("Choose a place", MenuPage::Levels)), rows_.back().detail = "Only to look around, outside the story. In the Ghost hideout you can also fight. Your saved games stay as they are";
        if (!facts_.notHere.empty()) {
            const auto wanted = std::find_if(facts_.notHere.begin(), facts_.notHere.end(), [](const MenuFacts::Place& p) { return p.wanted; });
            const auto places = std::count_if(facts_.notHere.begin(), facts_.notHere.end(), [](const MenuFacts::Place& p) { return !p.map.empty(); });
            add(opens("Copy more of the game", MenuPage::NotHere));
            rows_.back().detail = wanted != facts_.notHere.end() ? "Your job leads to a place that is not on this device yet: " + wanted->title
                                  : places == 0                  ? "Some files are not on this device yet"
                                  : places == 1                  ? "One place is not on this device yet"
                                                                 : std::to_string(places) + " places are not on this device yet";
        }
        if (facts_.levels.empty()) {
            add(action("Add your game files", Do::CheckFiles, "Choose the folder, or look for it again"));
            add(opens("Getting started", MenuPage::Guide));
            rows_.back().detail = "What you need and how to get it onto this device";
        }
        if (!facts_.feats.empty()) {
            const auto done = std::count_if(facts_.feats.begin(), facts_.feats.end(), [](const MenuFacts::Feat& f) { return f.done; });
            MenuRow r = opens("Achievements", MenuPage::Achievements);
            r.value = std::to_string(done) + " of " + std::to_string(facts_.feats.size());
            add(std::move(r));
        }
        add(opens("Help", MenuPage::Help));
        if (!facts_.storyProblem.empty()) add(text("Files", facts_.storyProblem));
        break;
    }
    case MenuPage::Jobs: {
        title_ = "Jobs";
        using State = JournalJob::State;
        if (!facts_.journal.next.empty()) add(heading("Next")), add(text(facts_.journal.next));
        bool open = false, done = false;
        for (const JournalJob& j : facts_.journal.jobs) {
            if (j.state != State::Done && !open) open = true, add(heading("Active"));
            if (j.state == State::Done && !done) {  // the last ones, and late in the game there are dozens of them
                done = true;
                if (!fold("Done", size_t(std::count_if(facts_.journal.jobs.begin(), facts_.journal.jobs.end(), [](const JournalJob& o) { return o.state == State::Done; })))) break;
            }
            const bool leads = j.state != State::Done && !j.job.empty();
            add(leads ? action(j.title, Do::FollowJob, j.text) : text(j.title, j.state == State::Done ? "" : j.text));  // what is over is only a list
            if (j.state == State::HandIn) rows_.back().value = "Hand it in";
            if (j.followed && j.state != State::Done) rows_.back().value = "The arrow points there";
            if (leads && !j.picked) rows_.back().command.item = j.job;
            rows_.back().on = j.state == State::Done || j.followed, rows_.back().onWord = j.state == State::Done ? "done" : "";
        }
        if (rows_.empty()) add(text("No jobs yet", "People who need help will offer you jobs."));
        break;
    }
    case MenuPage::Map:
        title_ = "Map";
        if (facts_.map) add(row(Kind::Map, facts_.place));
        else add(text("There is no map of this place", facts_.journal.next));
        break;
    case MenuPage::Things: {
        title_ = "Inventory";
        if (facts_.workbench) add(action("Workbench", Do::Workbench, "Make things from the parts you find"));
        // A full bag: what is only looked at from time to time is folded, what he takes into his hands is not.
        const bool full = facts_.things.size() > 20;
        std::string group;
        bool shown = true;
        for (const MenuFacts::Thing& t : facts_.things) {
            if (t.group != group) {
                group = t.group, shown = true;
                if (full && t.aside) shown = fold(group, size_t(std::count_if(facts_.things.begin(), facts_.things.end(), [&](const MenuFacts::Thing& o) { return o.group == group; })));
                else add(heading(group));
            }
            if (!shown) continue;
            MenuRow r = t.usable ? action(t.title, Do::UseThing, t.use) : text(t.title);
            r.value = t.detail, r.on = t.held, r.onWord = "in your hands", r.command.item = t.item;
            add(std::move(r));
        }
        if (rows_.empty()) add(text("Nothing yet"));
        break;
    }
    case MenuPage::Settings:
        title_ = "Settings";
        add(opens("Controls", MenuPage::Controls));
        add(opens("Sound and text", MenuPage::Sound));
        add(opens("Graphics", MenuPage::Picture));
        add(opens("Difficulty", MenuPage::Difficulty, facts_.difficulties[size_t(std::clamp(settings_.difficulty, 0, 3))]));
        {
            // For somebody who no longer knows what they changed. What belongs to the game rather than to the app stays.
            const auto usual = [](const Settings& s) {
                Settings u;
                u.difficulty = s.difficulty, u.help = s.help, u.opening = s.opening, u.language = s.language;
                return u;
            };
            MenuRow r = action("Reset all settings", Do::Settings, "Back to how they were at first. The difficulty and the game language stay");
            r.change = [usual](Settings& s, int) { s = usual(s); };
            r.enabled = settings_ != usual(settings_);
            r.ask = "Reset all settings?\nControls, sound and graphics go back to how they were at first. Your saved games stay as they are.", r.answer = "Reset";
            add(std::move(r));
        }
        break;
    case MenuPage::Controls: {
        title_ = "Controls";
        const auto speed = [&](const char* name, float Settings::*what, const char* detail) {
            add(slider(name, settings_.*what, Settings::kSlowest, Settings::kFastest, 0.05f, [what](Settings& s, float v) { s.*what = v; }, detail));
        };
        speed("Look speed", &Settings::touchSpeed, "By touch");
        speed("Controller look speed", &Settings::stickSpeed, "With the right stick");
        speed("Speed while aiming", &Settings::aimSpeed, "Compared with look speed");
        add(toggle("Invert up and down", settings_.invertLook, [](Settings& s, bool on) { s.invertLook = on; }));
        add(choice("Aim assist", {"Off", "Slight", "Normal", "Strong"}, int(settings_.assist), [](Settings& s, int i) { s.assist = Assist(i); }, "Shots that barely miss still hit"));
        add(toggle("Left-handed", settings_.leftHanded, [](Settings& s, bool on) { s.leftHanded = on; }, "Move with your right thumb. The buttons are on the left"));
        add(slider("Button size", settings_.buttonSize, Settings::kSmallest, Settings::kLargest, 0.05f, [](Settings& s, float v) { s.buttonSize = v; }));
        add(choice("Aiming", {"Default", "Hold", "Tap"}, int(settings_.aim), [](Settings& s, int i) { s.aim = Press(i); }, "Default: tap the button on the screen, hold it on a controller"));
        add(choice("Crouching", {"Tap", "Hold"}, settings_.crouchHolds(), [](Settings& s, int i) { s.crouch = i ? Press::Hold : Press::Usual; }));
        add(toggle("Vibration", settings_.vibration, [](Settings& s, bool on) { s.vibration = on; }, facts_.device == "iPad" ? "Of the controller" : "Of the phone, or of the controller"));
        break;
    }
    case MenuPage::Sound: {
        title_ = "Sound and text";
        const auto volume = [&](const char* name, float Settings::*what) {
            add(slider(name, settings_.*what, 0, 1, 0.05f, [what](Settings& s, float v) { s.*what = v; }));
        };
        volume("Music", &Settings::music);
        volume("Sound effects", &Settings::effects);
        volume("Voices", &Settings::voices);
        volume("Echo", &Settings::echo);
        rows_.back().detail = "In rooms and tunnels";
        add(toggle("Subtitles", settings_.subtitles, [](Settings& s, bool on) { s.subtitles = on; }));
        // Most copies have only one.
        std::vector<int> there;
        std::vector<std::string> names;
        for (size_t i = 0; i < voiceLanguages().size(); ++i)
            if (const std::string& l = voiceLanguages()[i]; std::find(facts_.languages.begin(), facts_.languages.end(), l) != facts_.languages.end()) there.push_back(int(i)), names.push_back(languageName(l));
        if (there.size() > 1) {
            const auto at = std::find(there.begin(), there.end(), settings_.language);
            add(choice("Game language", names, at == there.end() ? 0 : int(at - there.begin()), [there](Settings& s, int i) { s.language = there[size_t(i)]; },
                       "Voices and text. It changes when the next place is loaded. This menu stays in English"));
        }
        add(toggle("Hints", settings_.hints, [](Settings& s, bool on) { s.hints = on; }, "Tells you which button to press when you first need it"));
        static constexpr TextSize kSizes[] = {TextSize::Automatic, TextSize::Normal, TextSize::Large, TextSize::Largest};
        add(choice("Text size", {"Automatic", "Normal", "Large", "Largest"}, int(std::find(std::begin(kSizes), std::end(kSizes), settings_.textSize) - std::begin(kSizes)),
                   [](Settings& s, int i) { s.textSize = kSizes[std::clamp(i, 0, 3)]; }, "Subtitles, hints, messages, and these menus. Automatic: as in the settings of your " + facts_.device));
        add(choice("Speed and distance", {"Automatic", "mph", "km/h"}, int(settings_.units), [](Settings& s, int i) { s.units = Units(i); },
                   std::string("Automatic: ") + (facts_.miles ? "miles" : "kilometers") + ", as in your region"));
        break;
    }
    case MenuPage::Picture: {
        title_ = "Graphics";
        const auto lighter = [](Settings& s, float v) { s.brightness = v; };
        MenuRow light = around(slider("Brightness", settings_.brightness, Settings::kDimmest, Settings::kBrightest, 0.05f, lighter,
                                      "More makes dark places easier to see, in daylight for example. 100% is how the makers of the game set it"),
                               settings_.brightness, Settings::kDimmest, 1, Settings::kBrightest, 0.05f, lighter);
        light.showsGame = facts_.playing;
        add(std::move(light));
        std::vector<std::string> rates{"30", "60"};
        std::vector<int> each{30, 60};
        if (facts_.displayRate > 60) rates.push_back("120"), each.push_back(120);
        int at = 0;
        while (at + 1 < int(each.size()) && each[size_t(at)] < settings_.framesPerSecond) ++at;
        add(choice("Frames per second", rates, at, [each](Settings& s, int i) { s.framesPerSecond = each[size_t(i)]; }, "30 saves battery and keeps the device cooler"));
        add(choice("Resolution", {"Automatic", "Full", "High", "Medium", "Low"}, int(settings_.picture), [](Settings& s, int i) { s.picture = Picture(i); },
                   "Automatic: as sharp as your device can do smoothly"));
        add(choice("Visual effects", {"Low", "Medium", "High"}, int(settings_.detail), [](Settings& s, int i) { s.detail = Detail(i); },
                   "Smoke, fire, bullet marks, shadows and colors. Choose Low if the device gets hot"));
        add(toggle("Smoke and fire in the world", settings_.places, [](Settings& s, bool on) { s.places = on; }, "Everything that burns, smokes or drips all the time. Off is faster"));
        add(choice("Skip what walls hide", {"Automatic", "On", "Off"}, int(settings_.walls), [](Settings& s, int i) { s.walls = Walls(i); },
                   "It looks the same. Automatic chooses what is faster on this device"));
        add(slider("Damage effects", settings_.senses, 0, 1, 0.1f, [](Settings& s, float v) { s.senses = v; }, "When you are hurt: red edges, blood, blur and a heartbeat. 0% is fastest"));
        add(toggle("Camera shake", settings_.shaking, [](Settings& s, bool on) { s.shaking = on; }, facts_.lessMotion ? "Only a little, as Reduce Motion is on in the Settings app" : "The picture shakes when something explodes or hits you"));
        add(choice("Reduce flashing", {"Automatic", "On", "Off"}, int(settings_.calm), [](Settings& s, int i) { s.calm = Calm(i); },
                   std::string("Lamps, shots and explosions flash less. Automatic follows Reduce Motion and Dim Flashing Lights in the Settings app: now ") + (facts_.lessFlashing ? "on" : "off")));
        add(toggle("Gore", settings_.gore, [](Settings& s, bool on) { s.gore = on; }, "Explosions and heavy hits tear bodies apart, as in the original. Off: they only fall"));
        add(toggle("Show the frame rate", settings_.showFrameRate, [](Settings& s, bool on) { s.showFrameRate = on; }));
        add(toggle("Fix glass and smoke", settings_.twoPasses, [](Settings& s, bool on) { s.twoPasses = on; },
                   "Turn this on only if glass, light or smoke look wrong. It is slower. After you turn it off, restart the app"));
        break;
    }
    case MenuPage::Difficulty:
    case MenuPage::NewDifficulty: {
        const bool fresh = place.page == MenuPage::NewDifficulty;
        title_ = fresh ? "Choose a difficulty to begin" : "Difficulty";
        // Above them: a tap on one of them begins the game.
        if (fresh) add(toggle("Play the opening", settings_.opening, [](Settings& s, bool on) { s.opening = on; }, "Four minutes. When off, you start at the first settlement."));
        static constexpr const char* kSays[Settings::kDifficulties] = {"For the story. Enemies do little damage.", "Right for a first game. You can change it at any time.",
                                                                       "Hits hurt much more, and enemies shoot more often.", "For experts. Every mistake costs you dearly."};
        for (int i = 0; i < Settings::kDifficulties; ++i) {
            MenuRow r = action(facts_.difficulties[size_t(i)], fresh ? Do::NewGame : Do::Settings);
            r.on = i == settings_.difficulty;
            r.change = [i](Settings& s, int step) { if (step == 0) s.difficulty = i; };
            r.command.slot = place.number;
            r.detail = !fresh && i == 1 ? "Right for a first game." : kSays[i];
            if (fresh && facts_.slots[size_t(place.number)].there) r.ask = "Start a new game in " + slotName(place.number) + "?\nThe game there is kept among the earlier saves.", r.answer = "New game";
            add(std::move(r));
        }
        if (!fresh) add(toggle("Help after many deaths", settings_.help, [](Settings& s, bool on) { s.help = on; }, "After three deaths in a row in the same place you get more ammo and bandages. After five you also take less damage"));
        if (!fresh) add(text("", "Damage changes right away. Enemies change when they next appear."));
        break;
    }
    case MenuPage::Slots:
    case MenuPage::NewGame: {
        const bool fresh = place.page == MenuPage::NewGame;
        title_ = fresh ? "New game: choose a slot" : "Saved games";
        for (int i = 0; i < kSaveSlots; ++i) {
            const SaveSlot& s = facts_.slots[size_t(i)];
            MenuRow r = opens(slotName(i), fresh ? MenuPage::NewDifficulty : MenuPage::Slot, {}, i);
            r.detail = !s.there ? "Empty" : s.good ? facts_.slotTitle[size_t(i)] + ", " + facts_.slotDetail[size_t(i)] : "It cannot be read: " + s.problem;
            if (facts_.campaign && i == facts_.slot) r.value = "Playing";
            if (!fresh && !s.there && !facts_.campaign) r.enabled = false;
            add(std::move(r));
        }
        if (fresh) add(text("", "A slot keeps one game, and it saves by itself. Three people can each have their own."));
        break;
    }
    case MenuPage::Slot: {
        const SaveSlot& s = facts_.slots[size_t(place.number)];
        const bool playing = facts_.campaign && place.number == facts_.slot;
        title_ = slotName(place.number);
        if (s.good) add(text(facts_.slotTitle[size_t(place.number)], facts_.slotDetail[size_t(place.number)]));
        if (s.good && s.newer) add(text("From a newer version of the app", "This one may not know everything in it."));
        if (s.fromEarlier()) add(text("The last save cannot be used: " + s.problem, "This is the one before."));
        else if (!s.there) add(text("Empty"));
        else if (!s.good) add(text("It cannot be read", s.problem));
        MenuRow go = action("Play this one", playing ? Do::LastSave : Do::Continue);
        go.enabled = s.good && facts_.story;
        if (facts_.playing) go.ask = playing ? "Go back to the last save?" : "Leave this game and play the one in " + title_ + "?", go.answer = playing ? "Go back" : "Play it";
        // Not in the middle of it: the way there is among the places below.
        if (playing) go.command.slot = place.number, add(std::move(go));
        else for (MenuRow& way : goOn(std::move(go), place.number)) add(std::move(way));
        if (facts_.campaign) {
            MenuRow save = action("Save the game here", playing ? Do::SaveNow : Do::SaveTo, facts_.canSave ? "" : "You cannot save right now, for example in a fight or in the air. Try again when things are quiet.");
            save.command.slot = place.number, save.enabled = facts_.canSave;
            if (facts_.savingTo == place.number) save.value = "Saving";
            else if (facts_.justSaved && playing) save.value = "Saved";
            if (s.there && !playing) save.ask = "Save over the game in " + title_ + "?", save.answer = "Save";
            add(std::move(save));
        }
        MenuRow erase = action("Delete", Do::Delete, playing ? "Not while you play it." : "");
        erase.command.slot = place.number, erase.enabled = s.there && !playing, erase.danger = true;
        erase.ask = "Delete the game in " + title_ + (s.earlier.empty() ? "?" : " and its earlier saves?"), erase.answer = "Delete";
        bool came = false;
        for (size_t i = 0; i < s.entrances.size(); ++i) {
            if (!s.entrances[i].good) continue;
            if (!came) came = true, add(heading("Places you entered"));
            add(entranceRow(place.number, i));
        }
        const auto& earlier = facts_.earlier[size_t(place.number)];
        if (!earlier.empty()) add(heading("Earlier saves"));
        for (size_t i = 0; i < earlier.size(); ++i) {
            MenuRow r = action(earlier[i].first, Do::Continue, earlier[i].second);
            r.command.slot = place.number, r.command.earlier = int(i), r.enabled = facts_.story;
            r.ask = "Go back to this save?\nYour last save is kept among the earlier saves.", r.answer = "Go back";
            add(std::move(r));
        }
        add(std::move(erase));
        break;
    }
    case MenuPage::Levels: {
        title_ = "Places";
        for (size_t i = 0; i < facts_.levels.size(); ++i) {
            const bool away = std::any_of(facts_.notHere.begin(), facts_.notHere.end(), [&](const MenuFacts::Place& p) { return !p.map.empty() && p.title == facts_.levels[i]; });
            add(action(facts_.levels[i], Do::Level, away ? "Not fully on this device yet: it will look gray" : ""));
            rows_.back().command.number = int(i);
        }
        add(action("Test level (built in)", Do::TestLevel));
        break;
    }
    case MenuPage::TryOut:
        title_ = "Try something";
        for (size_t i = 0; i < facts_.tryOuts.size(); ++i) {
            const MenuFacts::TryOut& t = facts_.tryOuts[i];
            add(action(t.title, Do::TryOut, t.missing.empty() ? t.text : "Not on this device yet. Choose “Copy more of the game” in the menu. Its file is " + t.missing));
            rows_.back().command.number = int(i), rows_.back().enabled = t.missing.empty();
            // What cannot be saved now would be lost.
            if (facts_.campaign && !facts_.canSave) rows_.back().ask = "Leave your game?\nIt cannot be saved right now. You can go back to its last save.", rows_.back().answer = "Leave";
        }
        add(text("", facts_.campaign && !facts_.canSave ? "Your game cannot be saved right now. Try again when things are quiet. Nothing that happens here is saved." : facts_.campaign ? "Your game is saved first. Nothing that happens here is saved. To return, choose “Back to my game” in the menu." : "Nothing that happens here is saved. Your saved games stay as they are."));
        break;
    case MenuPage::NotHere: {
        title_ = "Not on this device yet";
        const bool now = !facts_.campaign || facts_.canSave;
        add(action("Choose the game's folder", Do::CopyMore, now ? "On the drive or the computer, or the folder with the zip. Only what is missing is copied. Your saved games stay" : "Not now: your game cannot be saved. Try again when things are quiet"));
        rows_.back().enabled = now, rows_.back().primary = now;
        add(text("", "To copy by hand, open the Files app, then " + appFolder(facts_.device) + ", then the game's folder. Put the files in the same places as on the computer. A zip goes next to that folder: the app unpacks it."));
        const auto group = [&](const char* name, const auto& is) {
            bool any = false;
            for (const MenuFacts::Place& p : facts_.notHere) {
                if (!is(p)) continue;
                if (!any) any = true, add(heading(name));
                add(text(p.title, (p.without.empty() ? "" : p.without + "\n") + p.file + (p.partly ? "\nOnly part of this file is here. Copy it again" : "")));
            }
        };
        group("Your job leads there", [](const MenuFacts::Place& p) { return p.wanted; });
        group("The first part of the game", [](const MenuFacts::Place& p) { return !p.wanted && !p.map.empty() && p.first; });
        group("The rest of the game", [](const MenuFacts::Place& p) { return !p.wanted && !p.map.empty() && !p.first; });
        group("Not needed, but better with them", [](const MenuFacts::Place& p) { return !p.wanted && p.map.empty(); });
        break;
    }
    case MenuPage::Achievements: {
        title_ = "Achievements";
        const auto row = [&](const MenuFacts::Feat& f) {
            MenuRow r = text(f.title, f.text);
            r.on = f.done, r.onWord = "done";
            if (!f.done && f.need > 1) r.value = std::to_string(f.have) + " of " + std::to_string(f.need);
            add(std::move(r));
        };
        for (const bool done : {true, false}) {
            bool any = false;
            for (const MenuFacts::Feat& f : facts_.feats) {
                if (f.done != done) continue;
                if (!any) add(heading(done ? "Done" : "Not done yet")), any = true;
                row(f);
            }
        }
        break;
    }
    case MenuPage::Credits:
        title_ = "Credits";
        for (const auto& [what, who] : facts_.credits)
            if (who.empty()) add(heading(what));
            else add(text(what, who));
        break;
    case MenuPage::Guide:
    case MenuPage::Works:
        title_ = page() == MenuPage::Works ? "What works so far" : "Getting started";
        for (const GuidePart& p : page() == MenuPage::Works ? whatWorks() : gettingStarted(facts_.device))
            if (p.text.empty()) add(heading(p.title));
            else add(text(p.title, forHand(p.text, settings_.leftHanded)));
        break;
    case MenuPage::Notices:
        title_ = "Notices";
        for (const GuidePart& p : notices()) add(p.text.empty() ? heading(p.title) : text(p.text));
        break;
    case MenuPage::News:
        title_ = "New in this version";
        for (const News& n : news()) {
            add(heading(n.build ? "Version " + std::to_string(n.build) + ", " + n.date : "This version, " + n.date));
            for (const std::string& line : n.lines) add(text(line));
        }
        break;
    case MenuPage::Help: {
        title_ = "Help";
        if (!facts_.version.empty()) add(action(facts_.version, Do::CopyVersion, facts_.copied ? "Copied" : "Copy it"));
        add(opens("Buttons on the screen", MenuPage::Touch));
        add(opens("Buttons on a controller", MenuPage::Pad));
        add(heading("Something is wrong?"));
        {
            std::string three;
            for (const std::string& q : reportQuestions()) three += (three.empty() ? "" : " ") + q;
            add(text("Tell us in your own words", three));
        }
        add(report());
        add(action("Send a report", Do::Feedback, "The same as a file, with a few words from you. You choose where to send it"));
        add(heading("Good to know"));
        if (!news().empty()) add(opens("New in this version", MenuPage::News));
        add(text("Updating", "Install a new version over this one. Do not delete the app first: that also deletes your saved games and the game files."));
        add(opens("What works so far", MenuPage::Works));
        add(opens("Getting started", MenuPage::Guide));
        if (!facts_.met.empty() || !facts_.answers.empty()) {
            add(opens("Played the original?", MenuPage::Questions));
            rows_.back().detail = "Help us with a few questions";
        }
        MenuRow m = action("Show measurements", Do::Measurements, "For experts: speed and memory, shown over the game");
        m.on = facts_.measurements;
        add(std::move(m));
        add(action("Check the files again", Do::CheckFiles));
        rows_.back().enabled = !facts_.playing;
        if (!facts_.credits.empty()) add(opens("Credits", MenuPage::Credits));
        add(opens("Notices", MenuPage::Notices));
        if (!facts_.help.empty()) add(text("Files", facts_.help));
        add(text("Hot, or the battery runs down fast?", "In the settings, under Graphics: choose 30 frames per second, and Low for “Visual effects”."));
        add(text("Playing with one hand", "One hand is enough. Easy is the best choice for that."));
        break;
    }
    case MenuPage::Touch:
        title_ = "Buttons on the screen";
        add(heading("On foot"));
        add(text(forHand("Left thumb, right thumb", settings_.leftHanded), "Walk, look around. Push the stick all the way forward to run."));
        add(text("Crosshair, magnifying glass", "Fire, aim"));
        add(text("Round arrow, hand", "Reload; use what is in front of you: doors, people, vehicles"));
        add(text("Arrow up, arrow down", "Jump, crouch"));
        add(text("Two arrows", "Next weapon. Hold it to choose one."));
        add(text("Slanted arrow, two round arrows", "Throw, choose what to throw"));
        add(text("First-aid kit, pointing hand", "Bandage, melee attack"));
        add(text("Stack, plus and minus, tools", "Next ammo, look closer while aiming, use the last gadget again"));
        add(text("A mounted gun", "Look around as on foot. If you fire too long it overheats: the ring in the middle turns red, and you have to wait. The hand lets you leave it."));
        add(text("Check mark, cross", "Accept a job that someone offers you, or decline it"));
        add(text("Pause button, bag", "At the top: this menu, your inventory"));
        add(heading("In a vehicle"));
        add(text("The stick", "Forward: drive. Back: brake and reverse. Left and right: steer."));
        add(text("Crosshair, two arrows", "Fire, next weapon, if your vehicle has weapons"));
        add(text("Lightning bolt, exclamation mark, hand", "Boost, handbrake, get out. From the bolt straight to the crosshair: the boost goes on while you fire."));
        add(text("Slanted arrow, two round arrows", "Use the chosen item, such as a mine or a shield; choose another one"));
        add(text("First-aid kit, round arrow in a circle", "Repair, back on the wheels"));
        add(text("A bomb car", "It drives in the same way. The crosshair sets it off."));
        break;
    case MenuPage::Pad: {
        title_ = "Buttons on a controller";
        const auto pad = [&](const char* buttons, const char* what) { add(text(padWords(buttons, facts_.pad), padWords(what, facts_.pad))); };
        add(heading("On foot"));
        pad("Left stick, right stick", "Move, look. Press the left one to run, the right one for a melee attack.");
        pad("[RT], [LT]", "Fire, aim");
        pad("[A], [B], [X], [Y]", "Jump, crouch, reload, use");
        pad("[RB], [LB]", "Next weapon, throw. Hold [RB] to choose a weapon, something to throw or a gadget, with the D-pad or the right stick.");
        pad("D-pad", "Up: bandage. Down: previous weapon. Left: next ammo, or look closer while you aim with a scope. Right: choose what to throw. Right while aiming: use the last gadget again, such as a turret.");
        pad("A mounted gun", "[RT] fires, the right stick looks around. If you fire too long it overheats: the ring in the middle turns red, and you have to wait. [Y] lets you leave it.");
        add(heading("In a vehicle"));
        pad("[RT], [LT]", "Drive; brake and reverse");
        pad("[A], [B] or [X], [Y]", "Boost, handbrake, get out");
        pad("[RB], [LB]", "Fire, next weapon");
        pad("D-pad", "Up: back on the wheels. Down: repair. Left, or press the right stick: use the chosen item, such as a mine or a shield. Right: choose another item.");
        pad("A bomb car", "Drive with the left stick. [A] is its boost, [B] or [X] the handbrake. [RT] sets it off.");
        add(heading("Anywhere"));
        pad("[Menu], [Options]", "This menu, the inventory. In both, [LB] and [RB] switch pages, and the right stick scrolls.");
        pad("[A], [B]", "When someone offers you a job: accept, decline");
        break;
    }
    case MenuPage::Questions: {
        title_ = "Played the original?";
        int open = 0;
        for (size_t i = 0; i < questions().size(); ++i) open += asks(i);
        add(text("Does this play like the RAGE you remember?", "Your answers stay on this device. Nothing is sent by itself: they are added when you choose “Send a report”."));
        if (open > 0) {
            MenuRow r = nextQuestion(questions().size() - 1);
            r.title = facts_.answers.empty() ? "Start" : "Continue", r.primary = true;
            r.detail = open == 1 ? "1 question" : std::to_string(open) + " questions";
            if (size_t(open) + facts_.answers.size() < questions().size()) r.detail += ". More come as you play";
            add(std::move(r));
        } else {
            const bool all = facts_.answers.size() >= questions().size();
            add(text(all ? "That was all. Thank you!" : "Thank you! No more questions for now", all ? "" : "More come as you play."));
        }
        if (facts_.answers.empty()) break;
        add(action("Send a report", Do::Feedback, "It includes your answers, the app version, your device and the log, but not who you are. You choose where to send it"));
        add(heading("Your answers"));
        for (size_t i = 0; i < questions().size(); ++i)
            if (const Answer* a = facts_.answers.find(questions()[i].id)) {
                add(opens(questions()[i].title, MenuPage::Answered, {}, int(i)));
                rows_.back().detail = a->answer + (a->words.empty() ? "" : ". " + a->words);
            }
        MenuRow r = action("Delete my answers", Do::Answer);
        r.danger = true, r.ask = "Delete all your answers?", r.answer = "Delete";
        add(std::move(r));
        break;
    }
    case MenuPage::Question: {
        const size_t which = std::min(size_t(std::max(0, place.number)), questions().size() - 1);
        const Question& q = questions()[which];
        const Answer* a = facts_.answers.find(q.id);
        title_ = q.title;
        add(text(q.ask));
        for (size_t i = 0; i < q.answers.size(); ++i) {
            add(action(q.answers[i], Do::Answer));
            rows_.back().command.item = q.id, rows_.back().command.number = int(i), rows_.back().on = a && a->answer == q.answers[i];
        }
        break;
    }
    case MenuPage::Answered: {
        const size_t which = std::min(size_t(std::max(0, place.number)), questions().size() - 1);
        const Question& q = questions()[which];
        const Answer* a = facts_.answers.find(q.id);
        title_ = q.title;
        add(text(q.ask, a ? "Your answer: " + a->answer + (a->words.empty() ? "" : ". " + a->words) : ""));
        add(nextQuestion(which));
        rows_.back().primary = true;
        add(action(a && !a->words.empty() ? "Change your comment" : "Add a comment, if you like", Do::AnswerWords, q.more));
        rows_.back().command.item = q.id;
        add(opens("Change my answer", MenuPage::Question, {}, int(which)));
        break;
    }
    case MenuPage::Confirm: {
        title_ = "Are you sure?";
        add(text(asked_.ask));
        MenuRow yes = asked_;
        yes.kind = Kind::Action, yes.title = asked_.answer, yes.detail.clear(), yes.value.clear(), yes.ask.clear(), yes.on = false, yes.danger = true, yes.primary = false;
        add(std::move(yes));
        add(action("Cancel", Do::None));
        break;
    }
    }
    // Where it was, or the first that does something.
    int& focus = stack_.back().focus;
    if (const std::string on = std::move(stack_.back().on); !on.empty() && focus >= 0) {
        int same = -1;
        for (int i = 0; i < int(rows_.size()); ++i)
            if (nameOf(rows_[size_t(i)]) == on && (same < 0 || std::abs(i - focus) < std::abs(same - focus))) same = i;
        if (same >= 0) focus = same;
    }
    stack_.back().on.clear();
    focus = std::min(focus, int(rows_.size()) - 1);
    if (focus >= 0 && rows_[size_t(focus)].focusable()) return;
    if (place.page == MenuPage::Confirm) {
        focus = int(rows_.size()) - 1;
        return;
    }
    int first = -1;
    for (int i = 0; i < int(rows_.size()) && focus < 0; ++i) {
        const MenuRow& r = rows_[size_t(i)];
        if (!r.focusable()) continue;
        if (first < 0) first = i;
        // The one that is chosen, where one is.
        if ((place.page == MenuPage::Difficulty || place.page == MenuPage::NewDifficulty) ? r.on && r.kind == Kind::Action : r.enabled && r.kind != Kind::Text) focus = i;
    }
    if (focus < 0 || !rows_[size_t(focus)].focusable()) focus = first;
    // Lists to read start at the top.
    if (place.page == MenuPage::Jobs || place.page == MenuPage::Things) focus = first;
}

MenuCommand Menu::changed() {
    build();
    MenuCommand c;
    c.kind = Do::Settings;
    return c;
}

MenuCommand Menu::resume() {
    MenuCommand c;
    if (!facts_.playing) return c;
    open_ = false;
    c.kind = Do::Resume;
    return c;
}

MenuCommand Menu::press(int i) {
    if (!open_ || i < 0 || i >= int(rows_.size())) return {};
    const MenuRow r = rows_[size_t(i)];
    if (!r.focusable()) return {};
    stack_.back().focus = i, stack_.back().on = nameOf(r);
    if (!r.enabled) return {};
    if (page() == MenuPage::Confirm && r.command.kind == Do::None) {
        stack_.pop_back();
        build();
        return {};
    }
    switch (r.kind) {
    case Kind::Open: {
        MenuCommand c;
        if (r.folds) {
            if (r.on) unfolded_.erase(r.title);
            else unfolded_.insert(r.title);
            build();
            return c;
        }
        if (r.page == MenuPage::News) c.kind = Do::NewsRead;
        // From one question to the next: the way back leads to all of them.
        if (page() == MenuPage::Question || page() == MenuPage::Answered) stack_.pop_back();
        if (r.page == page()) build();
        else go(r.page, r.number);
        return c;
    }
    case Kind::Toggle:
    case Kind::Choice:
        if (!r.change) return {};
        r.change(settings_, 0);
        return changed();
    case Kind::Action: break;
    default: return {};
    }
    if (!r.ask.empty()) {
        asked_ = r;
        go(MenuPage::Confirm);
        return {};
    }
    if (r.change) r.change(settings_, 0);
    if (r.command.kind == Do::Resume) return resume();
    // The question is answered: what it was about is one page down.
    if (page() == MenuPage::Confirm) stack_.pop_back();
    if (r.command.kind == Do::Answer) {
        const int at = stack_.back().number;
        if (page() != MenuPage::Question) facts_.answers = {};
        else {
            const Answer* before = facts_.answers.find(r.command.item);
            facts_.answers.set(r.command.item, {r.title, before ? before->words : "", facts_.version});
            stack_.pop_back();
            return go(MenuPage::Answered, at), r.command;
        }
    }
    build();
    return r.command;
}

MenuCommand Menu::slide(int i, float fraction) {
    if (!open_ || i < 0 || i >= int(rows_.size()) || !rows_[size_t(i)].slide) return {};
    stack_.back().focus = i;
    const Settings before = settings_;
    const auto set = rows_[size_t(i)].slide;
    set(settings_, fraction);
    return settings_ == before ? MenuCommand() : changed();
}

MenuCommand Menu::step(int i, int by) {
    if (!open_ || i < 0 || i >= int(rows_.size())) return {};
    const MenuRow& r = rows_[size_t(i)];
    if (!r.enabled || !r.change || r.kind == Kind::Action) return {};
    const Settings before = settings_;
    const auto change = r.change;
    change(settings_, by);
    return settings_ == before ? MenuCommand() : changed();
}

void Menu::pickTab(int tab) {
    if (!open_ || tab < 0 || tab >= int(tabs_.size())) return;
    if (tab == this->tab() && stack_.size() == 1) return;
    stack_.clear();
    go(tabs_[size_t(tab)]);
}

MenuCommand Menu::back() {
    if (!open_) return {};
    if (stack_.size() > 1) {
        stack_.pop_back();
        build();
        return {};
    }
    return resume();
}

void Menu::moveFocus(int by) {
    const int n = int(rows_.size());
    for (int i = focus() + by; i >= 0 && i < n; i += by)
        if (rows_[size_t(i)].focusable()) {
            stack_.back().focus = i;
            return;
        }
}

MenuCommand Menu::key(MenuKey key) {
    if (!open_) return {};
    const int tabs = int(tabs_.size());
    switch (key) {
    case MenuKey::Up: moveFocus(-1); return {};
    case MenuKey::Down: moveFocus(1); return {};
    case MenuKey::Left: return step(focus(), -1);
    case MenuKey::Right: return step(focus(), 1);
    case MenuKey::Accept: return press(focus());
    case MenuKey::Back: return back();
    case MenuKey::NextTab: pickTab((tab() + 1) % tabs); return {};
    case MenuKey::PreviousTab: pickTab((tab() + tabs - 1) % tabs); return {};
    case MenuKey::Close: return resume();
    }
    return {};
}

}  // namespace rage::app
