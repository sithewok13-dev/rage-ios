// Looks at the bones of everybody in every step for what somebody who watches them would find odd: feet that slide, bones that
// jump from one clip to the next, bodies above or in the floor, the pose without a clip, heads that look away while talking.
// It changes nothing. A line for each clip at the end, and with a file name one for each jump as it happens.
#pragma once
#include <cstdio>
#include <map>
#include <string>
#include <vector>

#include "engine/game/play/game.h"

namespace rage::game {

class Gait {
public:
    explicit Gait(const std::string& file);
    ~Gait();
    void step(Game& game);
    void report() const;

private:
    struct Frame {
        std::string kind;                    // of model, "bandits/ghost/ghost1/pistol.md6"
        const AnimatedModel* model = nullptr;
        const std::vector<JointMatrix>* joints = nullptr;  // in his own space
        Vec3 feet;
        float yaw = 0;
        const AnimClip* clip = nullptr;
        float frame = 0, frameBefore = 0;    // of it
        bool stands = false;                 // on a floor, alive
        bool falls = false;                  // dead, and a clip carries him
        bool talks = false;
        const char* state = "";
    };
    struct Rig {                             // what matters of a skeleton
        std::vector<int> toes, watched;      // toes: left, right
        int head = -1;
        float toeHeight = 0;                 // above the floor in the bind pose
        Vec3 ahead;                          // of the head in its own space
    };
    struct One {
        std::vector<Vec3> at[2];             // of the watched joints in his own space, one and two steps ago
        std::vector<Vec3> toes;              // in the world
        Vec3 feet;
        float yaw = 0, high = 0, low = 0, away = 0;
        std::string clip, before, stuck;
        float stuckFor = 0;
        int since = 0;                       // steps with this clip
        int step = -9;                       // when last seen
        EntityId carrier = kNoEntity;
        Vec3 carrierAt;
        void shift(Vec3 by) {
            for (std::vector<Vec3>* list : {&at[0], &at[1], &toes})
                for (Vec3& p : *list) p += by;
            feet += by;
        }
    };
    struct Sum {                             // by kind and clip; straight: slid apart from turning, own: what the clip has of it by itself, clip: how far that went
        double planted = 0, slid = 0, straight = 0, own = 0, clip = 0, gone = 0, turned = 0, seconds = 0;
        std::string where;                   // the worst second of it
        double worst = 0;
    };
    void look(Game& game, EntityId id, const Frame& f);
    const Rig& rig(const AnimatedModel& model);
    std::map<const AnimatedModel*, Rig> rigs_;
    std::map<EntityId, One> all_;
    std::map<std::string, Sum> sums_;
    std::map<std::string, std::pair<int, std::string>> jumps_;  // by kind and pair of clips
    std::map<std::string, double> none_, floats_, sinks_, away_, stuck_;  // seconds
    std::map<std::string, double[3]> feet_;  // seconds: seen, a foot in the ground, both off it
    std::FILE* file_ = nullptr;
    int now_ = 0;
};

}  // namespace rage::game
