#include "engine/game/play/solids.h"

#include <map>

#include "engine/formats/level.h"
#include "engine/formats/resources.h"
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

}  // namespace

void SolidWorld::build(BcmModel model) {
    model_ = std::move(model);
    game::build(model_, kContentsSolid, 0, solid_);
    game::build(model_, kContentsPlayerClip, kContentsSolid, playerClip_);
    game::build(model_, kContentsMonsterClip, kContentsSolid, characterClip_);
    game::build(model_, kContentsVehicleClip, kContentsSolid, vehicleClip_);
    findLadders();
}

void SolidWorld::findLadders() {
    std::vector<Aabb> found;
    for (const BcmChunk& c : model_.chunks)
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
    ladders_.clear();
    for (const Aabb& b : found)
        if (Ladder l{b, {}, {}}; b.max.z - b.min.z > 40 && findEnds(l)) ladders_.push_back(l);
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
    if (!nearest(l.box.min.z, {}, 18, 60, l.foot)) return false;
    Vec3 on = l.box.center() - l.foot;
    on.z = 0;
    return nearest(l.box.max.z, normalize(on), 18, 220, l.landing);
}

bool loadSolidWorld(const GameData& game, const std::string& map, SolidWorld& out, std::string& error) {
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
    out.build(std::move(model));
    if (out.empty()) error = map + ": the level has nothing to stand on";
    return !out.empty();
}

std::shared_ptr<const SolidShape> makeShape(BcmModel model) {
    auto shape = std::make_shared<SolidShape>();
    shape->model = std::move(model);
    build(shape->model, kStopsPlayer | kStopsCharacter | kContentsShotClip, 0, shape->mesh);
    for (const BcmChunk& c : shape->model.chunks)
        for (const BcmBrush& b : c.brushes)
            if (b.material < c.materials.size() && c.materials[b.material].contents & kContentsPathObstacle)
                shape->avoid.push_back({{float(b.min[0]), float(b.min[1]), float(b.min[2])}, {float(b.max[0]), float(b.max[1]), float(b.max[2])}});
    if (shape->mesh.empty()) return shape->avoid.empty() ? nullptr : shape;
    for (const Mover m : {Mover::Player, Mover::Character}) {
        const uint32_t stops = m == Mover::Player ? kStopsPlayer : kStopsCharacter;
        auto own = std::make_unique<TriangleBvh>();
        build(shape->model, stops, 0, *own);
        std::vector<Aabb>& parts = shape->parts[size_t(m)];
        for (const BcmChunk& c : shape->model.chunks)
            for (const BcmBrush& b : c.brushes)
                if (b.material < c.materials.size() && c.materials[b.material].contents & stops)
                    parts.push_back({{float(b.min[0]), float(b.min[1]), float(b.min[2])}, {float(b.max[0]), float(b.max[1]), float(b.max[2])}});
        if (own->empty()) parts.clear();
        else if (parts.empty() || parts.size() > 32) parts.assign(1, own->bounds());
        if (own->triangleCount() != shape->mesh.triangleCount()) shape->only[size_t(m)] = std::move(own);
    }
    return shape;
}

std::shared_ptr<const SolidShape> scaledShape(const SolidShape& shape, Vec3 scale) {
    for (int i = 0; i < 3; ++i)
        if (!(scale[i] > 0.001f) || !(scale[i] < 1000)) return nullptr;
    BcmModel m = shape.model;
    const auto bounds = [&](BcmBounds& b) {
        for (int i = 0; i < 3; ++i) b.min[i] *= scale[i], b.max[i] *= scale[i];
    };
    const auto small = [&](int16_t* min, int16_t* max) {
        for (int i = 0; i < 3; ++i) {
            min[i] = int16_t(clampf(std::floor(float(min[i]) * scale[i]), -32768, 32767));
            max[i] = int16_t(clampf(std::ceil(float(max[i]) * scale[i]), -32768, 32767));
        }
    };
    bounds(m.bounds);
    for (BcmTreeNode& n : m.tree) n.dist *= scale[int(n.axis % 3)];
    for (BcmChunkInfo& c : m.chunkInfo) bounds(c.bounds);
    for (BcmChunk& c : m.chunks) {
        bounds(c.bounds);
        for (BcmNode& n : c.nodes)
            if (n.axis >= 0 && n.axis < 3) n.dist *= scale[n.axis];
        for (BcmVertex& v : c.vertices) v.x *= scale.x, v.y *= scale.y, v.z *= scale.z;
        for (BcmPolygon& p : c.polygons) small(p.min, p.max);
        for (BcmBrush& b : c.brushes) small(b.min, b.max);
        for (BcmPlane& p : c.planes) {
            const Vec3 n{p.n[0] / scale.x, p.n[1] / scale.y, p.n[2] / scale.z};
            const float l = length(n);
            if (l > 0) p.n[0] = n.x / l, p.n[1] = n.y / l, p.n[2] = n.z / l, p.d /= l;
        }
    }
    return makeShape(std::move(m));
}

std::shared_ptr<const SolidShape> boxShape(const Aabb& box) {
    for (int i = 0; i < 3; ++i)
        if (!(box.max[i] > box.min[i]) || !(std::fabs(box.min[i]) < 32000) || !(std::fabs(box.max[i]) < 32000)) return nullptr;
    static const uint16_t faces[6][4] = {{0, 4, 6, 2}, {1, 3, 7, 5}, {0, 1, 5, 4}, {2, 6, 7, 3}, {0, 2, 3, 1}, {4, 5, 7, 6}};
    BcmModel m;
    BcmChunk& c = m.chunks.emplace_back();
    BcmMaterial solid;
    solid.contents = kContentsSolid;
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
    i.box = toWorld(i.shape->mesh.bounds(), i.origin, i.axis);
}

void LevelSolids::collect(const World& level, const ShapeSource& shapes) {
    items_.clear();
    std::map<std::string, std::shared_ptr<const SolidShape>> known;
    for (const Entity& e : level.entities()) {
        const bool door = e.className == "idDoor_Parametric", mover = e.className == "idMover";
        const bool obstacle = e.className == "idAASObstacle";  // only for path finding
        const bool still = e.className == "idStaticEntity";    // those that are entities are not in the level's own shape
        const bool breaks = e.className == "idProp_Breakable" || e.className == "idBreakable";
        if (breaks && e.active && e.target && e.fields.text("clipModelInfo.type") != "CLIPMODEL_NONE") {
            // Not what cannot be seen: the kind of model that falls to pieces is not read yet.
            const std::string model = lowerName(e.fields.text("renderModelInfo.model"));
            if (model.empty() || (model.size() > 6 && model.compare(model.size() - 6, 6, ".break") == 0)) continue;
            Item i;
            i.entity = e.id, i.blocksPaths = true;
            i.shape = boxShape(e.target->bounds({}, Axis()));
            if (i.shape) place(i, e), items_.push_back(std::move(i));
            continue;
        }
        if (!door && !mover && !obstacle && !still && e.className != "idDynamicEntity" && e.className != "idTowerTurret") continue;
        if (!e.fields.boolean("solid", true) || e.fields.text("clipModelInfo.type") == "CLIPMODEL_NONE") continue;
        std::string name = e.fields.text("clipModelInfo.clipModelName");
        if (name.empty()) name = e.fields.text("renderModelInfo.model");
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
        i.blocksPaths = !door && !still;  // characters open doors, and the ways go around what always stands there
        i.solid = !obstacle;
        place(i, e);
        items_.push_back(std::move(i));
    }
    follow(level);
}

size_t LevelSolids::addPiece(EntityId entity, std::shared_ptr<const SolidShape> shape, bool blocksPaths) {
    Item i;
    i.entity = entity, i.shape = std::move(shape), i.blocksPaths = blocksPaths, i.piece = true;
    items_.push_back(std::move(i));
    return items_.size() - 1;
}

void LevelSolids::movePiece(size_t piece, Vec3 origin, const Axis& axis) {
    if (piece >= items_.size() || !items_[piece].piece) return;
    Item& i = items_[piece];
    i.origin = origin, i.axis = axis;
    i.box = toWorld(i.shape->mesh.bounds(), origin, axis);
}

void LevelSolids::add(const World& level, EntityId entity, std::shared_ptr<const SolidShape> shape, Vec3 at, const Axis& turn) {
    if (!shape || shape->mesh.empty() || entity < 0 || size_t(entity) >= level.entities().size()) return;
    Item i;
    i.entity = entity, i.shape = std::move(shape), i.offset = at, i.turn = turn;
    place(i, level.entities()[size_t(entity)]);
    items_.push_back(std::move(i));
    follow(level);
}

void LevelSolids::follow(const World& level) {
    for (std::vector<Aabb>& o : obstacles_) o.clear();
    for (Item& i : items_) {
        const Entity& e = level.entities()[size_t(i.entity)];
        i.present = e.present() && !(e.logic && e.logic->passable());
        if (!i.present) continue;
        if (i.piece) {
            // movePiece() has been there
        } else if (lengthSq(e.origin - i.of) > 0 || lengthSq(e.axis.x - i.ofAxis.x) + lengthSq(e.axis.z - i.ofAxis.z) > 0) place(i, e);
        if (!i.blocksPaths) continue;
        if (!i.solid) {
            std::vector<Aabb>& out = obstacles_[size_t(Mover::Character)];
            for (const Aabb& part : i.shape->avoid) out.push_back(toWorld(part, i.origin, i.axis));
            if (i.shape->avoid.empty()) out.push_back(i.box);
            continue;
        }
        for (const Mover m : {Mover::Player, Mover::Character})
            for (const Aabb& part : i.shape->parts[size_t(m)]) obstacles_[size_t(m)].push_back(toWorld(part, i.origin, i.axis));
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

bool LevelSolids::Query::support(const Capsule& c, Vec3 feet, float reach, float minZ) const {
    if (hasWalkableSupport(s_.world_.solid(), c, feet, reach, minZ) ||
        (clips_ && hasWalkableSupport(s_.world_.clip(mover_), c, feet, reach, minZ)))
        return true;
    const Aabb box = capsuleBox(c, feet, reach);
    bool found = false;
    for (const Item& i : s_.items_)
        if (!found && i.present && i.solid && i.box.overlaps(box))
            nearPlaced(i.shape->stops(mover_), i.origin, i.axis, c, feet, reach,
                       [&](const Contact& k) { found |= k.faceNormal.z >= minZ && k.normal.z > 0.1f; });
    return found;
}

Aabb LevelSolids::boxOf(EntityId entity) const {
    for (const Item& i : items_)
        if (i.entity == entity && i.solid) return i.box;
    return {};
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
    for (const Item& i : items_) {
        if (!i.present || !i.solid || !i.box.overlaps(box)) continue;
        TraceHit h;
        if (!traceSegment(i.shape->model, i.axis.toLocal(a - i.origin), i.axis.toLocal(b - i.origin), contents, h)) continue;
        if (found && h.fraction >= hit.fraction) continue;
        h.position = a + (b - a) * h.fraction;
        h.normal = i.axis.toWorld(h.normal);
        hit = h, found = true;
        if (entity) *entity = i.entity;
    }
    return found;
}

void LevelSolids::near(Vec3 at, float distance, std::vector<VehicleGround::Placed>& out) const {
    const Aabb around{at - Vec3{distance, distance, distance}, at + Vec3{distance, distance, distance}};
    out.clear();
    for (const Item& i : items_)
        if (i.present && i.solid && i.box.overlaps(around)) out.push_back({&i.shape->mesh, i.origin, i.axis, i.box});
}

bool LevelSolids::sees(Vec3 a, Vec3 b) const {
    if (!lineOfSight(world_.model(), a, b)) return false;
    TraceHit hit;
    Aabb box;
    box.add(a), box.add(b);
    for (const Item& i : items_)
        if (i.present && i.solid && i.box.overlaps(box) &&
            traceSegment(i.shape->model, i.axis.toLocal(a - i.origin), i.axis.toLocal(b - i.origin), kSightContents, hit))
            return false;
    return true;
}

}  // namespace rage::game
