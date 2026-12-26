#include "engine/game/story/story.h"

#include <algorithm>
#include <cmath>
#include <tuple>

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
    if (type == "vehicle") return decls.find("vehiclequickuseitem", name);
    if (type != "inventory") return decls.find(type, name);
    if (name.compare(0, 26, "inventory/vehicleupgrades/") == 0) return decls.find("vehicleupgrade", name);
    if (name.compare(0, 24, "inventory/collectorcard/") == 0) return decls.find("collectorcard", name);
    for (const char* t : {"inventoryitem", "health", "key"})
        if (const Field* d = decls.find(t, name)) return d;
    return nullptr;
}

const char* const kVisit = "visit";  // among the extras

int countOf(const Field& f) { return int(clampf(float(f.number("count", 1)), 0, 1e6f)); }

// Whether something comes along with this one.
bool brings(const Field& decl, const std::string& item) {
    for (const std::string& more : decl.names("edit.giveItemsOnReceive"))
        if (sameName(more, item)) return true;
    for (const Field* more : decl.list("edit.giveItemsOnRecieveWithCount"))
        if (sameName(more->text("item"), item)) return true;
    return false;
}

// As it is called elsewhere: a few levels write "game/wasteland1/wasteland1.map".
std::string mapIn(const std::string& text) {
    const std::string map = lowerName(text);
    return map.substr(0, map.find('.'));
}

// "game/wasteland1/wasteland1", from which the other levels of its folder are entered.
bool isOpenCountry(const std::string& map) {
    const size_t name = map.rfind('/');
    if (name == std::string::npos || name == 0) return false;
    const size_t folder = map.rfind('/', name - 1);
    return map.substr(name + 1) == map.substr(folder == std::string::npos ? 0 : folder + 1, name - (folder == std::string::npos ? 0 : folder + 1));
}

}  // namespace

Story::Story(DeclLibrary& decls) : decls_(decls), jobs_(decls) {}

PlayerQuery Story::query() const {
    return {[this](const std::string& item) { return count(item); }, [this](const std::string& name) { return gameState(name); }};
}

void Story::newGame(const std::string& map, const std::string& spot) {
    jobs_.restore({}, {});
    map_ = map, spot_ = spot;
    next_.reset(), visit_.reset(), visitNext_.reset(), settled_ = false;
    items_.clear(), gameState_.clear(), layers_.clear(), heard_.clear(), factions_.clear();
    levels_.clear(), extras_.clear(), resume_.clear(), notices_.clear();
    playSeconds_ = 0;
    for (const auto& [job, state] : {std::pair(kStartJob, JobState::Completed), std::pair(kFirstTalk, JobState::Accepted)})
        applyLayers(jobs_.setState(job, state, map));
}

void Story::newGameInArk() {
    newGame(kFirstMap, kArkSpot);
    // The level itself has this one accepted on arrival; nothing else has happened yet.
    jobs_.restore({}, {});
    layers_.clear(), items_.clear();
    applyLayers(jobs_.setState(kStartJob, JobState::Completed, map_));
}

void Story::startAt(const std::string& map, const std::string& spot, const std::vector<std::pair<std::string, JobState>>& jobs, const std::set<std::string>& layers) {
    newGame(map, spot);
    store_ = {};
    for (const auto& [job, state] : jobs) {
        const std::vector<JobChange> changes = jobs_.setState(job, state, map);
        applyLayers(changes);
        for (const JobChange& c : changes) handOver(c.job);
    }
    if (!layers.empty()) layers_ = layers;
}

// What a job asked for stays with whoever asked, once it is over.
void Story::handOver(const std::string& name) {
    const Field* job = jobs_.state(name) == JobState::Completed ? decls_.find("job", name) : nullptr;
    if (!job) return;
    for (const Field* c : job->list("edit.completion"))
        if (const std::string item = c->text("inventoryDecl"); c->boolean("removeInventory") && !item.empty())
            give(item, -std::min(count(item), std::max(1, int(clampf(float(c->number("count", 1)), 0, 1e6f)))));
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
    } else if (const auto it = levels_.find(map_); it != levels_.end() && !visit_) {
        o.state = &it->second;
    }
    if (!layers_.empty()) o.layers = std::vector<std::string>(layers_.begin(), layers_.end());
    // The number only has to differ from visit to visit.
    o.seed = uint32_t(hashBytes(map_.data(), map_.size())) ^ uint32_t(playSeconds_ * kTicksPerSecond);
    return o;
}

bool Story::entered(World& world, std::string* problem) {
    if (problem) *problem = world.stateProblem();
    places_.clear();  // other layers may be on this time
    world.setPlayerQuery(query());
    // A save whose level has changed since brings the player to where that level is entered.
    const bool there = !resume_.empty() && world.stateProblem().empty() && world.player() != kNoEntity;
    resume_.clear();
    if (there) return true;
    return world.spawnPlayer(spot_) != kNoEntity || world.spawnPlayer() != kNoEntity;
}

void Story::goTo(const std::string& map, const std::string& spot) {
    if (!map.empty()) next_ = Destination{lowerName(map), spot}, visitNext_.reset();
}

void Story::leave(World& world) {
    if (!next_) return;
    layers_ = world.nextLayers();
    if (visit_) {
        for (const std::string& l : visit_->layers) layers_.erase(l);
        next_ = visit_->home;
    } else {
        levels_[map_] = world.saveState();
    }
    visit_ = std::exchange(visitNext_, std::nullopt), settled_ = false;
    if (visit_)
        for (auto l = visit_->layers.begin(); l != visit_->layers.end();) l = layers_.insert(*l).second ? std::next(l) : visit_->layers.erase(l);
    keepVisit();
    map_ = next_->map, spot_ = next_->spot;
    next_.reset();
}

void Story::visit(const std::string& map, const std::string& spot, const std::set<std::string>& layers, const std::string& home, const std::string& homeSpot) {
    if (map.empty() || home.empty() || visit_) return;
    visitNext_ = Visit{{lowerName(home), homeSpot}, {}};
    for (const std::string& l : layers) visitNext_->layers.insert(lowerName(l));
    next_ = Destination{lowerName(map), spot};
}

void Story::endVisit(const std::string& spot) {
    if (!visit_) return;
    if (!spot.empty()) visit_->home.spot = spot;
    next_ = visit_->home;
}

void Story::keepVisit() {
    if (!visit_) return void(extras_.erase(kVisit));
    StateIo io;
    io.io(visit_->home.map), io.io(visit_->home.spot), io.io(visit_->layers);
    extras_[kVisit] = std::move(io.bytes());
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
        if (item) receive(decl, n, tell);
        else give(decl, -n);
    } else if (kind == "JOBREWARD_GAMESTATEINT") {
        setGameState(decl, n);
    } else if (kind == "JOBREWARD_FACTION") {
        factions_.insert(lowerName(decl));
    }
}

void Story::receive(const std::string& item, int n, bool tell) {
    // What comes along may bring more, but none of it twice.
    std::vector<std::pair<std::string, int>> all{{lowerName(item), n}};
    std::set<std::string> seen;
    for (size_t i = 0; i < all.size() && i < 64; ++i) {
        const auto [name, count] = all[i];
        if (name.empty() || count <= 0 || !seen.insert(name).second) continue;
        give(name, count);
        const Field* d = itemDecl(decls_, name);
        if (tell) notice({Notice::Kind::Item, d ? d->text("edit.displayName") : std::string(), name, count});
        if (!d) continue;
        for (const std::string& more : d->names("edit.giveItemsOnReceive")) all.emplace_back(lowerName(more), 1);
        for (const Field* more : d->list("edit.giveItemsOnRecieveWithCount")) all.emplace_back(lowerName(more->text("item")), countOf(*more));  // spelled like that
    }
}

bool Story::canTake(const World& world, EntityId id) const {
    if (id < 0 || size_t(id) >= world.entities().size()) return false;
    const Entity& e = world.entities()[size_t(id)];
    if (!e.present() || e.fields.text("inventoryDecl").empty()) return false;
    if (e.script && e.script->idle()) return false;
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

void Story::raceOver(const std::string& race, int place, World* world) {
    const Field* d = decls_.find("race", race);
    if (!d) return;
    const char* const counts[] = {"firstPlaceCount", "secondPlaceCount", "thirdPlaceCount"};
    const int certificates = place >= 1 && place <= 3 ? int(clampf(float(d->number(std::string("edit.raceCertificateRewards.") + counts[place - 1])), 0, 1e6f)) : 0;
    if (certificates > 0) {
        // One to pay with, one that counts all there ever were.
        reward("JOBREWARD_ITEM", d->text("edit.raceCertificateRewards.certificateType"), certificates, true);
        reward("JOBREWARD_ITEM", d->text("edit.raceCertificateRewards.tokenType"), certificates, false);
    }
    for (const Field* r : d->list("edit.raceRewards")) {
        if (r->text("conditionType") != (place == 1 ? "REWARD_CONDITION_WIN" : "REWARD_CONDITION_FAILED")) continue;
        const std::string kind = r->text("prizeType");
        if (const std::string item = r->text("inventoryDecl"); kind.empty() && !item.empty() && count(item) == 0) reward("JOBREWARD_ITEM", item, 1, true);
        const JobState to = kind == "RACE_PRIZE_GIVE_JOB" ? JobState::Accepted : kind == "RACE_PRIZE_READYTOTURNIN_JOB" ? JobState::ReadyToTurnIn : kind == "RACE_PRIZE_FAIL_JOB" ? JobState::Failed : JobState::None;
        if (to == JobState::None) continue;
        if (world)
            world->applyJob(r->text("jobDecl"), to);
        else
            applyLayers(jobs_.setState(r->text("jobDecl"), to, map_));
    }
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
                handOver(e.text);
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
            else if (const JobState s = jobs_.state(c->text("jobDecl")); kind == "JOBCOMPLETE_JOB_ACCEPTED")
                all &= s != JobState::None && s != JobState::Failed;
            else
                all = false;  // the level says when
        }
        if (any && all) ready.push_back(job);
    }
    for (const std::string& job : ready) world.applyJob(job, JobState::ReadyToTurnIn);
}

const Interactions& Story::interactions(const std::string& decl, const std::string& npcName) {
    const std::string name = lowerName(decl), key = name + "|" + npcName;
    const auto it = interactions_.find(key);
    if (it != interactions_.end()) return it->second;
    const Field* d = decls_.find("aiplayerinteraction", name);
    Interactions read = d ? readInteractions(*d) : Interactions();
    for (Interaction& i : read.list) i.name = name + "#" + i.name;  // as People does it
    markElsewhere(read, decls_, npcName);
    return interactions_[key] = std::move(read);
}

int Story::waitingFor(World& world, const std::string& job) {
    if (needsOf_ != world.map()) {
        needsOf_ = world.map(), needs_.clear();
        for (const Entity& e : world.entities()) {
            const std::string talks = e.fields.text("aiEditable.interactions.playerInteraction");
            if (talks.empty()) continue;
            for (const Interaction& i : interactions(talks, e.fields.text("npcName")).list) {
                const Field* d = i.job.empty() ? nullptr : decls_.find("job", i.job);
                if (!d || d->text("edit.jobType") == "JOBTYPE_OPTIONAL") continue;
                std::set<std::string>& first = needs_[lowerName(i.job)];
                for (const Field* p : d->list("edit.preconditions"))
                    if (const std::string other = p->text("jobDecl"); !other.empty()) first.insert(lowerName(other));
            }
        }
    }
    std::set<std::string> later{lowerName(job)};
    for (bool more = true; more;) {
        more = false;
        for (const auto& [name, first] : needs_)
            if (!later.count(name) && std::any_of(first.begin(), first.end(), [&](const std::string& f) { return later.count(f) != 0; })) more = later.insert(name).second;
    }
    return int(later.size()) - 1;
}

// The trigger or thing that in the end sets a job to done, by name: from the entity that does it backwards along what
// activates it. Empty if there is none.
const std::string& Story::placeOf(World& world, const std::string& job) {
    const std::string key = world.map() + " " + lowerName(job);
    const auto [it, fresh] = places_.try_emplace(key);
    if (!fresh) return it->second;
    std::set<std::string> seen, front;
    for (const Entity& e : world.entities()) {
        if (e.className != "idTarget_Job" || !e.active || !sameName(e.fields.text("jobDecl"), job)) continue;
        const std::string action = e.fields.text("action", "TARGETJOB_COMPLETED");
        if (action == "TARGETJOB_READYTOTURNIN" || action == "TARGETJOB_COMPLETED") front.insert(lowerName(e.name));
    }
    for (int depth = 0; depth < 6 && !front.empty(); ++depth) {
        std::set<std::string> before;
        seen.insert(front.begin(), front.end());
        for (const Entity& e : world.entities()) {
            if (!e.active || seen.count(lowerName(e.name))) continue;
            if (std::none_of(e.targets.begin(), e.targets.end(), [&](const std::string& t) { return front.count(lowerName(t)) != 0; })) continue;
            if (e.clip) return it->second = e.name;
            before.insert(lowerName(e.name));
        }
        front = std::move(before);
    }
    return it->second;
}

namespace {
// The levels that a job is about, as Story::map names them.
std::set<std::string> mapsOf(const Field& job) {
    std::set<std::string> maps;
    for (std::string map : job.names("edit.relevantMaps")) {
        map = lowerName(map);
        if (map.compare(0, 5, "maps/") == 0) map.erase(0, 5);
        maps.insert(map.substr(0, map.find('.')));
    }
    return maps;
}

bool placeIs(const World& world, const Entity* e, Objective& o) {
    if (!e) return false;
    o.hasPlace = true, o.place = e->origin, o.entity = e->id;
    if (!e->clip || !e->clipBounds.valid()) return true;
    const Aabb& box = e->clipBounds;
    o.place = {box.center().x, box.center().y, box.min.z};
    // The space at a way out may reach down to a floor below; whoever comes in there stands on the right one.
    if (e->className != "idVolume_ShowGui_Leveltransition") return true;
    for (const Entity& s : world.entities())
        if (s.className == "idPlayerStart" && s.origin.z > box.min.z && s.origin.z < box.max.z && std::fabs(s.origin.x - o.place.x) < 80 && std::fabs(s.origin.y - o.place.y) < 80) return o.place.z = s.origin.z, true;
    return true;
}
}  // namespace

Objective Story::objective(World& world) {
    Objective o;
    const auto there = [&](const Entity* e) { return placeIs(world, e, o); };
    const auto firstOf = [&](const Field& job, const char* key) {
        for (const std::string& name : job.names(key))
            if (const Entity* e = world.find(name); e && e->present() && there(e)) return true;
        return false;
    };
    // Whoever has something to say for which `is` holds.
    const auto person = [&](const auto& is) -> const Entity* {
        for (const Entity& e : world.entities()) {
            if ((e.className != "idAI2" && e.className != "idAnimated_AnimWeb") || !e.present() || (e.actor && e.actor->dead)) continue;
            const std::string talks = e.fields.text("aiEditable.interactions.playerInteraction");
            if (!talks.empty() && is(interactions(talks, e.fields.text("npcName")))) return &e;
        }
        return nullptr;
    };
    // Who has the next job of the main story. When there are several, the one that most of the others wait for: the
    // rest is off the main path.
    const auto nextJob = [&](std::string& found, int& most) -> const Entity* {
        most = -1;
        const auto offered = [&](const Interactions& all) -> const std::string* {
            const TalkChoice c = chooseTalk(all, jobs_, query(), heard_);
            return c.what == TalkChoice::What::Offer ? &c.item->job : nullptr;
        };
        const Entity* giver = nullptr;
        person([&, this](const Interactions& all) {
            const std::string* name = offered(all);
            const Field* job = name ? decls_.find("job", *name) : nullptr;
            if (!job || job->text("edit.jobType") != "JOBTYPE_REQUIRED") return false;
            if (const int n = waitingFor(world, *name); n > most) most = n, found = *name;
            return false;
        });
        if (most >= 0)
            giver = person([&](const Interactions& all) {
                const std::string* name = offered(all);
                return name && *name == found;
            });
        // A small one that others wait for may come without an offer, in what somebody goes on to say after the job before
        // it. He says it to whoever stays, or comes back.
        waitingFor(world, {});  // knows them all from then on
        std::set<std::string> silent;
        for (const auto& [name, first] : needs_)
            for (const std::string& f : first)
                if (!needs_.count(f) && jobs_.state(f) == JobState::None && jobs_.available(f, query())) silent.insert(f);
        for (const std::string& name : silent) {
            const Field* job = decls_.find("job", name);
            const int n = job && job->text("edit.jobType") == "JOBTYPE_SIMPLE" ? waitingFor(world, name) : -1;
            if (n <= most) continue;
            for (const Field* p : job->list("edit.preconditions")) {
                const Field* before = decls_.find("job", p->text("jobDecl"));
                const std::string who = before ? before->text("edit.completeNPCName") : "";
                for (const Entity& e : world.entities())
                    if (!who.empty() && isFriendly(e) && e.present() && !(e.actor && e.actor->dead) && e.fields.text("npcName") == who) giver = &e, most = n, found = name;
            }
        }
        return giver;
    };
    // The newest note, but a job may leave one about another that nobody took. The main story comes first: what is only
    // done for its own sake, sometimes taken without a question, must not lead away from it.
    std::string newest, aside;
    for (const std::string& n : jobs_.notes()) {
        const Field* d = decls_.find("jobnotes", n);
        if (!d) continue;  // a level names one that is not there
        const std::string job = d->text("edit.jobDeclReference");
        const JobState s = jobs_.state(job);
        if (!job.empty() && s != JobState::Accepted && s != JobState::ReadyToTurnIn) continue;
        const Field* about = job.empty() ? nullptr : decls_.find("job", job);
        (about && about->text("edit.jobType") == "JOBTYPE_OPTIONAL" ? aside : newest) = n;
    }
    // A job in the background may know with whom it goes on, or what to fetch.
    const auto background = [&](bool wanted) {
        // First those that go on with somebody, then those that bring another job. The rest only shows something and may
        // be a challenge that nobody has to take.
        // One that comes by itself in passing and says nothing about it is an errand off the way.
        const auto rank = [](const Field& job) {
            const bool silent = job.text("edit.jobType") == "JOBTYPE_SIMPLE" && !job.boolean("edit.normalFlowVars.showsGUI", true);
            if (!job.text("edit.completeNPCName").empty()) return silent ? 2 : 0;
            for (const Field* r : job.list("edit.rewards"))
                if (!r->text("jobDecl").empty()) return 1;
            return 3;
        };
        for (int n = 0; n < 4; ++n) for (const auto& [name, state] : jobs_.states()) {
            const Field* job = state == JobState::Accepted ? decls_.find("job", name) : nullptr;
            if (!job || rank(*job) != n || (wanted && waitingFor(world, name) == 0) || !firstOf(*job, "edit.acceptedMiniMapTravelEnt")) continue;
            o.job = name, o.personKey = job->text("edit.completeNPCName");
            if (o.personKey.empty())
                for (const Field* c : job->list("edit.completion"))
                    if (o.noteKey.empty() && c->text("completion") == "JOBCOMPLETE_JUSTDISPLAY") o.noteKey = c->text("triggerMessage");
            return true;
        }
        return false;
    };
    if (newest.empty()) {
        if (background(true)) return o;
        // Else somebody may have a job that the rest of the story waits for.
        std::string next;
        int waiting = -1;
        const Entity* e = nextJob(next, waiting);
        if (waiting <= 0 && background(false)) return o;
        if (e && !e->fields.text("npcName").empty()) return o.job = next, o.personKey = e->fields.text("npcName"), there(e), o;
        if (aside.empty()) return o;
        newest = aside;
    }
    // Who does things out of order may be told last what is no longer needed: a job that is done says where to go with it.
    if (const Field* note = decls_.find("jobnotes", newest)) {
        const std::string name = lowerName(note->text("edit.jobDeclReference"));
        const Field* job = jobs_.state(name) == JobState::ReadyToTurnIn ? decls_.find("job", name) : nullptr;
        const std::vector<std::string> past = job ? job->names("edit.jobNoteInfo.readyJobNotesRemove") : std::vector<std::string>();
        const bool late = std::any_of(past.begin(), past.end(), [&](const std::string& n) { return sameName(n, newest); });
        for (const std::string& n : late ? job->names("edit.jobNoteInfo.readyJobNotes") : std::vector<std::string>())
            if (const auto is = std::find_if(jobs_.notes().begin(), jobs_.notes().end(), [&](const std::string& have) { return sameName(have, n); }); is != jobs_.notes().end()) newest = *is;
    }
    // Nor is what a job says first the news of somebody who has already been told what comes next.
    if (const Field* note = decls_.find("jobnotes", newest)) {
        const std::string name = lowerName(note->text("edit.jobDeclReference"));
        const Field* job = jobs_.state(name) == JobState::Accepted ? decls_.find("job", name) : nullptr;
        const std::vector<std::string> first = job ? job->names("edit.jobNoteInfo.acceptJobNotes") : std::vector<std::string>();
        const std::vector<std::string> last = job ? job->names("edit.jobNoteInfo.readyJobNotes") : std::vector<std::string>();  // not yet
        const auto in = [](const std::vector<std::string>& list, const std::string& n) { return std::any_of(list.begin(), list.end(), [&](const std::string& f) { return sameName(f, n); }); };
        if (in(first, newest))
            for (const std::string& n : jobs_.notes())
                if (const Field* other = in(first, n) || in(last, n) ? nullptr : decls_.find("jobnotes", n); other && sameName(other->text("edit.jobDeclReference"), name)) newest = n;
    }
    o = objectiveOf(world, newest);
    // It may be over with another job that somebody has yet to give. Or he gives one that has it for its reward: a sponsor
    // first, then his race.
    const auto leadsTo = [&](const std::string& job, const std::string& other) {
        const Field* first = decls_.find("job", job);
        const std::vector<const Field*> rewards = first ? first->list("edit.rewards") : std::vector<const Field*>();
        return std::any_of(rewards.begin(), rewards.end(), [&](const Field* r) { return r->text("reward") == "JOBREWARD_JOBACCEPT" && sameName(r->text("jobDecl"), other); });
    };
    if (const Field* job = o.hasPlace ? nullptr : decls_.find("job", o.job))
        for (const Field* c : job->list("edit.completion")) {
            const std::string other = c->text("jobDecl");
            if (o.hasPlace || other.empty() || jobs_.state(other) != JobState::None) continue;
            there(person([&](const Interactions& all) {
                const TalkChoice t = chooseTalk(all, jobs_, query(), heard_);
                return t.what == TalkChoice::What::Offer && (sameName(t.item->job, other) || leadsTo(t.item->job, other));
            }));
            // Or will give it, once he has seen what the player brings.
            const Field* next = o.hasPlace ? nullptr : decls_.find("job", other);
            const std::string who = next ? next->text("edit.completeNPCName") : "";
            for (const Entity& e : world.entities())
                if (!o.hasPlace && !who.empty() && isFriendly(e) && e.present() && !(e.actor && e.actor->dead) && e.fields.text("npcName") == who) there(&e);
        }
    const auto raceFor = [&](const std::string& circuit, const std::string& job) {
        const Field* c = decls_.find("racecircuit", circuit);
        for (const std::string& race : c ? c->names("edit.circuitRaces") : std::vector<std::string>())
            if (const Field* d = decls_.find("race", race))
                for (const Field* r : d->list("edit.raceRewards"))
                    if (r->text("prizeType") == "RACE_PRIZE_READYTOTURNIN_JOB" && sameName(r->text("jobDecl"), job)) return true;
        return false;
    };
    // Or part of it is done, and somebody here waits to hear of that. What it takes are the jobs that it names, and those
    // under way that such a job comes from.
    std::vector<std::string> needed(1, o.job);
    for (size_t i = 0; i < needed.size() && needed.size() < 32 && !o.hasPlace; ++i) {
        const std::string job = needed[i];
        const auto need = [&](const std::string& name) {
            if (!name.empty() && std::none_of(needed.begin(), needed.end(), [&](const std::string& n) { return sameName(n, name); })) needed.push_back(name);
        };
        if (i > 0 && jobs_.state(job) == JobState::ReadyToTurnIn)
            there(person([&](const Interactions& all) { return std::any_of(all.list.begin(), all.list.end(), [&](const Interaction& t) { return sameName(t.job, job) && !t.elsewhere; }); }));
        // A race does it, and somebody here has that one.
        if (i > 0 && !o.hasPlace && jobs_.state(job) == JobState::Accepted)
            there(person([&](const Interactions& all) { return std::any_of(all.list.begin(), all.list.end(), [&](const Interaction& t) { return std::any_of(t.circuits.begin(), t.circuits.end(), [&](const std::string& c) { return raceFor(c, job); }); }); }));
        if (const Field* d = decls_.find("job", job))
            for (const Field* c : d->list("edit.completion")) need(c->text("jobDecl"));
        for (const auto& [name, state] : jobs_.states())
            if ((state == JobState::Accepted || state == JobState::ReadyToTurnIn) && leadsTo(name, job)) need(name);
    }
    if (!o.hasPlace) o = objectiveOf(world, newest, true);
    // It may wait for another job that is under way: then the way is that one's.
    const std::vector<std::string>& notes = jobs_.notes();
    for (auto n = notes.rbegin(); n != notes.rend() && !o.hasPlace; ++n)
        if (*n != newest)
            if (const Objective other = objectiveOf(world, *n); other.hasPlace && jobs_.state(other.job) == JobState::Accepted) o.hasPlace = true, o.place = other.place, o.entity = other.entity;
    // Or for a small one without a note, that only sends the player to somebody. It may be ready at once.
    for (const auto& [name, state] : jobs_.states()) {
        if (o.hasPlace || (state != JobState::Accepted && state != JobState::ReadyToTurnIn)) continue;
        const Field* job = decls_.find("job", name);
        if (job && job->text("edit.jobType") == "JOBTYPE_DATAMANAGEMENT" && !job->text("edit.completeNPCName").empty()) firstOf(*job, "edit.acceptedMiniMapTravelEnt");
    }
    // Or it takes another job first, and somebody here has that.
    std::string next;
    int waiting = -1;
    if (!o.hasPlace) there(nextJob(next, waiting));
    return o;
}

Objective Story::objectiveOf(World& world, const std::string& newest, bool outside) {
    Objective o;
    const auto there = [&](const Entity* e) { return placeIs(world, e, o); };
    const auto firstOf = [&](const Field& job, const char* key) {
        for (const std::string& name : job.names(key))
            if (const Entity* e = world.find(name); e && e->present() && there(e)) return true;
        return false;
    };
    // Whoever has something to say for which `is` holds.
    const auto person = [&](const auto& is) -> const Entity* {
        for (const Entity& e : world.entities()) {
            if ((e.className != "idAI2" && e.className != "idAnimated_AnimWeb") || !e.present() || (e.actor && e.actor->dead)) continue;
            const std::string talks = e.fields.text("aiEditable.interactions.playerInteraction");
            if (!talks.empty() && is(interactions(talks, e.fields.text("npcName")))) return &e;
        }
        return nullptr;
    };
    o.noteKey = jobs_.noteText(newest);
    const Field* note = decls_.find("jobnotes", newest);
    if (!note) return o;
    o.job = lowerName(note->text("edit.jobDeclReference"));
    if (there(world.find(note->text("edit.waypointEntOverride")))) return o;
    const Field* job = decls_.find("job", o.job);
    if (!job) return o;
    const bool ready = jobs_.state(o.job) == JobState::ReadyToTurnIn;
    if (firstOf(*job, ready ? "edit.readyToTurnInMiniMapCompletionEnt" : "edit.acceptedMiniMapTravelEnt")) return o;

    // Ways out, by where they go. Between the sign and the way there may be a test or two, such as whether the player has
    // his vehicle here.
    const auto wayOut = [&](const auto& is) {
        // Whoever has a garage in town goes there, and leaves with his vehicle.
        for (const Entity& e : world.entities())
            if (transitionAvailable(world, e))
                for (const std::string& t : e.targets)
                    if (const Entity* to = world.find(t); to && to->className == "idTownGarageCamera" && is(mapIn(to->fields.text("wastelandExitMap")))) return there(&e);
        for (int between = 0; between < 4; ++between)
            for (const Entity& e : world.entities()) {
                if (!transitionAvailable(world, e)) continue;
                std::set<std::string> next(e.targets.begin(), e.targets.end());
                for (int i = 0; i < between; ++i) {
                    std::set<std::string> further;
                    for (const std::string& t : next)
                        if (const Entity* to = world.find(t)) further.insert(to->targets.begin(), to->targets.end());
                    next = std::move(further);
                }
                for (const std::string& t : next)
                    if (const Entity* to = world.find(t); to && to->className == "idTarget_LevelTransition" && is(mapIn(to->fields.text("mapName")))) return there(&e);
            }
        return false;
    };
    if (ready) {
        // Some jobs send the player on to somebody else before they are over.
        if (const std::string next = job->boolean("edit.doesFakeJob") ? job->text("edit.fakeJobCompleteNPC") : ""; !next.empty())
            for (const Entity& e : world.entities())
                if (isFriendly(e) && e.present() && e.fields.text("npcName") == next && there(&e)) return o;
        // Whoever takes it, here or outside.
        if (!there(person([&](const Interactions& all) {
                return std::any_of(all.list.begin(), all.list.end(), [&](const Interaction& i) { return i.job == o.job && !i.elsewhere; });
            }))) {
            // Or the one it names, though he has no lines of his own for it.
            const std::string who = job->text("edit.completeNPCName");
            for (const Entity& e : world.entities())
                if (!who.empty() && isFriendly(e) && e.present() && e.fields.text("npcName") == who) return there(&e), o;
            wayOut(isOpenCountry);
        }
        return o;
    }
    // A smaller job that came with it.
    for (const Field* r : job->list("edit.acceptRewards")) {
        const std::string part = r->text("reward") == "JOBREWARD_JOBACCEPT" ? r->text("jobDecl") : "";
        const JobState now = part.empty() ? JobState::None : jobs_.state(part);
        // Such a job may be ready at once, when all it takes is to bring something.
        const Field* other = now == JobState::Accepted || now == JobState::ReadyToTurnIn ? decls_.find("job", part) : nullptr;
        if (other && ((now == JobState::ReadyToTurnIn && firstOf(*other, "edit.readyToTurnInMiniMapCompletionEnt")) || firstOf(*other, "edit.acceptedMiniMapTravelEnt"))) return o;
    }
    // What it asks for, where that lies in this level.
    const PlayerQuery player = query();
    bool byTrigger = false;
    for (const Field* c : job->list("edit.completion")) {
        const std::string item = c->text("completion") == "JOBCOMPLETE_ITEM" ? c->text("inventoryDecl") : "";
        byTrigger |= c->text("completion") == "JOBCOMPLETE_TRIGGER";
        if (item.empty() || player.itemCount(item) >= std::max(1, int(clampf(float(c->number("count", 1)), 0, 1e6f)))) continue;
        for (const Entity& e : world.entities())
            if (e.present() && sameName(e.fields.text("inventoryDecl"), item) && there(&e)) return o;
    }
    if (const Entity* e = byTrigger ? world.find(placeOf(world, o.job)) : nullptr; e && e->present() && !(e->logic && e->logic->idle()) && there(e)) return o;
    // Somebody lets the player choose something for it.
    if (there(person([&](const Interactions& all) {
            return std::any_of(all.list.begin(), all.list.end(), [&](const Interaction& i) { return i.outfitJob == o.job; });
        }))) return o;
    // Or sells what it takes, and if that is for certificates that the player has not won, somebody has races. The first
    // note still sends the player to the seller, who tells about them.
    const std::vector<std::string> first = job->names("edit.jobNoteInfo.acceptJobNotes");
    const bool fresh = std::any_of(first.begin(), first.end(), [&](const std::string& n) { return sameName(n, newest); });
    for (const Field* c : job->list("edit.completion")) {
        const std::string item = c->text("completion") == "JOBCOMPLETE_ITEM" ? c->text("inventoryDecl") : "";
        if (item.empty() || player.itemCount(item) > 0) continue;
        for (const Entity& e : world.entities()) {
            if (!e.present() || !isFriendly(e)) continue;
            for (const Field* list : e.fields.list("aiEditable.interactions.conditionalMerchantInventory"))
                for (const std::string& ware : list->names("merchantInventoryList")) {
                    const Field* w = decls_.find("vehicleupgrade", ware);
                    if (!w || !brings(*w, item)) continue;
                    if (!fresh && player.itemCount("inventory/currency/race_certificates") < int(clampf(float(w->number("edit.price")), 0, 1e6f)) && there(person([](const Interactions& all) {
                            return std::any_of(all.list.begin(), all.list.end(), [](const Interaction& i) { return !i.circuits.empty(); });
                        }))) return o;
                    there(&e);
                    return o;
                }
        }
    }
    // The level it is about, unless this is the one.
    const std::set<std::string> maps = mapsOf(*job);
    // Not out of a level that has not brought yet what it is there for, whoever sent the player.
    for (const auto& [name, state] : jobs_.states())
        if (const Field* under = state == JobState::Accepted ? decls_.find("job", name) : nullptr; under && mapsOf(*under).count(map_)) return o;
    if (!maps.count(map_)) wayOut([&](const std::string& map) { return maps.count(map) != 0; });
    // Or it names a place that is not here: then outside, unless something here is to come first.
    if (const std::vector<std::string> to = job->names("edit.acceptedMiniMapTravelEnt"); outside && !o.hasPlace && !isOpenCountry(map_) && !to.empty() && std::none_of(to.begin(), to.end(), [&](const std::string& n) { return world.find(n); })) wayOut(isOpenCountry);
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

SaveInfo Story::info(int64_t now) {
    SaveInfo info;
    info.map = map_, info.playSeconds = playSeconds_, info.savedAt = now;
    for (const auto& [job, s] : jobs_.states())
        if (s == JobState::Accepted || s == JobState::ReadyToTurnIn)
            if (const std::string name = jobs_.jobName(job); !name.empty()) info.jobKey = name;
    return info;
}

std::vector<uint8_t> Story::save(const World& world, int64_t now) {
    if (settled()) {
        const auto was = std::make_tuple(map_, spot_, layers_, extras_.at(kVisit));
        layers_ = world.nextLayers();
        for (const std::string& l : visit_->layers) layers_.erase(l);
        map_ = visit_->home.map, spot_ = visit_->home.spot;
        extras_.erase(kVisit);
        std::vector<uint8_t> bytes = save(now);
        std::tie(map_, spot_, layers_, extras_[kVisit]) = was;
        return bytes;
    }
    SaveInfo head = info(now);
    StateIo io;
    infoState(io, head);
    resume_ = world.saveState();
    // Layers of the level now, should its saved state not fit any more.
    const std::set<std::string> layers = std::exchange(layers_, world.nextLayers());
    state(io);
    layers_ = layers;
    resume_.clear();
    return std::move(io.bytes());
}

std::vector<uint8_t> Story::save(int64_t now) {
    SaveInfo head = info(now);
    StateIo io;
    infoState(io, head);
    state(io);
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
    visit_.reset(), visitNext_.reset(), settled_ = false;
    if (const auto it = extras_.find(kVisit); it != extras_.end()) {
        StateIo own(it->second);
        Visit v;
        own.io(v.home.map), own.io(v.home.spot), own.io(v.layers);
        if (!own.failed() && !v.home.map.empty()) visit_ = std::move(v);
    }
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
        // Workshops and the like only open a screen of their own, which there is none of here. Offering them would keep
        // the player from the vehicle that stands in one.
        if (!e.targets.empty() && std::all_of(e.targets.begin(), e.targets.end(), [&](const std::string& t) {
                const Entity* to = world.find(t);
                return to && to->className == "idTarget_ShowGui";
            }))
            continue;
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
