#include "engine/game/play/bandit.h"

#include "engine/game/play/game.h"
#include "engine/game/play/gun_fitting.h"
#include "engine/game/play/large_way.h"
#include "engine/game/world/entities.h"
#include "engine/render/wounds.h"

namespace rage::game {
namespace {

// Nothing in the data gives these in a form that is understood; they are chosen by how it plays.
constexpr float kSetOutAgain = 6;  // seconds
constexpr float kFallsForGood = 2;  // seconds, and faster than this in units per second
constexpr float kFallsFast = 1000;
constexpr float kPatience = 5;  // seconds at a post without a shot. Guess
constexpr float kPostNear = 600;                              // a place to guard is no further away
constexpr float kLookout = 4000;                              // the most a lookout sees
constexpr float kSteady = 0.12f;                               // a marksman's share of the spread
constexpr float kFromFar = 16000;                             // the same where the player is a marksman himself, and so are others
constexpr float kShoutRange = 700;                            // companions within this come too
constexpr float kPistolRange = 850, kRifleRange = 1200;       // opens fire within these
constexpr float kGunBarred = 5;                              // seconds that he looks for a place where nothing is before his gun
constexpr float kAnswers = 1.7f;                             // and under fire within so many times as much
constexpr float kTooClose = 130;
constexpr float kCoverNear = 650;                             // goes no further than this to hide
constexpr float kGateReach = 32, kGateWait = 25;             // of a traversal to come in by; seconds until it takes another way
constexpr float kLoseAfter = 9, kTrail = 12;                  // seconds without seeing the player
constexpr float kWalk = 88, kRun = 230;
constexpr size_t kCorners = 3;                                     // that somebody searches before giving up
constexpr float kCornerNear = 1000, kCornerAt = 3, kCornerOn = 14;  // from where the player was last; seconds there, and on the way at most
constexpr float kMutantRun = 340;                             // a little faster than the player can
constexpr float kBestSpread = 3.0f, kFirstSpread = 7.0f;      // degrees, after and before taking aim

// Entities name a clip by its place, ".../pipe_relaxed/idle", the models by alias, "pipe/relaxed/idle".
std::string aliasOf(const std::string& name) {
    const size_t last = name.rfind('/');
    if (last == std::string::npos || last == 0) return {};
    const size_t folder = name.rfind('/', last - 1);
    if (folder == std::string::npos) return {};
    std::string set = name.substr(folder + 1, last - folder - 1);
    std::replace(set.begin(), set.end(), '_', '/');
    return set + name.substr(last);
}

float yawTo(Vec3 from, Vec3 to) { return std::atan2(to.y - from.y, to.x - from.x); }
float flat(Vec3 v) { return std::sqrt(v.x * v.x + v.y * v.y); }
bool isHandGun(const WeaponDef& w) { return !w.melee && w.clipSize > 1; }

}  // namespace

const char* stateName(Bandit::State s) {
    static const char* names[] = {"idle", "enter", "notice", "chase", "shoot", "strike", "throw", "cover", "search", "traverse", "react", "own", "dead"};
    return names[size_t(s)];
}

Bandit::Bandit(Game& game, const Entity& e) : entity_(e.id) {
    const GameAssets& assets = game.assets();
    model_ = assets.model(e.fields.text("renderModelInfo.model"));
    // The first weapon goes into the right hand, one made for the left into that, and one that is put away
    // is for throwing, or a gun that is only drawn for a fight.
    std::string away;
    WeaponDef club, holstered;  // of one who draws it when it comes to it, having nothing else
    for (const Field* item : e.fields.list("startingInventory")) {
        const std::string name = item->text("inventoryDecl");
        const bool stowed = item->text("startSlot") == "HOLSTERED";
        WeaponDef w;
        if (isThrowable(name)) {
            if (grenades_ == 0 && readProjectile(*assets.decls, projectileOf(*assets.decls, name), grenade_)) grenades_ = std::max(1, int(item->number("count", 1)));
        } else if (isWeapon(name) && readWeapon(*assets.decls, name, w, {}, game.skill() >= kHard ? game.skill() : 1)) {
            if (weapon_.name.empty() && !stowed) weapon_ = std::move(w);
            else if (stowed && w.melee && club.name.empty()) club = std::move(w);
            else if (stowed && isHandGun(w) && holstered.name.empty()) holstered = std::move(w);
            else if (stowed) away = away.empty() ? w.projectile : away;
            else if (model_ && !second_ && (left_ = model_->model.def.tag(w.worldModel, "left_hand"))) second_ = assets.model(w.worldModel);
        }
    }
    if (weapon_.name.empty() && !holstered.name.empty()) weapon_ = std::move(holstered), stowed_ = true;
    if (weapon_.name.empty() && away.empty()) weapon_ = std::move(club);
    // Meanwhile a tool, such as a broom, which most of those without any weapon have, too. Beside a gun only in the hand that is free.
    const bool free = weapon_.name.empty() || stowed_;
    if (free || !second_)
        for (const Field* item : e.fields.list("startingInventory")) {
            const std::string name = item->text("inventoryDecl");
            const Field* thing = item->text("startSlot") != "EQUIPPED" || isWeapon(name) || isThrowable(name) ? nullptr : assets.decls->find("inventoryitem", name);
            const std::string mesh = thing && !thing->boolean("edit.initiallyHidden") ? lowerName(thing->text("edit.thirdPersonStatic")) : std::string();
            if (mesh.empty() || !model_) continue;
            const bool left = thing->text("edit.equipSlot") == "EQUIP_LEFT_HAND";
            if (!free && !left) continue;
            const char* const where = left ? "left_hand" : "right_hand";
            if ((toolHand_ = model_->model.def.tag(mesh, where))) {
                tool_ = mesh, beside_ = !free;
                break;
            }
        }
    hasMissile_ = readProjectile(*assets.decls, away.empty() ? weapon_.projectile : away, missile_);
    traits_ = readTraits(*assets.decls, e.fields, weapon_.animPrefix, game.skill());
    if (weapon_.melee && !away.empty()) traits_.throws = hasMissile_;
    throwWait_ = game.random(0.3f, 1) * traits_.throwMin;
    leapWait_ = game.random(0, traits_.leapWaitMin);
    clip_ = weapon_.clipSize;
    gun_ = assets.model(weapon_.worldModel);
    if (model_) hand_ = model_->model.def.tag(weapon_.worldModel, "right_hand");
    for (const Field* g : e.fields.list("actorEditable.damageGroups"))
        damageScales_[lowerName(g->text("groupName"))] = float(g->number("damageScale", 1));
    // A routine is an action script; the clips it loops are all that matters here. They are named by state,
    // ".../pipe_relaxed/idle", while the model calls that one "pipe/relaxed/idle".
    for (const Field* a : e.fields.list("aiEditable.spawnSettings.actionScript")) {
        if (a->text("eventName") != "action_LoopAnim") continue;
        for (const Field* p : a->list("parms")) {
            std::string name = p->text("strVal");
            std::replace(name.begin(), name.end(), ':', '/');
            const std::string alias = aliasOf(name);
            if (!alias.empty()) routine_ = alias;
            if (alias.empty() || !model_ || clip(game, alias)) continue;
            // Some name one that is nowhere: the one of the model that begins like it ("sweeping", "sweepingwithbroom").
            const std::string last = lowerName(alias.substr(alias.rfind('/') + 1));
            const auto& known = model_->model.def.aliases;
            for (size_t i = 0; i < known.size() && last.size() > 4; ++i)
                if (const std::string other = lowerName(known[i].name); other.compare(other.rfind('/') + 1, last.size(), last) == 0) {
                    routine_ = known[i].name;
                    break;
                }
        }
    }
    // The order that starts it off says what the mission wants of it.
    // Some only if their group is in a fight already when they come: else they would rouse those they stand with.
    ifRoused_ = e.fields.boolean("aiEditable.spawnSettings.onlyIfGroupAlerted");
    alertAtOnce_ = !ifRoused_ && !e.fields.text("aiEditable.spawnSettings.initialState").empty();
    if (const auto web = assets.moves.find(lowerName(e.fields.text("aiConstants.animation.animWebs.animWebs[0]"))); web != assets.moves.end()) moves_ = web->second;
    // Or he is put to a place where something is done: the first of its clips is what he does there, as with people in towns.
    for (const std::string& t : e.targets) {
        const Entity* const place = routine_.empty() ? game.world().find(t) : nullptr;
        if (!place || place->className != "idActionNode" || length(place->origin - e.origin) >= 48) continue;
        const std::vector<const Field*> does = place->fields.list("anims");
        std::string name = does.empty() ? "" : does[0]->text("animWebNode");
        std::replace(name.begin(), name.end(), ':', '/');
        std::string alias = aliasOf(name);
        if (!alias.empty() && !clip(game, alias) && moves_) alias = moves_->clipOf(name);  // most have an alias of the same name besides
        if (!alias.empty() && clip(game, alias)) routine_ = alias;
    }
    std::string entrance = e.fields.text("aiEditable.spawnSettings.entranceAnimPath");
    if (entrance.empty()) entrance = e.fields.text("aiEditable.spawnSettings.entranceAnim");
    // Or his script begins with it.
    if (entrance.empty() && moves_)
        for (const Field* step : e.fields.list("aiEditable.spawnSettings.actionScript")) {
            const std::string what = lowerName(step->text("eventName"));
            if (what.compare(0, 13, "action_moveto") == 0 || what == "action_trigger" || !entrance.empty()) break;
            if (what != "action_waitforanim") continue;
            for (const Field* q : step->list("parms"))
                if (const std::string way = q->text("strVal"); moves_->find(way, weapon_.animPrefix, true) >= 0) entrance = cameBy_ = way, alertAtOnce_ = true;
        }
    if (!entrance.empty()) {
        // Ways into the level are among the traversals.
        if (const int move = moves_ ? moves_->find(entrance, weapon_.animPrefix, true) : -1; move >= 0) entrance_ = moves_->chain(move, game.rng());
        if (entrance_.empty() || !clip(game, entrance_[0])) entrance_ = {aliasOf(entrance)};
        if (!clip(game, entrance_[0])) entrance_ = {weapon_.animPrefix + "/traversal/" + entrance.substr(entrance.rfind('/') + 1)};
        // Some have one set for all weapons, and some of those say how they end.
        if (!clip(game, entrance_[0])) entrance_ = {entrance_[0].substr(entrance_[0].find("/traversal/") + 1)};
        if (!clip(game, entrance_[0])) entrance_[0] += "stand";
        if (!clip(game, entrance_[0])) entrance_.clear(), cameBy_.clear();
    }
    // The large ones name no faction.
    mutant_ = e.fields.text("factionType") == "FACTIONTYPE_MUTANT" || lowerName(e.fields.text("renderModelInfo.model")).compare(0, 8, "mutants/") == 0;
    if (mutant_ && weapon_.name.empty()) weapon_.melee = true;  // nothing but their arms
    fades_ = mutant_ ? float(e.fields.number("aiEditable.death.fadeOutTime")) : 0;
    large_ = sameName(e.fields.text("aiConstants.movement.aasName"), "aas_monster96");
    // None at all means that it notices nobody by itself: those who are about something else, for the player to come upon.
    if (e.fields.find("aiEditable.perception.actorPerceptionRadius")) blind_ = !alertAtOnce_ && e.fields.number("aiEditable.perception.actorPerceptionRadius") <= 1;
    // Few have this: those who guard a road from above. Thousands of units further than anybody could aim.
    lookout_ = clampf(float(e.fields.number("aiEditable.perception.actorPerceptionRadius")), 0, game.stand() ? kFromFar : kLookout);
    sniper_ = !game.stand() || lowerName(e.fields.text("aiEditable.behaviors.decl")).find("sniper") != std::string::npos;
    turret_ = e.fields.boolean("aiEditable.movement.turretMode");
    returns_ = e.fields.boolean("aiEditable.spawnSettings.returnToSpawnPos", true);
    group_ = e.fields.text("aiEditable.groupName");

    const Vec3 size = e.fields.vector("clipModelInfo.size", {48, 48, 96});
    tuning_.capsule.radius = clampf(std::min(size.x, size.y) * 0.4f, 4, 64);
    tuning_.capsule.height = clampf(size.z * 0.85f, 2 * tuning_.capsule.radius, 200);
    whole_ = tuning_.capsule;
    tuning_.stepHeight = 20;
    tuning_.gravity = 1066;
    tuning_.walkSpeed = kWalk;
    eyeHeight_ = e.fields.vector("actorConstants.perception.eyeOffset", {0, 0, 90}).z;
    // The whole angle, as settlers have up to 360 of it.
    if (const float view = float(e.fields.number("aiEditable.perception.fieldOfView.value")); view >= 1) halfView_ = radians(std::min(view, 360.0f)) / 2;
    wanders_ = clampf(float(e.fields.number("aiEditable.movement.wanderRadius")), 0, 2000);
    maxSpeed_ = float(e.fields.number("aiConstants.movement.moveSpeed.maxRange", 260));
    turnRate_ = radians(float(e.fields.number("aiConstants.movement.bodyTurnRate.maxRange", 360)));
    run_ = std::min(kRun, maxSpeed_);
    if (mutant_) {
        // They run as their animations do, each in its own way.
        std::vector<std::string> ways;
        for (const char* w : {"combat/runforward", "combat/runforward_a1", "combat/runforward_a2", "combat/runforward_b1", "combat/runforward_b2", "combat/runforward_b3"})
            if (!named(game, w).empty()) ways.push_back(w);
        if (!ways.empty()) running_ = ways[size_t(e.id) % ways.size()];
        const std::shared_ptr<const AnimClip> c = clip(game, named(game, ways.empty() ? "combat/walkforward" : running_));
        if (c && c->seconds() > 0.1f) run_ = clampf(flat(c->endRoot().translation) / c->seconds(), 60, kMutantRun);
    }
    if (moves_)
        for (const AasTraversal& t : nav(game).traversals()) moveOf_.push_back(moves_->find(t.animation, weapon_.animPrefix));
    home_ = motion_.feet = before_ = placeOf(game, e);
    findFloor(game);
    homeYaw_ = yaw_ = yawBefore_ = std::atan2(e.axis.x.y, e.axis.x.x);
    health_ = e.actor ? e.actor->maxHealth : 100;
    healthBefore_ = e.actor ? e.actor->health : health_;
    // Everybody leaves pulses out unless his own fields say that he leaves out nothing.
    const Field* const spared = e.fields.find("aiEditable.death.ignoreDamageType");
    electric_ = spared && !spared->block && spared->value.empty();
    canLimp_ = !mutant_ && e.fields.boolean("aiEditable.death.canBecomeInjured") && game.random(0, 1) < traits_.wounded;
    senseWait_ = game.random(0, 0.15f);
    voiceWait_ = game.random(4, 20);

    // Follow the chain of path nodes that its first target starts.
    if (!e.targets.empty()) {
        std::set<EntityId> seen;
        const Entity* at = game.world().find(e.targets[0]);
        while (at && at->className.find("Path") != std::string::npos && seen.insert(at->id).second) {
            patrol_.push_back(at->id);
            at = at->targets.empty() ? nullptr : game.world().find(at->targets[0]);
        }
    }
    becomeKind(game, e);
    if (const People* p = game.people(); p && model_ && !e.fields.text("npcName").empty()) {
        std::vector<std::shared_ptr<const AnimClip>> shapes;
        for (const std::string& s : p->mouthShapes()) shapes.push_back(clip(game, s));
        mouth_.take(model_->model.skeleton, std::move(shapes));
    }
    friendly_ = !game.hostile(e.id, game.world().player());
    quarry_ = quarryOf(game);
    foe_.id = friendly_ ? kNoEntity : game.world().player();
    foe_.isPlayer = !friendly_, foe_.feet = game.playerFeet(), foe_.eye = game.playerEye(), foe_.alive = !friendly_;
    enter(game, State::Idle);
}

std::shared_ptr<const AnimClip> Bandit::clip(const Game& game, const std::string& alias, size_t variation) const {
    return model_ && game.assets().anims ? game.assets().anims(model_->model.def, alias, variation) : nullptr;
}

std::string Bandit::facts() const {
    char s[512];
    std::snprintf(s, sizeof s, "%s%s%s%s%s%s%s%s%s%s grenades %d armour %d named %zu home %.0f %.0f %.0f", stateName(state_), friendly_ ? " friendly" : "", quarry_ ? " quarry" : "",
                  blind_ ? " blind" : "", sent_ ? " sent" : "", limps_ ? " limps" : "", stowed_ ? " stowed" : "", unarmed_ ? " unarmed" : "", told_.on ? " told" : "", returns_ ? " returns" : "", grenades_,
                  armour_.pieces(), named_.size(), double(home_.x), double(home_.y), double(home_.z));
    return s;
}

void Bandit::play(Game& game, const std::string& alias, bool loop, float fade) {
    if (alias_ == alias && loop) return;
    std::shared_ptr<const AnimClip> c = clip(game, alias, loop ? 0 : size_t(game.rng()() % 7));
    if (!c && loop) c = clip(game, named(game, "combat/idle"));
    alias_ = alias;
    player_.speed = 1;
    player_.play(std::move(c), loop, fade);
}

const std::string& Bandit::named(const Game& game, const std::string& what) {
    const auto [it, fresh] = names_.try_emplace(what);
    if (fresh)
        for (const std::string& alias : {weapon_.animPrefix + "/" + what, what}) {
            // Some that nobody uses are a single frame long.
            const std::shared_ptr<const AnimClip> c = clip(game, alias);
            if (!c || (c->seconds() < 0.1f && it->second.empty() && alias != what)) continue;
            it->second = alias;
            break;
        }
    return it->second;
}

void Bandit::enter(Game& game, State s) {
    if (state_ == State::Dead || (told_.on && !heeds(game, s))) return;
    if (state_ == State::Enter && s != State::Enter) game.silence(uint64_t(entity_));  // the zipline's hum
    const bool fought = fighting();
    huntsOn_ = false;
    state_ = s;
    inState_ = 0;
    path_.points.clear();
    repath_ = 0;
    wish_ = {};
    game.world().setInCombat(entity_, fighting());
    if (s == State::Shoot) burst_ = 0, pause_ = game.random(0.1f, 0.5f), strafeWait_ = game.random(1, 2.5f);
    if (s == State::Strike || s == State::Throw) struck_ = thrown_ = strikeMoves_ = false, strikeFor_ = 0;
    if (s == State::Search && fought) say(game, "awareness.enemyLost");
    if (s == State::Cover || s == State::Throw || s == State::Strike)
        if (const Entity* e = game.world().get(entity_)) game.log(std::string(stateName(s)) + " " + e->name);
    if (s != State::Dead) empty_ = false;
    if (s == State::Chase || s == State::Shoot || s == State::Strike || s == State::Throw || s == State::Cover) stowed_ = false;
    leaned_ = {}, hop_ = 0;
    corner_ = {}, looked_ = false;
    if (s == State::Idle || s == State::Notice) corners_.clear(), searched_ = 0;
}

// Some are placed a little under the open ground, where they would fall forever.
Vec3 Bandit::standing(Game& game, Vec3 feet) {
    TraceHit hit;
    if (game.solids().trace(feet + Vec3{0, 0, 10}, feet - Vec3{0, 0, 300}, kShotContents, hit)) {
        // At the edge of a rock, within it: on top, if one can walk there and not below.
        const NavMesh& paths = game.assets().nav;
        if (feet.z - hit.position.z < 100 || paths.empty() || paths.nearest(hit.position, 60)) return feet;
        const NavHit top = paths.nearest(feet, 150);
        return top && top.position.z > feet.z && flat(top.position - feet) < 40 ? top.position : feet;
    }
    if (!game.solids().trace(feet + Vec3{0, 0, 120}, feet, kShotContents, hit)) {
        // In a hollow under the floor, from where nobody should fall out of the level.
        const NavHit floor = game.assets().nav.empty() ? NavHit() : game.assets().nav.nearest(feet, 250);
        return floor ? floor.position : feet;
    }
    return hit.position + Vec3{0, 0, 1};
}

// Everybody whom one spawner made calls the same place home. They must not stand in each other there.
Vec3 Bandit::roomNear(Game& game, Vec3 at) const {
    const auto taken = [&](Vec3 p) {
        for (const std::unique_ptr<Bandit>& b : game.bandits()) {
            const Entity* e = b.get() == this || b->dead() ? nullptr : game.world().get(b->entity());
            if (e && e->present() && flat(b->feet() - p) < b->capsule().radius + whole_.radius + 8 && std::fabs(b->feet().z - p.z) < whole_.height) return true;
        }
        return false;
    };
    if (!taken(at)) return at;
    const NavMesh& nav = game.assets().nav;
    for (const float far : {60.0f, 110.0f, 160.0f})
        for (int i = 0; i < 8; ++i) {
            const Vec3 to = at + Vec3{std::cos(float(i) * kPi / 4), std::sin(float(i) * kPi / 4), 0} * far;
            if (nav.empty()) {
                if (!taken(to) && game.solids().sees(at + Vec3{0, 0, 40}, to + Vec3{0, 0, 40})) return to;
            } else if (const NavWalk w = nav.walkStraight(at, to); w.reached && !taken(w.end)) {
                return w.end;
            }
        }
    return at;
}

Vec3 Bandit::placeOf(Game& game, const Entity& self) const {
    const Vec3 at = standing(game, self.origin);
    return self.id > game.world().player() && self.bindParent == kNoEntity ? roomNear(game, at) : at;
}

// Some floors have a clip surface for the player only: then it walks on that.
void Bandit::findFloor(Game& game) {
    TraceHit hit;
    const Vec3 from = motion_.feet + Vec3{0, 0, 10}, to = motion_.feet - Vec3{0, 0, 60};
    const bool own = game.solids().trace(from, to, kContentsSolid | kContentsMonsterClip, hit);
    mover_ = !own && game.solids().trace(from, to, kContentsPlayerClip, hit) ? Mover::Player : Mover::Character;
}

void Bandit::show(Game& game) {
    // Those the mission sends in the middle of a fight come for the player.
    const Entity* e = game.world().get(entity_);
    if (e) motion_.feet = before_ = home_ = placeOf(game, *e), findPost(game, *e);
    if (e) findFloor(game);
    if (e && e->fields.boolean("aiEditable.startInDropState") && dropFrom(game, e->origin)) return;
    if (ifRoused_ && e && e->actor && !e->actor->group.empty())
        for (const std::unique_ptr<Bandit>& b : game.bandits()) {
            const Entity* o = b.get() != this && b->fighting() ? game.world().get(b->entity()) : nullptr;
            if (o && o->present() && o->actor && o->actor->group == e->actor->group) alertAtOnce_ = true;
        }
    wasSent();
    if (alertAtOnce_ && e && !friendly_) {
        lastKnown_ = foe_.feet = game.playerFeet();
        sinceSeen_ = 0;
        if (entrance_.empty()) return findGate(game, *e), enter(game, State::Chase);
        // They wait inside pipes and behind walls, where there need not be a floor.
        motion_.feet = before_ = e->origin;
        startWay(game, State::Enter, entrance_, e->origin, yaw_, nullptr);
    }
}

// Those who come with a combatHintClass are meant for a place marked with it, as the guards of the barricade.
void Bandit::findPost(Game& game, const Entity& self) {
    const std::string wanted = self.fields.text("aiEditable.behaviors.combatHintClass", self.fields.text("aiEditable.movement.combatHintClass"));
    if (wanted.empty() || alertAtOnce_ || turret_) return;
    float best = kPostNear;
    for (const Entity& e : game.world().entities()) {
        if (e.className != "idAICombatHint" || !e.active || !sameName(e.fields.text("hintClass"), wanted) || e.fields.text("combatHintType") != "COMBAT_HINT_DEFENSE_POINT") continue;
        const float d = flat(e.origin - motion_.feet);
        if (d >= best || std::fabs(e.origin.z - motion_.feet.z) > 90) continue;
        best = d, home_ = e.origin, homeYaw_ = std::atan2(e.axis.x.y, e.axis.x.x), guards_ = returns_ = true;
    }
}

// Levels have marks for where to look for somebody: into this corner, up there, behind that. Those nearest to where the
// player was last come first, and each is for one of them.
bool Bandit::lookElsewhere(Game& game) {
    if (!searching(game) || (corners_.size() >= kCorners && searched_ > traits_.searches)) return false;
    const NavMesh& nav = this->nav(game);
    if (nav.empty()) return false;
    std::vector<std::pair<float, const Entity*>> near;
    for (const Entity& e : game.world().entities()) {
        if (!e.active || (e.className != "idAISearchHintAuto" && e.className != "idAISearchHintAnimation") || flat(e.origin - lastKnown_) > kCornerNear || std::fabs(e.origin.z - lastKnown_.z) > 200) continue;
        if (std::find(corners_.begin(), corners_.end(), e.id) != corners_.end()) continue;
        if (std::any_of(game.bandits().begin(), game.bandits().end(), [&](const std::unique_ptr<Bandit>& b) { return b.get() != this && !b->dead() && b->corner_.mark == e.id; })) continue;
        near.push_back({flat(e.origin - lastKnown_) + 0.5f * flat(e.origin - motion_.feet), &e});
    }
    std::sort(near.begin(), near.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    thread_local NavScratch scratch;
    NavPath path;
    const NavOptions options = ways(game);
    for (size_t i = 0; i < near.size() && i < 4; ++i) {
        const Entity& e = *near[i].second;
        if (!nav.findPath(motion_.feet, e.origin, options, scratch, path) || !path.complete) continue;
        const std::string look = lowerName(e.fields.text("searchAnim"));
        const bool any = e.className == "idAISearchHintAuto";
        corner_ = {e.id, e.origin, any ? yawTo(motion_.feet, e.origin) : std::atan2(e.axis.x.y, e.axis.x.x), any ? 1.4f : 0.5f, 0, 0};
        if (look.find("left") != std::string::npos) corner_.yaw += 0.6f;
        if (look.find("right") != std::string::npos) corner_.yaw -= 0.6f;
        corners_.push_back(e.id);
        game.log("searches at " + e.name);
        say(game, "chatter.searchChatter", 0.6f);
        path_.points.clear(), repath_ = 0;
        return true;
    }
    if (searched_ >= traits_.searches) return false;
    // The level names no more places, but it is not time to give up: somewhere about there.
    for (int i = 0; i < 4; ++i) {
        const float a = game.random(-kPi, kPi), far = kCornerNear * std::sqrt(game.random(0.05f, 0.6f));
        const NavHit to = nav.nearest(lastKnown_ + Vec3{std::cos(a) * far, std::sin(a) * far, 0}, 100);
        if (!to || !nav.findPath(motion_.feet, to.position, options, scratch, path) || !path.complete) continue;
        corner_ = {entity_, to.position, yawTo(motion_.feet, to.position), 1.4f, 0, 0};
        say(game, "searching.continueSearch");
        path_.points.clear(), repath_ = 0;
        return true;
    }
    return false;
}

bool Bandit::searching(const Game&) const { return !mutant_ && !stays_ && !guards_ && !holds() && !turret_ && !large_; }

void Bandit::calm(Game& game) {
    if (dead() || sits_ || told_.on) return;
    // Outside it would stay for good, as it comes in only once.
    if (state_ == State::Enter || (state_ == State::Traverse && way_.comes)) return;
    dropping_ = pack_ = jets_ = false;
    notice_ = 0, sees_ = false, sinceSeen_ = 1e9f, clip_ = weapon_.clipSize, reload_ = 0, burst_ = 0;
    const Entity* e = game.world().get(entity_);
    motion_ = CharacterMotion();
    motion_.feet = before_ = e && e->bindParent != kNoEntity ? e->origin : roomNear(game, home_);
    yaw_ = yawBefore_ = homeYaw_;
    patrolAt_ = 0;
    tuning_.capsule = whole_, squeeze_ = 0, gateFor_ = 0;
    path_.points.clear(), repath_ = 0;
    if (kind_) kind_->calm();  // or it would wait for the end of a blow that nobody plays any more
    enter(game, State::Idle);
}

// Levels let a great one in and shut the gate behind it. Back at its post it would stand behind that for good, and a
// fight that has to be won would never end.
void Bandit::moveHome(Game& game) {
    const NavMesh& nav = game.assets().nav;
    if (dead() || sits_ || told_.on || nav.empty() || flat(home_ - motion_.feet) < 150) return;
    NavOptions options;
    NavScratch scratch;
    NavPath path;
    if (!nav.findPath(motion_.feet, home_, options, scratch, path) || !path.complete) return;  // it leapt, or came by a rope
    options.obstacles = game.solids().obstacles().data();
    options.obstacleCount = game.solids().obstacles().size();
    const bool any = nav.findPath(motion_.feet, home_, options, scratch, path);
    if (any && path.complete) return;
    home_ = any && !path.points.empty() ? path.points.back().position : motion_.feet, homeYaw_ = yaw_;
}

void Bandit::sit(Game& game, Vec3 feet, float yaw, bool stands) {
    if (!sits_) before_ = feet, yawBefore_ = yaw;
    sits_ = true, stands_ = stands;
    errand_.reset();
    motion_.feet = feet, motion_.velocity = {}, motion_.stepOffset = 0, motion_.grounded = true;
    yaw_ = yaw;
    posed_ = false;
    if (dead() && alias_ != death_) {  // on an earlier visit
        play(game, death_, false, 0);
        if (player_.clip()) player_.update(player_.clip()->seconds() + 1);
    }
}

void Bandit::leave(Game& game) {
    if (!sits_ || !stands_) return;
    sits_ = stands_ = false;
    if (dead()) return;
    weapon_ = own_, gun_ = ownGun_, second_ = ownSecond_;
    clip_ = weapon_.clipSize, reload_ = 0;
    motion_.grounded = false;
    lastKnown_ = game.playerFeet(), sinceSeen_ = 0;
    enter(game, game.playerAlive() ? State::Chase : State::Idle);
}

void Bandit::errand(Game& game, const Vec3* goal) {
    if (goal && !errand_ && state_ != State::Chase && !dead()) enter(game, State::Chase);  // not from the middle of a leap
    if (goal && !dead()) errand_ = *goal;
    else errand_.reset();
}

void Bandit::stand(Game& game) {
    if (!sits_) return;
    sits_ = false;
    motion_.velocity = {}, motion_.grounded = false;
    before_ = motion_.feet, yawBefore_ = yaw_;
    home_ = standing(game, motion_.feet), homeYaw_ = yaw_;
    pathGoal_ = home_;
    if (dead()) return;
    alias_.clear();
    if (alertAtOnce_) lastKnown_ = game.playerFeet(), sinceSeen_ = 0, enter(game, State::Chase);
    else if (const Entity* e = game.world().get(entity_)) findPost(game, *e);
}
bool Bandit::tag(std::string_view prop, std::string_view name, Mat4& out) {
    const JointTag* t = model_ ? model_->model.def.tag(prop, name) : nullptr;
    if (!t) return false;
    pose();
    out = placement(1) * toMat4(toMatrix(tagTransform(*t, model_->model.skeleton, joints_)));
    return true;
}

void Bandit::perform(Game& game, const std::string& alias, bool loop, float fade) {
    if (!dead()) play(game, alias, loop, fade);
}

void Bandit::hear(Game& game, Vec3 where) {
    if (dead() || fighting() || sits_) return;
    lastKnown_ = where;
    sinceSeen_ = 0;
    say(game, "awareness.heardSomething", 0.6f);
    enter(game, State::Notice);
}

void Bandit::perceive(Game& game, float dt) {
    sinceSeen_ += dt;
    senseWait_ -= dt;
    if (senseWait_ > 0) return;
    senseWait_ += 0.15f;
    sees_ = false;
    if (!foe_.alive || (foe_.isPlayer && (game.spared() || game.phase() == Game::Phase::Cinematic))) return;
    const Vec3 target = foe_.eye, from = eye(), d = target - from;
    const float distance = length(d), range = std::max(kSightRange, lookout(game)) * (foe_.low && !fighting() ? 0.55f : 1);
    if (distance > range && !fighting()) return;
    // On his stand the player is hidden where the level says so.
    if (game.stand() && foe_.isPlayer && !fighting() && distance > range * attention(game, foe_.feet)) return;
    const bool alarmed = fighting() || state_ == State::Search;
    if (alarmed || distance < kTouches) blind_ = false;
    if (blind_) return;
    if (!alarmed && distance > 70 && lookout_ < kSightRange && std::fabs(std::remainder(yawTo(from, target) - yaw_, 2 * kPi)) > halfView_) return;
    const Vec3 middle = foe_.feet + (target - foe_.feet) * 0.6f;
    if (!game.solids().sees(from, target) && !game.solids().sees(from, middle)) {
        notice_ = std::max(0.0f, notice_ - 0.1f);
        return;
    }
    if (!alarmed) {
        // The further away, the longer it takes.
        notice_ += 0.15f / clampf(distance / 1100, 0.15f, lookout_ > 0 ? 1.0f : 1.6f);
        if (notice_ < 1) return;
    }
    const bool news = !fighting();
    sees_ = true;
    hits_ = game.solids().shootsPast(from, target) || game.solids().shootsPast(from, middle);
    // Who may go where he likes gets out from behind the corner first; at a post it has to do.
    gunBarred_ = hits_ && ranged() && weapon_.hitscan && !kind_ && !turret_ && !sits_ && !holds() && !guards_ && !stays_ && !marksman() && state_ != State::Cover && !gunFree(game, target, middle);
    gunFor_ = gunBarred_ ? gunFor_ + 0.15f : 0;
    if (gunFor_ > kGunBarred) gunBarred_ = false;  // there is no way out from behind it
    if (gunBarred_) hits_ = false;
    barred_ = hits_ ? 0 : barred_ + 0.15f;
    sinceSeen_ = 0;
    lastKnown_ = foe_.feet;
    if (news) {
        say(game, state_ == State::Search ? "awareness.enemyResighted" : "awareness.enemySighted");
        enter(game, State::Notice);
        game.noise(eye(), kShoutRange, this);
    }
}

void Bandit::turnTo(float yaw, float dt) {
    const float d = std::remainder(yaw - yaw_, 2 * kPi);
    yaw_ = std::remainder(yaw_ + clampf(d, -turnRate_ * dt, turnRate_ * dt), 2 * kPi);
}

NavOptions Bandit::ways(Game& game) const {
    NavOptions options;
    options.maxDrop = 320;  // the mission has them jump down into halls
    if (!moveOf_.empty()) options.moves = kNavAllMoves, options.traversals = &moveOf_;
    options.obstacles = game.solids().obstacles().data();
    options.obstacleCount = game.solids().obstacles().size();
    return options;
}

void Bandit::leaveHole(Game& game, float dt) {
    constexpr float kSame = 160, kLong = 8, kAtOnce = 5, kFar = 300, kOften = 0.2f;
    constexpr int kTries = 4;
    const Vec3 feet = motion_.feet, goal = foe_.feet;
    if (flat(feet - around_) > kSame) around_ = feet, nowhere_ = 0, holeTries_ = 0;
    // Whoever waits or fights where it is does not want to go anywhere.
    if (flat(motion_.velocity) < 1 && lengthSq(wish_) < 1 && state_ != State::Idle && state_ != State::Search && state_ != State::Chase) nowhere_ = 0;
    nowhere_ += dt;
    if (nowhere_ < kAtOnce || !motion_.grounded || flat(goal - feet) < kFar) return;
    const NavMesh& nav = this->nav(game);
    const bool outside = !nav.nearest(feet, 40);
    if (!outside && nowhere_ < kLong) return;
    // Where no way leads, finding that out takes some milliseconds: one place at a time, and then a second of rest.
    const int tried = std::exchange(holeTries_, 0);
    nowhere_ -= 1;
    if (!outside && state_ == State::Idle) return;
    const Vec3 up{0, 0, whole_.height * 0.9f}, from = game.playerEye();
    if (length(from - feet) < kFar || game.solids().sees(from, feet + up)) return;
    std::vector<NavHit> spots;
    for (const float r : {0.0f, 200.0f, 400.0f})
        for (int k = 0; k < (r > 0 ? 8 : 1); ++k) {
            const float a = float(k) * kPi / 4;
            const NavHit hit = nav.nearest(feet + Vec3{std::cos(a), std::sin(a), 0} * r, 320);
            if (hit && std::none_of(spots.begin(), spots.end(), [&](const NavHit& s) { return s.area == hit.area; })) spots.push_back(hit);
        }
    std::sort(spots.begin(), spots.end(), [&](const NavHit& a, const NavHit& b) { return lengthSq(a.position - feet) < lengthSq(b.position - feet); });
    thread_local NavScratch scratch;
    int tries = 0;
    for (const NavHit& s : spots) {
        if (length(from - s.position) < kFar || game.solids().sees(from, s.position + up)) continue;
        if (tries++ < tried) continue;
        if (NavPath path; !nav.findPath(s.position, goal, ways(game), scratch, path) || !path.complete) {
            if (tries < kTries) holeTries_ = tries, nowhere_ += 1 - kOften;
            return;
        }
        motion_.feet = before_ = around_ = s.position, motion_.velocity = {};
        nowhere_ = stuck_ = repath_ = 0, path_.points.clear();
        if (alertAtOnce_ && !fighting()) lastKnown_ = goal, sinceSeen_ = 0, enter(game, State::Chase);
        return;
    }
}

void Bandit::follow(Game& game, float dt, Vec3 goal, float speed) {
    const NavMesh& nav = this->nav(game);
    const Vec3 feet = motion_.feet;
    if (limps_ && speed > kWalk) speed = std::max(kWalk, speed * limp_);
    repath_ -= dt;
    if (!nav.empty() && (path_.points.empty() ? repath_ <= 0 : (repath_ <= 0 && lengthSq(goal - pathGoal_) > 40 * 40) || repath_ < -3)) {
        thread_local NavScratch scratch;
        const NavOptions options = ways(game);
        if (!nav.findPath(feet, goal, options, scratch, path_) && fighting()) {
            // No way at all, as from behind a window: as near as it goes, to be seen there.
            const auto open = [&](Vec3 p) { return game.solids().sees(p + Vec3{0, 0, eyeHeight_}, foe_.eye) && game.solids().sees(p + Vec3{0, 0, 0.7f * eyeHeight_}, foe_.eye); };
            if (large_) wayTowards(nav, game.assets().nav, feet, goal, options, scratch, path_);
            else if (moves_ && path_.points.size() == 1) path_.points.push_back({nearestOpen(nav, feet, goal, options, open), NavMove::Walk});
        }
        pathGoal_ = goal;
        next_ = 1;
        repath_ = game.random(0.35f, 0.55f);
    }
    Vec3 to = goal;
    if (!path_.points.empty()) {
        const auto climbs = [&] { return next_ > 0 && next_ < path_.points.size() && path_.points[next_].move == NavMove::Traversal; };
        while (next_ < path_.points.size() && !climbs()) {
            const Vec3 d = path_.points[next_].position - feet;
            if (flat(d) > (next_ + 1 == path_.points.size() ? 8.0f : 20.0f) || std::fabs(d.z) > 90) break;
            ++next_;
        }
        if (next_ >= path_.points.size()) return;
        to = path_.points[next_].position;
        if (climbs()) {
            to = path_.points[next_ - 1].position;
            if (motion_.grounded && flat(to - feet) < 26) {
                if (!traverse(game, size_t(std::max(0, path_.points[next_].traversal)), to)) path_.points.clear(), repath_ = 0;
                return;
            }
        }
        if (path_.points[next_].move == NavMove::BarrierUp && motion_.grounded && to.z > feet.z + tuning_.stepHeight && flat(to - feet) < 60)
            motion_.velocity.z = std::sqrt(2 * tuning_.gravity * (to.z - feet.z + 14)), motion_.grounded = false;
    } else if (!nav.empty()) {
        // No way there from here. Much of the open wasteland is not in the path data at all (its floors are up
        // to 300 units below the ground there): straight on then, but only in sight and not over an edge.
        // To its cover it goes anyway where the level has it all happen out there.
        const bool cover = game.stand() && (sees_ || (post_ && (stroll_ > 0 || lengthSq(goal - post_->at) < 1)));
        if (!cover && (!sees_ || nav.nearest(feet))) return;
        const Vec3 d = normalize(Vec3{to.x - feet.x, to.y - feet.y, 0});
        const Vec3 ahead = feet + d * 70.f + Vec3{0, 0, 60};
        TraceHit ground;
        if (motion_.grounded && !game.solids().trace(ahead, ahead - Vec3{0, 0, 220}, kShotContents, ground)) return;
    }
    const Vec3 d{to.x - feet.x, to.y - feet.y, 0};
    const float l = length(d);
    if (l < 2) return;
    wish_ = d * (std::min(speed, l / dt * 0.5f) / l);
    // Getting nowhere: open a door that is in the way, or try another line.
    if (actual_ < 0.2f * speed) stuck_ += dt;
    else stuck_ = std::max(0.0f, stuck_ - 2 * dt);
    if (stuck_ > 0.3f)
        for (const Entity& e : game.world().entities())
            if (e.className == "idDoor_Parametric" && e.present() && lengthSq(e.origin - feet) < 120 * 120)
                if (DoorLogic* door = doorOf(game.world().get(e.id)); door && !door->locked() && door->state() == DoorLogic::State::Closed)
                    game.world().use(e.id, entity_);
    if (stuck_ > 0.5f && squeeze_ <= 0) squeeze_ = 1.5f;  // the way may lead through a gap that is too tight for it
    if (stuck_ > 0.8f) {
        const float side = game.random(-1, 1) < 0 ? -1.0f : 1.0f;
        wish_ = Vec3{-d.y, d.x, 0} * (side * speed / l);
        if (stuck_ > 1.1f) stuck_ = 0, repath_ = 0, path_.points.clear();
    }
}

// Goes about near its place until it notices something. How long it stands in between is a guess.
bool Bandit::wander(Game& game, float dt) {
    if (wanders_ < 60 || guards_ || stays_ || turret_ || nav(game).empty()) return false;
    if (stroll_ <= 0) {
        turnTo(yaw_, dt);
        if ((strollWait_ -= dt) > 0) return true;
        strollWait_ = game.random(2, 7);
        const float a = game.random(-kPi, kPi), far = wanders_ * std::sqrt(game.random(0.05f, 1));
        const NavHit to = nav(game).nearest(home_ + Vec3{std::cos(a) * far, std::sin(a) * far, 0}, 100);
        // Only where nothing is between.
        if (!to || !nav(game).walkStraight(motion_.feet, to.position).reached) return strollWait_ = 0.5f, true;
        strollTo_ = to.position, stroll_ = 2 * wanders_ / kWalk + 2;
    }
    stroll_ -= dt;
    if (flat(strollTo_ - motion_.feet) < 24) stroll_ = 0;
    follow(game, dt, strollTo_, kWalk);
    return true;
}

// Seen from a stand nobody comes closer or goes away. So he changes his place now and then, as far as his orders let him,
// and is not behind the same thing for ever.
bool Bandit::strolls(Game& game, float dt) {
    if (!game.stand() || !holds() || marksman() || reload_ > 0) return stroll_ = 0, false;
    if (stroll_ <= 0) {
        if ((strollWait_ -= dt) > 0) return false;
        strollWait_ = game.random(5, 10), stroll_ = 3.5f;
        const float a = game.random(-kPi, kPi), far = post_->radius * game.random(0.5f, 0.95f);
        strollTo_ = post_->at + Vec3{std::cos(a) * far, std::sin(a) * far, 0};
    }
    stroll_ -= dt;
    if (flat(strollTo_ - motion_.feet) < 24) stroll_ = 0;
    follow(game, dt, strollTo_, std::min(kRun, maxSpeed_));
    if (lengthSq(wish_) > 1) turnTo(std::atan2(wish_.y, wish_.x), dt);
    return true;
}

// Among others of his kind he hits from where he is, and leaves that place for nobody.
bool Bandit::marksman() const { return sniper_ && lookout_ > kLookout && 0.9f * weapon_.range > kLookout; }

float Bandit::fireRange() const {
    const float most = 0.9f * weapon_.range;
    if (marksman()) return most;
    const float own = weapon_.optimalMax > 0 ? 1.55f * weapon_.optimalMax : weapon_.automatic ? kRifleRange : kPistolRange;
    return std::min(most, answers_ > 0 ? kAnswers * own : own);
}

// Whether nothing is between the enemy and the gun: where it is while it aims, or where it will be once it does.
bool Bandit::gunFree(Game& game, Vec3 target, Vec3 middle) {
    const float yaw = yawTo(motion_.feet, target), c = std::cos(yaw), s = std::sin(yaw);
    const bool aims = state_ == State::Shoot && inState_ > 0.3f && std::fabs(std::remainder(yaw - yaw_, 2 * kPi)) < 0.25f;
    const Vec3 gun = aims ? muzzle() : motion_.feet + Vec3{c * 30 + s * 6, s * 30 - c * 6, eyeHeight_ * 0.78f};
    if (!game.solids().shootsPast({motion_.feet.x, motion_.feet.y, gun.z}, gun)) return false;  // held through a wall he stands at
    return game.solids().shootsPast(gun, target) || game.solids().shootsPast(gun, middle);
}

void Bandit::fire(Game& game, float extraSpread) {
    float spread = kBestSpread + (kFirstSpread - kBestSpread) * std::exp(-aimTime_ / 0.8f);
    spread += 3.0f * clampf(flat(foe_.velocity) / 300, 0, 1);
    if (flat(motion_.velocity) > 20) spread += 1.5f;
    if (marksman()) spread *= kSteady;
    volley(game, eye(), foe_.feet + (foe_.eye - foe_.feet) * 0.75f, spread + extraSpread);
}

void Bandit::volley(Game& game, Vec3 from, Vec3 target, float spread) {
    const Vec3 at = muzzle();
    --clip_;
    kick_ = 1;
    game.flash(at, weapon_.automatic || weapon_.pellets > 1 ? 26.0f : 20.0f, target - from);
    game.lightUp(entity_, weapon_, at);
    game.sound(clip_ == 0 && !weapon_.lastShotSound.empty() ? weapon_.lastShotSound : weapon_.shotSound, at, uint64_t(entity_));
    if (const Vec3 way = normalize(target - from); !weapon_.casing.empty()) game.throwCase(weapon_, at - way * 16, rightFromYaw(std::atan2(way.y, way.x)) + Vec3{0, 0, 0.5f});
    const Vec3 aim = spreadDirection(normalize(target - from), radians(spread), game.rng());
    if (hasMissile_ && !weapon_.hitscan) {
        game.launch(missile_, entity_, from + aim * 30, aim * missile_.speed);
        return;
    }
    float hurts = 0;
    const HitBox* box = nullptr;
    for (int n = 0; n < weapon_.pellets; ++n) {
        // Pellets spread around where the whole shot goes.
        const Vec3 dir = weapon_.pellets > 1 ? spreadDirection(aim, weapon_.spread, game.rng()) : aim;
        const Vec3 end = from + dir * weapon_.range;
        TraceHit hit;
        const bool wall = game.solids().trace(from, end, kShotContents, hit);
        const Vec3 stop = wall ? hit.position : end;
        float along = 0;
        const HitBox* part = nullptr;
        const bool met = foe_.alive && meets(game, from, stop, 15, &along, &part);
        // A sentry of the player's may stand in between.
        Game::TargetHit other;
        if (Target* t = friendly() ? nullptr : game.friendOn(from, stop, other); t && (!met || other.fraction * length(stop - from) < along)) {
            const Vec3 there = lerp(from, stop, other.fraction);
            if (n < 3) game.tracer(at, there);
            game.strikeTarget(*t, {weapon_.damage * damageAt(weapon_, length(there - from)), weapon_.harm}, there, dir, entity_);
            continue;
        }
        if (met) box = part;
        if (n < 3) game.tracer(at, met ? from + dir * along : stop), game.shotWent(from, met ? from + dir * along : stop);
        game.strikeThings(from, met ? from + dir * along : stop, weapon_.damage * damageAt(weapon_, length(stop - from)), weapon_.damageDecl, entity_);
        if (met) hurts += weapon_.damage * damageAt(weapon_, along);
        else if (wall) game.impact(hit, n > 0, true, weapon_.impactTable);
    }
    if (hurts > 0) {
        wound(game, hurts, from, box, weapon_.damageDecl);
        say(game, "misc.damagedEnemy", 0.3f);
    }
}

bool Bandit::burst(Game& game, float dt) {
    if (clip_ <= 0) return false;
    const float yaw = yawTo(motion_.feet, lastKnown_);
    pause_ -= dt;
    burst_ -= dt;
    if (pause_ > 0 || !sees_ || gunBarred_ || std::fabs(std::remainder(yaw - yaw_, 2 * kPi)) > 0.25f) return true;
    if ((burst_ <= 0 || firing_ <= 0) && !mayShoot(game)) return pause_ = 0.3f, true;
    if (burst_ <= -weapon_.pauseMax) burst_ = game.random(weapon_.burstMin, weapon_.burstMax);  // the next burst
    fire(game);
    firing_ = 0.6f;
    // What the last interval ran over by is part of the next one.
    const float over = pause_ > -dt ? pause_ : 0;
    if (weapon_.automatic) pause_ = burst_ > 0 ? weapon_.interval + over : game.random(weapon_.pauseMin, weapon_.pauseMax);
    else pause_ = std::max(weapon_.interval, game.random(weapon_.pauseMin, weapon_.pauseMax)) + (burst_ > 0 ? 0 : game.random(0.4f, 1.5f));
    if (burst_ <= 0) burst_ = -1e9f;
    return true;
}

void Bandit::reload(Game& game, const std::string& alias) {
    reload_ = weapon_.reloadInterval > 0 ? weapon_.reloadInterval : 1.5f;
    play(game, alias, false);
    if (player_.clip()) reload_ = clampf(player_.clip()->seconds(), 0.8f, 4);
    say(game, "individualActions.reloading", 0.5f);
}

void Bandit::shoot(Game& game, float dt) {
    const float yaw = yawTo(motion_.feet, lastKnown_);
    turnTo(yaw, dt);
    aimTime_ = sees_ ? aimTime_ + dt : 0;
    const float distance = length(foe_.feet - motion_.feet);

    // Steps to a side now and then, and away from someone who is too close.
    strafeWait_ -= dt;
    if (strafeWait_ <= 0 && strafe_ == 0) {
        strafe_ = game.random(-1, 1) < 0 ? -1.0f : 1.0f;
        strafeWait_ = game.random(0.5f, 1.1f);
        const Vec3 side = Vec3{-std::sin(yaw_), std::cos(yaw_), 0} * strafe_;
        if (!nav(game).empty() && !nav(game).walkStraight(motion_.feet, motion_.feet + side * 90).reached) strafe_ = 0;
    } else if (strafeWait_ <= 0) {
        strafe_ = 0;
        strafeWait_ = game.random(1.2f, 3.5f);
    }
    if (marksman()) strafe_ = 0;
    if (strafe_ != 0) wish_ = Vec3{-std::sin(yaw_), std::cos(yaw_), 0} * (strafe_ * kWalk);
    if (weapon_.optimalMax > 0 && distance > weapon_.optimalMax && sees_ && strafe_ == 0 && !marksman()) {
        // Its weapon does better from closer.
        wish_ = Vec3{std::cos(yaw_), std::sin(yaw_), 0} * kWalk;
        if (!nav(game).empty() && !nav(game).walkStraight(motion_.feet, motion_.feet + wish_ * 0.5f).reached) wish_ = {};
    }
    if (distance < kTooClose) {
        const Vec3 back = Vec3{std::cos(yaw_), std::sin(yaw_), 0} * -1.0f;
        if (nav(game).empty() || nav(game).walkStraight(motion_.feet, motion_.feet + back * 60).reached) wish_ = back * kWalk;
    }

    if (reload_ > 0) return;
    if (!burst(game, dt)) {
        const std::string& shells = named(game, "combat/reloadshells");
        // Better behind something.
        if (findCover(game)) return;
        reload(game, weapon_.pellets > 1 && !shells.empty() ? shells : named(game, "combat/reloadclip"));
    }
}

void Bandit::hurl(Game& game, float dt) {
    turnTo(yawTo(motion_.feet, foe_.feet), dt);
    if (strikeFor_ == 0) {
        std::vector<std::string> can;
        for (const char* w : {"combat/throw", "combat/throwright", "combat/throwleft", "combat/shoot", "combat/shoot2"})
            if (const std::string& a = named(game, w); !a.empty() && (can.empty() || mutant_)) can.push_back(a);
        play(game, can.empty() ? named(game, "combat/throw") : can[can.size() < 2 ? 0 : game.rng()() % can.size()], false, 0.1f);
    }
    strikeFor_ += dt;
    bool now = false;
    if (player_.clip()) {
        const AnimEvents* list = model_->model.def.eventsOf(player_.clip()->name());
        bool marked = false;
        if (list)
            for (const AnimEvent& e : list->events) {
                const bool launch = e.type == "ae_launchItem" || e.type == "ae_launchItemFromWeapon", right = !e.parameters.empty() && e.parameters[0].second == "right_hand";
                marked |= launch;
                now |= launch && player_.frame() >= float(e.frame);
                if (e.type == "ae_hideAttachment" && right && player_.frame() >= float(e.frame)) empty_ = true;
                if (e.type == "ae_showAttachment" && right && player_.frame() >= float(e.frame)) empty_ = false;
            }
        if (!marked) now = strikeFor_ > 0.4f * player_.clip()->seconds();
    } else {
        now = strikeFor_ > 0.5f;
    }
    if (now && !thrown_) {
        thrown_ = true;
        const Vec3 from = muzzle(), there = foe_.feet + (foe_.eye - foe_.feet) * 0.65f;
        const float distance = length(there - from), off = traits_.throwError * 0.4f * clampf(distance / 800, 0.2f, 1);
        const Vec3 aim = there + foe_.velocity * (0.6f * distance / missile_.speed) + Vec3{game.random(-off, off), game.random(-off, off), game.random(-off, off) * 0.3f};
        game.launch(missile_, entity_, from, lobVelocity(from, aim, missile_.gravity, distance / missile_.speed));
    }
    if (player_.clip() ? player_.finished() : strikeFor_ > 1.2f) enter(game, State::Chase);
}

// ---- Cover. The path data has places to stand behind things, each with the direction to the thing: in 33 of the
// 44 places of ghost_hideout something solid is found that way at knee height, and never the other way.

bool Bandit::findCover(Game& game) {
    if (!traits_.takesCover || marksman() || turret_ || coverWait_ > 0 || !ranged()) return false;
    coverWait_ = game.random(2.5f, 5);
    const Vec3 player = foe_.feet, target = foe_.eye;
    struct Place {
        float score;
        Vec3 spot, toward;
        bool low;
    };
    std::vector<Place> places;
    const NavMesh& nav = game.assets().nav;
    for (const AasCover& c : game.assets().nav.cover()) {
        const Vec3 d{player.x - c.position.x, player.y - c.position.y, 0};
        const float distance = flat(d), way = length(c.position - motion_.feet);
        if (way > kCoverNear || distance < 220 || distance > 0.95f * fireRange()) continue;
        const Vec3 ahead = normalize(Vec3{c.normal.x, c.normal.y, 0});
        if (dot(ahead, d * (1 / distance)) < 0.64f) continue;
        // Rather nearby, and not towards the player.
        const float score = way + std::max(0.0f, length(motion_.feet - player) - distance);
        if (!allowed(c.position)) continue;
        if (game.coverTaken(c.position, entity_)) continue;
        const bool above = game.solids().sees(c.position + Vec3{0, 0, eyeHeight_}, target);
        if (game.solids().sees(c.position + Vec3{0, 0, eyeHeight_ * 0.5f}, target)) continue;  // hides nobody
        const BanditTraits::Cover& can = above ? traits_.low : traits_.high;
        if (!can.left && !can.right && !can.over) continue;
        places.push_back({score, c.position, ahead, above});
    }
    std::sort(places.begin(), places.end(), [](const Place& a, const Place& b) { return a.score < b.score; });
    // The first that is not a long way round.
    const Place* best = nullptr;
    for (size_t i = 0; i < places.size() && i < 3 && !best; ++i) {
        thread_local NavScratch scratch;
        NavPath way;
        NavOptions options;
        options.obstacles = game.solids().obstacles().data();
        options.obstacleCount = game.solids().obstacles().size();
        if (nav.findPath(motion_.feet, places[i].spot, options, scratch, way) && way.length() < 1.2f * kCoverNear) best = &places[i];
    }
    if (!best) return false;
    enter(game, State::Cover);
    spot_ = best->spot, toward_ = best->toward, crouched_ = best->low;
    act_ = Act::Run, inAct_ = 0;
    say(game, "individualActions.takingCover", 0.7f);
    return true;
}

void Bandit::act(Game& game, int what) {
    act_ = Act(what);
    inAct_ = 0;
    if (act_ == Act::Into || act_ == Act::Blind)
        if (const Entity* e = game.world().get(entity_)) game.log(std::string(act_ == Act::Into ? "leans " : "blind ") + e->name + (side_ > 0 ? " left" : side_ < 0 ? " right" : " over"));
    const std::string where = crouched_ ? "fcover/crouch/" : "fcover/", lean = side_ > 0 ? "leanleft" : side_ < 0 ? "leanright" : "fireover";
    std::string alias;
    switch (act_) {
    case Act::Run: return;
    case Act::Hide:
        actFor_ = game.random(traits_.hideMin, traits_.hideMax);
        alias = named(game, where + "idle");
        play(game, alias, true);
        return;
    case Act::Into: alias = named(game, where + lean + "_into"); break;
    case Act::Fire:
        actFor_ = game.random(1.6f, 3.6f);
        pause_ = game.random(0.05f, 0.35f), burst_ = 0, aimTime_ = 0.6f;
        play(game, named(game, where + lean + "_cycle"), true, 0.1f);
        return;
    case Act::Out: alias = named(game, where + lean + "_out"); break;
    case Act::Blind: alias = named(game, where + (side_ > 0 ? "blindfireleft" : side_ < 0 ? "blindfireright" : "blindfireover")); break;
    case Act::Reload:
        alias = named(game, where + "reloadclip");
        if (alias.empty()) alias = named(game, "combat/reloadclip");
        say(game, "individualActions.reloading", 0.5f);
        break;
    case Act::Toss:
        alias = named(game, where + (side_ > 0 ? "grenadethrow_left" : "grenadethrow_right"));
        say(game, "individualActions.throwGrenade");
        break;
    }
    thrown_ = false;
    actFor_ = 1;
    play(game, alias, false, 0.12f);
    if (player_.clip()) actFor_ = player_.clip()->seconds();
}

void Bandit::cover(Game& game, float dt) {
    inAct_ += dt;
    const Vec3 player = foe_.feet, d = player - motion_.feet;
    const float distance = length(d), ahead = std::atan2(toward_.y, toward_.x);
    const bool behind = dot(toward_, normalize(Vec3{d.x, d.y, 0})) < 0.35f;
    if (sees_ && distance < 0.8f * traits_.closeMelee && act_ != Act::Run) return enter(game, State::Shoot);
    const auto sight = [&](int side) {
        const BanditTraits::Cover& can = crouched_ ? traits_.low : traits_.high;
        if (!(side > 0 ? can.left : side < 0 ? can.right : can.over) || (side == 0 && !crouched_)) return false;
        const float up = crouched_ && side != 0 ? 0.55f : 1.0f;
        const std::string lean = std::string(crouched_ ? "fcover/crouch/" : "fcover/") + (side > 0 ? "leanleft" : side < 0 ? "leanright" : "fireover") + "_into";
        // Without animations it need not look right.
        if (model_ && game.assets().anims && named(game, lean).empty()) return false;
        return game.solids().sees(spot_ + Vec3{-toward_.y, toward_.x, 0} * (30.0f * float(side)) + Vec3{0, 0, eyeHeight_ * up}, foe_.eye);
    };
    switch (act_) {
    case Act::Run: {
        const Vec3 rest{spot_.x - motion_.feet.x, spot_.y - motion_.feet.y, 0};
        if (length(rest) < 16) {
            if (behind) return enter(game, State::Chase);
            if (const Entity* e = game.world().get(entity_)) game.log("hides " + e->name + (crouched_ ? " low" : " high"));
            return act(game, int(clip_ < weapon_.clipSize / 2 + 1 ? Act::Reload : Act::Hide));
        }
        if (inState_ > 6 || (!path_.points.empty() && !path_.complete)) return enter(game, State::Shoot);
        follow(game, dt, spot_, std::min(kRun, maxSpeed_));
        if (lengthSq(wish_) < 1) wish_ = rest * (kWalk / std::max(1.0f, length(rest)));
        break;
    }
    case Act::Hide: {
        turnTo(ahead, dt);
        wish_ = Vec3{spot_.x - motion_.feet.x, spot_.y - motion_.feet.y, 0} * 4;
        // Found out: the player came round.
        if (sees_ && inAct_ > 0.4f && behind) return coverWait_ = game.random(0.5f, 1.5f), enter(game, State::Shoot);
        if (inAct_ < actFor_ || (afraid_ > 0 && !behind)) return;
        if (behind || sinceSeen_ > 7 || distance > 1.1f * fireRange()) return coverWait_ = 1, enter(game, State::Chase);
        std::vector<int> open;
        for (int s : {1, -1, 0})
            if (sight(s)) open.push_back(s);
        const Vec3 out{d.x, d.y, 0};
        if (grenades_ > 0 && distance > 380 && distance < 1100 && dot(toward_, normalize(out)) > 0.7f && game.mayThrowGrenade()) {
            side_ = game.random(-1, 1) < 0 ? -1 : 1;
            return act(game, int(Act::Toss));
        }
        if (open.empty()) {
            if (inState_ > 6) return coverWait_ = 1, enter(game, State::Chase);
            return act(game, int(Act::Hide));
        }
        side_ = open[game.rng()() % open.size()];
        const BanditTraits::Cover& can = crouched_ ? traits_.low : traits_.high;
        const bool blind = (side_ > 0 ? can.blindLeft : side_ < 0 ? can.blindRight : can.blindOver) && game.random(0, 1) < 0.2f;
        // Leans out for good now and then: those who like to charge do not sit there forever.
        if (inState_ > (traits_.defends ? 25 : 14) && traits_.charges) return coverWait_ = game.random(4, 8), enter(game, State::Chase);
        act(game, int(blind && player_.clip() ? Act::Blind : Act::Into));
        break;
    }
    case Act::Into:
        turnTo(ahead, dt);
        if (player_.clip() ? player_.finished() : inAct_ > 0.4f) act(game, int(Act::Fire));
        break;
    case Act::Fire: {
        const float off = std::remainder(yawTo(motion_.feet, lastKnown_) - ahead, 2 * kPi);
        turnTo(ahead + clampf(off, -1.1f, 1.1f), dt);
        aimTime_ = sees_ ? aimTime_ + dt : 0;
        if (!burst(game, dt) || inAct_ > actFor_ || (!sees_ && inAct_ > 1)) act(game, int(Act::Out));
        break;
    }
    case Act::Out:
        turnTo(ahead, dt);
        if (player_.clip() ? player_.finished() : inAct_ > 0.4f) act(game, int(clip_ <= weapon_.clipSize / 4 ? Act::Reload : Act::Hide));
        break;
    case Act::Blind:
        turnTo(ahead, dt);
        if (player_.clip() ? player_.finished() : inAct_ > 1) act(game, int(clip_ <= weapon_.clipSize / 4 ? Act::Reload : Act::Hide));
        break;
    case Act::Reload:
        turnTo(ahead, dt);
        if (player_.clip() ? player_.finished() : inAct_ > 1.5f) clip_ = weapon_.clipSize, act(game, int(Act::Hide));
        break;
    case Act::Toss:
        turnTo(ahead, dt);
        if (!player_.clip() && inAct_ > 0.5f && !thrown_) toss(game);
        if (player_.clip() ? player_.finished() : inAct_ > 1.2f) act(game, int(Act::Hide));
        break;
    }
}

void Bandit::toss(Game& game) {
    if (thrown_ || grenades_ <= 0) return;
    thrown_ = true;
    const Vec3 from = eye() + Vec3{0, 0, 14}, there = lastKnown_;
    const float distance = length(there - from), off = traits_.throwError * 0.5f;
    const Vec3 to = there + Vec3{game.random(-off, off), game.random(-off, off), 0};
    const float seconds = clampf(0.75f + distance / 1500, 0.75f, 1.6f);
    const Vec3 v = lobVelocity(from, to, grenade_.gravity, seconds);
    // Not against the ceiling, from where it would come back.
    Vec3 at = from;
    for (int i = 1; i <= 8; ++i) {
        const float t = seconds * 0.8f * float(i) / 8;
        const Vec3 next = from + v * t - Vec3{0, 0, 0.5f * grenade_.gravity * t * t};
        if (!game.solids().sees(at, next)) return;
        at = next;
    }
    --grenades_;
    if (const Entity* e = game.world().get(entity_)) game.log("grenade " + e->name);
    game.launch(grenade_, entity_, from, v);
}

void Bandit::think(Game& game, float dt) {
    const Vec3 player = foe_.feet;
    const float distance = length(player - motion_.feet);
    const bool alive = foe_.alive;
    const float range = fireRange();
    const bool level = std::fabs(player.z - motion_.feet.z) < 60;
    if (fighting() && !alive) return enter(game, State::Search);
    takeOrders(game, dt);
    if (ownWay(game, dt)) return;
    switch (state_) {
    case State::Idle: {
        // The next thing in the level may wait for the last of them, and gates may keep the player from going to him.
        if (sent_ && inState_ > kSetOutAgain && game.playerAlive()) {
            lastKnown_ = game.playerFeet(), sinceSeen_ = 0;
            return enter(game, State::Chase);
        }
        if (huntsOn_) {
            turnTo(yawTo(motion_.feet, lastKnown_), dt * 0.4f);
            if (inState_ > kSetOutAgain && game.playerAlive()) sinceSeen_ = kGivesUpSaving, enter(game, State::Chase);
            break;
        }
        if (patrol_.empty()) {
            if (wander(game, dt)) break;
            if (returns_ && flat(home_ - motion_.feet) > 40) return follow(game, dt, home_, guards_ ? std::min(kRun, maxSpeed_) : kWalk);
            turnTo(homeYaw_, dt * 0.4f);
            break;
        }
        const Entity* node = game.world().get(patrol_[patrolAt_]);
        if (patrolWait_ > 0) {
            patrolWait_ -= dt;
        } else if (node && flat(node->origin - motion_.feet) > 24 && inState_ < 40) {
            follow(game, dt, node->origin, kWalk);
        } else {
            patrolAt_ = (patrolAt_ + 1) % patrol_.size();
            patrolWait_ = game.random(1, 4);
            inState_ = 0;
        }
        if (voiceWait_ <= 0) {
            say(game, "chatter.relaxedChatter", 0.4f);
            voiceWait_ = game.random(12, 30);
        }
        break;
    }
    case State::Notice:
        turnTo(yawTo(motion_.feet, lastKnown_), dt);
        if (inState_ > (weapon_.melee ? 0.25f : 0.45f)) enter(game, State::Chase);
        break;
    case State::Chase:
        // Told of the player from the start, but he is nowhere near yet.
        if (distance > kSightRange && wander(game, dt)) break;
        if (gate_ != kNoEntity) {
            // It was told how to come in.
            const Entity* gate = game.world().get(gate_);
            gateFor_ += dt;
            if (!gate || gateFor_ > kGateWait || distance < traits_.closeMelee) {
                gate_ = kNoEntity;
            } else if (flat(gate->origin - motion_.feet) < kGateReach && std::fabs(gate->origin.z - motion_.feet.z) < 60) {
                gate_ = kNoEntity;
                if (traverseTo(game, *gate)) return void(way_.comes = true);
            } else {
                follow(game, dt, gate->origin, run_);
                if (lengthSq(wish_) < 1 && flat(gate->origin - motion_.feet) < 150) wish_ = normalize(Vec3{gate->origin.x - motion_.feet.x, gate->origin.y - motion_.feet.y, 0}) * run_;
                return;
            }
        }
        if (comesRound(game, dt)) break;
        if (weapon_.melee) {
            if (sees_ && hits_ && level && startStrike(game, distance)) return;
            // Close enough, but the next blow takes a moment.
            if (mutant_ && sees_ && level && distance < 70) return turnTo(yawTo(motion_.feet, player), dt);
            if (hasMissile_ && traits_.throws && sees_ && throwWait_ <= 0 && distance > std::max(170.0f, weapon_.minRange) && distance < std::min(900.0f, missile_.range)) {
                throwWait_ = game.random(traits_.throwMin, traits_.throwMax);
                return enter(game, State::Throw);
            }
        } else if (sees_ && hits_ && distance < range && (falling_ <= 0 || atPost()) && !(charging_ && distance > 0.4f * range)) {
            return enter(game, State::Shoot);
        }
        // For a moment after losing sight it still guesses right where the player went.
        // Mutants stay on the trail for longer.
        if (sinceSeen_ < (mutant_ ? kTrail : 2)) lastKnown_ = player;
        if (holds()) {
            // Waits at its post for the enemy to come within range, but not for ever.
            if (!atPost()) {
                follow(game, dt, post_->at, std::min(kRun, maxSpeed_));
            } else {
                turnTo(yawTo(motion_.feet, lastKnown_), dt);
                if (!marksman() && (bored_ += dt) > kPatience) bored_ = -2 * kPatience;
            }
            break;
        }
        if (stays_ && sinceSeen_ > kLoseAfter) lastKnown_ = player, sinceSeen_ = kLoseAfter * 0.5f;
        if (sinceSeen_ > (mutant_ ? 2 * kTrail : traits_.loseAfter) || (sinceSeen_ > 3 && flat(lastKnown_ - motion_.feet) < 60)) return enter(game, State::Search);
        if (!guards_ || flat(home_ - motion_.feet) > 40) follow(game, dt, guards_ ? home_ : lastKnown_, run_);
        // No way on and nothing to hit, but he is shot at: out of it.
        if (answers_ > 0 && inState_ > 1 && flat(wish_) < 1 && actual_ < 5 && findCover(game)) return;
        if (voiceWait_ <= 0) {
            say(game, sinceSeen_ > 3 ? "squadEnemyTracking.enemyHiding" : "chatter.tauntChatter", 0.5f);
            voiceWait_ = game.random(6, 14);
        }
        break;
    case State::Shoot:
        if (!sees_ && sinceSeen_ > 0.8f && reload_ <= 0) return enter(game, State::Chase);
        if ((distance > range * 1.2f || barred_ > 1.2f) && reload_ <= 0) return enter(game, State::Chase);
        if (sees_ && hits_ && level && reload_ <= 0 && distance < traits_.closeMelee && startStrike(game, distance)) return;
        if (holds() && !atPost(120) && inState_ > 2 && reload_ <= 0) return falling_ = 4, enter(game, State::Chase);
        if (reload_ <= 0 && inState_ > 0.3f && findCover(game)) return;
        if (inState_ > 1.5f && reload_ <= 0 && comesRound(game, dt)) return void(state_ = State::Chase);
        if (strolls(game, dt)) break;
        shoot(game, dt);
        break;
    case State::Strike: strike(game, dt); break;
    case State::Throw: hurl(game, dt); break;
    case State::Cover: cover(game, dt); break;
    case State::Search:
        searched_ += dt;
        if (corner_.mark != kNoEntity) {
            if (corner_.there <= 0 && flat(corner_.at - motion_.feet) > 45 && (corner_.on += dt) < kCornerOn) {
                follow(game, dt, corner_.at, std::min(1.5f * kWalk, maxSpeed_));
                if (flat(wish_) < 1 && corner_.on > 2) corner_.on = kCornerOn;  // no way there after all
                break;
            }
            if ((corner_.there += dt) < kCornerAt && corner_.on < kCornerOn) {
                turnTo(corner_.yaw + corner_.sway * std::sin(corner_.there * 2), dt * 0.6f);
                break;
            }
            corner_ = {};
            if (!lookElsewhere(game)) inState_ = 6;
        } else if (inState_ > 2.5f && !looked_) {
            looked_ = true;
            if (lookElsewhere(game)) break;
        }
        if (corner_.mark != kNoEntity) break;
        if (inState_ < 6) {
            turnTo(yaw_ + std::sin(inState_ * 1.1f), dt * 0.4f);
            if (voiceWait_ <= 0) say(game, "chatter.searchChatter", 0.6f), voiceWait_ = game.random(6, 12);
        } else if (mutant_ && alertAtOnce_ && foe_.alive) {
            // Sent for the player, it does not give up.
            lastKnown_ = player, sinceSeen_ = 0;
            enter(game, State::Chase);
        } else {
            say(game, "searching.giveupSearch");
            enter(game, State::Idle);
            notice_ = 0.5f;
        }
        break;
    case State::React:
        if (player_.finished()) enter(game, State::Chase);
        break;
    case State::Own:
    case State::Enter:
    case State::Traverse:
    case State::Dead: break;
    }
}

void Bandit::animate(Game& game, float dt) {
    const bool busy = state_ == State::Dead || state_ == State::Enter || state_ == State::Traverse || (!errand_ && (state_ == State::Strike || state_ == State::Throw || state_ == State::React || (state_ == State::Cover && act_ != Act::Run)))
                      || (state_ == State::Own && order_.what == KindOrder::Do::Perform);
    const Vec3 v{motion_.velocity.x, motion_.velocity.y, 0};
    const float speed = length(v);
    if (!busy && reload_ <= 0) {
        if (told_.on && orderedClip(game, speed > 25)) {
        } else if (speed > 25) {  // off the ground too, as over an edge or down a slope
            const float a = std::remainder(std::atan2(v.y, v.x) - yaw_, 2 * kPi);
            const char* way = std::fabs(a) < 0.8f ? "forward" : std::fabs(a) > 2.35f ? "back" : a > 0 ? "left" : "right";
            const bool relaxed = state_ == State::Idle && speed < 130 && !told_.ready;
            const bool runs = mutant_ && !relaxed && !walks_ && speed >= 130 && way[0] == 'f';
            if (state_ == State::Own && !order_.gait.empty()) play(game, order_.gait + (speed < 130 || order_.low ? "/walk" : "/run") + way, true);
            else if (limps_ && !relaxed && speed >= 100 && way[0] == 'f') play(game, limping_, true);
            else play(game, runs ? named(game, running_) : named(game, std::string(relaxed ? "relaxed/walk" : speed < 130 || walks_ ? "combat/walk" : "combat/run") + way), true);
            // Keep the feet in step with the ground.
            if (const AnimClip* c = player_.clip(); c && c->seconds() > 0) {
                const float natural = flat(c->endRoot().translation) / c->seconds();
                player_.speed = natural > 10 ? clampf(speed / natural, 0.5f, 2) : 1;
            }
        } else if (state_ == State::Idle) {
            play(game, !routine_.empty() ? routine_ : stowed_ && clip(game, "hands/relaxed/idle") ? "hands/relaxed/idle" : named(game, "relaxed/idle"), true, 0.3f);
        } else {
            const bool spins = state_ == State::Own && order_.what == KindOrder::Do::Stand && order_.spin != 0 && !order_.spinClip.empty();
            play(game, spins ? order_.spinClip : state_ == State::Own && !order_.gait.empty() ? order_.gait + "/idle" : named(game, "combat/idle"), true);
        }
    }
    const RigidTransform moved = player_.update(dt);
    if (state_ == State::Enter || state_ == State::Traverse) {
        moveOn(game, moved);
    } else if (told_.on && state_ == State::Idle) {
        orderedMotion(moved, game);
    } else if ((state_ == State::Strike && strikeMoves_) || (state_ == State::React && reactMoves_) || (state_ == State::Own && order_.what == KindOrder::Do::Perform && order_.travels) || (state_ == State::Cover && (act_ == Act::Into || act_ == Act::Out))) {
        // Leaping or leaning. Not through anything, the player included.
        const float c = std::cos(yaw_), s = std::sin(yaw_), k = state_ == State::Strike ? strikeScale() : 1;
        const Vec3 m = moved.translation * k, d{m.x * c - m.y * s, m.x * s + m.y * c, 0};
        const LevelSolids::Query solid(game.solids(), mover_, entity_);
        motion_.feet = slideCapsule(solid, tuning_.capsule, motion_.feet, d, true, tuning_.minGroundZ, nullptr);
        if (const AnimClip* c = player_.clip(); c && state_ == State::Strike && leaps_ && stretchFrom_ >= 0) {
            // Off the ground on the way. Some leaps end lower than they begin, as if from a step; here they do not.
            const float along = clampf((player_.frame() - stretchFrom_) / (stretchTo_ - stretchFrom_), 0, 1);
            hop_ = std::max(0.0f, c->root(player_.frame()).translation.z - c->endRoot().translation.z * along);
        }
    } else if (state_ == State::Dead && player_.clip()) {
        // The body goes where the animation throws it.
        const float c = std::cos(yaw_), s = std::sin(yaw_);
        const Vec3 d{moved.translation.x * c - moved.translation.y * s, moved.translation.x * s + moved.translation.y * c, 0};
        const LevelSolids::Query solid(game.solids(), mover_, entity_);
        motion_.feet = slideCapsule(solid, tuning_.capsule, motion_.feet, d, true, tuning_.minGroundZ, nullptr);
    }
    if (pain_) {
        painFrame_ += dt * float(std::max(1, pain_->framesPerSecond()));
        if (painFrame_ > pain_->lastFrame()) pain_ = nullptr;
    }
    kick_ = std::max(0.0f, kick_ - 8 * dt);
    const bool aiming = state_ == State::Shoot || state_ == State::Own || state_ == State::Notice || state_ == State::Throw || (state_ == State::Cover && act_ == Act::Fire);
    const Vec3 to = foe_.eye - eye();
    const float pitch = aiming ? clampf(std::atan2(to.z, flat(to)), -0.9f, 0.9f) : 0;
    aimPitch_ += (pitch - aimPitch_) * (1 - std::exp(-8 * dt));
    events(game);
    posed_ = false;
    feelTrunk();
}

// Into, on and out of one motion are named alike: "shootinto", "shootcycle", "shootout".
static bool sameMotion(const std::string& a, const std::string& b) {
    const size_t slash = a.rfind('/') + 1;  // 0 without one
    return a.compare(0, slash + 5, b, 0, slash + 5) == 0;
}

void Bandit::hushClip(Game& game) {
    if (hums_.empty()) return;
    hums_.clear();
    game.silence(uint64_t(entity_));
}

// Nothing in the data says when it ends: with the next one of its type, as the motor of a minigun that stops takes the place
// of the one that runs, or with the motion.
void Bandit::hum(Game& game, const std::string& type) {
    if (type == humType_) hushClip(game);
    hums_ = player_.clip()->name(), humType_ = type;
}

void Bandit::events(Game& game) {
    if (!player_.clip()) return;
    if (!hums_.empty() && !sameMotion(hums_, player_.clip()->name())) hushClip(game);
    const AnimEvents* list = model_->model.def.eventsOf(player_.clip()->name());
    if (!list) return;
    for (const AnimEvent* e : eventsBetween(*list, player_.previousFrame(), player_.frame())) {
        const bool foot = e->type == "ae_leftFoot" || e->type == "ae_rightFoot";
        if (foot) {
            const Entity* self = game.world().get(entity_);
            if (motion_.grounded && self) game.sound(self->fields.text("actorConstants.actorSounds.sndFootsteps"), motion_.feet);
        } else if (state_ == State::Cover && act_ == Act::Blind && e->type == "ae_aIFireWeapon") {
            if (clip_ > 0) fire(game, 9);
        } else if (state_ == State::Cover && act_ == Act::Toss && e->type == "ae_throwGrenade") {
            toss(game);
        } else if (dropping_ && e->type == "ae_startJetPackFX") {
            jets_ = true;
        } else if (dropping_ && e->type == "ae_stopJetPackFX") {
            jets_ = false;
        } else if (dropping_ && e->type == "ae_dropJetPack") {
            pack_ = false;
        } else if (e->type == "ae_trigger" && !e->parameters.empty()) {
            game.world().activateByName(e->parameters[0].second, game.world().player());
        } else if (told_.on && e->type == "ae_holsterItem") {
            unarmed_ = true;
        } else if (told_.on && e->type == "ae_equipItem" && !e->parameters.empty()) {
            // Tools hang at the hip; what they fight with, at the shoulder.
            if (e->parameters[0].second == "holster_shoulder") unarmed_ = false;
        } else if (e->type == "ae_voiceOver" && !e->parameters.empty()) {
            saysByClip(game, e->parameters[0].second);
        } else if (e->type == "ae_soundItem" && !e->parameters.empty()) {
            hum(game, e->type);
            game.sound(e->parameters[0].second, chest(), uint64_t(entity_), "item");
        } else if (state_ == State::Own && (e->type == "ae_aIFireWeapon" || e->type == "ae_launchItem")) {
            ++shotsNow_;
        } else if (e->type.compare(0, 8, "ae_sound") == 0 && e->parameters.size() == 1) {
            hum(game, e->type);
            game.sound(e->parameters[0].second, chest(), uint64_t(entity_));
        }
    }
}

void Bandit::step(Game& game, float dt) {
    if (!mouth_.empty() && game.people()) {
        const bool spoke = !lips_.empty();
        lips_ = dead() ? std::vector<MouthShape>() : game.people()->mouthOf(entity_);
        if (spoke || !lips_.empty()) posed_ = false;
    }
    // Only what one sees. In a second to and from that, or whoever falls would go dark all at once.
    const float light = !friendly_ && !dead() ? 1.0f : 0.0f;
    foeLight_ = foeLight_ < 0 ? light : foeLight_ + clampf(light - foeLight_, -dt, dt);
    if (sits_) {
        inState_ += dt;
        player_.update(dt);
        if (pain_ && (painFrame_ += dt * float(std::max(1, pain_->framesPerSecond()))) > pain_->lastFrame()) pain_ = nullptr;
        if (model_) events(game);
        posed_ = false;
        game.world().setTransform(entity_, motion_.feet, Axis::fromAngles(0, yaw_ * 180 / kPi, 0));
        before_ = motion_.feet, yawBefore_ = yaw_;
        return;
    }
    before_ = motion_.feet;
    yawBefore_ = yaw_;
    if (dead()) {
        inState_ += dt;
        fall(game, dt);
        if (before_.x != motion_.feet.x || before_.y != motion_.feet.y || before_.z != motion_.feet.z) game.world().setTransform(entity_, motion_.feet, Axis::fromAngles(0, yaw_ * 180 / kPi, 0));
        return;
    }
    if (held(game, dt)) return;
    inState_ += dt;
    voiceWait_ -= dt;
    firing_ = std::max(0.0f, firing_ - dt);  // under orders of the level, too: others wait for their turn
    throwWait_ -= dt, leapWait_ -= dt, coverWait_ -= dt, strikeWait_ -= dt, reactWait_ -= dt, answers_ -= dt, diveWait_ -= dt, shunWait_ -= dt;
    wish_ = {};
    const Entity* self = game.world().get(entity_);
    const bool carried = self && self->bindParent != kNoEntity;
    if (carried) motion_.feet = self->origin, motion_.velocity = {}, motion_.grounded = true;
    if (dropping_) {
        watchFoe(game, dt), drop(game, dt);
        posed_ = false;
        game.world().setTransform(entity_, motion_.feet, Axis::fromAngles(0, yaw_ * 180 / kPi, 0));
        return;
    }
    if (state_ == State::Enter || state_ == State::Traverse) {
        stepWay(game, dt);
        game.world().setTransform(entity_, motion_.feet, Axis::fromAngles(0, yaw_ * 180 / kPi, 0));
        return;
    }
    watchFoe(game, dt);
    if (!told_.on || mayEnd() || heeds(game, State::Notice)) perceive(game, dt);
    if (reload_ > 0) {
        reload_ -= dt;
        if (reload_ <= 0) reload_ = 0, clip_ = weapon_.clipSize, alias_.clear();
    }
    remark(game, dt);
    minds(game, dt);
    if (told_.on) serve(game, dt);
    else if (errand_) follow(game, dt, *errand_, std::min(kRun, maxSpeed_));
    else if (!shuns(game)) think(game, dt);
    // In the open wasteland the floor they know lies below the ground.
    if (!told_.on && !errand_ && !turret_ && !carried && !friendly_ && (fighting() || alertAtOnce_) && game.assets().roads.empty() && !nav(game).empty()) leaveHole(game, dt);
    if (errand_ || state_ == State::Chase || (state_ == State::Cover && act_ == Act::Run) || (state_ == State::Idle && lengthSq(wish_) > 1)) {
        if (lengthSq(wish_) > 1) turnTo(std::atan2(wish_.y, wish_.x), dt);
        else turnTo(yawTo(motion_.feet, lastKnown_), dt);
    }
    if (turret_) wish_ = {};
    // Standing on the spot costs next to nothing.
    squeeze(game, dt);
    if (!carried) checkFloor(game);
    if (!carried && (lengthSq(wish_) > 0 || !motion_.grounded || lengthSq(motion_.velocity) > 1))
        motion_.step(dt, wish_, 0, tuning_, LevelSolids::Query(game.solids(), passes() ? Mover::Player : mover_, entity_));
    motion_.settle(dt);
    // Whoever falls for so long does not come back, and nobody should have to look for him.
    plunge_ = motion_.grounded || carried || motion_.velocity.z > -kFallsFast ? 0 : plunge_ + dt;
    if (plunge_ > kFallsForGood) return plunge_ = 0, game.world().damage(entity_, 1e6f, kNoEntity);
    actual_ = flat(motion_.feet - before_) / dt;
    animate(game, dt);
    game.world().setTransform(entity_, motion_.feet, Axis::fromAngles(0, yaw_ * 180 / kPi, 0));
}

// Navigation lets characters through some gaps that their capsules do not fit. Being thin for a moment helps,
// and lasts until there is room again.
void Bandit::squeeze(Game& game, float dt) {
    if (squeeze_ > 0) {
        squeeze_ -= dt;
        tuning_.capsule.radius = 0.4f * whole_.radius, tuning_.capsule.height = 0.6f * whole_.height;
    } else if (tuning_.capsule.radius < whole_.radius) {
        Contact c;
        const LevelSolids::Query solid(game.solids(), mover_, entity_);
        if (!solid.deepest(whole_, motion_.feet, 0.15f * whole_.radius, c)) tuning_.capsule = whole_;
    }
}

bool Bandit::stands() const { return motion_.grounded && state_ != State::Enter && state_ != State::Traverse; }

void Bandit::carry(World& world, Vec3 by, float turn) {
    // Home goes along if it is on the same floor.
    if (std::fabs(home_.z - motion_.feet.z) < 40 && flat(home_ - motion_.feet) < 300) home_ += by;
    motion_.feet += by;
    yaw_ += turn;
    world.setTransform(entity_, motion_.feet, Axis::fromAngles(0, yaw_ * 180 / kPi, 0));
}

// What one stands on can go away.
void Bandit::checkFloor(Game& game) {
    if (!motion_.grounded || --floorWait_ > 0) return;
    floorWait_ = 6;
    const LevelSolids::Query solid(game.solids(), mover_, entity_);
    if (!solid.support(tuning_.capsule, motion_.feet, 0.1f * tuning_.capsule.radius, tuning_.minGroundZ)) motion_.grounded = false;
}

void Bandit::hurt(Game& game, const HitBox* where, Vec3 from) {
    if (dead()) return;
    const bool front = std::cos(std::remainder(yawTo(motion_.feet, from) - yaw_, 2 * kPi)) >= 0;
    if (where && !where->painGroup.empty()) {
        pain_ = clip(game, weapon_.animPrefix + "/pain/twitch/" + (front ? "front/" : "back/") + where->painGroup, size_t(game.rng()() % 3));
        if (pain_ && !pain_->additive()) pain_ = nullptr;
        painFrame_ = 0;
    }
    aimTime_ = 0;
    pause_ = std::max(pause_, 0.35f);
    answers_ = kAnswersFor;
    say(game, "painAndDeath.pain", 0.7f);
    if (sits_) return;
    // Under fire a place to hide is wanted at once, and leaning out ends.
    // Asked before it staggers, which would use up its time for either.
    const auto rages = [&] {
        if (!mutant_ || state_ != State::Chase || reactWait_ > 0 || !motion_.grounded || length(from - motion_.feet) < 350 || game.random(0, 1) >= traits_.ragesHurt) return false;
        reactWait_ = 6;
        return react(game, {"combat/rageangry", "combat/rage"});
    };
    if (rages() || (mutant_ && (stagger(game, front) || dive(game))) || reels(game, where, from) || evades(game, traits_.dives, traits_.divesAside)) return;
    if (state_ == State::Shoot) coverWait_ = std::min(coverWait_, 0.3f);
    if (state_ == State::Cover && act_ == Act::Fire && game.random(0, 1) < 0.5f) actFor_ = 0;
    if (!fighting()) {
        lastKnown_ = foe_.feet;
        sinceSeen_ = 0;
        enter(game, State::Notice);
        game.noise(eye(), kShoutRange, this);
    }
}

// Who is down to little runs on as the part allows that was hit most.
void Bandit::limp(Game& game, const HitBox* where) {
    const Entity* e = game.world().get(entity_);
    if (!canLimp_ || !e || !e->actor) return;
    const float now = e->actor->health;
    std::string part = where && where->painGroup.compare(0, 5, "pain_") == 0 ? where->painGroup.substr(5) : "chest";
    part.erase(std::remove(part.begin(), part.end(), '_'), part.end());
    harmed_[part == "gut" ? "chest" : part] += std::max(0.0f, healthBefore_ - now);
    healthBefore_ = now;
    if (now > traits_.woundedBelow * health_) return;
    const auto most = std::max_element(harmed_.begin(), harmed_.end(), [](const auto& a, const auto& b) { return a.second < b.second; });
    std::string clipName = named(game, "combat/runforward_injured_" + most->first);
    if (clipName.empty()) clipName = named(game, "combat/runforward_injured");
    const std::shared_ptr<const AnimClip> hurt = clip(game, clipName), whole = clip(game, named(game, "combat/runforward"));
    if (!hurt || !whole || hurt->seconds() < 0.1f || whole->seconds() < 0.1f) return;
    const float was = flat(whole->endRoot().translation) / whole->seconds();
    if (!limps_) game.log("wounded " + e->name + " " + clipName);
    limps_ = true, limping_ = clipName;
    limp_ = was > 10 ? clampf(flat(hurt->endRoot().translation) / hurt->seconds() / was, 0.4f, 1) : 1;
}

void Bandit::die(Game& game, Vec3 from) {
    if (dead()) return;
    if (dropping_) dropping_ = jets_ = false, motion_.velocity = {0, 0, -dropSpeed_}, motion_.grounded = false;
    const float a = std::remainder(yawTo(motion_.feet, from) - yaw_, 2 * kPi);
    const char* side = std::fabs(a) < 0.8f ? "front" : std::fabs(a) > 2.35f ? "back" : a > 0 ? "left" : "right";
    enter(game, State::Dead);
    hushClip(game);
    errand_.reset();
    if (stands_) sits_ = stands_ = false;
    say(game, "painAndDeath.death");
    if (!model_) return;
    if (sits_ && !death_.empty()) return pain_ = nullptr, play(game, death_, false, 0.12f);
    if (const char* cramp = shockDeath(game)) return pain_ = nullptr, play(game, cramp, false, 0.08f);
    // Any that fits the side; if there is none, any at all. Running, one for that.
    const bool moves = flat(motion_.velocity) > 120, falls = !stiff_ && Ragdoll::fits(model_->model.skeleton);
    std::vector<const DeathClip*> fits, running;
    for (const std::vector<DeathClip>* list : {&model_->deaths, &model_->falls})
        for (const DeathClip& d : *list) {
            const bool forRunning = d.alias.compare(0, 12, "death/moving") == 0;
            if (d.side != side || (list == &model_->falls && !falls)) continue;
            if (moves && forRunning) running.push_back(&d);
            else if (!forRunning || list == &model_->deaths) fits.push_back(&d);
        }
    if (!running.empty()) fits = std::move(running);
    if (fits.empty())
        for (const DeathClip& d : model_->deaths) fits.push_back(&d);
    pain_ = nullptr;
    if (!fits.empty()) play(game, fits[game.rng()() % fits.size()]->alias, false, 0.12f);
}

void Bandit::lie(Game& game) {
    enter(game, State::Dead);
    if (!model_ || model_->deaths.empty()) return;
    play(game, model_->deaths[size_t(entity_) % model_->deaths.size()].alias, false, 0);
    if (player_.clip()) player_.update(player_.clip()->seconds() + 1);
}

float Bandit::damageScale(const HitBox* where) const {
    const auto it = where ? damageScales_.find(where->damageGroup) : damageScales_.end();
    return it == damageScales_.end() ? 1 : it->second;
}

Mat4 Bandit::placement(float ahead) const {
    const float yaw = yawBefore_ + std::remainder(yaw_ - yawBefore_, 2 * kPi) * ahead;
    return Mat4::translation(lerp(before_, motion_.feet, ahead) + Vec3{0, 0, motion_.stepOffset + hop_}) * Mat4::rotationZ(yaw);
}

void Bandit::pose() {
    if (!model_) return;
    Posed now;
    now.doll = doll_.active(), now.dead = state_ == State::Dead;
    if (now.doll) now.yaw = yaw_, now.feet = motion_.feet;
    else now.moves = player_.changes(), now.pain = pain_.get(), now.painFrame = pain_ ? painFrame_ : 0, now.up = aimPitch_ + 0.12f * kick_;
    if (posed_ && now == posedOf_) return;
    posed_ = true, posedOf_ = now;
    const Skeleton& skeleton = model_->model.skeleton;
    if (doll_.active()) {
        doll_.pose(joints_);
        const JointMatrix own = toMatrix(inverse(RigidTransform{axisAngle({0, 0, 1}, yaw_), motion_.feet}));
        for (JointMatrix& j : joints_) j = own * j;
        skinningPalette(skeleton, joints_, palette_);
        return;
    }
    player_.pose(skeleton, pose_);
    if (pain_) {
        Pose twitch;
        pain_->sample(painFrame_, skeleton, twitch);
        addPose(pose_, twitch, 1);
    }
    if (!lips_.empty()) mouth_.apply(skeleton, lips_, pose_);
    const float up = now.up;
    if (!now.dead && std::fabs(up) > 0.01f && !model_->aim.empty())
        turnJoints(skeleton, pose_, model_->aim, axisAngle({0, 1, 0}, -up));
    modelMatrices(skeleton, pose_, joints_);
    skinningPalette(skeleton, joints_, palette_);
    if (gun_ && hand_) {
        // The gun does not move in itself.
        std::vector<JointMatrix> own;
        modelMatrices(gun_->model.skeleton, gun_->model.skeleton.bind, own);
        skinningPalette(gun_->model.skeleton, own, gunPalette_);
    }
    if (second_ && left_ && secondPalette_.empty()) {
        std::vector<JointMatrix> own;
        modelMatrices(second_->model.skeleton, second_->model.skeleton.bind, own);
        skinningPalette(second_->model.skeleton, own, secondPalette_);
    }
}

bool Bandit::hitBy(Vec3 a, Vec3 b, BodyHit& hit) {
    // A ball around all of it. The large ones are three times as tall as others.
    const float size = std::max(1.0f, std::max(eyeHeight_, whole_.height) / 100);
    const Vec3 middle = motion_.feet + Vec3{0, 0, 45 * size + hop_}, d = b - a;
    const float t = clampf(dot(middle - a, d) / std::max(1e-6f, lengthSq(d)), 0, 1);
    if (lengthSq(a + d * t - middle) > 95 * 95 * size * size) return false;
    if (!model_ || model_->hitBoxes.empty()) {
        // No model: a cylinder will do.
        const Vec3 p = a + d * t;
        if (flat(p - middle) > tuning_.capsule.radius || std::fabs(p.z - middle.z) > 45 * size) return false;
        hit.fraction = t, hit.box = nullptr;
        return true;
    }
    pose();
    return hitBody(model_->hitBoxes, joints_, local(a), local(b), hit);
}

Vec3 Bandit::local(Vec3 p) const {
    const float c = std::cos(yaw_), s = std::sin(yaw_);
    p -= motion_.feet + Vec3{0, 0, hop_};
    return {p.x * c + p.y * s, -p.x * s + p.y * c, p.z};
}

const HitBox* Bandit::trunkBox() const {
    if (model_)
        for (const HitBox& h : model_->hitBoxes)
            if (h.damageGroup.find("torso") != std::string::npos) return &h;
    return nullptr;
}

const HitBox* Bandit::headBox() const {
    if (model_)
        for (const HitBox& h : model_->hitBoxes)
            if (h.damageGroup.find("head") != std::string::npos) return &h;
    return nullptr;
}

Vec3 Bandit::head() {
    const HitBox* const box = headBox();
    if (!box) return eye();
    pose();
    if (size_t(box->joint) >= joints_.size()) return eye();
    const Vec3 p = transformPoint(toMat4(joints_[size_t(box->joint)]), box->box.center());
    const float c = std::cos(yaw_), s = std::sin(yaw_);
    return motion_.feet + Vec3{p.x * c - p.y * s, p.x * s + p.y * c, p.z + hop_};
}

Vec3 Bandit::muzzle() {
    if (sits_) return barrel_;
    const float c = std::cos(yaw_), s = std::sin(yaw_);
    Vec3 p{24, -6, eyeHeight_ * 0.75f};
    if (model_ && hand_) {
        pose();
        RigidTransform at = tagTransform(*hand_, model_->model.skeleton, joints_);
        if (gun_)
            if (const JointTag* tag = gun_->model.def.tag("_info", "muzzle")) {
                std::vector<JointMatrix> own;
                modelMatrices(gun_->model.skeleton, gun_->model.skeleton.bind, own);
                at = at * tagTransform(*tag, gun_->model.skeleton, own);
            }
        p = at.translation;
    }
    return motion_.feet + Vec3{p.x * c - p.y * s, p.x * s + p.y * c, p.z};
}

bool Bandit::bone(int joint, float ahead, Mat4& out) {
    if (!model_) return false;
    pose();
    if (joint < 0 || size_t(joint) >= palette_.size()) return false;
    out = placement(ahead) * toMat4(palette_[size_t(joint)]);
    return true;
}

void Bandit::wound(const HitBox* where, Vec3 at, float damage) {
    if (!model_ || model_->wounded == kNone || !(damage > 0)) return;
    pose();
    const Vec3 here = local(at);
    // What bursts next to somebody has no place on the body, and stains more of it.
    const float radius = where ? clampf(6 + 1.2f * std::sqrt(damage), 8, 15) : clampf(9 + std::sqrt(damage), 12, 17);
    float best = 1e9f;
    for (const HitBox& b : model_->hitBoxes) {
        if (where) break;
        if (b.joint < 0 || size_t(b.joint) >= joints_.size()) continue;
        if (const float d = length(transformPoint(joints_[size_t(b.joint)], b.box.center()) - here); d < best) best = d, where = &b;
    }
    if (!where || where->joint < 0 || size_t(where->joint) >= palette_.size()) return;
    // How large is a guess: a shot of a pistol about as a hand.
    addWound(wounds_, transformPoint(inverseRigid(palette_[size_t(where->joint)]), here), radius);
}

void Bandit::sever(int joint) {
    if (!model_ || joint < 0 || size_t(joint) >= model_->model.skeleton.size()) return;
    const std::vector<int32_t>& parents = model_->model.skeleton.parents;
    std::vector<bool> under(parents.size());
    for (size_t i = size_t(joint); i < parents.size(); ++i)
        if (under[i] = i == size_t(joint) || (parents[i] >= 0 && under[size_t(parents[i])]); under[i]) severed_.push_back({int(i), joint});
}

// From the gun to where he aims. When the game has it on is not known: here while he sees somebody and could shoot. It
// comes to rest as his aim does.
void Bandit::drawLaser(DynamicFrame& frame, const Game& game, const Mat4& gun) {
    const EffectMeshes& m = game.assets().effects;
    if (dead() || !fighting() || !sees_ || reload_ > 0 || m.streak == kNone || m.glow == kNone) return;
    const JointTag* tag = gun_->model.def.tag("_info", "laser_pos");
    if (!tag) tag = gun_->model.def.tag("_info", "muzzle");
    if (!tag) return;
    std::vector<JointMatrix> own;
    modelMatrices(gun_->model.skeleton, gun_->model.skeleton.bind, own);
    const Vec3 from = transformPoint(gun, tagTransform(*tag, gun_->model.skeleton, own).translation);
    const Vec3 to = foe_.feet + (foe_.eye - foe_.feet) * 0.75f;
    const Axis straight = axisAlong(to - from);
    const float off = 0.06f * std::exp(-aimTime_ / 0.8f) + 0.002f, turn = aimTime_ * 5;
    const Vec3 way = normalize(straight.x + straight.y * (off * std::cos(turn)) + straight.z * (off * 0.6f * std::sin(turn * 1.3f)), straight.x);
    float reach = length(to - from) * 1.5f + 400;
    bool meets = false;  // the player
    TraceHit wall;
    if (game.solids().trace(from, from + way * reach, kShotContents, wall)) reach = std::max(1.0f, length(wall.position - from) - 1);
    // It ends on whom it meets. Close to one's own eyes it would be a broad band.
    if (const float along = dot(to - from, way); along > 0 && along < reach && length(from + way * along - to) < 16) reach = std::max(1.0f, along - (foe_.isPlayer ? 60 : 12)), meets = foe_.isPlayer;
    const auto place = [](Vec3 at, const Axis& a, Vec3 size) {
        Mat4 r;
        for (int i = 0; i < 3; ++i) r.m[i] = a.x[i] * size.x, r.m[4 + i] = a.y[i] * size.y, r.m[8 + i] = a.z[i] * size.z, r.m[12 + i] = at[i];
        return r;
    };
    const Vec3 eye = game.view().eye, end = from + way * reach;
    // The game's beam is 6 units wide, of which a quarter is bright.
    frame.add(m.streak, place(from, axisAlong(way), {reach, 6, 6})).tint = {1, 0.04f, 0.02f, 0.18f};
    frame.add(m.streak, place(from, axisAlong(way), {reach, 1.5f, 1.5f})).tint = {1, 0.3f, 0.12f, 0.8f};
    if (meets) return;
    // The dot is 6 units wide, but not less than one can see.
    const float size = std::max(3.0f, length(end - eye) * 0.004f);
    frame.add(m.glow, place(end, axisAlong(eye - end), {1, size, size})).tint = {1, 0.2f, 0.12f, 1};
}

void Bandit::draw(DynamicFrame& frame, const Game& game, float ahead) {
    if (gone_ || blownUp || !model_ || model_->mesh == kNone) return;
    pose();
    const Mat4 at = placement(ahead);
    DynamicInstance& body = frame.add(model_->shieldless != kNone && !armour_.showsShield() ? model_->shieldless : model_->mesh, at);
    if (severed_.empty()) frame.pose(body, palette_.data(), palette_.size());
    else {
        // All of it in one point.
        std::vector<JointMatrix> cut = palette_;
        for (const auto& [joint, from] : severed_) {
            JointMatrix& m = cut[size_t(joint)];
            const Vec3 end = transformPoint(joints_[size_t(from)], {});
            for (float& f : m.m) f *= 0.001f;
            m.m[3] = end.x, m.m[7] = end.y, m.m[11] = end.z;
        }
        frame.pose(body, cut.data(), cut.size());
    }
    body.hidden = bareParts(), body.foe = std::max(0.0f, foeLight_) * model_->dark;
    if (!wounds_.empty() && model_->wounded != kNone) {
        body.firstWound = uint32_t(frame.wounds.size()), body.woundCount = uint32_t(wounds_.size());
        frame.wounds.insert(frame.wounds.end(), wounds_.begin(), wounds_.end());
        DynamicInstance twin = body;
        twin.mesh = model_->wounded, twin.wounded = true;
        frame.world.push_back(twin);
    }
    const auto lost = [&](const JointTag& tag) { return std::any_of(severed_.begin(), severed_.end(), [&](const auto& s) { return s.first == model_->model.skeleton.find(tag.joint); }); };
    if (gun_ && hand_ && gun_->mesh != kNone && !empty_ && !unarmed_ && !stowed_ && !lost(*hand_)) {
        DynamicInstance& gun = frame.add(gun_->mesh, at * toMat4(toMatrix(tagTransform(*hand_, model_->model.skeleton, joints_))));
        const Mat4 held = gun.transform;
        frame.pose(gun, gunPalette_.data(), gunPalette_.size());
        if (weapon_.laser) drawLaser(frame, game, held);
    }
    if (toolHand_ && (stowed_ || weapon_.name.empty() || (beside_ && state_ == State::Idle)) && !dead() && !lost(*toolHand_))
        if (const auto it = game.assets().props.find(tool_); it != game.assets().props.end() && it->second != kNone)
            frame.add(it->second, at * toMat4(toMatrix(tagTransform(*toolHand_, model_->model.skeleton, joints_))));
    drawShield(frame, game, at);
    if (second_ && left_ && second_->mesh != kNone && !lost(*left_)) {
        DynamicInstance& other = frame.add(second_->mesh, at * toMat4(toMatrix(tagTransform(*left_, model_->model.skeleton, joints_))));
        frame.pose(other, secondPalette_.data(), secondPalette_.size());
    }
}

}  // namespace rage::game
