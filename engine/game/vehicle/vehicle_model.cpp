#include "engine/game/vehicle/vehicle_model.h"

#include <cstring>

#include "engine/formats/resources.h"
#include "engine/scene/light_field.h"

namespace rage::game {
namespace {

// The driver's clip turns the handlebars this far to each side, going by where the hands are.
constexpr float kSweep = 42 * kPi / 180;

Vec3 originOf(const JointMatrix& m) { return {m.m[3], m.m[7], m.m[11]}; }

// Turns a joint, given in model space, about its own origin. The turn is in model space too.
void turn(JointMatrix& m, Quat by) {
    const Vec3 o = originOf(m);
    m = toMatrix(RigidTransform{by, {}}) * m;
    m.m[3] = o.x, m.m[7] = o.y, m.m[11] = o.z;
}

Quat between(Vec3 from, Vec3 to) {
    from = normalize(from), to = normalize(to);
    const Vec3 c = cross(from, to);
    return normalize(Quat{c.x, c.y, c.z, 1 + dot(from, to)});
}

Mat4 spriteAt(Vec3 at, Vec3 eye, float size) {
    const Vec3 x = normalize(eye - at, {1, 0, 0}), y = normalize(cross(std::fabs(x.z) > 0.99f ? Vec3{1, 0, 0} : Vec3{0, 0, 1}, x)), z = cross(x, y);
    Mat4 m;
    m.m[0] = x.x, m.m[1] = x.y, m.m[2] = x.z;
    m.m[4] = y.x * size, m.m[5] = y.y * size, m.m[6] = y.z * size;
    m.m[8] = z.x * size, m.m[9] = z.y * size, m.m[10] = z.z * size;
    m.m[12] = at.x, m.m[13] = at.y, m.m[14] = at.z;
    return m;
}

void addMesh(LoadOptions& options, AnimatedModel& m, const std::string& name) {
    // Several vehicles have the same body or driver.
    for (const LoadOptions::ExtraMesh& e : options.extraMeshes)
        if (e.mesh.name == name) return m.vertices = {}, m.weights = {}, m.indices = {}, void();
    LoadOptions::ExtraMesh x;
    x.mesh.name = name;
    x.mesh.vertices = std::move(m.vertices);
    x.mesh.indices = std::move(m.indices);
    x.mesh.skin.resize(m.weights.size());
    for (size_t i = 0; i < m.weights.size(); ++i) {
        std::memcpy(x.mesh.skin[i].joints, m.weights[i].joints, 4);
        std::memcpy(x.mesh.skin[i].weights, m.weights[i].weights, 4);
    }
    for (const AnimatedModel::Part& p : m.parts) {
        Submesh s;
        s.firstIndex = p.firstIndex, s.indexCount = p.indexCount, s.material = uint32_t(x.materials.size());
        x.mesh.submeshes.push_back(s);
        x.materials.push_back(p.material);
    }
    options.extraMeshes.push_back(std::move(x));
    m.vertices = {}, m.weights = {}, m.indices = {};
}

}  // namespace

bool VehicleModel::load(const GameData& game, VehicleSpec& spec, std::string& error) {
    AnimatedModel body;
    if (std::string none; spec.skin.empty() || !loadAnimatedModel(game, spec.model, spec.skin, body, none)) {
        spec.skin.clear();
        if (!loadAnimatedModel(game, spec.model, "", body, error)) return false;
    }
    std::vector<uint8_t> bytes;
    std::string ignored;
    BcmModel shape;
    if (const GameData::Hit hit = game.find("cm", spec.clipModel); hit && game.read(hit, bytes, ignored) && parseBcm(bytes.data(), bytes.size(), shape, ignored)) {
        Aabb box;
        for (const BcmChunk& c : shape.chunks)
            for (const BcmVertex& v : c.vertices) box.add(Vec3{v.x, v.y, v.z});
        float volume = 0;
        std::vector<Vec3> corners;
        for (const BcmChunk& c : shape.chunks)
            for (const BcmPolygon& p : c.polygons) {
                corners.clear();
                for (size_t i = p.firstEdge; i < size_t(p.firstEdge) + p.numEdges && i < c.edgeRefs.size(); ++i) {
                    const size_t edge = c.edgeRefs[i] & BcmChunk::kEdgeMask;
                    const size_t v = edge < c.edges.size() ? c.edges[edge].v[c.edgeRefs[i] & BcmChunk::kReversed ? 1 : 0] : SIZE_MAX;
                    if (v < c.vertices.size()) corners.push_back({c.vertices[v].x, c.vertices[v].y, c.vertices[v].z});
                }
                for (size_t i = 2; i < corners.size(); ++i) volume += dot(corners[0], cross(corners[i - 1], corners[i])) / 6;
            }
        spec.weigh(std::fabs(volume));
        const Vec3 size = box.max - box.min;
        if (box.valid() && std::min({size.x, size.y, size.z}) > 8 && std::max({size.x, size.y, size.z}) < 1000) spec.box = box;
    }
    if (!use(std::move(body), spec, error)) return false;
    if (spec.occupantModel.empty() || !loadAnimatedModel(game, spec.occupantModel, "", driver_, ignored)) return true;
    ClipLibrary clips(game);
    sitting_ = clips.find(driver_.def, "driver/idle");
    sweep_ = clips.find(driver_.def, "driver/sweep_left_right");
    driverMesh_ = driver_.def.mesh + " driver";
    if (!sitting_) driver_ = AnimatedModel(), driverMesh_.clear();
    return true;
}

bool VehicleModel::use(AnimatedModel body, VehicleSpec& spec, std::string& error) {
    body_ = std::move(body);
    driver_ = AnimatedModel();
    const Skeleton& s = body_.skeleton;
    if (!s.valid()) return error = spec.model + ": no skeleton", false;
    modelMatrices(s, s.bind, bind_);
    locals_.resize(s.size());
    for (size_t j = 0; j < s.size(); ++j) locals_[j] = toMatrix(s.bind[j]);
    wheels_.clear();
    bare_.clear();
    for (const std::string& name : spec.bare)
        if (const int j = s.find(name); j >= 0) bare_.push_back(j);
    carries_.assign(s.size(), false);
    for (const auto& w : body_.weights)
        if (w.weights[0] > 200 && w.joints[0] < s.size()) carries_[w.joints[0]] = true;
    seat_ = spec.seatTag;
    // Where the camera of the seat is and where the figure goes can be two places.
    for (const JointTag& t : body_.def.tags)
        if (sameName(t.name, "driver_model_tag")) seat_ = t.name;
    bodyMesh_ = body_.def.mesh.empty() ? spec.model : body_.def.mesh;
    if (!spec.skin.empty()) bodyMesh_ += " " + lowerName(spec.skin);  // the same body in another paint is a mesh of its own
    steering_ = spec.steeringJoint.empty() ? -1 : s.find(spec.steeringJoint);

    for (WheelSpec& w : spec.wheels) {
        WheelJoints j;
        j.wheel = s.find(w.joint);
        if (j.wheel < 0) return error = spec.model + ": no joint " + w.joint, false;
        w.hub = originOf(bind_[size_t(j.wheel)]);
        // The tyre as it is drawn. The data's radius is smaller; the wheels would sink in.
        float low = FLT_MAX;
        size_t count = 0;
        for (size_t i = 0; i < body_.vertices.size() && i < body_.weights.size(); ++i)
            if (body_.weights[i].joints[0] == j.wheel && body_.weights[i].weights[0] > 200) low = std::min(low, body_.vertices[i].position.z), ++count;
        if (const float drawn = w.hub.z - low; count > 20 && drawn > w.radius * 0.6f && drawn < w.radius * 1.6f) w.radius = drawn;
        if (w.steering != 0) {
            const int parent = s.parents[size_t(j.wheel)];
            const bool own = parent >= 0 && lowerName(s.names[size_t(parent)]).find("rotate") != std::string::npos;
            j.steer = own ? parent : j.wheel;
        }
        for (const WheelSpec::Lever& l : w.levers) {
            const int joint = s.find(l.joint);
            if (joint < 0) continue;
            if (!l.alignTo.empty()) {
                if (const int to = s.find(l.alignTo); to >= 0) j.aligned.push_back({joint, to});
                continue;
            }
            // The arm's child on the way to the wheel.
            for (int k = j.wheel; k >= 0; k = s.parents[size_t(k)])
                if (s.parents[size_t(k)] == joint) j.arm = joint, j.end = k;
        }
        wheels_.push_back(std::move(j));
    }
    return true;
}

void VehicleModel::addTo(LoadOptions& options) {
    if (!body_.vertices.empty()) addMesh(options, body_, bodyMesh_);
    if (!driver_.vertices.empty()) addMesh(options, driver_, driverMesh_);
}

void VehicleModel::bind(const Scene& scene) {
    bodyId_ = findMesh(scene, bodyMesh_);
    driverId_ = driverMesh_.empty() ? kNone : findMesh(scene, driverMesh_);
    light_ = scene.light;
}

Vec3 VehicleModel::brightness(Vec3 at) const {
    if (!light_) return {1, 1, 1};
    const PlaceLight l = light_->at(at);
    Vec3 c = l.sun * 0.5f;  // dust has sides that face the sun and sides that do not
    for (const Vec3& side : l.cube) c += side * (1.0f / 6);
    for (int i = 0; i < 3; ++i) c[i] = srgbToLinear(clampf(c[i], 0, 1));
    return c;
}

void VehicleModel::animate(const Vehicle& v, float alpha, std::vector<JointMatrix>& out) const {
    const Skeleton& s = body_.skeleton;
    const float steer = v.steerAngle(alpha);
    const size_t n = std::min(wheels_.size(), v.wheels().size());
    out.resize(s.size());
    for (size_t j = 0; j < s.size(); ++j) {
        const int parent = s.parents[j], at = int(j);
        out[j] = parent < 0 ? locals_[j] : out[size_t(parent)] * locals_[j];
        if (at == steering_) {
            const JointMatrix& m = bind_[j];
            const int a = v.spec().steeringAxis;
            const Vec3 axis = normalize({m.m[a], m.m[4 + a], m.m[8 + a]}, {0, 0, 1});
            turn(out[j], axisAngle(axis.z < 0 ? -axis : axis, steer));
        }
        for (size_t i = 0; i < n; ++i) {
            const WheelJoints& w = wheels_[i];
            const Vehicle::Wheel& state = v.wheels()[i];
            const float travel = state.previousTravel + (state.travel - state.previousTravel) * alpha;
            if (at == w.arm) {
                // Swing up or down until the end has moved by `travel`.
                const Vec3 arm = originOf(bind_[size_t(w.end)]) - originOf(bind_[j]);
                const float reach = std::sqrt(arm.y * arm.y + arm.z * arm.z);
                if (reach > 1) {
                    const float from = std::asin(clampf(arm.z / reach, -1, 1)), to = std::asin(clampf((arm.z + travel) / reach, -0.98f, 0.98f));
                    turn(out[j], axisAngle({1, 0, 0}, arm.y > 0 ? to - from : from - to));
                }
            } else if (at == w.end) {
                // Level again.
                const Vec3 o = originOf(out[j]);
                out[j] = bind_[j];
                out[j].m[3] = o.x, out[j].m[7] = o.y, out[j].m[11] = o.z;
            }
            if (at == w.wheel && w.arm < 0) out[j].m[11] += travel;
            const float heading = steer * v.spec().wheels[i].steering;
            if (at == w.wheel) {
                // About its axle, which a steering joint before it has turned already.
                const Vec3 axle = w.steer >= 0 && w.steer != at ? Vec3{-std::sin(heading), std::cos(heading), 0} : Vec3{0, 1, 0};
                turn(out[j], axisAngle(axle, state.previousAngle + (state.angle - state.previousAngle) * alpha));
            }
            if (at == w.steer) {
                const Vec3 o = originOf(out[j]);
                out[j] = toMatrix(RigidTransform{axisAngle({0, 0, 1}, heading), {}}) * out[j];
                out[j].m[3] = o.x, out[j].m[7] = o.y, out[j].m[11] = o.z;
            }
        }
    }
    // Struts keep pointing at their other end. None of them carries anything that matters.
    for (size_t i = 0; i < n; ++i)
        for (const auto& [joint, to] : wheels_[i].aligned) {
            const Vec3 was = originOf(bind_[size_t(to)]) - originOf(bind_[size_t(joint)]), is = originOf(out[size_t(to)]) - originOf(out[size_t(joint)]);
            if (lengthSq(was) > 1 && lengthSq(is) > 1) {
                const Vec3 o = originOf(out[size_t(joint)]);
                out[size_t(joint)] = bind_[size_t(joint)];
                out[size_t(joint)].m[3] = o.x, out[size_t(joint)].m[7] = o.y, out[size_t(joint)].m[11] = o.z;
                turn(out[size_t(joint)], between(was, is));
            }
        }
}

bool VehicleModel::tag(const Vehicle& v, float alpha, std::string_view name, RigidTransform& out) const {
    for (const JointTag& t : body_.def.tags) {
        if (!sameName(t.name, name)) continue;
        animate(v, alpha, joints_);
        out = v.pose(alpha) * tagTransform(t, body_.skeleton, joints_);
        return true;
    }
    return false;
}

void VehicleModel::draw(const Vehicle& v, float alpha, bool driver, DynamicFrame& frame, Vec4 tint) {
    if (bodyId_ == kNone) return;
    animate(v, alpha, joints_);
    // What is not on it shrinks to nothing. After everything else, for some of that carries what is.
    const auto hide = [&](int joint) {
        if (joint < 0 || size_t(joint) >= joints_.size()) return;
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 3; ++c) joints_[size_t(joint)].m[r * 4 + c] *= 1e-3f;
    };
    for (const int j : bare_) hide(j);
    for (const int j : v.lost()) hide(j);
    skinningPalette(body_.skeleton, joints_, palette_);
    const RigidTransform at = v.pose(alpha);
    DynamicInstance& body = frame.add(bodyId_, toMat4(toMatrix(at)));
    body.tint = tint;
    frame.pose(body, palette_.data(), palette_.size());
    if (!driver || driverId_ == kNone) return;
    RigidTransform seat = at;
    for (const JointTag& t : body_.def.tags)
        if (sameName(t.name, seat_)) seat = at * tagTransform(t, body_.skeleton, joints_);
    // The clip with the hands on the bars at every angle, if there is one; its middle frame is straight ahead.
    const float lean = clampf(v.steerAngle(alpha) / kSweep, -1, 1);
    if (sweep_ && !sweep_->additive()) sweep_->sample(float(sweep_->lastFrame()) * (0.5f + 0.5f * lean), driver_.skeleton, pose_);
    else sitting_->sample(0, driver_.skeleton, pose_);
    modelMatrices(driver_.skeleton, pose_, joints_);
    skinningPalette(driver_.skeleton, joints_, palette_);
    seat.translation += rotate(seat.rotation, driver_.def.offset);
    frame.pose(frame.add(driverId_, toMat4(toMatrix(seat))), palette_.data(), palette_.size());
}

void VehicleTrail::step(const Vehicle& v) {
    for (Puff& p : puffs_) p.age += Vehicle::kStep, p.at += p.drift * Vehicle::kStep, p.drift = p.drift * 0.97f;
    puffs_.erase(std::remove_if(puffs_.begin(), puffs_.end(), [](const Puff& p) { return p.age >= p.life; }), puffs_.end());
    const float fast = std::fabs(v.speed());
    float slip = 0;
    for (const Vehicle::Wheel& w : v.wheels()) slip = std::max(slip, w.grounded ? w.slip : 0);
    due_ += Vehicle::kStep * clampf(fast / 40 + slip / 25, 0, 34);
    std::uniform_real_distribution<float> around(-1, 1);
    for (; due_ >= 1; due_ -= 1) {
        if (puffs_.size() >= 60 || v.wheels().empty()) continue;
        const Vehicle::Wheel& w = v.wheels()[random_() % v.wheels().size()];
        if (!w.grounded || fast + slip < 90) continue;
        const float power = clampf((fast + 2 * slip) / v.spec().maxSpeed, 0, 1);
        const bool hard = w.surfaceType == 9 || w.surfaceType == 11 || w.surfaceType == 1;
        if (hard && slip < 150) continue;
        puffs_.push_back({w.contact + Vec3{around(random_) * 8, around(random_) * 8, 5}, v.velocity() * 0.18f + Vec3{around(random_) * 25, around(random_) * 25, 25 + 30 * power}, 0,
                          0.7f + 0.6f * power, 35 + 60 * power, hard ? Vec3{0.62f, 0.6f, 0.58f} : Vec3{0.9f, 0.66f, 0.42f}});
    }
}

void VehicleTrail::draw(const VehicleModel& model, const Vehicle& v, float alpha, Vec3 eye, uint32_t glow, DynamicFrame& frame) const {
    if (glow == kNone) return;
    // A soft shadow, without which it seems to float.
    const RigidTransform at = v.pose(alpha);
    const Vec3 middle = at.translation + rotate(at.rotation, {(v.spec().box.min.x + v.spec().box.max.x) * 0.5f, 0, 30});
    TraceHit hit;
    if (v.ground().trace(middle, middle - Vec3{0, 0, 260}, hit) && hit.normal.z > 0.3f) {
        const Vec3 n = hit.normal, x = normalize(v.forward() - n * dot(v.forward(), n), {1, 0, 0}), y = cross(n, x), p = hit.position + n * 2.5f;
        const float l = (v.spec().box.max.x - v.spec().box.min.x) * 1.7f, w = (v.spec().box.max.y - v.spec().box.min.y) * 1.9f, high = clampf((middle.z - p.z - 30) / 200, 0, 1);
        Mat4 m;
        m.m[0] = n.x, m.m[1] = n.y, m.m[2] = n.z;
        m.m[4] = x.x * l, m.m[5] = x.y * l, m.m[6] = x.z * l;
        m.m[8] = y.x * w, m.m[9] = y.y * w, m.m[10] = y.z * w;
        m.m[12] = p.x, m.m[13] = p.y, m.m[14] = p.z;
        frame.add(glow, m).tint = {0, 0, 0, 0.85f * (1 - high)};
    }
    for (const Puff& p : puffs_) {
        const float t = p.age / p.life;
        // Not in the viewer's face.
        const float close = clampf((length(p.at - eye) - 40) / 100, 0, 1);
        const Vec3 lit = model.brightness(p.at);
        frame.add(glow, spriteAt(p.at, eye, p.size * (0.5f + 1.3f * t))).tint = {p.colour.x * lit.x, p.colour.y * lit.y, p.colour.z * lit.z, 0.34f * (1 - t) * close};
    }
    if (!v.boosting()) return;
    RigidTransform tip;
    if (!model.tag(v, alpha, "exhaustflame_left", tip)) return;
    const Vec3 back = v.forward() * -1.0f;
    const float flicker = 1 + 0.25f * std::sin(v.boostLeft() * 900);
    for (int i = 0; i < 4; ++i) frame.add(glow, spriteAt(tip.translation + back * (float(i) * 9 * flicker), eye, (22 - 4 * float(i)) * flicker)).tint = {1, 0.75f - 0.12f * float(i), 0.35f - 0.07f * float(i), 0.9f};
}

}  // namespace rage::game
