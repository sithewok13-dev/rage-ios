// What the level needs for the start of the game: the scripts of the Ark, doors that play a clip, the screens in between
// and the vehicles of the ride. The part with the pictures is opening_part.cpp.
#pragma once
#include "engine/game/world/entities.h"

namespace rage::game {

// idDoor_Animated on the map of the opening: opens once, by hand or when set off.
class AnimatedDoorLogic : public EntityLogic {
public:
    static constexpr float kPassable = 2.5f;  // seconds until nobody bumps into it

    void spawn(World& world, Entity& self) override;
    void start(World& world, Entity& self) override { glare(world, self, false); }
    void activate(World& world, Entity& self, EntityId activator) override;
    void use(World& world, Entity& self, EntityId user) override;
    const char* prompt(World& world, const Entity& self) override;
    void lock(World&, Entity&, bool on) override { locked_ = on; }
    void timer(World&, Entity&, int, EntityId) override { passable_ = true; }
    bool passable() const override { return passable_; }
    void state(StateIo& io) override {
        if (io.reading() && io.left() < 11) return;  // from before these doors did anything
        io.io(locked_), io.io(open_), io.io(passable_), io.io(since_);
    }

    void missing() { missing_ = true; }  // its model is not loaded, so nobody is asked to open it

    bool locked() const { return locked_; }
    bool opened() const { return open_; }
    float seconds(const World& world) const { return open_ ? float(double(world.tick() - std::min(since_, world.tick())) / kTicksPerSecond) : 0; }  // since then

private:
    // A white pane stands in for the daylight outside. It would show in the leaves of the shut door.
    static void glare(World& world, const Entity& self, bool on);
    bool locked_ = false, open_ = false, passable_ = false, missing_ = false;
    uint64_t since_ = 0;
};
AnimatedDoorLogic* animatedDoorOf(Entity* e);

// Whether the campaign is still on its way from the Ark to the first talk.
bool openingUnderWay(const JobLog& jobs, const std::string& map);
// Only in the opening: in no layer but that of the intro.
bool onlyInOpening(const std::vector<std::string>& layers);
bool onlyPosted(const std::vector<std::string>& layers);  // with a posted job (story/job_trip.h), and at no other time
Actor vehicleActor();  // for a vehicle that the level's triggers are to notice; its health is kept elsewhere

void registerOpeningClasses(World& world);

}  // namespace rage::game
