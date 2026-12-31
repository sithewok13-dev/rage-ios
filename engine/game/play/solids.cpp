#include "engine/game/vehicle/vehicle_spec.h"
#include "engine/game/play/solids.h"

#include <algorithm>
#include <cfloat>
#include <future>
#include <map>

#include "engine/formats/level.h"
#include "engine/formats/resources.h"
#include "engine/game/play/static_solids.h"
#include "engine/game/world/entities.h"

namespace rage::game {
namespace {

constexpr uint32_t kStopsPlayer = kContentsSolid | kContentsPlayerClip;
constexpr uint32_t kStopsCharacter = kContentsSolid | kContentsMonsterClip;

// Triangles of the polygons whose contents have a bit of `wanted` and none of `unwanted`.
void build(const BcmModel& model, uint32_t wanted, uint32_t unwanted, TriangleBvh& out) {
    std::vector<Vec3> vertices;
    std::vector<uint32_t> indices, moved;
    for (const BcmChunk& c : model.chunks) {
        moved.assign(c.vertices.size(), UINT32_MAX);
        for (const BcmPolygon& p : c.polygons) {
            const uint32_t contents = c.materials[p.material].contents;
            if (!(contents & wanted) || contents & unwanted || p.numEdges < 3) continue;
            uint32_t v[3] = {};
            for (unsigned k = 0; k < p.numEdges; ++k) {
                uint32_t& m = moved[c.polygonVertex(p, k)];
                if (m == UINT32_MAX) {
                    const BcmVertex& q = c.vertices[c.polygonVertex(p, k)];
                    m = uint32_t(vertices.size());
                    vertices.push_back({q.x, q.y, q.z});
                }
                if (k == 0) v[0] = m;
                else {
                    v[1] = v[2], v[2] = m;
                    if (k >= 2) indices.insert(indices.end(), v, v + 3);
                }
            }
        }
    }
    out.build(std::move(vertices), std::move(indices));
}

// Whether both choose the same of the polygons, or of the brushes.
template <class Part> bool chooseSame(const BcmModel& model, std::vector<Part> BcmChunk::*parts, uint32_t a, uint32_t b) {
    for (const BcmChunk& c : model.chunks)
        for (const Part& p : c.*parts)
            if (p.material < c.materials.size() && !(c.materials[p.material].contents & a) != !(c.materials[p.material].contents & b)) return false;
    return true;
}

// Boxes that cover what a mesh really takes up: one round a balcony would fill the hall below it as well.
constexpr size_t kMostBoxes = 256;
struct Pieces {
    std::vector<Vec3> points;
    std::vector<uint32_t> ends;  // of each piece, in `points`
};
// False as soon as there are too many.
bool coverPieces(const Pieces& pieces, float cell, std::vector<Aabb>& out) {
    Aabb box;
    for (const Vec3& v : pieces.points) box.add(v);
    if (!box.valid()) return true;
    const Vec3 size = box.max - box.min;
    const int axis = size.x >= size.y && size.x >= size.z ? 0 : size.y >= size.z ? 1 : 2;
    if (!(size[axis] > cell)) return out.push_back(box), out.size() <= kMostBoxes;
    const float middle = (box.min[axis] + box.max[axis]) / 2;
    const size_t first = out.size();
    size_t second = first;
    for (int side = 0; side < 2; ++side) {
        Pieces half;
        half.points.reserve(pieces.points.size()), half.ends.reserve(pieces.ends.size());
        uint32_t from = 0;
        for (const uint32_t end : pieces.ends) {
            const size_t start = half.points.size();
            for (uint32_t i = from; i < end; ++i) {
                const Vec3 a = pieces.points[i], b = pieces.points[i + 1 < end ? i + 1 : from];
                const float da = side ? a[axis] - middle : middle - a[axis], db = side ? b[axis] - middle : middle - b[axis];
                if (da >= 0) half.points.push_back(a);
                if ((da > 0 && db < 0) || (da < 0 && db > 0)) {
                    Vec3 c = a + (b - a) * (da / (da - db));
                    c[axis] = middle;
                    half.points.push_back(c);
                }
            }
            if (half.points.size() - start >= 3) half.ends.push_back(uint32_t(half.points.size()));
            else half.points.resize(start);
            from = end;
        }
        if (side) second = out.size();
        if (!coverPieces(half, cell, out)) return false;
    }
    // A straight wall needs no more than one.
    if (second != first + 1 || out.size() != second + 1) return true;
    const auto room = [](const Aabb& b) { return (b.max.x - b.min.x + 1) * (b.max.y - b.min.y + 1) * (b.max.z - b.min.z + 1); };
    if (room(box) > 1.1f * (room(out[first]) + room(out[second]))) return true;
    out.resize(first), out.push_back(box);
    return true;
}

std::vector<Aabb> cover(const TriangleBvh& mesh) {
    // Nobody passes through what is that small, unless it is flat: the frame of a door.
    if (const Vec3 half = mesh.bounds().extent(); std::max(half.x, half.y) <= 80 && std::min(half.x, half.y) > 24) return {mesh.bounds()};
    Pieces pieces;
    for (uint32_t i = 0; i < mesh.triangleCount(); ++i) {
        Vec3 v[3];
        mesh.triangle(i, v);
        pieces.points.insert(pieces.points.end(), v, v + 3), pieces.ends.push_back(uint32_t(pieces.points.size()));
    }
    std::vector<Aabb> out;
    for (float cell = 64; cell < 4000; cell *= 1.5f)
        if (out.clear(), coverPieces(pieces, cell, out)) return out;
    return {mesh.bounds()};
}

Aabb capsuleBox(const Capsule& c, Vec3 feet, float reach) {
    const float r = c.radius + reach;
    return {feet + Vec3{-r, -r, -reach}, feet + Vec3{r, r, std::max(2 * c.radius, c.height) + reach}};
}

Aabb toWorld(const Aabb& b, Vec3 origin, const Axis& axis) {
    if (!b.valid()) return b;
    const Vec3 c = b.center(), e = b.extent();
    Vec3 r;
    for (int i = 0; i < 3; ++i) r[i] = std::fabs(axis.x[i]) * e.x + std::fabs(axis.y[i]) * e.y + std::fabs(axis.z[i]) * e.z;
    const Vec3 m = origin + axis.toWorld(c);
    return {m - r, m + r};
}

// Boxes round the surfaces that can be climbed.
std::vector<Aabb> ladderBoxes(const BcmModel& model) {
    std::vector<Aabb> found;
    for (const BcmChunk& c : model.chunks)
        for (const BcmPolygon& p : c.polygons) {
            if (!(c.materials[p.material].surfaceFlags & kSurfaceLadder) || p.numEdges < 3) continue;
            Aabb box;
            for (unsigned k = 0; k < p.numEdges; ++k) {
                const BcmVertex& v = c.vertices[c.polygonVertex(p, k)];
                box.add(Aabb{{v.x, v.y, v.z}, {v.x, v.y, v.z}});
            }
            // Its sides come one by one, and more than once when it reaches into several chunks.
            for (size_t i = 0; i < found.size();) {
                if (!found[i].overlaps(Aabb{box.min - Vec3{1, 1, 1}, box.max + Vec3{1, 1, 1}})) {
                    ++i;
                    continue;
                }
                box.add(found[i]);
                found.erase(found.begin() + std::ptrdiff_t(i));
                i = 0;
            }
            found.push_back(box);
        }
    found.erase(std::remove_if(found.begin(), found.end(), [](const Aabb& b) { return !(b.max.z - b.min.z > 40); }), found.end());
    return found;
}

}  // namespace

void SolidWorld::build(BcmModel model) {
    model_ = std::move(model);
    game::build(model_, kContentsSolid, 0, solid_);
    game::build(model_, kContentsPlayerClip, kContentsSolid, playerClip_);
    game::build(model_, kContentsMonsterClip, kContentsSolid, characterClip_);
    game::build(model_, kContentsVehicleClip, kContentsSolid, vehicleClip_);
    ladders_.clear();
    for (const Aabb& b : ladderBoxes(model_))
        if (Ladder l{b, {}, {}}; findEnds(l)) ladders_.push_back(l);
}

bool SolidWorld::insideClip(Mover m, Vec3 feet) const {
    constexpr int kWays = 8;
    constexpr float kFar = 4000;
    for (int i = 0; i < kWays; ++i) {
        const float a = (float(i) + 0.3f) * 2 * kPi / kWays;  // not along the walls, which mostly run straight
        const Vec3 way{std::cos(a), std::sin(a), 0};
        RayHit hit;
        if (!clip(m).raycast(feet + Vec3{0, 0, 40}, way, kFar, &hit) || dot(hit.normal, way) <= 0) return false;
    }
    return true;
}

// One steps onto it from the open side and over its last rung to the nearest floor. The clip around the upper end is no
// matter: it keeps people from falling down there, and climbing leads through it.
bool SolidWorld::findEnds(Ladder& l) const {
    const Capsule c{16, 74};
    const auto stands = [&](Vec3 p, Vec3& feet) {
        TraceHit hit;
        if (!traceSegment(model_, p + Vec3{0, 0, 40}, p - Vec3{0, 0, 70}, kStopsPlayer, hit) || hit.normal.z < 0.7f) return false;
        feet = hit.position + Vec3{0, 0, 1};
        // Deep inside of a block nothing touches; but the next face overhead is then one seen from within.
        for (const uint32_t what : {uint32_t(kContentsSolid), uint32_t(kContentsPlayerClip)})
            if (traceSegment(model_, feet + Vec3{0, 0, 40}, feet + Vec3{0, 0, 3000}, what, hit) && hit.normal.z > 0) return false;
        Contact k;
        return !deepestContact(solid_, c, feet, 3, k) && !deepestContact(playerClip_, c, feet, 3, k);
    };
    const auto nearest = [&](float z, Vec3 along, float closest, float farthest, Vec3& feet) {
        const Vec3 m = l.box.center(), half = l.box.extent();
        for (float far = closest; far <= farthest; far += 8)
            for (int i = 0; i < 16; ++i) {
                // First along the box's own axes.
                const float a = float(i % 4) * kPi / 2 + float(i / 4 == 0 ? 0 : i / 4 == 1 ? 2 : i / 4 == 2 ? 1 : 3) * kPi / 8;
                const Vec3 d{std::cos(a), std::sin(a), 0};
                if (dot(d, along) < -0.1f) continue;
                if (stands({m.x + d.x * (half.x + far), m.y + d.y * (half.y + far), z}, feet)) return true;
            }
        return false;
    };
    // A flat one is climbed from in front or from behind, and not from beside it: from where the floor above is across from.
    const Vec3 half = l.box.extent();
    const int thin = half.x < half.y ? 0 : 1;
    if (half[thin] * 2 < half[1 - thin]) {
        float least = 1e30f;
        Vec3 foot, landing;
        for (const float side : {1.0f, -1.0f}) {
            Vec3 d, f, t;
            d[thin] = side;
            bool below = false;
            for (float far = 18; far <= 60 && !below; far += 8) below = stands({l.box.center().x + d.x * (half.x + far), l.box.center().y + d.y * (half.y + far), l.box.min.z}, f);
            if (!below || !nearest(l.box.max.z, d * -1.0f, 18, 220, t)) continue;
            const Vec3 across = t - l.box.center();
            if (const float far = std::hypot(across.x, across.y); far < least) least = far, foot = f, landing = t;
        }
        if (least < 1e30f) return l.foot = foot, l.landing = landing, true;
    }
    if (!nearest(l.box.min.z, {}, 18, 60, l.foot)) return false;
    Vec3 on = l.box.center() - l.foot;
    on.z = 0;
    l.floorAbove = nearest(l.box.max.z, normalize(on), 18, 220, l.landing);
    if (!l.floorAbove) l.landing = {l.foot.x, l.foot.y, l.box.max.z};
    return true;
}

bool loadSolidWorld(const GameData& game, const std::string& map, SolidWorld& out, std::string& error, const std::string& entities) {
    std::vector<uint8_t> bytes, stream;
    BcmModel model;
    if (!game.readFile(worldCollisionPath(map), bytes, error) || !parseBcm(bytes.data(), bytes.size(), model, error)) return false;
    if (model.external) {
        if (!game.readFile(worldCollisionStreamPath(map), stream, error)) return false;
        model.chunks.resize(model.chunkInfo.size());
        for (size_t i = 0; i < model.chunks.size(); ++i) {
            const BcmChunkInfo& info = model.chunkInfo[i];
            if (info.offset > stream.size() || info.size > stream.size() - info.offset ||
                !parseBcmChunk(stream.data() + info.offset, info.size, true, model.chunks[i], error))
                model.chunks[i] = BcmChunk();
        }
    }
    if (!entities.empty()) {
        // What a script hides, or something else of the level, has to stay a thing of its own.
        std::string script, ignored;
        if (game.readFile("maps/" + map + ".script", bytes, ignored)) script.assign(bytes.begin(), bytes.end());
        out.within = addStatics(model, entities, [&](const std::string& name, BcmModel& m) {
            const GameData::Hit hit = game.find("cm", name);
            return hit && game.read(hit, bytes, ignored) && parseBcm(bytes.data(), bytes.size(), m, ignored);
        }, script);
    }
    out.build(std::move(model));
    if (out.empty()) error = map + ": the level has nothing to stand on";
    return !out.empty();
}

std::shared_ptr<const SolidShape> makeShape(BcmModel model) {
    auto shape = std::make_shared<SolidShape>();
    shape->model = std::move(model);
    constexpr uint32_t kAny = kStopsPlayer | kStopsCharacter | kContentsShotClip;
    build(shape->model, kAny, 0, shape->mesh);
    for (const BcmChunk& c : shape->model.chunks)
        for (const BcmBrush& b : c.brushes)
            if (b.material < c.materials.size() && c.materials[b.material].contents & kContentsPathObstacle)
                shape->avoid.push_back({{float(b.min[0]), float(b.min[1]), float(b.min[2])}, {float(b.max[0]), float(b.max[1]), float(b.max[2])}});
    if (shape->mesh.empty()) return shape->avoid.empty() ? nullptr : shape;
    shape->ladders = ladderBoxes(shape->model);
    const auto fill = [&shape = *shape](Mover m) {
        const uint32_t stops = m == Mover::Player ? kStopsPlayer : kStopsCharacter;
        std::unique_ptr<TriangleBvh> own;  // most have none: the same stops everything
        if (!chooseSame(shape.model, &BcmChunk::polygons, stops, kAny)) own = std::make_unique<TriangleBvh>(), build(shape.model, stops, 0, *own);
        const TriangleBvh& mesh = own ? *own : shape.mesh;
        std::vector<Aabb>& parts = shape.parts[size_t(m)];
        for (const BcmChunk& c : shape.model.chunks)
            for (const BcmBrush& b : c.brushes)
                if (b.material < c.materials.size() && c.materials[b.material].contents & stops)
                    parts.push_back({{float(b.min[0]), float(b.min[1]), float(b.min[2])}, {float(b.max[0]), float(b.max[1]), float(b.max[2])}});
        if (mesh.empty()) parts.clear();
        else if (parts.empty() || parts.size() > 256) parts = cover(mesh);
        if (own && own->triangleCount() != shape.mesh.triangleCount()) shape.only[size_t(m)] = std::move(own);
    };
    const bool same = chooseSame(shape->model, &BcmChunk::polygons, kStopsPlayer, kAny) && chooseSame(shape->model, &BcmChunk::polygons, kStopsCharacter, kAny) &&
                      chooseSame(shape->model, &BcmChunk::brushes, kStopsPlayer, kStopsCharacter);
    // The inside of a whole hospital takes a tenth of a second for each.
    std::future<void> other;
    if (!same && shape->mesh.triangleCount() > 20000) other = std::async(std::launch::async, fill, Mover::Character);
    fill(Mover::Player);
    if (other.valid()) other.get();
    else if (same) shape->parts[size_t(Mover::Character)] = shape->parts[size_t(Mover::Player)];
    else fill(Mover::Character);
    return shape;
}

std::shared_ptr<const SolidShape> scaledShape(const SolidShape& shape, Vec3 scale) {
    for (int i = 0; i < 3; ++i)
        if (!(scale[i] > 0.001f) || !(scale[i] < 1000)) return nullptr;
    BcmModel m = shape.model;
    scaleModel(m, {scale.x, scale.y, scale.z});
    return makeShape(std::move(m));
}

std::shared_ptr<const SolidShape> boxShape(const Aabb& box, uint32_t surfaceType) {
    for (int i = 0; i < 3; ++i)
        if (!(box.max[i] > box.min[i]) || !(std::fabs(box.min[i]) < 32000) || !(std::fabs(box.max[i]) < 32000)) return nullptr;
    static const uint16_t faces[6][4] = {{0, 4, 6, 2}, {1, 3, 7, 5}, {0, 1, 5, 4}, {2, 6, 7, 3}, {0, 2, 3, 1}, {4, 5, 7, 6}};
    BcmModel m;
    BcmChunk& c = m.chunks.emplace_back();
    BcmMaterial solid;
    solid.contents = kContentsSolid, solid.surfaceType = surfaceType;
    c.materials.push_back(solid);
    for (int i = 0; i < 8; ++i) c.vertices.push_back({i & 1 ? box.max.x : box.min.x, i & 2 ? box.max.y : box.min.y, i & 4 ? box.max.z : box.min.z});
    BcmPolygon p{};
    p.numEdges = 4;
    BcmBrush b{};
    for (int i = 0; i < 3; ++i) {
        p.min[i] = b.min[i] = int16_t(std::floor(box.min[i])), p.max[i] = b.max[i] = int16_t(std::ceil(box.max[i]));
        c.bounds.min[i] = box.min[i], c.bounds.max[i] = box.max[i];
    }
    BcmNode leaf;
    for (const auto& f : faces) {
        p.firstEdge = uint16_t(c.edgeRefs.size());
        for (int k = 0; k < 4; ++k) c.edgeRefs.push_back(uint16_t(c.edges.size())), c.edges.push_back({{f[k], f[(k + 1) % 4]}});
        c.refs.push_back(uint16_t(c.polygons.size()));
        c.polygons.push_back(p);
    }
    leaf.numPolygons = uint16_t(c.polygons.size());
    c.nodes.push_back(leaf);
    c.brushes.push_back(b);
    m.bounds = c.bounds;
    m.chunkInfo.push_back({c.bounds, 0, 0});
    return makeShape(std::move(m));
}

ShapeSource shapesFromGame(const GameData& game) {
    return [&game](const std::string& name) -> std::shared_ptr<const SolidShape> {
        std::vector<uint8_t> bytes;
        std::string error;
        BcmModel model;
        const GameData::Hit hit = game.find("cm", name);
        if (!hit || !game.read(hit, bytes, error) || !parseBcm(bytes.data(), bytes.size(), model, error)) return nullptr;
        return makeShape(std::move(model));
    };
}

void LevelSolids::place(Item& i, const Entity& e) {
    i.of = e.origin, i.ofAxis = e.axis;
    i.origin = e.origin + e.axis.toWorld(i.offset), i.axis = e.axis * i.turn;
    lay(i);
}

void LevelSolids::lay(Item& i) {
    i.box = toWorld(i.shape->mesh.bounds(), i.origin, i.axis);
    i.ladders.clear(), i.seeksEnds = i.solid && !i.shape->ladders.empty();
    if (!i.blocksPaths) return;
    for (const Mover m : {Mover::Player, Mover::Character}) {
        std::vector<Aabb>& parts = i.parts[size_t(m)];
        parts.clear();
        if (i.solid)
            for (const Aabb& part : i.shape->parts[size_t(m)]) parts.push_back(toWorld(part, i.origin, i.axis));
        else if (m == Mover::Character && i.shape->avoid.empty()) parts.push_back(i.box);  // whatever it is made of
        else if (m == Mover::Character)
            for (const Aabb& part : i.shape->avoid) parts.push_back(toWorld(part, i.origin, i.axis));
    }
}

namespace {

// The same for anything that lies there, whatever it is, so more has to be right: from above it is mostly a slope that one can walk up, from the floor to no
// more than a man's height.
bool isLowRamp(const SolidShape& shape, Vec3 origin, const Axis& axis, const Aabb& box) {
    constexpr int kEach = 7;
    constexpr float kLowest = 30, kHighest = 100, kNarrowest = 45, kFoot = 22;
    const Vec3 size = box.max - box.min;
    if (size.z < kLowest || size.z > kHighest || std::min(size.x, size.y) < kNarrowest) return false;
    int slopes = 0, hits = 0;
    float least = box.max.z;
    for (int x = 0; x < kEach; ++x)
        for (int y = 0; y < kEach; ++y) {
            const Vec3 from{box.min.x + size.x * (float(x) + 0.5f) / kEach, box.min.y + size.y * (float(y) + 0.5f) / kEach, box.max.z + 4};
            RayHit hit;
            if (!shape.stops(Mover::Player).raycast(axis.toLocal(from - origin), axis.toLocal({0, 0, -1}), size.z + 8, &hit)) continue;
            const float up = std::fabs(axis.toWorld(hit.normal).z);
            ++hits, slopes += up > 0.7f && up < 0.985f;
            least = std::min(least, from.z - hit.distance);
        }
    return hits * 4 >= kEach * kEach * 3 && slopes * 5 >= hits * 3 && least < box.min.z + kFoot;
}

// Planks up to a wall and the like: from above one mostly comes upon a slope that can be walked on.
bool isRamp(const SolidShape& shape, const Axis& axis) {
    constexpr int kSamples = 8;
    constexpr float kLeast = 48, kRises = 24, kLevel = 0.985f, kSteep = 0.6f;
    const Aabb box = toWorld(shape.mesh.bounds(), {}, axis);
    const Vec3 size = box.max - box.min;
    if (shape.mesh.empty() || size.x < kLeast || size.y < kLeast || size.z < kRises) return false;
    int slopes = 0;
    for (int x = 0; x < kSamples; ++x)
        for (int y = 0; y < kSamples; ++y) {
            const Vec3 from{box.min.x + size.x * (float(x) + 0.5f) / kSamples, box.min.y + size.y * (float(y) + 0.5f) / kSamples, box.max.z + 1};
            RayHit hit;
            if (!shape.stops(Mover::Player).raycast(axis.toLocal(from), axis.toLocal({0, 0, -1}), size.z + 2, &hit)) continue;
            const float up = std::fabs(axis.toWorld(hit.normal).z);
            slopes += up > kSteep && up < kLevel;
        }
    return 2 * slopes > kSamples * kSamples;
}
}  // namespace

void LevelSolids::collect(const World& level, const ShapeSource& shapes) {
    items_.clear(), stands_.clear(), standing_.clear();
    listed_ = false;
    std::map<std::string, std::shared_ptr<const SolidShape>> known;
    constexpr float kOverRamp = 14;
    std::vector<Aabb> ramps;
    const auto onFloor = [&](const Aabb& box) {
        const Vec3 above{box.center().x, box.center().y, box.min.z + 24};
        return world_.solid().raycast(above, {0, 0, -1}, 60);
    };
    for (const Entity& e : level.entities()) {
        const bool door = e.className == "idDoor_Parametric", mover = e.className == "idMover";
        const bool obstacle = e.className == "idAASObstacle";  // only for path finding
        // Those that are entities are not in the level's own shape. So is a board that leans somewhere: one walks up it.
        const bool ramp = e.className == "idDynamicEntity" && e.axis.z.z > 0.7f && e.axis.z.z < 0.97f;
        const bool still = e.className == "idStaticEntity" || ramp;
        const bool breaks = e.className == "idProp_Breakable" || e.className == "idBreakable" || e.className == "idDamageableEntity";
        if (breaks && e.active && e.target && e.fields.text("clipModelInfo.type") != "CLIPMODEL_NONE") {
            // Not what cannot be seen. Of those that fall to pieces only crates: the rest are doors and walls that a script brings down.
            const std::string model = lowerName(e.fields.text("renderModelInfo.model"));
            if (model.empty() || (e.className != "idDamageableEntity" && model.size() > 6 && model.compare(model.size() - 6, 6, ".break") == 0)) continue;
            Item i;
            i.entity = e.id, i.blocksPaths = true;
            // "surfaceonly/wood"
            const std::string over = lowerName(e.fields.text("clipModelInfo.overrideClipMaterial")), kind = over.substr(over.rfind('/') + 1);
            uint32_t surface = 0;
            for (uint32_t n = 1; n < kSurfaceTypes && !surface; ++n)
                if (kind == surfaceName(n)) surface = n;
            i.shape = boxShape(e.target->bounds({}, Axis()), surface);
            if (i.shape) place(i, e), items_.push_back(std::move(i));
            continue;
        }
        if (still && world_.within.count(e.name)) continue;
        if (!door && !mover && !obstacle && !still && e.className != "idDynamicEntity" && e.className != "idTowerTurret") continue;
        if (!e.fields.boolean("solid", true) || e.fields.text("clipModelInfo.type") == "CLIPMODEL_NONE") continue;
        std::string name = e.fields.text("clipModelInfo.clipModelName");
        if (name.empty()) name = door ? doorLeaf(e) : e.fields.text("renderModelInfo.model");
        if (name.empty()) continue;
        // As large as it is drawn. Where the model lies far from its own origin that also is another place.
        const Vec3 scale = e.fields.vector("renderModelInfo.scale", {1, 1, 1});
        const bool scaled = lengthSq(scale - Vec3{1, 1, 1}) > 1e-6f;
        auto [it, fresh] = known.try_emplace(name);
        if (fresh) it->second = shapes(name);
        if (scaled && it->second) {
            const std::shared_ptr<const SolidShape> whole = it->second;
            std::tie(it, fresh) = known.try_emplace(name + " " + std::to_string(scale.x) + " " + std::to_string(scale.y) + " " + std::to_string(scale.z));
            if (fresh && !(it->second = scaledShape(*whole, scale))) it->second = whole;
        }
        if (!it->second || (it->second->mesh.empty() && !(obstacle && !it->second->avoid.empty()))) continue;
        Item i;
        i.entity = e.id;
        i.shape = it->second;
        const bool ground = still || (e.className == "idDynamicEntity" && isRamp(*i.shape, e.axis));
        i.blocksPaths = !door && !ground;  // characters open doors, and the ways go around what always stands there
        i.solid = !obstacle;
        i.moves = mover, i.still = ground, i.door = door;
        i.pushes = mover && !e.fields.boolean("noPush", true);
        i.crushes = !e.fields.text("crushDamage").empty();
        place(i, e);
        if (!door && !obstacle && !still && isLowRamp(*i.shape, i.origin, i.axis, i.box) && onFloor(i.box)) {
            ramps.push_back(i.box);
            if (!ground) i.deck = true, i.blocksPaths = false;
        }
        items_.push_back(std::move(i));
    }
    // And the rubble that a ramp was laid over.
    for (Item& i : items_)
        for (const Aabb& r : ramps)
            if (i.blocksPaths && i.solid && i.box.max.z < r.max.z + kOverRamp && i.box.min.x > r.min.x - kOverRamp * 2 && i.box.min.y > r.min.y - kOverRamp * 2 && i.box.max.x < r.max.x + kOverRamp * 2 && i.box.max.y < r.max.y + kOverRamp * 2 && i.box.max.z > r.min.z)
                i.deck = true, i.blocksPaths = false;
    follow(level);
}

void LevelSolids::stay(EntityId entity) {
    constexpr float kBroad = 64;
    for (Item& i : items_)
        if (i.entity == entity && !i.piece && !i.deck && !i.shape->mesh.empty() && std::min(i.box.max.x - i.box.min.x, i.box.max.y - i.box.min.y) > kBroad) i.stays = true, listed_ = false;
}

bool LevelSolids::stays(EntityId entity) const {
    return std::any_of(items_.begin(), items_.end(), [&](const Item& i) { return i.entity == entity && i.stays; });
}

std::vector<EntityId> LevelSolids::leftStanding(const World& level) const {
    std::vector<EntityId> out;
    for (const Item& i : items_) {
        if (i.piece || i.entity < 0 || size_t(i.entity) >= level.entities().size()) continue;
        const Entity* const e = &level.entities()[size_t(i.entity)];
        if (!e->present() || e->className != "idDynamicEntity" || !e->fields.boolean("flags.hide")) continue;
        uint32_t stops = 0;
        for (const BcmChunk& c : i.shape->model.chunks)
            for (const BcmMaterial& m : c.materials) stops |= m.contents;
        if ((stops & kContentsPlayerClip) && !(stops & (kContentsSolid | kContentsOpaque | kContentsShotClip))) out.push_back(e->id);
    }
    return out;
}

size_t LevelSolids::addPiece(EntityId entity, std::shared_ptr<const SolidShape> shape, bool blocksPaths) {
    Item i;
    i.entity = entity, i.shape = std::move(shape), i.blocksPaths = blocksPaths, i.piece = i.door = true;
    items_.push_back(std::move(i));
    return items_.size() - 1;
}

void LevelSolids::movePiece(size_t piece, Vec3 origin, const Axis& axis) {
    if (piece >= items_.size() || !items_[piece].piece) return;
    Item& i = items_[piece];
    if (i.box.valid() && lengthSq(i.origin - origin) == 0 && lengthSq(i.axis.x - axis.x) + lengthSq(i.axis.z - axis.z) == 0) return;
    i.origin = origin, i.axis = axis, i.changed = true;
    lay(i);
}

void LevelSolids::add(const World& level, EntityId entity, std::shared_ptr<const SolidShape> shape, Vec3 at, const Axis& turn) {
    if (!shape || shape->mesh.empty() || entity < 0 || size_t(entity) >= level.entities().size()) return;
    Item i;
    i.entity = entity, i.shape = std::move(shape), i.offset = at, i.turn = turn;
    i.door = level.entities()[size_t(entity)].className.compare(0, 6, "idDoor") == 0;
    place(i, level.entities()[size_t(entity)]);
    items_.push_back(std::move(i));
    follow(level);
}

void LevelSolids::walkedOn(const World& level, EntityId platform) {
    for (Item& i : items_) i.deck |= i.entity == platform || level.entities()[size_t(i.entity)].bindParent == platform;
    listed_ = false;
}

void LevelSolids::follow(const World& level) {
    bool changed = false;
    appeared_ = false;
    for (Item& i : items_) {
        const Entity& e = level.entities()[size_t(i.entity)];
        const bool here = e.present() && !e.passable && !(e.logic && e.logic->passable());
        changed |= i.present != here;
        appeared_ |= here && !i.present;
        i.moved = false;
        i.present = here;
        if (!i.present) continue;
        if (i.piece) {
            changed |= std::exchange(i.changed, false);  // movePiece() has been there
        } else if (lengthSq(e.origin - i.of) > 0 || lengthSq(e.axis.x - i.ofAxis.x) + lengthSq(e.axis.z - i.ofAxis.z) > 0) {
            i.moved = true, i.oldOrigin = i.origin, i.oldAxis = i.axis;
            place(i, e);
            changed = true;
        } else if (i.seeksEnds) {
            i.seeksEnds = false;
            changed = true;
            for (const Aabb& b : i.shape->ladders)
                if (Ladder l{toWorld(b, i.origin, i.axis), {}, {}}; l.box.max.z - l.box.min.z > 40 && world_.findEnds(l)) i.ladders.push_back(l);
        }
    }
    for (Item& i : items_)
        if (i.deck) changed |= std::exchange(i.rests, !i.moved) == i.moved;
    if (!changed && listed_) return;
    listed_ = true;
    for (std::vector<Aabb>& o : obstacles_) o.clear();
    walls_.clear();
    ladders_ = world_.ladders();
    std::vector<EntityId> stands;
    for (const Item& i : items_)
        if (i.present && (i.still || i.rests || i.stays) && i.solid) stands.push_back(i.entity);
    if (stands != stands_) {
        stands_ = std::move(stands), ++standingChanges_;
        standing_.clear();
        for (const Item& i : items_)
            if (i.present && (i.still || i.rests || i.stays) && i.solid) standing_.push_back({i.shape, i.origin, i.axis, i.box});
    }
    for (const Item& i : items_) {
        if (!i.present) continue;
        ladders_.insert(ladders_.end(), i.ladders.begin(), i.ladders.end());
        if (!i.blocksPaths) continue;
        for (const Mover m : {Mover::Player, Mover::Character}) obstacles_[size_t(m)].insert(obstacles_[size_t(m)].end(), i.parts[size_t(m)].begin(), i.parts[size_t(m)].end());
        if (!i.moves) walls_.insert(walls_.end(), i.parts[size_t(Mover::Player)].begin(), i.parts[size_t(Mover::Player)].end());
    }
}

namespace {

// Calls fn(contact) for whatever of a placed shape is within `reach` of the capsule.
template <class Fn>
void nearPlaced(const TriangleBvh& mesh, Vec3 origin, const Axis& axis, const Capsule& c, Vec3 feet, float reach, Fn&& fn) {
    const float r = c.radius + reach;
    const Vec3 p = feet + Vec3{0, 0, c.radius}, q = feet + Vec3{0, 0, std::max(c.radius, c.height - c.radius)};
    const Vec3 lp = axis.toLocal(p - origin), lq = axis.toLocal(q - origin);
    Aabb box;
    box.add(lp - Vec3{r, r, r}), box.add(lp + Vec3{r, r, r}), box.add(lq - Vec3{r, r, r}), box.add(lq + Vec3{r, r, r});
    mesh.query(box, [&](uint32_t i) {
        Vec3 v[3], s, t;
        mesh.triangle(i, v);
        const float d2 = closestSegmentTriangle(lp, lq, v[0], v[1], v[2], s, t);
        if (d2 >= r * r) return;
        Vec3 face = normalize(cross(v[1] - v[0], v[2] - v[0]));
        if (dot(face, (lp + lq) * 0.5f - v[0]) < 0) face = -face;
        const float d = std::sqrt(d2);
        Contact k;
        k.faceNormal = axis.toWorld(face);
        k.normal = d > 1e-5f * c.radius ? axis.toWorld((s - t) * (1.0f / d)) : k.faceNormal;
        k.depth = c.radius - d;
        fn(k);
    });
}

}  // namespace

bool LevelSolids::carried(Mover mover, const Capsule& c, Vec3 feet, Vec3& to) const {
    constexpr float kUnder = 3, kLeap = 60;  // what goes further than this in one step was put there
    for (const Item& i : items_) {
        if (!i.moved || !i.solid) continue;
        const Vec3 local = i.oldAxis.toLocal(feet - i.oldOrigin);
        const Vec3 there = i.origin + i.axis.toWorld(local);
        if (lengthSq(there - feet) > kLeap * kLeap) continue;
        Aabb was = toWorld(i.shape->mesh.bounds(), i.oldOrigin, i.oldAxis);
        if (!was.overlaps(capsuleBox(c, feet, kUnder))) continue;
        bool on = false;
        nearPlaced(i.shape->stops(mover), i.oldOrigin, i.oldAxis, c, feet, kUnder, [&](const Contact& k) { on |= k.normal.z > 0.6f; });
        if (on) return to = there, true;
    }
    return false;
}

bool LevelSolids::pushed(Mover mover, const Capsule& c, Vec3 feet, EntityId self, Vec3& to, EntityId* pressed) const {
    constexpr float kLeap = 60;  // as above
    const float slack = 0.02f * c.radius;
    const Item* above = nullptr;
    for (const Item& i : items_) {
        if (!i.moved || !i.pushes || !i.present || !i.solid || !i.box.overlaps(capsuleBox(c, feet, 0))) continue;
        float in = 0, was = 0, down = 0;
        nearPlaced(i.shape->stops(mover), i.origin, i.axis, c, feet, 0, [&](const Contact& k) {
            if (k.depth > in) in = k.depth, down = -k.normal.z;
        });
        if (in <= slack) continue;
        nearPlaced(i.shape->stops(mover), i.oldOrigin, i.oldAxis, c, feet, 0, [&](const Contact& k) { was = std::max(was, k.depth); });
        if (in <= was) continue;  // it goes away from him
        const Vec3 there = i.origin + i.axis.toWorld(i.oldAxis.toLocal(feet - i.oldOrigin));
        if (lengthSq(there - feet) > kLeap * kLeap) continue;
        // Whoever had room below would have gone there by now.
        if (pressed && down > 0.7f && there.z < feet.z && in > 0.5f * c.radius) *pressed = i.entity;
        // Not into a wall, or through the floor. Where he is in something already it may stay so, but not get worse.
        Contact k;
        const Query q(*this, mover, self);
        const float before = q.deepest(c, feet, slack, k) ? k.depth : slack;
        if (q.deepest(c, there, std::max(before, 0.1f * c.radius), k)) {
            if (down > 0.7f && there.z < feet.z && !i.crushes) above = &i;
            continue;
        }
        return to = there, true;
    }
    return above && besideOf(*above, mover, c, feet, self, to);
}

// For whoever is under a lift that comes down: it would press him through the floor, and out of the level.
bool LevelSolids::besideOf(const Item& i, Mover mover, const Capsule& c, Vec3 feet, EntityId self, Vec3& to) const {
    constexpr int kTurns = 16;
    const Query q(*this, mover, self);
    const Capsule thin{0.3f * c.radius, c.height};
    for (float away = 0.5f * c.radius; away <= 12 * c.radius; away += 0.5f * c.radius)
        for (int n = 0; n < kTurns; ++n) {
            const float a = 2 * kPi * float(n) / kTurns;
            const Vec3 at = feet + Vec3{std::cos(a) * away, std::sin(a) * away, 0.03f * c.radius};
            const bool clear = at.x + c.radius < i.box.min.x || at.x - c.radius > i.box.max.x || at.y + c.radius < i.box.min.y || at.y - c.radius > i.box.max.y;
            Contact k;
            if (!clear || q.deepest(c, at, 0.05f * c.radius, k) || !q.support(thin, at, 0.3f * c.radius, 0.7f)) continue;
            if (!walled(mover, c, feet, at)) return to = at, true;
        }
    return false;
}

// Whether a wall of the level is between two places: on the other side of it he may fall out of the level.
bool LevelSolids::walled(Mover mover, const Capsule& c, Vec3 a, Vec3 b) const {
    const auto wall = [&](float h) {
        TraceHit hit;
        return traceSegment(world_.model(), a + Vec3{0, 0, h}, b + Vec3{0, 0, h}, uint32_t(kContentsSolid) | (mover == Mover::Player ? uint32_t(kContentsPlayerClip) : 0u), hit);
    };
    return wall(0.5f * c.height) || wall(0.85f * c.height);
}

bool LevelSolids::freePlace(Mover mover, const Capsule& c, Vec3 feet, EntityId self, Vec3& to, bool* stuck) const {
    constexpr int kTurns = 16;
    const Query q(*this, mover, self, true, false);
    // Not half over an edge, from where he would slip off.
    const Capsule thin{0.3f * c.radius, c.height};
    Contact k;
    const bool in = q.deepest(c, feet, 0.25f * c.radius, k);
    if (stuck) *stuck = in;
    if (!in) return false;
    // What is below the middle of him: with the edge of a foot he may stand on the rim of a gate, and that goes on behind it.
    const EntityId on = under(thin, feet);
    bool found = false;
    for (float away = 0.25f * c.radius; away <= 3 * c.radius; away += 0.25f * c.radius)
        for (int i = 0; i < kTurns; ++i) {
            const float a = 2 * kPi * float(i) / kTurns;
            const Vec3 at = feet + Vec3{std::cos(a) * away, std::sin(a) * away, 0.03f * c.radius};
            if (q.deepest(c, at, 0.05f * c.radius, k) || !q.support(thin, at, 0.3f * c.radius, 0.7f)) continue;
            if (walled(mover, c, feet, at)) continue;
            const bool same = under(thin, at) == on;
            if (!same && found) continue;
            to = at, found = true;
            if (same) return true;
        }
    return found;
}

bool LevelSolids::Query::deepest(const Capsule& c, Vec3 feet, float tolerance, Contact& out) const {
    bool found = deepestContact(s_.world_.solid(), c, feet, tolerance, out);
    Contact k;
    auto take = [&](const Contact& n) {
        if (n.depth > tolerance && (!found || n.depth > out.depth)) out = n, found = true;
    };
    if (clips_ && deepestContact(s_.world_.clip(mover_), c, feet, tolerance, k)) take(k);
    const Aabb box = capsuleBox(c, feet, 0);
    for (const Item& i : s_.items_)
        if (i.present && i.solid && i.box.overlaps(box)) nearPlaced(i.shape->stops(mover_), i.origin, i.axis, c, feet, 0, take);
    for (const Body& b : s_.bodies) {
        if (!bodies_ || b.entity == self_ || feet.z > b.feet.z + b.height || feet.z + c.height < b.feet.z) continue;
        const Vec3 d{feet.x - b.feet.x, feet.y - b.feet.y, 0};
        const float l = length(d);
        k.normal = k.faceNormal = l > 0.01f ? d * (1 / l) : Vec3{1, 0, 0};
        k.depth = c.radius + b.radius - l;
        take(k);
    }
    return found;
}

bool LevelSolids::Query::support(const Capsule& c, Vec3 feet, float reach, float minZ) const { return supportBut(c, feet, reach, minZ, true); }

bool LevelSolids::Query::jutsOut(const Capsule& c, Vec3 feet, float reach, float minZ) const { return !supportBut(c, feet, reach, minZ, false); }

// Without `sides` a door that goes on far above his feet does not hold him. One that lies flat does.
bool LevelSolids::Query::supportBut(const Capsule& c, Vec3 feet, float reach, float minZ, bool sides) const {
    if (hasWalkableSupport(s_.world_.solid(), c, feet, reach, minZ) ||
        (clips_ && hasWalkableSupport(s_.world_.clip(mover_), c, feet, reach, minZ)))
        return true;
    const Aabb box = capsuleBox(c, feet, reach);
    bool found = false;
    for (const Item& i : s_.items_)
        if (!found && i.present && i.solid && (sides || !i.door || i.box.max.z < feet.z + 0.5f * c.height) && i.box.overlaps(box))
            nearPlaced(i.shape->stops(mover_), i.origin, i.axis, c, feet, reach,
                       [&](const Contact& k) { found |= k.faceNormal.z >= minZ && k.normal.z > 0.1f; });
    return found;
}

EntityId LevelSolids::filledBy(Mover mover, const Capsule& c, Vec3 feet) const {
    for (const Item& i : items_) {
        if (i.moved || !i.moves || !i.present || !i.solid || !i.box.overlaps(capsuleBox(c, feet, 0))) continue;
        float in = 0;
        nearPlaced(i.shape->stops(mover), i.origin, i.axis, c, feet, 0, [&](const Contact& k) { in = std::max(in, k.depth); });
        if (in > 0.5f * c.radius) return i.entity;
    }
    return kNoEntity;
}

Aabb LevelSolids::boxOf(EntityId entity) const {
    for (const Item& i : items_)
        if (i.entity == entity && i.solid) return i.box;
    return {};
}

LevelSolids::Standing LevelSolids::askew(EntityId entity, bool straight) const {
    for (const Item& i : items_)
        if (i.entity == entity && i.solid && i.present && i.shape && (straight || std::min(std::fabs(i.axis.x.x), std::fabs(i.axis.x.y)) > 0.1f)) return {i.shape, i.origin, i.axis, i.box};
    return {};
}

bool LevelSolids::holds(const Aabb& thing, const Aabb& part) {
    const Vec3 lo = part.min - thing.min, hi = thing.max - part.max;
    return !(std::min({lo.x, lo.y, lo.z, hi.x, hi.y, hi.z}) < -1);
}

void LevelSolids::boxesOf(EntityId entity, std::vector<Aabb>& add) const {
    for (const Item& i : items_)
        if (i.entity == entity && i.present && i.solid && i.box.valid()) add.push_back(i.box);
}

EntityId LevelSolids::ownerOf(const Aabb& box) const {
    EntityId best = kNoEntity;
    float least = FLT_MAX;
    for (const Item& i : items_) {
        if (box.min.x - i.box.min.x < -1 || i.box.max.x - box.max.x < -1) continue;  // nearly all of them
        if (!i.present || !i.solid || i.entity == kNoEntity || !i.box.valid() || !holds(i.box, box)) continue;
        const Vec3 lo = box.min - i.box.min, hi = i.box.max - box.max;
        if (const float spare = length(lo) + length(hi); spare < least) least = spare, best = i.entity;
    }
    return best;
}

EntityId LevelSolids::under(const Capsule& c, Vec3 feet) const {
    const Aabb box = capsuleBox(c, feet, 4);
    for (const Item& i : items_) {
        if (!i.present || !i.solid || !i.box.overlaps(box)) continue;
        bool found = false;
        nearPlaced(i.shape->stops(Mover::Player), i.origin, i.axis, c, feet, 4, [&](const Contact& k) { found |= k.faceNormal.z >= 0.6f && k.normal.z > 0.6f; });
        if (found) return i.entity;
    }
    return kNoEntity;
}

bool LevelSolids::trace(Vec3 a, Vec3 b, uint32_t contents, TraceHit& hit, EntityId* entity) const {
    if (entity) *entity = kNoEntity;
    bool found = traceSegment(world_.model(), a, b, contents, hit);
    Aabb box;
    box.add(a), box.add(b);
    for (const Item& i : items_)
        if (traceItem(i, a, b, box, contents, found, hit)) {
            found = true;
            if (entity) *entity = i.entity;
        }
    return found;
}

// Whether the segment hits it, and before what was found so far.
bool LevelSolids::traceItem(const Item& i, Vec3 a, Vec3 b, const Aabb& box, uint32_t contents, bool found, TraceHit& hit) {
    if (!i.present || !i.solid || !i.box.overlaps(box)) return false;
    TraceHit h;
    if (!traceSegment(i.shape->model, i.axis.toLocal(a - i.origin), i.axis.toLocal(b - i.origin), contents, h, found ? hit.fraction : 1)) return false;
    h.position = a + (b - a) * h.fraction;
    h.normal = i.axis.toWorld(h.normal);
    hit = h;
    return true;
}

void LevelSolids::around(const Aabb& box, Around& out) const {
    out.box = box;
    out.solid.gather(world_.solid(), box);
    gather(world_.model(), box, kContentsSolid | kContentsMonsterClip, out.polygons);
}

void LevelSolids::things(const Aabb& box, std::vector<uint32_t>& out) const {
    out.clear();
    for (size_t i = 0; i < items_.size(); ++i)
        if (items_[i].present && items_[i].solid && items_[i].box.overlaps(box)) out.push_back(uint32_t(i));
}

bool LevelSolids::deepest(const Around& level, const std::vector<uint32_t>& things, const Capsule& c, Vec3 feet, float tolerance, Contact& out) const {
    bool found = deepestContact(level.solid, c, feet, tolerance, out);
    if (things.empty()) return found;
    const Aabb box = capsuleBox(c, feet, 0);
    for (const uint32_t n : things)
        if (const Item& i = items_[n]; i.box.overlaps(box))
            nearPlaced(i.shape->stops(Mover::Character), i.origin, i.axis, c, feet, 0, [&](const Contact& k) {
                if (k.depth > tolerance && (!found || k.depth > out.depth)) out = k, found = true;
            });
    return found;
}

bool LevelSolids::trace(const Around& level, const std::vector<uint32_t>& things, Vec3 a, Vec3 b, uint32_t contents, TraceHit& hit) const {
    bool found = traceSegment(level.polygons, a, b, contents, hit);
    if (things.empty()) return found;
    Aabb box;
    box.add(a), box.add(b);
    for (const uint32_t n : things) found |= traceItem(items_[n], a, b, box, contents, found, hit);
    return found;
}

bool LevelSolids::lifts(Vec3 middle, Vec3& by) const {
    constexpr float kBelow = 90, kLeap = 60;
    constexpr uint32_t kHolds = kContentsSolid | kContentsVehicleClip;
    TraceHit hit;
    for (const Item& i : items_) {
        if (!i.moved || !i.present || !i.solid) continue;
        const Vec3 local = i.oldAxis.toLocal(middle - i.oldOrigin), moved = i.origin + i.axis.toWorld(local) - middle;
        if (lengthSq(moved) > kLeap * kLeap || !toWorld(i.shape->mesh.bounds(), i.oldOrigin, i.oldAxis).overlaps({middle - Vec3{1, 1, kBelow}, middle + Vec3{1, 1, 1}})) continue;
        if (!traceSegment(i.shape->model, local, i.oldAxis.toLocal(middle - Vec3{0, 0, kBelow} - i.oldOrigin), kHolds, hit)) continue;
        const Vec3 at = i.oldOrigin + i.oldAxis.toWorld(hit.position), n = i.oldAxis.toWorld(hit.normal);
        // Unless it stands on the ground above that.
        if (n.z < 0.6f || traceSegment(world_.model(), middle, at + Vec3{0, 0, 2}, kHolds, hit)) continue;
        return by = moved, true;
    }
    return false;
}

void LevelSolids::near(Vec3 at, float distance, std::vector<VehicleGround::Placed>& out) const {
    const Aabb around{at - Vec3{distance, distance, distance}, at + Vec3{distance, distance, distance}};
    out.clear();
    for (const Item& i : items_)
        if (i.present && i.solid && i.box.overlaps(around)) out.push_back({&i.shape->mesh, i.origin, i.axis, i.box});
}

bool LevelSolids::between(Vec3 a, Vec3 b, const std::function<bool(EntityId)>& which) const {
    Aabb box;
    box.add(a), box.add(b);
    for (const Item& i : items_) {
        TraceHit h;
        if (i.present && i.solid && i.box.overlaps(box) && which(i.entity) && traceSegment(i.shape->model, i.axis.toLocal(a - i.origin), i.axis.toLocal(b - i.origin), kContentsSolid | kContentsPlayerClip, h)) return true;
    }
    return false;
}

bool LevelSolids::shootsPast(Vec3 a, Vec3 b) const { return !blocked(a, b, kShotContents); }

bool LevelSolids::sees(Vec3 a, Vec3 b) const { return !blocked(a, b, kSightContents); }

bool LevelSolids::blocked(Vec3 a, Vec3 b, uint32_t contents) const {
    if (!lineOfSight(world_.model(), a, b, contents)) return true;
    Aabb box;
    box.add(a), box.add(b);
    for (const Item& i : items_)
        if (i.present && i.solid && i.box.overlaps(box) && !lineOfSight(i.shape->model, i.axis.toLocal(a - i.origin), i.axis.toLocal(b - i.origin), contents)) return true;
    return false;
}

}  // namespace rage::game
