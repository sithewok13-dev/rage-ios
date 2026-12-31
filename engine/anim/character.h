// Animated models ready to draw, loaded from the game's data, and a small player for their clips.
//
//   AnimatedModel ghost;
//   loadAnimatedModel(game, "bandits/ghost/ghost1/pistol.md6", "", ghost, error);
//   ClipLibrary clips(game);
//   ClipPlayer player;
//   player.play(clips.find(ghost.def, "pistol/combat/idle"), true);
//   ... each frame:
//   placement = placement * player.update(seconds);
//   player.pose(ghost.skeleton, pose);
//   modelMatrices(ghost.skeleton, pose, model);
//   skinningPalette(ghost.skeleton, model, palette);
#pragma once
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

#include "engine/anim/md6_anim.h"
#include "engine/anim/md6_def.h"
#include "engine/anim/pose.h"

namespace rage {

class GameData;

struct AnimatedModel {
    // Triangles with one material, after skins and after splitting merged surfaces into their source
    // materials. Texture coordinates are the source material's own (see MaterialDecl::mapping).
    struct Part {
        std::string material;
        uint32_t firstIndex = 0, indexCount = 0;
        std::string surface;  // name of the surface it came from
    };
    Md6Def def;
    Skeleton skeleton;
    std::vector<Vertex> vertices;       // bind pose
    std::vector<SkinWeights> weights;   // one per vertex
    std::vector<uint32_t> indices;      // counter-clockwise
    std::vector<Part> parts;
    Aabb bindBounds;
};

// Fills everything but `def` from a .bmd6model file.
bool buildAnimatedModel(const std::vector<uint8_t>& file, const Skin* skin, AnimatedModel& out, std::string& error);
// Resolves an md6Def with its parents, its mesh and a skin. An empty skin name means no replacement.
bool loadAnimatedModel(const GameData& game, std::string_view md6Def, std::string_view skin, AnimatedModel& out,
                       std::string& error, KnownMd6Defs* known = nullptr);

// Where a tag is, in model space.
RigidTransform tagTransform(const JointTag& tag, const Skeleton& skeleton, const std::vector<JointMatrix>& model);

// The members of a group with their weights, for turnJoints: group("headTrackingGroup", "aim") spreads an
// aiming turn over the spine. Joints that the skeleton lacks are left out.
std::vector<JointShare> jointShares(const JointGroup& group, const Skeleton& skeleton);

// Loads clips on first use and keeps them. Not for use from several threads at once.
// Several threads may use it at once.
class ClipLibrary {
public:
    explicit ClipLibrary(const GameData& game) : game_(game) {}
    // By full name, "md6/.../idle.md6anim". Null if missing or damaged.
    std::shared_ptr<const AnimClip> load(std::string_view name);
    // By alias or full name. Variations are numbered from 0; the number wraps.
    std::shared_ptr<const AnimClip> find(const Md6Def& def, std::string_view name, size_t variation = 0);
    size_t size() const;

private:
    const GameData& game_;
    mutable std::mutex lock_;  // of clips_
    std::map<std::string, std::shared_ptr<const AnimClip>> clips_;
};

// Twitches on top of the pose, one for every hit. Each comes on within a moment instead of at once, and so goes when the next
// one comes before it is over.
class Twitches {
public:
    // Null, or a clip that is no change to a pose: only what there is goes.
    void hit(std::shared_ptr<const AnimClip> clip);
    void step(float dt);
    void add(const Skeleton& skeleton, Pose& pose) const;
    uint32_t changes() const { return changes_; }  // another number once the pose may be another

private:
    static constexpr float kSeconds = 0.07f;  // guess: until all of it is there
    static constexpr size_t kMost = 4;
    struct One {
        std::shared_ptr<const AnimClip> clip;
        float frame = 0, share = 0;
        bool goes = false;
    };
    std::vector<One> all_;
    uint32_t changes_ = 0;
};

// Plays one clip at a time, fading from whatever was showing when the next one starts.
class ClipPlayer {
public:
    // Null stops the motion and keeps the pose of the bind position. Restarts if the clip is already playing. It fades from
    // what the one before has come to, whether or not anybody asked for that pose: what a shot hits must not depend on what is
    // drawn. One that has not lasted for a step was never seen, and is left out.
    void play(std::shared_ptr<const AnimClip> clip, bool loop, float fadeSeconds = 0.15f);
    // Goes to that frame of a clip that has just begun, as to keep the feet in step.
    void seek(float frame) { frame_ = previous_ = clip_ ? clampf(frame, 0, clip_->lastFrame()) : 0; }
    // Advances time and returns the root motion of this step, in the character's space before it.
    RigidTransform update(float seconds);
    // The current pose, without root motion.
    void pose(const Skeleton& skeleton, Pose& out);

    const AnimClip* clip() const { return clip_.get(); }
    float frame() const { return frame_; }
    float previousFrame() const { return previous_; }  // before the last update; for eventsBetween
    bool looping() const { return loop_; }
    uint32_t changes() const { return changes_; }  // another number once the pose may be another
    bool finished() const { return !clip_ || (!loop_ && frame_ >= clip_->lastFrame()); }
    float speed = 1;  // playback rate, not negative

private:
    struct Moment {
        std::shared_ptr<const AnimClip> clip;
        float frame = 0, fade = 0, fadeLength = 0;
    };
    static constexpr size_t kMostPast = 16;  // that fade into one another at once
    static void show(const Moment& m, const Skeleton& skeleton, const Pose& from, Pose& out);

    std::shared_ptr<const AnimClip> clip_;
    bool loop_ = false, lasted_ = false;
    float frame_ = 0, previous_ = 0;
    float fade_ = 0, fadeLength_ = 0;
    uint32_t changes_ = 0;
    Pose from_;
    std::vector<Moment> past_;  // what comes after from_ and before the clip: worked out once somebody asks
};

}  // namespace rage
