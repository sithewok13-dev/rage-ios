// One armed character: what it knows, what it decides, and how it moves and looks.
//
//   Idle     stands, goes through its routine or walks its patrol
//   Notice   has seen or heard something and turns to it
//   Chase    runs to where it last knew the player to be
//   Shoot    in sight and in range: fires in bursts, reloads, steps aside
//   Strike   next to the player with something to hit with, or leaping there
//   Throw    throws its stick or a dagger from further away
//   Cover    runs to a place behind something, hides there and leans out to fire
//   Search   lost the player; looks around, then goes back
//   Dead
#pragma once
#include "engine/anim/character.h"
#include "engine/core/character_motion.h"
#include "engine/game/play/armour.h"
#include "engine/game/play/fighter_kind.h"
#include "engine/game/play/assets.h"
#include "engine/game/play/bandit_traits.h"
#include "engine/game/play/inventory.h"
#include "engine/game/play/projectile.h"

namespace rage::game {

class Game;

class Bandit {
public:
    enum class State : uint8_t { Idle, Enter, Notice, Chase, Shoot, Strike, Throw, Cover, Search, Own, Dead };

    Bandit(Game& game, const Entity& entity);

    void step(Game& game, float dt);  // only while the entity is present
    void show(Game& game);            // the mission brought it in
    static Vec3 standing(Game& game, Vec3 feet);
    // A shot from `from` hit it. The damage is counted by the World, which then calls die().
    void hurt(Game& game, const HitBox* where, Vec3 from);
    void die(Game& game, Vec3 from);
    void lie(Game& game);  // died on an earlier visit
    void hear(Game& game, Vec3 where);  // a shot, or a companion's shout
    void calm(Game& game);              // back to its post, as at the start: after the player died

    // ---- For who sits at a mounted gun. From the first sit() on somebody else decides where it is and what it does.
    void sit(Game& game, Vec3 feet, float yaw);
    void arm(const WeaponDef& gun, const std::string& death) { weapon_ = gun, gun_ = second_ = nullptr, death_ = death; }
    void perform(Game& game, const std::string& alias, bool loop, float fade = 0.2f);
    bool performed() const { return player_.finished(); }
    void attend(Game& game, bool on) { if (on != fighting()) enter(game, on ? State::Shoot : State::Idle); }
    // One shot out of `barrel`.
    void fireFrom(Game& game, Vec3 barrel, Vec3 target, float spreadDegrees) { barrel_ = barrel, clip_ = 1000, volley(game, barrel, target, spreadDegrees); }

    // A segment in world space against the body as it is posed now.
    bool hitBy(Vec3 a, Vec3 b, BodyHit& hit);
    float damageScale(const HitBox* where) const;
    void draw(DynamicFrame& frame, const Game& game, float ahead);

    EntityId entity() const { return entity_; }
    State state() const { return state_; }
    bool dead() const { return state_ == State::Dead; }
    bool fighting() const { return state_ != State::Idle && state_ != State::Search && state_ != State::Dead; }
    bool threatens() const { return fighting() && foe_.isPlayer && sinceSeen_ < 3; }  // knows where the player is
    Vec3 feet() const { return motion_.feet; }
    Vec3 eye() const { return motion_.feet + Vec3{0, 0, sits_ || low() ? eyeHeight_ * 0.55f : eyeHeight_}; }
    Vec3 chest() const { return motion_.feet + Vec3{0, 0, eyeHeight_ * (sits_ ? 0.32f : low() ? 0.4f : middle_)}; }
    const Capsule& capsule() const { return tuning_.capsule; }
    const WeaponDef& weapon() const { return weapon_; }
    const BanditTraits& traits() const { return traits_; }
    // Behind cover and not leaning out.
    bool hiding() const { return state_ == State::Cover && (act_ == Act::Hide || act_ == Act::Reload); }
    // The place it is in or on its way to; null if none.
    const Vec3* coverSpot() const { return state_ == State::Cover ? &spot_ : nullptr; }
    void comment(Game& game, const char* event, float chance) { say(game, event, chance); }
    bool searched = false;  // the player took what the body had

    // See bandit_kind.cpp.
    float takes(Game& game, const HitBox* where, float damage, Vec3 from, bool blast, bool& stopped);
    // On the side of the player, or on none that minds them.
    bool friendly() const { return friendly_; }
    EntityId foe() const { return foe_.id; }
    Vec3 velocity() const { return motion_.velocity; }
    // Comes down on a jet pack from there, and fights when it is on the ground. False if it cannot, or that is too low.
    // For drop ships: show the soldier first (World::setHidden), then call this.
    bool dropFrom(Game& game, Vec3 from);
    void shortOut(Game& game);  // an electric pulse
    void turnOn(Game& game, EntityId who);
    bool dropping() const { return dropping_; }
    const FighterKind* kind() const { return kind_.get(); }
    const Armour& armour() const { return armour_; }

private:
    void drop(Game& game, float dt);
    // Orders of its group. See bandit_orders.cpp.
    void findFloor(Game& game);
    Mover mover_ = Mover::Character;
    void takeOrders(Game& game, float dt);
    std::optional<Vec3> fakeEnemy(Game& game);
    bool mayShoot(Game& game) const;
    float firing_ = 0;             // above 0: counts as one who fires
    int most_ = -1;                // of the group may fire at the same time; -1: all
    bool atPost(float more = 0) const;
    bool allowed(Vec3 spot) const;
    struct Post {
        EntityId entity;
        Vec3 at;
        float radius;
    };
    std::optional<Post> post_;     // where it is to fight
    bool charging_ = false;        // goes for the enemy, whatever else it likes
    bool stays_ = false;           // does not give up looking
    bool holds() const { return post_ && !charging_ && !weapon_.melee && bored_ >= 0; }
    float bored_ = 0;              // below 0: has had enough of waiting there
    float falling_ = 0;            // seconds in which it runs to its post first
    float ordersWait_ = 0, fought_ = 0;
    uint32_t stage_ = 0;
    float callWait_ = 0;  // until it tells the others of its side again whom it fights
    void watchFoe(Game& game, float dt);
    bool meets(Game& game, Vec3 from, Vec3 to, float width, float* along, const HitBox** box = nullptr);
    void wound(Game& game, float damage, Vec3 from, const HitBox* box = nullptr);
    void becomeKind(Game& game, const Entity& e);
    bool ownWay(Game& game, float dt);
    void lob(Game& game, float spread);
    void ownBlow(Game& game, const KindOrder& o);
    uint64_t bareParts();
    void drawShield(DynamicFrame& frame, const Game& game, const Mat4& at);
    void enter(Game& game, State s);
    void findPost(Game& game, const Entity& self);
    Vec3 roomNear(Game& game, Vec3 at) const;
    Vec3 placeOf(Game& game, const Entity& self) const;
    void perceive(Game& game, float dt);
    void think(Game& game, float dt);
    void follow(Game& game, float dt, Vec3 goal, float speed);
    void turnTo(float yaw, float dt);
    void shoot(Game& game, float dt);
    void strike(Game& game, float dt);
    void fire(Game& game, float extraSpread = 0);
    // The weapon counts as fired from `from`; whether it hits is up to the dice.
    void volley(Game& game, Vec3 from, Vec3 target, float spreadDegrees);
    bool burst(Game& game, float dt);  // pulls the trigger as its weapon wants. False: the clip is empty
    void reload(Game& game, const std::string& alias);
    bool startStrike(Game& game, float distance);
    void hurl(Game& game, float dt);
    bool findCover(Game& game);
    void cover(Game& game, float dt);
    void act(Game& game, int what);
    void toss(Game& game);
    bool ranged() const { return !weapon_.melee; }
    float fireRange() const;
    bool low() const { return state_ == State::Cover && crouched_ && act_ != Act::Run && !(act_ == Act::Fire && side_ == 0); }
    void checkFloor(Game& game);
    void squeeze(Game& game, float dt);
    void animate(Game& game, float dt);
    void play(Game& game, const std::string& alias, bool loop, float fade = 0.2f);
    std::shared_ptr<const AnimClip> clip(const Game& game, const std::string& alias, size_t variation = 0) const;
    void events(Game& game);
    void pose();
    Mat4 placement(float ahead) const;
    Vec3 muzzle();
    // "awareness.enemySighted"; silent if its kind has no such line.
    void say(Game& game, const char* event, float chance = 1);
    // The alias of an animation for the weapon it holds, or the one for any weapon; empty if neither exists.
    const std::string& named(const Game& game, const std::string& what);

    EntityId entity_;
    const CharacterModel* model_ = nullptr;
    const CharacterModel* gun_ = nullptr;
    const JointTag* hand_ = nullptr;
    const CharacterModel* second_ = nullptr;  // in the left hand
    const JointTag* left_ = nullptr;
    WeaponDef weapon_;
    ProjectileDef missile_;   // what it throws, or what its weapon fires
    bool hasMissile_ = false;
    ProjectileDef grenade_;
    int grenades_ = 0;
    BanditTraits traits_;
    std::map<std::string, std::string> names_;     // see named()
    std::map<std::string, float> said_;            // seconds since the level began
    float speaking_ = 0;
    int speakingPriority_ = 0;
    std::map<std::string, float> damageScales_;
    std::string routine_;   // clip to loop while idle
    std::string entrance_;  // clip that brings it into the level
    bool turret_ = false;   // stays where it is
    bool sits_ = false;     // see sit()
    std::string death_;     // clip of its end there
    Vec3 barrel_;
    std::vector<EntityId> patrol_;
    std::string group_;
    bool alertAtOnce_ = false, returns_ = true;
    float eyeHeight_ = 90;
    bool guards_ = false;   // home_ is a place that it does not leave to go after the player
    float lookout_ = 0;     // looks out all around as far as this; 0: like most
    float maxSpeed_ = 260, turnRate_ = 6;

    State state_ = State::Idle;
    float inState_ = 0;
    CharacterMotion motion_;
    MotionTuning tuning_;
    int floorWait_ = 0;           // steps until the next look at the floor
    Vec3 before_;                 // feet one step ago, for drawing in between
    float yaw_ = 0, yawBefore_ = 0, homeYaw_ = 0;
    Vec3 home_, wish_;
    float health_ = 100;

    // What it knows of the player.
    bool sees_ = false;
    float notice_ = 0, sinceSeen_ = 1e9f, senseWait_ = 0;
    Vec3 lastKnown_;

    // Path.
    NavPath path_;
    size_t next_ = 0;
    float repath_ = 0, stuck_ = 0;
    float actual_ = 0;     // speed over the ground in the last step
    float squeeze_ = 0;    // seconds left of being thin
    Capsule whole_;        // the capsule when not
    Vec3 pathGoal_;
    size_t patrolAt_ = 0;
    float patrolWait_ = 0;

    // Weapon.
    int clip_ = 1;
    float burst_ = 0, pause_ = 0, reload_ = 0, aimTime_ = 0, strafe_ = 0, strafeWait_ = 1, kick_ = 0;
    bool struck_ = false;
    float strikeFor_ = 0, strikeDamage_ = 0, strikeScale_ = 1;
    std::string strikeAlias_;
    bool strikeMoves_ = false;
    float leapWait_ = 2, throwWait_ = 1;
    bool thrown_ = false, empty_ = false;  // empty_: nothing in the right hand for the moment

    // Cover. The sides are 1 left, -1 right and 0 over it.
    enum class Act : uint8_t { Run, Hide, Into, Fire, Out, Blind, Reload, Toss };
    Act act_ = Act::Run;
    Vec3 spot_, toward_;    // where, and the way to what gives cover
    bool crouched_ = false;
    int side_ = 0;
    float inAct_ = 0, actFor_ = 0, coverWait_ = 0;
    Vec3 leaned_;           // how far leaning out moved it

    // On a jet pack. See bandit_drop.cpp.
    bool dropping_ = false, landing_ = false, pack_ = false, jets_ = false;
    float dropTo_ = 0, dropSpeed_ = 0, landScale_ = 1, landed_ = 0;
    std::string fallClip_, landClip_, packMesh_;
    // The one it fights.
    struct Foe {
        EntityId id = kNoEntity;
        Vec3 feet, eye, velocity;
        bool alive = false, low = false, isPlayer = false;
        bool spot = false;  // nobody, only a place to fire at
    } foe_;
    float foeWait_ = 0;
    bool friendly_ = false;
    std::unique_ptr<FighterKind> kind_;
    KindOrder order_;
    Vec3 aimAt_;
    float middle_ = 0.7f;  // of the height of the eyes: where the most of it is
    uint32_t performed_ = 0;
    int shotsNow_ = 0;
    float straightWait_ = 0;
    bool straight_ = false, walks_ = false;
    Armour armour_;
    uint64_t bare_ = 0;           // parts of the model whose armour is gone
    uint32_t bareVersion_ = ~0u;
    std::string shieldMesh_;
    const JointTag* shieldTag_ = nullptr;

    // Looks.
    ClipPlayer player_;
    std::string alias_;
    std::shared_ptr<const AnimClip> pain_;
    float painFrame_ = 0, aimPitch_ = 0, voiceWait_ = 0;
    bool posed_ = false;
    Pose pose_;
    std::vector<JointMatrix> joints_, palette_, gunPalette_, secondPalette_;
};

const char* stateName(Bandit::State s);

}  // namespace rage::game
