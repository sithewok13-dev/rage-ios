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
//   Traverse climbs, vaults or drops where the path data have an animated move for that
//   React    dives under fire, staggers, or stops for a show of rage
//   Own      does what its FighterKind says
//   Dead     falls as its death animation has it and then as a Ragdoll
//
// Mutants are of this kind too. What sets them apart comes from their decls and from the events of their clips; only
// how they run at one is decided here, see mutant_. The blows are in bandit_melee.cpp, the moves over things and the
// falling in bandit_traverse.cpp, what the mission tells one to do in bandit_scene.cpp.
#pragma once
#include <optional>

#include "engine/anim/character.h"
#include "engine/anim/foot_hold.h"
#include "engine/core/character_motion.h"
#include "engine/game/play/armour.h"
#include "engine/game/play/fighter_kind.h"
#include "engine/game/play/footwork.h"
#include "engine/game/play/assets.h"
#include "engine/game/play/bandit_traits.h"
#include "engine/game/play/inventory.h"
#include "engine/game/play/projectile.h"
#include "engine/game/play/ragdoll.h"
#include "engine/game/story/action_script.h"
#include "engine/game/story/mouth.h"

namespace rage::game {

class Game;

enum class MindControl : uint8_t { Led, Rage, None };

// See bandit_memory.cpp.
struct BanditMemory {
    Vec3 home, known;  // its post, and where it last knew the player to be
    float homeYaw = 0, limp = 1;
    bool sent = false, awake = false, hunts = false, drawn = false, guards = false;
    int32_t grenades = 0;
    std::string limping;
    std::vector<uint8_t> armour;
    // In the middle of a way that clips lead: into the level, over something, down from the sky, by order; or on foot
    // to where such a way in begins.
    enum class On : uint8_t { Floor, Entrance, Gate, Leap, Drop, Order, ToGate };
    On on = On::Floor;
    bool told = true;               // false: from a save of before there was this
    std::vector<std::string> clips;
    std::string step;               // Told::begun
    Vec3 from, to;                  // of all of it
    float fromYaw = 0;
    void io(StateIo& io, int version);
};

class Bandit {
public:
    enum class State : uint8_t { Idle, Enter, Notice, Chase, Shoot, Strike, Throw, Cover, Search, Traverse, React, Own, Dead };

    Bandit(Game& game, const Entity& entity);

    void step(Game& game, float dt);  // only while the entity is present
    bool stands() const;               // on a floor that may take it along
    void carry(World& world, Vec3 by, float turn);
    void show(Game& game);            // the mission brought it in
    void wasSent() { sent_ = alertAtOnce_ && !friendly_ && !turret_; }  // it did so before the game was loaded
    static Vec3 standing(Game& game, Vec3 feet);
    // A shot from `from` hit it. The damage is counted by the World, which then calls die().
    void hurt(Game& game, const HitBox* where, Vec3 from);
    void die(Game& game, Vec3 from);
    void lie(Game& game);  // died on an earlier visit
    void hear(Game& game, Vec3 where);  // a shot, or a companion's shout
    bool behindShield() const { return kind_ && kind_->shielded; }
    bool bearsShield() const { return kind_ && armour_.carried; }   // whether it is up or not
    bool heldOff() const { return heldOff_; }                       // the shield on his arm took the last hit
    float yaw() const { return yaw_; }
    static constexpr int kHard = 2;  // from this difficulty on they fire as often, and turn as fast, as the data says
    static constexpr float kShieldHalf = 0.55f;  // radians to each side that a carried shield covers: from further round, pictures show him beside it
    void calm(Game& game);              // back to its post, as at the start: after the player died
    void moveHome(Game& game);          // if a gate has shut between it and its post: to this side of it

    // ---- Orders of the mission, see order_part.cpp. From the first obey() until release() it does only that, unless a
    // fight may end it: then ordered() is false of its own accord.
    bool obey(Game& game, const SceneStep& step, float seconds);  // as SceneStage::act
    void rest() { told_.rests = true; }  // nothing more to come before somebody else tells it something
    void release(Game& game);
    bool ordered() const { return told_.on; }
    // In the middle of a clip that he was told to play. It may carry him a long way, turn him and set things off as it goes,
    // so that after loading it has to go on from there and not begin anew. One that leads over things begins again where it began.
    struct Acting {
        std::string clip, then, begun;
        float seconds = 0;
        bool way = false;
        Vec3 from;
        float yaw = 0;
        void io(StateIo& io);
    };
    Acting acting() const;  // no clip: he is not
    bool actsOn(Game& game, const Acting& a);
    bool unarmed() const { return unarmed_; }  // the weapon is not to be seen, by order
    bool stowed() const { return stowed_; }    // nor before he fights
    void setUnarmed(bool on) { unarmed_ = on; }

    // ---- For who sits at a mounted gun. From the first sit() on somebody else decides where it is and what it does.
    // `stands`: he is on his feet behind it, dies like anybody and can go again; see leave().
    void sit(Game& game, Vec3 feet, float yaw, bool stands = false);
    void arm(const WeaponDef& gun, const std::string& death) {
        if (!sits_) own_ = weapon_, ownGun_ = gun_, ownSecond_ = second_;
        weapon_ = gun, gun_ = second_ = nullptr, death_ = death;
    }
    void leave(Game& game);  // back to his own weapon and his own mind
    // Runs there whatever else he had in mind; null: no longer.
    void errand(Game& game, const Vec3* goal);
    bool sitting() const { return sits_; }
    bool busy() const { return turret_ || errand_; }
    void perform(Game& game, const std::string& alias, bool loop, float fade = 0.2f);
    bool performed() const { return player_.finished(); }
    void attend(Game& game, bool on) { if (on != fighting()) enter(game, on ? State::Shoot : State::Idle); }
    // On its own feet again, or falling if there is no floor; a dead one falls down. Here is its post from now on.
    void stand(Game& game);
    // Where something of it is that has this tag in its model; false without one. In the world, as it is posed now.
    bool tag(std::string_view prop, std::string_view name, Mat4& out);
    const CharacterModel* model() const { return model_; }
    void aimAnew() { aimTime_ = 0; }  // what it shoots at has become something else
    // One shot out of `barrel`.
    void fireFrom(Game& game, Vec3 barrel, Vec3 target, float spreadDegrees) { barrel_ = barrel, clip_ = 1000, volley(game, barrel, target, spreadDegrees); }

    // ---- Not its own master for a while; in weapon_control.cpp.
    void shock(Game& game, float seconds);  // cramps, and can do nothing
    bool shocked() const { return shock_ > 0; }
    bool canBeControlled(const Game& game) const;
    MindControl mindControl(Game& game) const;  // what that bolt does to its kind
    float eventAt(const char* type, float fallback) const;  // seconds into the clip that is playing
    void control(Game& game, bool on);
    bool controlled() const { return controlled_; }
    void lead(Vec3 wish, float yaw) { lead_ = wish, leadYaw_ = yaw; }  // wanted in every step while controlled
    uint32_t struckBy = 1;  // HarmKinds of what hit it last
    bool blownUp = false;   // nothing is left to draw

    // A segment in world space against the body as it is posed now.
    bool hitBy(Vec3 a, Vec3 b, BodyHit& hit);
    float damageScale(const HitBox* where) const;
    void draw(DynamicFrame& frame, const Game& game, float ahead);
    // For gore_part.cpp. What moves in the bind pose with this joint is there in the world; false without a model.
    bool bone(int joint, float ahead, Mat4& out);
    void wound(const HitBox* where, Vec3 at, float damage);  // shows from now on; `at` in the world
    void sever(int joint);  // it and what hangs on it are not drawn any more

    EntityId entity() const { return entity_; }
    State state() const { return state_; }
    bool dead() const { return state_ == State::Dead; }
    bool fighting() const { return state_ != State::Idle && state_ != State::Search && state_ != State::Dead; }
    bool mutant() const { return mutant_; }
    bool threatens() const { return fighting() && foe_.isPlayer && sinceSeen_ < kGivesUpSaving; }  // knows where the player is
    Vec3 feet() const { return motion_.feet; }
    Vec3 eye() const { return motion_.feet + Vec3{0, 0, (sits_ && !stands_) || low() ? eyeHeight_ * 0.55f : eyeHeight_}; }
    const HitBox* trunkBox() const;  // of his chest
    const HitBox* headBox() const;  // null: its model has none
    Vec3 head();                    // the middle of that, as he holds it now; without one where the eyes are
    Vec3 chest() const { return trunk_ ? *trunk_ : motion_.feet + Vec3{0, 0, eyeHeight_ * (sits_ && !stands_ ? 0.32f : low() ? 0.4f : middle_)}; }
    const Capsule& capsule() const { return tuning_.capsule; }
    const WeaponDef& weapon() const { return weapon_; }
    const BanditTraits& traits() const { return traits_; }
    // Behind cover and not leaning out.
    bool hiding() const { return state_ == State::Cover && (act_ == Act::Hide || act_ == Act::Reload); }
    bool gone() const { return gone_; }  // the body went away
    // Only for one that has died, even if it does not know yet: by what killed it or strikes it now. Too little to lift it does nothing.
    void throwBody(Vec3 velocity);
    const Ragdoll& ragdoll() const { return doll_; }
    // The place it is in or on its way to; null if none.
    const Vec3* coverSpot() const { return state_ == State::Cover ? &spot_ : nullptr; }
    bool afraid() const { return afraid_ > 0; }
    bool comingRound() const { return flank_.has_value(); }  // on its way to the player's side
    void comment(Game& game, const char* event, float chance) { say(game, event, chance); }
    // He saw a comrade die.
    void lost(const Bandit& other) {
        if (other.traits_.clan == traits_.clan) ++felled_, fear_ += 0.5f;
        bodies_.push_back(other.entity_);
    }
    void missed(Game& game, Vec3 from, Vec3 to);  // a shot of the player's went that way
    bool searched = false;  // the player took what the body had
    BanditMemory memory();
    // `goesOn`: a save of this very moment, not a level that the player had left.
    bool goesOnWay(Game& game, const BanditMemory& m);
    void recall(Game& game, const BanditMemory& m, bool goesOn);
    std::string facts() const;  // what a save or a second visit may change about it, for rage_play

    // See bandit_kind.cpp.
    float takes(Game& game, const HitBox* where, float damage, Vec3 from, bool blast, bool& stopped);
    void limp(Game& game, const HitBox* where);  // after a hit: whether it is a wounded man now
    // On the side of the player, or on none that minds them.
    bool friendly() const { return friendly_; }  // does nothing to the player
    // Somebody it is after by name, who may be no fighter: a workman for one, whom it leaves alone otherwise.
    void goesFor(EntityId who);
    // Whether the player's shots are meant for him. Some mutants leave the player alone and go for others.
    bool quarry() const { return !friendly_ || quarry_; }
    EntityId foe() const { return foe_.id; }
    bool firing() const { return firing_ > 0; }
    Vec3 velocity() const { return motion_.velocity; }
    const ClipPlayer& moves() const { return player_; }
    Vec3 barrel() { return muzzle(); }  // the end of it
    // Comes down on a jet pack from there, and fights when it is on the ground. False if it cannot, or that is too low.
    // For drop ships: show the soldier first (World::setHidden), then call this. `land`: where, near to below it.
    bool dropFrom(Game& game, Vec3 from, const Vec3* land = nullptr);
    void fallOn(Game& game, Vec3 land);  // what he was about to come down on is no longer there
    bool packed() const { return pack_; }  // with the jet pack on the back
    void shortOut(Game& game);  // an electric pulse
    bool electric() const { return electric_; }  // such a pulse hurts him: machines, and who wears powered armour
    void turnOn(Game& game, EntityId who);
    void resent(Game& game, EntityId who);  // was hurt by that one, with whom he may have been at peace
    bool dropping() const { return dropping_; }
    const FighterKind* kind() const { return kind_.get(); }
    const Armour& armour() const { return armour_; }

private:
    bool bound(Game& game) const;
    static constexpr float kGivesUpSaving = 3;  // seconds without a sight of the player after which the game may be saved
    bool held(Game& game, float dt);  // the step of one that is shocked or controlled. False: it is neither
    const char* shockDeath(const Game& game) const;
    float shock_ = 0, leadYaw_ = 0;
    bool controlled_ = false;
    Vec3 lead_;
    // Part of a swing that is dangerous, from the events of its clip.
    struct Blow {
        float from = 0, until = 0;             // frames
        enum class With : uint8_t { Weapon, Joints } with = With::Weapon;
        bool left = false, right = false;      // which hand's weapon; neither: both
        std::string tag;                       // on the weapon
        bool blunt = false;                    // a punch or stamp: hits all that is close in front
        int a = -1, b = -1;                    // joints it is between; b may be -1
        float damage = 0;                      // 0: as the strike
        float push = 0;                        // how it throws whom it meets, as the data have it
        std::string how;                       // damage declaration, if the clip names one
        bool landed = false, swung = false;
        Vec3 last[2];                          // where the end was a step ago
    };
    void drop(Game& game, float dt);
    // Orders of its group. See bandit_orders.cpp.
    void findFloor(Game& game);
    Mover mover_ = Mover::Character;
    void takeOrders(Game& game, float dt);
    std::optional<Vec3> fakeEnemy(Game& game);
    bool mayShoot(Game& game) const;
    float firing_ = 0;             // above 0: counts as one who fires
    int most_ = -1;                // of the group may fire at the same time; -1: the level does not say
    bool fair_ = true;             // the level does not want an all-out fight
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
    bool strolls(Game& game, float dt);
    bool wander(Game& game, float dt);
    Vec3 strollTo_;
    float stroll_ = 0, strollWait_ = 4;
    bool sniper_ = true;  // on a stand only those whom the level sends as one
    bool holds() const { return post_ && !charging_ && !weapon_.melee && bored_ >= 0; }
    // Where it searches, by the level's marks for that.
    struct Corner {
        EntityId mark = kNoEntity;
        Vec3 at;
        float yaw = 0, sway = 0;     // how it looks about there
        float on = 0, there = 0;     // seconds on the way, and since it is there
        bool body = false;           // of a comrade, about whom it has not said anything yet
    } corner_;
    std::vector<EntityId> corners_;  // since it lost him
    float searched_ = 0;             // for how long since then
    std::vector<EntityId> bodies_;   // that it knows of
    bool searching(const Game& game) const;  // it may leave its place for that
    bool mourns(Game& game);         // see bandit_talk.cpp
    bool looked_ = false;            // for the first of them
    float bored_ = 0;              // below 0: has had enough of waiting there
    float falling_ = 0;            // seconds in which it runs to its post first
    float ordersWait_ = 0, fought_ = 0;
    uint32_t stage_ = 0;
    float callWait_ = 0;  // until it tells the others of its side again whom it fights
    void watchFoe(Game& game, float dt);
    bool meets(Game& game, Vec3 from, Vec3 to, float width, float* along, const HitBox** box = nullptr);
    void wound(Game& game, float damage, Vec3 from, const HitBox* box = nullptr, const std::string& how = {});
    void becomeKind(Game& game, const Entity& e);
    bool ownWay(Game& game, float dt);
    void lob(Game& game, float spread);
    void ownBlow(Game& game, const KindOrder& o);
    uint64_t bareParts();
    void drawLaser(DynamicFrame& frame, const Game& game, const Mat4& gun);
    void drawShield(DynamicFrame& frame, const Game& game, const Mat4& at);
    void enter(Game& game, State s);
    // Whether a fight may end what he was told to do. To ask heeds() does end it.
    bool mayEnd() const { return told_.fights == Told::Fights::Yes || (told_.rests && told_.fights == Told::Fights::Unsaid); }
    bool heeds(Game& game, State s);  // whether orders let it go over to that
    void serve(Game& game, float dt);
    // Walls that are there for characters only do not hold for long whom the level sends through them.
    static constexpr float kHeld = 0.4f;
    bool passes() const { return told_.held > kHeld; }
    bool orderedClip(Game& game, bool moves);
    void orderedMotion(const RigidTransform& moved, Game& game);
    void findPost(Game& game, const Entity& self);
    bool lookElsewhere(Game& game);  // the next place to search for the player; false: enough
    Vec3 roomNear(Game& game, Vec3 at) const;
    Vec3 placeOf(Game& game, const Entity& self) const;
    void perceive(Game& game, float dt);
    void think(Game& game, float dt);
    void follow(Game& game, float dt, Vec3 goal, float speed);
    // Out of a hole beside the floor that it knows, once it has been there long and nobody looks.
    void leaveHole(Game& game, float dt);
    NavOptions ways(Game& game) const;  // how it gets about
    void turnTo(float yaw, float dt);
    void shoot(Game& game, float dt);
    void strike(Game& game, float dt);
    void fire(Game& game, float extraSpread = 0);
    // The weapon counts as fired from `from`; whether it hits is up to the dice.
    void volley(Game& game, Vec3 from, Vec3 target, float spreadDegrees);
    bool burst(Game& game, float dt);  // pulls the trigger as its weapon wants. False: the clip is empty
    void reload(Game& game, const std::string& alias);
    bool startStrike(Game& game, float distance);
    void readBlows(Game& game);
    bool blowPlace(const Blow& blow, bool left, Vec3& from, Vec3& to);
    bool lands(Game& game, Blow& blow, const HitBox*& box);
    float strikeScale();  // of the root motion, for this moment
    bool react(Game& game, std::initializer_list<const char*> what);  // false if it has no animation for any
    bool dive(Game& game);
    bool stagger(Game& game, bool front);
    bool shuns(Game& game);
    bool evades(Game& game, float ahead, float aside);  // a dive, if there is room, with these chances
    void minds(Game& game, float dt);                   // that it is being aimed at, and that its comrades die
    bool comesRound(Game& game, float dt);              // goes out of the player's sight to a place at his side
    float aimedAt_ = 0, fear_ = 0, afraid_ = 0, flankWait_ = 0, flankFor_ = 0;
    std::optional<Vec3> flank_, flankOf_;  // where it goes to come from the side, and where the player was then
    bool reels(Game& game, const HitBox* where, Vec3 from);  // the same for people, by how hard and where they were hit
    const NavMesh& nav(const Game& game) const;
    // Moves over things and into the level: clips played one after another with nothing in the way, bent so that they
    // end at `to` if that is known.
    bool startWay(Game& game, State as, std::vector<std::string> clips, Vec3 from, float yaw, const Vec3* to);
    bool traverse(Game& game, size_t traversal, Vec3 from);
    bool traverseTo(Game& game, const Entity& traversal);
    void moveOn(Game& game, const RigidTransform& moved);
    void stepWay(Game& game, float dt);
    void findGate(Game& game, const Entity& self);
    void fall(Game& game, float dt);
    bool startFalling(Game& game);
    void hurl(Game& game, float dt);
    bool findCover(Game& game);
    void cover(Game& game, float dt);
    void act(Game& game, int what);
    void toss(Game& game);
    bool ranged() const { return !weapon_.melee; }
    bool marksman() const;
    float fireRange() const;
    bool gunFree(Game& game, Vec3 target, Vec3 middle);
    bool low() const { return state_ == State::Cover && crouched_ && act_ != Act::Run && !(act_ == Act::Fire && side_ == 0); }
    void checkFloor(Game& game);
    void squeeze(Game& game, float dt);
    void animate(Game& game, float dt);
    void play(Game& game, const std::string& alias, bool loop, float fade = 0.2f);
    std::shared_ptr<const AnimClip> clip(const Game& game, const std::string& alias, size_t variation = 0) const;
    void events(Game& game);
    void hum(Game& game, const std::string& type);  // a sound of the clip it plays, that may go on and on
    void hushClip(Game& game);
    void pose();
    Mat4 placement(float ahead) const;
    Vec3 local(Vec3 p) const;  // of a point in the world, without what placement() smooths
    Vec3 muzzle();
    // "awareness.enemySighted"; silent if its kind has no such line.
    bool say(Game& game, const char* event, float chance = 1, bool where = false);  // where: it says where the player is
    void saysByClip(Game& game, const std::string& voiceOver);
    const Entity* spot(Game& game) const;
    // See bandit_talk.cpp.
    void remark(Game& game, float dt);
    Bandit* comrade(Game& game, float within, bool blind = false) const;  // the nearest one of his clan; blind: who does not see the enemy
    // The alias of an animation for the weapon it holds, or the one for any weapon; empty if neither exists.
    const std::string& named(const Game& game, const std::string& what);

    EntityId entity_;
    const CharacterModel* model_ = nullptr;
    const CharacterModel* gun_ = nullptr;
    const JointTag* hand_ = nullptr;
    const CharacterModel* second_ = nullptr;  // in the left hand
    const JointTag* left_ = nullptr;
    std::string tool_;                        // held until he draws his gun
    bool beside_ = false;                     // in the left hand, with his gun in the other: until something disturbs him
    const JointTag* toolHand_ = nullptr;
    bool stowed_ = false;                     // the gun is not in the hand yet
    WeaponDef weapon_;
    ProjectileDef missile_;   // what it throws, or what its weapon fires
    bool hasMissile_ = false;
    ProjectileDef grenade_;
    int grenades_ = 0;
    BanditTraits traits_;
    std::map<std::string, std::string> names_;     // see named()
    std::map<std::string, double> said_;           // from when on he may say it again, for what each has his own time for
    int felled_ = 0;                               // of his comrades, before his eyes
    float remarkWait_ = 0, comes_ = 0;             // comes_: for how long the enemy has come nearer; below 0, gone further away
    bool calledCharge_ = false, calledFew_ = false, calledLimp_ = false;
    double speaking_ = 0;
    int speakingPriority_ = 0;
    bool telling_ = false;  // a line of a scene, which goes on
    std::map<std::string, float> damageScales_;
    std::string routine_;   // clip to loop while idle
    std::vector<std::string> entrance_;  // clips that bring it into the level
    bool mutant_ = false;   // comes running, in numbers, and does not care
    float run_ = 230;       // how fast it goes at the player
    // Wounded: which part was hit most, and the clip and share of the speed it leaves for running.
    bool canLimp_ = false, limps_ = false;
    float healthBefore_ = 0, limp_ = 1;
    float shunWait_ = 0;
    float felt_ = 0;  // share of the full health that the last hit took
    std::map<std::string, float> harmed_;
    std::string limping_;
    bool blind_ = false;  // until it is hit, touched, sent or hears something
    float halfView_ = 1.2f;  // radians to either side, before it is alarmed. Guess where the level does not say
    float wanders_ = 0;      // so far from its place while it has nothing to do
    // How a mutant runs: pieces that go on into one another, in this order and round again. And which one it is at.
    std::vector<std::string> running_ = {"combat/runforward"};
    size_t piece_ = 0;
    std::shared_ptr<const MoveTable> moves_;  // may be null
    std::vector<int> moveOf_;                 // by number of the path data's traversal; -1: cannot
    bool large_ = false;                      // goes by the path data for large ones
    bool stiff_ = false;                      // its death animations need no physics
    float fades_ = 0;                         // its body goes away at some time
    bool turret_ = false;   // stays where it is
    bool sits_ = false, stands_ = false;  // see sit()
    WeaponDef own_;         // what he had before arm()
    const CharacterModel* ownGun_ = nullptr;
    const CharacterModel* ownSecond_ = nullptr;
    std::optional<Vec3> errand_;
    std::string death_;     // clip of its end there
    std::string hums_, humType_;  // the clip of the last sound that may go on and on, and what event it was
    Vec3 barrel_;
    std::vector<EntityId> patrol_;
    std::string group_;
    bool alertAtOnce_ = false, returns_ = true, ifRoused_ = false;
    std::string cameBy_;  // the way in that his own list names
    bool huntsOn_ = false;  // did so when the game was saved, and will again
    bool sent_ = false;  // after the player, by the mission; does not give up for good
    float eyeHeight_ = 90;
    bool guards_ = false;   // home_ is a place that it does not leave to go after the player
    float lookout(Game& game) const;  // that, as things are where it stands
    static float attention(Game& game, Vec3 at);  // the share of the usual distance at which one is noticed there
    static constexpr float kTouches = 80;
    static constexpr float kSightRange = 2000;     // before it is alarmed
    float lookout_ = 0;     // looks out all around as far as this; 0: like most
    float maxSpeed_ = 260, turnRate_ = 6;

    // What it was told; see obey.
    struct Told {
        bool on = false;
        enum class Fights : uint8_t { Unsaid, No, Yes } fights = Fights::Unsaid;  // whether a fight may end it
        bool rests = false;      // nothing more to come until somebody else tells it something
        bool knows = false;      // where the player is: goes for him when it is over
        bool ready = false;      // the weapon is up
        int gait = 0;
        bool going = false;
        bool must = false;  // the level has it get there in any case
        float ahead = 0;    // seconds: straight on from where the path data end
        float held = 0;     // seconds that it has got nowhere by that
        Vec3 goal;
        float under = 0, expected = 0;  // seconds on the way
        float settle = 0, turn = 0;     // seconds left to come to stand exactly where and how it was told; how far that is
        Vec3 off;
        std::string clip, then;  // what it plays, and after that
        bool loop = false, played = false;
        bool way = false;        // a clip that carries it over things, see startWay
        Vec3 from;               // where that began
        float fromYaw = 0;
        std::string begun;       // the clip of a step that did not wait for its end
        std::string focus;
        bool trigger = false;
    } told_;
    void listen(Game& game);  // to what he is told from now on

    State state_ = State::Idle;
    float inState_ = 0;
    CharacterMotion motion_;
    MotionTuning tuning_;
    int floorWait_ = 0;           // steps until the next look at the floor
    Vec3 before_;                 // feet one step ago, for drawing in between
    float yaw_ = 0, yawBefore_ = 0, homeYaw_ = 0;
    Vec3 home_, wish_;
    float health_ = 100;
    bool electric_ = false;
    bool heldOff_ = false;

    // What it knows of the player.
    bool sees_ = false;
    bool hits_ = false;        // no more than air between it and what it sees; some things stop bullets only
    bool gunBarred_ = false;   // it looks over or round something that its gun does not
    float gunFor_ = 0;         // seconds of that
    static constexpr float kAnswersFor = 4;
    float answers_ = 0;        // seconds: shot at from afar, it shoots back from further than it would by itself
    float barred_ = 0;         // seconds in which that was not so
    float notice_ = 0, sinceSeen_ = 1e9f, senseWait_ = 0;
    Vec3 lastKnown_;

    // Path.
    NavPath path_;
    size_t next_ = 0;
    float repath_ = 0, stuck_ = 0;
    Vec3 around_;          // it has not got away from here for so many seconds, though it wants to
    float nowhere_ = 0;
    int holeTries_ = 0;    // places near it from which no way led to the foe either
    float plunge_ = 0;     // seconds in a deep fall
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
    float strikeFor_ = 0, strikeDamage_ = 0, strikeScale_ = 1, lastBlow_ = -1;
    std::string strikeAlias_;
    bool strikeMoves_ = false;
    std::vector<Blow> blows_;
    // The frames between which the clip's root motion is stretched to arrive at the player.
    float stretchFrom_ = -1, stretchTo_ = -1, stretchLeast_ = 1, stretchMost_ = 1.5f;
    bool leaps_ = false, stretching_ = false;
    float hop_ = 0;                            // how high it is over its place while leaping
    float strikeWait_ = 0;
    float leapWait_ = 2, throwWait_ = 1, reactWait_ = 0, diveWait_ = 0;
    std::string react_;
    bool reactMoves_ = false;
    bool thrown_ = false, empty_ = false;  // empty_: nothing in the right hand for the moment
    bool unarmed_ = false;

    // Cover. The sides are 1 left, -1 right and 0 over it.
    enum class Act : uint8_t { Run, Hide, Into, Fire, Out, Blind, Reload, Toss };
    Act act_ = Act::Run;
    Vec3 spot_, toward_;    // where, and the way to what gives cover
    bool crouched_ = false;
    int side_ = 0;
    float inAct_ = 0, actFor_ = 0, coverWait_ = 0;
    Vec3 leaned_;           // how far leaning out moved it

    // A move over something: see startWay.
    struct Way {
        std::vector<std::string> clips;
        size_t at = 0;
        int traversal = -1;
        bool comes = false;      // into the level, from where it was sent
        State after = State::Chase;
        Vec3 from, to;           // of all of it
        float fromYaw = 0;
        Vec3 place, off, miss;   // where the clips alone would have it, and what is added at the start and by the end
        float yaw = 0, turn = 0; // the same for the direction
        float length = 0, gone = 0, time = 0;
    } way_;
    EntityId gate_ = kNoEntity;             // a traversal it was told to come in by
    float gateFor_ = 0;

    // A dead body.
    Ragdoll doll_;
    Vec3 thrownBy_;  // when it falls
    int fallWait_ = 0;
    float airborne_ = 0, dead_ = 0;
    bool gone_ = false;
    std::vector<Vec4> wounds_;                 // see DynamicFrame::wounds; not kept in a save
    std::vector<std::pair<int, int>> severed_;  // joints, and the one at which each was cut

    // On a jet pack. See bandit_drop.cpp.
    bool dropping_ = false, landing_ = false, pack_ = false, jets_ = false;
    Vec3 dropAt_;
    float dropTo_ = 0, dropSpeed_ = 0, landScale_ = 1, landed_ = 0;
    std::string fallClip_, landClip_, packMesh_;
    // The one it fights.
    struct Foe {
        EntityId id = kNoEntity;
        Vec3 feet, eye, velocity;
        bool alive = false, low = false, isPlayer = false;
        bool spot = false;  // nobody, only a place to fire at
        Target* machine = nullptr;  // of the player's; good only while Game::targets() has it
    } foe_;
    float foeWait_ = 0;
    bool foeShows_ = false;  // see watchFoe
    std::vector<EntityId> named_;  // see goesFor
    const Entity* namedFoe(Game& game) const;  // the one it fights, if that is one of them and no fighter
    bool friendly_ = false, quarry_ = false;
    float foeLight_ = -1;  // DynamicInstance::foe; below 0: not known yet
    bool quarryOf(Game& game) const;
    Target* machineOf(Game& game) const;  // foe_.machine if it is still there
    uint32_t sidesSeen_ = 0;  // Allegiance::version() when that was so
    std::unique_ptr<FighterKind> kind_;
    KindOrder order_;
    Vec3 aimAt_;
    float middle_ = 0.7f;  // of the height of the eyes: where the most of it is
    void feelTrunk();
    std::optional<Vec3> trunk_;  // the same while it plays what the mission told it to, as it may squat or lie then
    int trunkWait_ = 0;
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
    // bandit_gait.cpp
    void gait(Game& game, bool busy, float dt);
    void walkClip(Game& game, const std::string& alias, float fade);
    void runOn(Game& game);
    void walkUnder(Game& game, float dt);
    void bringFeet();
    void legPose(Pose& pose);  // before the feet are held
    void holdFeet(Game& game, const Entity* self, float dt);
    Footwork feet_;
    FootHold stance_;
    ClipPlayer stride_;        // of the legs alone
    float under_ = 0;          // how much of it is seen
    const AnimClip* walking_ = nullptr;  // the last one he walked with
    const AnimClip* turning_ = nullptr;  // the one that brings his feet after
    std::string alias_;
    Twitches twitches_;
    float aimPitch_ = 0, voiceWait_ = 0;
    // What the pose was made of. It has to follow from how things are now, and not from when somebody last asked, or a shot
    // hits something else where nothing is drawn, or fewer pictures a second.
    struct Posed {
        uint32_t moves = 0;
        float up = 0, yaw = 0, twist = 0, under = 0;
        uint32_t stride = 0, held = 0, twitch = 0;
        Vec3 feet;
        bool dead = false, doll = false;
        bool operator==(const Posed& o) const {
            return moves == o.moves && twitch == o.twitch && up == o.up && twist == o.twist && under == o.under && stride == o.stride && held == o.held && yaw == o.yaw && feet.x == o.feet.x && feet.y == o.feet.y && feet.z == o.feet.z && dead == o.dead && doll == o.doll;
        }
    };
    Posed posedOf_;
    bool posed_ = false;
    Pose pose_;
    std::vector<JointMatrix> joints_, palette_, gunPalette_, secondPalette_;
    Mouth mouth_;                   // of those with a name; the others only cry
    std::vector<MouthShape> lips_;  // as they are now
};

const char* stateName(Bandit::State s);

}  // namespace rage::game
