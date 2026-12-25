#include "engine/game/story/story.h"

#include <algorithm>
#include <cmath>

#include "engine/game/world/entities.h"

namespace rage::game {
namespace {

// The job that sets up a new game: it turns on the layers the campaign begins with.
constexpr const char* kStartJob = "jobs/support/support_game_start";
constexpr const char* kFirstTalk = "jobs/wasteland1/hagar/hidden/talk_to_dan_1";  // what the opening leaves accepted
constexpr size_t kMaxNotices = 64;
constexpr int kMostItems = 1000000000;

// The decl of something that can be carried: "weapon/pistol" is of the type "weapon", "inventory/..." of one of
// several types.
const Field* itemDecl(DeclLibrary& decls, const std::string& name) {
    const std::string type = name.substr(0, name.find('/'));
    if (type != "inventory") return decls.find(type, name);
    for (const char* t : {"inventoryitem", "health", "key"})
        if (const Field* d = decls.find(t, name)) return d;
    return nullptr;
}

}  // namespace

Story::Story(DeclLibrary& decls) : decls_(decls), jobs_(decls) {}

PlayerQuery Story::query() const {
    return {[this](const std::string& item) { return count(item); }, [this](const std::string& name) { return gameState(name); }};
}

void Story::newGame(const std::string& map, const std::string& spot) {
    jobs_.restore({}, {});
    map_ = map, spot_ = spot;
    next_.reset();
    items_.clear(), gameState_.clear(), layers_.clear(), heard_.clear(), factions_.clear();
    levels_.clear(), extras_.clear(), resume_.clear(), notices_.clear();
    playSeconds_ = 0;
    for (const auto& [job, state] : {std::pair(kStartJob, JobState::Completed), std::pair(kFirstTalk, JobState::Accepted)})
        applyLayers(jobs_.setState(job, state, map));
}

// As World::applyJob does it, for when there is no level.
void Story::applyLayers(const std::vector<JobChange>& changes) {
    for (auto c = changes.rbegin(); c != changes.rend(); ++c) {
        for (const std::string& l : c->layersOff) layers_.erase(lowerName(l));
        for (const std::string& l : c->layersOn) layers_.insert(lowerName(l));
    }
    for (const JobChange& c : changes)
        for (const JobReward& r : c.rewards) reward(r.kind, r.decl, r.count, false);
}

WorldOptions Story::worldOptions() const {
    WorldOptions o;
    if (!resume_.empty()) {
        o.state = &resume_;
        o.resume = true;
    } else if (const auto it = levels_.find(map_); it != levels_.end()) {
        o.state = &it->second;
    }
    if (!layers_.empty()) o.layers = std::vector<std::string>(layers_.begin(), layers_.end());
    // The number only has to differ from visit to visit.
    o.seed = uint32_t(hashBytes(map_.data(), map_.size())) ^ uint32_t(playSeconds_ * kTicksPerSecond);
    return o;
}

bool Story::entered(World& world, std::string* problem) {
    if (problem) *problem = world.stateProblem();
    world.setPlayerQuery(query());
    // A save whose level has changed since brings the player to where that level is entered.
    const bool there = !resume_.empty() && world.stateProblem().empty() && world.player() != kNoEntity;
    resume_.clear();
    if (there) return true;
    return world.spawnPlayer(spot_) != kNoEntity || world.spawnPlayer() != kNoEntity;
}

void Story::goTo(const std::string& map, const std::string& spot) {
    if (!map.empty()) next_ = Destination{lowerName(map), spot};
}

void Story::leave(World& world) {
    if (!next_) return;
    levels_[map_] = world.saveState();
    layers_ = world.nextLayers();
    map_ = next_->map, spot_ = next_->spot;
    next_.reset();
}

// ---- Belongings.

int Story::count(const std::string& item) const {
    const std::string name = lowerName(item);
    if (store_.count) return store_.count(name);
    const auto it = items_.find(name);
    return it == items_.end() ? 0 : it->second;
}

void Story::give(const std::string& item, int n) {
    const std::string name = lowerName(item);
    if (name.empty() || n == 0) return;
    if (store_.give) return store_.give(name, n);
    const int now = int(std::min<int64_t>(int64_t(count(name)) + n, kMostItems));
    if (now > 0)
        items_[name] = now;
    else
        items_.erase(name);
}

int Story::gameState(const std::string& name) const {
    const auto it = gameState_.find(lowerName(name));
    return it == gameState_.end() ? 0 : it->second;
}

void Story::setGameState(const std::string& name, int value) {
    if (!name.empty()) gameState_[lowerName(name)] = value;
}

void Story::notice(Notice n) {
    if (notices_.size() < kMaxNotices) notices_.push_back(std::move(n));
}

void Story::reward(const std::string& kind, const std::string& decl, int n, bool tell) {
    const bool item = kind == "JOBREWARD_ITEM";
    if (item || kind == "JOBREWARD_ITEM_REMOVE") {
        give(decl, item ? n : -n);
        if (!item || !tell) return;
        const std::string name = lowerName(decl);
        const Field* d = itemDecl(decls_, name);
        notice({Notice::Kind::Item, d ? d->text("edit.displayName") : std::string(), name, n});
    } else if (kind == "JOBREWARD_GAMESTATEINT") {
        setGameState(decl, n);
    } else if (kind == "JOBREWARD_FACTION") {
        factions_.insert(lowerName(decl));
    }
}

bool Story::canTake(const World& world, EntityId id) const {
    if (id < 0 || size_t(id) >= world.entities().size()) return false;
    const Entity& e = world.entities()[size_t(id)];
    if (!e.present() || e.fields.text("inventoryDecl").empty()) return false;
    const std::string job = e.fields.text("requiredJobDecl");
    const JobState s = jobs_.state(job);
    return job.empty() || (s != JobState::None && s != JobState::Failed);
}

bool Story::take(World& world, EntityId id) {
    if (!canTake(world, id)) return false;
    const Entity& e = *world.get(id);
    const std::string item = e.fields.text("inventoryDecl");
    const int n = std::max(1, int(clampf(float(e.fields.number("inventoryCount", 1)), 1, 1e6f)));
    reward("JOBREWARD_ITEM", item, n, true);
    world.itemTaken(id);
    return true;
}

// ---- Events.

void Story::handle(const std::vector<Event>& events) {
    for (const Event& e : events) switch (e.type) {
            case Event::Type::JobReward: reward(e.text, e.text2, int(e.value), true); break;
            case Event::Type::ItemGiven: reward("JOBREWARD_ITEM", e.text, int(e.value), true); break;
            case Event::Type::GameStateSet: setGameState(e.text, int(e.value)); break;
            case Event::Type::LevelTransition: goTo(e.text, e.text2); break;
            case Event::Type::NoteGiven: notice({Notice::Kind::Note, jobs_.noteText(e.text), e.text, 1}); break;
            case Event::Type::JobChanged: {
                // Jobs without a name are bookkeeping.
                const std::string name = jobs_.jobName(e.text);
                const JobState s = jobs_.state(e.text);
                // What was asked for stays with whoever asked.
                if (const Field* job = s == JobState::Completed ? decls_.find("job", e.text) : nullptr)
                    for (const Field* c : job->list("edit.completion"))
                        if (const std::string item = c->text("inventoryDecl"); c->boolean("removeInventory") && !item.empty())
                            give(item, -std::min(count(item), std::max(1, int(clampf(float(c->number("count", 1)), 0, 1e6f)))));
                if (name.empty() || s == JobState::None) break;
                notice({s == JobState::Accepted        ? Notice::Kind::JobAccepted
                        : s == JobState::ReadyToTurnIn ? Notice::Kind::JobReady
                        : s == JobState::Completed     ? Notice::Kind::JobCompleted
                                                       : Notice::Kind::JobFailed,
                        name, e.text, 1});
                break;
            }
            default: break;
        }
}

void Story::step(World& world) {
    playSeconds_ += 1.0 / kTicksPerSecond;
    if (world.tick() % (kTicksPerSecond / 4) != 0) return;
    std::vector<std::string> ready;
    const PlayerQuery player = query();
    for (const auto& [job, state] : jobs_.states()) {
        if (state != JobState::Accepted) continue;
        const Field* decl = decls_.find("job", job);
        if (!decl) continue;
        bool any = false, all = true;
        for (const Field* c : decl->list("edit.completion")) {
            const std::string kind = c->text("completion", c->text("jobDecl").empty() ? "" : "JOBCOMPLETE_JOB");
            if (kind == "JOBCOMPLETE_JUSTDISPLAY") continue;
            any = true;
            if (kind == "JOBCOMPLETE_ITEM")
                all &= player.itemCount(c->text("inventoryDecl")) >= std::max(1, int(clampf(float(c->number("count", 1)), 0, 1e6f)));
            else if (kind == "JOBCOMPLETE_GAMESTATEINT")
                all &= player.gameStateInt(c->text("gameStateIntDecl")) != 0;
            else if (kind == "JOBCOMPLETE_JOB")
                all &= jobs_.state(c->text("jobDecl")) == JobState::Completed;
            else
                all = false;  // the level says when
        }
        if (any && all) ready.push_back(job);
    }
    for (const std::string& job : ready) world.applyJob(job, JobState::ReadyToTurnIn);
}

Objective Story::objective(World& world) {
    Objective o;
    const std::vector<std::string>& notes = jobs_.notes();
    if (notes.empty()) return o;
    o.noteKey = jobs_.noteText(notes.back());
    const Field* note = decls_.find("jobnotes", notes.back());
    if (!note) return o;
    o.job = lowerName(note->text("edit.jobDeclReference"));
    std::string place = note->text("edit.waypointEntOverride");
    if (const Field* job = place.empty() ? decls_.find("job", o.job) : nullptr)
        place = job->text(jobs_.state(o.job) == JobState::ReadyToTurnIn ? "edit.readyToTurnInMiniMapCompletionEnt" : "edit.acceptedMiniMapTravelEnt");
    if (const Entity* e = world.find(place)) o.hasPlace = true, o.place = e->origin;
    return o;
}

// ---- Saving.

namespace {

constexpr uint16_t kStoryVersion = 1;

void infoState(StateIo& io, SaveInfo& info) {
    uint16_t version = kStoryVersion;
    io.io(version);
    if (version != kStoryVersion) io.fail();
    io.io(info.map), io.io(info.jobKey), io.io(info.playSeconds), io.io(info.savedAt);
}

}  // namespace

void Story::state(StateIo& io) {
    io.io(spot_), io.io(playSeconds_);
    const auto number = [&](int& n) { io.io(n); };
    const auto bytes = [&](std::vector<uint8_t>& b) { io.io(b); };
    io.map(items_, number), io.map(gameState_, number);
    io.io(layers_), io.io(heard_), io.io(factions_);
    std::map<std::string, JobState> jobs = jobs_.states();
    std::vector<std::string> notes = jobs_.notes();
    io.map(jobs, [&](JobState& s) { io.enumeration(s, JobState::Failed); });
    io.io(notes);
    if (io.reading() && !io.failed()) jobs_.restore(std::move(jobs), std::move(notes));
    io.map(levels_, bytes), io.map(extras_, bytes);
    io.io(resume_);
}

std::vector<uint8_t> Story::save(const World& world, int64_t now) {
    SaveInfo info;
    info.map = map_, info.playSeconds = playSeconds_, info.savedAt = now;
    for (const auto& [job, s] : jobs_.states())
        if (s == JobState::Accepted || s == JobState::ReadyToTurnIn)
            if (const std::string name = jobs_.jobName(job); !name.empty()) info.jobKey = name;
    StateIo io;
    infoState(io, info);
    resume_ = world.saveState();
    // Layers of the level now, should its saved state not fit any more.
    const std::set<std::string> layers = std::exchange(layers_, world.nextLayers());
    state(io);
    layers_ = layers;
    resume_.clear();
    return std::move(io.bytes());
}

bool Story::load(const std::vector<uint8_t>& bytes, std::string& error) {
    StateIo io(bytes);
    SaveInfo info;
    infoState(io, info);
    Story fresh(decls_);
    if (!io.failed()) fresh.state(io);
    if (io.failed() || io.left() || info.map.empty()) return error = "the save is damaged or from another version of the app", false;
    jobs_.restore(fresh.jobs_.states(), fresh.jobs_.notes());
    map_ = std::move(info.map), spot_ = std::move(fresh.spot_);
    next_.reset();
    items_ = std::move(fresh.items_), gameState_ = std::move(fresh.gameState_);
    layers_ = std::move(fresh.layers_), heard_ = std::move(fresh.heard_), factions_ = std::move(fresh.factions_);
    levels_ = std::move(fresh.levels_), extras_ = std::move(fresh.extras_), resume_ = std::move(fresh.resume_);
    playSeconds_ = fresh.playSeconds_;
    notices_.clear();
    return true;
}

bool Story::readInfo(const std::vector<uint8_t>& bytes, SaveInfo& out, std::string& error) {
    StateIo io(bytes);
    SaveInfo info;
    infoState(io, info);
    if (io.failed()) return error = "the save is damaged or from another version of the app", false;
    out = std::move(info);
    return true;
}

// ---- Entities.

bool isFriendly(const Entity& e) {
    if (e.className != "idAI2" && e.className != "idAnimated_AnimWeb") return false;
    if (!e.fields.text("aiEditable.interactions.playerInteraction").empty()) return true;
    // Some settlers fight; those have a combat behaviour.
    const std::string behaviour = e.fields.text("aiEditable.behaviors.decl");
    return e.className == "idAnimated_AnimWeb" ? lowerName(e.fields.text("renderModelInfo.model")).compare(0, 9, "settlers/") == 0
                                               : behaviour.compare(0, 19, "behaviors/settlers/") == 0 && behaviour.find("combat") == std::string::npos;
}

EntityId transitionAt(World& world, Vec3 feet, float yaw, std::string* promptKey) {
    const Aabb body{feet + Vec3{-16, -16, 0}, feet + Vec3{16, 16, 88}};
    for (const Entity& e : world.entities()) {
        if (!e.clip || !transitionAvailable(world, e)) continue;
        if (!e.clipBounds.overlaps(body) || !e.clip->touches(e.origin, e.axis, body)) continue;
        // One with something to face wants the player to look that way, within 60 degrees (guess).
        if (const Entity* to = world.find(e.fields.text("facingTarget"))) {
            const Vec3 d{to->origin.x - feet.x, to->origin.y - feet.y, 0};
            if (length(d) > 1 && dot(normalize(d), Vec3{std::cos(yaw), std::sin(yaw), 0}) < 0.5f) continue;
        }
        if (promptKey) *promptKey = e.fields.text("guiSpecifics.guiString2");
        return e.id;
    }
    return kNoEntity;
}

}  // namespace rage::game
