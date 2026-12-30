// Vehicles that follow a list of orders from the level: wait, talk, take somebody along, drive from place to place
// (idVehicleAI with setup.commands). The ride that opens the game is one, and so are those that pass it on the way.
//
// A Ride knows the orders and drives a Vehicle; whoever owns it does the talking and the rest through RideHooks.
#pragma once
#include <functional>
#include <string>
#include <vector>

#include "engine/game/vehicle/roads.h"
#include "engine/game/vehicle/vehicle.h"
#include "engine/game/world/state_io.h"
#include "engine/game/world/world.h"

namespace rage::game {

struct RideOrder {
    enum class Kind : uint8_t { Say, WaitForPlayer, TakeAlong, Wait, Drive, Fire, LetOut, WaitForTrigger, Toggle, Leave };
    Kind kind = Kind::Wait;
    std::string name;     // the line, the first waypoint, or the entity to set off
    bool waits = true;    // for the end of the line
    bool removes = false;  // Leave: the vehicle goes too
    float seconds = 0, again = 0;  // TakeAlong: until the line is said, and until it is said again
    float distance = 0;   // to the player
    float speed = 0;      // units per second; negative: backwards
    // Toggle: from now on it stops whenever it is set off, and drives on the next time.
};

struct RideOrders {
    std::string vehicle;       // entity
    std::string path;          // the road it keeps to
    bool fromHere = false;     // the vehicle starts where the entity with the orders is
    bool startActive = false;  // otherwise it has to be set off
    std::vector<RideOrder> orders;
};
// False if these are not orders of this kind: many vehicles patrol instead.
bool readRideOrders(const Field& fields, RideOrders& out);

// A waypoint on the way.
struct RideStop {
    std::string name, line;
    Vec3 at;
    float wait = 0;   // seconds; 0: drives on, except at the last one
    float limit = 0;  // of the speed on the way there; 0: none
    std::vector<std::string> fires;
};
std::vector<RideStop> rideStops(const World& world, const std::string& first);

// The line that a vehicle follows.
class RideWay {
public:
    // Along the roads where they go the same way, and along the one of that name also where it goes round something.
    RideWay() = default;
    RideWay(Vec3 from, const std::vector<RideStop>& stops, const RoadNetwork& roads, const std::string& path = {});

    float length() const { return sums_.empty() ? 0 : sums_.back(); }
    float stopAt(size_t stop) const { return marks_[stop]; }  // how far that is
    Vec3 point(float along) const;
    Vec3 direction(float along) const;
    float nearest(Vec3 p, float from, float reach) const;  // the place next to p, not before `from`

private:
    std::vector<Vec3> points_;
    std::vector<float> sums_, marks_;
};

struct RideHooks {
    std::function<float(const std::string& line)> say;  // gives its seconds
    std::function<void(const std::string& entity)> fire;
    std::function<float()> playerDistance;
    std::function<void(bool removed)> left;  // the driver has got out
};

class Ride {
public:
    Ride(RideOrders orders, const World& world, const RoadNetwork& roads) : orders_(std::move(orders)), world_(&world), roads_(&roads), active_(orders_.startActive) {}

    const RideOrders& orders() const { return orders_; }
    void trigger();            // the level sets it off
    void step(Vehicle& v, const RideHooks& hooks, bool fast);  // exactly Vehicle::kStep. Fast: it hardly waits, says nothing and flies along
    void board() { aboard_ = true; }

    bool active() const { return active_ && !over(); }
    bool over() const { return at_ >= orders_.orders.size(); }
    bool takesAlong() const { return is(RideOrder::Kind::TakeAlong) && !aboard_; }
    bool letsOut() const { return out_; }
    bool aboard() const { return aboard_; }
    size_t order() const { return at_; }
    float toGo() const { return is(RideOrder::Kind::Drive) ? way_.length() - along_ : 0; }
    bool paused() const { return paused_; }
    void state(StateIo& io);  // of one with the same orders
    int rescues() const { return rescues_; }  // had to be put back on its way

private:
    bool is(RideOrder::Kind k) const { return active_ && !over() && orders_.orders[at_].kind == k; }
    void next() { ++at_, time_ = 0, begun_ = false; }
    bool drive(const RideOrder& o, Vehicle& v, const RideHooks& hooks, bool fast);

    RideOrders orders_;
    const World* world_;
    const RoadNetwork* roads_;
    size_t at_ = 0;
    bool active_ = false, begun_ = false, triggered_ = false, aboard_ = false, out_ = false, toggles_ = false, paused_ = false;
    float time_ = 0, until_ = 0;
    std::vector<RideStop> stops_;
    RideWay way_;
    Vec3 from_;  // where that began
    size_t stop_ = 0;
    float along_ = 0, wait_ = 0;
    float stalled_ = 0, stalledAt_ = 0;
    int rescues_ = 0;
};

}  // namespace rage::game
