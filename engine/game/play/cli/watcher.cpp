#include "engine/game/play/cli/watcher.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace rage::game {

namespace {

constexpr float kStep = 1.0f / 60;

std::string number(double v, int digits = 0) {
    char text[48];
    std::snprintf(text, sizeof text, "%.*f", digits, v);
    return text;
}

float level(Vec3 v) { return std::sqrt(v.x * v.x + v.y * v.y); }

std::string clipOf(const Bandit& b) {
    const AnimClip* const c = b.moves().clip();
    if (!c) return "no clip";
    const size_t from = c->name().find("md6mesh/");
    return from == std::string::npos ? c->name() : c->name().substr(from + 8);
}

}  // namespace

bool Watcher::visible(Game& game, Vec3 at) const {
    const Vec3 way = at - game.playerEye();
    const float d = length(way);
    if (d > 2500 || game.driving()) return false;
    const GameView v = game.view();
    return d < 60 || (std::fabs(std::remainder(std::atan2(way.y, way.x) - v.yaw, 2 * kPi)) < 0.75f && game.solids().sees(game.playerEye(), at));
}

void Watcher::tell(Game& game, const Bandit& who, One& one, const char* what, const std::string& more, double again) {
    const double now = game.seconds();
    if (const auto last = one.told.find(what); last != one.told.end() && now < last->second + again) return;
    one.told[what] = now;
    const Entity* const e = game.world().get(who.entity());
    ++counts_[one.seen][what];
    const Vec3 f = who.feet(), p = game.playerFeet();
    std::printf("%8.2f  WATCH %s | %s | %s | seen %d | %s %s | at (%.0f %.0f %.0f) | player (%.0f %.0f %.0f) | %s\n", now, what, map_.c_str(), e ? e->name.c_str() : "?", int(one.seen), stateName(who.state()), clipOf(who).c_str(), double(f.x), double(f.y),
                double(f.z), double(p.x), double(p.y), double(p.z), more.c_str());
}

void Watcher::hear(Game& game, const std::string& line) {
    const auto word = [&](const char* key) -> std::string {
        const size_t at = line.find(key);
        if (at == std::string::npos) return {};
        const size_t from = at + std::string_view(key).size();
        return line.substr(from, line.find(' ', from) - from);
    };
    if (const std::string by = word(" Damaged player1 by "); !by.empty()) {
        const Entity* const e = game.world().find(by);
        for (const auto& b : game.bandits()) {
            if (!e || b->entity() != e->id || !b->weapon().hitscan || b->weapon().melee || b->sitting() || !b->firing()) continue;
            const Vec3 mine[] = {game.playerEye(), game.playerFeet() + Vec3{0, 0, 45}, game.playerFeet() + Vec3{0, 0, 15}};
            const auto open = [&](Vec3 from) { return std::any_of(std::begin(mine), std::end(mine), [&](Vec3 at) { return game.solids().shootsPast(from, at); }); };
            One& one = of(*b);
            one.seen = visible(game, b->chest());
            if (!open(b->eye()) && !open(b->chest())) tell(game, *b, one, "shoots through", "away " + number(length(b->feet() - game.playerFeet())));
            else if (const Vec3 tip = b->barrel(); !open(tip)) {
                // Either the gun itself sticks in something, or what he looks over is in front of it.
                const Vec3 body = {b->feet().x, b->feet().y, tip.z};
                const float away = length(b->feet() - game.playerFeet());
                TraceHit hit;
                if (game.solids().trace(body, tip, kShotContents, hit)) tell(game, *b, one, "barrel in a wall", "deep " + number(length(tip - hit.position)) + ", gun " + number(length(tip - body)) + ", away " + number(away));
                else if (game.solids().trace(tip, mine[1], kShotContents, hit)) tell(game, *b, one, "barrel behind an edge", "wall after " + number(length(hit.position - tip)) + ", away " + number(away));
            }
        }
        return;
    }
    if (const std::string id = word(" says "); !id.empty()) {
        const size_t at = line.find(" says " + id) + 7 + id.size();
        const std::string event = at < line.size() ? line.substr(at, line.find(' ', at) - at) : "";
        for (const auto& b : game.bandits()) {
            if (b->entity() != EntityId(std::atoi(id.c_str()))) continue;
            ++says_[event][b->dead() ? "dead" : b->fighting() ? b->threatens() ? "fights" : "fights, player not in sight" : stateName(b->state())];
            One& one = of(*b);
            one.seen = visible(game, b->chest());
            if (b->dead() && one.died > 0 && game.seconds() > one.died + 0.5) tell(game, *b, one, "speaks dead", event);
            else if (!game.playerAlive() && game.phase() == Game::Phase::Playing && event.rfind("awareness.", 0) == 0) tell(game, *b, one, "speaks of a dead player", event);
        }
    }
}

void Watcher::step(Game& game) {
    const double now = game.seconds();
    const std::string& map = game.world().map();
    if (world_ != &game.world() || map != map_ || now < since_) all_.clear(), world_ = &game.world(), map_ = map, down_ = -9;
    since_ = now, seconds_ += double(kStep), ++steps_;
    const HudState hud = game.hud();
    const bool fired = hud.clip < clip_ && clip_ - hud.clip < 10;
    clip_ = hud.clip;
    if (game.phase() == Game::Phase::Cinematic) return;
    // They are put back to their posts when he gets up, and nobody sees it.
    if (!game.playerAlive()) down_ = now;
    const bool dark = now < down_ + 0.5;
    for (const auto& p : game.bandits()) {
        Bandit& b = *p;
        One& one = of(b);
        const Entity* const e = game.world().get(b.entity());
        const bool there = e && e->present() && !b.gone(), was = one.there;
        if (!there) {
            if (was && one.dead) {
                lay_.push_back(now - one.died);
                if (!dark && visible(game, one.feet + Vec3{0, 0, 20})) one.seen = true, tell(game, b, one, "goes before one's eyes", "lay " + number(now - one.died, 1) + ", away " + number(length(one.feet - game.playerFeet())));
            } else if (was && one.known && !dark && visible(game, one.feet + Vec3{0, 0, 50})) {
                one.seen = true, tell(game, b, one, "alive and gone", "away " + number(length(one.feet - game.playerFeet())));
            }
            one.there = false, one.known = true;
            continue;
        }
        const Vec3 feet = b.feet(), moved = feet - one.feet;
        if (steps_ % 6 == 0 || !was) one.seen = visible(game, b.dead() ? feet + Vec3{0, 0, 20} : b.chest());
        if (b.dead()) {
            if (!one.dead) one.died = now;
            if (b.blownUp) { one.there = true, one.dead = true, one.feet = feet; continue; }
            if (b.ragdoll().active()) {
                const Vec3 m = b.ragdoll().middle();
                TraceHit hit;
                const bool held = game.solids().trace(m, m - Vec3{0, 0, 70}, kContentsSolid | kContentsPlayerClip | kContentsMonsterClip | kShotContents, hit);
                if (held || !b.ragdoll().resting()) one.hung = -1;
                else if (one.hung < 0) one.hung = now;
                else if (now > one.hung + 2) tell(game, b, one, "body hangs", "height " + number(m.z), 1e9);
            }
            one.dead = one.there = one.known = true, one.feet = feet;
            continue;
        }
        const Bandit::State s = b.state();
        const bool free = !b.sitting() && !b.dropping() && s != Bandit::State::Enter && s != Bandit::State::Traverse, begun = was && !one.dead;
        if (one.known && !was && one.seen && !dark && !b.dropping() && s != Bandit::State::Enter && length(feet - game.playerFeet()) < 1500) tell(game, b, one, "appears before one's eyes", "away " + number(length(feet - game.playerFeet())));
        one.known = one.there = true, one.dead = false;
        if (one.seen) one.watched += double(kStep), seconds1_ += double(kStep);
        if (!begun || !free || dark) {
            one.feet = one.stoodAt = feet, one.yaw = b.yaw(), one.stood = now, one.slid = one.walled = one.noFloor = -1, one.slide = one.fell = 0;
            continue;
        }
        if (one.seen && steps_ % 12 == 0 && !b.weapon().melee && (s == Bandit::State::Shoot || s == Bandit::State::Own || s == Bandit::State::Cover)) {
            const Vec3 tip = b.barrel(), body = {feet.x, feet.y, tip.z};
            TraceHit hit;
            const float deep = game.solids().trace(body, tip, kShotContents, hit) ? length(tip - hit.position) : 0;
            if (deep < 6) one.stuck = -1;
            else if (one.stuck < 0) one.stuck = now;
            else if (now > one.stuck + 0.5) tell(game, b, one, "gun stuck in something", "deep " + number(deep) + ", gun " + number(length(tip - body)) + ", away " + number(length(feet - game.playerFeet())));
        }
        const float way = level(moved);
        if (length(moved) > 60) tell(game, b, one, "jumps to another place", "by " + number(length(moved)));
        else if (std::fabs(std::remainder(b.yaw() - one.yaw, 2 * kPi)) > 1.2f) tell(game, b, one, "turns at once", "by " + number(std::fabs(std::remainder(b.yaw() - one.yaw, 2 * kPi)) * 180 / kPi));
        // The ground he covers against that of the clip that plays.
        const AnimClip* const clip = b.moves().clip();
        const float own = clip && clip->seconds() > 0 ? level(clip->endRoot().translation) / clip->seconds() * b.moves().speed : 0, speed = way / kStep;
        if (clip && b.moves().looping() && speed > 45 && speed > 1.7f * own + 20 && length(moved) < 60 && !b.shocked() && !b.controlled()) {
            if (one.slid < 0) one.slid = now, one.slide = 0;
            one.slide += way - own * kStep;
            if (one.slide > 60) tell(game, b, one, own < 10 ? "slides standing" : "steps too slow", "by " + number(one.slide) + " at " + number(speed) + ", clip " + number(own));
        } else {
            one.slid = -1;
        }
        // A thin core of him.
        const LevelSolids::Query solid(game.solids(), Mover::Character, b.entity(), false, false);
        Contact c;
        if (steps_ % 6 == 0) {
            if (!solid.deepest({9, 50}, feet + Vec3{0, 0, 22}, 1, c)) one.walled = -1;
            else if (one.walled < 0) one.walled = now;
            else if (now > one.walled + 0.7) tell(game, b, one, "stands in something", "deep " + number(c.depth, 1));
        }
        one.fell = moved.z < -4 ? one.fell - moved.z : 0;
        if (one.fell > 700) tell(game, b, one, "falls far", "by " + number(one.fell));
        // Under fire, and he does nothing about it.
        if (fired) {
            const Vec3 to = b.chest() - game.playerEye(), look = forwardFromAngles(game.view().yaw, game.view().pitch);
            if (length(to) < 2500 && dot(normalize(to), look) > 0.998f && game.solids().shootsPast(game.playerEye(), b.chest())) one.shots = now > one.shotLast + 2.5 ? 1 : one.shots + 1, one.shotSince = one.shots == 1 ? now : one.shotSince, one.shotLast = now;
        }
        const bool acts = b.firing() || b.hiding() || s == Bandit::State::Shoot || s == Bandit::State::Strike || s == Bandit::State::Throw || s == Bandit::State::React || b.shocked();
        if (length(feet - one.stoodAt) > 25 || (acts && s != Bandit::State::Shoot) || b.firing()) one.stoodAt = feet, one.stood = now;
        const double takes = now - std::max(one.stood, one.shotSince);
        if (takes > 5 && now < one.shotLast + 2.5 && one.shots >= 4 && b.quarry()) tell(game, b, one, "stands for nothing under fire", "for " + number(takes, 1) + ", shots " + std::to_string(one.shots) + ", away " + number(length(feet - game.playerFeet())));
        one.feet = feet, one.yaw = b.yaw();
    }
}

void Watcher::report() const {
    std::printf("WATCHED %.0f s, %.0f s of somebody in sight\n", seconds_, seconds1_);
    for (int seen : {1, 0})
        for (const auto& [what, n] : counts_[seen]) std::printf("WATCHED %s: %d %s\n", seen ? "in sight" : "out of sight", n, what.c_str());
    for (const auto& [event, how] : says_)
        for (const auto& [state, n] : how) std::printf("SAID %s | %s | %d\n", event.c_str(), state.c_str(), n);
    std::vector<double> lay = lay_;
    std::sort(lay.begin(), lay.end());
    if (!lay.empty()) std::printf("WATCHED bodies that went away: %zu, after %.0f s at the least, %.0f in the middle\n", lay.size(), lay.front(), lay[lay.size() / 2]);
}

}  // namespace rage::game
