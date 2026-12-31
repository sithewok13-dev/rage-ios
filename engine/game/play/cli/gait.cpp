#include "engine/game/play/cli/gait.h"

#include <algorithm>
#include <cmath>

namespace rage::game {

namespace {

constexpr float kStep = 1.0f / 60, kHand = 4;  // a hand is that broad

float level(Vec3 v) { return std::sqrt(v.x * v.x + v.y * v.y); }

std::string shortOf(const AnimClip* c) {
    if (!c) return "no clip";
    std::string n = c->name();
    if (const size_t from = n.find("md6mesh/"); from != std::string::npos) n.erase(0, from + 8);
    if (n.size() > 8 && n.compare(n.size() - 8, 8, ".md6anim") == 0) n.resize(n.size() - 8);
    return n;
}

Vec3 at(const JointMatrix& m) { return {m.m[3], m.m[7], m.m[11]}; }

}  // namespace

Gait::Gait(const std::string& file) {
    if (!file.empty()) file_ = std::fopen(file.c_str(), "w");
}

Gait::~Gait() {
    if (file_) std::fclose(file_);
}

const Gait::Rig& Gait::rig(const AnimatedModel& model) {
    const auto [it, fresh] = rigs_.try_emplace(&model);
    Rig& r = it->second;
    if (!fresh) return r;
    const Skeleton& s = model.skeleton;
    const auto first = [&](std::initializer_list<const char*> names) {
        for (const char* n : names)
            if (const int j = s.find(n); j >= 0) return j;
        return -1;
    };
    r.toes = {first({"lefttoebase", "lefttoe", "leftball", "leftfoot"}), first({"righttoebase", "righttoe", "rightball", "rightfoot"})};
    if (r.toes[0] < 0 || r.toes[1] < 0) r.toes.clear();
    for (const char* n : {"hips", "spine2", "head", "lefthand", "righthand", "leftforearm", "rightforearm", "leftfoot", "rightfoot", "leftleg", "rightleg"})
        if (const int j = s.find(n); j >= 0) r.watched.push_back(j);
    r.head = s.find("head");
    std::vector<JointMatrix> bind;
    modelMatrices(s, s.bind, bind);
    if (!r.toes.empty()) r.toeHeight = std::min(at(bind[size_t(r.toes[0])]).z, at(bind[size_t(r.toes[1])]).z);
    if (r.head >= 0) r.ahead = transformVector(inverseRigid(bind[size_t(r.head)]), {1, 0, 0});
    return r;
}

void Gait::look(Game& game, EntityId id, const Frame& f) {
    if (!f.model || !f.joints || f.joints->empty()) return;
    const Rig& r = rig(*f.model);
    One& o = all_[id];
    const Mat4 place = Mat4::translation(f.feet) * Mat4::rotationZ(f.yaw);
    const auto world = [&](int j) { return transformPoint(place, at((*f.joints)[size_t(j)])); };
    const std::string clip = shortOf(f.clip), key = f.kind + " | " + clip;
    const Entity* const e = game.world().get(id);
    const auto where = [&] {
        char s[200];
        std::snprintf(s, sizeof s, "%s %s %.2f s at %.0f %.0f %.0f", game.world().map().c_str(), e ? e->name.c_str() : "?", double(now_) * double(kStep), double(f.feet.x), double(f.feet.y), double(f.feet.z));
        return std::string(s);
    };
    // Whom something carries along does not walk.
    const Entity* const under = e ? game.world().get(e->bindParent) : nullptr;
    if (under && o.carrier == under->id) o.shift(under->origin - o.carrierAt);
    o.carrier = under ? under->id : kNoEntity, o.carrierAt = under ? under->origin : Vec3{};
    const bool goesOn = o.step == now_ - 1 && length(f.feet - o.feet) < 40;
    if (!goesOn) {
        const EntityId carrier = o.carrier;
        const Vec3 at = o.carrierAt;
        o = {}, o.carrier = carrier, o.carrierAt = at;
    }
    if (clip != o.clip) o.before = o.clip, o.clip = clip, o.since = 0;
    else ++o.since;
    std::vector<Vec3> now;
    for (const int j : r.watched) now.push_back(world(j));
    if (goesOn && (f.stands || f.falls) && o.at[1].size() == now.size()) {
        float most = 0;
        int which = 0;
        // Less what the clip does itself.
        std::vector<Vec3> own[3];
        if (f.clip && o.since > 1) {
            const float by = f.frame >= f.frameBefore ? f.frame - f.frameBefore : 0;
            for (int n = 0; n < 3; ++n) {
                Pose pose;
                std::vector<JointMatrix> joints;
                f.clip->sample(std::max(0.0f, f.frame - by * float(n)), f.model->skeleton, pose);
                modelMatrices(f.model->skeleton, pose, joints);
                for (const int j : r.watched) own[n].push_back(at(joints[size_t(j)]));
            }
        }
        for (size_t i = 0; i < now.size(); ++i) {
            const float its = own[2].empty() ? 0 : length(own[0][i] - own[1][i] * 2 + own[2][i]);
            if (const float jerk = length(now[i] - o.at[0][i] - (o.at[0][i] - o.at[1][i])) - its; jerk > most) most = jerk, which = r.watched[i];
        }
        if (most > 7) {
            char what[400];
            std::snprintf(what, sizeof what, "%.1f %s after %d steps, %s", double(most), f.model->skeleton.names[size_t(which)].c_str(), o.since, where().c_str());
            const std::string pair = f.kind + " | " + (o.since < 20 ? o.before + " > " : "in ") + clip;
            auto& [n, first] = jumps_[pair];
            if (!n++ || std::strtod(first.c_str(), nullptr) < double(most)) first = what;
            if (file_) std::fprintf(file_, "JUMP %s | %s | %s\n", f.state, pair.c_str(), what);
        }
    }
    std::vector<Vec3> toes;
    for (const int j : r.toes) toes.push_back(world(j));
    if (f.stands) {
        if (!f.clip) none_[f.kind + " | " + f.state] += double(kStep);
        Sum& s = sums_[key];
        if (goesOn && o.toes.size() == 2 && toes.size() == 2) {
            s.seconds += double(kStep);
            s.gone += double(level(f.feet - o.feet));
            if (f.clip) s.clip += double(level(rootMotion(*f.clip, f.frameBefore, f.frame).translation));
            s.turned += double(std::fabs(std::remainder(f.yaw - o.yaw, 2 * kPi)));
            // The lower one carries him, unless he is off the ground.
            const size_t low = toes[0].z < toes[1].z ? 0 : 1;
            const float rise = toes[low].z - f.feet.z - r.toeHeight;
            if (rise < 3 && std::fabs(toes[low].z - o.toes[low].z) < 0.7f) {
                const Vec3 slide = toes[low] - o.toes[low], arm = o.toes[low] - o.feet;
                const float turn = std::remainder(f.yaw - o.yaw, 2 * kPi);
                const double by = double(level(slide));
                if (f.clip) {
                    // The same foot in the clip as it was made, going as far as it goes there.
                    Pose pose[2];
                    std::vector<JointMatrix> own;
                    Vec3 foot[2];
                    for (int i = 0; i < 2; ++i) {
                        f.clip->sample(i ? f.frame : f.frameBefore, f.model->skeleton, pose[i]);
                        modelMatrices(f.model->skeleton, pose[i], own);
                        foot[i] = at(own[size_t(r.toes[low])]);
                    }
                    if (f.frame >= f.frameBefore) s.own += double(level(foot[1] - foot[0]));
                }
                s.planted += double(kStep), s.slid += by, s.straight += double(level(slide - Vec3{-arm.y, arm.x, 0} * turn));
                if (by > 4 && file_) std::fprintf(file_, "SLIDE %s | %s | %.1f after %d, went %.1f, turned %.0f | %s\n", f.state, key.c_str(), by, o.since, double(level(f.feet - o.feet)), double(turn * 57.3f), where().c_str());
                if (by > s.worst) s.worst = by, s.where = where();
            }
        }
        if (toes.size() == 2) {
            TraceHit hit;
            float gap[2] = {0, 0}, ground = f.feet.z;
            for (size_t i = 0; i < 2; ++i) {
                const Vec3 p{toes[i].x, toes[i].y, f.feet.z + 30};
                gap[i] = game.solids().trace(p, p - Vec3{0, 0, 90}, kContentsSolid | kContentsIkClip, hit) ? toes[i].z - r.toeHeight - hit.position.z : 0;
            }
            if (game.solids().trace(f.feet + Vec3{0, 0, 30}, f.feet - Vec3{0, 0, 60}, kContentsSolid | kContentsIkClip, hit)) ground = hit.position.z;
            double* const feet = feet_[f.kind];
            feet[0] += double(kStep);
            for (const float g : gap)
                if (g < -3) feet[1] += double(kStep);
            if (std::min(gap[0], gap[1]) > 3) feet[2] += double(kStep);
            const float up = std::min(gap[0], gap[1]), down = std::min(gap[0], gap[1]);
            o.high = up > kHand ? o.high + kStep : 0, o.low = down < -kHand ? o.low + kStep : 0;
            if (o.high > 0.5f) {
                if (floats_[key] == 0 && file_) std::fprintf(file_, "FLOATS %.1f, his place %.1f | %s | %s | %s\n", double(up), double(f.feet.z - ground), f.state, key.c_str(), where().c_str());
                floats_[key] += double(kStep);
            }
            if (o.low > 0.5f) {
                if (sinks_[key] == 0 && file_) std::fprintf(file_, "SINKS %.1f | %s | %s | %s\n", double(down), f.state, key.c_str(), where().c_str());
                sinks_[key] += double(kStep);
            }
        }
    }
    // What of him is behind a wall for long, and hands inside himself.
    const int hips = f.model->skeleton.find("hips"), chest = f.model->skeleton.find("spine2");
    if (f.stands && hips >= 0 && chest >= 0) {
        std::string what;
        const Vec3 low = world(hips), top = world(chest);
        TraceHit hit;
        for (const int j : r.watched) {
            const std::string& n = f.model->skeleton.names[size_t(j)];
            if (j == hips || j == chest) continue;
            const Vec3 from = n.find("leg") != std::string::npos || n.find("foot") != std::string::npos ? low : top, to = now[size_t(std::find(r.watched.begin(), r.watched.end(), j) - r.watched.begin())];
            if (game.solids().trace(from, to, kSightContents, hit) && length(to - hit.position) > 3) what = n + " behind a wall";
            if (what.empty() && n.size() > 4 && n.compare(n.size() - 4, 4, "hand") == 0) {
                const Vec3 up = top - low;
                const float t = clampf(dot(to - low, up) / std::max(1.0f, dot(up, up)), 0, 1);
                if (length(to - low - up * t) < 3.5f) what = n + " in his body";
            }
        }
        if (what != o.stuck) o.stuck = what, o.stuckFor = 0;
        o.stuckFor += what.empty() ? 0 : kStep;
        if (o.stuckFor > 2) {
            if (double& s = stuck_[what + " | " + key]; (s += double(kStep)) < double(kStep) * 1.5 && file_) std::fprintf(file_, "STUCK %s | %s | %s | %s\n", what.c_str(), f.state, key.c_str(), where().c_str());
        }
    }
    if (f.talks && r.head >= 0) {
        const Vec3 look = transformVector(place, transformVector((*f.joints)[size_t(r.head)], r.ahead)), to = game.playerEye() - world(r.head);
        const float off = std::acos(clampf(dot(normalize(look), normalize(to)), -1, 1));
        o.away = off > radians(50) ? o.away + kStep : 0;
        if (o.away > 1.5f) {
            if (away_[key] == 0 && file_) std::fprintf(file_, "AWAY %.0f degrees | %s | %s\n", double(off * 180 / kPi), key.c_str(), where().c_str());
            away_[key] += double(kStep);
        }
    }
    o.at[1] = std::move(o.at[0]), o.at[0] = now, o.toes = std::move(toes);
    o.feet = f.feet, o.yaw = f.yaw, o.step = now_;
}

void Gait::step(Game& game) {
    ++now_;
    for (const auto& b : game.bandits()) {
        const Entity* const e = game.world().get(b->entity());
        const CharacterModel* const m = b->model();
        if (!e || !e->present() || !m || b->gone()) continue;
        // bone() gives where a vertex goes; the bind pose leads back to the joint.
        std::vector<JointMatrix> joints(m->model.skeleton.size());
        const Mat4 back = Mat4::rotationZ(-b->yaw()) * Mat4::translation(b->feet() * -1.0f);
        std::vector<JointMatrix> bind;
        modelMatrices(m->model.skeleton, m->model.skeleton.bind, bind);
        for (size_t j = 0; j < joints.size(); ++j) {
            Mat4 to;
            if (!b->bone(int(j), 1, to)) return;
            const Mat4 all = back * to * toMat4(bind[j]);
            for (int row = 0; row < 3; ++row)
                for (int c = 0; c < 4; ++c) joints[j].m[row * 4 + c] = all.m[c * 4 + row];
        }
        Frame f;
        f.kind = m->def, f.model = &m->model, f.joints = &joints, f.feet = b->feet(), f.yaw = b->yaw(), f.clip = b->moves().clip(), f.frame = b->moves().frame(), f.frameBefore = b->moves().previousFrame();
        f.stands = !b->dead() && b->stands() && !b->sitting() && !b->ragdoll().active();
        f.falls = b->dead() && !b->ragdoll().active();
        f.state = stateName(b->state());
        look(game, b->entity(), f);
    }
    if (People* people = game.people())
        for (Person& p : people->all()) {
            if (!people->present(p) || !p.model()) continue;
            Frame f;
            f.kind = "person " + p.model()->def.name, f.model = p.model(), f.joints = &p.joints(), f.feet = p.feet(), f.yaw = p.yaw(), f.clip = p.moves().clip(), f.frame = p.moves().frame(), f.frameBefore = p.moves().previousFrame();
            f.stands = true, f.talks = p.talking() && length(p.feet() - game.playerFeet()) < 200;
            f.state = p.walking() ? "walks" : p.acting() ? "acts" : p.talking() ? "talks" : "is there";
            look(game, p.entity(), f);
        }
}

void Gait::report() const {
    const auto out = file_ ? file_ : stdout;
    for (const auto& [kind, f] : feet_) std::fprintf(out, "FEET %s | %.2f s | a foot in the ground %.2f | both off it %.2f\n", kind.c_str(), f[0], f[1], f[2]);
    for (const auto& [key, s] : sums_)
        std::fprintf(out, "SUM %s | %.1f s, went %.0f, turned %.0f, planted %.1f s, slid %.0f, straight %.0f, own %.0f, clip %.0f, worst %.2f %s\n", key.c_str(), s.seconds, s.gone, s.turned * 180 / double(kPi), s.planted, s.slid, s.straight, s.own, s.clip, s.worst, s.where.c_str());
    for (const auto& [pair, j] : jumps_) std::fprintf(out, "JUMPS %d | %s | %s\n", j.first, pair.c_str(), j.second.c_str());
    for (const auto& [name, list] : {std::pair<const char*, const std::map<std::string, double>*>{"NONE", &none_}, {"FLOAT", &floats_}, {"SINK", &sinks_}, {"LOOKS AWAY", &away_}, {"STUCKS", &stuck_}})
        for (const auto& [key, seconds] : *list) std::fprintf(out, "%s %.1f s | %s\n", name, seconds, key.c_str());
    std::fflush(out);
}

}  // namespace rage::game
