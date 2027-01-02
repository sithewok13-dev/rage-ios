// A "Legend of the Wasteland" played alone: what the player starts with, its clock, what is to be collected, the places the
// level points out, the score, and how it ends. What happens in the level is its own script.
//
// Alone there is nobody to help him up. The game's own texts for that say: with a defibrillator he may use it, without one
// it is over. So the suit's helps as everywhere, and whoever falls while it is empty has lost.
#include <algorithm>
#include <cmath>
#include <set>

#include "engine/game/play/legend.h"
#include "engine/game/play/part.h"
#include "engine/game/play/tryout.h"
#include "engine/game/world/entities.h"
#include "engine/game/world/legend.h"

namespace rage::game {
namespace {

constexpr float kDt = 1.0f / kTicksPerSecond;
constexpr float kLieDead = 2.5f;     // until he who lost is told so
constexpr float kQuiet = 20;         // seconds without a fight: then the arrow shows who is left
constexpr float kGivesUp = 45;       // seconds without a fight and without getting nearer to something: the next one
// Guess: how long the way to the end takes, with those on it. With less time left the arrow leads there, whatever is still to be found.
constexpr float kPace = 100;         // units a second
constexpr double kFights = 300;      // and seconds on top
// The levels are made for two: as many enemies, whoever plays. Alone he carries what both start with, and takes less harm,
// how much is said for each of them: see TryOut::harm. Choices of ours, measured with the test player, who wins about every
// second time.
constexpr int kBags = 2;
constexpr float kThere = 120;        // so near he has been at a place
constexpr float kWorks = 400;        // and this far from it is what there is to work
constexpr int kShort = 80;           // rounds for all guns together: with fewer he is led to a case of them
constexpr float kCase = 3000;        // that is no farther than this
constexpr uint64_t kTeller = 1ull << 56;  // owner of who tells the story
constexpr const char* kSounds[] = {"headshotCallout", "doubleKillCallout", "tripleKillCallout", "quadKillCallout", "killingSpreeCallout", "covertCallout", "brutalCallout", "multiplierUpCallout", "multiplierDownCallout"};

std::string filled(std::string text, std::initializer_list<int> numbers) {
    for (const int n : numbers)
        if (const size_t at = text.find("%d"); at != std::string::npos) text.replace(at, 2, std::to_string(n));
    return text;
}

class LegendPart : public GamePart {
    const char* name() const override { return "legend"; }

    void begin(Game& g) override {
        World& w = g.world();
        DeclLibrary& decls = *g.assets().decls;
        const Entity* challenge = nullptr;
        for (const Entity& e : w.entities())
            if (e.active && e.className == "idGameChallenge_Coop" && !challenge) challenge = &e;
        if (!challenge) return;
        there_ = challenge->id;
        if (const Story* const s = g.story(); s && s->gameState(kLegendHarm) > 0) harm_ = float(s->gameState(kLegendHarm)) / 100;
        const Field& f = challenge->fields;
        const Field* const scoring = decls.find("onlinecoopscoring", f.text("scoring"));
        LegendRules rules;
        rules.read(scoring, &f);
        score_ = LegendScore(std::move(rules));
        for (size_t i = 0; i < std::size(kSounds); ++i)
            if (const Field* c = scoring ? decls.find("onlinecoopcallout", scoring->text(std::string("edit.") + kSounds[i])) : nullptr) callouts_[i] = {c->text("edit.text"), c->text("edit.sound")};
        for (const Field* c : f.list("collectibleList"))
            if (const Entity* e = w.find(c->text("collectible"))) parts_.push_back(e->id);
        status_ = f.text("collectibleStatusMessage");
        for (const Entity& e : w.entities())
            if (e.active && e.className == "idTrigger_Multiplayer")
                for (const std::string& t : e.targets)
                    if (const Entity* to = w.find(t); to && to->className == "idTarget_GameChallengeGameOver" && !to->fields.boolean("failure")) end_ = e.id;
        // The first of the two starts, and what both of them have; two of the same gun are one.
        for (const Field* s : f.list("spawnPoints"))
            if (const Entity* e = w.find(s->text("entity"))) {
                g.placePlayer(e->origin, std::atan2(e->axis.x.y, e->axis.x.x));
                w.setTransform(w.player(), e->origin, e->axis);
                break;
            }
        std::string gun;
        for (const Entity& e : w.entities())
            if (e.active && e.className == "idCoopStartingInventory")
                for (int bag = 0; bag < kBags; ++bag)
                    for (const Field* i : e.fields.list(bag && !e.fields.boolean("mirrorPlayerOne") ? "playerTwoItemList" : "playerOneItemList")) {
                        const std::string item = lowerName(i->text("item"));
                        if (item.empty() || (isWeapon(item) && g.inventory().count(item) > 0)) continue;
                        g.give(item, int(std::clamp(i->number("count", 1), 1.0, 1e5)), true), gun = isWeapon(item) ? item : gun;
                    }
        if (!gun.empty()) g.selectWeapon(gun);
        g.message(g.assets().strings.get(f.text("legendTitle")), {}, 6);
        tell(g, f.text("introFiction"));
    }

    bool contest() const override { return there_ != kNoEntity; }
    float eases(Game&) override { return there_ != kNoEntity ? harm_ : 1; }

    void event(Game& g, const Event& e) override {
        if (there_ == kNoEntity) return;
        World& w = g.world();
        if (e.type == Event::Type::Damaged && !over_) {
            quiet_ = 0;
            if (e.entity == w.player()) score_.hurt(e.value);
        } else if (e.type == Event::Type::Died && e.entity == w.player() && !over_) {
            score_.fell();
            fallen_ = kLieDead;
        } else if (e.type == Event::Type::MoveStarted && e.entity == next_ && dynamic_cast<const TriggerLogic*>(w.get(next_)->logic.get()) == nullptr) {
            // Worked: what could not be reached before may be open now.
            for (const EntityId id : left_) been_.erase(id);
            left_.clear(), noCase_.clear(), been_.insert(next_), next_ = kNoEntity, shut_ = false, asked_ = 0;
        } else if (e.type == Event::Type::Signal) {
            const Entity* const self = w.get(e.entity);
            if (!self) return;
            if (e.text == "legend over" && !over_) finish(g, e.value > 0);
            else if (e.text == "legend clock") {
                clock_ = e.value > 0 ? self->id : clock_ == self->id ? kNoEntity : clock_;
                g.log("legend: clock " + std::to_string(int(e.value)));
            } else if (e.text == "legend place") {
                const std::string text = g.assets().strings.get(self->fields.text("text")), type = self->fields.text("poiType");
                if (e.value > 0 && !text.empty() && type.find("ALERT") != std::string::npos) g.message({}, text, 4);
                g.log("legend: " + std::string(e.value > 0 ? "on " : "off ") + self->name);
                // Those of a kind are lines to read, wherever they are, and one without words clears the line. The others are places.
                std::vector<EntityId>& list = type.find("PRIMARY") != std::string::npos ? first_ : type.find("SECONDARY") != std::string::npos ? second_ : marks_;
                list.erase(std::remove(list.begin(), list.end(), self->id), list.end());
                if (e.value > 0 && type.find("ALERT") == std::string::npos) list.push_back(self->id), been_.erase(self->id), asked_ = 0;
            }
        }
    }

    void felled(Game& g, const Bandit& who, bool head, EntityId by, bool unaware, uint32_t kinds, const std::string& with) override {
        if (there_ == kNoEntity || over_ || with.empty()) return;
        const Entity* const e = g.world().get(who.entity());
        LegendScore::Kill kill;
        kill.head = head, kill.covert = unaware && by == g.world().player();
        kill.brutal = (kinds & kHarmExplosion) || with.find("wingstick") != std::string::npos || with.find("grenade") != std::string::npos;
        kill.boss = e && e->actor && e->actor->maxHealth >= 1000;  // guess
        score_.killed(kill);
    }

    void step(Game& g, const GameInput&) override {
        if (there_ == kNoEntity) return;
        World& w = g.world();
        score_.tick(kDt), quiet_ += kDt, since_ += quiet_ <= 3 ? 0 : g.wayOpener() != kNoEntity ? kDt / 3 : kDt, played_ += over_ ? 0 : kDt;
        if (screen_) return;
        for (const LegendScore::Deed d : score_.take()) {
            const Callout& c = callouts_[size_t(d)];
            if (const std::string text = g.assets().strings.get(c.text); !text.empty()) g.message({}, text, 1.5f);
            if (!c.sound.empty()) g.sound(c.sound, g.playerEye());
        }
        const int found = int(std::count_if(parts_.begin(), parts_.end(), [&](EntityId id) { return w.get(id)->removed || !w.get(id)->active; }));
        if (found > found_ && !status_.empty()) g.message({}, filled(g.assets().strings.get(status_), {found, int(parts_.size())}), 3);
        if (found > found_) g.log("legend: collected " + std::to_string(found));
        found_ = found;
        // Not while the suit may still bring him back.
        if (fallen_ > 0 && !g.rising() && g.playerAlive()) fallen_ = 0;
        if (fallen_ > 0 && !g.rising() && (fallen_ -= kDt) <= 0) died_ = true, finish(g, false);
    }

    bool goal(Game& g, Vec3& to) override {
        World& w = g.world();
        thing_ = kNoEntity;
        if (there_ == kNoEntity) return false;
        if (over_) return to = g.playerFeet(), true;
        const auto place = [&](const Entity* e) {
            thing_ = e->id;
            to = w.promptOf(*e) ? g.gripOf(*e) : middle(*e);
            // A line is to be crossed, so close to it the way goes on behind it.
            if (const Vec3 on{to.x - g.playerFeet().x, to.y - g.playerFeet().y, 0}; dynamic_cast<const TriggerLogic*>(e->logic.get())) {
                if (e->id != line_ || length(on) > 2 * kThere) line_ = e->id, across_ = normalize(on);
                const NavMesh& nav = g.assets().nav;
                const auto floor = [&](Vec3 at, float within) { return nav.empty() ? NavHit() : nav.nearest(at, within); };
                if (const NavHit here = floor(to, 200)) to = here.position;
                if (length(on) < 2 * kThere)
                    if (const NavHit behind = floor(to + across_ * kThere, 100)) to = behind.position;
            }
            return true;
        };
        // A place that is pointed out is where something is to be done now.
        if (std::any_of(marks_.begin(), marks_.end(), [&](EntityId m) { return been_.count(m) == 0; }))
            if (const Entity* e = nextPlace(g)) return place(e);
        if (const Entity* e = supplies(g)) return place(e);
        // Who still fights keeps the way shut in most places.
        if (const Bandit* b = quiet_ > kQuiet ? nearest(g) : nullptr) return to = b->feet(), true;
        if (!status_.empty() && !late_)
            if (const Entity* e = nextPart(g)) return place(e);
        if (!parts_.empty() && !status_.empty())
            if (const Entity* e = w.get(end_)) return place(e);
        if (const Entity* e = nextPlace(g)) return place(e);
        if (const Entity* e = w.get(end_)) return place(e);
        return false;
    }

    EntityId goalThing() const override { return thing_; }

    void hud(const Game& g, HudState& h) override {
        if (there_ == kNoEntity) return;
        const World& w = const_cast<Game&>(g).world();
        std::string line;
        const auto add = [&](const std::string& what) {
            if (!what.empty()) line += (line.empty() ? "" : " · ") + what;
        };
        const StringTable& texts = g.assets().strings;
        if (const double left = clockLeft(w); left > 0) add(clockText(left));
        if (!status_.empty()) add(std::to_string(found_) + "/" + std::to_string(parts_.size()));
        add(std::to_string(score_.points()) + " ×" + std::to_string(score_.factor()));
        // Last, as this is the longest: a phone has room for about a hundred letters.
        std::string goal;
        for (const std::vector<EntityId>* list : {&second_, &first_})
            if (!list->empty() && goal.empty()) goal = texts.get(w.entities()[size_t(list->back())].fields.text("text"));
        add(goal);
        h.objective = std::move(line);
        h.way = h.way && !over_ && !h.dead;
    }

    bool holds(Game& g) override {
        if (!screen_) return false;
        for (const std::string& s : screen_->takeSounds()) g.sound(s, g.playerEye());
        if (!screen_->closed()) return true;
        screen_.reset();
        g.log("screen closed");
        if (Story* s = g.story()) s->setGameState(kLegendOver, 1);
        return false;
    }
    Screen* screen() override { return screen_ && !screen_->closed() ? screen_.get() : nullptr; }
    bool busy() override { return there_ != kNoEntity; }
    bool wakes() override { return fallen_ > 0 || over_; }

    // ----

    struct Callout {
        std::string text, sound;
    };

    double clockLeft(const World& w) const { return clock_ == kNoEntity ? 0 : legendClock(w, w.entities()[size_t(clock_)]); }

    static const Bandit* nearest(Game& g) {
        const Bandit* best = nullptr;
        float least = 1500;  // those farther off have not met him yet
        for (const auto& b : g.bandits()) {
            const Entity* e = g.world().get(b->entity());
            if (!e || !e->present() || b->dead() || !b->fighting() || !b->quarry()) continue;
            if (const float d = length(b->feet() - g.playerFeet()); d < least) least = d, best = b.get();
        }
        return best;
    }

    // The one with the shortest way from where he was when he had the last, until he has it or does not get there. Not one
    // that is farther away than the end: it lies behind him, and the way back may take longer than he has.
    const Entity* nextPart(Game& g) {
        World& w = g.world();
        if (const Entity* const end = clock_ != kNoEntity && g.seconds() >= asked_ ? w.get(end_) : nullptr) {
            asked_ = g.seconds() + 5;
            if (clockLeft(w) < kFights + double(wayTo(g, middle(*end)) / kPace)) return late_ = true, g.log("legend: no time for more"), nullptr;
        }
        const auto there = [&](EntityId id) { const Entity* e = w.get(id); return e && e->present() && std::find(given_.begin(), given_.end(), id) == given_.end(); };
        if (part_ != kNoEntity && there(part_)) {
            const float d = length(w.get(part_)->origin - g.playerFeet());
            if (d < near_ - 50) near_ = d, since_ = 0;
            if (since_ < kGivesUp) return w.get(part_);
            g.log("legend: gives up " + w.get(part_)->name);
            given_.push_back(part_);
        }
        part_ = kNoEntity;
        const Entity* const end = w.get(end_);
        float least = end ? wayTo(g, middle(*end)) : 1e9f;
        for (const EntityId id : parts_)
            if (const float far = there(id) ? wayTo(g, w.get(id)->origin) : 1e9f; far < least) least = far, part_ = id;
        near_ = 1e9f, since_ = 0;
        return part_ == kNoEntity ? nullptr : w.get(part_);
    }
    // Where the level points: the place that it named last, and what there is to be worked there. When he has been at all of
    // these, what it still waits for: the nearest of the lines that nobody has crossed yet. Guess; the levels lead one way.
    const Entity* nextPlace(Game& g) {
        World& w = g.world();
        const Vec3 feet = g.playerFeet();
        const auto at = [&](const Entity& e, float reach) { const Vec3 d = middle(e) - feet; return d.x * d.x + d.y * d.y < reach * reach && std::fabs(d.z) < 130; };
        if (const Entity* const e = w.get(next_)) {
            const auto* const t = dynamic_cast<const TriggerLogic*>(e->logic.get());
            const bool works = w.promptOf(*e) != nullptr, was = t ? !t->awake() || on(*e, feet) : !works && at(*e, kThere);
            const float d = length(middle(*e) - feet);
            if (d < near_ - 50) near_ = d, since_ = 0;
            const bool no = since_ >= kGivesUp && !was;
            if (no) g.log("legend: gives up " + e->name), left_.insert(next_), shut_ = t != nullptr;
            if (was || no || !e->present()) been_.insert(next_), next_ = kNoEntity;
            else if (g.seconds() < asked_) return e;
        } else if (g.seconds() < asked_) return nullptr;
        asked_ = g.seconds() + 2;
        EntityId to = kNoEntity;
        const auto open = [&](EntityId id) { return been_.count(id) == 0; };
        for (auto m = marks_.rbegin(); m != marks_.rend() && to == kNoEntity; ++m) {
            const Entity& mark = *w.get(*m);
            float least = kWorks;
            for (const Entity& e : w.entities())
                if (e.active && e.script && e.present() && open(e.id) && w.promptOf(e))
                    if (const float d = length(middle(e) - mark.origin); d < least) least = d, to = e.id;
            if (to == kNoEntity && open(*m)) to = *m;
        }
        if (to == kNoEntity) {
            float least = 1e9f;
            // Where a line could not be reached there is something to be worked first, as the wheels of the fire gates.
            if (shut_)
                for (const Entity& e : w.entities())
                    if (e.active && e.script && e.present() && open(e.id) && w.promptOf(e))
                        if (const float far = wayTo(g, middle(e)); far < least) least = far, to = e.id;
            // Not to and fro between two that are about as far.
            const bool worked = to != kNoEntity;
            if (const Entity* const now = worked ? nullptr : w.get(next_); now && dynamic_cast<const TriggerLogic*>(now->logic.get())) to = next_, least = wayTo(g, middle(*now)) / 2;
            if (!worked)
                for (const Entity& e : w.entities()) {
                    // Of two kinds: what hurts, is shot at or wants him to look somewhere is not for the arrow.
                    if (!e.active || !e.present() || !open(e.id) || (e.className != "idTrigger" && e.className != "idTrigger_Multiplayer") || (e.targets.empty() && e.fields.text("call").empty())) continue;
                    if (!static_cast<const TriggerLogic*>(e.logic.get())->awake()) continue;
                    if (const float far = wayTo(g, middle(e)); far < least) least = far, to = e.id;
                }
        }
        if (to != next_) near_ = 1e9f, since_ = 0, next_ = to, g.log("legend: to " + (to == kNoEntity ? std::string("nothing") : w.get(to)->name));
        return w.get(next_);
    }
    // The nearest case of ammunition while he is short of it. Each of them has one for all.
    const Entity* supplies(Game& g) {
        World& w = g.world();
        if (g.seconds() >= counted_) {
            counted_ = g.seconds() + 1;
            int rounds = 0;
            WeaponDef d;
            for (const Inventory::Weapon& own : g.inventory().weapons())
                if (readWeapon(*g.assets().decls, own.name, d) && !d.melee) rounds += own.clip + roundsFor(d, [&](const std::string& a) { return g.inventory().count(a); });
            const bool was = case_ != kNoEntity;
            case_ = kNoEntity;
            float least = kCase;
            if (rounds < kShort)
                for (const Entity& e : w.entities())
                    if (e.active && e.className == "idLoot_ItemCase" && noCase_.count(e.id) == 0 && w.promptOf(e))
                        if (const float far = wayTo(g, g.gripOf(e)); far < least) least = far, case_ = e.id;
            // Or it cannot be reached from here.
            if (case_ == kNoEntity || !was) caseNear_ = 1e9f, caseFor_ = 0;
            else if (const float d = length(g.gripOf(*w.get(case_)) - g.playerFeet()); d < caseNear_ - 50) caseNear_ = d, caseFor_ = 0;
            else if (quiet_ > 3 && ++caseFor_ > kGivesUp) g.log("legend: gives up " + w.get(case_)->name), noCase_.insert(case_), case_ = kNoEntity;
            if (case_ != kNoEntity && !was) g.log("legend: short of rounds, to " + w.get(case_)->name);
        }
        return w.get(case_);
    }
    // Some lines work again and again, so that they have done so does not show.
    static bool on(const Entity& e, Vec3 feet) { return e.clip && e.clip->touches(e.origin, e.axis, {feet - Vec3{16, 16, 0}, feet + Vec3{16, 16, 88}}); }
    float wayTo(Game& g, Vec3 at) {
        const NavMesh& nav = g.assets().nav;
        NavOptions o;
        o.snapDistance = 110;
        const NavHit hit = nav.empty() ? NavHit() : nav.nearest(at, 400);
        NavPath way;
        const bool all = hit && nav.findPath(g.playerFeet(), hit.position, o, scratch_, way) && way.complete;
        return all ? way.length() : way.length() + 3 * length(at - g.playerFeet());
    }
    static Vec3 middle(const Entity& e) { return e.clipBounds.valid() ? Vec3{e.clipBounds.center().x, e.clipBounds.center().y, e.clipBounds.min.z} : e.origin; }

    void tell(Game& g, const std::string& fiction) {
        const Field* const d = fiction.empty() ? nullptr : g.assets().decls->find("onlinefiction", fiction);
        if (const std::string said = d ? d->text("edit.voiceOver") : ""; !said.empty()) g.tell(said, g.playerEye(), kTeller, true, d->text("edit.voiceOverTalkerName"));
    }

    void finish(Game& g, bool won) {
        over_ = true, fallen_ = 0;
        const Field& f = g.world().get(there_)->fields;
        const StringTable& texts = g.assets().strings;
        const auto word = [&](const char* key, const char* otherwise) { const std::string s = texts.get(key); return s.empty() ? std::string(otherwise) : s; };
        ContestCard c;
        c.button = "Leave";
        c.title = won ? "Mission complete" : "Mission failed";
        c.subtitle = texts.get(f.text("legendTitle"));
        if (!won) c.subtitle = died_ ? word("#str_online_revive_self_solo_without_defib", "You died") : "The time is up";
        const auto fact = [&](std::string name, std::string value, Widget::Tone tone = Widget::Tone::Plain) { c.facts.push_back({std::move(name), std::move(value), tone}); };
        fact(word("#str_online_lotw_summary_time", "Time"), clockText(double(played_)));
        fact("Kills", std::to_string(score_.kills()));
        fact(word("#str_online_lotw_summary_headshotkills", "Headshots"), std::to_string(score_.heads()));
        fact(word("#str_online_lotw_summary_multikills", "Multi-kills"), std::to_string(score_.several()));
        if (!parts_.empty()) fact(status_.empty() ? word("#str_online_lotw_summary_collectibles", "Found") : word("#str_online_lotw_summary_auto_parts", "Found"), std::to_string(found_) + " / " + std::to_string(parts_.size()));
        fact(word("#str_online_lotw_summary_totalscore", "Score"), std::to_string(score_.points()));
        if (const LegendRules::Rank* r = won ? score_.rank() : nullptr) fact("Rank", texts.get(r->name), Widget::Tone::Good);
        g.log("legend: " + std::string(won ? "won" : died_ ? "lost, fallen" : "lost, out of time") + " after " + clockText(double(played_)) + ", kills " + std::to_string(score_.kills()) + ", heads " + std::to_string(score_.heads()) + ", falls " + std::to_string(score_.falls()) +
              ", found " + std::to_string(found_) + "/" + std::to_string(parts_.size()) + ", score " + std::to_string(score_.points()));
        tell(g, f.text(won ? "successFiction" : "failFiction"));
        screen_ = std::make_unique<ContestScreen>(std::move(c));
        g.log("screen opened");
    }

    float harm_ = float(TryOut().harm) / 100;
    EntityId there_ = kNoEntity, end_ = kNoEntity, clock_ = kNoEntity;
    LegendScore score_;
    Callout callouts_[size_t(LegendScore::Deed::Count)];
    std::vector<EntityId> parts_, first_, second_, marks_;  // what is on, the last one last: lines of the first and second kind, and places
    std::set<EntityId> been_;  // of those and of what else the arrow led to
    std::set<EntityId> left_;  // and of these what could not be reached
    EntityId next_ = kNoEntity, line_ = kNoEntity, thing_ = kNoEntity;
    EntityId case_ = kNoEntity;
    std::set<EntityId> noCase_;  // not to be reached when it was tried
    float caseNear_ = 1e9f, caseFor_ = 0;
    double counted_ = 0;  // when the rounds are counted again
    Vec3 across_;        // the way that leads over that line
    bool shut_ = false;  // it was a line that could not be reached
    std::string status_;
    int found_ = 0;
    float quiet_ = 0, fallen_ = 0, played_ = 0;
    bool over_ = false, died_ = false;
    EntityId part_ = kNoEntity;    // where the arrow leads
    std::vector<EntityId> given_;  // that he did not get to
    bool late_ = false;
    double asked_ = 0;  // when it is to be asked again whether there is time
    NavScratch scratch_;
    float near_ = 1e9f, since_ = 0;  // how near he has come to it, and for how long no nearer
    std::unique_ptr<ContestScreen> screen_;
};

}  // namespace

std::unique_ptr<GamePart> makeLegendPart() { return std::make_unique<LegendPart>(); }

}  // namespace rage::game
