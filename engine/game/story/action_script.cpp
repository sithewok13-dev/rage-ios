#include "engine/game/story/action_script.h"

#include "engine/game/world/entities_spawn.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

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
    Vec3 point(size_t i) const { return i < list.size() ? list[i]->vector("floatVal") : Vec3{}; }
    std::string text(size_t i) const {
        if (i >= list.size()) return {};
        const std::string s = list[i]->text("strVal"), decl = list[i]->text("declVal");
        return s.empty() || (!decl.empty() && s[0] == '#') ? decl : s;
    }
    // Some lines name who says them, beside the decl.
    std::string speaker(size_t i) const {
        const std::string s = i < list.size() ? list[i]->text("strVal") : std::string();
        return !s.empty() && s[0] == '#' ? s : std::string();
    }
    bool on(size_t i) const { return number(i) != 0; }
};

float secondsOf(double ms) { return ms < 0 ? -1.0f : float(std::min(ms, 3.6e6) / 1000); }

void toPoint(const Arguments& a, SceneStep& s) {
    s.kind = Kind::MoveTo, s.spot = true, s.at = a.point(0), s.distance = a.real(2);
    // The last one of "NoFail" is a line, not used: it seems to be for when somebody is in the way ("heads up", and the same
    // one for every stretch), but nothing shows that.
    // A direction, or angles.
    const Vec3 v = a.point(4);
    const float n = lengthSq(v);
    s.face = std::fabs(n - 1) < 0.05f ? v : n > 1 ? Vec3{std::cos(v.y * kPi / 180), std::sin(v.y * kPi / 180), 0} : Vec3{};
}

struct Known {
    const char* name;
    void (*read)(const Arguments&, SceneStep&);
};
const Known kKnown[] = {
    {"Wait", [](const Arguments& a, SceneStep& s) { s.kind = Kind::Wait, s.seconds = secondsOf(a.number(0)); }},
    {"Trigger", [](const Arguments& a, SceneStep& s) { s.kind = Kind::Trigger, s.text = a.text(0); }},
    {"PlayVoiceOver", [](const Arguments& a, SceneStep& s) { s.kind = Kind::Say, s.text = a.text(0), s.speaker = a.speaker(0), s.flag = a.on(1); }},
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
    {"TurnToEntityWithOffset", [](const Arguments& a, SceneStep& s) { s.kind = Kind::TurnTo, s.entity = a.text(0), s.number = int(clampf(a.real(1), -360, 360)); }},
    {"TurnToPoint", [](const Arguments& a, SceneStep& s) { s.kind = Kind::TurnTo, s.spot = true, s.at = a.point(0); }},
    {"MoveToEntity", [](const Arguments& a, SceneStep& s) { s.kind = Kind::MoveTo, s.entity = a.text(0), s.distance = a.real(2); }},
    {"MoveToEntityNoFail", [](const Arguments& a, SceneStep& s) { s.kind = Kind::MoveTo, s.entity = a.text(0), s.distance = a.real(2), s.number = 2; }},
    {"MoveToPathPoint", [](const Arguments& a, SceneStep& s) { s.kind = Kind::MoveTo, s.entity = a.text(0), s.number = 1; }},
    {"MoveToPathPointNoFail", [](const Arguments& a, SceneStep& s) { s.kind = Kind::MoveTo, s.entity = a.text(0), s.number = 3; }},
    {"WaitForEntity", [](const Arguments& a, SceneStep& s) { s.kind = Kind::Near, s.entity = a.text(0), s.distance = a.real(1); }},
    // Milliseconds, as for "Wait": it comes after a line that is not waited for, and is as long as that. Below 0 it always is
    // the last step.
    {"Idle", [](const Arguments& a, SceneStep& s) { s.kind = Kind::Idle, s.seconds = std::max(0.0f, secondsOf(a.number(0))); }},
    {"SetStandState", [](const Arguments& a, SceneStep& s) { s.kind = Kind::Stand, s.number = int(clampf(float(a.number(0)), 0, 999)); }},
    {"SetSitState", [](const Arguments& a, SceneStep& s) { s.kind = Kind::Sit, s.number = int(clampf(float(a.number(0)), 0, 999)); }},
    {"SetActionNodeGroup", [](const Arguments& a, SceneStep& s) { s.kind = Kind::Place, s.text = a.text(0); }},
    // Their argument is mostly left out, also where only "yes" makes sense.
    {"IgnorePlayerApproach", [](const Arguments&, SceneStep& s) { s.kind = Kind::Heed; }},
    {"NoticePlayerApproach", [](const Arguments&, SceneStep& s) { s.kind = Kind::Heed, s.flag = true; }},
    {"EnableHeadTracking", [](const Arguments& a, SceneStep& s) { s.kind = Kind::Look, s.flag = a.on(0); }},
    {"ForcePlayerInteraction", [](const Arguments&, SceneStep& s) { s.kind = Kind::Talk; }},
    // What a fight and a search may do to the scene; the two are always the same.
    {"SetScriptAbort", [](const Arguments& a, SceneStep& s) { s.kind = Kind::Abort, s.flag = a.on(0); }},
    {"SetWalkState", [](const Arguments& a, SceneStep& s) { s.kind = Kind::Gait, s.number = int(clampf(float(a.number(0)), 0, 3)); }},
    {"SetSubWeb", [](const Arguments& a, SceneStep& s) { s.kind = Kind::Ready, s.number = int(clampf(float(a.number(0)), 0, 9)); }},
    {"SetEnemy", [](const Arguments& a, SceneStep& s) { s.kind = Kind::Know, s.entity = a.text(0); }},
    // Goes to look for him, and that is the end of the scene.
    {"SearchToTarget", [](const Arguments& a, SceneStep& s) { s.kind = Kind::Know, s.entity = a.text(0), s.flag = true; }},
    {"WaitForTraversalAnim", [](const Arguments& a, SceneStep& s) { s.kind = Kind::Play, s.text = a.text(0), s.flag = true; }},
    {"SetPlayerEnemy", [](const Arguments&, SceneStep& s) { s.kind = Kind::Know; }},
    {"ForceAwarenessByDistance", [](const Arguments&, SceneStep& s) { s.kind = Kind::Know; }},
    {"ForceOpenCombat", [](const Arguments&, SceneStep& s) { s.kind = Kind::Know; }},
    {"SetPlayerFocus", [](const Arguments&, SceneStep& s) { s.kind = Kind::Focus, s.entity = "$player1", s.flag = true; }},
    {"ClearAimFocus", [](const Arguments&, SceneStep& s) { s.kind = Kind::Focus; }},
    {"EnableDamage", [](const Arguments& a, SceneStep& s) { s.kind = Kind::Harm, s.flag = a.on(0); }},
    {"PullTriggerRight", [](const Arguments&, SceneStep& s) { s.kind = Kind::Fire, s.flag = true; }},
    {"ReleaseTriggerRight", [](const Arguments&, SceneStep& s) { s.kind = Kind::Fire; }},
    // The fourth argument says what to wait for; 2 is the end of it (its name in the scripts), 0 nothing.
    {"ForceAnimState", [](const Arguments& a, SceneStep& s) { s.kind = Kind::Play, s.text = a.text(1), s.flag = a.number(3) == 2; }},
    {"MoveToPoint", [](const Arguments& a, SceneStep& s) { toPoint(a, s); }},
    {"MoveToPointNoFail", [](const Arguments& a, SceneStep& s) { toPoint(a, s), s.number = 2; }},
    {"HideAttachment", [](const Arguments&, SceneStep& s) { s.kind = Kind::Arms; }},
    {"ShowAttachment", [](const Arguments&, SceneStep& s) { s.kind = Kind::Arms, s.flag = true; }},
    {"SetScriptFlag", [](const Arguments&, SceneStep& s) { s.kind = Kind::Ignore; }},
    {"ClearScriptFlag", [](const Arguments&, SceneStep& s) { s.kind = Kind::Ignore; }},
    {"SetAccuracy", [](const Arguments&, SceneStep& s) { s.kind = Kind::Ignore; }},
    {"SetPosture", [](const Arguments&, SceneStep& s) { s.kind = Kind::Ignore; }},
    {"SetFireMode", [](const Arguments&, SceneStep& s) { s.kind = Kind::Ignore; }},
    {"StandToCrouch", [](const Arguments&, SceneStep& s) { s.kind = Kind::Ignore; }},
    {"CrouchToStand", [](const Arguments&, SceneStep& s) { s.kind = Kind::Ignore; }},
    {"DrawWeapon", [](const Arguments&, SceneStep& s) { s.kind = Kind::Ignore; }},
    {"PlayOverrideAnim", [](const Arguments&, SceneStep& s) { s.kind = Kind::Ignore; }},  // only one map has it, where nothing sets it off
    {"EnablePain", [](const Arguments&, SceneStep& s) { s.kind = Kind::Ignore; }},
    {"EnableAutoFocus", [](const Arguments&, SceneStep& s) { s.kind = Kind::Ignore; }},
    {"EnableBodyRotation", [](const Arguments&, SceneStep& s) { s.kind = Kind::Ignore; }},
    {"EnableWalkIK", [](const Arguments&, SceneStep& s) { s.kind = Kind::Ignore; }},
    {"SetAlertCycle", [](const Arguments&, SceneStep& s) { s.kind = Kind::Ignore; }},
    {"SetMoveMode", [](const Arguments&, SceneStep& s) { s.kind = Kind::Ignore; }},
    {"SetMovePushStatus", [](const Arguments&, SceneStep& s) { s.kind = Kind::Ignore; }},
};

}  // namespace

std::vector<SceneStep> readScene(const Field& fields) { return readScene(fields.list("actionScript")); }

std::vector<SceneStep> readScene(const std::vector<const Field*>& events) {
    std::vector<SceneStep> steps;
    for (const Field* f : events) {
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

std::vector<TalkPart> readTalk(const Field& decl) {
    std::vector<TalkPart> parts;
    for (const Field* f : decl.list("edit.events")) {
        if (parts.size() >= kMostRuns) break;
        if (f->text("type") != "IEV_ACTIONSCRIPT") continue;
        TalkPart p;
        p.actor = int(clampf(float(f->number("actorIndex")), 0, float(kMostRuns)));
        p.steps = readScene(f->list("actionScript"));
        if (const double ms = f->number("timeMS"); ms > 0) {
            SceneStep first;
            first.kind = Kind::Wait, first.name = "Wait", first.seconds = secondsOf(ms);
            p.steps.insert(p.steps.begin(), first);
        }
        parts.push_back(std::move(p));
    }
    return parts;
}

SceneStep readOrder(const std::string& name, const std::string& arguments) {
    // Written as in a map. What kind each argument is does not show, so it is there as every one.
    std::vector<Field> written;
    for (size_t at = 0; !arguments.empty() && at <= arguments.size() && written.size() < 32;) {
        const size_t end = std::min(arguments.find('|', at), arguments.size());
        const std::string s = arguments.substr(at, end - at);
        at = end + 1;
        Field f, point;
        const auto put = [](Field& to, const char* key, const std::string& value) {
            Field c;
            c.key = key, c.value = value;
            to.children.push_back(std::move(c));
        };
        double x[3] = {};
        const int n = std::sscanf(s.c_str(), "%lf %lf %lf", &x[0], &x[1], &x[2]);
        f.block = point.block = true, point.key = "floatVal";
        for (int i = 0; i < n; ++i) put(point, i == 0 ? "x" : i == 1 ? "y" : "z", std::to_string(std::isfinite(x[i]) ? x[i] : 0));
        put(f, "intVal", n > 0 ? std::to_string((long long)(clampf(float(x[0]), -1e9f, 1e9f))) : "0");
        put(f, "strVal", s);
        f.children.push_back(std::move(point));
        written.push_back(std::move(f));
    }
    Arguments a;
    for (const Field& f : written) a.list.push_back(&f);
    SceneStep s;
    s.name = name;
    const std::string low = lowerName(name), known = low.compare(0, 7, "action_") == 0 ? low.substr(7) : low;
    for (const Known& k : kKnown)
        if (sameName(known, k.name)) k.read(a, s);
    return s;
}

void SceneLogic::spawn(World& world, Entity& self) {
    parts_.clear();
    if (!together_) parts_.push_back({0, readScene(self.fields)});
    else if (const Field* d = world.decls().find("aiinteraction", self.fields.text("interactionDecl"))) parts_ = readTalk(*d);
    else world.emit(Event::Type::Signal, self.id, kNoEntity, "scene step left out", "no conversation " + self.fields.text("interactionDecl"));
    world.think(self, true);
}

const std::vector<SceneStep>& SceneLogic::stepsOf(const Run& r) const {
    static const std::vector<SceneStep> kNone;
    return r.part < parts_.size() ? parts_[r.part].steps : kNone;
}

bool SceneLogic::busy(const std::string& actor) const {
    for (const Run& r : runs_)
        if (r.actor == actor) {
            const std::vector<SceneStep>& steps = stepsOf(r);
            return r.step >= steps.size() || steps[r.step].kind != Kind::Wait || steps[r.step].seconds >= 0;
        }
    return false;
}

bool SceneLogic::has(const std::string& actor) const {
    return std::any_of(runs_.begin(), runs_.end(), [&](const Run& r) { return r.actor == actor; });
}

std::vector<std::string> SceneLogic::actors() const {
    std::vector<std::string> names;
    for (const Run& r : runs_) names.push_back(r.actor);
    return names;
}

std::vector<std::string> SceneLogic::waiting() const {
    std::vector<std::string> names;
    for (const Run& r : runs_)
        if (const std::vector<SceneStep>& steps = stepsOf(r); r.step < steps.size() && steps[r.step].kind == Kind::Near && sameName(steps[r.step].entity, "$player1")) names.push_back(r.actor);
    return names;
}

void SceneLogic::drop(const std::string& actor) {
    runs_.erase(std::remove_if(runs_.begin(), runs_.end(), [&](const Run& r) { return r.actor == actor; }), runs_.end());
}

void SceneLogic::activate(World& world, Entity& self, EntityId) {
    struct Who {
        const Entity* e;
        uint32_t part;
    };
    std::vector<Who> actors;
    for (size_t i = 0; i < self.targets.size(); ++i) {
        const Entity* e = world.find(self.targets[i]);
        if (e && !e->actor) e = world.get(lastSpawned(world, e->id));  // meant is who came from there
        if (!e || !e->actor || e->actor->dead) continue;
        uint32_t part = 0;
        if (together_) {
            while (part < parts_.size() && parts_[part].actor != int(i)) ++part;
            if (part >= parts_.size()) continue;  // he only listens
        }
        actors.push_back({e, part});
    }
    // Of several that stand for the same person, the one who is to be seen.
    if (std::any_of(actors.begin(), actors.end(), [](const Who& w) { return w.e->present(); }))
        actors.erase(std::remove_if(actors.begin(), actors.end(), [](const Who& w) { return !w.e->present(); }), actors.end());
    for (const Who& w : actors) {
        const std::string who = lowerName(w.e->name);
        // Asked for again while he is at it.
        if (busy(who) && self.fields.boolean("flags.noFlood")) continue;
        for (const Entity& other : world.entities())
            if (SceneLogic* s = sceneOf(world.get(other.id))) s->drop(who);
        if (runs_.size() < kMostRuns) runs_.push_back({who, 0, 0, w.part});
    }
}

void SceneLogic::tick(World& world, Entity& self) {
    if (!staged_) perform(world, self, nullptr);
}

bool playScene(World& world, const std::vector<SceneStep>& steps, uint32_t& step, uint32_t& ticks, const Entity& actor, SceneStage* stage) {
    // One who is hidden cannot do anything, but what he sets off must not be missing.
    SceneStage* const on = stage && actor.present() && stage->moves(actor.id) ? stage : nullptr;
    for (size_t n = 0; n < steps.size() + 1; ++n) {
        if (step >= steps.size()) return true;
        const SceneStep& s = steps[step];
        const float t = float(ticks) / kTicksPerSecond;
        bool done = true;
        switch (s.kind) {
        case Kind::Skip:
            world.emit(Event::Type::Signal, actor.id, kNoEntity, "scene step left out", s.name);
            break;
        case Kind::Trigger: {
            // What only calls a function gets told who did it: some of those are about him.
            const Entity* to = world.find(s.text);
            world.activateByName(s.text, to && to->targets.empty() && !to->fields.text("call").empty() ? actor.id : world.player());
            break;
        }
        case Kind::Wait:
            done = s.seconds >= 0 && t >= s.seconds - 1e-4f;
            if (on && !done) on->waits(world, actor.id, s);
            break;
        default:
            if (on) done = on->act(world, actor.id, s, t);
            else if (s.kind == Kind::Say || s.kind == Kind::SayNear) done = !s.flag || t >= kLineAlone;
            else if (s.kind == Kind::Near) done = t >= kNearAlone;
            if (s.kind == Kind::Idle) done = t >= s.seconds - 1e-4f;
        }
        if (!done) return ++ticks, false;
        ++step, ticks = 0;
        // What he set off may be what shows him, and that takes until the next step of the level.
        if (s.kind == Kind::Trigger && stage && !on) return false;
    }
    return false;
}

void SceneLogic::perform(World& world, Entity& self, SceneStage* stage) {
    (void)self;
    for (size_t i = 0; i < runs_.size();) {
        Run& r = runs_[i];
        const Entity* e = world.find(r.actor);
        // Who is shown together with the order is not known to the stage yet.
        if (e && stage && e->actor && !e->actor->dead && r.step == 0 && r.ticks < kComing && !(e->present() && stage->moves(e->id))) {
            ++r.ticks, ++i;
            continue;
        }
        if (!e || (e->actor && e->actor->dead) || playScene(world, stepsOf(r), r.step, r.ticks, *e, stage)) runs_.erase(runs_.begin() + std::ptrdiff_t(i));
        else ++i;
    }
}

void SceneLogic::state(StateIo& io) {
    const size_t n = io.count(runs_.size(), 12);
    if (n > kMostRuns) return io.fail();
    if (io.reading()) runs_.assign(n, {});
    for (Run& r : runs_) {
        io.io(r.actor), io.io(r.step), io.io(r.ticks);
        if (together_) io.io(r.part);
    }
}

void SceneLogic::resumed(World&, Entity&) {
    for (Run& r : runs_)
        // Nobody is on his way any more, and no line is being said: that step begins anew.
        if (const std::vector<SceneStep>& steps = stepsOf(r); r.step < steps.size() && steps[r.step].kind != Kind::Wait && steps[r.step].kind != Kind::Idle) r.ticks = 0;
}

bool isManner(const SceneStep& step) {
    switch (step.kind) {
    case Kind::Abort:
    case Kind::Gait:
    case Kind::Ready:
    case Kind::Know:
    case Kind::Harm:
    case Kind::Focus: return true;
    default: return false;
    }
}

void SceneLogic::remind(World& world, SceneStage& stage) const {
    for (const Run& r : runs_) {
        const Entity* const e = world.find(r.actor);
        if (!e || !e->actor || e->actor->dead || !stage.moves(e->id)) continue;
        const std::vector<SceneStep>& steps = stepsOf(r);
        for (size_t i = 0; i < std::min<size_t>(r.step, steps.size()); ++i)
            if (isManner(steps[i])) stage.act(world, e->id, steps[i], 0);
    }
}

bool isScene(const Entity& e) { return e.className == "idTarget_ActionScript" || e.className == "idAIInteraction"; }

SceneLogic* sceneOf(Entity* e) {
    return e && e->active && isScene(*e) ? dynamic_cast<SceneLogic*>(e->logic.get()) : nullptr;
}

void registerSceneClasses(World& world) {
    world.registerClass("idTarget_ActionScript", [] { return std::make_unique<SceneLogic>(); });
    world.registerClass("idAIInteraction", [] { return std::make_unique<SceneLogic>(true); });
}

}  // namespace rage::game
