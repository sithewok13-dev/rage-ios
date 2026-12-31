// An animated model as the game uses it: which mesh of the scene it is, and where bullets hit it.
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "engine/anim/character.h"
#include "engine/anim/foot_hold.h"

namespace rage::game {

// Boxes around the vertices each joint moves, in the space of the joint. They follow the animation.
struct HitBox {
    int joint = 0;
    Aabb box;
    std::string damageGroup, painGroup;  // lower case names from the model's definition
};
std::vector<HitBox> makeHitBoxes(const AnimatedModel& model);

struct BodyHit {
    float fraction = 1;  // along the segment
    const HitBox* box = nullptr;
};
JointMatrix inverseRigid(const JointMatrix& a);  // of what turns, moves and scales evenly
// The first box on the segment a..b, given in model space. `model` holds the posed joint matrices.
bool hitBody(const std::vector<HitBox>& boxes, const std::vector<JointMatrix>& model, Vec3 a, Vec3 b, BodyHit& hit);

// A death animation. Some leave the body lying down; many end in mid-fall, for a simulated body to take over.
struct DeathClip {
    std::string alias, side, group;  // "death/light/front/head2", "front", "head"
};

struct CharacterModel {
    std::string def;       // as asked for
    std::string meshName;  // in Scene::meshes
    uint32_t mesh = kNone;
    AnimatedModel model;   // the vertices may be dropped once the scene has them
    // The same shape in the skin that shows where it was hurt; the name is empty if it has none.
    std::string woundedName;
    std::vector<std::string> woundedMaterials;  // for each of model.parts
    uint32_t wounded = kNone;
    // All of it with the lights of somebody without a shield of energy; kNone if its lights do not tell. See showsShield().
    std::string shieldlessName;
    std::vector<std::string> shieldlessMaterials;
    uint32_t shieldless = kNone;
    float dark = 0;        // how much more light it takes to be made out, 0 to 1: see darkness()
    std::vector<HitBox> hitBoxes;
    std::vector<JointShare> aim;  // joints that turn towards the target
    std::vector<DeathClip> deaths;
    mutable FootSteps steps;      // of the clips that were played with it

    // Surfaces that come and go, such as the magazines of a gun, are meshes of their own on the same joints.
    struct Piece {
        std::string surface;   // lower case
        std::string meshName;
        uint32_t mesh = kNone;
        AnimatedModel shape;   // only its geometry
    };
    std::vector<Piece> pieces;
    std::vector<DeathClip> falls;  // those that end before the body lies, for a Ragdoll to go on from
};
// Of somebody whose surface is that bright by itself (SurfaceBrightness). Dark armour is hard to see in a dim room, where pale skin
// with as much light would glow.
float darkness(float brightness);
// Takes these surfaces out of the model and makes pieces of them. Names are in lower case.
void splitPieces(CharacterModel& model, const std::vector<std::string>& surfaces);

using AnimSource = std::function<std::shared_ptr<const AnimClip>(const Md6Def& def, const std::string& alias, size_t variation)>;
void findDeathClips(CharacterModel& model, const AnimSource& anims);

}  // namespace rage::game
