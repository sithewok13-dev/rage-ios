#include "engine/game/story/action_script.h"

#include <algorithm>

namespace rage::game {
namespace {

using Kind = SceneStep::Kind;

constexpr uint32_t kMostRuns = 16, kMostSteps = 4096;
constexpr float kLineAlone = 2;  // seconds for a line that nobody can say
constexpr float kNearAlone = 30;
constexpr uint32_t kComing = 6;

// The arguments of one event. The maps leave out a value that is 0, but not the argument.
struct Arguments {
    std::vector<const Field*> list;
    double number(size_t i, double fallback = 0) const {
        const Field* p = i < list.size() ? list[i] : nullptr;
        return p ? p->number("intVal", fallback) : fallback;
    }
    float real(size_t i) const { return i < list.size() ? float(list[i]->number("floatVal.x")) : 0; }
    std::string text(size_t i) const {
        if (i >= list.size()) return {};
        const std::string s = list[i]->text("strVal");
        return s.empty() ? list[i]->text("declVal") : s;
    }
    Vec3 vector(size_t i) const { return i < list.size() ? list[i]->vector("floatVal") : Vec3{}; }
    bool on(size_t i) const { return number(i) != 0; }
};

float secondsOf(double ms) { return ms < 0 ? -1.0f : float(std::min(ms, 3.6e6) / 1000); }

struct Known {
    const char* name;
    void (*read)(const Arguments&, SceneStep&);
};
const Known kKnown[] = {
    {"Wait", [](const Arguments& a, SceneStep& s) { s.kind = Kind::Wait, s.seconds = secondsOf(a.number(0)); }},
    {"Trigger", [](const Arguments& a, SceneStep& s) { s.kind = Kind::Trigger, s.text = a.text(0); }},
    {"PlayVoiceOver", [](const Arguments& a, SceneStep& s) { s.kind = Kind::Say, s.text = a.text(0), s.flag = a.on(1); }},
    {"PlayInteractionVoiceOver", [](const Arguments& a, SceneStep& s) { s.kind = Kind::SayNear, s.text = a.text(0), s.entity = a.text(1), s.distance = a.real(2), s.flag = true; }},
    {"StopVoiceOver", [](const Arguments&, SceneStep& s) { s.kind = Kind::Quiet; }},
    // The last argument is 1 for the eyes and 7 for more than them (guess: also the body).
    {"SetFocus", [](const Arguments& a, SceneStep& s) { s.kind = Kind::Focus, s.entity = a.text(0), s.flag = a.number(4) > 1; }},
    {"ClearLookFocus", [](const Arguments&, SceneStep& s) { s.kind = Kind::Focus; }},
    {"LoopAnim", [](const Arguments& a, SceneStep& s) { s.kind = Kind::Loop, s.text = a.text(0), s.seconds = secondsOf(a.number(1)); }},
    {"LoopAnimExitAtEnd", [](const Arguments& a, SceneStep& s) { s.kind = Kind::Loop, s.text = a.text(0), s.seconds = secondsOf(a.number(1)); }},
    {"StartAnim", [](const Arguments& a, SceneStep& s) { s.kind = Kind::Play, s.text = a.text(0), s.flag = a.on(1); }},
    {"ChangeAnimState", [](const Arguments& a, SceneStep& s) { s.kind = Kind::Pose, s.text = a.text(1); }},
    {"ChangeAnimStateVia", [](const Arguments& a, SceneStep& s) { s.kind = Kind::Pose, s.text = a.text(1), s.via = a.text(2); }},
    {"WaitForAnim", [](const Arguments& a, SceneStep& s) { s.kind = Kind::Play, s.text = a.text(0), s.flag = true; }},
    {"WaitForAnimVia", [](const Arguments& a, SceneStep& s) { s.kind = Kind::Pose, s.text = a.text(0), s.via = a.text(1), s.flag = true; }},
    {"TurnToEntity", [](const Arguments& a, SceneStep& s) { s.kind = Kind::TurnTo, s.entity = a.text(0); }},
    {"MoveToEntity", [](const Arguments& a, SceneStep& s) { s.kind = Kind::MoveTo, s.entity = a.text(0), s.distance = a.real(2); }},
    {"MoveToEntityNoFail", [](const Arguments& a, SceneStep& s) { s.kind = Kind::MoveTo, s.entity = a.text(0), s.distance = a.real(2), s.number = 2; }},
    {"MoveToPathPoint", [](const Arguments& a, SceneStep& s) { s.kind = Kind::MoveTo, s.entity = a.text(0), s.number = 1; }},
    {"MoveToPathPointNoFail", [](const Arguments& a, SceneStep& s) { s.kind = Kind::MoveTo, s.entity = a.text(0), s.number = 3; }},
    {"WaitForEntity", [](const Arguments& a, SceneStep& s) { s.kind = Kind::Near, s.entity = a.text(0), s.distance = a.real(1); }},
    {"Idle", [](const Arguments&, SceneStep& s) { s.kind = Kind::Idle; }},
    {"SetStandState", [](const Arguments& a, SceneStep& s) { s.kind = Kind::Stand, s.number = int(clampf(float(a.number(0)), 0, 999)); }},
    {"SetSitState", [](const Arguments& a, SceneStep& s) { s.kind = Kind::Sit, s.number = int(clampf(float(a.number(0)), 0, 999)); }},
    {"SetActionNodeGroup", [](const Arguments& a, SceneStep& s) { s.kind = Kind::Place, s.text = a.text(0); }},
    // Their argument is mostly left out, also where only "yes" makes sense.
    {"IgnorePlayerApproach", [](const Arguments&, SceneStep& s) { s.kind = Kind::Heed; }},
    {"NoticePlayerApproach", [](const Arguments&, SceneStep& s) { s.kind = Kind::Heed, s.flag = true; }},
    {"EnableHeadTracking", [](const Arguments& a, SceneStep& s) { s.kind = Kind::Look, s.flag = a.on(0); }},
    {"MoveToPoint", [](const Arguments& a, SceneStep& s) { s.kind = Kind::GoTo, s.at = a.vector(0), s.face = a.vector(4), s.number = 1; }},
    {"MoveToPointNoFail", [](const Arguments& a, SceneStep& s) { s.kind = Kind::GoTo, s.at = a.vector(0), s.face = a.vector(4), s.number = 3; }},
    {"SetScriptAbort", [](const Arguments& a, SceneStep& s) { s.kind = Kind::Abort, s.flag = a.on(0); }},
    {"SetEnemy", [](const Arguments& a, SceneStep& s) { s.kind = Kind::Enemy, s.entity = a.text(0); }},
    {"SetPlayerEnemy", [](const Arguments&, SceneStep& s) { s.kind = Kind::Enemy, s.entity = "$player1"; }},
    {"ForcePlayerInteraction", [](const Arguments&, SceneStep& s) { s.kind = Kind::Talk; }},
};

}  // namespace

std::vector<SceneStep> readScene(const Field& fields) {
    std::vector<SceneStep> steps;
    for (const Field* f : fields.list("actionScript")) {
        if (steps.size() >= kMostSteps) break;
        SceneStep s;
        s.name = f->text("eventName");
        std::string name = lowerName(s.name);
        if (name.compare(0, 7, "action_") == 0) name.erase(0, 7);
        const Arguments a{f->list("parms")};
        for (const Known& k : kKnown)
            if (sameName(name, k.name)) k.read(a, s);
        steps.push_back(std::move(s));
    }
    return steps;
}

void SceneLogic::spawn(World& world, Entity& self) {
    steps_ = readScene(self.fields);
    world.think(self, true);
}

bool SceneLogic::busy(const std::string& actor) const {
    for (const Run& r : runs_)
        if (r.actor == actor) return r.step >= steps_.size() || steps_[r.step].kind != Kind::Wait || steps_[r.step].seconds >= 0;
    return false;
}

bool SceneLogic::has(const std::string& actor) const {
    return std::any_of(runs_.begin(), runs_.end(), [&](const Run& r) { return r.actor == actor; });
}

void SceneLogic::drop(const std::string& actor) {
    runs_.erase(std::remove_if(runs_.begin(), runs_.end(), [&](const Run& r) { return r.actor == actor; }), runs_.end());
}

void SceneLogic::activate(World& world, Entity& self, EntityId) {
    std::vector<Entity*> actors;
    for (const std::string& t : self.targets)
        if (Entity* e = world.find(t); e && e->actor && !e->actor->dead) actors.push_back(e);
    // Of several that stand for the same person, the one who is to be seen.
    if (std::any_of(actors.begin(), actors.end(), [](const Entity* e) { return e->present(); }))
        actors.erase(std::remove_if(actors.begin(), actors.end(), [](const Entity* e) { return !e->present(); }), actors.end());
    for (const Entity* e : actors) {
        const std::string who = lowerName(e->name);
        // Asked for again while he is at it.
        if (busy(who) && self.fields.boolean("flags.noFlood")) continue;
        for (const Entity& other : world.entities())
            if (SceneLogic* s = sceneOf(world.get(other.id))) s->drop(who);
        if (runs_.size() < kMostRuns) runs_.push_back({who});
    }
}

void SceneLogic::tick(World& world, Entity& self) {
    if (!staged_) perform(world, self, nullptr);
}

void SceneLogic::perform(World& world, Entity& self, SceneStage* stage) {
    (void)self;
    for (size_t i = 0; i < runs_.size();) {
        Run& r = runs_[i];
        const Entity* e = world.find(r.actor);
        bool over = !e || (e->actor && e->actor->dead);
        // One who is hidden cannot do anything, but what he sets off must not be missing.
        SceneStage* const on = !over && stage && e->present() && stage->moves(e->id) ? stage : nullptr;
        // Who is shown together with the order is not known to the stage yet.
        if (!over && stage && !on && e->actor && r.step == 0 && r.ticks < kComing) {
            ++r.ticks, ++i;
            continue;
        }
        for (size_t n = 0; !over && n < steps_.size() + 1; ++n) {
            if (r.step >= steps_.size()) {
                over = true;
                break;
            }
            const SceneStep& s = steps_[r.step];
            const float t = float(r.ticks) / kTicksPerSecond;
            bool done = true;
            switch (s.kind) {
            case Kind::Skip:
                world.emit(Event::Type::Signal, e->id, kNoEntity, "scene step left out", s.name);
                break;
            case Kind::Trigger: world.activateByName(s.text, world.player()); break;
            case Kind::Wait: done = s.seconds >= 0 && t >= s.seconds - 1e-4f; break;
            default:
                if (on) done = on->act(world, e->id, s, t);
                else if (s.kind == Kind::Say || s.kind == Kind::SayNear) done = !s.flag || t >= kLineAlone;
                else if (s.kind == Kind::Near) done = t >= kNearAlone;
            }
            if (!done) {
                ++r.ticks;
                break;
            }
            ++r.step, r.ticks = 0;
            // What he set off may be what shows him, and that takes until the next step of the level.
            if (s.kind == Kind::Trigger && stage && !on) break;
        }
        if (!over) {
            ++i;
            continue;
        }
        runs_.erase(runs_.begin() + std::ptrdiff_t(i));
    }
}

void SceneLogic::state(StateIo& io) {
    const size_t n = io.count(runs_.size(), 12);
    if (n > kMostRuns) return io.fail();
    if (io.reading()) runs_.assign(n, {});
    for (Run& r : runs_) io.io(r.actor), io.io(r.step), io.io(r.ticks);
}

void SceneLogic::resumed(World&, Entity&) {
    for (Run& r : runs_)
        // Nobody is on his way any more, and no line is being said: that step begins anew.
        if (r.step < steps_.size() && steps_[r.step].kind != Kind::Wait) r.ticks = 0;
}

SceneLogic* sceneOf(Entity* e) {
    return e && e->active && e->className == "idTarget_ActionScript" ? dynamic_cast<SceneLogic*>(e->logic.get()) : nullptr;
}

void registerSceneClasses(World& world) {
    world.registerClass("idTarget_ActionScript", [] { return std::make_unique<SceneLogic>(); });
}

}  // namespace rage::game
