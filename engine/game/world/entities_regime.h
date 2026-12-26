// What the Authority builds: panels that pass a loss of power on to each other, the cores that feed them, laser gates,
// places where their people recover, and screens that one can use. See entities_regime.cpp.
#pragma once
#include "engine/game/world/world.h"

namespace rage::game {

// idRegimeTile: a glowing panel, or the glow of an energy core. When it loses its power, by damage or because the one
// before it did, its targets follow a moment later; and the same when the power comes back.
class RegimeTileLogic : public EntityLogic {
public:
    void spawn(World& world, Entity& self) override;
    void activate(World& world, Entity& self, EntityId activator) override;
    void timer(World& world, Entity& self, int token, EntityId activator) override;
    bool struck(World& world, Entity& self, const Strike& strike) override;
    void state(StateIo& io) override;

    // Does nothing when it is so already: a net may have circles, and tiles several that feed them.
    // What the net took away only the net gives back.
    void setPower(World& world, Entity& self, bool on, EntityId activator, bool byNet = false);
    bool powered() const { return on_; }
    float health() const { return health_; }

private:
    bool on_ = true, cut_ = false;
    float health_ = 0;
};

// idLaserGate: beams that come on one after the other. They only show: what keeps people out, or hurts them, are
// entities of their own that the maps switch along with it.
class LaserGateLogic : public EntityLogic {
public:
    struct Beam {
        Vec3 a, b;  // in the gate's space
    };
    void spawn(World& world, Entity& self) override;
    void activate(World& world, Entity& self, EntityId activator) override;
    void state(StateIo& io) override;

    void setPower(World& world, Entity& self, bool on);  // powerUpLasers and shutDownLasers of the scripts
    bool powered() const { return on_; }
    const std::vector<Beam>& beams() const { return beams_; }
    float strength(const World& world, size_t beam) const;  // of a beam now, 0 to 1
    // Whether the line between two places of somebody goes through it.
    bool crossed(const Entity& self, Vec3 from, Vec3 to) const;
    const std::string& passSound() const { return passSound_; }

private:
    bool on_ = true;
    uint64_t since_ = 0;
    float each_ = 0.1f, rise_ = 0.1f;  // seconds
    std::vector<Beam> beams_;
    std::string onSound_, offSound_, passSound_;
};

// Whatever needs power to work. It has a switch, which each activation turns, and it hangs on a net, whose loss of power
// no switch makes up for. For turrets, whose shooting is not here, and for regenerating volumes.
class PoweredLogic : public EntityLogic {
public:
    void spawn(World& world, Entity& self) override;
    void activate(World& world, Entity& self, EntityId activator) override;
    void state(StateIo& io) override { io.io(on_), io.io(supplied_); }
    virtual void supply(World& world, Entity& self, bool on, EntityId activator);  // from the net
    virtual bool powered() const { return on_ && supplied_; }

protected:
    virtual void switched(World&, Entity&, EntityId /*activator*/) {}  // powered() is another now

private:
    void set(World& world, Entity& self, bool& what, bool to, EntityId activator);
    bool on_ = true, supplied_ = true;
};

// idGuiEntity: a screen, which may be for using. That fires its `target`.
class ScreenLogic : public EntityLogic {
public:
    enum class State : uint8_t { Ready, Online, Standby, Offline };  // numbered as the scripts do
    void spawn(World& world, Entity& self) override;
    void activate(World& world, Entity& self, EntityId activator) override;
    void use(World& world, Entity& self, EntityId user) override;
    const char* prompt(World& world, const Entity& self) override;
    void state(StateIo& io) override;

    void moveToState(World& world, Entity& self, State s);    // of the scripts
    void enableInteract(World& world, Entity& self, bool on);  // the same
    State state() const { return state_; }
    bool usable() const { return usable_ && state_ == State::Ready; }

private:
    State state_ = State::Online;
    bool usable_ = false;
};

// Null if it has another class or is not active.
RegimeTileLogic* tileOf(Entity* e);
LaserGateLogic* laserGateOf(Entity* e);
PoweredLogic* poweredOf(Entity* e);
ScreenLogic* screenOf(Entity* e);

// Whether a damage decl switches electronics off.
bool isEmp(World& world, const std::string& damage);

}  // namespace rage::game
