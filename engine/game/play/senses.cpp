#include "engine/game/play/senses.h"

#include "engine/formats/decl_lines.h"

#include <algorithm>
#include <cmath>

namespace rage::game {
namespace {

constexpr const char* kFrame = "textures/guis/damage_feedback/border_overlay_quarter";
constexpr const char* kRing = "textures/guis/damage_feedback/ring_tech";
constexpr const char* kRamp = "textures/guis/damage_feedback/ring_ramp";
constexpr const char* kSplat = "textures/particles/blood/screen/screensplat01_page";  // what the materials of all splashes show

constexpr float kHeartFrom = 0.6f, kBreathFrom = 0.6f, kDroneFrom = 0.72f, kPantFrom = 0.45f;  // of his health gone
constexpr float kSlowBeat = 1.0f, kFastBeat = 0.55f, kDubAfter = 0.27f;                        // seconds
constexpr float kReddest = 0.55f;      // the middle of a small screen has to stay clear
constexpr float kMarkTime = 1.1f;      // that a mark of a hit stays
// The red at the edges covers a quarter of the picture, and is a flash each time it comes. Hits that follow sooner than this show
// by their arcs alone, however many strike at once. Measured with rage_play --flashes.
constexpr float kEdgeEvery = 0.45f;
constexpr float kRadius = 0.31f;       // of the ring around the middle, in heights of the screen
constexpr float kPainSmall = 0.08f;    // of his health: a small pain, up to here
constexpr float kPainMedium = 0.25f;
constexpr float kMostTwice = 0.05f;    // seeing double: the data's 0.2 would be a fifth of the screen
constexpr float kMostBlur = 4;
constexpr size_t kMostMarks = 4, kMostDrops = 10;
constexpr float kScreenHeight = 720;   // the pixels in which the data gives sizes on the screen

float at(const ParticleTable& table, float x) {
    if (!table || table->empty()) return x * x;
    const std::vector<Vec2>& t = *table;
    if (x <= t.front().x) return t.front().y;
    for (size_t i = 1; i < t.size(); ++i)
        if (x <= t[i].x) return t[i - 1].y + (t[i].y - t[i - 1].y) * (x - t[i - 1].x) / std::max(1e-5f, t[i].x - t[i - 1].x);
    return t.back().y;
}

// How the lens lies in what the effects on it are given in: x is ahead, y to the left, z up.
constexpr float kLensHalf = 2.6f, kLensWide = 2.0f;  // half its height; width by height. Guesses
constexpr size_t kMostOnLens = 14;      // each of them may be as high as the picture
constexpr float kTurnUnit = 2 * kPi / 180, kJoltTurn = 3 * kPi / 180, kJoltTime = 0.45f;

float finite(double v, float low, float high) { return std::isfinite(v) ? clampf(float(v), low, high) : low; }

}  // namespace

void loadSenses(const GameData& game, DeclLibrary& decls, SenseAssets& out) {
    for (const char* name : {kFrame, kRing, kRamp, kSplat}) out.images.add(game, name);
    std::vector<uint8_t> bytes;
    std::string error;
    const auto table = [&](const std::string& name) -> ParticleTable {
        const GameData::Hit hit = name.empty() ? GameData::Hit() : game.find("table", name);
        if (!hit || !game.read(hit, bytes, error)) return nullptr;
        return parseParticleTable({reinterpret_cast<const char*>(bytes.data()), bytes.size()});
    };
    const Field* props = decls.find("playerprops", "player/default");
    out.worldFade = table(props ? props->text("edit.damageFeedback.worldFadeTable") : std::string());
    out.redness = table("playerdamage/damagefeedback");
    for (const char* key : {"waterDroplets", "waterDripsSmall", "waterDripsMedium", "waterDripsLarge"})
        if (props) loadLensEffect(game, lowerName(props->text(std::string("edit.screenParticles.") + key)), out);
}

void loadLensEffect(const GameData& game, const std::string& particle, SenseAssets& out) {
    if (particle.empty() || out.lens.count(particle)) return;
    const auto def = loadParticle(game, particle);
    if (!def) return;
    for (ParticleStage& s : def->stages) {
        const GameData::Hit hit = game.find("material", s.material);
        std::vector<uint8_t> bytes;
        std::string error;
        s.sceneMaterial = kNone;
        if (!hit || !game.read(hit, bytes, error)) continue;
        SenseAssets::LensMaterial m;
        for (const auto& w : decl_lines::readLines({reinterpret_cast<const char*>(bytes.data()), bytes.size()})) {
            if (w.size() < 2) continue;
            const std::string key = decl_lines::lower(w[0]);
            if (key == "stageprogram") m.water = decl_lines::lower(w[1]) == "particleheathaze";
            else if (key == "transmap" && w[1][0] != '_') m.image = w[1];
            else if (key == "distortionscale") m.bend = clampf(decl_lines::number(w, w[1] == "{" ? 2 : 1), 0, 1);
        }
        // Others would only lie there as a plain picture; what they are made of is not known.
        if (m.image.empty()) continue;
        out.images.add(game, m.image);
        s.sceneMaterial = uint32_t(out.lensMaterials.size()), out.lensMaterials.push_back(std::move(m));
    }
    out.lens[particle] = def;
}

void Senses::begin(DeclLibrary& decls, const SenseAssets& assets, const std::string& playerProps) {
    decls_ = &decls, assets_ = &assets;
    clear();
    const Field* props = props_ = decls.find("playerprops", playerProps.empty() ? "player/default" : playerProps);
    const auto sound = [&](const char* key) { return props ? props->text(std::string("edit.sounds.") + key) : std::string(); };
    lub_ = sound("sndHeartBeatLub"), dub_ = sound("sndHeartBeatDub"), drone_ = sound("sndAlmostDead");
    heavy_ = sound("sndBreatheHeavy"), medium_ = sound("sndBreatheMedium");
    pain_[0] = sound("sndPainSmall"), pain_[1] = sound("sndPainMedium"), pain_[2] = sound("sndPainLarge");
    worldEnd_ = props ? finite(props->number("edit.damageFeedback.dryGainEnd"), -40, 0) : 0;
    border_ = assets.images.find(kFrame), ring_ = assets.images.find(kRing), ramp_ = assets.images.find(kRamp);
}

void Senses::clear() {
    marks_.clear(), drops_.clear(), shakes_.clear(), streaks_.clear(), wet_.clear(), tint_ = Tint(), joltAge_ = 1e9f;
    wound_ = blur_ = blurRate_ = twice_ = twiceRate_ = flush_ = beat_ = dubIn_ = pulse_ = drained_ = worldDb_ = 0;
    sincePain_ = sinceEdge_ = 1e9f, wanted_ = -1, shown_ = alive_ = true;
}

Senses::Feel Senses::feelOf(const std::string& decl) {
    if (decl.empty() || !decls_) return {};
    const auto [it, fresh] = feels_.try_emplace(decl);
    Feel& f = it->second;
    const Field* d = fresh ? decls_->find("damage", decl) : nullptr;
    if (!d) return f;
    f.blur = finite(d->number("edit.blur"), 0, kMostBlur), f.blurTime = finite(d->number("edit.blurTime"), 0, 5000) / 1000;
    f.twice = finite(d->number("edit.doubleVision") * 0.25, 0, kMostTwice), f.twiceTime = finite(d->number("edit.doubleVisionTime"), 0, 5000) / 1000;
    // Only few say how hard they throw one about.
    if (d->number("edit.kickTime") > 0) f.kick = finite(d->number("edit.kickAmplitude", 1), 0, 2);
    const std::string force = d->text("edit.intensity");
    f.known = !force.empty();
    f.force = force == "DAMAGEINTENSITY_NONE" ? Force::None : force == "DAMAGEINTENSITY_MEDIUM" ? Force::Medium : force == "DAMAGEINTENSITY_HEAVY" ? Force::Heavy : Force::Light;
    return f;
}

void Senses::struck(float share, float yaw, const std::string& decl) {
    if (!(share > 0)) return;
    share = std::min(share, 1.0f);
    const Feel f = feelOf(decl);
    const Force force = f.known ? f.force : share > kPainMedium ? Force::Heavy : share > kPainSmall ? Force::Medium : Force::Light;
    if (f.blur > 0 && f.blurTime > 0) blur_ = std::max(blur_, f.blur), blurRate_ = blur_ / f.blurTime;
    if (f.twice > 0 && f.twiceTime > 0) twice_ = std::max(twice_, f.twice), twiceRate_ = twice_ / f.twiceTime;
    if (f.kick > 0) jolt(f.kick, std::fabs(yaw) <= 2 * kPi ? std::sin(yaw) : 0);
    const bool edges = sinceEdge_ >= kEdgeEvery;
    if (edges) sinceEdge_ = 0, flush_ = std::max(flush_, std::min(0.25f, 0.1f + 0.6f * share));
    if (std::fabs(yaw) <= 2 * kPi && force != Force::None) {
        // A burst from one place is one mark.
        const auto same = std::find_if(marks_.begin(), marks_.end(), [&](const Mark& m) { return std::fabs(std::remainder(m.yaw - yaw, 2 * kPi)) < 0.35f; });
        if (same != marks_.end()) {
            same->yaw = yaw, same->age = std::min(same->age, 0.08f), same->force = std::max(same->force, force);
            if (edges) same->edgeAge = std::min(same->edgeAge, 0.08f);
        } else {
            if (marks_.size() >= kMostMarks) marks_.erase(marks_.begin());
            marks_.push_back({yaw, 0, clampf(0.6f + 2 * share, 0, 1), force, edges ? 0 : kMarkTime});
        }
    }
    if (sincePain_ > kPainEvery) wanted_ = share > kPainMedium ? 2 : share > kPainSmall ? 1 : 0;
}

const Senses::Spatter& Senses::spatterOf(const std::string& decl, Splash size) {
    const auto [it, fresh] = spatters_.try_emplace({decl, size});
    Spatter& s = it->second;
    const Field* d = fresh && decls_ ? decls_->find("damage", decl) : nullptr;
    static const char* const kNames[] = {"feedbackSmall", "feedbackMedium", "feedbackLarge", "feedbackGib"};
    const Field* e = d ? d->find(std::string("edit.feedbackScreenEffects.") + kNames[int(size)]) : nullptr;
    if (!e) return s;
    const auto range = [&](const char* key) {
        const Vec3 v = e->vector(std::string("parms.") + key);
        return Range{finite(v.x, -2, 2), finite(v.y, -2, 2)};
    };
    const Vec3 pixels = e->vector("parms.screenDamageSize");
    s.material = e->text("parms.screenDamageMtr");
    s.texture = s.material.empty() ? kNone : assets_->images.find(kSplat);
    s.time = finite(e->number("parms.screenDamageTime"), 0, 10), s.fade = finite(e->number("parms.fadeOutTime"), 0, 10);
    s.width = finite(pixels.x, 0, 2000) / kScreenHeight, s.height = finite(pixels.y, 0, 2000) / kScreenHeight;
    s.radius = finite(e->number("radius"), 0, 500);
    s.x = range("offsetPctX"), s.y = range("offsetPctY"), s.spreadX = range("distribPctX"), s.spreadY = range("distribPctY");
    s.drift = range("driftYAmount"), s.delay = range("delay");
    s.frames = int(finite(e->number("parms.screenDamageFrames", 1), 1, 16)), s.quads = int(finite(e->number("parms.numQuads", 1), 1, 8));
    return s;
}

void Senses::splash(const std::string& decl, Splash size, float distance) {
    if (decl.empty() || !assets_) return;
    const Spatter& s = spatterOf(decl, size);
    if (s.texture == kNone || !(distance <= s.radius) || s.time + s.fade <= 0) return;
    const Vec2 middle{0.5f + random(s.x), 0.5f + random(s.y)};
    for (int i = 0; i < s.quads; ++i) {
        if (drops_.size() >= kMostDrops) drops_.erase(drops_.begin());
        Drop d;
        d.texture = s.texture;
        d.at = {clampf(middle.x + (i ? random(s.spreadX) : 0), -0.1f, 1.1f), clampf(middle.y + (i ? random(s.spreadY) : 0), -0.1f, 1.1f)};
        d.half = {s.width / 2, s.height / 2};
        d.rect = {float(int(random(0, float(s.frames) - 0.01f))) / float(s.frames), 0, 1 / float(s.frames), 1};
        d.wait = std::max(0.0f, random(s.delay)), d.life = s.time, d.fade = std::max(0.05f, s.fade), d.drift = random(s.drift), d.turn = random(-0.4f, 0.4f);
        drops_.push_back(d);
    }
}

void Senses::step(float dt, const State& state, const Out& out) {
    shown_ = state.shown, alive_ = state.alive;
    time_ = std::fmod(time_ + dt, 3600.0f), sincePain_ += dt, sinceEdge_ += dt;
    const float wound = state.alive ? clampf(1 - state.health, 0, 1) : 1;
    wound_ += (wound - wound_) * std::min(1.0f, dt * (wound > wound_ ? 12.0f : 3.0f));
    blur_ = std::max(0.0f, blur_ - blurRate_ * dt), twice_ = std::max(0.0f, twice_ - twiceRate_ * dt);
    flush_ = std::max(0.0f, flush_ - dt * 0.7f), pulse_ = std::max(0.0f, pulse_ - dt * 3);
    drained_ += ((state.alive ? 0.0f : 0.75f) - drained_) * std::min(1.0f, dt * 4);
    for (Mark& m : marks_) m.age += dt, m.edgeAge = std::min(m.edgeAge + dt, kMarkTime);
    marks_.erase(std::remove_if(marks_.begin(), marks_.end(), [](const Mark& m) { return m.age > kMarkTime; }), marks_.end());
    for (Drop& d : drops_) d.wait > 0 ? d.wait -= dt : d.age += dt;
    drops_.erase(std::remove_if(drops_.begin(), drops_.end(), [](const Drop& d) { return d.age > d.life + d.fade; }), drops_.end());

    for (Shake& s : shakes_) s.age += dt;
    shakes_.erase(std::remove_if(shakes_.begin(), shakes_.end(), [](const Shake& s) { return s.age >= s.seconds; }), shakes_.end());
    for (Streak& s : streaks_) s.age += dt;
    streaks_.erase(std::remove_if(streaks_.begin(), streaks_.end(), [](const Streak& s) { return s.age >= s.seconds + s.fade; }), streaks_.end());
    tint_.age += dt, joltAge_ += dt;
    for (auto it = wet_.begin(); it != wet_.end();) {
        it->second.age += dt;
        it = it->second.age - it->second.asked > 4 ? wet_.erase(it) : std::next(it);
    }

    if (wanted_ >= 0 && state.alive) {
        if (!pain_[wanted_].empty()) out.play(pain_[wanted_], 0);
        sincePain_ = 0;
    }
    wanted_ = -1;
    if (!state.shown || !(amount_ > 0) || (!state.alive && !state.down)) {
        worldDb_ += (0 - worldDb_) * std::min(1.0f, dt * 2), beat_ = dubIn_ = 0;
        return;
    }
    // While he lies there somebody else sees to the heart.
    const float loud = 20 * std::log10(std::max(0.05f, amount_));
    worldDb_ += (worldEnd_ * amount_ * at(assets_ ? assets_->worldFade : nullptr, wound_) - worldDb_) * std::min(1.0f, dt * 4);
    if (!state.alive) return;
    const auto rise = [&](float from) { return clampf((wound_ - from) / (1 - from), 0, 1); };
    if (wound_ > kHeartFrom) {
        if ((beat_ -= dt) <= 0) {
            beat_ = kSlowBeat + (kFastBeat - kSlowBeat) * rise(kHeartFrom), dubIn_ = kDubAfter, pulse_ = 1;
            if (!lub_.empty()) out.play(lub_, loud - 10 * (1 - rise(kHeartFrom)));
        }
        if (dubIn_ > 0 && (dubIn_ -= dt) <= 0 && !dub_.empty()) out.play(dub_, loud - 10 * (1 - rise(kHeartFrom)));
    } else {
        beat_ = dubIn_ = 0;
    }
    if (wound_ > kBreathFrom && !heavy_.empty()) out.hum(0, heavy_, loud - 8 * (1 - rise(kBreathFrom)));
    else if (wound_ > kPantFrom && !medium_.empty()) out.hum(1, medium_, loud - 6 - 8 * (1 - rise(kPantFrom)));
    if (wound_ > kDroneFrom && !drone_.empty()) out.hum(2, drone_, loud - 14 * (1 - rise(kDroneFrom)));
}

void Senses::shake(float period, Vec3 move, Vec3 turn, float seconds) {
    if (!(seconds > 0) || !isFinite(move) || !isFinite(turn)) return;
    if (shakes_.size() >= 8) shakes_.erase(shakes_.begin());
    shakes_.push_back({clampf(period, 0.03f, 1), std::min(seconds, 10.0f), 0, move, turn, random(0, 6.28f)});
}

void Senses::jolt(float strength, float side) {
    if (joltAge_ < kJoltTime && jolt_ * (1 - joltAge_ / kJoltTime) > strength) return;
    joltAge_ = 0, jolt_ = clampf(strength, 0, 3), joltSide_ = side != 0 ? clampf(side, -1, 1) : random(-0.6f, 0.6f);
}

void Senses::streak(float amount, Vec3 from, float seconds, float fade) {
    if (streaks_.size() >= 6) streaks_.erase(streaks_.begin());
    streaks_.push_back({clampf(amount, 0, 1), clampf(seconds, 0, 5), clampf(fade, 0.05f, 5), 0, from});
}

float Senses::Tint::now() const {
    if (!look || age > in + seconds + out) return 0;
    return share * (age < in ? age / in : age < in + seconds ? 1 : 1 - (age - in - seconds) / std::max(0.01f, out));
}

void Senses::tint(const Look& look, float share, float in, float seconds, float fade) {
    if (tint_.now() > share) return;
    tint_ = {&look, clampf(share, 0, 1), in, seconds, std::max(0.05f, fade), 0};
}

void Senses::wet(const std::string& particle) {
    const auto it = assets_ ? assets_->lens.find(particle) : decltype(assets_->lens.end())();
    if (!assets_ || it == assets_->lens.end()) return;
    Wet& w = wet_[particle];
    w.def = it->second, w.asked = w.age;
}

std::string Senses::lensEffect(const char* key) const { return props_ ? lowerName(props_->text(std::string("edit.screenParticles.") + key)) : std::string(); }

Senses::Shaken Senses::shaken() const {
    Shaken out;
    if (!(shaking_ > 0) || !shown_) return out;
    for (const Shake& s : shakes_) {
        const float left = 1 - s.age / s.seconds, t = 2 * kPi * s.age / s.period + s.phase;
        // Each direction swings at a rate of its own, or it would go to and fro on one line.
        out.move += Vec3{s.move.x * std::sin(t), s.move.y * std::sin(1.31f * t + 1), s.move.z * std::sin(0.83f * t + 2)} * left;
        out.pitch += s.turn.x * kTurnUnit * left * std::sin(1.13f * t + 3), out.yaw += s.turn.y * kTurnUnit * left * std::sin(0.91f * t + 4), out.roll += s.turn.z * kTurnUnit * left * std::sin(1.21f * t + 5);
    }
    if (joltAge_ < kJoltTime) {
        // Quickly there, slowly back.
        const float u = joltAge_ / kJoltTime, now = jolt_ * kJoltTurn * (u < 0.12f ? u / 0.12f : (1 - u) * (1 - u) / 0.7744f);
        out.pitch += 0.7f * now, out.yaw -= joltSide_ * now, out.roll += 0.8f * joltSide_ * now;
    }
    const float most = 0.12f;
    out.pitch = clampf(out.pitch, -most, most), out.yaw = clampf(out.yaw, -most, most), out.roll = clampf(out.roll, -most, most);
    for (int k = 0; k < 3; ++k) out.move[k] = clampf(out.move[k], -4, 4) * shaking_;
    out.pitch *= shaking_, out.yaw *= shaking_, out.roll *= shaking_;
    return out;
}

void Senses::draw(ScreenEffects& out, Vec3 eye, float yaw, float pitch, float fovY) const {
    if (!shown_ || !(amount_ > 0)) return;
    for (const Streak& s : streaks_) {
        const float now = s.amount * amount_ * (s.age < s.seconds ? 1 : 1 - (s.age - s.seconds) / s.fade);
        if (now <= out.radialShare) continue;
        const Vec3 d = s.from - eye, ahead = forwardFromAngles(yaw, pitch), right = rightFromYaw(yaw);
        const float depth = dot(d, ahead), high = 2 * std::max(1.0f, depth) * std::tan(fovY * 0.5f);
        out.radialShare = now, out.radialReach = 0.18f * now;
        out.radialAt = depth > 1 ? Vec2{clampf(0.5f + dot(d, right) / (high * kLensWide), 0, 1), clampf(0.5f - dot(d, cross(right, ahead)) / high, 0, 1)} : Vec2{0.5f, 0.5f};
    }
    if (const float now = tint_.now() * amount_; now > 0.01f) out.look = *tint_.look, out.lookShare = now;
    for (const auto& [name, w] : wet_) {
        DynamicFrame lens;
        ParticlePlay p;
        p.goesOn = true, p.age = w.age, p.ended = w.asked + 0.1f;
        drawParticles(*w.def, p, lens);
        // Where there would be too many, every so manyth has to do.
        const size_t every = lens.sprites.size() / kMostOnLens + 1;
        for (size_t i = 0; i < lens.sprites.size(); i += every) {
            const Sprite& s = lens.sprites[i];
            const SenseAssets::LensMaterial& m = assets_->lensMaterials[s.material];
            const uint32_t image = assets_->images.find(m.image);
            if (image == kNone) continue;
            ScreenPicture o;
            o.kind = m.water ? ScreenPicture::Kind::Water : ScreenPicture::Kind::Plain, o.texture = image, o.bend = m.bend;
            o.at = {0.5f - s.position.y / (2 * kLensHalf * kLensWide), 0.5f - s.position.z / (2 * kLensHalf)};
            o.half = {s.size * 0.5f / (2 * kLensHalf), s.size * 0.5f * s.aspect / (2 * kLensHalf)};
            // A drop shows what is around it; one that shows what is far off looks like a splinter of glass. A run of
            // water is long, but no thicker for that: its width counts, on a picture kLensWide times as wide as high.
            o.bend = std::min(o.bend, 0.6f * std::min(o.half.x, o.half.y));
            o.turn = s.turn, o.rect = s.rect, o.strength = s.color.w * amount_, o.color = m.water ? Vec3{1, 1, 1} : Vec3{s.color.x, s.color.y, s.color.z};
            out.pictures.push_back(o);
        }
    }
    using Kind = ScreenPicture::Kind;
    const auto add = [&](Kind kind, uint32_t texture, uint32_t other, float strength) -> ScreenPicture& {
        ScreenPicture p;
        p.kind = kind, p.texture = texture, p.other = other, p.strength = strength;
        out.pictures.push_back(p);
        return out.pictures.back();
    };
    for (const Drop& d : drops_) {
        if (d.wait > 0) continue;
        const float left = clampf((d.life + d.fade - d.age) / d.fade, 0, 1);
        ScreenPicture& p = add(Kind::Splat, d.texture, kNone, left * amount_);
        const float gone = d.age / (d.life + d.fade);
        p.at = {d.at.x, d.at.y + d.drift * gone * gone}, p.half = d.half, p.turn = d.turn, p.rect = d.rect;
        p.color = {0.45f, 0.1f, 0.1f}, p.bend = 0.06f;
    }
    if (border_ != kNone) {
        const float red = at(assets_->redness, wound_), beat = pulse_ * 0.05f * clampf((wound_ - kHeartFrom) * 5, 0, 1);
        const float strength = std::min(kReddest, std::max(red * kReddest, 0.0f) + flush_ + beat) * amount_;
        if (strength > 0.03f) add(Kind::Border, border_, kNone, strength);
    }
    if (showsHits() && alive_)
        for (const Mark& m : marks_) {
            const float t = m.age / kMarkTime, left = (1 - t) * (1 - t) * m.strength * std::max(0.6f, amount_);
            // The arc fills the upper half of its circle; it swells a little as it comes.
            const float r = kRadius * (1 + 0.12f * std::exp(-m.age * 14));
            ScreenPicture& arc = add(Kind::Ring, ring_, ramp_, std::min(1.0f, left * 1.3f));
            arc.half = {r, r / 2}, arc.shift = {0, -r / 2}, arc.turn = -m.yaw;
            if (m.force >= Force::Medium) {
                ScreenPicture& spike = add(Kind::Spike, ring_, ramp_, std::min(0.95f, left * 1.1f));
                const float high = m.force == Force::Heavy ? 0.13f : 0.09f;
                // Its picture is a flame with a hard edge below: that lies on the arc, and it goes out away from the middle.
                spike.half = {high * 0.7f, high}, spike.shift = {0, 0.03f - r - high}, spike.turn = -m.yaw, spike.rect = {0, 1, 1, -1};
            }
            if (border_ == kNone || m.edgeAge >= kMarkTime) continue;
            const float e = 1 - m.edgeAge / kMarkTime;
            ScreenPicture& edge = add(Kind::Edge, ring_, border_, e * e * m.strength * std::max(0.6f, amount_) * 0.75f);
            edge.at = {0.5f - 0.5f * std::sin(m.yaw), 0.5f - 0.5f * std::cos(m.yaw)}, edge.half = {0.5f, 0.32f}, edge.turn = -m.yaw, edge.color = {1.2f, 1.2f, 1.2f};
        }
    out.blur = std::max(out.blur, blur_ * amount_);
    if (twice_ > 0) out.doubleVision = {twice_ * amount_ * std::cos(time_ * 9), twice_ * 0.4f * amount_ * std::sin(time_ * 7)};
    out.drained = std::max(out.drained, drained_ * amount_);
}

}  // namespace rage::game
