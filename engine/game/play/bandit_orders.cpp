// The part of Bandit that does what the level orders its encounter group to do. See world/encounters.h.
#include "engine/game/play/bandit.h"

#include "engine/game/play/game.h"

namespace rage::game {
namespace {

constexpr float kClimbs = 400;
constexpr float kAskAgain = 0.5f;   // seconds
constexpr float kLeash = 90;        // may be so much further out than its place reaches
constexpr float kOthers = 20000;    // further away than any place: what is not marked for his class comes after what is
constexpr float kFallBackFor = 7;   // seconds in which it thinks of nothing but getting there

bool suits(CombatRole role, CombatHint::Kind kind) {
    switch (role) {
    case CombatRole::Defend: return kind == CombatHint::Kind::Defend;
    case CombatRole::Assault: return kind == CombatHint::Kind::Assault;
    case CombatRole::Flank: return kind == CombatHint::Kind::Flank;
    case CombatRole::Charge: return false;
    }
    return false;
}

}  // namespace

void Bandit::takeOrders(Game& game, float dt) {
    falling_ = std::max(0.0f, falling_ - dt), firing_ = std::max(0.0f, firing_ - dt);
    if (bored_ < 0) bored_ = std::min(0.0f, bored_ + dt);
    // Cover may drive on, and whoever has his place behind it goes along.
    if (post_)
        if (const Entity* h = post_->entity == kNoEntity ? nullptr : game.world().get(post_->entity); h && h->bindParent != kNoEntity) post_->at = h->origin;
    if ((ordersWait_ -= dt) > 0) return;
    ordersWait_ = kAskAgain;
    const Entity* self = game.world().get(entity_);
    const std::string group = self && self->actor ? self->actor->group : std::string();
    const CombatOrders* o = group.empty() ? nullptr : game.orders(group);
    most_ = o ? o->maxFirers : -1;
    fair_ = !o || o->type != StageType::NoGoodwill;
    if (!o) {
        post_.reset(), charging_ = stays_ = false, stage_ = 0;
        return;
    }
    stays_ = o->stayInCombat;
    // The class he wears is for the places of his group's stages. By himself he holds one only where nobody leads.
    if (!o->hints.empty() && !friendly_) guards_ = false;
    // Its place in the group, and how many are left.
    size_t place = 0, alive = 0;
    bool fight = false;
    for (const std::unique_ptr<Bandit>& b : game.bandits()) {
        const Entity* e = b->dead() ? nullptr : game.world().get(b->entity());
        if (!e || !e->present() || !e->actor || e->actor->group != group) continue;
        ++alive;
        if (b->entity() < entity_) ++place;
        fight |= b.get() != this && b->fighting();
    }
    if (fight && o->together == CombatOrders::Alert::Combat && !fighting() && !sits_ && state_ != State::Enter && !dropping_ && foe_.alive) {
        lastKnown_ = foe_.feet, sinceSeen_ = 0;
        enter(game, State::Notice);
    }
    fought_ = fighting() ? fought_ + kAskAgain : 0;
    const std::optional<CombatRole> role = o->role(place);
    charging_ = o->breached || role == CombatRole::Charge || (o->rushUnits >= 0 && int(alive) <= o->rushUnits) || (o->rushTime >= 0 && fought_ > o->rushTime);
    if (o->version == stage_ && (post_ || !role)) return;
    const bool fresh = o->version != stage_;
    stage_ = o->version;
    post_.reset();
    // Those who fight beside the player take the places of a stage also when it has none for them by name.
    const bool any = friendly_ && !role && !guards_;
    if (charging_ || (!role && !any) || turret_ || (guards_ && !friendly_)) return;
    // The nearest of the places for this role, and rather one that nobody has.
    // A marksman stays up where he is rather than to run to the foot of another rock.
    // Some places are for one class, and those who wear it.
    float best = 1e9f;
    const std::string kind = self->fields.text("aiEditable.behaviors.combatHintClass", self->fields.text("aiEditable.movement.combatHintClass"));
    for (const CombatHint& h : o->hints) {
        if (!any && !suits(*role, h.kind)) continue;
        if (marksman() && (std::fabs(h.origin.z - motion_.feet.z) > kClimbs || (h.only && (kind.empty() || kind.back() != h.only)))) continue;
        float score = length(h.origin - motion_.feet);
        if (const char own = kind.empty() ? 0 : kind.back(); h.only != own) score += h.only ? 2 * kOthers : kOthers;
        for (const std::unique_ptr<Bandit>& b : game.bandits())
            if (b.get() != this && !b->dead() && b->post_ && b->post_->entity == h.entity) score += 400;
        if (score < best) best = score, post_ = Post{h.entity, h.origin, std::max(64.0f, h.radius)};
    }
    if (!post_ && marksman()) post_ = Post{kNoEntity, motion_.feet, 64};
    // And they go there before anybody comes.
    if (post_ && friendly_) home_ = post_->at, returns_ = true;
    if (post_ && fresh && fighting() && !atPost() && (o->type == StageType::Fallback || o->type == StageType::Retreat)) {
        falling_ = kFallBackFor;
        coverWait_ = 0;
        if (state_ == State::Shoot || state_ == State::Cover) enter(game, State::Chase);
    }
}

std::optional<Vec3> Bandit::fakeEnemy(Game& game) {
    const Entity* self = game.world().get(entity_);
    const CombatOrders* o = self && self->actor && !self->actor->group.empty() ? game.orders(self->actor->group) : nullptr;
    return o ? game.sides().fakeEnemy(game.world(), entity_, o) : std::nullopt;
}

// How many may fire at the player at once where the level says nothing. A guess: the largest number that a level gives.
constexpr int kFairFirers = 3;

// Some groups take turns.
bool Bandit::mayShoot(Game& game) const {
    if (most_ < 0) {
        if (!fair_ || !foe_.isPlayer) return true;
        int n = 0;
        for (const std::unique_ptr<Bandit>& b : game.bandits()) n += b.get() != this && !b->dead() && b->firing_ > 0 && b->foe_.isPlayer;
        return n < kFairFirers;
    }
    const Entity* self = game.world().get(entity_);
    if (!self || !self->actor) return true;
    int n = 0;
    for (const std::unique_ptr<Bandit>& b : game.bandits()) {
        const Entity* e = b.get() == this || b->dead() || b->firing_ <= 0 ? nullptr : game.world().get(b->entity());
        n += e && e->actor && e->actor->group == self->actor->group;
    }
    return n < std::max(1, most_);
}

bool Bandit::atPost(float more) const { return !post_ || length(Vec3{post_->at.x - motion_.feet.x, post_->at.y - motion_.feet.y, 0}) < post_->radius + more; }

// Whether its orders let it stand there.
bool Bandit::allowed(Vec3 spot) const {
    if (charging_) return false;
    return !post_ || length(Vec3{post_->at.x - spot.x, post_->at.y - spot.y, 0}) < post_->radius + kLeash;
}

}  // namespace rage::game
