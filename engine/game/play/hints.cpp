#include "engine/game/play/hints.h"

#include <algorithm>
#include <deque>
#include <map>
#include <set>

#include "engine/game/play/part.h"
#include "engine/game/play/deeds.h"
#include "engine/game/race/race_defs.h"
#include "engine/game/race/race_part.h"
#include "engine/game/story/story.h"
#include "engine/game/town/crafting.h"
#include "engine/game/town/goods.h"
#include "engine/game/town/town_part.h"

namespace rage::game {
namespace {

constexpr float kDt = 1.0f / kTicksPerSecond;
constexpr float kReads = 1.5f;     // seconds that one stays although the player does it already
constexpr float kPause = 0.6f;     // between two
constexpr float kStale = 40;       // one that waited so long for its moment is no longer of use
constexpr float kSeen = 3, kShort = 60, kPerSecond = 40;  // it counts as seen after so many seconds, longer by its letters beyond so many, at so many a second
constexpr int kTries = 3;          // so often it comes at most until then
constexpr const char* kUnread = "hints unread";  // in Story::extras: which of the levels' hints were cut short or wait for a quiet moment, and how often they came
constexpr float kSimple = 12;      // the longest for one line about a button
constexpr float kNoFight = 2;      // so long nobody has been after him: a quiet moment
constexpr float kHurt = 0.5f;      // of the full health: time to speak of bandages
constexpr const char* kSaveHint = "wl1/ghost/save";  // the data's says to save early and often
constexpr const char* kBandageHint = "new/fps/bandage", *kReloadHint = "new/fps/reload", *kRaceHint = "new/veh/race/boost";
// One of ours: nearly all the rounds in the Authority's prison are for a gun that nobody has to have by then.
constexpr const char *kPrisonHint = "own/prison_rounds", *kPrisonJob = "jobs/wasteland1/wellspring/rescuetheresistanceleader", *kPrisonGun = "weapon/regimemachinegun";
// Before the fight in the vault, which is as hard: a sentry bot, for who has one or can make one and has not used any for so many minutes of play.
constexpr const char *kBotHint = "own/plaza_bots", *kBotJob = "jobs/wasteland2/subwaytown/raidthegearheadvault", *kBot = "deployable/sentrybot", *kBotWasOut = "hint/bot_was_out";
constexpr int kBotsLately = 60;  // guess
// And who comes back to a town with many of them and still without it: early, so that he can save up for it: once, and once more when he has the money.
constexpr const char *kIdleHint = "own/idle_rounds", *kIdleCanBuy = "own/idle_rounds_money";
constexpr int kIdleRounds = 100;  // guess
// Who has fallen a few times in the prison: what stops its turrets is made from a plan that lies there.
constexpr const char *kStunHint = "own/prison_emp", *kPrison = "game/wasteland1/prison", *kStun = "throwable/grenade/emp";
// Another: how to get at who has a shield on his arm. Once when the player keeps shooting at it, once when he falls again and again.
constexpr const char *kShieldHint = "own/shield", *kShieldAgain = "own/shield_again";
// And one for who lost the show and stands before it with hardly a round: the arrow only leads back in.
constexpr const char *kShowHint = "own/show_rounds", *kShowHall = "game/wasteland1/bash_tv_entrance";
constexpr const char* kShowJobs[] = {"jobs/wasteland1/wellspring/mutantcontest1", "jobs/wasteland1/wellspring/mutantcontest2"};
// A great enemy is there, his launcher is empty and the machine that fills it is not looked at.
constexpr const char *kRocketHint = "own/new_rockets", *kLauncher = "weapon/regimerocketlauncher";
constexpr float kDry = 20;
// Where a job leads to there is no shop. Who sets out with few bandages, or little ammo, hears of it:
// before the long fights while he is still where a shop is, else when he comes out into the open or to the place itself.
constexpr const char* kBandages = "inventory/health/bandages";
constexpr const char *kLockHint = "lock_grinder", *kGrinder = "inventory/lockgrinder";  // the data speaks of a menu that is called something else here
constexpr const char* kSuppliesHint = "own/few_bandages/";
constexpr struct {
    const char *job, *town;
} kLongFights[] = {
    {"jobs/wasteland1/wellspring/retrieveresearchdata", "game/wasteland1/wellspring"},
    {"jobs/wasteland1/wellspring/rescuetheresistanceleader", "game/wasteland1/wellspring"},
    {"jobs/wasteland2/subwaytown/stopthemutantexpansion", "game/wasteland2/subway_town"},
    {"jobs/wasteland2/subwaytown/raidthegearheadvault", "game/wasteland2/subway_town"},
    {"jobs/wasteland2/subwaytown/infiltratethepowerplant", "game/wasteland2/subway_town"},
};
constexpr int kFewBandages = 3;           // guess
constexpr float kClipsEach = 5, kClipsInAll = 20;  // guess: below so many for every gun, but no more than that, he has little ammo
constexpr int kClip = 5;                  // at least: a crossbow holds one bolt
constexpr int kArrives = 2, kUnderWay = 40;  // seconds in a level between which he is told
// For the first job there is no need of a shop: all that he needs lies on a table. The goal is content with the gun.
constexpr const char *kFirstJob = "jobs/wasteland1/hagar/quell_bandit_threat", *kTableHint = "own/table", *kOnTable[] = {"dan_sixpack_1", "dan_sixpack_2", "dan_sixpack_3", "prop_health_bandages_dan_2"};
constexpr float kFromTable = 300, kStillNear = 3000;
// Some jobs go away for good with the story, and nobody says so. Told are those that pay with a weapon or a recipe, in this order.
constexpr const char* kLastCall = "own/last_call/";
constexpr const char* kLabCard = "inventory/collectorcard/regime_mutant";
constexpr const char* kLetter = "jobs/wasteland1/hagar/dans_message";
constexpr struct {
    const char *job, *pay, *what, *pays;
} kEnds[] = {
    {"jobs/wasteland1/outrigger/repair_radio_tower", "weapon/regimeshotgun", "repair the radio tower", "shotgun"},
    {"jobs/wasteland1/outrigger/signaling_the_guard_tower", "inventory/recipes/adrenaline_health_pack", "signal the guard tower", "recipe"},
};
// Who says yes to the flight to the second town is on it, and when he is back the rival in the first has no race for him
// any more. No shop has what that brings. So he hears of it when he has what the one who offers the flight waits for.
constexpr const char *kFlight = "jobs/wasteland1/wellspring/traveltosubwaytown", *kBeforeFlight = "jobs/wasteland1/wellspring/retrieveresearchdata",
                     *kFirstCountry = "wasteland1", *kFirstTown = "wellspring", *kRival = "jobs/wasteland1/wellspring/starkys_challenge", *kRivalAfter = "jobs/wasteland1/wellspring/cuprinoneeded";
// And the second town has no more races and no more banjo once the way through the blockade is open.
constexpr const char *kBridge = "jobs/wasteland2/subwaytown/assault_the_bridge", *kSong = "RAGE_STAT_MINIGAME_TWITCH_HARDEST_SONG_COMPLETE";
// And for who does not get on at all.
constexpr const char* kEasierHint = "own/easier";
// Nobody says how to walk and to drive, nor what to do in the Ark: there is no job yet, and no arrow. For who stands still.
constexpr const char* kForwardHint = "new/veh/intro/forward";  // the level says it itself with the first one
constexpr const char *kWalkHint = "own/walk", *kOutHint = "own/way_out", *kDriveHint = "own/drive";
constexpr float kStands = 2.5f, kSearches = 40, kQuiet = 5;  // seconds; the last one: since somebody spoke, for who says more than one sentence
constexpr float kWaitsNear = 1500;
// A vehicle that one sits on takes little. For who falls on it again and again and has another one.
constexpr const char* kBareHint = "own/bare_vehicle";
constexpr size_t kBareFalls = 3;
constexpr double kBareWithin = 600;  // seconds
constexpr int kFewRounds = 60;  // guess; whoever wins it uses up some hundreds
constexpr int kShieldShots = 20, kShieldFalls = 2, kPrisonFalls = 3, kManyFalls = 10;

const struct {
    Control control;
    const char *touch, *pad;
} kNames[] = {
    {Control::Use, "the use button (hand)", "[Y]"},
    {Control::Fire, "the fire button (crosshair)", "[RT]"},
    {Control::Aim, "the aim button (magnifying glass)", "[LT]"},
    {Control::Reload, "the reload button (round arrow)", "[X]"},
    {Control::Jump, "the jump button (arrow up)", "[A]"},
    {Control::Crouch, "the crouch button (arrow down)", "[B]"},
    {Control::Sprint, "the stick all the way forward", "the left stick"},
    {Control::Weapon, "the weapon button (two arrows)", "[RB]"},
    {Control::Ammo, "the ammo button (stack)", "D-pad left"},
    {Control::Scope, "the scope button (plus and minus)", "D-pad left"},
    {Control::Bandage, "the bandage button (first-aid kit)", "D-pad up"},
    {Control::Throw, "the throw button (slanted arrow)", "[LB]"},
    {Control::Inventory, "the inventory button (bag)", "[Options]"},
    {Control::Forward, "the stick", "[RT]"},
    {Control::Back, "the stick, pulled back,", "[LT]"},
    {Control::Brake, "the handbrake button (exclamation mark)", "[X]"},
    {Control::Boost, "the boost button (lightning bolt)", "[A]"},
    {Control::VehicleFire, "the fire button (crosshair)", "[RB]"},
    {Control::VehicleWeapon, "the weapon button (two arrows)", "[LB]"},
    {Control::VehicleItem, "the throw button (slanted arrow)", "D-pad left"},
};
static_assert(std::size(kNames) + 1 == size_t(Control::Count));

// The data's own names, on foot and while driving.
const struct {
    const char* name;
    Control walking, driving;
} kActions[] = {
    {"_changeweapon", Control::Weapon, Control::VehicleWeapon}, {"_moveforward", Control::Forward, Control::Forward}, {"_quickselect", Control::Throw, Control::VehicleItem},
    {"_inventory", Control::Inventory, Control::Inventory},     {"_quickuse", Control::Throw, Control::VehicleItem},   {"_moveback", Control::Back, Control::Back},
    {"_weapnext", Control::Weapon, Control::VehicleWeapon},     {"_attack1", Control::Fire, Control::VehicleFire},     {"_crouch", Control::Crouch, Control::None},
    {"_reload", Control::Reload, Control::None},                {"_sprint", Control::Sprint, Control::Brake},          {"_jump", Control::Jump, Control::None},
    {"_zoom", Control::Aim, Control::None},                     {"_use", Control::Use, Control::Boost},
};

// Where this version works differently. An empty text: that of the data.
const struct {
    const char* name;
    const char *touch, *pad;
} kOwn[] = {
    {"new/minimap", "Follow the arrow at the top. It shows the way.", "Follow the arrow at the top. It shows the way."},
    {"new/fps/weap_switch", "Press the weapon button (two arrows) for the next weapon, or hold it to choose one.", "Press [RB] for the next weapon, or hold it to choose one."},
    {"new/fps/sprint", "Push the stick all the way forward to run.", "Press the left stick to run."},
    {"new/fps/sneak", "Crouch behind low walls so that enemies do not see you. Press the crouch button (arrow down).", "Crouch behind low walls so that enemies do not see you. Press [B]."},
    {"new/fps/zoom", "Press the aim button (magnifying glass) to aim. In the settings you choose whether to tap or to hold it.", ""},
    {"new/fps/bandage", "Press the bandage button (first-aid kit) to use a bandage.", "Press D-pad up to use a bandage."},
    {"new/fps/grenade", "Press the throw button (slanted arrow) to throw a grenade. Use the small button next to it to choose what to throw.", "Press [LB] to throw a grenade. Use D-pad right to choose what to throw."},
    {"new/dossier", "The inventory button (bag) shows your jobs and what you carry.", "[Options] shows your jobs and what you carry."},
    // The data has other names for these menus.
    {"wl1/outrigger/recipie", "You can make things now. Open the inventory (bag) and choose Workbench.", "You can make things now. Open the inventory ([Options]) and choose Workbench."},
    {"lock_grinder", "This lock needs a lock grinder. With its schematic and the parts you can make one: open the inventory (bag) and choose Workbench.",
     "This lock needs a lock grinder. With its schematic and the parts you can make one: open the inventory ([Options]) and choose Workbench."},
    {"wl1/hagar/veh_quick", "Shields and other things for your vehicle can save your life. The throw button (slanted arrow) uses them. Shops sell them.",
     "Shields and other things for your vehicle can save your life. D-pad left uses them. Shops sell them."},
    // Here nothing has to be pressed for it.
    {"wl1/ghost/loot", "Walk over dead enemies to search them. They carry ammo, money and things to sell.", "Walk over dead enemies to search them. They carry ammo, money and things to sell."},
    {kSaveHint, "The game saves by itself when things are quiet. You can also save in the menu: press the pause button (two bars).", "The game saves by itself when things are quiet. You can also save in the menu."},
    {"wl1/hagar/post_wingstick", "You have wingsticks now. The throw button (slanted arrow) throws one. Shops sell more.", "You have wingsticks now. [LB] throws one. Shops sell more."},
    {"wl1/outrigger/ammo_types", "You can now use stronger ammo in your pistol. The ammo button (stack) switches between the two kinds.", "You can now use stronger ammo in your pistol. D-pad left switches between the two kinds."},
    {"wl1/sniper/first", "The sniper rifle reaches enemies who are far away. While you aim, the scope button (plus and minus) zooms in.", "The sniper rifle reaches enemies who are far away. While you aim, D-pad left zooms in."},
};
// A question that the settings answer; a shop on the internet.
constexpr const char* kNotOurs[] = {"wl1/intro/invert_question", "wl1/sewer_dlc"};

class HintLogic : public EntityLogic {
    void activate(World& world, Entity& self, EntityId activator) override {
        world.emit(Event::Type::Signal, self.id, activator, "hint", self.fields.text("declTutorial"));
        world.activateTargets(self, activator);
    }
};

class HintPart : public GamePart {
public:
    const char* name() const override { return "hints"; }
    void classes(World& world) override {
        world.registerClass("idTarget_TutorialGui", [] { return std::make_unique<HintLogic>(); });
    }

    void event(Game& g, const Event& e) override {
        if (e.type == Event::Type::Signal && e.text == "hint") want(g, e.text2);
        // The lock itself tells him what it takes, or is open.
        if (e.type == Event::Type::Signal && e.text == "grind" && e.other == g.world().player()) drop(g, kLockHint);
        if (e.type == Event::Type::Signal && e.text == "held off" && ++heldOff_ == kShieldShots) tellOfShield(g, kShieldHint);
        if (e.type == Event::Type::Died && e.entity == g.world().player()) {
            if (g.driving() && g.car()->kind->spec.throwsDriver) tellOfBare(g);
            if (sameName(g.assets().map, kPrison) && ++prisonFalls_ >= kPrisonFalls) tellOfStun(g);
            const Bandit* by = g.banditAt(e.other);
            if (by && by->bearsShield() && ++shieldFalls_ == kShieldFalls) tellOfShield(g, kShieldAgain);
        }
    }

    void step(Game& g, const GameInput& in) override {
        if (!recalled_) recall(g);
        fought_ = g.fights() ? 0 : fought_ + kDt;
        if (++ticks_ % 30 == 0) notice(g);
        teach(g, in);
        since_ += kDt;
        for (Waiting& w : waiting_)
            if (((w.since += kDt) < kStale || w.keeps) && fits(g, w.hint) && pressed(w.hint.control, in)) w.since = kStale + 1, w.keeps = false, remember(g, w.hint);  // knows it already
        waiting_.erase(std::remove_if(waiting_.begin(), waiting_.end(), [](const Waiting& w) { return w.since > kStale && !w.keeps; }), waiting_.end());
        // One thing to read at a time: a hint gives way to messages and to who speaks, and goes on after them.
        const bool free = g.playerAlive() && g.phase() == Game::Phase::Playing && !g.watching() && !g.screen() && !(g.people() && g.people()->offer());
        const auto told = [&](const Hint& h) { return hidden(g, h); };
        if (shows_) {
            if (free && !told(now_)) shown_ += kDt;
            done_ |= pressed(now_.control, in);
            if (!read_ && (done_ || shown_ >= std::min(now_.seconds, kSeen + std::max(0.0f, float(now_.touch.size()) - kShort) / kPerSecond))) read_ = true, remember(g, now_);
            // Shorter if the next is about what he is at now.
            const bool next = std::any_of(waiting_.begin(), waiting_.end(), [&](const Waiting& w) { return fits(g, w.hint); });
            const float most = next ? std::min(now_.seconds, 3 + float(now_.touch.size()) / 30) : now_.seconds;
            if (shown_ < most && !(done_ && shown_ > kReads) && fits(g, now_)) return;
            shows_ = false, since_ = 0;
            if (!read_) waiting_.push_back({std::move(now_), 0, true});  // nobody can have read it
            return;
        }
        if (!free || since_ < kPause) return;
        for (size_t i = 0; i < waiting_.size(); ++i) {
            if (!fits(g, waiting_[i].hint) || told(waiting_[i].hint)) continue;
            now_ = std::move(waiting_[i].hint);
            waiting_.erase(waiting_.begin() + std::ptrdiff_t(i));
            shows_ = true, shown_ = 0, done_ = false;
            read_ = ++unread_[now_.name] >= kTries;
            if (read_) remember(g, now_);
            else keep(g);
            g.log("hint " + now_.name);
            return;
        }
    }

    void hud(const Game& g, HudState& h) override {
        if (!shows_ || h.film || h.offer || h.dead || hidden(g, now_)) return;
        h.hintTitle = now_.title.empty() ? "" : g.assets().strings.get(now_.title, "");
        h.hintTouch = now_.touch, h.hintPad = now_.pad;
    }

    // Without a campaign there is nobody else to remember.
    void state(StateIo& io) override {
        uint32_t n = uint32_t(seen_.size());
        io.io(n);
        if (n > 1000) return io.fail(), seen_.clear();
        std::vector<std::string> all(seen_.begin(), seen_.end());
        all.resize(n);
        for (std::string& s : all) io.io(s);
        if (io.reading()) recalled_ = false;
        if (io.reading()) seen_ = io.failed() ? std::set<std::string>() : std::set<std::string>(all.begin(), all.end());
    }

private:
    struct Waiting {
        Hint hint;
        float since = 0;
        bool keeps = false;  // for as long as he is in this level
    };

    // That the game saves, how to open a lock and that it can be easier is nothing for the middle of a fight.
    static bool forQuiet(const Hint& h) { return h.name == kSaveHint || h.name == kLockHint || h.name == kEasierHint; }
    bool hidden(const Game& g, const Hint& h) const { return (h.whileTold ? g.messaging() : g.telling()) || (forQuiet(h) && fought_ < kNoFight); }

    void keep(Game& g) {
        if (!g.story()) return;
        if (unread_.empty()) return void(g.story()->extras().erase(kUnread));
        StateIo io;
        io.map(unread_, [&](int& n) { io.io(n); });
        g.story()->extras()[kUnread] = std::move(io.bytes());
    }
    // A level sets its hints off once: what nobody could read there comes in the next one. The lock stays behind.
    void recall(Game& g) {
        recalled_ = true;
        if (!g.story()) return;
        unread_.clear();
        const auto it = g.story()->extras().find(kUnread);
        if (it == g.story()->extras().end()) return;
        StateIo io(it->second);
        io.map(unread_, [&](int& n) { io.io(n); });
        if (io.failed()) return unread_.clear();
        for (const auto& [name, n] : std::map<std::string, int>(unread_))
            if (name != kLockHint) want(g, name);
        for (Waiting& w : waiting_) w.keeps = true;
    }
    void drop(Game& g, const std::string& name) {
        Hint h;
        h.name = name;
        remember(g, h);
        waiting_.erase(std::remove_if(waiting_.begin(), waiting_.end(), [&](const Waiting& w) { return w.hint.name == name; }), waiting_.end());
        if (shows_ && now_.name == name) shows_ = false, since_ = 0;
    }

    static std::string flag(const std::string& name) { return "hint/" + name; }
    bool known(Game& g, const std::string& name, const std::string& state) const {
        if (seen_.count(name)) return true;
        const Story* s = g.story();
        return s && (s->gameState(flag(name)) > 0 || (!state.empty() && s->gameState(state) > 0));
    }
    void remember(Game& g, const Hint& h) {
        seen_.insert(h.name);
        if (unread_.erase(h.name)) keep(g);
        if (Story* s = g.story()) {
            s->setGameState(flag(h.name), 1);
            if (!h.state.empty()) s->setGameState(h.state, 1);
        }
    }
    static bool fits(Game& g, const Hint& h) {
        return !(h.driving && !g.driving()) && !(h.walking && g.driving()) && (h.item.empty() || g.inventory().count(h.item) > 0);
    }

    void want(Game& g, const std::string& wanted) {
        const std::string name = lowerName(wanted);
        Hint h;
        if (name.empty() || seen_.count(name) || !readHint(g.assets(), name, h)) return;
        if (name == kSaveHint && !g.story()) return;  // nothing is saved there
        if (name == kLockHint)
            if (const std::string how = howToMake(g, kGrinder, false); !how.empty()) h.touch = "This lock needs a lock grinder. " + how, h.pad = "This lock needs a lock grinder. " + howToMake(g, kGrinder, true);
        want(g, std::move(h));
    }
    void want(Game& g, Hint h) {
        const std::string name = h.name;
        if (h.touch.empty() || known(g, name, h.state)) return;
        const auto same = [&](const Waiting& w) { return w.hint.name == name; };
        if ((shows_ && now_.name == name) || std::any_of(waiting_.begin(), waiting_.end(), same)) return;
        if (h.minor && (shows_ || !waiting_.empty())) return;
        const bool quiet = forQuiet(h);
        waiting_.push_back({std::move(h), 0, quiet});
        if (quiet && unread_.emplace(name, 0).second) keep(g);
    }

    void tellOfShield(Game& g, const char* name) {
        Hint h;
        h.name = name, h.walking = true, h.seconds = 8;
        // From Hard on he turns too fast for the second way.
        h.touch = h.pad = g.skill() >= Bandit::kHard ? "His shield stops bullets. A grenade knocks him down: shoot him then." : "His shield stops bullets. Throw a grenade, or run around him up close.";
        want(g, std::move(h));
    }

    static bool noRockets(Game& g) {
        const auto& all = g.inventory().weapons();
        return std::any_of(all.begin(), all.end(), [&](const Inventory::Weapon& w) {
            WeaponDef d;
            const int clip = w.name == g.inventory().heldName() ? g.hud().clip : w.clip;
            return sameName(w.name, kLauncher) && readWeapon(*g.assets().decls, w.name, d) && clip + roundsFor(d, [&](const std::string& a) { return g.inventory().count(a); }) <= 0;
        });
    }
    static bool dispenserReady(Game& g) {
        const auto& all = g.world().entities();
        return std::any_of(all.begin(), all.end(), [&](const Entity& e) { return e.present() && sameName(e.fields.text("scriptObject.type"), "rocket_dispenser") && g.world().promptOf(e); });
    }

    // The first steps, for who has no gun yet and does not find out alone.
    void teach(Game& g, const GameInput& in) {
        const Story* s = g.story();
        if (!s || !g.playerAlive() || g.phase() != Game::Phase::Playing || g.watching() || g.screen() || (g.people() && g.people()->offer())) return;
        const bool drives = g.driving();
        if (std::fabs(in.forward) > 0.3f || std::fabs(in.right) > 0.3f || std::fabs(in.throttle) > 0.3f) (drives ? drove_ : walked_) = true;
        if (drives != drives_) drives_ = drives, stood_ = 0;
        stood_ += kDt, quiet_ = g.telling() ? 0 : quiet_ + kDt;
        Hint h;
        h.whileTold = true, h.control = Control::Forward;
        if (drives) {
            const bool waits = std::any_of(waiting_.begin(), waiting_.end(), [](const Waiting& w) { return w.hint.name == kForwardHint; });
            if (drove_ || stood_ < kStands || waits || known(g, kForwardHint, "")) return;
            h.name = kDriveHint, h.driving = true, h.seconds = 14;
            h.touch = "Push the stick forward to drive. Pull it back to brake. The use button (hand) gets you out.";
            h.pad = "[RT] drives, [LT] brakes. Steer with the left stick. [Y] gets you out.";
        } else if (g.inventory().weapons().size() > size_t(g.inventory().count("weapon/fists") > 0)) {
            return;
        } else if (!walked_) {
            if (stood_ < kStands) return;
            h.name = kWalkHint, h.walking = true, h.seconds = 14;
            h.touch = "Your left thumb walks: put it down at the lower left and push. Your right thumb looks around.";
            h.pad = "The left stick walks. The right stick looks around.";
        } else {
            if (stood_ < kSearches || quiet_ < kQuiet) return;
            const HudState hud = g.hud();
            if (!hud.objective.empty()) return;
            h.name = kOutHint, h.walking = true, h.control = Control::Use, h.whileTold = false, h.seconds = 14;
            // Somebody waits with a vehicle: no door leads on from there.
            const auto& all = g.world().entities();
            if (std::any_of(all.begin(), all.end(), [&](const Entity& e) { return e.className == "idVehicle_Car" && e.present() && g.assets().openingCars.count(e.name) && length(e.origin - g.playerFeet()) < kWaitsNear; })) {
                h.touch = "Get into the buggy: go close to its side, and a button with a hand appears.";
                h.pad = "Get into the buggy: go close to its side and press [Y].";
                return want(g, std::move(h));
            }
            const std::string first = hud.way ? "The arrow leads you out. " : "Look for a way out. ";
            h.touch = first + "Go close to doors: if one opens, a button with a hand appears.";
            h.pad = first + "Go close to doors: if one opens, a word appears. Then press [Y].";
        }
        want(g, std::move(h));
    }

    // On the way to a place that a job is about, or just come there.
    void setsOut(Game& g) {
        if (!g.story() || Race::of(g) || ticks_ < kArrives * kTicksPerSecond || ticks_ > kUnderWay * kTicksPerSecond || !g.calm()) return;
        const auto isTown = [](const std::string& map) { return std::any_of(std::begin(kLongFights), std::end(kLongFights), [&](const auto& l) { return sameName(l.town, map); }); };
        const std::string job = g.story()->objective(g.world()).job, map = lowerName(g.assets().map);
        if (job.empty() || job == kFirstJob || g.world().jobs().state(job) != JobState::Accepted || isTown(map) || known(g, suppliesFor(job), "")) return;
        bool here = false, away = false;
        for (const std::string& level : g.story()->levelsOf(job))
            if (!isOpenCountry(level) && !isTown(level)) (level == map ? here : away) = true;
        if (here || (away && isOpenCountry(map))) want(g, supplies(g, job, false));
    }
    static std::string suppliesFor(const std::string& job) { return kSuppliesHint + job.substr(job.rfind('/') + 1); }
    // Without a text if he has enough, or can do nothing about it.
    static Hint supplies(Game& g, const std::string& job, bool atShop) {
        Hint h;
        h.name = suppliesFor(job), h.seconds = 14, h.minor = true;  // it is not to wait: he may have found some by then
        DeclLibrary& decls = *g.assets().decls;
        const Purse purse = purseOf(g);
        const auto called = [&](const std::string& item) {
            Goods what;
            return readGoods(decls, item, what) ? g.assets().strings.get(what.name, "") : std::string();
        };
        const auto canBuy = [&](const std::string& item) {
            Goods what;
            return readGoods(decls, item, what) && what.price > 0 && purse.count(kDollars) >= what.price;
        };
        std::string lacks, parts;
        bool buys = false;
        if (const int n = g.inventory().bandages(); n < kFewBandages) {
            for (const Recipe& r : Workbench(decls, purse).recipes()) {
                if (!sameName(r.makes, kBandages) || Workbench(decls, purse).times(r) <= 0) continue;
                for (const Recipe::Part& p : r.parts)
                    if (const std::string name = called(p.item); !name.empty()) parts += (parts.empty() ? "" : &p == &r.parts.back() ? " and " : ", ") + name;
                if (parts.empty()) parts = "what you carry";
            }
            buys = canBuy(kBandages);
            if (buys || !parts.empty()) lacks = n == 0 ? "no bandages" : n == 1 ? "only 1 bandage" : "only " + std::to_string(n) + " bandages";
        }
        // Rounds are counted in full clips, over all guns: with plenty for one of them he gets through.
        float clips = 0, few = 0;
        bool sold = false;
        for (const Inventory::Weapon& w : g.inventory().weapons()) {
            WeaponDef gun;
            if (!readWeapon(decls, w.name, gun)) continue;
            bool takes = false;
            for (const WeaponDef::Load& l : gun.loads)
                if (l.clipSize > 0) takes = true, clips += float(purse.count(l.ammo)) / float(std::max(l.clipSize, kClip)), sold |= canBuy(l.ammo);
            if (takes) few += kClipsEach;
        }
        if (sold && clips < std::min(few, kClipsInAll)) buys = true, lacks += std::string(lacks.empty() ? "" : " and ") + "little ammo";
        if (lacks.empty()) return h;
        h.touch = "You have " + lacks + ". " + (buys ? atShop ? "A shop here sells more" : "Shops in town sell more" : "");
        if (!parts.empty()) h.touch += std::string(buys ? ", or you" : "You") + " can make bandages from " + parts;
        h.pad = h.touch += ".";
        return h;
    }

    void leavesThings(Game& g) {
        if (g.world().jobs().state(kFirstJob) != JobState::Accepted || quiet_ < 1 || !g.calm() || g.inventory().count("weapon/pistol") == 0 || known(g, kTableHint, "")) return;
        for (const char* name : kOnTable) {
            const Entity* const e = g.world().find(name);
            const float away = e && e->present() ? length(e->origin - g.playerFeet()) : 0;
            if (away < kFromTable || away > kStillNear) continue;
            Hint h;
            h.name = kTableHint, h.seconds = 12;
            h.touch = h.pad = "There is more for you on the table where the pistol was: ammo and bandages.";
            return want(g, std::move(h));
        }
    }

    // He is about to end the time in which something can be earned: one hint for each, once he has been told where to go.
    void endsSoon(Game& g) {
        JobLog& jobs = g.world().jobs();
        const JobState letter = jobs.state(kLetter);
        if (!g.story() || Race::of(g) || (letter != JobState::Accepted && letter != JobState::ReadyToTurnIn) || quiet_ < kQuiet || !g.calm()) return;
        for (const auto& e : kEnds) {
            const JobState is = jobs.state(e.job);
            if (is == JobState::Completed) continue;
            Hint h;
            h.name = kLastCall + std::string(e.job).substr(std::string(e.job).rfind('/') + 1), h.seconds = 16;
            const Field* d = g.assets().decls->find("job", e.job);
            d = d ? d->find("edit") : nullptr;
            std::string who = d ? g.assets().strings.get(d->text("completeNPCName"), "") : "";
            if (const size_t at = who.rfind(" Outrigger"); at != std::string::npos) who.erase(at);  // called after the settlement, which is named anyway
            const std::string from = (who.empty() ? std::string() : who + " in ") + "the Outrigger settlement";
            h.touch = is == JobState::ReadyToTurnIn ? "Get your " + std::string(e.pays) + " from " + from + " before the Mayor has the message. After that it is lost."
                                            : "There is still a " + std::string(e.pays) + " to earn: " + e.what + " for " + from + ". That job is gone once the Mayor has the message.";
            h.pad = h.touch;
            if (is != JobState::Failed && g.inventory().count(e.pay) == 0) want(g, std::move(h));
            return;  // the next one is there only after this one
        }
    }

    // The same for what is lost later on.
    void endsLater(Game& g) {
        if (!g.story() || Race::of(g) || quiet_ < kQuiet || !g.calm()) return;
        const JobLog& jobs = g.world().jobs();
        Hint h;
        h.seconds = 16;
        const JobState race = jobs.state(kRival), data = jobs.state(kBeforeFlight);
        const std::string level = g.assets().map.substr(g.assets().map.rfind('/') + 1);
        if ((data == JobState::ReadyToTurnIn || data == JobState::Completed) && jobs.state(kFlight) == JobState::None && (level == kFirstCountry || level == kFirstTown) &&
            jobs.state(kRivalAfter) == JobState::Completed && race != JobState::Completed) {
            h.name = kLastCall + std::string("starky");
            h.touch = race == JobState::ReadyToTurnIn ? "Get your prize from Starky in Wellspring before you leave for Subway Town. After that it is lost."
                                                      : "Starky in Wellspring still wants to race you, for a ram for your Cuprino. That race is gone once you leave for Subway Town, where the story goes on next.";
        } else if (jobs.state(kBridge) == JobState::Accepted) {
            Deeds* const d = g.deeds();
            const std::vector<RaceEntry> races = raceList(*g.assets().decls, *g.story(), {"circuit5", "circuit6"});
            const bool race = std::any_of(races.begin(), races.end(), [&](const RaceEntry& r) { return !d || d->count("won/" + r.race.name) == 0; });
            const bool song = !d || d->count(kSong) == 0;
            const bool card = g.inventory().count(kLabCard) == 0;  // carts stand in the door of the laboratory then
            if (!race && !song && !card) return;
            const std::string when = " once both generators at the blockade are destroyed.";
            h.name = kLastCall + std::string("blockade");
            if (race || song) h.touch = std::string(race && song ? "The races and Strum, the banjo game," : race ? "The races" : "Strum, the banjo game,") + " in Subway Town will be closed" + when + " If you want to win there, do it first.";
            if (card) h.touch += race || song ? " And a collector card in the laboratory of the Resistance will be out of reach." : "A collector card in the laboratory of the Resistance will be out of reach" + when;
        }
        h.pad = h.touch;
        want(g, std::move(h));
    }

    void tellOfStun(Game& g) {
        if (seen_.count(kStunHint) || g.inventory().count(kStun) > 0 || !g.assets().decls) return;
        const std::vector<Recipe> all = Workbench(*g.assets().decls, purseOf(g)).recipes();
        if (std::none_of(all.begin(), all.end(), [](const Recipe& r) { return sameName(r.makes, kStun); })) return;  // not found yet
        Hint h;
        h.name = kStunHint, h.walking = true, h.seconds = 12;
        h.touch = h.pad = "EMP grenades stop turrets, and you can make them from ordinary grenades.";
        want(g, std::move(h));
    }

    void tellOfBots(Game& g) {
        Story* const s = g.story();
        if (!s || !g.assets().decls) return;
        const int minute = int(clampf(float(s->playSeconds() / 60), 0, 1e6f)) + 1;
        for (const Target* t : g.targets())
            if (t->ofPlayer() && t->calledOut() && std::string_view(t->calledOut()) == "squadEnemyTracking.spottedSentry") s->setGameState(kBotWasOut, minute);
        if (g.world().jobs().state(kBotJob) != JobState::Accepted || known(g, kBotHint, "")) return;
        if (const int was = s->gameState(kBotWasOut); was > 0 && minute - was < kBotsLately) return;
        const auto& items = g.inventory().state().items;
        const bool has = std::any_of(items.begin(), items.end(), [](const auto& i) { return i.second > 0 && i.first.rfind(kBot, 0) == 0; });
        if (!has) {
            const std::vector<Recipe> all = Workbench(*g.assets().decls, purseOf(g)).recipes();
            if (std::none_of(all.begin(), all.end(), [](const Recipe& r) { return lowerName(r.makes).rfind(kBot, 0) == 0; })) return;
        }
        Hint h;
        h.name = kBotHint, h.walking = true, h.seconds = 12;
        h.touch = h.pad = has ? "The next fight is hard. Put out a sentry bot there: you have one." : "The next fight is hard. Bring sentry bots: you have the schematic for them.";
        want(g, std::move(h));
    }

    // No job after the first one asks for that vehicle, and before it is done there is no other. Races lend one.
    void tellOfBare(Game& g) {
        const std::vector<std::shared_ptr<GameAssets::Car>>& later = g.assets().laterCars;
        const auto other = [&](const std::shared_ptr<GameAssets::Car>& c) { return c && !c->spec.throwsDriver && g.inventory().count(c->key) > 0; };
        if (Race::of(g) || (!other(g.assets().car) && std::none_of(later.begin(), later.end(), other))) return;
        const double now = double(ticks_) * double(kDt);
        bareFalls_.push_back(now);
        while (now - bareFalls_.front() > kBareWithin) bareFalls_.pop_front();
        if (bareFalls_.size() < kBareFalls) return;
        Hint h;
        h.name = kBareHint, h.seconds = 10;
        h.touch = h.pad = "This vehicle has almost no armor. Your other one, in the garage in town, takes more hits.";
        want(g, std::move(h));
    }

    // What no level speaks of.
    void tellOfIdleRounds(Game& g) {
        if (!g.story() || std::none_of(std::begin(kLongFights), std::end(kLongFights), [&](const auto& l) { return sameName(l.town, g.assets().map); })) return;
        const std::vector<Inventory::Weapon> all = g.inventory().weapons();
        WeaponDef gun;
        Goods what;
        DeclLibrary* decls = g.assets().decls.get();
        if (std::any_of(all.begin(), all.end(), [](const Inventory::Weapon& w) { return sameName(w.name, kPrisonGun); }) || !decls || !readWeapon(*decls, kPrisonGun, gun) || !readGoods(*decls, kPrisonGun, what) || what.price <= 0) return;
        const int rounds = roundsFor(gun, [&](const std::string& a) { return g.inventory().count(a); });
        if (rounds < kIdleRounds) return;
        const bool can = g.inventory().count(kDollars) >= what.price;
        const auto& items = g.inventory().state().items;
        const bool sells = std::any_of(items.begin(), items.end(), [&](const auto& i) {
            Goods junk;
            return i.second > 0 && readGoods(*decls, i.first, junk) && junk.kind == Goods::Kind::Junk && junk.sellPrice > 0;
        });
        Hint h;
        h.name = can ? kIdleCanBuy : kIdleHint, h.walking = true, h.seconds = 12;
        h.touch = "You carry " + std::to_string(rounds) + " rounds for the Authority machine gun. A shop here sells one for " + std::to_string(what.price) + " dollars" + (can || !sells ? "." : ", and buys the junk you carry.");
        h.pad = h.touch;
        want(g, std::move(h));
    }

    void notice(Game& g) {
        const Entity* self = g.world().get(g.world().player());
        if (!self || !self->actor || !g.playerAlive() || g.phase() != Game::Phase::Playing) return;
        setsOut(g);
        endsSoon(g);
        endsLater(g);
        leavesThings(g);
        if (g.driving()) {
            if (Race::of(g)) want(g, kRaceHint);
            return;
        }
        if (self->actor->health < self->actor->maxHealth * kHurt && g.inventory().bandages() > 0) want(g, kBandageHint);
        if (g.world().jobs().state(kPrisonJob) == JobState::Accepted && !seen_.count(kPrisonHint)) {
            const std::vector<Inventory::Weapon> all = g.inventory().weapons();
            Hint h;
            h.name = kPrisonHint, h.walking = true, h.seconds = 14;
            if (std::none_of(all.begin(), all.end(), [](const Inventory::Weapon& w) { return sameName(w.name, kPrisonGun); })) {
                h.touch = "Most of the ammo in the prison is for the Authority machine gun. The shop in Wellspring sells one";
                if (Goods gun; g.assets().decls && readGoods(*g.assets().decls, kPrisonGun, gun) && gun.price > 0) h.touch += " for " + std::to_string(gun.price) + " dollars";
                h.touch += ".";
            }
            // Who fights there with machines of his own hardly falls.
            const auto& items = g.inventory().state().items;
            if (std::none_of(items.begin(), items.end(), [](const auto& i) { return i.second > 0 && (i.first.rfind("deployable/", 0) == 0 || i.first.rfind("vehicle/rcbombcontroller", 0) == 0); }))
                h.touch += h.touch.empty() ? "The prison is hard. Bring turrets or sentry bots if you can make them." : " Bring turrets or sentry bots too, if you can make them.";
            h.pad = h.touch;
            if (!h.touch.empty()) want(g, std::move(h));
        }
        tellOfBots(g);
        tellOfIdleRounds(g);
        for (const auto& l : kLongFights)
            if (sameName(g.assets().map, l.town) && g.world().jobs().state(l.job) == JobState::Accepted) want(g, supplies(g, l.job, true));
        if (sameName(g.assets().map, kShowHall) && std::any_of(std::begin(kShowJobs), std::end(kShowJobs), [&](const char* j) { return g.world().jobs().state(j) == JobState::Failed; })) {
            int rounds = 0;
            for (const auto& [item, n] : g.inventory().state().items) rounds += isAmmo(item) && g.hasGunFor(item) ? n : 0;
            Hint h;
            h.name = kShowHint, h.walking = true, h.seconds = 12;
            h.touch = h.pad = "Low on ammo? You can leave here, buy some in Wellspring and come back.";
            if (rounds < kFewRounds) want(g, std::move(h));
        }
        const bool lost = sameName(g.assets().map, kShowHall) && g.story() && g.story()->gameState(Game::kLostShows) >= Game::kManyLostShows;
        if (g.skill() > 0 && (lost || (g.skill() >= Bandit::kHard && g.fallsHere() >= kManyFalls))) {
            Hint h;
            h.name = kEasierHint, h.walking = true, h.seconds = 10;
            h.touch = h.pad = "Too hard? You can lower the difficulty at any time in the settings.";
            want(g, std::move(h));
        }
        const HudState h = g.hud();
        if (!h.foe.empty() && !seen_.count(kRocketHint)) {
            dry_ = noRockets(g) ? dry_ + 0.5f : 0;
            if (dry_ >= kDry && dispenserReady(g)) {
                Hint t;
                t.name = kRocketHint, t.walking = true, t.seconds = 8;
                t.touch = t.pad = "The dispenser has new rockets for your launcher.";
                want(g, std::move(t));
            }
        } else {
            dry_ = 0;
        }
        if (h.clip == 0 && h.reserve > 0 && !h.fists && !h.reloading && !h.weapon.empty()) want(g, kReloadHint);
    }

    std::set<std::string> seen_;
    std::map<std::string, int> unread_;  // how often each came that nobody had the time to read
    std::deque<Waiting> waiting_;
    std::deque<double> bareFalls_;  // when, in this level
    Hint now_;
    bool shows_ = false, done_ = false, read_ = false, recalled_ = false;
    bool walked_ = false, drove_ = false, drives_ = false;  // in this level
    float stood_ = 0, quiet_ = 0;
    float shown_ = 0, since_ = 0, fought_ = kNoFight;  // the last: since somebody was after him
    float dry_ = 0;  // seconds without rockets before a great enemy
    int ticks_ = 0, heldOff_ = 0, shieldFalls_ = 0, prisonFalls_ = 0;
};

}  // namespace

std::string sayControls(const std::string& text, bool pad, bool vehicle) {
    std::string out;
    for (size_t i = 0; i < text.size();) {
        if (text[i] == '\\' && i + 1 < text.size() && text[i + 1] == 'n') {
            out += '\n', i += 2;
            continue;
        }
        const auto* found = std::end(kActions);
        // Longer names come before those that they begin with.
        if (text[i] == '_')
            found = std::find_if(std::begin(kActions), std::end(kActions), [&](const auto& a) { return lowerName(text.substr(i, std::string_view(a.name).size())) == a.name; });
        if (found == std::end(kActions)) {
            out += text[i++];
            continue;
        }
        const Control c = vehicle && found->driving != Control::None ? found->driving : found->walking;
        std::string word = pad ? kNames[size_t(c) - 1].pad : kNames[size_t(c) - 1].touch;
        // Where a sentence begins with it.
        if (out.empty() && !word.empty()) word[0] = char(word[0] >= 'a' && word[0] <= 'z' ? word[0] - 32 : word[0]);
        out += word;
        i += std::string_view(found->name).size();
    }
    return out;
}

bool pressed(Control c, const GameInput& in) {
    switch (c) {
    case Control::None:
    case Control::Inventory:
    case Control::Count: return false;
    case Control::Use: return in.use;
    case Control::Fire:
    case Control::VehicleFire: return in.fire;
    case Control::Aim: return in.aim;
    case Control::Reload: return in.reload;
    case Control::Jump: return in.jump;
    case Control::Crouch: return in.crouch;
    case Control::Sprint: return in.sprint && in.forward > 0.5f;
    case Control::Weapon:
    case Control::VehicleWeapon: return in.nextWeapon || in.previousWeapon || in.weapon >= 0;
    case Control::Ammo: return in.nextAmmo;
    case Control::Scope: return in.nextScope;
    case Control::Bandage: return in.heal;
    case Control::Throw:
    case Control::VehicleItem: return in.throwItem;
    case Control::Forward: return in.forward > 0.5f || in.throttle > 0.5f;
    case Control::Back: return in.forward < -0.5f || in.throttle < -0.5f;
    case Control::Brake: return in.handbrake;
    case Control::Boost: return in.boost;
    }
    return false;
}

bool readHint(const GameAssets& assets, const std::string& wanted, Hint& out) {
    out = {};
    const std::string name = lowerName(wanted);
    if (!assets.decls || std::find(std::begin(kNotOurs), std::end(kNotOurs), name) != std::end(kNotOurs)) return false;
    const Field* d = assets.decls->find("tutorialevent", name);
    if (d) d = d->find("edit");
    if (!d) return false;
    out.name = name;
    out.title = d->text("headingText"), out.state = d->text("gameStateInt");
    out.minor = d->boolean("lowPriority");
    const std::string special = d->text("special");
    out.driving = special == "TUTORIAL_SPECIAL_VEHICLE", out.walking = special == "TUTORIAL_SPECIAL_NONVEHICLE" || special == "TUTORIAL_SPECIAL_CROUCH";
    if (special == "TUTORIAL_SPECIAL_QUICKSELECTOR") out.item = lowerName(d->text("inventoryDecl"));
    const std::string action = lowerName(d->text("action"));
    for (const auto& a : kActions)
        if (action == a.name) out.control = out.driving ? a.driving : a.walking;
    if (name == kBandageHint) out.control = Control::Bandage;
    if (!out.driving && out.control != Control::None && out.control != Control::Inventory) out.walking = true;
    const std::string text = assets.strings.get(d->text("bodyText"), "");
    out.touch = sayControls(text, false, out.driving), out.pad = sayControls(text, true, out.driving);
    for (const auto& o : kOwn)
        if (name == o.name) {
            if (*o.touch) out.touch = o.touch;
            if (*o.pad) out.pad = o.pad;
        }
    if (out.touch.empty()) return false;
    const float after = clampf(float(d->number("removeAfterMS")) / 1000, 0, 60);
    out.seconds = after > 0 ? after : d->text("type") == "TUTORIAL_SIMPLE" ? kSimple : clampf(4 + float(out.touch.size()) / 15, 6, 16);
    return true;
}

std::unique_ptr<GamePart> makeHintPart() { return std::make_unique<HintPart>(); }

}  // namespace rage::game
