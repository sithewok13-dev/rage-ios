#include "engine/game/cinematic/actors.h"

#include <algorithm>
#include <cmath>

namespace rage::game {
namespace {

constexpr float kFramesPerSecond = 30;  // of the times in webs
constexpr double kLongAgo = 1e6;

struct ChangeLogic : EntityLogic {
    void activate(World& world, Entity& self, EntityId) override {
        for (const std::string& t : self.targets)
            if (Entity* e = world.find(t))
                if (PosedLogic* p = posedOf(e)) p->change(world, *e, self.fields.text("viaAnimRef"), self.fields.text("destAnimRef"));
    }
};

struct PauseLogic : EntityLogic {
    explicit PauseLogic(bool on) : on_(on) {}
    void activate(World& world, Entity& self, EntityId) override {
        for (const std::string& t : self.targets)
            if (PosedLogic* p = posedOf(world.find(t))) p->pause(world, on_);
    }
    bool on_;
};

// Goes through a list of poses when it is set off, once. In the dam it brings down the wrecks; elsewhere it was not
// looked at. The first item is the pose its actors are in anyway.
struct SequenceLogic : EntityLogic {
    void activate(World& world, Entity& self, EntityId) override {
        const std::vector<const Field*> list = self.fields.list("animSequence");
        if (list.empty() || (done_ && !self.fields.boolean("loopSequence"))) return;
        done_ = true;
        const std::string via = list.size() > 1 ? list[list.size() - 2]->text("destNode") : "";
        for (const std::string& t : self.targets)
            if (Entity* e = world.find(t))
                if (PosedLogic* p = posedOf(e)) p->change(world, *e, via, list.back()->text("destNode"));
    }
    void state(StateIo& io) override { io.io(done_); }
    bool done_ = false;
};

// idCinematicCamera. The ones that go on for ever belong to menus and are left alone.
struct FlightLogic : EntityLogic {
    void activate(World& world, Entity& self, EntityId activator) override {
        CameraFlight f;
        if (f.read(self, [&](const std::string& name) { return world.find(name); })) world.emit(Event::Type::CinematicStarted, self.id, activator);
        else world.emit(Event::Type::Unhandled, self.id, activator, self.className);
    }
};

// Wellspring's first sight. The layer with its camera goes off in the same step, so it cannot wait for its turn.
struct FirstLook : EntityLogic {
    void called(World& world, Entity& self, EntityId activator) override {
        if (const Entity* camera = world.find("func_camera_cinematic_intro")) world.emit(Event::Type::CinematicStarted, camera->id, activator);
        world.afterScript(self, 0.16, 0, activator);
    }
    void timer(World& world, Entity&, int, EntityId activator) override { world.activateByName("speaker_banjo", activator); }
};

// How a web goes from one node to another.
struct Edge {
    bool found = false, fromEnd = false;
    float leave = 0, enter = 0, blend = 0;  // frames
};

Edge edgeOf(const Field& decl, const std::string& from, const std::string& to) {
    Edge out;
    const Field* webs = decl.child("subWebs");
    if (!webs) return out;
    for (const Field& web : webs->children)
        for (const Field& n : web.children) {
            if (!sameName(n.key, "node") || lowerName(web.value + "/" + n.value) != from) continue;
            const Field* list = n.child("edges");
            if (!list) return out;
            for (const Field& e : list->children) {
                if (lowerName(e.text("toSubWeb", web.value) + "/" + e.text("toState")) != to) continue;
                out.found = true;
                const Field* b = e.child("blendParms");
                if (!b) return out;
                out.fromEnd = b->child("sourceEndRelative") != nullptr;
                out.leave = float(b->number("sourceStartFrame")), out.enter = float(b->number("destStartFrame"));
                out.blend = clampf(float(b->number("destDuration")), 0, 300);
                return out;
            }
        }
    return out;
}

std::string attached(const Field& item, DeclLibrary& decls) {
    const std::string name = lowerName(item.text("declInventory"));
    if (name.empty()) return {};
    const Field* d = decls.find(name.compare(0, 7, "weapon/") == 0 ? "weapon" : "inventoryitem", name);
    return d ? lowerName(d->text("edit.thirdPersonMD6")) : std::string();
}

RigidTransform rootOf(const AnimClip& clip, float frame, const Skeleton& skeleton) {
    Pose p;
    clip.sample(frame, skeleton, p);
    return p.empty() ? RigidTransform() : RigidTransform{p[0].rotation, p[0].translation};
}

}  // namespace

// ---- In the World.

void PosedLogic::spawn(World& world, Entity& self) {
    to = lowerName(self.fields.text("animWebParms.initialWebNode"));
    over = true;
    start_ = int64_t(world.tick());
}

void PosedLogic::state(StateIo& io) {
    uint8_t layout = 1;
    io.io(layout);
    if (layout != 1) return io.fail();
    io.io(from), io.io(via), io.io(to), io.io(cut), io.io(over), io.io(fromFrame);
    io.io(baseAt), io.io(baseTurn.x), io.io(baseTurn.y), io.io(baseTurn.z), io.io(baseTurn.w);
    io.io(start_), io.io(pausedAt_);
    if (io.reading()) baseTurn = normalize(baseTurn), ++version;
}

void PosedLogic::change(World& world, const Entity& self, const std::string& by, const std::string& dest) {
    if (dest.empty()) return;
    // The CastMember puts in the exact place, if there is one.
    from = to, fromFrame = 0;
    via = lowerName(by), to = lowerName(dest);
    cut = self.hidden, over = false;
    start_ = int64_t(world.tick()), pausedAt_ = -1;
    ++version;
}

void PosedLogic::pause(World& world, bool on) {
    const int64_t now = int64_t(world.tick());
    if (on && pausedAt_ < 0) pausedAt_ = now;
    if (!on && pausedAt_ >= 0) start_ += std::max<int64_t>(0, now - pausedAt_), pausedAt_ = -1;
}

double PosedLogic::seconds(const World& world) const {
    const int64_t now = int64_t(world.tick());
    return double((pausedAt_ >= 0 ? std::min(pausedAt_, now) : now) - start_) / kTicksPerSecond;
}

PosedLogic* posedOf(Entity* e) { return e && e->active ? dynamic_cast<PosedLogic*>(e->logic.get()) : nullptr; }

void registerCinematicClasses(World& world) {
    world.registerClass("idAnimated_AnimWeb", [] { return std::make_unique<PosedLogic>(); });
    for (const char* name : {"idTarget_AnimWebChangeState", "idTarget_AnimWebChangeStateVia"})
        world.registerClass(name, [] { return std::make_unique<ChangeLogic>(); });
    world.registerClass("idTarget_AnimWebPause", [] { return std::make_unique<PauseLogic>(true); });
    world.registerClass("idTarget_AnimWebUnpause", [] { return std::make_unique<PauseLogic>(false); });
    world.registerClass("idMinigameMutantController", [] { return std::make_unique<SequenceLogic>(); });
    world.registerClass("idCinematicCamera", [] { return std::make_unique<FlightLogic>(); });
    world.registerScript("first_look_at_wellspring", [] { return std::make_unique<FirstLook>(); });
}

// ---- What is shown.

ActorNeeds actorNeeds(const Field& fields, DeclLibrary& decls) {
    ActorNeeds n;
    n.models.push_back(lowerName(fields.text("renderModelInfo.model")));
    n.hidden = fields.names("hideMeshes");
    for (const Field* a : fields.list("startingAttachments")) {
        if (std::string m = attached(*a, decls); !m.empty()) n.models.push_back(std::move(m));
        if (std::string m = lowerName(a->text("lwoName")); !m.empty()) n.props.push_back(std::move(m));
    }
    return n;
}

CastMember::CastMember(EntityId id, const Entity& e, DeclLibrary& decls, const Sources& sources) : id_(id) {
    model_ = sources.model ? sources.model(e.fields.text("renderModelInfo.model")) : nullptr;
    moves_ = e.fields.boolean("applyAnimDelta");
    ownLamps_ = e.fields.boolean("renderModelInfo.privateLightOnly");
    // The figures on the board of a game are small, the airship of the beginning is large.
    if (const Field* s = e.fields.find("renderModelInfo.scale")) {
        const auto of = [s](const char* axis) { return clampf(float(s->number(axis, 1)), 0.01f, 20); };
        scale_ = {of("x"), of("y"), of("z")};
    }
    if (!model_) return;
    for (const Field* a : e.fields.list("startingAttachments")) {
        Held h;
        const std::string item = attached(*a, decls), prop = lowerName(a->text("lwoName")), tag = a->text("tag");
        if (!item.empty()) {
            h.model = sources.model(item);
            if (!h.model) continue;
            h.tag = model_->model.def.tag(item, a->text("equipSlot") == "EQUIP_LEFT_HAND" ? "left_hand" : "right_hand");
            if (!h.tag) h.tag = model_->model.def.tag(item, "");
            std::vector<JointMatrix> joints;
            modelMatrices(h.model->model.skeleton, h.model->model.skeleton.bind, joints);
            skinningPalette(h.model->model.skeleton, joints, h.palette);
        } else if (!prop.empty() && sources.prop) {
            h.mesh = sources.prop(prop);
            for (const JointTag& t : model_->model.def.tags)
                if (!h.tag && sameName(t.name, tag)) h.tag = &t;
        }
        if (h.tag) held_.push_back(std::move(h));
    }
}

size_t CastMember::legAt(double t) const {
    size_t i = 0;
    while (i + 1 < legs_.size() && legs_[i + 1].start <= t) ++i;
    return i;
}

float CastMember::frameOf(const Leg& leg, double t) const {
    const float last = leg.clip->lastFrame();
    const double f = double(leg.first) + std::max(0.0, t - leg.start) * leg.clip->framesPerSecond();
    if (!leg.loops) return float(std::min(f, double(last)));
    return last > 0 ? float(std::fmod(f, double(last))) : 0;
}

bool CastMember::settled(double t) const {
    if (legs_.empty()) return true;
    const Leg& l = legs_.back();
    return t >= l.start + double(l.blend) && (l.loops || t >= l.start + double((l.clip->lastFrame() + 1 - l.first) / float(std::max(1, l.clip->framesPerSecond()))));
}

double CastMember::time(const PosedLogic& logic, const World& world) const {
    // Someone who has arrived may have done so on an earlier visit, by another clock.
    if (!logic.over) return std::max(0.0, logic.seconds(world));
    const double since = legs_.empty() ? 0 : legs_.back().start;
    return legs_.empty() || !legs_.back().loops ? since + kLongAgo : since + double(legs_.back().blend) + std::max(0.0, logic.seconds(world));
}

void CastMember::build(const PosedLogic& logic, DeclLibrary& decls, const Sources& sources) {
    legs_.clear();
    posedLeg_ = ~size_t(0);
    if (!model_ || !sources.anims) return;
    // Each reference names its web, which need not be that of the entity.
    struct Step {
        std::string node, path;  // path: with the web
        const Field* web = nullptr;
    };
    std::vector<Step> way;
    std::vector<std::shared_ptr<const AnimClip>> clips;
    std::vector<bool> loops;
    const auto add = [&](const std::string& path) {
        std::string webName, node;
        if (!splitWebNode(path, webName, node)) return;
        const Field* decl = decls.find("animweb", webName);
        if (!decl) return;
        const AnimWeb web(*decl);
        const int goal = web.find(node);
        if (goal < 0) return;
        std::vector<int> nodes{goal};
        if (!way.empty() && way.back().web == decl) nodes = web.path(web.find(way.back().node), goal);
        for (int n : nodes) {
            const std::shared_ptr<const AnimClip> clip = sources.anims(model_->model.def, web.node(n).clip, 0);
            if (!clip || clip->additive()) continue;
            way.push_back({web.node(n).name, webName + "/" + web.node(n).name, decl});
            clips.push_back(clip), loops.push_back(web.node(n).loops);
        }
    };
    if (!logic.over && !logic.from.empty()) add(logic.from);
    const size_t known = way.size();
    if (!logic.over && !logic.via.empty()) add(logic.via);
    add(logic.to);
    const RigidTransform base{logic.baseTurn, logic.baseAt};
    for (size_t i = 0; i < way.size(); ++i) {
        Leg l;
        l.node = way[i].path, l.clip = clips[i], l.loops = loops[i];
        const Skeleton& skeleton = model_->model.skeleton;
        if (i == 0) {
            l.first = known ? logic.fromFrame : 0;
            l.base = base;
        } else {
            const Leg& before = legs_.back();
            const float last = before.clip->lastFrame(), fps = float(std::max(1, before.clip->framesPerSecond()));
            const Edge e = way[i].web == way[i - 1].web ? edgeOf(*way[i].web, way[i - 1].node, way[i].node) : Edge();
            // Without an edge a movement is finished first; a pose can be left at any time.
            const float leave = !e.found ? (before.loops ? 0 : last) : e.fromEnd ? last - e.leave : e.leave;
            // What it was doing before all this has gone on long enough.
            const bool atOnce = i == known && known > 0;
            l.start = atOnce ? 0 : before.start + double(std::max(0.0f, clampf(leave, 0, last) - before.first) / fps);
            l.first = clampf(e.enter, 0, l.clip->lastFrame());
            l.blend = atOnce && logic.cut ? 0 : e.blend / kFramesPerSecond;
            l.base = before.base;
            if (moves_) l.base = before.base * rootOf(*before.clip, frameOf(before, l.start), skeleton) * inverse(rootOf(*l.clip, l.first, skeleton));
        }
        legs_.push_back(std::move(l));
    }
}

void CastMember::follow(World& world, DeclLibrary& decls, const Sources& sources) {
    PosedLogic* logic = posedOf(world.get(id_));
    if (!logic) return;
    if (logic->version != version_) {
        const bool first = version_ == ~0u;
        version_ = logic->version;
        if (!first && !logic->over && !legs_.empty()) {
            // It may have been on its way somewhere, at a place that a clip took it to.
            const double was = posedAt_;
            const Leg& l = legs_[legAt(was)];
            logic->from = l.node, logic->fromFrame = frameOf(l, was);
            logic->baseAt = l.base.translation, logic->baseTurn = l.base.rotation;
        }
        build(*logic, decls, sources);
        // This comes before the step of the World, so what belongs to the last one before saving is still to be told.
        heard_ = first ? std::max(0.0, std::round(time(*logic, world) * kTicksPerSecond) - 1) / kTicksPerSecond : 0;
    }
    if (!logic->over && settled(heard_)) {
        // Only the end matters from now on, and all events up to it were told.
        if (moves_ && !legs_.empty()) logic->baseAt = legs_.back().base.translation, logic->baseTurn = legs_.back().base.rotation;
        logic->over = true, logic->from.clear(), logic->via.clear();
        build(*logic, decls, sources);
        heard_ = time(*logic, world);
    }
    posedAt_ = time(*logic, world);
}

std::vector<const AnimEvent*> CastMember::events(World& world) {
    std::vector<const AnimEvent*> out;
    const PosedLogic* logic = posedOf(world.get(id_));
    if (!logic || logic->over || legs_.empty()) return out;
    const double now = std::max(0.0, logic->seconds(world));
    std::vector<FilmEvent> all;
    for (size_t i = 0; i < legs_.size(); ++i) {
        const Leg& l = legs_[i];
        if (l.loops && i == 0) continue;  // what it did before
        const AnimEvents* list = model_->model.def.eventsOf(l.clip->name());
        const double fps = std::max(1, l.clip->framesPerSecond()), end = i + 1 < legs_.size() ? legs_[i + 1].start : 1e9;
        if (list)
            for (const AnimEvent& e : list->events)
                if (const double at = l.start + (double(e.frame) - double(l.first)) / fps; at >= l.start && at < end) all.push_back({at, &e});
    }
    sortByTime(all);
    for (const FilmEvent& e : between(all, heard_, now)) out.push_back(e.event);
    heard_ = std::max(heard_, now);
    return out;
}

void CastMember::pose(World& world, float ago, const std::function<void(const Skeleton&, Pose&)>& extra) {
    const PosedLogic* logic = posedOf(world.get(id_));
    if (!logic || legs_.empty()) return palette_.clear();
    const double t = std::max(0.0, time(*logic, world) - double(ago));
    const size_t i = legAt(t);
    const Leg& l = legs_[i];
    const bool still = !extra && posedLeg_ == i && l.clip->lastFrame() < 2 && t > l.start + double(l.blend) && !palette_.empty();
    if (still) return;
    posedLeg_ = t > l.start + double(l.blend) ? i : ~size_t(0);
    const Skeleton& skeleton = model_->model.skeleton;
    const auto sample = [&](const Leg& leg, Pose& p) {
        leg.clip->sample(frameOf(leg, t), skeleton, p);
        if (p.empty()) return;
        const RigidTransform root = leg.base * RigidTransform{p[0].rotation, p[0].translation};
        p[0].rotation = root.rotation, p[0].translation = root.translation;
    };
    Pose now;
    sample(l, now);
    if (const float in = l.blend > 0 && i > 0 ? float(t - l.start) / l.blend : 1; in < 1) {
        Pose before;
        sample(legs_[i - 1], before);
        blendPose(before, now, in);
        now = std::move(before);
    }
    if (extra) extra(skeleton, now);
    modelMatrices(skeleton, now, joints_);
    skinningPalette(skeleton, joints_, palette_);
}

namespace {
// Of the game's buggies, measured on their models: from a wheel's middle to the ground, how far the body reaches beyond
// the wheels lengthwise and stays within them sideways, and half its height.
constexpr float kTyre = 23, kOverhang = 30, kInside = 8, kBodyHalf = 26;
constexpr float kAnkle = 4, kUpright = 35;  // who holds his head lower than that lies there
Mat4 placeOf(const Entity& e, Vec3 scale) {
    Mat4 m;
    const Vec3 rows[4] = {e.axis.x * scale.x, e.axis.y * scale.y, e.axis.z * scale.z, e.origin};
    for (int i = 0; i < 4; ++i) m.m[i * 4] = rows[i].x, m.m[i * 4 + 1] = rows[i].y, m.m[i * 4 + 2] = rows[i].z;
    return m;
}
}  // namespace

void CastMember::draw(DynamicFrame& frame, const Entity& self) const {
    if (!model_ || model_->mesh == kNone || palette_.empty()) return;
    const Mat4 at = placeOf(self, scale_);
    DynamicInstance& body = frame.add(model_->mesh, at);
    body.ownLamps = ownLamps_;
    frame.pose(body, palette_.data(), palette_.size());
    for (const Held& h : held_) {
        const uint32_t mesh = h.model ? h.model->mesh : h.mesh;
        if (mesh == kNone) continue;
        DynamicInstance& i = frame.add(mesh, at * toMat4(toMatrix(tagTransform(*h.tag, model_->model.skeleton, joints_))));
        i.ownLamps = ownLamps_;
        if (!h.palette.empty()) frame.pose(i, h.palette.data(), h.palette.size());
    }
}

bool CastMember::tag(const Entity& self, const std::string& name, Mat4& out) const {
    if (!model_ || joints_.empty()) return false;
    for (const JointTag& t : model_->model.def.tags)
        if (sameName(t.name, name)) return out = placeOf(self, scale_) * toMat4(toMatrix(tagTransform(t, model_->model.skeleton, joints_))), true;
    return false;
}

bool CastMember::standing(const Entity& self, GamePart::Standing& out) const {
    if (!model_ || joints_.empty() || lowerName(model_->model.def.name).compare(0, 7, "player/") == 0) return false;  // only a pair of hands
    const Skeleton& s = model_->model.skeleton;
    const auto has = [&](const char* name) { const int j = s.find(name); return j >= 0 && size_t(j) < joints_.size(); };
    out = {};
    if (has("left_front_tire") && has("right_front_tire") && has("left_back_tire") && has("right_back_tire")) {
        const Vec3 lf = joint(self, "left_front_tire"), rf = joint(self, "right_front_tire"), lb = joint(self, "left_back_tire"), rb = joint(self, "right_back_tire");
        const Vec3 ahead = (lf + rf - lb - rb) * 0.25f, aside = (lf + lb - rf - rb) * 0.25f, up = normalize(cross(ahead, aside), {0, 0, 1});
        const float along = length(ahead), across = length(aside);
        if (along < 1 || across < 1) return false;
        out.feet = (lf + rf + lb + rb) * 0.25f - up * kTyre;
        out.half[0] = ahead * ((along + kOverhang) / along), out.half[1] = aside * (std::max(across - kInside, across * 0.5f) / across), out.half[2] = up * kBodyHalf;
        return true;
    }
    if (!has("leftfoot") || !has("rightfoot") || !has("head")) return false;
    const Vec3 l = joint(self, "leftfoot"), r = joint(self, "rightfoot");
    out.feet = (l + r) * 0.5f, out.feet.z = std::min(l.z, r.z) - kAnkle;
    return joint(self, "head").z - out.feet.z > kUpright;
}

Vec3 CastMember::joint(const Entity& self, const std::string& name) const {
    const int j = model_ ? model_->model.skeleton.find(name) : -1;
    if (j < 0 || size_t(j) >= joints_.size()) return self.origin;
    return transformPoint(placeOf(self, scale_), transformPoint(joints_[size_t(j)], {}));
}

}  // namespace rage::game
