// The settlers of a level: they stand in place with their animations, look at the player, greet, talk with
// moving lips and gestures, offer jobs and pay for them.
//
//   People people(sources, story);
//   people.enter(world);
//   each 1/60 s, before World::step:  people.step(world, player);
//                                     if (use was pressed && people.usable()) people.use(world);
//                                     if (people.offer()) ... people.answer(world, accepted);
//                                     for (cue : people.takeCues()) play or stop its recording
//   each frame:                       people.draw(frame, meshOf);
#pragma once
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include "engine/anim/character.h"
#include "engine/anim/foot_hold.h"
#include "engine/game/story/action_script.h"
#include "engine/game/story/anim_web.h"
#include "engine/game/story/interactions.h"
#include "engine/game/story/story.h"
#include "engine/game/story/mouth.h"
#include "engine/scene/scene.h"

namespace rage::game {

constexpr float kTalkReach = 160;  // from how far one can talk to somebody, over a counter for example (guess)

// Where models, clips and lines come from. Any of them may be missing: a person without a model is not drawn
// but still talks; a line without a recording is skipped.
struct PeopleSources {
    std::function<const AnimatedModel*(const std::string& def)> model;  // stays valid; needs no vertices
    std::function<std::shared_ptr<const AnimClip>(const Md6Def& def, const std::string& clip)> clip;
    // `pick` chooses among several recordings.
    std::function<bool(const std::string& voiceOver, uint32_t pick, VoiceLine& out)> line;
    std::function<std::string(const std::string& key)> text;
    // The way for somebody on foot, with the floor at its corners; empty if there is none. Without it they go straight.
    std::function<std::vector<Vec3>(Vec3 from, Vec3 to)> way;
    // The floor near a point, for feet.
    std::function<bool(Vec3 at, float& height)> floor;
    // And what a foot is seen to stand on.
    std::function<bool(Vec3 at, float& height)> ground;
};
// How far somebody has to be let down to stand on the floor; 0 if he stands, or if there is none within reach.
float heightOver(const std::function<bool(Vec3 at, float& height)>& floor, Vec3 feet);
// Reads from the game's archives and the string table that `text` stands for. `model` still has to be set.
PeopleSources peopleFromGame(std::shared_ptr<const GameData> game, std::shared_ptr<ClipLibrary> clips, DeclLibrary& decls,
                             std::function<std::string(const std::string& key)> text);
// The md6 defs that the settlers of a level need: their own and what they hold. Not the static models among those.
std::vector<std::string> peopleModels(const World& level, DeclLibrary& decls);
// Reads beforehand what the people of a level begin with: their clips, webs and talks. They stay with where
// `sources` and `decls` have them from. Else all of it would be read in the first step.
void readPeople(World& level, PeopleSources sources, DeclLibrary& decls);

// The player, as people see him.
struct Listener {
    Vec3 feet, eye;
    float yaw = 0;
    // Whether nothing is in the way. May be null.
    std::function<bool(Vec3 from, Vec3 to)> sees;
    // The step is one of those that a skipped film is over with at once: no time for him, nor for what is being said to him.
    bool skipping = false;
};

struct SpeechCue {
    EntityId speaker = kNoEntity;
    std::string sample;  // "sound/vo/english/....wav"; empty: be quiet
    Vec3 mouth;
    bool task = false;   // about a job or the story, and not only a greeting
    EntityId follows = kNoEntity;  // who takes it along, if that is not the speaker
};

struct Loudspeaker {
    Vec3 at;
    float reach = 0;
};

struct Subtitle {
    std::string speaker, text;
    std::string sample = {};  // that it belongs to
};

// A job that waits for an answer.
struct JobOffer {
    std::string job, title, summary, giver;
    std::string item;  // instead of a job: one of several things to choose from; saying no brings the next one
};

class People;

class Person {
public:
    EntityId entity() const { return entity_; }
    const std::string& name() const { return name_; }
    Vec3 feet() const { return feet_; }
    float yaw() const { return yaw_; }                    // of the entity
    float facing() const { return yaw_ + clipYaw_; }      // where the body looks
    Vec3 head();  // the eyes, where they are now
    bool talking() const { return speaking_; }
    bool walking() const { return !route_.empty(); }
    bool acting() const { return acting_; }               // in a scene
    const std::string& clipName() const;  // full name of what the body is doing
    const ClipPlayer& moves() const { return player_; }
    const AnimatedModel* model() const { return model_; }  // null: there is none
    const std::string& pose() const { return node_; }  // node of the web, "hands_relaxed/idle3"

    // The skinning palette, up to date after step(). Null when there is no model.
    const std::vector<JointMatrix>* palette();
    const std::vector<JointMatrix>& joints() { return palette(), joints_; }

private:
    friend class People;
    enum class Reason : uint8_t { None, Greeting, Message, Offer, End, Bye, Progress, Complete, Outfits, Scene };
    struct Accent {
        int node = -1;
        double every = 0;  // seconds from one time to the next
        float least = 0, most = 0;  // how long a looping one lasts
        double ready = 0;
        bool looks = true;
    };

    // Where he goes to by himself, one after the other.
    struct Stop {
        std::string node;  // an idActionNode
        Vec3 at;
        float yaw = 0;
    };

    void step(People& all, World& world, const Listener& who, float dt);
    void begin(People& all, World& world);
    void say(People& all, const std::string& voiceOver, Reason why, bool byClip = false);
    void silence(People& all);
    void lineOver(People& all, World& world);
    void heardOut(People& all, World& world);
    void talk(People& all, World& world);
    void showOutfit(People& all, const Interaction& i);
    void showErrand(People& all, World& world, const Interaction& i, const std::string& after);
    void go(int node);  // through the web
    void advance(People& all);
    void play(std::shared_ptr<const AnimClip> clip, bool loop, float fade);
    void animate(People& all, float dt, const Listener& who);
    void shift(People& all, World& world);
    void setDown(People& all, World& world);  // on the floor, if the map has him in the air
    std::shared_ptr<const AnimClip> clip(People& all, const std::string& name) const;
    // people_scene.cpp
    bool act(People& all, World& world, const SceneStep& s, float seconds, const Listener& who);
    void sceneOver();
    void settle(People& all, const Entity* place, const std::string& idle);  // what to do while nobody asks
    int nodeNamed(People& all, std::string name);  // -1 if there is none; may change the web
    void setIdle(int node);
    void walkTo(People& all, Vec3 to);
    void walk(People& all, World& world, const Listener& who, float dt);
    void roam(People& all, World& world, float dt);
    std::string pose(const char* kind, int number) const;

    EntityId entity_ = kNoEntity;
    uint32_t life_ = ~0u;
    bool present_ = false;
    std::string name_, talks_;  // the interaction decl
    Interactions interactions_;
    const AnimatedModel* model_ = nullptr;
    const AnimatedModel* held_ = nullptr;
    const JointTag* hand_ = nullptr;
    std::string modelName_, heldName_;
    void hideParts(World& world);
    bool around_ = false;    // the eye is inside him
    bool portrait_ = false;  // DynamicInstance::portrait
    uint64_t hidden_ = 0;  // parts of the model that are not to be seen; bit n + 1 for the part n
    Vec3 feet_;
    float yaw_ = 0, home_ = 0;
    std::optional<Axis> carried_;  // sits on something that turns him
    bool turns_ = true;  // may turn on the spot to face the player

    // Body.
    std::shared_ptr<const AnimWeb> web_;
    ClipPlayer player_;
    RigidTransform moved_;        // where the clip took him in this step
    std::string node_;
    int at_ = -1, idle_ = -1, talkNode_ = -1;
    std::vector<int> way_;       // nodes still to go through
    bool gesturing_ = false;     // a gesture of the line is playing instead of the web
    std::vector<Accent> accents_;
    int accent_ = -1;
    float pause_ = 0, hold_ = 0;  // seconds until the next accent, and left of a looping one
    double age_ = 0;
    float lookYaw_ = 0, lookPitch_ = 0;
    float clipYaw_ = 0;
    bool turning_ = false;
    std::vector<JointShare> look_;
    std::string baseWeb_;         // names of nodes without a web mean this one
    int poseNode_ = -1;           // that a scene wants instead of the idle one
    bool once_ = false;           // only until its clip is over

    // Going somewhere.
    std::vector<Vec3> route_;
    float pace_ = 0, blocked_ = 0;
    float gone_ = 0;              // units per second that he really gets on with
    bool pauses_ = false;         // is on his way, and held up
    Vec3 was_;
    FootHold stance_;
    const Legs* legs_ = nullptr;  // in People::steps_
    int walkNode_ = -1;
    float expected_ = 0;          // seconds that takes
    std::vector<Stop> stops_;
    size_t stop_ = 0;
    float stay_ = 0;

    // Scenes.
    bool acting_ = false, inScene_ = false;
    const SceneStep* saying_ = nullptr;  // whose line is being said
    std::string focus_;           // entity to look at instead of the player
    bool focusBody_ = false, mayLook_ = true;
    std::optional<Vec3> gaze_;    // where that is

    Mouth mouth_;
    std::shared_ptr<const AnimClip> face_;  // additive
    float faceFrame_ = 0;

    // Talk.
    bool near_ = false, speaking_ = false, waiting_ = false;
    bool byClip_ = false;  // the line belongs to the clip that he plays, which goes on
    Reason why_ = Reason::None;
    std::string item_;     // name of the interaction under way
    std::string greeted_;  // of the one that was announced
    size_t outfit_ = 0;    // the one that is shown
    bool serves_ = false;
    VoiceLine line_;
    float inLine_ = 0;
    size_t nextGesture_ = 0;

    bool posed_ = false;
    std::vector<JointMatrix> joints_, palette_, heldPalette_;
};

class People : public SceneStage {
public:
    People(PeopleSources sources, Story& story, DeclLibrary& decls, uint32_t seed = 1);

    // Finds the settlers of a level that was just loaded. The world must stay until the next enter().
    void enter(World& world);
    void step(World& world, const Listener& player);
    void beginAll(World& world);  // only for readPeople

    // The one in front of the player who has something to say; kNoEntity if there is none.
    EntityId usable() const { return usable_; }
    // Talks to that person, or goes on to the next line when one is being said.
    void use(World& world);
    // Set while somebody waits for the answer to a job.
    const JobOffer* offer() const { return offer_ ? &*offer_ : nullptr; }
    void answer(World& world, bool accept);
    // Offers what is on a job board, one after the other: refusing one shows the next.
    void readBoard(World& world, EntityId board);

    // Somebody who trades: he can always be talked to. When that comes to more than news of a job, takeServed() names him.
    void serve(EntityId entity);
    EntityId takeServed() { return std::exchange(served_, kNoEntity); }
    // Somebody who takes entries for races: he can always be talked to as well. takeRaceCall() names him when it comes to
    // that, after what he has to say, and circuitsOf gives the racecircuit decls he has.
    EntityId takeRaceCall() { return std::exchange(raceCall_, kNoEntity); }
    std::vector<std::string> circuitsOf(World& world, EntityId entity);
    void cutShort(World& world, EntityId entity);  // what he says to a customer; as if he had finished

    std::vector<SpeechCue> takeCues() { return std::exchange(cues_, {}); }
    Subtitle subtitle() const;  // of the nearest line; empty when nobody talks

    // A voice without a person, such as a loudspeaker: an entity with `voiceOver`.
    // If `person` is there and has nothing else to say, it is his line.
    void announce(World& world, EntityId speaker, EntityId person = kNoEntity);
    bool announce(World& world, EntityId speaker, const std::string& voiceOver, const std::string& nameKey);  // whether there is such a line

    // For whoever lets a voice be heard by himself: finds the line and, with `at`, shows its text as if it came from there.
    bool caption(EntityId speaker, const std::string& voiceOver, const std::string& nameKey, uint32_t pick, const Vec3* at, VoiceLine& line);
    // The same out of loudspeakers: the text is there for as long as one of them can be heard.
    bool caption(EntityId speaker, const std::string& voiceOver, const std::string& nameKey, uint32_t pick, const std::vector<Loudspeaker>& from, VoiceLine& line);
    // For whoever is none of us but speaks: his mouth at this moment, and the clips of all its shapes.
    std::vector<MouthShape> mouthOf(EntityId speaker) const;
    const std::vector<std::string>& mouthShapes() const { return shapeNames_; }
    void cut(EntityId speaker);  // the text of what he said goes: he says something else, or no more
    // On to that node of the web, through what lies between, and there he stays: a script asks for it.
    void sendTo(EntityId person, const std::string& node);

    bool moves(EntityId actor) const override;
    bool act(World& world, EntityId actor, const SceneStep& step, float seconds) override;
    void waits(World& world, EntityId actor, const SceneStep& step) override { if (others_) others_->waits(world, actor, step); }
    void setOthers(SceneStage* stage) { others_ = stage; }  // moves those in scenes who are no settlers; may be null
    // Those who act() for somebody else than a scene, and whether that is more than to stay where they are.
    void setTold(std::map<EntityId, bool> told) { told_ = std::move(told); }

    std::vector<Person>& all() { return people_; }
    Person* find(EntityId entity);
    bool present(const Person& p) const { return p.present_; }
    // Whether this one sits on something that moves; he is drawn here then, and nowhere else.
    bool carries(EntityId entity) const { return std::any_of(people_.begin(), people_.end(), [&](const Person& p) { return p.entity_ == entity && p.carried_; }); }
    // Adds everybody who is there and what they hold. `meshOf` gives the mesh of an md6 def in the scene.
    // Whoever `eye` is inside of is left out: the player may walk through people who stand in the way, and would see them from within.
    void draw(DynamicFrame& frame, const std::function<uint32_t(const std::string& def)>& meshOf, const Vec3* eye = nullptr);

private:
    friend class Person;
    std::shared_ptr<const AnimWeb> web(const std::string& name);
    void cue(Person& p, const std::string& sample);
    void playScenes(World& world);
    void nextOnBoard(World& world, const std::string& after);
    // What scenes changed about somebody for good; it is kept in the save, by map.
    struct Kept {
        bool ignores = false;     // does not greet
        std::string idle, place;  // node of the web, and group of action nodes
    };
    Kept kept(const Entity& e) const {
        const auto it = kept_.empty() ? kept_.end() : kept_.find(lowerName(e.name));
        return it == kept_.end() ? Kept() : it->second;
    }
    void keep(const Entity& e, const std::function<void(Kept&)>& change);
    struct Voice {
        EntityId entity;
        std::string name;
        VoiceLine line;
        Vec3 at;
        float in = 0;
        float reach = 0;  // as far as it is heard; 0: anywhere
        float held = 0;   // seconds for which its text gives way to a talk
        std::vector<Loudspeaker> others = {};
        EntityId mouth = kNoEntity;  // who says it, if the level has something else say it for him
    };
    Vec3 nearest(const Voice& v) const;  // where it comes from
    bool heard(const Voice& v) const;

    PeopleSources sources_;
    Story& story_;
    DeclLibrary& decls_;
    std::mt19937 rng_;
    FootSteps steps_;
    std::vector<Person> people_;
    SceneStage* others_ = nullptr;
    std::map<EntityId, bool> told_;
    std::map<std::string, std::shared_ptr<const AnimWeb>> webs_;
    std::vector<std::string> shapeNames_;  // clips of the mouth shapes, in the order of the viseme set
    std::map<std::string, Kept> kept_;  // by entity
    std::string keptAs_;
    std::vector<EntityId> scenes_;
    std::vector<EntityId> switches_;  // that hide or show parts of them
    int switched_ = -1;
    std::vector<Voice> voices_;
    std::vector<SpeechCue> cues_;
    std::optional<JobOffer> offer_;
    EntityId offering_ = kNoEntity, usable_ = kNoEntity, board_ = kNoEntity, served_ = kNoEntity, raceCall_ = kNoEntity;
    Listener who_;
};

}  // namespace rage::game
