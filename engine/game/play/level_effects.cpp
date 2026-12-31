#include "engine/game/play/level_effects.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <set>

#include "engine/formats/environment.h"
#include "engine/game/play/part.h"

namespace rage::game {
namespace {

// Guesses, for a phone.
constexpr size_t kMostParticles = 420;     // made in one picture for what the level has
constexpr float kMostCovered = 1.6f;       // of the picture by them, each pixel counted as often as it is drawn
constexpr float kStays = 1.2f, kJoins = 0.8f;  // of these two: what is shown stays up to here, others come only below that
constexpr float kFades = 2;                // a second, when one comes or goes because of them
// A wall of flame right before the eye flickers seven times a second between bright and dark, more than people with
// photosensitive epilepsy can stand. Near by it burns more slowly, and closer still one sees through its tongues.
// Measured with rage_play --flashes. Smaller ones would make it worse: there are gaps between them then.
constexpr float kTongue = 25;              // such a size a particle of fire has at least to be one
constexpr float kSlow = 0.5f, kSlowCalm = 0.35f, kSlowFrom = 250, kSlowTo = 450;  // of the speed, and where that begins and ends
constexpr float kThin = 0.3f, kThinCalm = 0.2f, kThinFrom = 0.012f, kThinTo = 0.06f;  // of the strength, and what one covers of the picture
constexpr float kFills = 0.45f;            // of the picture by one of them: from half of this on it is thinner
constexpr size_t kMostKinds = 160;         // of particle effects in a level
constexpr float kNearest = 900, kFarthest = 7000;  // how far they are seen, by how large they are
constexpr float kFarPerReach = 22;
constexpr float kLarge = 250;              // seen from behind a corner
constexpr float kLargest = 420;            // a picture of this size hides the edges of nothing, and costs a lot
constexpr int kSightsPerStep = 3;
constexpr float kLongAgo = 40;             // what burns from the start has done so for a while
constexpr size_t kMostRunning = 48;
constexpr float kOneBlast = 0.4f, kBeside = 130;  // seconds and units
constexpr const char* const kThingEvents[] = {"FX_PROP_SPAWN", "FX_PROP_USE", "FX_PROP_BREAK"};

// The values of `key = "..."` in a text.
void valuesOf(const std::string& text, const std::string& key, std::set<std::string>& out) {
    const std::string start = key + " = \"";
    for (size_t at = text.find(start); at != std::string::npos; at = text.find(start, at + 1)) {
        const size_t from = at + start.size(), to = text.find('"', from);
        if (to == std::string::npos) break;
        if (to > from && to - from < 200) out.insert(lowerName(text.substr(from, to - from)));
    }
}

// The one at a joint belongs to somebody, see drone.cpp.
bool showsModel(const FxPart& p) { return p.model.size() > 4 && p.model.compare(p.model.size() - 4, 4, ".lwo") == 0 && p.tags.empty(); }

// Only what stays. The flash of an explosion is made elsewhere.
bool showsFlare(const FxPart& p) { return !p.flare.empty() && p.looping && p.tags.empty(); }

void axesOf(const Axis& a, Vec3 (&out)[3]) { out[0] = a.x, out[1] = a.y, out[2] = a.z; }

struct Emitter {
    EntityId id = kNoEntity;
    std::shared_ptr<const ParticleDef> def;
    bool on = false, seen = true, flames = false;
    double age = 0, ended = 1e9;
    float reach = 0;
    Vec3 spread{1, 1, 1};
    Vec4 color{1, 1, 1, 1};
    // Whether there was room for it in the last picture, how much of it is there, and when that was.
    bool room = true;
    float shown = 1;
    double looked = -1;
};

// One part of an fx that is going on.
struct Running {
    EntityId id = kNoEntity;
    std::string name;
    std::shared_ptr<const FxDef> fx;
    size_t part = 0;
    float wait = 0, age = 0, until = 0, gone = 0;  // it makes nothing new after `until`, and is over at `gone`
    bool begun = false;
    std::vector<std::string> tags;
    std::shared_ptr<const ParticleDef> particle;
    uint32_t seed = 0;
    float large = 1;
    Vec3 at;
    Axis axis;
    const FxPart& what() const { return fx->parts[part]; }
};

class EffectsPart : public GamePart {
    const char* name() const override { return "effects"; }

    void begin(Game& g) override {
        World& w = g.world();
        for (const Entity& e : w.entities()) {
            if (e.className == "idParticleEmitter") {
                Emitter m;
                m.id = e.id, m.def = g.assets().particles.find(lowerName(e.fields.text("particleSystem")));
                if (!m.def) continue;
                const auto kept = switched_.find(e.id);
                m.on = kept != switched_.end() ? kept->second : !e.fields.boolean("cycleTrigger") && !e.fields.boolean("startOff");
                m.age = m.on ? double(kLongAgo + float(e.id % 97) * 0.13f) : 0, m.ended = m.on ? 1e9 : -1;
                m.spread = e.fields.vector("distributionScale", {1, 1, 1});
                const Field* c = e.fields.find("renderModelInfo.color");
                if (c) m.color = {clampf(float(c->number("r", 1)), 0, 8), clampf(float(c->number("g", 1)), 0, 8), clampf(float(c->number("b", 1)), 0, 8), clampf(float(c->number("a", 1)), 0, 1)};
                m.flames = std::any_of(m.def->stages.begin(), m.def->stages.end(), [](const ParticleStage& s) { return s.material.find("/fire/") != std::string::npos && 2 * std::max(s.size.at(0, 0.5f), s.size.at(1, 0.5f)) >= kTongue; });
                m.reach = m.def->reach() + length(m.spread - Vec3{1, 1, 1});
                emitters_.push_back(std::move(m));
            } else if (e.className == "idVolume_PlayerViewEffect") {
                volumes_.push_back(e.id);
            } else if (e.className == "idEntityFx") {
                const auto kept = switched_.find(e.id);
                if (kept != switched_.end() ? kept->second : !e.fields.boolean("cycleTrigger") && !e.fields.boolean("startOff")) start(g, e, lowerName(e.fields.text("fxEffect")), "", true);
            } else if (!e.actor) {
                spawned(g, e);
            }
        }
        for (const auto& [key, on] : asked_)
            if (const Entity* e = on ? w.get(key.first) : nullptr) start(g, *e, fxOf(*e), key.second, true);
    }

    static std::string fxOf(const Entity& e) { return lowerName(e.fields.text("fxDecl")); }
    void spawned(Game& g, const Entity& e) {
        const std::string fx = fxOf(e);
        if (fx.empty()) return;
        start(g, e, fx, "", true), start(g, e, fx, "FX_PROP_SPAWN", true);
    }

    void event(Game& g, const Event& e) override {
        const Entity* self = g.world().get(e.entity);
        if (!self) return;
        if (e.type == Event::Type::Spawned && !self->actor && self->className != "idEntityFx" && self->className != "idParticleEmitter") return spawned(g, *self);
        if (e.type == Event::Type::Removed) {
            for (Running& r : running_)
                if (r.id == self->id) r.until = std::min(r.until, r.age);
            return;
        }
        if (e.type != Event::Type::Signal) return;
        if (e.text == "effect" || e.text == "effect on" || e.text == "effect off") {
            const bool on = e.text != "effect off", once = e.text == "effect";
            if (!once) switched_[self->id] = on;
            if (self->className == "idEntityFx") return on ? start(g, *self, lowerName(e.text2), "", false) : stop(g, *self, "");
            for (Emitter& m : emitters_) {
                if (m.id != self->id) continue;
                if (on) m.age = 0, m.on = true, m.seen = true, m.ended = once ? onceOver(*m.def) : 1e9;
                else m.on = false, m.ended = std::min(m.ended, m.age);
            }
        } else if (e.text == "script fx") {
            std::string condition = e.text2;
            for (char& c : condition) c = char(std::toupper(static_cast<unsigned char>(c)));
            if (asked_.size() < 512) asked_[{self->id, condition}] = e.value != 0;
            if (e.value != 0) {
                start(g, *self, fxOf(*self), condition, false);
            } else {
                stop(g, *self, condition);
                for (auto& [key, on] : asked_)
                    if (key.first == self->id && ends(g, *self, key.second, condition)) on = false;
            }
        } else if (e.text == "break") {
            start(g, *self, fxOf(*self), "FX_PROP_BREAK", false);
            if (const auto into = g.assets().breakables.find(breaksInto(self->fields)); into != g.assets().breakables.end()) {
                // Those that stand together go off as one: the smoke of each would cover the picture again and again, and soot on soot is black.
                const std::string& blast = into->second.blast;
                const bool joins = std::any_of(running_.begin(), running_.end(), [&](const Running& r) { return r.name == blast && r.age < kOneBlast && r.particle && lengthSq(r.at - self->origin) < kBeside * kBeside; });
                start(g, *self, blast, "", false, joins, blast.empty() ? 1.0f : g.goesOff());
            }
        } else if (e.text == "whiplash") {
            const float radius = std::max(1.0f, float(self->fields.number("radius", 128))), away = length(g.playerEye() - self->origin);
            if (away < radius) g.senses().jolt(clampf(float(self->fields.number("magnitude", 1)), 0, 4) * (1 - 0.5f * away / radius));
        }
    }

    // Whether what began with one event is over with another.
    static bool ends(Game& g, const Entity& e, const std::string& begun, const std::string& stopped) {
        const auto fx = g.assets().effectDecls.fx(fxOf(e));
        return fx && std::any_of(fx->parts.begin(), fx->parts.end(), [&](const FxPart& p) { return p.startsWith(begun) && p.stopsWith(stopped); });
    }

    void start(Game& g, const Entity& e, const std::string& name, const std::string& condition, bool onlyLasting, bool onlyFelt = false, float large = 1) {
        const auto fx = name.empty() ? nullptr : g.assets().effectDecls.fx(name);
        if (!fx) return;
        for (size_t i = 0; i < fx->parts.size(); ++i) {
            const FxPart& p = fx->parts[i];
            if (p.stopsWith(condition)) finish(g, e.id, name, i);
            if (p.extra || !p.startsWith(condition) || (onlyLasting && !p.looping) || (onlyFelt && !(p.particle.empty() && p.mark.empty()))) continue;
            Running r;
            r.id = e.id, r.name = name, r.fx = fx, r.part = i, r.seed = ++seed_ * 7919;
            r.wait = g.looks(p.delay[0], std::max(p.delay[0], p.delay[1]));
            r.at = e.origin, r.axis = e.axis, r.large = large;
            if (!p.particle.empty()) r.particle = g.assets().particles.find(p.particle);
            r.until = p.looping ? 1e9f : p.duration;
            r.gone = r.until + lingers(r);
            if (p.allTags || p.tags.size() < 2) r.tags = p.tags;
            else r.tags = {p.tags[std::min(p.tags.size() - 1, size_t(g.looks(0, float(p.tags.size()))))]};
            finish(g, e.id, name, i);  // the same again
            if (running_.size() >= kMostRunning) running_.erase(running_.begin());
            running_.push_back(std::move(r));
        }
    }
    void finish(Game& g, EntityId id, const std::string& name, size_t part) {
        for (Running& r : running_)
            if (r.id == id && r.part == part && r.name == name) end(g, r);
    }
    void stop(Game& g, const Entity& e, const std::string& condition) {
        for (Running& r : running_)
            if (r.id == e.id && (condition.empty() || r.what().stopsWith(condition))) end(g, r);
    }
    static void end(Game& g, Running& r) {
        if (r.until <= r.age) return;
        r.until = r.age, r.gone = r.age + lingers(r);
        if (!r.what().sound.empty() && r.what().looping) g.silence(uint64_t(r.id));
        if (!r.begun) r.gone = -1;
    }
    // When what was let go once makes nothing new any more: each part of it is played as often as it says, or, where that is for ever, one time.
    static double onceOver(const ParticleDef& d) {
        double over = std::max(0.05, double(d.seconds() - longest(d)));
        for (const ParticleStage& s : d.stages)
            if (s.sceneMaterial != kNone && s.cycles > 1) over = std::max(over, std::max(0.0, double(s.delay)) + double(s.cycles) * double(std::max({0.02f, s.life.at(0, 0), s.life.at(0, 1)}) + std::max(0.0f, s.dead)));
        return std::min(over, 600.0);
    }
    // How long what was made is still seen once nothing new is.
    static float lingers(const Running& r) { return r.particle ? longest(*r.particle) : showsModel(r.what()) || showsFlare(r.what()) ? r.what().fadeOut : 0; }
    static float longest(const ParticleDef& d) {
        float most = 0;
        for (const ParticleStage& s : d.stages) most = std::max({most, s.life.at(0, 0), s.life.at(0, 1)});
        return most;
    }

    void step(Game& g, const GameInput&) override {
        constexpr float dt = 1.0f / kTicksPerSecond;
        const Vec3 eye = g.playerEye();
        // Saved by an earlier version while it burnt unseen: see EffectLogic::go.
        if (!std::exchange(looked_, true))
            for (const Emitter& m : emitters_)
                if (const Entity* e = m.on ? g.world().get(m.id) : nullptr; e && e->hidden && e->fields.boolean("flags.hide") && switched_.count(m.id)) g.world().setHidden(m.id, false);
        const float slow = g.lessFlashing() ? kSlowCalm : kSlow;
        for (Emitter& m : emitters_) {
            const Entity* e = m.flames && m.on ? g.world().get(m.id) : nullptr;
            const float share = e ? clampf((length(e->origin - eye) - kSlowFrom) / (kSlowTo - kSlowFrom), 0, 1) : 1;
            m.age += double(dt * (slow + (1 - slow) * share));
        }
        // Behind walls there is nothing to be drawn. A few are looked at in every step.
        for (int i = 0, tried = 0; tried < kSightsPerStep && i < 64 && !emitters_.empty(); ++i) {
            Emitter& m = emitters_[look_ = (look_ + 1) % emitters_.size()];
            const Entity* e = g.world().get(m.id);
            if (m.reach > kLarge || !e || lengthSq(e->origin - eye) > farOf(m) * farOf(m)) continue;
            m.seen = lengthSq(e->origin - eye) < 200 * 200 || g.solids().sees(eye, e->origin + normalize(eye - e->origin) * 12) || g.solids().sees(eye, e->origin + Vec3{0, 0, 0.6f * m.reach});
            ++tried;
        }
        for (Running& r : running_) {
            if (r.wait > 0) {
                r.wait -= dt;
                continue;
            }
            if (!r.begun) r.begun = true, begins(g, r);
            r.age += dt;
            if (r.what().onScreen && r.age < r.until && (r.what().distance < 0 || lengthSq(r.at - eye) < r.what().distance * r.what().distance)) g.senses().wet(r.what().particle);
        }
        running_.erase(std::remove_if(running_.begin(), running_.end(), [](const Running& r) { return r.age > r.gone; }), running_.end());
        g.effectFlares.clear();
        for (const Running& r : running_) {
            if (!r.begun || !showsFlare(r.what())) continue;
            const Entity* e = g.world().get(r.id);
            const bool follows = e && r.what().follows;
            if (const float there = share(r, 0); there > 0 && (!e || e->present())) g.effectFlares.push_back({r.id, &r.what(), (follows ? e->origin : r.at) + (follows ? e->axis : r.axis).toWorld(r.what().offset), there});
        }
        if (g.ticks() % 6 == 0) {
            inside_ = kNoEntity;
            const Vec3 feet = g.playerFeet();
            for (EntityId id : volumes_)
                if (const Entity* e = g.world().get(id); e && e->present() && e->clip && e->clip->touches(e->origin, e->axis, {feet + Vec3{-12, -12, 0}, eye + Vec3{12, 12, 4}})) inside_ = id;
        }
        if (const Entity* e = g.world().get(inside_)) {
            const std::string kind = e->fields.text("screenPrtType"), fx = fxOf(*e);
            const char* key = kind == "SCREEN_PRT_WATER_DROPLETS" ? "waterDroplets" : kind == "SCREEN_PRT_WATER_DRIPS_SMALL" ? "waterDripsSmall" : kind == "SCREEN_PRT_WATER_DRIPS_LARGE" ? "waterDripsLarge" : kind.empty() ? "" : "waterDripsMedium";
            if (*key) g.senses().wet(g.senses().lensEffect(key));
            if (const auto def = fx.empty() ? nullptr : g.assets().effectDecls.fx(fx))
                for (const FxPart& p : def->parts)
                    if (p.onScreen) g.senses().wet(p.particle);
        }
    }

    void begins(Game& g, Running& r) {
        const FxPart& p = r.what();
        if (const Entity* e = g.world().get(r.id)) r.at = e->origin, r.axis = e->axis;
        if (!p.sound.empty()) g.sound(p.sound, r.at, uint64_t(r.id));
        if (!p.mark.empty()) g.leaveMark(p.mark, r.at, p.size > 0 ? p.size : p.markSize * 2);
        if (p.light.radius > 0 && !p.looping) g.glow(r.at, p.light.radius * 0.7f, {clampf(p.light.color.x, 0, 1), clampf(p.light.color.y, 0, 1), clampf(p.light.color.z, 0, 1), 0.6f}, std::max(0.05f, p.duration + p.fadeOut));
        feelEffect(g, p, r.at);
    }

    void blast(Game& g, const ProjectileDef& def, Vec3 at, EntityId) override {
        if (const auto fx = def.fxDecl.empty() ? nullptr : g.assets().effectDecls.fx(def.fxDecl))
            for (const FxPart& p : fx->parts)
                if (!p.extra && p.startsWith("FX_PROJECTILE_EXPLODE")) feelEffect(g, p, at);
    }

    static float farOf(const Emitter& m) { return clampf(m.reach * kFarPerReach, kNearest, kFarthest); }

    // Smoke right before the eyes covers everything, costs the most, and is hardly seen. Returns how much is covered.
    static float thin(DynamicFrame& frame, size_t from, float strength, Vec3 eye, Vec3 forward, float fovY) {
        const float high = 2 * std::tan(fovY * 0.5f);
        const Vec3 right = normalize(cross(forward, {0, 0, 1}), {0, 1, 0});
        float all = 0;
        size_t kept = from;
        for (size_t i = from; i < frame.sprites.size(); ++i) {
            Sprite o = frame.sprites[i];
            const float away = dot(o.position - eye, forward);
            if (away < 1) continue;
            const float part = o.size / (away * high), covers = part * part * o.aspect / 1.8f;
            o.color.w *= clampf(2 - 2 * covers / kFills, 0, 1);
            o.color.w *= 1 - (1 - strength) * clampf((covers - kThinFrom) / (kThinTo - kThinFrom), 0, 1);
            if (!(o.color.w > 0.004f)) continue;
            // Of it, what is in the picture.
            const Vec3 d = o.position - eye;
            const auto inside = [](float at, float half, float edge) { return std::max(0.0f, std::min(at + half, edge) - std::max(at - half, -edge)); };
            all += inside(dot(d, right) / (away * high), part * 0.5f, 0.9f) * inside(dot(d, cross(right, forward)) / (away * high), part * 0.5f * o.aspect, 0.5f) / 1.8f;
            frame.sprites[kept++] = o;
        }
        frame.sprites.resize(kept);
        return all;
    }

    void draw(Game& g, DynamicFrame& frame, float ahead) override {
        const GameView v = g.view();
        const Vec3 forward = forwardFromAngles(v.yaw, v.pitch);
        const float late = ahead / kTicksPerSecond;
        std::vector<std::pair<float, size_t>>& near = near_;
        near.clear();
        const auto ahead_of = [&](Vec3 at, float reach) { return dot(at - v.eye, forward) > -reach; };
        for (size_t i = 0; g.places() && i < emitters_.size(); ++i) {
            const Emitter& m = emitters_[i];
            if (m.ended < 0 || !m.seen || m.age - 30 > m.ended) continue;
            const Entity* e = g.world().get(m.id);
            if (!e || !e->present()) continue;
            const float d = lengthSq(e->origin - v.eye);
            if (d < farOf(m) * farOf(m) && ahead_of(e->origin, m.reach)) near.push_back({d, i});
        }
        std::sort(near.begin(), near.end());
        size_t made = 0;
        ParticlePlay p;
        p.goesOn = true, p.largest = kLargest, p.sun = g.sun(), p.calm = g.lessFlashing();
        for (const Running& r : running_) {
            if (r.begun && showsModel(r.what())) figure(g, r, late, frame);
            if (!r.particle || !r.begun || r.what().onScreen) continue;
            p.age = double(r.age + late), p.ended = double(r.until), p.seed = r.seed, p.color = r.what().color, p.spread = {1, 1, 1}, p.scale = r.large;
            Vec3 at = r.at;
            Axis axis = r.axis;
            const Entity* e = g.world().get(r.id);
            if (e && r.what().follows) at = e->origin, axis = e->axis;
            if (lengthSq(at - v.eye) > kFarthest * kFarthest || made > kMostParticles) continue;
            Bandit* body = g.banditAt(r.id);
            size_t placed = 0;
            for (const std::string& t : r.tags) {
                Mat4 m;
                if (!body || !body->tag("_info", t, m)) continue;
                p.at = transformPoint(m, r.what().offset);
                for (int k = 0; k < 3; ++k) p.axis[k] = normalize(Vec3{m.m[k * 4], m.m[k * 4 + 1], m.m[k * 4 + 2]}, {0, 0, 1});
                p.seed += 131, made += drawParticles(*r.particle, p, frame), ++placed;
            }
            if (placed) continue;
            p.at = at + axis.toWorld(r.what().offset), axesOf(axis, p.axis);
            if (body) p.at = body->chest();
            made += drawParticles(*r.particle, p, frame);
        }
        float covered = 0;
        const double now = g.seconds() + double(late);
        for (const auto& [d, i] : near) {
            Emitter& m = emitters_[i];
            // How much there is changes with every tongue of flame. Without a margin the next one would blink.
            const bool goesOn = now >= m.looked && now - m.looked < 0.2;
            const float margin = !goesOn ? 1 : m.room ? kStays : kJoins;
            m.room = float(made) <= float(kMostParticles) * margin && covered <= kMostCovered * margin;
            m.shown = goesOn ? clampf(m.shown + float(now - m.looked) * (m.room ? kFades : -kFades), 0, 1) : m.room ? 1.0f : 0.0f;
            m.looked = now;
            if (!(m.shown > 0)) continue;
            const Entity& e = *g.world().get(m.id);
            p.at = e.origin, axesOf(e.axis, p.axis);
            p.age = m.age + double(late), p.ended = m.ended, p.seed = uint32_t(m.id) * 7919, p.spread = m.spread, p.color = m.color;
            // They come up with distance, not at once.
            p.color.w *= clampf((1 - std::sqrt(d) / farOf(m)) * 5, 0, 1) * m.shown;
            const size_t from = frame.sprites.size();
            drawParticles(*m.def, p, frame);
            covered += thin(frame, from, !m.flames ? 1 : g.lessFlashing() ? kThinCalm : kThin, v.eye, forward, v.fovY);
            made += frame.sprites.size() - from;
        }
    }

    // How much of it is there, as it comes and goes.
    static float share(const Running& r, float late) {
        const FxPart& p = r.what();
        const float age = r.age + late, in = p.fadeIn > 0 ? clampf(age / p.fadeIn, 0, 1) : 1;
        return in * (age <= r.until ? 1 : p.fadeOut > 0 ? clampf(1 - (age - r.until) / p.fadeOut, 0, 1) : 0);
    }

    // A model that is part of an effect, such as the globe over a projector.
    void figure(Game& g, const Running& r, float late, DynamicFrame& frame) {
        const FxPart& p = r.what();
        const auto mesh = g.assets().props.find(p.model);
        const Entity* e = g.world().get(r.id);
        if (mesh == g.assets().props.end() || mesh->second == kNone || (e && !e->present())) return;
        const bool follows = e && p.follows;
        const Vec3 at = follows ? e->origin : r.at;
        const Axis axis = follows ? e->axis : r.axis;
        if (lengthSq(at - g.view().eye) > kNearest * kNearest * 4) return;
        const float there = share(r, late);
        if (!(there > 0)) return;
        const Axis turn = Axis::fromAngles(p.turn.x, p.turn.y, p.turn.z);
        const float size = (p.size > 0 ? p.size : 1) * r.large;
        const Vec3 rows[4] = {axis.toWorld(turn.x) * size, axis.toWorld(turn.y) * size, axis.toWorld(turn.z) * size, at + axis.toWorld(p.offset)};
        Mat4 m;
        for (int i = 0; i < 4; ++i) m.m[i * 4] = rows[i].x, m.m[i * 4 + 1] = rows[i].y, m.m[i * 4 + 2] = rows[i].z;
        Vec4 tint = p.color;
        tint.w *= there;
        frame.add(mesh->second, m).tint = tint;
    }

    void state(StateIo& io) override {
        uint8_t version = 1;
        io.io(version);
        if (io.reading()) looked_ = false;
        if (version != 1) return io.fail();
        std::vector<std::pair<EntityId, bool>> all(switched_.begin(), switched_.end());
        all.resize(io.count(all.size(), 5));
        for (auto& [id, on] : all) io.io(id), io.io(on);
        std::vector<std::pair<EntityId, std::string>> fx;
        for (const auto& [key, on] : asked_)
            if (on) fx.push_back(key);
        fx.resize(io.count(fx.size(), 5));
        for (auto& [id, what] : fx) io.io(id), io.io(what);
        if (!io.reading() || io.failed()) return;
        switched_ = {all.begin(), all.end()};
        asked_.clear();
        for (auto& f : fx) asked_[f] = true;
    }

    std::vector<Emitter> emitters_;
    bool looked_ = false;  // for those that an old save hides
    std::vector<Running> running_;
    std::vector<EntityId> volumes_;
    std::vector<std::pair<float, size_t>> near_;
    std::map<EntityId, bool> switched_;                          // since the level was new
    std::map<std::pair<EntityId, std::string>, bool> asked_;     // by scripts, and by what event
    EntityId inside_ = kNoEntity;
    size_t look_ = 0;
    uint32_t seed_ = 1;
};

}  // namespace

std::shared_ptr<const FxDef> EffectLibrary::fx(const std::string& name) const {
    const auto [it, fresh] = fx_.try_emplace(name);
    if (!fresh || !game_) return it->second;
    const GameData::Hit hit = game_->find("fx", name);
    std::vector<uint8_t> bytes;
    std::string error;
    auto def = std::make_shared<FxDef>();
    if (hit && game_->read(hit, bytes, error) && parseFx({reinterpret_cast<const char*>(bytes.data()), bytes.size()}, *def, error)) it->second = std::move(def);
    return it->second;
}

const Look* EffectLibrary::look(const std::string& name) const {
    const auto [it, fresh] = looks_.try_emplace(name);
    if (fresh && game_) {
        auto look = std::make_unique<Look>();
        if (loadLook(*game_, name, *look)) it->second = std::move(look);
    }
    return it->second.get();
}

ParticleTable EffectLibrary::table(const std::string& name) const {
    const GameData::Hit hit = game_ ? game_->find("table", name) : GameData::Hit();
    std::vector<uint8_t> bytes;
    std::string error;
    return hit && game_->read(hit, bytes, error) ? parseParticleTable({reinterpret_cast<const char*>(bytes.data()), bytes.size()}) : nullptr;
}

bool readFlare(const Field& decl, FlareDef& out) {
    out = FlareDef();
    for (const Field* f : decl.list("edit.subflares")) {
        if (out.parts.size() >= 16) break;
        FlareDef::Part p;
        const auto number = [&](const char* key, float otherwise, float most) { return clampf(float(f->number(key, otherwise)), 0, most); };
        p.material = lowerName(f->text("mtr"));
        p.width = number("width", 0, 8), p.height = number("height", 0, 8), p.along = number("position", 0, 4);
        p.leastX = number("minScaleX", 1, 1), p.leastY = number("minScaleY", 1, 1), p.viewX = number("viewScaleX", 1, 10), p.viewY = number("viewScaleY", 1, 10);
        const Vec3 c = f->vector("color");
        p.color = {clampf(c.x, 0, 4), clampf(c.y, 0, 4), clampf(c.z, 0, 4)};
        if (!p.material.empty() && p.width > 0 && p.height > 0 && p.color.x + p.color.y + p.color.z > 0) out.parts.push_back(std::move(p));
    }
    out.brightness = clampf(float(decl.number("edit.brightness", 1)), 0, 4);
    if (decl.find("edit.viewAngleFade")) out.facingTo = clampf(float(decl.number("edit.viewAngleFade")), -1, 1), out.facingFrom = clampf(float(decl.number("edit.invViewAngleFade")), -1, 1);
    return !out.parts.empty();
}

void findLevelEffects(const GameData& game, DeclLibrary& decls, const std::string& entities, const std::string& script, EffectLibrary& effects, ParticleLibrary& particles, SenseAssets& senses) {
    std::set<std::string> kinds, own, things, parents;
    valuesOf(entities, "particleSystem", kinds), valuesOf(entities, "fxEffect", own), valuesOf(entities, "fxDecl", things), valuesOf(entities, "inherit", parents);
    for (const std::string& p : parents)
        if (const Field* d = decls.find("entitydef", p); const Field* e = d ? d->find("edit") : nullptr) {
            if (const std::string s = lowerName(e->text("fxDecl")); !s.empty()) things.insert(s);
            if (const std::string s = lowerName(e->text("fxEffect")); !s.empty()) own.insert(s);
            if (const std::string s = lowerName(e->text("particleSystem")); !s.empty()) kinds.insert(s);
        }
    std::set<std::string> flares;
    valuesOf(entities, "declFlare", flares);
    const auto add = [&](const std::string& name, bool all) {
        const auto fx = effects.fx(name);
        if (!fx) return;
        for (const FxPart& p : fx->parts) {
            bool ever = p.start.empty();
            for (const std::string& s : p.start) ever = ever || (!all && (script.find(s) != std::string::npos || std::find(std::begin(kThingEvents), std::end(kThingEvents), s) != std::end(kThingEvents)));
            if (!ever || p.extra) continue;
            if (p.onScreen) loadLensEffect(game, p.particle, senses);
            else if (!p.particle.empty()) kinds.insert(p.particle);
            if (!p.mark.empty()) particles.addMark(p.mark);
            if (showsModel(p)) effects.models.insert(p.model);
            if (all && showsFlare(p)) flares.insert(p.flare);
        }
    };
    for (const std::string& name : own) add(name, true);
    for (const std::string& name : things) add(name, false);
    for (const std::string& name : flares) {
        FlareDef def;
        const Field* d = decls.find("flare", name);
        if (!d || !readFlare(*d, def)) continue;
        for (const FlareDef::Part& p : def.parts) particles.addMark(p.material);
        def.sun = name.find("sunflare") != std::string::npos;
        effects.addFlare(name, std::move(def));
    }
    size_t n = 0;
    for (const std::string& k : kinds)
        if (++n <= kMostKinds) particles.add(game, k);
}

namespace {
constexpr const char* kExplodes = "FX_PROJECTILE_EXPLODE";
}

bool explodesWith(const FxDef& fx, const FxPart& part, const std::string& surface) {
    if (part.extra) return false;
    if (part.startsWith(kExplodes)) return true;
    // What is not named is as the default.
    const std::string on = std::string(kExplodes) + "_" + surface;
    const bool named = std::any_of(fx.parts.begin(), fx.parts.end(), [&](const FxPart& p) { return p.startsWith(on); });
    return part.startsWith(named ? on : std::string(kExplodes) + "_DEFAULT");
}

void addExplosion(const GameData& game, const std::string& name, EffectLibrary& effects, ParticleLibrary& particles) {
    const auto fx = name.empty() ? nullptr : effects.fx(name);
    if (!fx) return;
    for (const FxPart& p : fx->parts) {
        if (p.extra || p.onScreen || std::none_of(p.start.begin(), p.start.end(), [](const std::string& s) { return s.compare(0, std::strlen(kExplodes), kExplodes) == 0; })) continue;
        if (!p.particle.empty()) particles.add(game, p.particle);
        if (!p.mark.empty()) particles.addMark(p.mark);
    }
}

void addBlast(const GameData& game, const std::string& name, EffectLibrary& effects, ParticleLibrary& particles, SenseAssets& senses) {
    const auto fx = name.empty() ? nullptr : effects.fx(name);
    if (!fx) return;
    for (const FxPart& p : fx->parts) {
        if (!p.start.empty() || p.extra) continue;
        if (p.onScreen) loadLensEffect(game, p.particle, senses);
        else if (!p.particle.empty()) particles.add(game, p.particle);
        if (!p.mark.empty()) particles.addMark(p.mark);
    }
}

void feelEffect(Game& game, const FxPart& p, Vec3 at) {
    if (!p.shakes && p.radialBlur <= 0 && p.environment.empty()) return;
    const float near = p.reach > 0 ? clampf(1 - length(at - game.playerEye()) / p.reach, 0, 1) : 1;
    if (near <= 0) return;
    if (p.shakes) game.senses().shake(p.shakePeriod, p.shakeMove * near, p.shakeTurn * near, p.duration + p.fadeOut);
    if (p.radialBlur > 0) game.senses().streak(p.radialBlur * near, at, p.duration, p.fadeOut);
    if (const Look* look = p.environment.empty() ? nullptr : game.assets().effectDecls.look(p.environment)) {
        // One that is gone after two pictures is a flash of its own beside that of the blast: it goes with it instead.
        constexpr float kBrief = 0.1f, kGoes = 0.25f;
        game.senses().tint(*look, near, p.fadeIn, p.duration, p.duration < kBrief ? std::max(p.fadeOut, kGoes) : p.fadeOut);
    }
}

std::unique_ptr<GamePart> makeEffectsPart() { return std::make_unique<EffectsPart>(); }

}  // namespace rage::game
