// The part of People for what settlers do besides standing and talking: they act in scenes, walk, and go from one of
// their places to the next.
#include <algorithm>
#include <cmath>

#include "engine/game/story/people.h"
#include "engine/game/world/entities.h"

namespace rage::game {
namespace {

using Kind = SceneStep::Kind;

constexpr float kStep = 1.0f / kTicksPerSecond;
constexpr float kPace = 62;           // units per second, for a walk without a clip
const float kTurn = radians(240);
constexpr float kArrived = 6;
constexpr float kRoom = 46;           // to whoever stands in the way
constexpr float kToDoor = 70, kDoorWide = 72;  // from where somebody opens a door before him, and what is no longer in its frame
constexpr float kLongest = 30;        // seconds; no clip keeps a scene waiting for longer
constexpr size_t kMostVoices = 8;

float turnBetween(float to, float from) { return std::remainder(to - from, 2 * kPi); }
float flatLength(Vec3 v) { return length(Vec3{v.x, v.y, 0}); }

// The shut door that whoever goes that way comes to next.
Entity* doorBefore(World& world, Vec3 feet, Vec3 ahead) {
    for (const Entity& e : world.entities()) {
        if (e.className != "idDoor_Parametric" || !e.present() || lengthSq(e.origin - feet) > 150 * 150) continue;
        const DoorLogic* const door = doorOf(world.get(e.id));
        if (!door || door->locked() || door->state() == DoorLogic::State::Open || door->state() == DoorLogic::State::Closing) continue;
        const Vec3 from = feet - e.origin;
        if (door->state() == DoorLogic::State::Opening && flatLength(from) < 1.5f * kToDoor) return world.get(e.id);
        const float y = dot(from, e.axis.y), by = dot(ahead, e.axis.y) * kToDoor;
        if ((y > 0) == (y + by > 0)) continue;
        const float x = dot(from, e.axis.x) + dot(ahead, e.axis.x) * kToDoor * (-y / by);
        if (std::fabs(x) < kDoorWide && std::fabs(from.z) < 60) return world.get(e.id);
    }
    return nullptr;
}

// "$player0", "$player1": there is only one.
Entity* named(World& world, const std::string& name) {
    if (name.compare(0, 7, "$player") == 0) return world.get(world.player());
    return name.empty() ? nullptr : world.find(name);
}

}  // namespace

// ---- Poses.

int Person::nodeNamed(People& all, std::string name) {
    std::replace(name.begin(), name.end(), ':', '/');
    std::string web, node;
    if (!splitWebNode(name, web, node)) web = baseWeb_, node = name;
    // A web of his own has little in it besides what is special about him.
    std::shared_ptr<const AnimWeb> w = all.web(web);
    int n = w ? w->find(node) : -1;
    if (n < 0 && w && node.find('/') == std::string::npos) n = w->find("hands_actionScript/" + node);  // where scenes have theirs
    if (n < 0) return -1;
    if (w != web_) {
        // The clips of the other web go on from wherever he is.
        web_ = std::move(w);
        at_ = idle_ = talkNode_ = poseNode_ = walkNode_ = -1, accent_ = -1;
        way_.clear(), accents_.clear();
    }
    return n;
}

void Person::setIdle(int node) {
    idle_ = node;
    talkNode_ = web_ ? web_->talkNode(node) : -1;
    if (!web_ || node < 0) return;
    if (web_->node(node).name.find("sit") != std::string::npos) turns_ = false;
}

void Person::settle(People& all, const Entity* place, const std::string& usual) {
    accents_.clear(), accent_ = -1;
    const std::vector<const Field*> anims = place ? place->fields.list("anims") : std::vector<const Field*>();
    const std::string first = anims.empty() ? "" : anims[0]->text("animWebNode");
    int n = first.empty() ? -1 : nodeNamed(all, first);
    if (n < 0) n = nodeNamed(all, usual);
    if (n < 0 && baseWeb_ != usual) n = nodeNamed(all, "hands_relaxed/idle");
    if (n < 0) return;
    setIdle(n);
    for (size_t i = 1; i < anims.size(); ++i) {
        std::string name = anims[i]->text("animWebNode"), web, node;
        std::replace(name.begin(), name.end(), ':', '/');
        if (!splitWebNode(name, web, node)) web = baseWeb_, node = name;
        Accent a;
        if (all.web(web) != web_ || (a.node = web_->find(node)) < 0) continue;
        a.every = clampf(float(anims[i]->number("timeBetween", 10)), 1, 600);  // 10 is a guess
        a.least = clampf(float(anims[i]->number("minLoopTime", 2)), 0, 120);
        a.most = std::max(a.least, clampf(float(anims[i]->number("maxLoopTime", 6)), 0, 120));
        a.looks = anims[i]->boolean("enableHeadTracking", true);
        a.ready = age_ + a.every * double(all.rng_() % 1000) / 1000;
        accents_.push_back(a);
    }
}

// The names of idle poses count from "idle", which is 0, over "idle2"; the numbers of the states go along.
std::string Person::pose(const char* kind, int number) const {
    const std::string now = web_ && idle_ >= 0 ? web_->node(idle_).name : "hands_relaxed/idle";
    return now.substr(0, now.find('/') + 1) + kind + (number > 0 ? std::to_string(number + 1) : "");
}

// ---- Walking.

void Person::walkTo(People& all, Vec3 to) {
    route_.clear();
    if (all.sources_.way) route_ = all.sources_.way(feet_, to);
    if (route_.empty()) route_.push_back(to);
    blocked_ = 0;
    walkNode_ = -1;
    pace_ = kPace;
    if (web_) {
        const std::string now = idle_ >= 0 ? web_->node(idle_).name : "";
        walkNode_ = web_->find(now.substr(0, now.find('/') + 1) + "walk");
        if (walkNode_ < 0) walkNode_ = web_->find("hands_relaxed/walk");
        if (const std::shared_ptr<const AnimClip> c = walkNode_ >= 0 ? clip(all, web_->node(walkNode_).clip) : nullptr; c && c->seconds() > 0)
            if (const float v = flatLength(c->root(c->lastFrame()).translation) / c->seconds(); v > 20) pace_ = std::min(v, 260.0f);
    }
    float far = 0;
    Vec3 at = feet_;
    for (const Vec3& p : route_) far += flatLength(p - at), at = p;
    expected_ = far / pace_;
}

void Person::walk(People& all, World& world, const Listener& who, float dt) {
    if (waiting_ || (speaking_ && why_ != Reason::Scene)) return;  // stops to talk
    while (!route_.empty() && flatLength(route_.front() - feet_) < kArrived) route_.erase(route_.begin());
    if (route_.empty()) {
        home_ = yaw_;
        return;
    }
    const Vec3 d = route_.front() - feet_;
    const float far = flatLength(d), want = turnBetween(std::atan2(d.y, d.x), yaw_);
    yaw_ += clampf(want, -kTurn * dt, kTurn * dt);
    home_ = yaw_;
    const Vec3 ahead{std::cos(yaw_), std::sin(yaw_), 0}, other = who.feet - feet_;
    if (flatLength(other) < kRoom && std::fabs(other.z) < 90 && dot(other, ahead) > 0) {
        blocked_ += dt;
        return;
    }
    if (Entity* const shut = doorBefore(world, feet_, ahead)) return doorOf(shut)->open(world, *shut, entity_);  // and waits until it is
    const float go = std::min(far, pace_ * dt * std::max(0.0f, std::cos(want)));
    Vec3 to = feet_ + normalize(Vec3{d.x, d.y, 0}) * go;
    to.z += d.z * (go / far);
    if (float height; all.sources_.floor && all.sources_.floor(to, height)) to.z = height;
    feet_ = to;
    world.setTransform(entity_, to, Axis::fromAngles(0, yaw_ * 180 / kPi, 0));
}

void Person::roam(People& all, World& world, float dt) {
    if (stops_.empty() || inScene_) return;
    if (walking()) {
        if (route_.size() > 1 || flatLength(route_[0] - feet_) >= kArrived) return;
        route_.clear();
        const Stop& s = stops_[stop_];
        home_ = s.yaw;
        const int before = idle_;
        settle(all, world.find(s.node), "hands_relaxed/idle");
        if (idle_ < 0) setIdle(before);
        stay_ = 12 + float(all.rng_() % 1600) / 100;
        return;
    }
    if ((stay_ -= dt) > 0 || near_) return;
    // Not the one where he is.
    const size_t n = stops_.size();
    stop_ = (stop_ + (n > 1 ? 1 + all.rng_() % (n - 1) : 0)) % n;
    if (flatLength(stops_[stop_].at - feet_) < 2 * kArrived) {
        stay_ = 30;
        return;
    }
    walkTo(all, stops_[stop_].at);
    // Sliding there would be worse than staying.
    if (walkNode_ < 0) route_.clear(), stops_.clear();
}

// ---- Scenes.

void Person::sceneOver() {
    poseNode_ = -1, once_ = false;
    saying_ = nullptr;
    focus_.clear(), focusBody_ = false;
    mayLook_ = true;
    route_.clear();
}

bool Person::act(People& all, World& world, const SceneStep& s, float t, const Listener& who) {
    const Entity* self = world.get(entity_);
    const auto distanceTo = [&](const Entity& e) {
        const Vec3 d = (e.id == world.player() ? who.feet : e.origin) - feet_;
        return flatLength(d) + std::max(0.0f, std::fabs(d.z) - 100);
    };
    switch (s.kind) {
    case Kind::Say:
    case Kind::SayNear: {
        if (saying_ == &s) {
            if (speaking_ && why_ == Reason::Scene) return false;
            saying_ = nullptr;
            return true;
        }
        if (speaking_ || waiting_) return false;  // lets himself finish
        const Entity* to = s.kind == Kind::SayNear && s.distance > 0 ? named(world, s.entity) : nullptr;
        // Who can talk to him from there also gets an answer.
        if (to && distanceTo(*to) > (to->id == world.player() ? std::max(s.distance, kTalkReach + 16) : s.distance)) return false;
        say(all, s.text, Reason::Scene);
        if (!s.flag) return true;
        saying_ = &s;
        return false;
    }
    case Kind::Quiet:
        silence(all);
        return true;
    case Kind::Focus: {
        const Entity* e = named(world, s.entity);
        focus_ = e ? e->name : "", focusBody_ = e && s.flag;
        return true;
    }
    case Kind::Loop:
    case Kind::Play:
    case Kind::Pose: {
        if (t <= 0) {
            const int n = nodeNamed(all, s.text);
            if (n < 0) return true;
            std::string web, by;
            const int via = splitWebNode(s.via, web, by) ? web_->find(by) : web_->find(s.via);
            route_.clear();
            accent_ = -1, gesturing_ = false;
            poseNode_ = n, once_ = s.kind == Kind::Play;
            if (via >= 0) way_ = {via, n};
            else if (at_ == n && once_) at_ = -1, go(n);
            else go(n);
            if (!s.flag && !(s.kind == Kind::Loop && s.seconds > 0)) return true;
            return false;
        }
        if (s.kind == Kind::Loop) return t >= s.seconds;
        const bool there = poseNode_ < 0 || (at_ == poseNode_ && way_.empty());
        if (s.kind == Kind::Pose) return there || t > kLongest;
        const std::shared_ptr<const AnimClip> c = poseNode_ < 0 ? nullptr : clip(all, web_->node(poseNode_).clip);
        // One that goes round and round counts once.
        return (there && (!c || poseNode_ < 0 || t >= c->seconds())) || t > kLongest;
    }
    case Kind::TurnTo: {
        const Entity* e = s.spot ? nullptr : named(world, s.entity);
        if (!e && !s.spot) return true;
        const Vec3 d = (s.spot ? s.at : e->id == world.player() ? who.feet : e->origin) - feet_;
        if (flatLength(d) < 1) return true;
        home_ = std::remainder(std::atan2(d.y, d.x) + float(s.number) * kPi / 180, 2 * kPi);
        return std::fabs(turnBetween(home_, yaw_)) < 0.05f || t > 3;
    }
    case Kind::MoveTo: {
        const Entity* e = named(world, s.entity);
        Entity spot;
        if (s.spot) spot.origin = s.at, e = &spot;
        if (!e) return true;
        const bool player = e->id == world.player();
        const Vec3 to = player ? who.feet : e->origin;
        if (t <= 0) {
            poseNode_ = -1, once_ = false;
            if (distanceTo(*e) > std::max(s.distance, kArrived)) walkTo(all, to);
            else route_.clear();
        }
        const bool there = distanceTo(*e) <= std::max(s.distance, kArrived), late = t > expected_ * 1.5f + 8;
        if (!there && walking() && !late) return false;
        route_.clear();
        if (!there && (s.number & 2) && !player) {
            feet_ = to;
            if (!s.spot) yaw_ = std::atan2(e->axis.x.y, e->axis.x.x);
            world.setTransform(entity_, to, Axis::fromAngles(0, yaw_ * 180 / kPi, 0));
        }
        home_ = s.number & 1 && !player ? std::atan2(e->axis.x.y, e->axis.x.x) : lengthSq(s.face) > 0 ? std::atan2(s.face.y, s.face.x) : yaw_;
        return true;
    }
    case Kind::Near: {
        const Entity* e = named(world, s.entity);
        if (!e) return true;
        if (s.distance > 0) return distanceTo(*e) <= s.distance;
        return !e->clip || e->clip->touches(e->origin, e->axis, {who.feet + Vec3{-16, -16, 0}, who.feet + Vec3{16, 16, 88}});
    }
    case Kind::Idle:
        poseNode_ = -1, once_ = false;
        return true;
    case Kind::Stand:
    case Kind::Sit: {
        const std::string name = pose(s.kind == Kind::Sit ? "idle_sit" : "idle", s.number);
        const int n = web_ ? web_->find(name) : -1;
        if (n < 0) return true;
        accents_.clear(), accent_ = -1;
        setIdle(n);
        if (self) all.keep(*self, [&](People::Kept& k) { k.idle = name; });
        return true;
    }
    case Kind::Place: {
        if (!self || s.text.empty()) return true;
        for (const std::string& t2 : self->targets) {
            const Entity* node = world.find(t2);
            if (!node || node->className != "idActionNode" || !sameName(node->fields.text("groupName"), s.text)) continue;
            if (length(node->origin - feet_) < 48) settle(all, node, "hands_relaxed/idle");
            all.keep(*self, [&](People::Kept& k) { k.place = s.text; });
            break;
        }
        return true;
    }
    case Kind::Heed:
        if (self) all.keep(*self, [&](People::Kept& k) { k.ignores = !s.flag; });
        return true;
    case Kind::Look:
        mayLook_ = s.flag;
        return true;
    case Kind::Talk:
        if (speaking_ || waiting_) return true;
        // What never ends and only opens a screen, such as a game of cards, is for the player to begin. The script that
        // follows on it ends with this step, and he could not get away.
        if (const TalkChoice c = chooseTalk(interactions_, world.jobs(), all.story_.query(), all.story_.heard()); c.what == TalkChoice::What::Message && !c.item->messageOnce && !c.item->trigger.empty()) return true;
        talk(all, world);
        return true;
    default: return true;
    }
}

bool People::moves(EntityId actor) const {
    return std::any_of(people_.begin(), people_.end(), [&](const Person& p) { return p.entity_ == actor; }) || (others_ && others_->moves(actor));
}

bool People::act(World& world, EntityId actor, const SceneStep& step, float seconds) {
    Person* p = find(actor);
    if (!p && others_ && others_->moves(actor)) return others_->act(world, actor, step, seconds);
    if (!p || !p->present_) return false;  // on the point of coming in
    return p->act(*this, world, step, seconds, who_);
}

void People::playScenes(World& world) {
    std::vector<SceneLogic*> going;
    for (const EntityId id : scenes_)
        if (SceneLogic* s = sceneOf(world.get(id))) {
            s->setStaged();
            if (!s->running()) continue;
            s->perform(world, *world.get(id), this);
            if (s->running()) going.push_back(s);
        }
    for (Person& p : people_) {
        bool in = false, busy = false;
        if (!going.empty() && p.present_) {
            const std::string name = lowerName(world.get(p.entity_)->name);
            for (const SceneLogic* s : going)
                if (s->has(name)) in = true, busy |= s->busy(name);
        }
        if (const auto t = told_.find(p.entity_); t != told_.end() && p.present_) in = true, busy |= t->second;
        if (p.inScene_ && !in) p.sceneOver();
        p.inScene_ = in, p.acting_ = busy;
    }
    // While somebody talks to the player, and for a moment after each of his lines, what a loudspeaker had begun to say
    // before stays out of the way: bits of it would flash up between them.
    constexpr float kBetweenLines = 3;
    for (Voice& v : voices_) {
        const float far = lengthSq(nearest(v) - who_.feet);
        const bool talk = std::any_of(people_.begin(), people_.end(), [&](const Person& p) {
            return p.present_ && p.speaking_ && !p.line_.textKey.empty() && p.inLine_ < v.in && lengthSq(p.feet_ - who_.feet) < std::min(far, 200.0f * 200);
        });
        v.held = talk ? kBetweenLines : v.held - kStep;
    }
    for (size_t i = 0; i < voices_.size();)
        if ((voices_[i].in += who_.skipping ? 0 : kStep) >= voices_[i].line.seconds) voices_.erase(voices_.begin() + std::ptrdiff_t(i));
        else ++i;
}

void People::keep(const Entity& e, const std::function<void(Kept&)>& change) {
    change(kept_[lowerName(e.name)]);
    StateIo io;
    io.map(kept_, [&](Kept& k) { io.io(k.ignores), io.io(k.idle), io.io(k.place); });
    story_.extras()[keptAs_] = std::move(io.bytes());
}

std::string People::clipOfNode(std::string name, const std::string& usual) {
    std::replace(name.begin(), name.end(), ':', '/');
    std::string webName, node;
    std::shared_ptr<const AnimWeb> w;
    if (splitWebNode(name, webName, node)) w = web(webName);
    else node = name;
    int n = w ? w->find(node) : -1;
    if (n < 0 && (w = web(usual))) n = w->find(node);
    return n < 0 ? std::string() : w->node(n).clip;
}

void People::sendTo(EntityId person, const std::string& node) {
    Person* const p = find(person);
    const int n = p ? p->nodeNamed(*this, node) : -1;
    if (n < 0) return;
    p->accent_ = -1, p->gesturing_ = false;
    p->setIdle(n), p->go(n);
}

bool People::announcing(EntityId speaker) const {
    return std::any_of(voices_.begin(), voices_.end(), [&](const Voice& v) { return v.entity == speaker; });
}

void People::announce(World& world, EntityId speaker, EntityId person) {
    const Entity* e = world.get(speaker);
    Person* const p = person != kNoEntity ? find(person) : nullptr;
    if (e && p && p->present_ && p->model_ && !p->waiting_ && (!p->speaking_ || p->why_ == Person::Reason::Scene)) return p->say(*this, e->fields.text("voiceOver"), Person::Reason::Scene);
    if (!e) return;
    const size_t cues = cues_.size(), voices = voices_.size();
    announce(world, speaker, e->fields.text("voiceOver"), e->fields.text("voiceOverTalkerName"));
    // Who fights, or only sits in something that moves, is none of us, but the words are still his: from his mouth, not from
    // where the level keeps them.
    const Entity* const who = person != kNoEntity ? world.get(person) : nullptr;
    if (!who || !who->present() || (who->actor ? who->actor->dead : who->className != "idAnimated_AnimWeb")) return;
    const Vec3 mouth = who->origin + Vec3{0, 0, who->actor ? 64.0f : 40.0f};  // guesses; the latter for one who sits
    if (cues_.size() > cues) cues_.back().mouth = mouth, cues_.back().follows = who->id;
    if (voices_.size() == voices) return;
    voices_.back().at = mouth, voices_.back().reach = 0;
    const std::string key = who->fields.text("npcName", who->fields.text("subtitleName"));
    if (voices_.back().name.empty() && !key.empty()) voices_.back().name = sources_.text ? sources_.text(key) : key;
}

void People::announce(World& world, EntityId speaker, const std::string& voiceOver, const std::string& key) {
    const Entity* e = world.get(speaker);
    if (!e || voices_.size() >= kMostVoices || !sources_.line) return;
    Voice v;
    v.entity = speaker, v.at = e->origin;
    if (e->className == "idSound" && e->fields.text("parms.soundShaderFlags").find("SSF_GLOBAL") == std::string::npos) v.reach = std::max(0.0f, float(e->fields.number("parms.maxDistance")));
    v.name = sources_.text && !key.empty() ? sources_.text(key) : key;
    if (!sources_.line(voiceOver, uint32_t(rng_()), v.line)) return;
    if (!v.line.sample.empty()) cues_.push_back({speaker, v.line.sample, v.at, true, kNoEntity});
    voices_.push_back(std::move(v));
}

bool People::caption(EntityId speaker, const std::string& voiceOver, const std::string& key, uint32_t pick, const Vec3* at, VoiceLine& line) {
    if (!sources_.line || !sources_.line(voiceOver, pick, line)) return false;
    if (at && voices_.size() + 1 < kMostVoices) voices_.push_back({speaker, sources_.text && !key.empty() ? sources_.text(key) : key, line, *at});
    return true;
}

bool People::caption(EntityId speaker, const std::string& voiceOver, const std::string& key, uint32_t pick, const std::vector<Loudspeaker>& from, VoiceLine& line) {
    const size_t before = voices_.size();
    if (!caption(speaker, voiceOver, key, pick, from.empty() ? nullptr : &from[0].at, line)) return false;
    if (voices_.size() > before) voices_.back().reach = from[0].reach, voices_.back().others.assign(from.begin() + 1, from.end());
    return true;
}

void People::cut(EntityId speaker) {
    voices_.erase(std::remove_if(voices_.begin(), voices_.end(), [&](const Voice& v) { return v.entity == speaker; }), voices_.end());
}

}  // namespace rage::game
