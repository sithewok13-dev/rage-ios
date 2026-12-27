#include "engine/game/play/cloth.h"

#include <algorithm>
#include <cmath>

namespace rage::game {
namespace {

constexpr float kStep = 1.0f / 60;
constexpr int kMostKnots = 240;     // a joint's number is a byte
constexpr int kTightens = 5;        // times per step
constexpr float kShears = 0.06f;    // how firmly a square of cloth stays one; it gives way in that direction
constexpr int kSettles = 45;        // steps before it is seen first
// Guesses. Wind and gravity of the flags in the data are of about the same size where they are to stand in the wind, and
// gravity is much larger where they are to hang.
constexpr float kGravity = 300;     // where nothing is said
constexpr float kWindForce = 12;
constexpr float kDrag = 0.02f;      // of the speed is lost in a step

}  // namespace

ClothShape clothShape(const Field& f, DeclLibrary& decls) {
    ClothShape s;
    const std::string name = lowerName(f.text("clothSystem"));
    const Field* const d = name.empty() ? nullptr : decls.find("cloth", name);
    if (!d) return s;
    const auto count = [&](const char* own, const char* key) { return int(clampf(float(f.number(own, d->number(key, 8))), 2, 64)); };
    const auto wide = [&](const char* own, const char* key, float otherwise) { return clampf(float(f.number(own, d->number(key, otherwise))), 1, 200); };
    s.across = count("widthOverride", "width"), s.rows = count("heightOverride", "height");
    s.acrossStep = wide("hSpacingOverride", "hspacing", 8), s.rowStep = wide("vSpacingOverride", "vspacing", 16);
    if (s.across * s.rows <= kMostKnots) s.material = lowerName(d->text("material"));
    return s;
}

std::string clothMeshName(const ClothShape& s) {
    return "cloth " + std::to_string(s.across) + " " + std::to_string(s.rows) + " " + std::to_string(s.acrossStep) + " " + std::to_string(s.rowStep) + " " + s.material;
}

LoadOptions::ExtraMesh clothMesh(const ClothShape& s) {
    LoadOptions::ExtraMesh x;
    Mesh& m = x.mesh;
    m.name = clothMeshName(s);
    for (int side = 0; side < 2; ++side) {
        const uint32_t first = uint32_t(m.vertices.size());
        const float up = side ? -1.0f : 1.0f;
        for (int r = 0; r < s.rows; ++r)
            for (int c = 0; c < s.across; ++c) {
                Vertex v;
                v.position = {float(r) * s.rowStep, float(c) * s.acrossStep, 0};
                v.normal = {0, 0, up};
                v.tangent = {1, 0, 0, up};
                v.uv = {float(r) / float(s.rows - 1), float(c) / float(s.across - 1)};
                m.vertices.push_back(v);
                VertexSkin k;
                k.joints[0] = uint8_t(r * s.across + c);
                m.skin.push_back(k);
            }
        for (int r = 0; r + 1 < s.rows; ++r)
            for (int c = 0; c + 1 < s.across; ++c) {
                const uint32_t a = first + uint32_t(r * s.across + c), b = a + uint32_t(s.across), quad[6] = {a, b, b + 1, a, b + 1, a + 1};
                for (int i = 0; i < 6; ++i) m.indices.push_back(quad[side ? 5 - i : i]);
            }
    }
    Submesh u;
    u.indexCount = uint32_t(m.indices.size());
    m.submeshes.push_back(u);
    x.materials.push_back(s.material);
    return x;
}

ClothSheet::ClothSheet(const ClothShape& shape, const Field& f, Vec3 levelWind) : shape_(shape) {
    const int lastRow = shape_.rows - 1, lastColumn = shape_.across - 1;
    now_.resize(size_t(shape_.rows * shape_.across)), before_ = speed_ = now_;
    fixed_.resize(now_.size());
    held_.push_back({0, {}, false});  // the first corner is where the entity is, unless that says something else
    for (const Field* a : f.list("attachPoints")) {
        const std::string kind = a->text("clothAnchorType", "ANCHOR_DEFINED");
        Held h;
        h.at = a->vector("point");
        if (!isFinite(h.at)) continue;
        const int row = int(clampf(float(a->number("row")), 0, float(lastRow))), column = int(clampf(float(a->number("col")), 0, float(lastColumn)));
        if (kind == "ANCHOR_CORNER1") h.knot = 0;
        else if (kind == "ANCHOR_CORNER2") h.knot = knot(lastRow, 0);
        else if (kind == "ANCHOR_CORNER3") h.knot = knot(lastRow, lastColumn);
        else if (kind == "ANCHOR_CORNER4") h.knot = knot(0, lastColumn);
        else if (kind == "ANCHOR_MID1") h.knot = knot(lastRow / 2, 0);
        else if (kind == "ANCHOR_MID2") h.knot = knot(lastRow, lastColumn / 2);
        else if (kind == "ANCHOR_MID3") h.knot = knot(lastRow / 2, lastColumn);
        else if (kind == "ANCHOR_MID4") h.knot = knot(0, lastColumn / 2);
        else if (kind == "ANCHOR_DEFINED" || kind == "ANCHOR_TEMP") h.knot = knot(row, column), h.atFirst = kind == "ANCHOR_TEMP";
        else continue;
        const auto same = std::find_if(held_.begin(), held_.end(), [&](const Held& o) { return o.knot == h.knot; });
        if (same != held_.end()) *same = h;
        else held_.push_back(h);
    }
    for (const Held& h : held_) fixed_[h.knot] = !h.atFirst;
    // Some are held farther apart than they are wide. Then they are as wide as that.
    acrossStep_ = shape_.acrossStep, rowStep_ = shape_.rowStep;
    for (const Held& h : held_) {
        const float away = length(h.at - held_[0].at);
        if (h.knot == knot(0, lastColumn)) acrossStep_ = std::max(acrossStep_, away / float(lastColumn));
        if (h.knot == knot(lastRow, 0)) rowStep_ = std::max(rowStep_, away / float(lastRow));
    }
    reach_ = length(held_[0].at) + acrossStep_ * float(lastColumn) + rowStep_ * float(lastRow);

    const std::string balls = f.child("sphereCollision") ? "sphereCollision" : "collisionInfo.collisionSpheres";
    for (const Field* b : f.list(balls)) {
        const Ball ball{b->child("center") ? b->vector("center") : Vec3{float(b->number("x")), float(b->number("y")), float(b->number("z"))}, clampf(float(b->number("radius", b->number("w"))), 0, 1000)};
        if (isFinite(ball.at) && ball.radius > 0 && balls_.size() < 8) balls_.push_back(ball);
    }
    gravity_ = f.boolean("useLocalGravity") ? f.vector("localGravity") : Vec3{0, 0, -kGravity};
    if (!isFinite(gravity_)) gravity_ = {0, 0, -kGravity};
    if (f.boolean("useLocalWind")) {
        const float least = clampf(float(f.number("localWindMinScale", 0.3)), 0, 1);
        for (const Field* g : f.list("localWindList")) gusts_.push_back({g->vector("windDir"), clampf(float(g->number("minScale", double(least))), 0, 1), clampf(float(g->number("time", 2)), 0.5f, 60)});
        if (gusts_.empty()) gusts_.push_back({f.vector("localWind"), least, 2});
    } else {
        gusts_.push_back({levelWind, 0.2f, 2});
    }
    for (Gust& g : gusts_)
        if (!isFinite(g.wind)) g.wind = {};
    phase_ = std::fmod(std::fabs(held_[0].at.x + held_[0].at.y) * 0.37f + float(held_.size()), 6.0f);
}

// 7100 s is a whole number of times 20 pi: there all waves of so many tenths per second begin again together.
Vec3 ClothSheet::windAt(double seconds) const {
    float all = 0;
    for (const Gust& g : gusts_) all += g.seconds;
    float t = float(std::fmod(seconds + double(phase_), double(all)));
    size_t i = 0;
    while (i + 1 < gusts_.size() && t >= gusts_[i].seconds) t -= gusts_[i++].seconds;
    const Gust &g = gusts_[i], &last = gusts_[(i + gusts_.size() - 1) % gusts_.size()];
    const float w = float(std::fmod(seconds, 7100)) + phase_;
    const float blows = 0.5f + 0.3f * std::sin(w * 1.3f) + 0.2f * std::sin(w * 3.1f + 1);
    return lerp(last.wind, g.wind, clampf(t / 0.4f, 0, 1)) * (g.least + (1 - g.least) * blows);
}

// Spread out from what holds it.
void ClothSheet::hang(const Place& place) {
    const auto find = [&](size_t k) -> const Held* {
        const auto it = std::find_if(held_.begin(), held_.end(), [&](const Held& h) { return h.knot == k; });
        return it == held_.end() ? nullptr : &*it;
    };
    const Vec3 corner = held_[0].at;
    const Held *fourth = find(knot(0, shape_.across - 1)), *second = find(knot(shape_.rows - 1, 0));
    const Held* first = second;
    float rows = float(shape_.rows - 1);
    for (const Held& h : held_)
        if (h.atFirst && h.knot >= size_t(shape_.across)) first = &h, rows = float(h.knot / size_t(shape_.across));
    Vec3 column{0, 0, -acrossStep_}, row;
    if (fourth) column = (fourth->at - corner) * (1 / float(shape_.across - 1));
    if (first) row = (first->at - corner) * (1 / rows);
    else row = normalize(cross(cross(column, normalize(gravity_ + gusts_[0].wind, {0, 0, -1})), column), std::fabs(column.x) > std::fabs(column.y) ? Vec3{0, 1, 0} : Vec3{1, 0, 0}) * rowStep_;
    if (!fourth && second) {
        // Hangs from the edge between the two.
        const Vec3 along = normalize(row, {1, 0, 0}), down{0, 0, -1};
        column = normalize(down - along * dot(down, along), {0, 1, 0}) * acrossStep_;
    }
    for (int r = 0; r < shape_.rows; ++r)
        for (int c = 0; c < shape_.across; ++c) now_[knot(r, c)] = place.of(corner + row * float(r) + column * float(c));
    before_ = now_;
    std::fill(speed_.begin(), speed_.end(), Vec3{});
}

void ClothSheet::step(const Place& place, const std::vector<Ball>& balls, double seconds, int steps) {
    // What carries it may have been put somewhere else.
    if (!settled_ || lengthSq(now_[0] - place.of(held_[0].at)) > 100 * 100) {
        hang(place);
        for (int i = 0; i < kSettles; ++i) move(place, balls, seconds - double(kSettles - i) * double(kStep), kStep);
        settled_ = true;
    }
    move(place, balls, seconds, kStep * float(steps));
}

void ClothSheet::tighten(size_t a, size_t b, float wanted, float part) {
    const float wa = fixed_[a] ? 0.0f : 1.0f, wb = fixed_[b] ? 0.0f : 1.0f;
    const Vec3 d = now_[b] - now_[a];
    const float is = length(d);
    if (wa + wb == 0 || is < 1e-4f) return;
    const Vec3 by = d * (part * (is - wanted) / (is * (wa + wb)));
    now_[a] += by * wa, now_[b] -= by * wb;
}

Vec3 ClothSheet::normalAt(const std::vector<Vec3>& p, int r, int c) const {
    const Vec3 x = p[knot(std::min(r + 1, shape_.rows - 1), c)] - p[knot(std::max(r - 1, 0), c)];
    const Vec3 y = p[knot(r, std::min(c + 1, shape_.across - 1))] - p[knot(r, std::max(c - 1, 0))];
    return normalize(cross(x, y), {0, 0, 1});
}

void ClothSheet::move(const Place& place, const std::vector<Ball>& balls, double seconds, float dt) {
    before_ = now_;
    const Vec3 wind = windAt(seconds) * kWindForce;
    const float blows = length(wind), t = float(std::fmod(seconds, 7100)) * 6 + phase_;
    for (int r = 0; r < shape_.rows; ++r)
        for (int c = 0; c < shape_.across; ++c) {
            const size_t k = knot(r, c);
            if (fixed_[k]) continue;
            // It only pushes against the sheet. Eddies run along that, away from the pole.
            const Vec3 n = normalAt(before_, r, c);
            const float push = dot(n, wind) + blows * 0.45f * std::sin(t - float(r) * 0.9f + float(c) * 0.5f);
            speed_[k] = speed_[k] * (1 - kDrag * dt * 60) + (gravity_ + n * push + wind * 0.25f) * dt;
            now_[k] += speed_[k] * dt;
        }
    for (const Held& h : held_)
        if (!h.atFirst) now_[h.knot] = place.of(h.at);
    const float diagonal = std::sqrt(acrossStep_ * acrossStep_ + rowStep_ * rowStep_);
    for (int n = 0; n < kTightens; ++n)
        for (int r = 0; r < shape_.rows; ++r)
            for (int c = 0; c < shape_.across; ++c) {
                const size_t k = knot(r, c);
                if (c > 0) tighten(k - 1, k, acrossStep_);
                if (r > 0) tighten(k - size_t(shape_.across), k, rowStep_);
                if (r > 0 && c > 0) tighten(k - size_t(shape_.across) - 1, k, diagonal, kShears);
            }
    touched_ = false;
    const auto keepOut = [&](const Ball& b, bool counts) {
        for (size_t k = 0; k < now_.size(); ++k) {
            const Vec3 d = now_[k] - b.at;
            if (fixed_[k] || lengthSq(d) >= b.radius * b.radius) continue;
            now_[k] = b.at + normalize(d, {0, 0, 1}) * b.radius;
            touched_ |= counts;
        }
    };
    for (const Ball& b : balls_) keepOut({place.of(b.at), b.radius}, false);
    for (const Ball& b : balls) keepOut(b, true);
    // No faster than anything that is thrown about, or a jerk at one end would run on for ever.
    for (size_t k = 0; k < now_.size(); ++k) {
        speed_[k] = (now_[k] - before_[k]) * (1 / dt);
        if (const float fast = length(speed_[k]); fast > 900) speed_[k] = speed_[k] * (900 / fast);
    }
}

void ClothSheet::pose(float ahead, std::vector<PaletteMatrix>& out) const {
    std::vector<Vec3> p(now_.size());
    for (size_t k = 0; k < p.size(); ++k) p[k] = lerp(before_[k], now_[k], ahead);
    out.resize(p.size());
    for (int r = 0; r < shape_.rows; ++r)
        for (int c = 0; c < shape_.across; ++c) {
            const size_t k = knot(r, c);
            const Vec3 z = normalAt(p, r, c), along = p[knot(std::min(r + 1, shape_.rows - 1), c)] - p[knot(std::max(r - 1, 0), c)];
            const Vec3 x = normalize(along - z * dot(along, z), {1, 0, 0}), y = cross(z, x);
            const Vec3 from{float(r) * shape_.rowStep, float(c) * shape_.acrossStep, 0}, to = p[k] - (x * from.x + y * from.y);
            const float m[12] = {x.x, y.x, z.x, to.x, x.y, y.y, z.y, to.y, x.z, y.z, z.z, to.z};
            std::copy(m, m + 12, out[k].m);
        }
}

}  // namespace rage::game
