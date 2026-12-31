// Plays a level through the same input as a person: finds its way, opens doors, aims, shoots and reloads.
// It turns at a limited rate and takes a moment to react.
#pragma once
#include <map>
#include <optional>

#include "engine/game/play/cli/person.h"
#include "engine/game/play/game.h"

namespace rage::game {

class Bot {
public:
    bool headOf(Bandit& b, Vec3& at) const;
    explicit Bot(Game& game) : game_(game), begun_(game.ticks()) {}

    // The next step's input for walking to `goal` while dealing with whoever is in the way. `fight` false:
    // runs on regardless.
    bool turnsAside(Vec3& at);  // for a recipe or parts that lie somewhat off the way
    GameInput toward(Vec3 goal, bool fight = true);
    // Straight at a place, with a jump where something is in the way.
    GameInput straight(Vec3 goal);
    // Walks up to a thing, looks at it and uses it.
    GameInput reach(Vec3 thing);
    // Walks up to somebody and looks at them.
    GameInput meet(Vec3 head);
    GameInput look(Vec3 at);  // only turns
    void minds(GameInput& in) const { keepOut(in, dangers()); }  // not into a fire, whatever it was about to do
    // Against HudState::foe: runs about where it stands, and shoots while there is a weak spot.
    GameInput foe(const HudState& hud);
    // A place to walk to from where `thing` can be hit, somewhat away from it. Moves `thing` up to what is seen of it.
    bool sightOf(Vec3& thing, Vec3& from);
    GameInput shootAt(Vec3 thing, Vec3 from);
    int left(const Inventory::Weapon& w) const;  // rounds
    bool armed() const;               // with rounds for anything carried
    bool rounds(const std::vector<Vec3>& except, Vec3& at, float within = 2500);  // that lie about for a weapon carried, and can be walked to
    // Whom to go at with his fists: the nearest by the way there, of all but these.
    const Bandit* toStrike(const Bandit* except, const std::vector<EntityId>& others);
    bool lies(Vec3 at) const;         // still, something to take
    // Only defends itself.
    GameInput stay() { return toward(game_.playerFeet()); }
    // Stays where it is and shoots at the enemies that can be seen, however far, through the sights of the weapon.
    GameInput fromStand();
    bool arrived(Vec3 goal, float within = 40) const;
    // The nearest bandit that is there, alive, and `seen` or not.
    Bandit* nearest(bool seen) const;
    bool noWay() const { return noWay_; }
    // On a lift that goes up or down since the last time this was asked: nobody walks about there.
    bool carried();
    // Fighting, hiding or searching, and so not on its way.
    // For whoever moves it by other means: it has to get out of sight first, by toward(). Asked for in every step.
    bool flees();
    bool busy() const { return able && (hiding_ || watching_ > 0 || search_ > 0); }
    // Another weapon when this one has no rounds left; false if all are empty.
    bool rearm(GameInput& in);
    const Target* gun() const;  // the nearest hostile one in sight that nobody stands at
    // The nearest thing worth picking up: rounds, bandages, and the dead that nobody has searched.
    bool find(float within, const std::vector<Vec3>& except, Vec3& at) const;

    // Fights as a careful person does: aims at heads, keeps the trigger of an automatic down for a moment, goes out of
    // sight when it is hit, hurt or has to reload, comes back when it is well, searches the dead when it is quiet, and
    // looks for a view of those it cannot get to.
    bool able = false;
    bool thrifty = false;  // changes weapon by itself, and keeps out of what would hurt it
    // What somebody does who plays badly in one way; see --habit.
    struct Habits {
        bool firstGun = false;   // the first one he got, as long as there are rounds for it
        bool noSearch = false;   // the dead keep what they have
        bool runs = false;       // past everybody, unless somebody has to die before it goes on
        bool stands = false;     // where he is, as long as he shoots, and never hides
        bool newcomer = false;   // has never met a great enemy: shoots at its middle until he has noticed what glows
    } habits;
    bool savesEmps = false;  // for what fires by itself
    bool mustFight = true;       // for who runs: nothing leads on
    // Plays as a person does on a phone; see person.h. Then lookAround() has to be called before every step of the game.
    void beLike(const PhonePlayer& p, uint32_t seed) { person_ = p, rng_.seed(seed); }
    void lookAround();
    // Knows what to do about a shield on somebody's arm: throws what bursts, else goes round him. It learns that by falling
    // to one, or from the hint.
    bool knowsShields = false;
    // Goes for a collector's card as soon as there is a way to it, if that is not longer than this.
    float collects = 0;

private:
    bool outflanks(GameInput& in, const Bandit& who);  // true if it has its hands full with that
    bool readiesBlast();                               // what bursts is what it throws next; false if it has nothing like that
    bool mayThrowAt(const Bandit* who);
    bool stepsDown(GameInput& in, Vec3 goal);
public:
    int launcher(int& rounds) const;  // his that bursts, among the weapons; -1: none
private:
    float above_ = 0, down_ = 0, downYaw_ = 0, downFrom_ = 0;  // seconds right over it; left of walking off there, and which way
    bool takesLauncher(GameInput& in, const Bandit& who);  // true if it reaches for one
    bool onlyLauncher() const, emptyGuns() const, stepsBack(GameInput& in);
    float backs_ = 0;
    bool drawsLauncher(GameInput& in, float away);
    // What feeds guns with power: broken, they are off for good. It is shot at as a gun is.
    struct Core : Target {
        EntityId id = kNoEntity;
        Vec3 at;
        float wide = 20;
        EntityId entity() const override { return id; }
        Vec3 middle() const override { return at; }
        float radius() const override { return wide; }
        bool hitBy(Vec3, Vec3, float&, Vec3&) const override { return false; }
        void struck(Game&, const Harm&, Vec3, Vec3, EntityId) override {}
    } core_;
    std::vector<std::pair<EntityId, std::string>> cores_;  // and the gun each one feeds
    std::string coresOf_;
    float coreLook_ = 0;
    const Target* core(const Target* gun);  // the nearest one in sight; of that gun, if one fires
    void learns();
    NavPath round_;  // beside who has a shield
    size_t roundNext_ = 1;
    static constexpr float kCircles = 6;  // seconds. Guess
    float circled_ = 0;                   // so long he has gone round somebody without getting past the shield
    float roundSide_ = 0, roundFor_ = 0, blastWait_ = 0, burning_ = 0;
    bool blast_ = false;
    // Out of everybody's sight until it is well again; false: nothing to hide from, or nowhere.
    bool hides(GameInput& in);
    int seenFrom(Vec3 feet, int enough = 1) const;  // by how many; counts no further than `enough`
    float gunFor_ = 0;          // shot at one for so long. Those that stand that are left alone for a while
    void feel();  // what the last step did to it
    bool gathers(Vec3& at);
    bool card(Vec3& at, float& far);  // the nearest one it can walk to
    std::map<EntityId, int> cards_;   // how often it went for each
    float cardLook_ = 0;              // so many looks around until the next for one
    bool forCard_ = false, item_ = false;
    void follow(GameInput& in, Vec3 goal);
    void watchProgress();
    void seesLocked();
    std::vector<EntityId> lockedDoors_;  // and he has nothing to open them with
    std::vector<Aabb> shut_;             // theirs
    bool breaks(GameInput& in, Vec3 to);  // boards in the way there
    void startAround();
    void goAround(GameInput& in);
    void duck(GameInput& in, Vec3 to) const;  // under what is low on the way there
    // Live barriers, fire and the like.
    std::vector<Aabb> dangers() const;
    void keepOut(GameInput& in, const std::vector<Aabb>& of) const;
    // The nearest place it can walk to that no enemy sees (`hidden`), or from which one is to be seen.
    bool viewpoint(Vec3& at);
    void turn(GameInput& in, float yaw, float pitch, float rate);
    bool turnedTo(float within) const { return std::fabs(offYaw_) < within && std::fabs(offPitch_) < within; }  // after turn()
    bool knows(EntityId who) const;

    double time() const { return double(game_.ticks() - begun_) / kTicksPerSecond; }  // since then
    Game& game_;
    uint64_t begun_;
    NavScratch scratch_;
    NavPath path_;
    size_t next_ = 0;
    Vec3 pathGoal_, lastFeet_;
    float repath_ = 0, watching_ = 0, trigger_ = 0, stuck_ = 0, strafe_ = 1, strafeFor_ = 0;
    float barred_ = 0;  // how long there has been something in the line of a shot
    float change_ = 0;
    float better_ = 0;  // until it looks again for a better gun
    int strongest(float most) const;
    bool hiding_ = false;
    Vec3 hideAt_;
    float hideFor_ = 0, noHide_ = 0;
    float health_ = 0, sore_ = 0;  // after the last step, and what was lost lately
    float throw_ = 0;  // until it throws something again
    float quiet_ = 0, search_ = 0;  // since anybody was seen, and for the thing it goes to
    Vec3 thing_;
    std::vector<Vec3> searched_;
    float around_ = 0, sideways_ = 0, side_ = 1, yaw_ = 0;
    float vain_ = 0, closer_ = 0;
    int tries_ = 0;
    float boards_ = 0;  // for so long it goes on breaking them
    bool noWay_ = false;
    EntityId floor_ = kNoEntity;
    float floorAt_ = 0;
    bool viewing_ = false;
    Vec3 view_;
    float seek_ = 0, viewFor_ = 0;
    std::optional<Vec3> foeHome_;
    float glowSeen_ = 0;  // seconds that a newcomer has had a weak spot before his eyes
    float offYaw_ = 0, offPitch_ = 0;  // what was left to turn by

    std::optional<PhonePlayer> person_;
    std::mt19937 rng_;
    LookThumb across_, up_, acrossWas_, upWas_;  // the last two: before this step
    double turned_ = -1;
    Unsteady aim_;
    std::map<EntityId, Noticed> noticed_;
    EntityId aimsAt_ = kNoEntity, hitBy_ = kNoEntity;
    float hitFor_ = 0, wasWell_ = 100;
    float lowFor_ = 0, emptyFor_ = 0, reloads_ = 0;
    int kills_ = 0;
};

}  // namespace rage::game
