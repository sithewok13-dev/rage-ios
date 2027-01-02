#include "engine/game/play/deeds.h"

#include <algorithm>
#include <cstdlib>
#include <set>

#include "engine/game/play/bandit.h"
#include "engine/game/play/part.h"
#include "engine/game/story/story.h"

namespace rage::game {
namespace {

constexpr size_t kMostNames = 2000;
constexpr int kMostCount = 1000000000;
constexpr const char* kEngineered = "RAGE_STAT_KILLS_WITH_ENGINEERED_ITEM";
constexpr const char* kSkill = "achievement/easiest";  // of the campaign, kept in it: 1 + the easiest difficulty there was

bool has(const std::string& s, const char* part) { return s.find(part) != std::string::npos; }
bool goodName(std::string_view s) {
    return !s.empty() && s.size() < 200 && std::all_of(s.begin(), s.end(), [](char c) { return c > 32 && c < 127; });
}

// idTarget_Achievement: a thing that is only for this, or a place that was found.
class AchievementLogic : public EntityLogic {
    void activate(World& world, Entity& self, EntityId activator) override {
        world.emit(Event::Type::Signal, self.id, activator, "achievement", self.fields.text("achievementInventory"));
    }
};

class DeedsPart : public GamePart {
public:
    const char* name() const override { return "achievements"; }
    void classes(World& world) override {
        world.registerClass("idTarget_Achievement", [] { return std::make_unique<AchievementLogic>(); });
    }
    void begin(Game& g) override {
        all_.clear();
        if (g.deeds() && g.story()) all_ = readAchievements(*g.assets().decls);
    }

    void event(Game& g, const Event& e) override {
        Deeds* const d = g.deeds();
        if (!d || !g.story() || e.type != Event::Type::Signal) return;
        if (e.text == "achievement") {
            // Each place once, however often he comes by.
            const Entity* const self = g.world().get(e.entity);
            if (!self) return;
            const std::string at = "at/" + g.assets().map + "/" + self->name;
            if (d->count(at) > 0) return;
            d->add(at);
            if (!e.text2.empty()) d->add("item/" + e.text2);
            else if (const std::string id = self->fields.text("triggerAchievementId"); !id.empty()) d->add("place/" + id);
        } else if (sameName(e.text, "bossMutantDead")) {
            d->most("met/giant", 1);
        } else if (e.text == "game complete") {
            d->add("RAGE_STAT_GAME_COMPLETED");
            d->add("RAGE_STAT_GAME_COMPLETED_DIFFICULTY_" + std::to_string(std::max(0, g.story()->gameState(kSkill) - 1)));
            look(g);
        }
    }

    void step(Game& g, const GameInput&) override {
        if (++ticks_ % 60 != 0) return;
        meet(g);
        if (all_.empty()) return;
        Story& s = *g.story();
        if (const int now = g.skill() + 1, before = s.gameState(kSkill); before == 0 || now < before) s.setGameState(kSkill, now);
        look(g);
    }

private:
    // What he has come across, looked at once a second.
    void meet(Game& g) {
        Deeds* const d = g.deeds();
        const Entity* const self = g.world().get(g.world().player());
        if (!d || !g.story() || !self || !self->actor) return;
        if (!g.driving() && g.story()->playSeconds() > 300) d->most("met/walk", 1);
        const float health = self->actor->health / std::max(1.0f, self->actor->maxHealth);
        if (!g.playerAlive()) d->most("met/down", 1), hurt_ = false;
        else if (health < 0.6f) hurt_ = true;
        else if (hurt_ && health > 0.95f) hurt_ = false, d->most("met/healed", 1);
        int many = 0;
        for (const auto& b : g.bandits()) {
            const Entity* e = g.world().get(b->entity());
            if (!e || !e->present() || b->dead() || b->friendly() || b->mutant() || !b->fighting()) continue;
            ++many;
            if (b->behindShield()) d->most("met/shield", 1);
        }
        if (many >= 5) d->most("met/crowd", 1);
    }
    void look(Game& g) {
        std::vector<const Achievement*> reached;
        if (!g.deeds() || !judge(all_, *g.deeds(), g, &reached)) return;
        for (const Achievement* a : reached) {
            g.log("achievement " + a->id);
            g.news("Achievement", g.assets().strings.get(a->title, a->id), 5);
        }
    }

    std::vector<Achievement> all_;
    int ticks_ = 0;
    bool hurt_ = false;
};

}  // namespace

// ---- Counting.

void Deeds::add(std::string_view name, int n) {
    if (n <= 0 || !goodName(name)) return;
    int& c = counts_[lowerName(name)];
    c = std::min(kMostCount, c + std::min(n, kMostCount - c));
    changed_ = true;
}

void Deeds::most(std::string_view name, int value) {
    if (value <= count(name) || !goodName(name)) return;
    counts_[lowerName(name)] = std::min(value, kMostCount);
    changed_ = true;
}

int Deeds::count(std::string_view name) const {
    const auto it = counts_.find(lowerName(name));
    return it == counts_.end() ? 0 : it->second;
}

bool Deeds::any(std::string_view beginning) const {
    const std::string name = lowerName(beginning);
    const auto it = counts_.lower_bound(name);
    return it != counts_.end() && it->first.compare(0, name.size(), name) == 0;
}

std::string Deeds::text() const {
    std::string out;
    for (const auto& [name, n] : counts_) out += name + " " + std::to_string(n) + "\n";
    return out;
}

Deeds Deeds::parse(std::string_view text) {
    Deeds out;
    while (!text.empty() && out.counts_.size() < kMostNames) {
        const std::string line(text.substr(0, text.find('\n')));
        text.remove_prefix(std::min(text.size(), line.size() + 1));
        const size_t gap = line.find(' ');
        if (gap == std::string::npos) continue;
        const long n = std::strtol(line.c_str() + gap + 1, nullptr, 10);
        if (n > 0 && n <= kMostCount) out.most(line.substr(0, gap), int(n));
    }
    out.changed_ = false;
    return out;
}

void Game::deed(std::string_view name, int n) {
    if (!options_.deeds || !options_.story) return;
    Deeds& d = *options_.deeds;
    d.add(name, n);
    // Won at each of the tables. Guess: the contests and the targets of the towns are no minigames.
    if (name.substr(0, 6) != "table/") return;
    for (const char* t : {"table/cards", "table/dice", "table/fillet", "table/strum"})
        if (d.count(t) == 0) return;
    d.most("RAGE_STAT_MINIGAME_WON_ALL_MINIGAMES", 1);
}

// Somebody died of what strikeBody did.
void Game::slain(Bandit& who, const HitBox* where, EntityId by, bool unaware, uint32_t kinds) {
    const Bandit* const killer = banditAt(by);
    const std::string with = killer && killer->controlled() ? "led " + std::to_string(by) : !means_.empty() ? means_ : by != world_->player() ? "" : driving() ? "vehicle" : inventory_.heldName();
    const bool head = where && has(where->damageGroup, "head");
    for (const auto& p : parts_) p->felled(*this, who, head, by, unaware, kinds, with);
    if (with.empty() || !options_.deeds || !options_.story) return;
    Deeds& d = *options_.deeds;
    if (by == world_->player() && with.compare(0, 7, "weapon/") == 0 && with != "weapon/fists") d.most("met/gun", 1);
    if (has(with, "doublebarrel")) d.most("met/doublebarrel", 1);
    if (has(with, "shotgun") || has(with, "grenade")) d.most("met/blast", 1);
    if (has(with, "wingstick")) d.most("met/wingstick", 1);
    const auto single = [&](const char* stat) { d.most(stat, ++killsWith_[with]); };
    if (has(with, "turret ")) single("RAGE_STAT_TURRET_SINGLE_MAX_KILLS"), d.add(kEngineered);
    else if (has(with, "bot ")) single("RAGE_STAT_SENTRY_BOT_SINGLE_MAX_KILLS"), d.add(kEngineered);
    else if (has(with, "bomb car ")) single("RAGE_STAT_BOMBCAR_SINGLE_MAX_KILLS"), d.add(kEngineered);
    else if (has(with, "led ")) single("RAGE_STAT_MIND_CONTROLLED_SINGLE_MAX_KILLS");
    else if (has(with, "crossbow") && unaware) d.add("RAGE_STAT_STEALTH_KILLS_CROSSBOW");
    else if (has(with, "wingstick") && head) d.add("RAGE_STAT_HEADSHOT_KILLS_WINGSTICK");
    else if (with == "weapon/rifle" && head) d.add("RAGE_STAT_HEADSHOT_KILLS_SNIPER");
    else if (with == "wheels" && who.mutant()) d.add("RAGE_STAT_VEHICLE_ROAD_KILLS");
    if (who.packed()) d.add("RAGE_STAT_JETPACKER_SHOT");
}

Means::Means(Game& game, std::string with) : game_(game), before_(std::exchange(game.means_, std::move(with))) {}
Means::~Means() { game_.means_ = std::move(before_); }

// ---- Achievements.

std::vector<Achievement> readAchievements(DeclLibrary& decls) {
    std::vector<Achievement> out;
    int missing = 0;
    for (int i = 1; i < 200 && missing < 10; ++i) {
        const Field* d = decls.find("achievement", (i < 10 ? "achievement_0" : "achievement_") + std::to_string(i));
        if (d) d = d->find("edit");
        if (!d) {
            ++missing;
            continue;
        }
        missing = 0;
        Achievement a;
        a.id = lowerName(d->text("id")), a.title = d->text("achievementName"), a.text = d->text("description");
        const auto count = [](const Field& f) { return int(clampf(float(f.number("count", 1)), 1, 1e8f)); };
        bool several = false;
        for (const Field* f : d->list("events")) {
            const std::string stat = f->text("stat");
            several |= has(stat, "_CHALLENGE_") || has(stat, "_COOP_") || has(stat, "_VDM_");
            a.stats.push_back({stat, count(*f)});
        }
        for (const Field* f : d->list("item")) a.items.push_back({f->text("itemDecl"), count(*f)});
        for (const Field* f : d->list("races")) a.races.push_back(f->text("raceName"));
        a.jobs = d->names("jobDecl"), a.places = d->names("trigger"), a.others = d->names("achievements");
        for (std::string& o : a.others) o = lowerName(o);
        a.allStats = d->boolean("allEventsRequired", true), a.allRaces = d->boolean("allRacesRequired", true);
        const bool any = !a.stats.empty() || !a.items.empty() || !a.races.empty() || !a.jobs.empty() || !a.places.empty() || !a.others.empty();
        if (!several && any && !a.id.empty()) out.push_back(std::move(a));
    }
    return out;
}

bool judge(std::vector<Achievement>& all, Deeds& deeds, Game& game, std::vector<const Achievement*>* reached) {
    Story* const story = game.story();
    bool news = false;
    for (Achievement& a : all) {
        // Of one thing that is to be done often, how often; of several, how many of them.
        std::vector<std::pair<int, int>> parts;
        const auto choice = [&](std::vector<std::pair<int, int>> some, bool each) {
            if (each || some.empty()) return void(parts.insert(parts.end(), some.begin(), some.end()));
            parts.push_back(*std::max_element(some.begin(), some.end(), [](const auto& x, const auto& y) { return double(x.first) / x.second < double(y.first) / y.second; }));
        };
        std::vector<std::pair<int, int>> some;
        for (const auto& s : a.stats) some.push_back({deeds.count(s.name), s.count});
        choice(std::move(some), a.allStats), some.clear();
        for (const std::string& r : a.races) some.push_back({deeds.count("won/" + r), 1});
        choice(std::move(some), a.allRaces);
        // A better plan took the place of the one before in the bag; that one was had all the same.
        std::set<std::string> outdone;
        for (const auto& i : a.items) {
            if (!story || i.name.rfind("inventory/recipes/", 0) != 0 || story->count(i.name) <= 0) continue;
            const Field* const plan = game.assets().decls->find("inventoryitem", i.name);
            const Field* const recipe = plan ? game.assets().decls->find("recipe", lowerName(plan->text("edit.recipe"))) : nullptr;
            if (recipe) outdone.insert(lowerName(recipe->text("edit.recipeToReplace")));
        }
        for (const auto& i : a.items) parts.push_back({std::max({story ? story->count(i.name) : 0, deeds.count("item/" + i.name), int(outdone.count(i.name))}), i.count});
        for (const std::string& j : a.jobs) parts.push_back({story && story->jobs().state(j) == JobState::Completed, 1});
        for (const std::string& p : a.places) parts.push_back({deeds.count("place/" + p), 1});
        for (const std::string& o : a.others) parts.push_back({deeds.count("reached/" + o), 1});
        a.have = 0, a.need = int(parts.size());
        for (const auto& [have, need] : parts) a.have += have >= need;
        if (parts.size() == 1) a.have = std::min(parts[0].first, parts[0].second), a.need = parts[0].second;
        const bool before = deeds.count("reached/" + a.id) > 0;
        a.done = before || a.have >= a.need;
        if (a.done) a.have = a.need;
        if (!a.done || before) continue;
        deeds.add("reached/" + a.id);
        news = true;
        if (reached) reached->push_back(&a);
    }
    return news;
}

std::unique_ptr<GamePart> makeDeedsPart() { return std::make_unique<DeedsPart>(); }

}  // namespace rage::game
