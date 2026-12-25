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
#include "engine/game/story/anim_web.h"
#include "engine/game/story/interactions.h"
#include "engine/game/story/story.h"
#include "engine/game/story/voice_line.h"
#include "engine/scene/scene.h"

namespace rage::game {

// Where models, clips and lines come from. Any of them may be missing: a person without a model is not drawn
// but still talks; a line without a recording is skipped.
struct PeopleSources {
    std::function<const AnimatedModel*(const std::string& def)> model;  // stays valid; needs no vertices
    std::function<std::shared_ptr<const AnimClip>(const Md6Def& def, const std::string& clip)> clip;
    // `pick` chooses among several recordings.
    std::function<bool(const std::string& voiceOver, uint32_t pick, VoiceLine& out)> line;
    std::function<std::string(const std::string& key)> text;
};
// Reads from the game's archives and the string table that `text` stands for. `model` still has to be set.
PeopleSources peopleFromGame(std::shared_ptr<const GameData> game, std::shared_ptr<ClipLibrary> clips, DeclLibrary& decls,
                             std::function<std::string(const std::string& key)> text);
// The md6 defs that the settlers of a level need: their own and what they hold.
std::vector<std::string> peopleModels(const World& level, DeclLibrary& decls);

// The player, as people see him.
struct Listener {
    Vec3 feet, eye;
    float yaw = 0;
    // Whether nothing is in the way. May be null.
    std::function<bool(Vec3 from, Vec3 to)> sees;
};

struct SpeechCue {
    EntityId speaker = kNoEntity;
    std::string sample;  // "sound/vo/english/....wav"; empty: be quiet
    Vec3 mouth;
};

struct Subtitle {
    std::string speaker, text;
};

// A job that waits for an answer.
struct JobOffer {
    std::string job, title, summary, giver;
};

class People;

class Person {
public:
    EntityId entity() const { return entity_; }
    const std::string& name() const { return name_; }
    Vec3 feet() const { return feet_; }
    float yaw() const { return yaw_; }                    // of the entity
    float facing() const { return yaw_ + clipYaw_; }      // where the body looks
    Vec3 head() const;  // the eyes, where they are now
    bool talking() const { return speaking_; }
    const std::string& clipName() const;  // full name of what the body is doing
    const std::string& pose() const { return node_; }  // node of the web, "hands_relaxed/idle3"

    // The skinning palette, up to date after step(). Null when there is no model.
    const std::vector<JointMatrix>* palette();
    const std::vector<JointMatrix>& joints() { return palette(), joints_; }

private:
    friend class People;
    enum class Reason : uint8_t { None, Greeting, Message, Offer, End, Bye, Progress, Complete };
    struct Accent {
        int node = -1;
        double every = 0;  // seconds from one time to the next
        float least = 0, most = 0;  // how long a looping one lasts
        double ready = 0;
        bool looks = true;
    };

    void step(People& all, World& world, const Listener& who, float dt);
    void begin(People& all, World& world);
    void say(People& all, const std::string& voiceOver, Reason why);
    void silence(People& all);
    void lineOver(People& all, World& world);
    void heardOut(People& all, World& world);
    void talk(People& all, World& world);
    void go(int node);  // through the web
    void advance(People& all);
    void play(std::shared_ptr<const AnimClip> clip, bool loop, float fade);
    void animate(People& all, float dt, const Listener& who);
    std::shared_ptr<const AnimClip> clip(People& all, const std::string& name) const;

    EntityId entity_ = kNoEntity;
    uint32_t life_ = ~0u;
    bool present_ = false;
    std::string name_, talks_;  // the interaction decl
    Interactions interactions_;
    const AnimatedModel* model_ = nullptr;
    const AnimatedModel* held_ = nullptr;
    const JointTag* hand_ = nullptr;
    std::string modelName_, heldName_;
    Vec3 feet_;
    float yaw_ = 0, home_ = 0;
    bool turns_ = true;  // may turn on the spot to face the player

    // Body.
    std::shared_ptr<const AnimWeb> web_;
    ClipPlayer player_;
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
    std::vector<uint8_t> mouth_;  // joints the mouth shapes move
    std::vector<std::shared_ptr<const AnimClip>> shapes_;
    std::shared_ptr<const AnimClip> face_;  // additive
    float faceFrame_ = 0;

    // Talk.
    bool near_ = false, speaking_ = false, waiting_ = false;
    Reason why_ = Reason::None;
    std::string item_;     // name of the interaction under way
    std::string greeted_;  // of the one that was announced
    VoiceLine line_;
    float inLine_ = 0;
    size_t nextGesture_ = 0;

    bool posed_ = false;
    std::vector<JointMatrix> joints_, palette_, heldPalette_;
};

class People {
public:
    People(PeopleSources sources, Story& story, DeclLibrary& decls, uint32_t seed = 1);

    // Finds the settlers of a level that was just loaded. The world must stay until the next enter().
    void enter(World& world);
    void step(World& world, const Listener& player);

    // The one in front of the player who has something to say; kNoEntity if there is none.
    EntityId usable() const { return usable_; }
    // Talks to that person, or goes on to the next line when one is being said.
    void use(World& world);
    // Set while somebody waits for the answer to a job.
    const JobOffer* offer() const { return offer_ ? &*offer_ : nullptr; }
    void answer(World& world, bool accept);

    std::vector<SpeechCue> takeCues() { return std::exchange(cues_, {}); }
    Subtitle subtitle() const;  // of the nearest line; empty when nobody talks

    std::vector<Person>& all() { return people_; }
    Person* find(EntityId entity);
    bool present(const Person& p) const { return p.present_; }
    // Adds everybody who is there and what they hold. `meshOf` gives the mesh of an md6 def in the scene.
    void draw(DynamicFrame& frame, const std::function<uint32_t(const std::string& def)>& meshOf);

private:
    friend class Person;
    std::shared_ptr<const AnimWeb> web(const std::string& name);
    void cue(const Person& p, const std::string& sample);

    PeopleSources sources_;
    Story& story_;
    DeclLibrary& decls_;
    std::mt19937 rng_;
    std::vector<Person> people_;
    std::map<std::string, std::shared_ptr<const AnimWeb>> webs_;
    std::vector<std::string> shapeNames_;  // clips of the mouth shapes, in the order of the viseme set
    std::vector<SpeechCue> cues_;
    std::optional<JobOffer> offer_;
    EntityId offering_ = kNoEntity, usable_ = kNoEntity;
    Listener who_;
};

}  // namespace rage::game
