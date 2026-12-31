#include "engine/game/story/people.h"

#include <algorithm>
#include <cmath>

#include "engine/game/world/entities_common2.h"
#include "engine/audio/sound_library.h"
#include "engine/formats/resources.h"
#include "engine/game/world/job_board.h"

namespace rage::game {
namespace {

constexpr float kPosedWithin = 1500;  // further off nobody sees or hears the player
constexpr float kStep = 1.0f / kTicksPerSecond;
constexpr float kFromBoard = 260;    // so far away one reads no more
constexpr float kWholeRoom = 1000, kReachInRoom = 600;
constexpr float kFade = 0.33f;       // the 10 frames that nearly all edges of the webs ask for
const float kMostLookYaw = radians(50), kMostLookPitch = radians(35);
const float kTurnRate = radians(170);
constexpr int kFaceChannel = 7;
constexpr float kSidestep = 12;      // a clip that goes less far is no step to another place

float angleBetween(float to, float from) { return std::remainder(to - from, 2 * kPi); }
float yawTo(Vec3 from, Vec3 to) { return std::atan2(to.y - from.y, to.x - from.x); }

// Tools and cups have no joints.
bool isStatic(const std::string& model) { return model.size() > 4 && model.compare(model.size() - 4, 4, ".lwo") == 0; }

// What a person has in the hand, as an md6 def or a static model (see isStatic); empty if it is nothing.
std::string heldModel(DeclLibrary& decls, const Entity& e, bool* rifle = nullptr, bool* left = nullptr) {
    for (const Field* i : e.fields.list("startingInventory")) {
        if (i->text("startSlot") != "EQUIPPED") continue;
        const std::string item = lowerName(i->text("inventoryDecl"));
        const Field* d = decls.find(item.compare(0, 7, "weapon/") == 0 ? "weapon" : "inventoryitem", item);
        if (!d) continue;
        if (rifle) *rifle = d->text("edit.animPrefix") == "rifle_";
        if (left) *left = d->text("edit.equipSlot") == "EQUIP_LEFT_HAND" || item.find("_left") != item.npos;
        if (d->boolean("edit.initiallyHidden")) return {};
        const std::string jointed = lowerName(d->text("edit.thirdPersonMD6")), rigid = lowerName(d->text("edit.thirdPersonStatic"));
        return jointed.empty() || jointed == "null" ? isStatic(rigid) ? rigid : std::string() : jointed;
    }
    return {};
}

// Neither asked about nor worked on: it is over as soon as he is met.
bool onApproach(DeclLibrary& decls, const std::string& job) {
    const Field* d = job.empty() ? nullptr : decls.find("job", job);
    return d && d->boolean("edit.giveAndCompleteOnApproach");
}

// Only keeps track of who to see next. Nothing in the data ends some of these, so talking to him does (a guess).
bool onlyToMeet(const Field& job) {
    const auto parts = job.list("edit.completion");
    return job.text("edit.jobType") == "JOBTYPE_SIMPLE" && !parts.empty() &&
           std::all_of(parts.begin(), parts.end(), [](const Field* c) { return c->text("completion") == "JOBCOMPLETE_JUSTDISPLAY"; });
}

}  // namespace

PeopleSources peopleFromGame(std::shared_ptr<const GameData> game, std::shared_ptr<ClipLibrary> clips, DeclLibrary& decls,
                             std::function<std::string(const std::string& key)> text) {
    PeopleSources s;
    s.text = std::move(text);
    s.clip = [clips](const Md6Def& def, const std::string& name) { return clips->find(def, name); };
    const auto sounds = std::make_shared<SoundLibrary>(makeGameSoundSource(*game), SoundLibrary::Options{false, 0});
    s.line = [game, sounds, &decls](const std::string& voiceOver, uint32_t pick, VoiceLine& out) {
        const Field* d = decls.find("voiceover", voiceOver);
        const std::vector<std::string> tracks = d ? d->names("edit.tracks") : std::vector<std::string>();
        if (tracks.empty()) return false;
        std::vector<uint8_t> bytes;
        std::string error;
        const GameData::Hit hit = game->find("voicetrack", lowerName(tracks[pick % tracks.size()]));
        // A few lines were not recorded in every language: then there is only the text, for as long as it takes in English.
        if (!hit || !game->read(hit, bytes, error) || !(parseVoiceTrack(bytes, game->language(), out, error) || parseVoiceTrack(bytes, "english", out, error))) return false;
        if (!out.sample.empty()) fitToRecording(out, float(sounds->seconds(out.sample, false)));
        return true;
    };
    return s;
}

std::vector<std::string> peopleModels(const World& level, DeclLibrary& decls) {
    std::set<std::string> names;
    for (const Entity& e : level.entities()) {
        if (!isFriendly(e)) continue;
        names.insert(lowerName(e.fields.text("renderModelInfo.model")));
        if (const std::string held = heldModel(decls, e); !isStatic(held)) names.insert(held);
    }
    names.erase("");
    return {names.begin(), names.end()};
}

// ---- One person.

std::shared_ptr<const AnimClip> Person::clip(People& all, const std::string& name) const {
    return model_ && all.sources_.clip && !name.empty() ? all.sources_.clip(model_->def, name) : nullptr;
}

const std::string& Person::clipName() const {
    static const std::string none;
    return player_.clip() ? player_.clip()->name() : none;
}

// Some poses look elsewhere than the entity: over the counter, out of the window behind it. The hips tell.
void Person::play(std::shared_ptr<const AnimClip> c, bool loop, float fade) {
    float turn = 0;
    if (const int hips = model_->skeleton.find("hips"); hips >= 0) {
        Pose pose;
        c->sample(c->lastFrame() / 2, model_->skeleton, pose);
        Quat now, bind;
        for (int j = hips; j >= 0; j = model_->skeleton.parents[size_t(j)])
            now = pose[size_t(j)].rotation * now, bind = model_->skeleton.bind[size_t(j)].rotation * bind;
        const Vec3 ahead = rotate(now * conjugate(bind), {1, 0, 0});
        if (length(Vec3{ahead.x, ahead.y, 0}) > 0.3f) turn = std::atan2(ahead.y, ahead.x);
    }
    clipYaw_ = std::fabs(turn) > radians(60) ? turn : 0;  // less is how one stands
    player_.play(std::move(c), loop, fade);
}

void Person::hideParts(World& world) {
    hidden_ = 0;
    const Entity* e = world.get(entity_);
    const std::vector<std::string> hidden = e && model_ ? hiddenMeshes(world, *e) : std::vector<std::string>();
    for (size_t i = 0; !hidden.empty() && i + 1 < 64 && i < model_->parts.size(); ++i)
        if (std::find(hidden.begin(), hidden.end(), lowerName(model_->parts[i].surface)) != hidden.end()) hidden_ |= uint64_t(2) << i;
}

// How somebody sits or stands from the start: "SITSTATE_11" is the node "idle_sit11" of the web, "STANDSTATE_12" is
// "idle12". Empty: nothing is said about it.
static std::string poseOf(const Entity& e, const Entity* place) {
    const auto pose = [](std::string state, std::string_view kind, const char* node) {
        if (state.size() <= kind.size() || state.size() > kind.size() + 3 || state.compare(0, kind.size(), kind) != 0) return std::string();
        state.erase(0, kind.size());
        return state.find_first_not_of("0123456789") == std::string::npos ? node + state : std::string();
    };
    const auto sits = [&](const std::string& state) { return pose(state, "SITSTATE_", "hands_relaxed/idle_sit"); };
    if (e.fields.text("actorEditable.bodyState") == "POSTURE_SITTING") {
        const std::string seat = sits(e.fields.text("actorEditable.sitState"));
        return seat.empty() ? "hands_relaxed/idle_sit" : seat;  // guess: the plain one if none is named
    }
    if (place)
        if (std::string seat = sits(place->fields.text("sitState")); !seat.empty()) return seat;
    return pose(e.fields.text("actorEditable.standState"), "STANDSTATE_", "hands_relaxed/idle");
}

// What somebody is to do from the start, until something else is asked of him: the first pose that his own script loops.
static std::string routineOf(const Entity& e) {
    for (const Field* a : e.fields.list("aiEditable.spawnSettings.actionScript")) {
        if (a->text("eventName").compare(0, 15, "action_LoopAnim") != 0) continue;
        for (const Field* p : a->list("parms"))
            if (std::string name = p->text("strVal"); !name.empty()) return name;
    }
    return {};
}

// The entity came into the level, or came back.
float heightOver(const std::function<bool(Vec3 at, float& height)>& floor, Vec3 feet) {
    constexpr float kHalf = 12, kMost = 20;  // as wide as he is for the level; further down it is a place he was not meant for
    float top = -1e9f;
    for (const Vec3& d : {Vec3{0, 0, 0}, Vec3{kHalf, kHalf, 0}, Vec3{-kHalf, kHalf, 0}, Vec3{kHalf, -kHalf, 0}, Vec3{-kHalf, -kHalf, 0}})
        if (float z; floor(feet + d, z)) top = std::max(top, z);
    const float down = feet.z - top;
    return down > 0 && down <= kMost ? down : 0;
}

void Person::begin(People& all, World& world) {
    const Entity& e = *world.get(entity_);
    Person fresh;
    fresh.entity_ = entity_;
    fresh.life_ = e.life;
    fresh.present_ = true;
    fresh.serves_ = serves_;
    fresh.name_ = all.sources_.text ? all.sources_.text(e.fields.text("npcName")) : e.fields.text("npcName");
    if (fresh.name_.empty())
        if (const std::string key = e.fields.text("subtitleName"); !key.empty()) fresh.name_ = all.sources_.text ? all.sources_.text(key) : key;
    fresh.talks_ = lowerName(e.fields.text("aiEditable.interactions.playerInteraction"));
    fresh.modelName_ = lowerName(e.fields.text("renderModelInfo.model"));
    fresh.portrait_ = e.fields.boolean("renderModelInfo.privateLightOnly");
    fresh.feet_ = e.origin;
    fresh.yaw_ = fresh.home_ = std::atan2(e.axis.x.y, e.axis.x.x);
    fresh.turns_ = !e.fields.boolean("aiEditable.movement.suppressBodyRotation") && e.className == "idAI2";
    *this = std::move(fresh);
    if (const Field* d = talks_.empty() ? nullptr : all.decls_.find("aiplayerinteraction", talks_)) {
        interactions_ = readInteractions(*d);
        for (Interaction& i : interactions_.list) i.name = talks_ + "#" + i.name;  // unique in the whole game
        markElsewhere(interactions_, all.decls_, e.fields.text("npcName"));
    }

    bool rifle = false, left = false;
    heldName_ = heldModel(all.decls_, e, &rifle, &left);
    baseWeb_ = e.fields.text("aiConstants.animation.animWebs.animWebs[0]");
    if (baseWeb_.empty()) baseWeb_ = e.fields.text("animWebParms.webDecl");
    const People::Kept kept = all.kept(e);
    // Of the action nodes it is sent to, the one where it is. When there are several, the group tells.
    const std::string group = kept.place.empty() ? e.fields.text("aiEditable.interactions.actionNodeGroup") : kept.place;
    const Entity* place = nullptr;
    const Vec3 start = e.fields.vector("spawnPosition");
    for (const std::string& t : e.targets) {
        const Entity* node = world.find(t);
        if (!node || node->className != "idActionNode") continue;
        const bool here = length(node->origin - e.origin) < 48, wanted = !group.empty() && sameName(node->fields.text("groupName"), group);
        if (here && (!place || (wanted && !sameName(place->fields.text("groupName"), group)))) place = node;
        if (length(node->origin - start) >= 48) stops_.push_back({node->name, node->origin, std::atan2(node->axis.x.y, node->axis.x.x)});
        else stops_.insert(stops_.begin(), {node->name, node->origin, std::atan2(node->axis.x.y, node->axis.x.x)});
    }
    // One who has a place stays there; only who starts out away from all of them goes about.
    if (stops_.empty() || length(stops_[0].at - start) < 48) stops_.clear();
    std::string idle = routineOf(e);
    if (!idle.empty() && nodeNamed(all, idle) < 0) idle.clear();
    if (!idle.empty()) turns_ = false;  // he is busy
    if (idle.empty()) idle = e.fields.text("animWebParms.initialWebNode");
    if (idle.empty()) {
        idle = poseOf(e, place);
        if (!idle.empty() && nodeNamed(all, idle) < 0) idle.clear();
    }
    if (idle.empty()) idle = rifle ? "rifle_relaxed/idle" : "hands_relaxed/idle";
    settle(all, place, idle);
    if (!kept.idle.empty() && !place)
        if (const int n = nodeNamed(all, kept.idle); n >= 0) setIdle(n);
    if (place && !stops_.empty()) stay_ = 5;
    pause_ = 2 + float(all.rng_() % 600) / 100;

    model_ = all.sources_.model ? all.sources_.model(modelName_) : nullptr;
    held_ = all.sources_.model && !heldName_.empty() && !isStatic(heldName_) ? all.sources_.model(heldName_) : nullptr;
    if (!model_) return;
    hideParts(world);
    if (held_ || isStatic(heldName_)) {
        hand_ = model_->def.tag(heldName_, left ? "left_hand" : "right_hand");
        if (!hand_) hand_ = model_->def.tag(heldName_, "");
    }
    if (held_) {
        std::vector<JointMatrix> own;
        modelMatrices(held_->skeleton, held_->skeleton.bind, own);
        skinningPalette(held_->skeleton, own, heldPalette_);
    }
    if (const JointGroup* g = model_->def.group("headTrackingGroup", "look")) look_ = jointShares(*g, model_->skeleton);
    const size_t joints = model_->skeleton.size();
    std::vector<uint8_t> moved(joints, 0);
    for (const std::string& s : all.shapeNames_) {
        shapes_.push_back(clip(all, s));
        for (size_t j = 0; shapes_.back() && j < joints; ++j)
            if (shapes_.back()->hasTrack(j)) moved[j] = uint8_t(maskWeight(model_->skeleton.groups[Skeleton::Mouth], j) * 255 + 0.5f);
    }
    mouth_ = std::move(moved);
    if (idle_ >= 0) {
        go(idle_);
        advance(all);
        // Not everybody in step.
        if (player_.clip()) player_.update(player_.clip()->seconds() * float(all.rng_() % 1000) / 1000);
    }
    setDown(all, world);
}

void Person::setDown(People& all, World& world) {
    const Entity* e = world.get(entity_);
    const AnimClip* c = player_.clip();
    if (!c || !all.sources_.floor || world.get(e->bindParent)) return;
    // Only who stands: a seat holds up whoever sits.
    const Legs& legs = all.steps_.legs(model_->skeleton);
    if (!legs.whole) return;
    Pose pose;
    std::vector<JointMatrix> joints;
    c->sample(0, model_->skeleton, pose);
    modelMatrices(model_->skeleton, pose, joints);
    const auto height = [&](int joint) { return joints[size_t(joint)].m[11]; };
    const float hip = height(legs.leg[0].hip), toe = std::min(height(legs.leg[0].toe) - legs.toeHeight[0], height(legs.leg[1].toe) - legs.toeHeight[1]);
    if (hip < 30 || std::fabs(toe) > 4) return;
    const float down = heightOver(all.sources_.floor, feet_);
    if (down < 0.5f) return;
    feet_.z -= down;
    world.setTransform(entity_, feet_, e->axis);
}

void Person::go(int node) {
    if (!web_ || node < 0) return;
    if (at_ < 0)
        way_.assign(1, node);
    else
        way_ = web_->path(at_, node);
}

// Goes on to the next node when the present clip has done its part.
void Person::advance(People& all) {
    if (gesturing_) {
        if (!player_.finished()) return;
        gesturing_ = false;
        if (at_ < 0 || !way_.empty()) return;
        if (std::shared_ptr<const AnimClip> c = clip(all, web_->node(at_).clip)) play(std::move(c), web_->node(at_).loops, 0.25f);
    }
    while (!way_.empty()) {
        if (at_ >= 0 && !web_->node(at_).loops && !player_.finished()) return;
        at_ = way_.front();
        way_.erase(way_.begin());
        const AnimWeb::Node& n = web_->node(at_);
        node_ = n.name;
        std::shared_ptr<const AnimClip> c = clip(all, n.clip);
        if (!c) continue;  // many clips are not in the archive
        play(std::move(c), n.loops, kFade);
        return;
    }
}

void Person::say(People& all, const std::string& voiceOver, Reason why) {
    silence(all);
    why_ = why;
    inLine_ = 0;
    nextGesture_ = 0;
    line_ = VoiceLine();
    // Without a recording the line counts as said: `speaking_` stays, and the next step ends it.
    if (!voiceOver.empty() && all.sources_.line) all.sources_.line(voiceOver, uint32_t(all.rng_()), line_);
    speaking_ = true;
    if (!line_.sample.empty()) all.cue(*this, line_.sample);
    if (!line_.gesture.empty()) line_.gestures.insert(line_.gestures.begin(), {0, line_.gesture, 0, 0.25f, 0.25f});
    if (talkNode_ >= 0 && at_ != talkNode_ && poseNode_ < 0 && !walking() && !line_.textKey.empty()) accent_ = -1, go(talkNode_);
}

void Person::silence(People& all) {
    if (speaking_ && !line_.sample.empty()) all.cue(*this, {});
    speaking_ = false;
    face_ = nullptr;
}

// Starts what a press of the use button asks for.
void Person::talk(People& all, World& world) {
    using What = TalkChoice::What;
    TalkChoice c = chooseTalk(interactions_, world.jobs(), all.story_.query(), all.story_.heard());
    // From a little further off, what coming near would have done is done now.
    for (size_t n = 0; n < interactions_.list.size() && c.what == What::Offer && byApproach(all.decls_, c.item->job); ++n) {
        const std::string job = c.item->job;
        world.applyJob(job, JobState::Accepted);
        world.applyJob(job, JobState::Completed);
        c = chooseTalk(interactions_, world.jobs(), all.story_.query(), all.story_.heard());
    }
    // Work that is under way may be to buy something from him.
    if (serves_ && (c.what == What::Nothing || ((c.what == What::Message || c.what == What::Progress) && !c.item->noShop))) all.served_ = entity_;
    if (c.what == What::Nothing && !all.circuitsOf(world, entity_).empty()) all.raceCall_ = entity_;
    if (!c.item) return;
    item_ = greeted_ = c.item->name;
    switch (c.what) {
        case What::Nothing: break;
        case What::Message: say(all, c.item->messageVo, Reason::Message); break;
        case What::Offer: say(all, c.item->offerVo, Reason::Offer); break;
        case What::Outfits: say(all, c.item->messageVo, Reason::Outfits); break;
        case What::Progress: say(all, c.item->progressVo, Reason::Progress); break;
        case What::Complete: {
            // Paid at once, so that walking off in the middle loses nothing. The change may take this very
            // person away, but only when the level is loaded again.
            const std::string vo = c.item->completeVo;
            world.applyJob(c.item->job, JobState::Completed);
            say(all, vo, Reason::Complete);
            break;
        }
    }
}

// Some jobs only are to talk to somebody. They name him, but he has nothing to say about them.
void Person::heardOut(People& all, World& world) {
    const Entity* e = world.get(entity_);
    const std::string who = e ? e->fields.text("npcName") : "";
    if (who.empty()) return;
    std::vector<std::string> over;
    for (const auto& [job, state] : world.jobs().states()) {
        const Field* d = state == JobState::ReadyToTurnIn || state == JobState::Accepted ? all.decls_.find("job", job) : nullptr;
        if (!d || (state == JobState::Accepted && !onlyToMeet(*d)) || d->text("edit.completeNPCName") != who) continue;
        const auto about = [&, name = job](const Interaction& i) { return i.job == name; };
        if (std::none_of(interactions_.list.begin(), interactions_.list.end(), about)) over.push_back(job);
    }
    for (const std::string& job : over) world.applyJob(job, JobState::Completed);
}

void Person::lineOver(People& all, World& world) {
    const Reason why = why_;
    silence(all);
    why_ = Reason::None;
    if (why == Reason::Scene) return;  // it knows by itself how to go on
    const Interaction* i = nullptr;
    for (const Interaction& x : interactions_.list)
        if (x.name == item_) i = &x;
    if (!i) return;
    if (why == Reason::Message || why == Reason::Offer) heardOut(all, world);
    if ((why == Reason::Message || why == Reason::Progress) && !all.circuitsOf(world, entity_).empty()) all.raceCall_ = entity_;
    if (why == Reason::Message) {
        if (!i->gameState.empty()) all.story_.setGameState(i->gameState, 1);
        if (i->messageOnce) all.story_.heard().insert(i->name);
        world.activateByName(i->trigger, world.player());
        showErrand(all, world, *i, {});
    } else if (why == Reason::Outfits) {
        outfit_ = 0;
        showOutfit(all, *i);
    } else if (why == Reason::Offer && !i->endVo.empty()) {
        say(all, i->endVo, Reason::End);
    } else if (why == Reason::Offer || why == Reason::End) {
        const Field* job = all.decls_.find("job", i->job);
        // Spelled like that. And there is nothing to ask about what only keeps track.
        if (job && (job->boolean("edit.aiAcceptImmediatly") || job->text("edit.jobType") == "JOBTYPE_DATAMANAGEMENT")) {
            world.applyJob(i->job, onApproach(all.decls_, i->job) ? JobState::Completed : JobState::Accepted);
            say(all, i->byeVo, Reason::Bye);
            return;
        }
        waiting_ = true;
        const auto text = [&](const std::string& key) { return all.sources_.text ? all.sources_.text(key) : key; };
        all.offer_ = JobOffer{i->job, text(world.jobs().jobName(i->job)), text(world.jobs().jobSummary(i->job)), name_, {}};
        all.offering_ = entity_;
    }
}

// The first after `after` that can be taken now.
void Person::showErrand(People& all, World& world, const Interaction& i, const std::string& after) {
    const bool again = i.errands.empty();
    const std::vector<std::string>& jobs = again ? i.again : i.errands;
    auto next = jobs.begin();
    if (!after.empty()) next = std::find(jobs.begin(), jobs.end(), after), next += next != jobs.end();
    next = std::find_if(next, jobs.end(), [&](const std::string& job) { return world.jobs().available(job, all.story_.query(), again); });
    if (next == jobs.end()) return;
    const auto text = [&](const std::string& key) { return all.sources_.text && !key.empty() ? all.sources_.text(key) : key; };
    waiting_ = true;
    all.offer_ = JobOffer{*next, text(world.jobs().jobName(*next)), text(world.jobs().jobSummary(*next)), name_, {}};
    all.offering_ = entity_;
}

void Person::showOutfit(People& all, const Interaction& i) {
    if (i.outfits.empty()) return;
    const Interaction::Outfit& o = i.outfits[outfit_ % i.outfits.size()];
    const Field* d = all.decls_.find("playerarmor", o.item);
    const auto text = [&](const char* key) {
        const std::string name = d ? d->text(key) : std::string();
        return all.sources_.text && !name.empty() ? all.sources_.text(name) : name;
    };
    waiting_ = true;
    all.offer_ = JobOffer{i.outfitJob, text("edit.displayName"), text("edit.description"), name_, o.item};
    all.offering_ = entity_;
}

void Person::step(People& all, World& world, const Listener& who, float dt) {
    const Entity* e = world.get(entity_);
    if (!e || !e->present()) {
        if (present_) silence(all);
        if (all.offering_ == entity_) all.offer_.reset(), all.offering_ = kNoEntity;
        present_ = false;
        return;
    }
    if (!present_ || life_ != e->life) begin(all, world);
    age_ += dt;
    // As the last step left him, before anything of this one comes to it. Where every step is drawn he has that already.
    if (length(who.feet - feet_) < kPosedWithin) palette();
    feet_ = e->origin;
    carried_.reset();
    if (world.get(e->bindParent)) carried_ = e->axis, yaw_ = home_ = std::atan2(e->axis.x.y, e->axis.x.x);
    if (Entity* self = world.get(entity_); self->actor) self->actor->yaw = yaw_;

    const Vec3 d{who.feet.x - feet_.x, who.feet.y - feet_.y, 0};
    const float away = length(d) + std::fabs(who.feet.z - feet_.z);
    // Never somebody who can still be talked to: he would be silenced at once, however often he is asked.
    if (away > interactions_.departureRadius && (length(d) > kTalkReach + 16 || std::fabs(who.feet.z - feet_.z) > 116)) {
        near_ = false;
        // Some let go of a listener sooner than one can speak to them.
        const auto finishes = [&](const Interaction& i) { return i.finishes && i.name == item_; };
        const bool cut = speaking_ && why_ != Reason::Scene && std::none_of(interactions_.list.begin(), interactions_.list.end(), finishes);
        if (away > kTalkReach + 40 && (cut || waiting_)) {
            silence(all);
            waiting_ = false;
            why_ = Reason::None;
            if (all.offering_ == entity_) all.offer_.reset(), all.offering_ = kNoEntity;
        }
    } else if (away < interactions_.approachRadius && !near_ && !talks_.empty() && (!who.sees || who.sees(who.eye, head()))) {
        near_ = true;
        const TalkChoice c = chooseTalk(interactions_, world.jobs(), all.story_.query(), all.story_.heard());
        const bool news = c.what == TalkChoice::What::Offer || c.what == TalkChoice::What::Message;
        if (c.what == TalkChoice::What::Offer && byApproach(all.decls_, c.item->job) && !all.kept(*e).ignores) {
            // To come near is all of it. When he is busy it has to wait.
            if (acting_ || speaking_ || waiting_) {
                near_ = false;
            } else {
                const std::string job = c.item->job;
                greeted_ = item_ = c.item->name;
                if (!c.item->approachVo.empty()) say(all, c.item->approachVo, Reason::Greeting);
                world.applyJob(job, JobState::Accepted);
                world.applyJob(job, JobState::Completed);
            }
        } else if (news && !acting_ && !all.kept(*e).ignores && !c.item->approachVo.empty() && greeted_ != c.item->name && !speaking_ && !waiting_) {
            greeted_ = item_ = c.item->name;
            say(all, c.item->approachVo, Reason::Greeting);
            if (c.what == TalkChoice::What::Offer && onApproach(all.decls_, c.item->job)) world.applyJob(c.item->job, JobState::Completed);
        }
    }
    // The script of a scene knows how long its lines are and has to come out the same.
    if (speaking_ && !(who.skipping && why_ != Reason::Scene)) {
        inLine_ += dt;
        for (; nextGesture_ < line_.gestures.size() && line_.gestures[nextGesture_].start <= inLine_; ++nextGesture_) {
            const VoiceLine::Gesture& g = line_.gestures[nextGesture_];
            const std::shared_ptr<const AnimClip> c = clip(all, g.clip);
            if (!c) continue;
            if (g.channel != kFaceChannel && !c->additive() && walking()) continue;
            if (g.channel == kFaceChannel || c->additive()) {
                face_ = c, faceFrame_ = 0;
            } else {
                play(c, false, clampf(g.fadeIn, 0.1f, 0.6f));
                gesturing_ = true;
                accent_ = -1;
                if (poseNode_ >= 0) at_ = poseNode_, node_ = web_->node(at_).name, way_.clear();
                else if (talkNode_ >= 0) at_ = talkNode_, node_ = web_->node(at_).name, way_.clear();
            }
        }
        if (inLine_ >= line_.seconds) lineOver(all, world);
    }
    gaze_.reset();
    if (!focus_.empty())
        if (Entity* f = world.find(focus_)) {
            Person* other = all.find(f->id);
            gaze_ = f->id == world.player() ? who.eye : other && other != this ? other->head() : f->origin;
        }
    if (!acting_ && !speaking_ && !waiting_) roam(all, world, dt);
    if (walking()) walk(all, world, who, dt);
    animate(all, dt, who);
    shift(all, world);
}

// A scene may have him step aside with a clip, and count on it: somebody else has to get past him.
void Person::shift(People& all, World& world) {
    const RigidTransform moved = std::exchange(moved_, {});
    const AnimClip* c = player_.clip();
    if (!inScene_ || walking() || gesturing_ || poseNode_ < 0 || !c || player_.looping()) return;
    const Vec3 whole = c->root(c->lastFrame()).translation;
    if (length(Vec3{whole.x, whole.y, 0}) < kSidestep) return;
    const float turn = 2 * std::atan2(moved.rotation.z, moved.rotation.w);
    if (lengthSq(moved.translation) < 1e-8f && std::fabs(turn) < 1e-5f) return;
    Vec3 to = feet_ + transformPoint(Mat4::rotationZ(yaw_), Vec3{moved.translation.x, moved.translation.y, 0});
    if (float height; all.sources_.floor) {
        if (!all.sources_.floor(to, height)) return;  // not off the edge of anything
        to.z = height;
    }
    feet_ = to;
    yaw_ = home_ = std::remainder(yaw_ + turn, 2 * kPi);
    world.setTransform(entity_, to, Axis::fromAngles(0, yaw_ * 180 / kPi, 0));
}

void Person::animate(People& all, float dt, const Listener& who) {
    const bool busy = speaking_ || waiting_;
    // Turn on the spot when the head alone cannot reach.
    const Vec3 seen = gaze_ ? *gaze_ : who.eye;
    const float to = yawTo(feet_, seen), off = angleBetween(to, facing());
    const bool face = turns_ && !walking() && (gaze_ || inScene_ ? focusBody_ : near_ && busy);
    if (face && std::fabs(off) > kMostLookYaw) turning_ = true;
    const float want = face ? off : angleBetween(home_, yaw_);
    if (face ? turning_ : std::fabs(want) > 1e-4f) yaw_ += clampf(want, -kTurnRate * dt, kTurnRate * dt);
    if (std::fabs(want) < 0.05f) turning_ = false;

    const auto finished = [&](int n) { return at_ == n && way_.empty() && !gesturing_ && player_.finished(); };
    if (poseNode_ >= 0 && once_ && web_ && finished(poseNode_)) poseNode_ = -1;
    gone_ += (std::min(length(Vec3{feet_.x - was_.x, feet_.y - was_.y, 0}) / dt, 2 * std::max(pace_, 1.0f)) - gone_) * (1 - std::exp(-12 * dt));
    was_ = feet_;
    pauses_ = walking() && walkNode_ >= 0 && gone_ < (pauses_ ? 0.35f : 0.12f) * pace_ && (pauses_ || at_ == walkNode_);
    player_.speed = 1;
    if (pauses_ && web_ && idle_ >= 0) {
        // Somebody is in his way. He does not tread the ground meanwhile.
        if (at_ == walkNode_) {
            at_ = idle_, way_.clear(), node_ = web_->node(at_).name;
            if (std::shared_ptr<const AnimClip> c = clip(all, web_->node(at_).clip)) play(std::move(c), true, 0.25f);
        }
    } else if (walking() && walkNode_ >= 0) {
        if (at_ == walkNode_ && pace_ > 0) player_.speed = clampf(gone_ / pace_, 0.35f, 1);
        if (at_ != walkNode_ && (way_.empty() || way_.back() != walkNode_)) accent_ = -1, gesturing_ = false, way_.assign(1, walkNode_);
        // Straight into it: the way through the web may take long.
        if (at_ != walkNode_ && web_) {
            at_ = walkNode_, way_.clear(), node_ = web_->node(at_).name;
            if (std::shared_ptr<const AnimClip> c = clip(all, web_->node(at_).clip)) play(std::move(c), true, 0.25f);
        }
    } else if (poseNode_ >= 0) {
        if (at_ != poseNode_ && way_.empty() && !gesturing_) go(poseNode_);
    } else if (!busy && web_ && idle_ >= 0) {
        if (accent_ < 0) {
            if (at_ != idle_ && way_.empty() && !gesturing_) go(idle_);
            pause_ -= dt;
            if (at_ == idle_ && way_.empty() && !gesturing_ && pause_ <= 0 && !accents_.empty()) {
                const size_t first = all.rng_() % accents_.size();
                for (size_t i = 0; i < accents_.size() && accent_ < 0; ++i)
                    if (const size_t a = (first + i) % accents_.size(); accents_[a].ready <= age_) accent_ = int(a);
                pause_ = 1;
                if (accent_ >= 0) {
                    const Accent& a = accents_[size_t(accent_)];
                    hold_ = a.least + (a.most - a.least) * float(all.rng_() % 1000) / 1000;
                    go(a.node);
                }
            }
        } else if (Accent& a = accents_[size_t(accent_)]; way_.empty() && at_ == a.node) {
            hold_ -= dt;
            if (web_->node(at_).loops ? hold_ <= 0 : player_.finished()) {
                a.ready = age_ + a.every;
                accent_ = -1;
                pause_ = 2 + float(all.rng_() % 400) / 100;
                go(idle_);
            }
        }
    } else if (busy && talkNode_ >= 0 && at_ != talkNode_ && way_.empty() && !gesturing_ && !line_.textKey.empty()) {
        go(talkNode_);
    }
    if (web_) advance(all);
    moved_ = player_.update(dt);  // counts only in scenes, see shift(); else they stay in place
    if (face_ && (faceFrame_ += dt * float(std::max(1, face_->framesPerSecond()))) > face_->lastFrame()) face_ = nullptr;

    float yaw = 0, pitch = 0;
    const bool looks = mayLook_ && !walking() && (near_ || gaze_) && (accent_ < 0 || accents_[size_t(accent_)].looks);
    if (const float now = angleBetween(to, facing()); looks && std::fabs(now) < radians(100)) {
        const Vec3 h = head();
        yaw = clampf(now, -kMostLookYaw, kMostLookYaw);
        pitch = clampf(std::atan2(seen.z - h.z, std::max(1.0f, length(Vec3{seen.x - h.x, seen.y - h.y, 0}))), -kMostLookPitch, kMostLookPitch);
    }
    const float ease = 1 - std::exp(-5 * dt);
    lookYaw_ += (yaw - lookYaw_) * ease, lookPitch_ += (pitch - lookPitch_) * ease;
    posed_ = false;
    if (!model_ || !player_.clip() || carried_) return stance_.letGo(dt);
    const Skeleton& skeleton = model_->skeleton;
    legs_ = &all.steps_.legs(skeleton);
    stance_.step(*legs_, skeleton, all.steps_.at(*player_.clip(), skeleton, player_.frame()), !(walking() && !pauses_) && player_.looping(), {feet_, yaw_}, {}, dt,
               [&](Pose& p) { player_.pose(skeleton, p); }, all.sources_.ground);
}

// Whoever is out of view, or in a program that draws nothing, has eyes as well: whether they see the player depends on it.
Vec3 Person::head() {
    palette();
    if (model_ && !joints_.empty())
        if (const JointGroup* g = model_->def.group("focusGroup", "look_focus"); g && !g->members.empty())
            if (const int j = model_->skeleton.find(g->members[0].joint); j >= 0 && size_t(j) < joints_.size())
                return feet_ + transformPoint(Mat4::rotationZ(yaw_), transformPoint(joints_[size_t(j)], {}));
    return feet_ + Vec3{0, 0, 72};
}

const std::vector<JointMatrix>* Person::palette() {
    if (!model_) return nullptr;
    if (posed_) return &palette_;
    posed_ = true;
    const Skeleton& skeleton = model_->skeleton;
    Pose pose;
    player_.pose(skeleton, pose);
    if (face_ && face_->additive()) {
        Pose change;
        face_->sample(faceFrame_, skeleton, change);
        addPose(pose, change, 1);
    }
    if (speaking_) {
        // Mix the mouth shapes of this moment by their strength; what is left to 1 stays as the clip has it.
        Pose mouth, one;
        float total = 0;
        for (const VoiceLine::Viseme& v : line_.visemes) {
            if (v.start > inLine_) break;
            const float t = inLine_ - v.start;
            if (t >= v.seconds || v.shape < 0 || size_t(v.shape) >= shapes_.size() || !shapes_[size_t(v.shape)]) continue;
            const float in = std::min(v.fadeIn, v.seconds);
            const float w = v.weight * (t < in ? t / in : (v.seconds - t) / std::max(1e-3f, v.seconds - in));
            if (!(w > 0)) continue;
            shapes_[size_t(v.shape)]->sample(0, skeleton, one);
            total += w;
            if (mouth.empty())
                mouth = one;
            else
                blendPose(mouth, one, w / total);
        }
        if (!mouth.empty()) blendPose(pose, mouth, std::min(total, 1.0f), mouth_);
    }
    if (!look_.empty() && std::fabs(lookYaw_) + std::fabs(lookPitch_) > 0.01f)
        turnJoints(skeleton, pose, look_, axisAngle({0, 0, 1}, lookYaw_) * axisAngle({0, 1, 0}, -lookPitch_));
    if (legs_) stance_.apply(*legs_, skeleton, pose, {feet_, yaw_});
    modelMatrices(skeleton, pose, joints_);
    skinningPalette(skeleton, joints_, palette_);
    return &palette_;
}

// ---- Everybody.

People::People(PeopleSources sources, Story& story, DeclLibrary& decls, uint32_t seed)
    : sources_(std::move(sources)), story_(story), decls_(decls), rng_(seed) {
    if (const Field* d = decls_.find("visemeset", "slowdrawl"))  // the one that all lines use
        if (const Field* list = d->find("visemes"))
            for (const Field& v : list->children) shapeNames_.push_back(v.text("alias"));
}

std::shared_ptr<const AnimWeb> People::web(const std::string& name) {
    const auto [it, fresh] = webs_.try_emplace(lowerName(name));
    if (fresh)
        if (const Field* d = decls_.find("animweb", it->first)) it->second = std::make_shared<AnimWeb>(*d);
    return it->second;
}

void People::beginAll(World& world) {
    // Also who is not there yet: that depends on how far the story is.
    for (Person& p : people_)
        if (world.get(p.entity_)) p.begin(*this, world);
}

void readPeople(World& level, PeopleSources sources, DeclLibrary& decls) {
    Story story(decls);
    People all(std::move(sources), story, decls);
    all.enter(level);
    all.beginAll(level);
}

void People::enter(World& world) {
    people_.clear();
    steps_ = {};
    cues_.clear();
    offer_.reset();
    offering_ = usable_ = board_ = kNoEntity;
    voices_.clear(), scenes_.clear(), kept_.clear();
    switches_.clear(), switched_ = -1;
    for (const Entity& e : world.entities())
        if (isScene(e)) scenes_.push_back(e.id);
        else if (e.className == "idTarget_HideShowMesh") switches_.push_back(e.id);
    keptAs_ = "people " + world.map();
    if (const auto it = story_.extras().find(keptAs_); it != story_.extras().end()) {
        StateIo io(it->second);
        io.map(kept_, [&](Kept& k) { io.io(k.ignores), io.io(k.idle), io.io(k.place); });
        if (io.failed() || io.left()) kept_.clear();
    }
    // Also those in layers that are off: a job may bring them in.
    for (const Entity& e : world.entities())
        if (isFriendly(e)) people_.emplace_back().entity_ = e.id;
}

void People::cue(Person& p, const std::string& sample) { cues_.push_back({p.entity_, sample, p.head(), p.why_ != Person::Reason::Greeting && p.why_ != Person::Reason::Bye, kNoEntity}); }

Person* People::find(EntityId entity) {
    for (Person& p : people_)
        if (p.entity_ == entity) return &p;
    return nullptr;
}

void People::step(World& world, const Listener& player) {
    who_ = player;
    usable_ = kNoEntity;
    int turn = 0;
    for (const EntityId id : switches_)
        if (const Entity* e = world.get(id))
            if (const auto* s = dynamic_cast<const MeshSwitchLogic*>(e->logic.get())) turn = std::max(turn, int(s->turn()));
    if (turn != std::exchange(switched_, turn))
        for (Person& p : people_) p.hideParts(world);
    float best = 0.7f;
    const Vec3 ahead{std::cos(player.yaw), std::sin(player.yaw), 0};
    for (Person& p : people_) {
        p.step(*this, world, player, kStep);
        if (!p.present_ || p.waiting_ || offer_ || (p.acting_ && !p.speaking_)) continue;
        const Vec3 d{p.feet_.x - player.feet.x, p.feet_.y - player.feet.y, 0};
        // Whoever listens to the whole room stands behind glass or machines.
        if (length(d) > (p.interactions_.approachRadius > kWholeRoom ? kReachInRoom : kTalkReach) || std::fabs(p.feet_.z - player.feet.z) > 100) continue;
        const float facing = dot(normalize(d), ahead);
        if (facing <= best) continue;
        if (!p.speaking_ && !p.serves_ && chooseTalk(p.interactions_, world.jobs(), story_.query(), story_.heard()).what == TalkChoice::What::Nothing && circuitsOf(world, p.entity_).empty()) continue;
        if (player.sees && !player.sees(player.eye, p.head())) continue;
        best = facing;
        usable_ = p.entity_;
    }
    // Walking off from a board is an answer too.
    if (const Entity* b = board_ == kNoEntity ? nullptr : world.get(board_); board_ != kNoEntity && (!b || !b->present() || length(Vec3{b->origin.x - player.feet.x, b->origin.y - player.feet.y, 0}) > kFromBoard))
        offer_.reset(), board_ = kNoEntity;
    playScenes(world);
}

void People::use(World& world) {
    Person* p = find(usable_);
    if (!p || !p->present_ || p->waiting_) return;
    if (p->speaking_ && p->why_ != Person::Reason::Greeting)
        p->lineOver(*this, world);  // next
    else
        p->talk(*this, world);
}

void People::serve(EntityId entity) {
    if (Person* p = find(entity)) p->serves_ = true;
}
std::vector<std::string> People::circuitsOf(World& world, EntityId entity) {
    std::vector<std::string> all;
    if (const Person* p = find(entity))
        for (const Interaction& i : p->interactions_.list)
            if (!i.circuits.empty() && isOpen(i, world.jobs(), story_.query())) all.insert(all.end(), i.circuits.begin(), i.circuits.end());
    return all;
}
void People::cutShort(World& world, EntityId entity) {
    if (Person* p = find(entity); p && p->speaking_ && (p->why_ == Person::Reason::Message || p->why_ == Person::Reason::Progress)) p->lineOver(*this, world);
}

void People::answer(World& world, bool accept) {
    if (!offer_) return;
    const std::string job = offer_->job, item = offer_->item;
    Person* p = find(offering_);
    if (!item.empty()) {
        const Interaction* from = nullptr;
        if (p)
            for (const Interaction& i : p->interactions_.list)
                if (i.name == p->item_) from = &i;
        if (from && !accept) return ++p->outfit_, p->showOutfit(*this, *from);
        offer_.reset();
        offering_ = kNoEntity;
        if (!from) return;
        p->waiting_ = false;
        story_.receive(item, 1);
        world.applyJob(job, JobState::ReadyToTurnIn);
        for (const Interaction::Outfit& o : from->outfits)
            if (o.item == item) p->say(*this, o.responseVo, Person::Reason::Bye);
        return;
    }
    offer_.reset();
    offering_ = kNoEntity;
    if (p) p->waiting_ = false;
    if (const EntityId board = std::exchange(board_, kNoEntity); board != kNoEntity && !accept) {
        board_ = board;
        return nextOnBoard(world, job);
    }
    if (!accept) {
        if (p)
            for (const Interaction& i : p->interactions_.list)
                if (i.name == p->item_ && std::find(i.errands.begin(), i.errands.end(), job) != i.errands.end()) p->showErrand(*this, world, i, job);
        return;
    }
    if (p)
        for (const Interaction& i : p->interactions_.list)
            if (i.name == p->item_ && std::find(i.again.begin(), i.again.end(), job) != i.again.end()) world.jobs().takeAgain(job);
    world.applyJob(job, JobState::Accepted);
    if (!p) return;
    for (const Interaction& i : p->interactions_.list)
        if (i.name == p->item_) return p->say(*this, i.byeVo, Person::Reason::Bye);
}

void People::readBoard(World& world, EntityId board) {
    if (offer_) return;
    board_ = board;
    nextOnBoard(world, {});
}

// The one after `after`, by the order of the board; nothing more after the last.
void People::nextOnBoard(World& world, const std::string& after) {
    const Entity* b = world.get(board_);
    const std::vector<std::string> jobs = b ? jobsOnBoard(world, *b) : std::vector<std::string>();
    auto next = jobs.begin();
    if (!after.empty()) {
        next = std::find(jobs.begin(), jobs.end(), after);
        if (next != jobs.end()) ++next;
    }
    if (next == jobs.end()) return void(board_ = kNoEntity);
    const auto text = [&](const std::string& key) { return sources_.text && !key.empty() ? sources_.text(key) : key; };
    offer_ = JobOffer{*next, text(world.jobs().jobName(*next)), text(world.jobs().jobSummary(*next)), text(b->fields.text("displayName")), {}};
}

Vec3 People::nearest(const Voice& v) const {
    Vec3 best = v.at;
    for (const Loudspeaker& l : v.others)
        if (lengthSq(l.at - who_.feet) < lengthSq(best - who_.feet)) best = l.at;
    return best;
}

bool People::heard(const Voice& v) const {
    const auto reaches = [&](Vec3 at, float reach) { return !(reach > 0) || lengthSq(at - who_.feet) < reach * reach; };
    return reaches(v.at, v.reach) || std::any_of(v.others.begin(), v.others.end(), [&](const Loudspeaker& l) { return reaches(l.at, l.reach); });
}

Subtitle People::subtitle() const {
    // Of several the nearest. One that is as good as over gives way to the next, and of a loudspeaker the last one counts.
    const auto rank = [&](Vec3 at, const VoiceLine& line, float in) { return length(at - who_.feet) + (line.seconds - in < std::min(1.0f, 0.3f * line.seconds) ? 1e6f : 0.0f); };
    const auto gone = [](const VoiceLine& line, float in) { return line.shown > 0 && in > line.shown; };
    const Person* near = nullptr;
    const Voice* voice = nullptr;
    float best = 0;
    for (const Person& p : people_)
        if (const float r = rank(p.feet_, p.line_, p.inLine_); p.present_ && p.speaking_ && !p.line_.textKey.empty() && !gone(p.line_, p.inLine_) && (!near || r < best)) near = &p, best = r;
    for (const Voice& v : voices_)
        if (const float r = rank(nearest(v), v.line, v.in); v.held <= 0 && heard(v) && !v.line.textKey.empty() && !gone(v.line, v.in) && ((!near && !voice) || r < best || (voice && r <= best))) voice = &v, best = r;
    if (voice) {
        const Voice& v = *voice;
        return {v.name, subtitlePart(sources_.text ? sources_.text(v.line.textKey) : v.line.textKey, v.line, v.in), v.line.sample};
    }
    if (!near) return {};
    return {near->name_, subtitlePart(sources_.text ? sources_.text(near->line_.textKey) : near->line_.textKey, near->line_, near->inLine_), near->line_.sample};
}

void People::draw(DynamicFrame& frame, const std::function<uint32_t(const std::string& def)>& meshOf, const Vec3* eye) {
    // Who does not walk through him never gets nearer than about 30. Out again a little later, or he would flicker at the edge.
    constexpr float kInside = 18, kOutside = 22, kHigh = 80;
    for (Person& p : people_) {
        if (!p.present_ || !p.model_) continue;
        const Vec3 off = eye ? *eye - p.feet_ : Vec3{};
        p.around_ = eye && !p.carried_ && off.z > 0 && off.z < kHigh && std::hypot(off.x, off.y) < (p.around_ ? kOutside : kInside);
        if (p.around_) continue;
        const uint32_t mesh = meshOf(p.modelName_);
        const std::vector<JointMatrix>* palette = p.palette();
        if (mesh == kNone || !palette) continue;
        Mat4 at = Mat4::translation(p.feet_) * Mat4::rotationZ(p.yaw_);
        if (p.carried_) {
            const Vec3 rows[3] = {p.carried_->x, p.carried_->y, p.carried_->z};
            for (int i = 0; i < 3; ++i) at.m[i * 4] = rows[i].x, at.m[i * 4 + 1] = rows[i].y, at.m[i * 4 + 2] = rows[i].z;
        }
        DynamicInstance& body = frame.add(mesh, at);
        frame.pose(body, palette->data(), palette->size());
        body.hidden = p.hidden_, body.portrait = p.portrait_;
        if (!p.hand_) continue;
        const uint32_t held = meshOf(p.heldName_);
        if (held == kNone) continue;
        DynamicInstance& i = frame.add(held, at * toMat4(toMatrix(tagTransform(*p.hand_, p.model_->skeleton, p.joints_))));
        i.portrait = p.portrait_;
        if (p.held_) frame.pose(i, p.heldPalette_.data(), p.heldPalette_.size());
    }
}

}  // namespace rage::game
