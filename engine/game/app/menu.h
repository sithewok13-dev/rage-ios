// The menu of the app: the pause menu, and before that the one it starts with. This is what it holds and how one moves
// through it, by touch or by controller; how it looks is up to the platform. See menu_layout.h for where things are.
//
//   menu.open(facts, settings);
//   command = menu.press(row) or menu.key(key);    // the rest of the menu has already followed
//   facts change: menu.update(facts);
#pragma once
#include <array>
#include <functional>
#include <set>
#include <string>
#include <vector>

#include "engine/game/app/journal.h"
#include "engine/game/app/pad_keys.h"
#include "engine/game/app/pad_names.h"
#include "engine/game/app/questions.h"
#include "engine/game/app/save_slots.h"
#include "engine/game/app/settings.h"

namespace rage::app {

enum class MenuPage : uint8_t {
    Game, Jobs, Map, Things, Settings,           // these have a tab
    Controls, Sound, Picture, Difficulty,        // of the settings
    Slots, Slot, NewGame, NewDifficulty, Levels, TryOut, Help, Touch, Pad, Guide, Works, News, Credits, Achievements, NotHere, Notices,
    Questions, Question, Answered,               // what we ask players: all of it, one, and what was answered to it
    Confirm,
};

// What is asked of the app. The menu stays open unless it says so.
struct MenuCommand {
    enum class Kind : uint8_t {
        None,
        Resume,       // the menu is closed
        Settings,     // some of them have changed
        // These are to close the menu, or to replace it:
        Continue,     // the game in `slot`
        NewGame,      // in `slot`; the difficulty, and whether with the opening, is in the settings
        SaveNow,      // in the slot that is played
        SaveTo,       // `slot`, which is the one that is played from now on
        Delete,       // what is in `slot`
        LastSave, Restart,
        Level,        // `number` in MenuFacts::levels
        TestLevel,
        TryOut,       // `number` in MenuFacts::tryOuts: something to try beside the game
        UseThing,     // `item`
        FollowJob,    // the arrow is to lead to that of `item`; without one it chooses by itself
        Workbench,    // to make things
        RaceAgain, LeaveRace,
        Feedback, Measurements,
        CopyReport,   // what is needed when something is wrong, to be pasted
        CheckFiles,   // look again for the game's files
        CopyVersion,
        NewsRead,     // the page of them was opened
        CopyMore,     // from the game's folder: `notHere`
        Answer,       // facts().answers has changed, and is to be kept
        AnswerWords,  // a line of the player's own is to be added to that of the question `item`
    };
    Kind kind = Kind::None;
    int slot = 0, number = 0;
    int earlier = -1;  // for Continue: not the last save there but this one of SaveSlot::earlier
    int entrance = -1;  // or this one of SaveSlot::entrances
    std::string item;
};

// What the menu is told.
// What took the game out of the player's hands, if it was not the player. The system does not say whether it is a call.
enum class Pause { None, Call, Headphones, Controller };
const char* pauseText(Pause why);  // "" for None

struct MenuFacts {
    bool playing = false;    // something can be resumed
    Pause paused = Pause::None;
    bool mission = false;    // and it is a level that is played, not looked at
    bool campaign = false;   // as part of the story
    bool canSave = false;    // no fight, no fall
    bool justSaved = false;  // says so where one saves
    int savingTo = -1;       // the slot that is being written to at this moment
    int slot = 0;            // of the campaign
    bool story = false;      // the files for the campaign are there
    std::string storyProblem;  // and why it cannot be played from the start
    std::string place;       // the level's name
    SaveSlots slots;
    std::array<std::string, kSaveSlots> slotTitle;   // where, and since when: put together by the app
    std::array<std::string, kSaveSlots> slotDetail;
    std::array<std::vector<std::pair<std::string, std::string>>, kSaveSlots> earlier;  // the same of SaveSlot::earlier
    std::array<std::vector<std::pair<std::string, std::string>>, kSaveSlots> entrances;  // and of SaveSlot::entrances
    std::string levelMap;    // "game/wasteland1/well": the level that is played
    double played = 0;       // seconds, in the game that is played
    int lastSlot = -1;       // that was saved to last
    std::array<std::string, Settings::kDifficulties> difficulties{"Easy", "Normal", "Hard", "Nightmare"};
    std::vector<std::string> levels;
    struct TryOut {
        std::string title, text;
        std::string missing;  // the file without which it cannot be played
    };
    std::vector<TryOut> tryOuts;
    bool trying = false;     // one of them is played; `campaign` is false then
    // What there is of the game, but not on this device. See missingPlaces in menu_facts.h.
    struct Place {
        std::string title, file;
        std::string map;           // "game/wasteland1/well"; empty: no level, but something that levels use
        bool first = false;        // of the first part of the game
        bool partly = false;       // the file is there, but not to its end
        bool wanted = false;       // a job that is under way leads there
        std::string without = {};  // what it is like without it, if that can be played all the same
    };
    std::vector<Place> notHere;
    Journal journal;
    struct Thing {
        std::string item, title, detail, group;
        bool held = false, usable = false;
        std::string use = {};  // what using it does, if it is not to take it in hand
        bool aside = false;    // its group is folded in a full bag
    };
    std::vector<Thing> things;
    bool workbench = false;  // things can be made now
    bool race = false;       // one is being run
    bool map = false;        // there is one of this place
    bool measurements = false;
    bool miles = false;      // are what the region of the device uses
    int displayRate = 60;    // what the display can do
    std::vector<std::string> languages;  // whose voices are there
    bool controller = false; // one is connected
    std::string notice;      // on the first page: that the app ended badly last time; with it a report is offered
    bool reportCopied = false;  // since the menu was opened
    std::vector<std::pair<std::string, std::string>> credits;  // a part and who did it; without the second: a headline
    struct Feat {
        std::string title, text;
        int have = 0, need = 1;
        bool done = false;
    };
    std::vector<Feat> feats;  // the achievements
    std::string help;        // a few lines about files and the log
    std::string device = "iPhone";  // what the player calls it
    std::string version;     // of the app
    bool copied = false;     // that was just copied
    bool news = false;       // the newest of news.h was not read yet
    PadKind pad = PadKind::Xbox;  // of the controller, for the names of its buttons
    bool lessFlashing = false;    // the same, or that alone
    bool lessMotion = false;      // asked for in the settings of the system
    std::vector<std::string> met;  // questions that can be asked, see questionsFor
    Answers answers;
};

struct MenuRow {
    enum class Kind : uint8_t { Heading, Text, Action, Open, Toggle, Slider, Choice, Map };
    Kind kind = Kind::Action;
    std::string title, detail, value;
    float fraction = 0;    // of a slider
    bool on = false;       // a toggle; a tick for others
    std::string onWord = "chosen";  // what the tick means, for those who do not see it
    bool enabled = true;
    bool danger = false, primary = false;
    bool showsGame = false;  // what it changes is seen in the game only: the menu steps aside while it moves

    // What it does, for the menu.
    MenuCommand command;
    MenuPage page = MenuPage::Game;
    int number = 0;
    bool folds = false;    // Open: not another page but the rows below it, which come and go; `on` while they are there
    std::string ask, answer;  // first a question; `answer` is what the button says
    std::function<void(Settings&, int step)> change;      // -1, 1, or 0 for the next one, around
    std::function<void(Settings&, float fraction)> slide;

    bool focusable() const { return kind != Kind::Heading; }
};

class Menu {
public:
    // Opens at the first page, or at another one with a way back to that.
    void open(MenuFacts facts, const Settings& settings, MenuPage at = MenuPage::Game);
    void close() { open_ = false; }
    bool isOpen() const { return open_; }
    void update(MenuFacts facts);

    const std::string& title() const { return title_; }
    MenuPage page() const { return stack_.empty() ? MenuPage::Game : stack_.back().page; }
    const std::vector<MenuRow>& rows() const { return rows_; }
    int focus() const { return stack_.empty() ? -1 : stack_.back().focus; }
    bool canGoBack() const { return stack_.size() > 1; }
    const std::vector<MenuPage>& tabs() const { return tabs_; }
    int tab() const;  // that is open
    static const char* tabTitle(MenuPage page);
    static const char* tabSymbol(MenuPage page);  // names of system symbols
    const Settings& settings() const { return settings_; }
    const MenuFacts& facts() const { return facts_; }

    MenuCommand press(int row);                // a tap, or the button for "yes"
    MenuCommand slide(int row, float fraction);
    MenuCommand step(int row, int by);         // one to the left or right
    void pickTab(int tab);
    MenuCommand back();                        // leaves the menu from its first page, if there is something to resume
    MenuCommand key(MenuKey key);

private:
    struct Place {
        MenuPage page;
        int number = 0;
        int focus = 0;
        std::string on = {};  // what the focus was on, when the rows may be others the next time: see nameOf
    };
    void go(MenuPage page, int number = 0);
    void build();
    MenuCommand changed();
    MenuCommand resume();
    void moveFocus(int by);
    bool fold(const std::string& title, size_t rows);  // a row for them; whether they are to be shown
    std::vector<MenuRow> goOn(MenuRow row, int slot) const;
    MenuRow entranceRow(int slot, size_t which) const;
    bool asks(size_t question) const;       // it can be asked, and was not answered
    MenuRow report() const;
    MenuRow nextQuestion(size_t after) const;

    bool open_ = false;
    MenuFacts facts_;
    Settings settings_;
    std::vector<MenuPage> tabs_;
    std::vector<Place> stack_;
    std::string title_;
    std::vector<MenuRow> rows_;
    std::set<std::string> unfolded_;
    MenuRow asked_;  // what the question is about
};

}  // namespace rage::app
