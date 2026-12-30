// How well the player can make out what lies there to be taken or used, or whoever is after them: each of them alone, from
// where one would come to it, in pictures with and without it. For two builds, or two sets of options, with made_out.py.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "engine/game/play/bandit.h"
#include "engine/game/play/game.h"
#include "engine/render/preview/software_renderer.h"

namespace rage::game {

class MadeOut {
public:
    static constexpr int kWide = 640, kHigh = 360;
    using Look = std::function<Image(const GameView&, ViewMode)>;  // without what the player holds

    MadeOut(Game& game, Look look) : g_(game), look_(std::move(look)) {}

    // Brings in all that the level has at any time: of all its layers, what was taken, and what is only shown later. The next
    // steps show it.
    void everything() {
        World& w = g_.world();
        for (const Entity& e : w.entities())
            if (e.present()) now_.insert(e.id);
        std::set<std::string> layers;
        for (const Entity& e : w.entities()) layers.insert(e.layers.begin(), e.layers.end());
        w.changeLayers({}, {layers.begin(), layers.end()});
        for (EntityId id = 0; const Entity* const e = w.get(id); ++id) {
            const bool foe = e->className.rfind("idAI2", 0) == 0;
            if (!foe && !isItem(*e)) continue;
            if (!foe && w.canBringBack(id)) w.bringBack(id);
            w.setHidden(id, false);
        }
    }

    // `places`: from where to look at each, a file. The first run finds them and writes it, the next ones read it, so that
    // both see the same. Pictures go to the folder `out`.
    void run(const std::string& name, const std::string& places, const std::string& out, bool foes) {
        foes_ = foes;
        const bool known = read(places);
        FILE* const file = known ? nullptr : std::fopen(places.c_str(), "w");
        const std::vector<EntityId> all = wanted();
        int seen = 0, blind = 0;
        for (const EntityId id : all) {
            Entity* const e = g_.world().get(id);
            if (!e || !e->present() || e->name.empty() || e->name.find(' ') != std::string::npos) continue;
            std::vector<GameView>& from = from_[e->name];
            if (!known) {
                from = find(*e);
                for (const GameView& v : from)
                    if (file) std::fprintf(file, "%s %.3f %.3f %.3f %.5f %.5f\n", e->name.c_str(), double(v.eye.x), double(v.eye.y), double(v.eye.z), double(v.yaw), double(v.pitch));
            }
            blind += from.empty();
            if (from.empty()) why(name, *e);
            for (size_t i = 0; i < from.size(); ++i, ++seen) measure(name, *e, from[i], int(i), out);
        }
        if (file) std::fclose(file);
        std::printf("MADE OUT %s: %zu there, looked %d times, %d with no place to see them from\n", name.c_str(), all.size(), seen, blind);
    }

private:
    static constexpr size_t kAll = size_t(kWide) * kHigh;
    static constexpr int kRound = 8;  // pixels around a thing that count as what is behind it

    bool read(const std::string& places) {
        FILE* const f = std::fopen(places.c_str(), "r");
        if (!f) return false;
        char name[256];
        for (GameView v = g_.view(); std::fscanf(f, "%255s %f %f %f %f %f", name, &v.eye.x, &v.eye.y, &v.eye.z, &v.yaw, &v.pitch) == 6;) from_[name].push_back(v);
        std::fclose(f);
        return !from_.empty();
    }

    static bool isItem(const Entity& e) {
        for (const char* const c : {"idProp_Loot", "idProp_Boost", "idProp_OnlineBoost", "idProp_VehicleAmmo", "idProp_VehicleAmmoRecharger", "idProp_VehicleHealthRecharger", "idProp_VehicleQuickUseRecharger", "idProp_VehicleQuadDamage", "idProp_BreakableLoot"})
            if (e.className == c) return true;
        return !e.fields.text("inventoryDecl").empty() || !e.fields.text("scriptObject.s_InventoryItem").empty();
    }

    std::vector<EntityId> wanted() {
        std::vector<EntityId> all;
        if (foes_) {
            for (const auto& b : g_.bandits())
                if (!b->dead()) all.push_back(b->entity());
            return all;
        }
        for (const Entity& e : g_.world().entities())
            if (e.present() && e.className.rfind("idAI", 0) != 0 && (isItem(e) || g_.world().promptOf(e))) all.push_back(e.id);
        return all;
    }

    // Which pixels show it. Without light, so that it counts however dark it is.
    int cover(Entity& e, const GameView& v) {
        if (!g_.driving()) g_.placePlayer(v.eye - Vec3{0, 0, 62}, v.yaw);
        covered_.assign(kAll, 0);
        int n = 0;
        for (const ViewMode m : {ViewMode::Normals, ViewMode::Albedo}) {
            if (n >= least()) break;  // what lies flat on something may differ from it only in colour
            const Image with = look_(v, m), without = lookWithout(e, v, m);
            for (size_t i = 0; i < kAll; ++i)
                if (!covered_[i] && apart(&with.rgba[i * 4], &without.rgba[i * 4]) * 3 > 4) covered_[i] = 1, ++n;
        }
        return n;
    }
    int least() const { return foes_ ? 25 : 60; }
    Image lookWithout(Entity& e, const GameView& v, ViewMode m) {
        const bool was = e.hidden;
        e.hidden = true;
        Image image = look_(v, m);
        e.hidden = was;
        return image;
    }
    static double apart(const uint8_t* a, const uint8_t* b) { return (std::abs(a[0] - b[0]) + std::abs(a[1] - b[1]) + std::abs(a[2] - b[2])) / 3.0; }
    static double grey(const uint8_t* c) { return 0.299 * c[0] + 0.587 * c[1] + 0.114 * c[2]; }

    // Things from two and a half metres, foes from 10 and from 30; of the first open sides that from which most of it shows.
    std::vector<GameView> find(Entity& e) {
        std::vector<GameView> all;
        const Vec3 middle = e.origin + Vec3{0, 0, foes_ ? 45.0f : 6.0f};
        for (const float far : foes_ ? std::vector<float>{394, 1181} : std::vector<float>{95}) {
            int tried = 0, most = least() - 1;
            GameView best;
            for (int d = 0; d < 16 && tried < 4; ++d) {
                const float yaw = float(d * 5 % 16) * kPi / 8;
                GameView v = g_.view();
                v.eye = middle + Vec3{std::cos(yaw), std::sin(yaw), 0} * far;
                TraceHit hit;
                // From where one would stand.
                if (g_.solids().trace(v.eye + Vec3{0, 0, 40}, v.eye - Vec3{0, 0, foes_ ? 300.0f : 110.0f}, kContentsSolid, hit)) v.eye.z = hit.position.z + 62;
                else if (foes_) continue;
                else v.eye.z += 30;
                const Vec3 to = middle - v.eye;
                if (g_.solids().trace(v.eye, middle - to * (20 / length(to)), kContentsSolid, hit)) continue;
                v.yaw = std::atan2(to.y, to.x), v.pitch = std::atan2(to.z, std::hypot(to.x, to.y));
                ++tried;
                if (const int n = cover(e, v); n > most) most = n, best = v;
            }
            if (most >= least()) all.push_back(best);
        }
        return all;
    }

    // One that cannot be seen from there: from anywhere closer, standing or crouching? If not, what is in between?
    void why(const std::string& name, Entity& e) {
        const Vec3 middle = e.origin + Vec3{0, 0, foes_ ? 45.0f : 6.0f};
        int open = 0, most = 0;
        float at = 0;
        std::map<std::string, int> between;
        for (const float far : {30.0f, 50.0f, 75.0f, 95.0f, 140.0f})
            for (int d = 0; d < 16; ++d)
                for (const float tall : {62.0f, 34.0f}) {
                    const float yaw = float(d) * kPi / 8;
                    GameView v = g_.view();
                    const Vec3 over = middle + Vec3{std::cos(yaw), std::sin(yaw), 0} * far;
                    TraceHit hit;
                    EntityId in = kNoEntity;
                    if (!g_.solids().trace(over + Vec3{0, 0, 40}, over - Vec3{0, 0, 130}, kContentsSolid, hit)) continue;
                    v.eye = hit.position + Vec3{0, 0, tall};
                    const Vec3 to = middle - v.eye;
                    if (g_.solids().trace(v.eye, middle - to * std::min(0.9f, 12 / length(to)), kContentsSolid, hit, &in)) {
                        const Entity* const by = g_.world().get(in);
                        ++between[by ? by->name : "the level"];
                        continue;
                    }
                    ++open;
                    if (most >= 25) continue;
                    v.yaw = std::atan2(to.y, to.x), v.pitch = std::atan2(to.z, std::hypot(to.x, to.y));
                    if (const int n = cover(e, v); n > most) most = n, at = far;
                }
        std::string what = "the level";
        for (const auto& [n, k] : between)
            if (k > between[what]) what = n;
        TraceHit hit;
        const bool lid = g_.solids().trace(middle, middle + Vec3{0, 0, 60}, kContentsSolid, hit);
        const Entity* const on = g_.world().get(e.bindParent);
        std::printf("NOT MADE OUT %s %s %s %s %s open %d pixels %d from %.0f, between %s%s%s at %.0f %.0f %.0f\n", name.c_str(), e.name.c_str(), e.className.c_str(), e.fields.text("inventoryDecl", "-").c_str(), now_.count(e.id) ? "now" : "later", open, most, double(at), open ? "-" : what.c_str(),
                    lid ? ", covered" : "", on ? (", on " + on->name).c_str() : "", double(e.origin.x), double(e.origin.y), double(e.origin.z));
    }

    void measure(const std::string& name, Entity& e, const GameView& v, int number, const std::string& out) {
        const int n = cover(e, v);
        look_(v, ViewMode::Shaded);  // brings the textures
        const Image with = look_(v, ViewMode::Shaded), without = lookWithout(e, v, ViewMode::Shaded);
        int x0 = kWide, y0 = kHigh, x1 = -1, y1 = -1;
        for (int y = 0; y < kHigh; ++y)
            for (int x = 0; x < kWide; ++x)
                if (covers(x, y)) x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = std::max(y1, y);
        double own = 0, stands = 0, around = 0, against = 0, ring = 0;
        std::array<double, 3> behind{};
        for (int y = std::max(0, y0 - kRound); y <= std::min(kHigh - 1, y1 + kRound); ++y)
            for (int x = std::max(0, x0 - kRound); x <= std::min(kWide - 1, x1 + kRound); ++x) {
                const uint8_t* const c = &with.rgba[size_t(y * kWide + x) * 4];
                if (covers(x, y)) own += grey(c), stands += apart(c, &without.rgba[size_t(y * kWide + x) * 4]);
                else if (beside(x, y)) {
                    ++ring, around += grey(c);
                    for (size_t k = 0; k < 3; ++k) behind[k] += c[k];
                }
            }
        for (size_t i = 0; i < kAll && ring > 0; ++i)
            for (size_t k = 0; k < 3 && covered_[i]; ++k) against += std::abs(with.rgba[i * 4 + k] - behind[k] / ring) / 3;
        const double pixels = std::max(1, n);
        std::string what = e.fields.text("inventoryDecl");
        if (what.empty()) what = isItem(e) ? "item" : foes_ ? "foe" : "used";
        // own, around: how bright it is and what is beside it. against: how far its pixels are from the mean of that. stands:
        // how far they are from the picture without it. All of 255.
        std::printf("MADE OUT %s %s %d %s %s pixels %d own %.2f around %.2f against %.2f stands %.2f at %.0f %.0f %.0f\n", name.c_str(), e.name.c_str(), number, e.className.c_str(), what.c_str(), n, own / pixels, around / std::max(1.0, ring), against / pixels, stands / pixels,
                    double(e.origin.x), double(e.origin.y), double(e.origin.z));
        if (!n) return;
        const int half = std::max({60, (x1 - x0) * 3 / 4, (y1 - y0) * 3 / 4}), cx = (x0 + x1) / 2, cy = (y0 + y1) / 2;
        const int left = std::max(0, cx - half), top = std::max(0, cy - half), right = std::min(kWide, cx + half), low = std::min(kHigh, cy + half);
        Image crop;
        crop.width = uint32_t(right - left), crop.height = uint32_t(low - top), crop.rgba.resize(size_t(crop.width) * crop.height * 4);
        for (int y = top; y < low; ++y) std::copy_n(&with.rgba[size_t(y * kWide + left) * 4], size_t(crop.width) * 4, &crop.rgba[size_t(y - top) * crop.width * 4]);
        writePng(out + "/" + name + "_" + e.name + "_" + std::to_string(number) + ".png", crop);
    }

    bool covers(int x, int y) const { return x >= 0 && y >= 0 && x < kWide && y < kHigh && covered_[size_t(y * kWide + x)]; }
    bool beside(int x, int y) const {
        for (int dy = -kRound; dy <= kRound; dy += 2)
            for (int dx = -kRound; dx <= kRound; dx += 2)
                if (covers(x + dx, y + dy)) return true;
        return false;
    }

    Game& g_;
    Look look_;
    bool foes_ = false;
    std::set<EntityId> now_;  // there before everything()
    std::vector<uint8_t> covered_;
    std::map<std::string, std::vector<GameView>> from_;
};

}  // namespace rage::game
