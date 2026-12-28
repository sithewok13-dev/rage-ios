// What the captain's errands need: the talks under the bar of the first town, and the camera on board of the airship.
//
// Signals (Event::Type::Signal; `text`, `text2`, `value`):
//   "ride camera"   of an idRotatableCamera: the player sees from it (1) or no longer (0); see play/ride_part.cpp
// Whoever talks here does it by the orders in script_machine.h.
#include "engine/game/world/entities.h"
#include "engine/game/world/world.h"

namespace rage::game {
namespace {

using Type = Event::Type;

const char* const kCaptain = "ai_settlers_wellspring_marshall_1";
const char* const kFriend = "ai_settlers_wellspring_elizabeth_downstairs";
const char* const kRescue = "jobs/wasteland1/wellspring/rescuetheresistanceleader";
const char* const kDrive = "jobs/wasteland1/wellspring/recoverlostidentificationdrive";
const char* const kData = "jobs/wasteland1/wellspring/hidden/canretrievedata";  // the captain has the next errand to give
const char* const kErrand = "jobs/wasteland1/wellspring/retrieveresearchdata";             // and that is it
const char* const kNearby = "volume_default_player_near_bottom_interaction";
constexpr double kBreath = 0.4, kLook = 0.1;  // seconds between two lines (a guess), and between two looks at how it goes
constexpr float kClose = 260;                 // or as near as this to the captain, about where one can talk to him
constexpr int kLongest = 600;                 // looks; no line is longer

// One line of a talk: somebody says something, something is set off, or all wait until a job is taken.
struct Line {
    const char* who;    // null: nobody speaks
    const char* voice;
    const char* sets = nullptr;
    const char* job = nullptr;  // with somebody who speaks: left out if it is completed, as he has said it by himself then
    double after = 0;           // seconds that it is quiet before, where the script of the level says so
};
constexpr Line says(const char* who, const char* voice, const char* unless = nullptr, double after = 0) { return {who, voice, nullptr, unless, after}; }
constexpr Line sets(const char* entity) { return {nullptr, nullptr, entity}; }
constexpr Line until(const char* job) { return {nullptr, nullptr, nullptr, job}; }

const std::vector<Line>& afterRescue() {
    static const std::vector<Line> lines{
        says(kCaptain, "wasteland1/wellspring/marshall/id/triggered_01", kRescue), sets("target_jobs_setstate_rescuecomplete"),
        says(kFriend, "wasteland1/wellspring/elizabeth/recover/triggered_01", nullptr, 2), until(kDrive),
        says(kFriend, "wasteland1/wellspring/elizabeth/pickup/radio_07", nullptr, 2),
    };
    return lines;
}
const std::vector<Line>& afterDrive() {
    static const std::vector<Line> lines{
        says(kCaptain, "wasteland1/wellspring/marshall/id/complete_01", kDrive), sets("target_jobs_setstate_recoveriddrivecomplete"),
        says(kCaptain, "wasteland1/wellspring/marshall/research/triggered_01", nullptr, 1), says(kFriend, "wasteland1/wellspring/elizabeth/recover/triggered_02"),
        says(kCaptain, "wasteland1/wellspring/marshall/research/triggered_02"), says(kFriend, "wasteland1/wellspring/elizabeth/recover/triggered_03"),
        says(kCaptain, "wasteland1/wellspring/marshall/research/triggered_03"), says(kFriend, "wasteland1/wellspring/elizabeth/recover/triggered_04"),
        says(kCaptain, "wasteland1/wellspring/marshall/research/triggered_04"), sets("target_jobs_setstate_canretrievedata"),
    };
    return lines;
}

// afterRescueMarshallTrigger, afterRecoverIdDrive: the two of them talk in turns while the player stands by. If he walks
// off they wait for him before the next line.
class TalkLogic : public EntityLogic {
public:
    // `done`, `brings`: the job that is over by the talk, and the one that comes with it. Whoever has the first without the second never heard it.
    explicit TalkLogic(const std::vector<Line>& (*lines)(), const char* done = nullptr, const char* brings = nullptr) : lines_(lines()), done_(done), brings_(brings) {}

    const char* waits() const override { return alone_ ? kCaptain : nullptr; }

private:
    void called(World& world, Entity& self, EntityId) override {
        if (at_ >= 0 && at_ < int(lines_.size())) return;
        at_ = 0, begun_ = false;
        world.afterScript(self, kLook, kNext, kNoEntity);
    }
    enum { kNext, kMissed };
    void timer(World& world, Entity& self, int token, EntityId) override {
        if (token == kMissed) return missed(world, self);
        if (at_ < 0 || at_ >= int(lines_.size())) return;
        const Line& l = lines_[size_t(at_)];
        double wait = kLook;
        bool over = true;
        alone_ = false;
        if (l.who && l.job && !begun_ && world.jobs().state(l.job) == JobState::Completed) {
            // Nothing to say.
        } else if (l.job && !l.who) {
            over = world.jobs().state(l.job) != JobState::None;
        } else if (l.sets) {
            world.activateByName(l.sets, self.id);
        } else if (Entity* e = world.find(l.who); e && e->present() && e->actor && !e->actor->dead) {
            if (!begun_ && !stays(world)) {
                over = false, alone_ = true;
            } else if (!begun_) {
                begun_ = true, over = false, looks_ = 0;
                e->actor->scripted = true, e->actor->order = Actor::Order::Given;
                world.emit(Type::Signal, e->id, self.id, "script action_PlayVoiceOver", std::string(l.voice) + "|1");
            } else {
                // One who is not taken care of by anybody says nothing.
                over = e->actor->order == Actor::Order::None || e->actor->order == Actor::Order::BrokenOff || (e->actor->order == Actor::Order::Given && looks_ > 10) || looks_ > kLongest;
                ++looks_;
                if (over) release(world, *e);
            }
        }
        if (over) ++at_, begun_ = false, wait = at_ < int(lines_.size()) ? std::max(kBreath, lines_[size_t(at_)].after) : kBreath;
        if (at_ < int(lines_.size())) world.afterScript(self, wait, kNext, kNoEntity);
    }
    // He is free to be spoken to again.
    static void release(World& world, Entity& e) {
        world.emit(Type::Signal, e.id, kNoEntity, "script drops orders");
        e.actor->scripted = false, e.actor->order = Actor::Order::None;
    }
    // The errand can also be handed in without the talk, and what the talk leads to must not be missed then.
    void jobChanged(World& world, Entity& self, const std::string&, JobState) override { missed(world, self); }
    void start(World& world, Entity& self) override { world.afterScript(self, kLook, kMissed, kNoEntity); }
    void missed(World& world, Entity& self) {
        if (at_ < 0 && done_ && world.jobs().state(done_) == JobState::Completed && world.jobs().state(brings_) == JobState::None && world.jobs().state(kErrand) == JobState::None) called(world, self, kNoEntity);
    }
    static bool stays(World& world) {
        const Entity* volume = world.find(kNearby);
        const Entity* player = world.get(world.player());
        if (!volume || !volume->clipBounds.valid() || !player) return true;
        const Vec3 p = player->origin + Vec3{0, 0, 40};
        const Entity* captain = world.find(kCaptain);
        return volume->clipBounds.overlaps({p, p}) || (captain && length(captain->origin - player->origin) < kClose);
    }
    void state(StateIo& io) override {
        io.io(at_);
        if (io.reading() && (at_ < -1 || at_ > int(lines_.size()))) io.fail();
    }
    void resumed(World& world, Entity& self) override {
        begun_ = false;  // says that line again
        start(world, self);
    }

    const std::vector<Line>& lines_;
    const char *done_, *brings_;
    int32_t at_ = -1;
    bool begun_ = false, alone_ = false;  // alone: he walked off, and they wait
    int looks_ = 0;
};

// id_drive_eject: a button under the screen in the Ark. The drive comes out, and the player has it.
class DriveButtonLogic : public EntityLogic {
    const char* prompt(World&, const Entity&) override { return used_ ? nullptr : "Eject the drive"; }
    void use(World& world, Entity& self, EntityId by) override {
        if (used_) return;
        used_ = true;
        world.activateByName("cinem_target_relay_drone", by);
        world.activateByName("func_gui_ark_console_retrieveid_layer", by);
        world.afterScript(self, 1, kOut, by);
    }
    enum Step { kOut, kTaken };
    void timer(World& world, Entity& self, int step, EntityId by) override {
        Entity* drive = world.find("func_mover_id_drive");
        if (step == kOut) {
            if (MoverLogic* m = moverOf(drive)) m->setTimes(0.5f, 0.25f, 0.25f), m->moveTo(world, *drive, {-23134, 13741, -271});
            if (drive) world.emit(Type::DoorSound, drive->id, by, "object_event/movement/disk_eject/disk_eject_01");
            return world.afterScript(self, 0.55, kTaken, by);
        }
        if (drive) world.setHidden(drive->id, true);
        world.emit(Type::Signal, world.player(), by, "script say #str_npcname_ark_voice", "wasteland1/ark/line_58");
        world.emit(Type::ItemGiven, world.player(), world.player(), "inventory/jobitems/id_drive", {}, 1);
    }
    void state(StateIo& io) override { io.io(used_); }
    bool used_ = false;
};

class RideCameraLogic : public EntityLogic {
    void activate(World& world, Entity& self, EntityId) override {
        on_ = !on_;
        tell(world, self);
    }
    void resumed(World& world, Entity& self) override {
        on_ = on_ && world.resuming();  // whoever comes back into the level is not on board any more
        if (on_) tell(world, self);
    }
    void tell(World& world, const Entity& self) const { world.emit(Type::Signal, self.id, world.player(), "ride camera", "", on_); }
    void state(StateIo& io) override { io.io(on_); }
    bool on_ = false;
};

}  // namespace

void registerResistanceClasses(World& w) {
    w.registerClass("idRotatableCamera", [] { return std::make_unique<RideCameraLogic>(); });
    w.registerScript("id_drive_eject", [] { return std::make_unique<DriveButtonLogic>(); }, "wasteland1");
    w.registerScript("afterRescueMarshallTrigger", [] { return std::make_unique<TalkLogic>(afterRescue); }, "wellspring");
    w.registerScript("afterRecoverIdDrive", [] { return std::make_unique<TalkLogic>(afterDrive, kDrive, kData); }, "wellspring");
}

}  // namespace rage::game
