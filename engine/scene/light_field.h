// The light at any place of a level, for what is not baked: characters, vehicles, weapons, props.
//
// It has three parts, as in the game's own shading (gameresources: renderProgs charactervmtr, vehiclevmtr):
//   * samples of the baked light, each a cube of six colours, found through an octree
//   * lamps that only light what moves; they are added to the cube
//   * the sun, if nothing of the level is in its way. That is looked up in a map of how far its light gets, made
//     once from the level's geometry
// Colours are factors on colours encoded for the screen, not linear light.
#pragma once
#include <array>
#include <cstdint>
#include <vector>

#include "engine/core/math.h"

namespace rage {

struct Environment;
struct Scene;

struct PlaceLight {
    Vec3 cube[6];       // for normals along +x, -x, +y, -y, +z, -z
    Vec3 toSun{0, 0, 1};
    Vec3 sun;           // black where it does not shine
    // Light on a surface. The shaders do the same.
    Vec3 on(Vec3 n) const {
        Vec3 c;
        for (int i = 0; i < 3; ++i) c += cube[2 * i + (n[i] < 0)] * std::fabs(n[i]);
        return c + sun * std::max(0.0f, dot(n, toSun) - kSunEdge);
    }
    static constexpr float kSunEdge = 0.2f;  // as in the game: grazing sunlight does not count
};
PlaceLight mix(const PlaceLight& a, const PlaceLight& b, float t);
// The same everywhere, from Environment's sun and ambient colours.
PlaceLight placeLight(const Environment& env);

// How far the sun reaches along lines through the level.
class SunMap {
public:
    // `area` is what matters; higher things outside of it still throw shadows into it.
    SunMap() = default;
    SunMap(Vec3 toSun, const Aabb& area, uint32_t size);
    void add(Vec3 a, Vec3 b, Vec3 c);  // a triangle that stops light
    void add(const SunMap& other);     // all that was added to that one, made for the same sun, area and size: for several threads
    // 0 to 1. `softness` is the radius in world units over which it is averaged.
    float visible(Vec3 p, float softness) const;
    bool empty() const { return depth_.empty(); }
    Vec3 toSun() const { return axis_[2]; }
    size_t bytes() const { return depth_.size() * 2; }
    float texel() const { return step_; }

private:
    Vec3 local(Vec3 p) const { return {(dot(p, axis_[0]) - origin_.x) / step_, (dot(p, axis_[1]) - origin_.y) / step_, dot(p, axis_[2]) - origin_.z}; }
    Vec3 axis_[3], origin_;
    float step_ = 1, depthStep_ = 1;
    uint32_t size_ = 0;
    std::vector<uint16_t> depth_;  // height towards the sun of the highest thing, in depthStep_, 0 for none
};

class LightField {
public:
    static constexpr uint16_t kLeaf = 0x8000;
    struct Lamp {
        Vec3 center;
        Vec3 axis[3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
        Vec3 radius;   // of its box: no light beyond
        Vec3 source;   // where it comes from
        Vec3 color;
        // A spotlight: along `target`, whose length is its reach; at its end `right` and `up` lead to its edges.
        bool spot = false;
        Vec3 target, right, up;
        // How much of its colour arrives.
        float reaches(Vec3 p) const;
    };
    // An octree over a cube around the origin; bit k of a child's number is set on the upper side of axis k.
    std::vector<std::array<uint16_t, 8>> nodes;
    std::vector<std::array<Vec3, 6>> samples;
    float halfSize = 32768;
    std::vector<Lamp> lamps;
    std::vector<Lamp> portrait;  // set up for certain people, for whom other lamps and the sun do not count: DynamicInstance::portrait
    SunMap sun;
    Vec3 sunColor;
    float scale = 2;       // of everything: the game doubles what is not baked, to match what is
    float smooth = 40;     // the light is averaged over about this distance, so that it does not jump
    float sunSoftness = 20;

    PlaceLight at(Vec3 p) const { return at(p, true); }
    PlaceLight at(Vec3 p, bool withLamps) const;
    // Of the portrait lamps and what is baked. That this stays is a guess: some who are only for such lamps have none near,
    // and would be black. How much it counts, 0 to 1: less at the edge of their reach, so that nobody who walks
    // out of it changes all at once.
    float portraitAt(Vec3 p, PlaceLight& out) const;
    size_t bytes() const { return nodes.size() * 16 + samples.size() * sizeof(samples[0]) + (lamps.size() + portrait.size()) * sizeof(Lamp) + sun.bytes(); }

private:
    const std::array<Vec3, 6>* sample(Vec3 p) const;
    void addBaked(Vec3 p, PlaceLight& l) const;
};

constexpr float kLeastLight = 0.34f, kLeastLightHeld = 0.42f;  // mean brightness of the six colours, sun included
// Of things that only stand about. Where the light falls below it they are then as bright as the walls that the makers lit; with
// kLeastLight they would glow there. Checked on some hundred things that each level has both ways.
constexpr float kLeastLightOfScenery = 0.12f;
// Of who fights the player and wears something dark. On a phone one has to see who shoots: with kLeastLight some in the prison
// could hardly be told from the wall behind them. Pale skin would glow with it, so how much of it counts depends on the model:
// DynamicInstance::foe.
constexpr float kLeastLightOfFoe = 0.65f;

// Light at a place: from the scene's field, or its Environment without one.
PlaceLight lightAt(const LightField* field, const Environment& env, Vec3 p);
// The same for what moves, never quite dark: the game also shows reflections on it, which are not drawn here, and in dim
// rooms they are what one sees of it. `held`: in the player's hands, where it must be made out. `away`: from the eye;
// what is as near as his hands, such as his arms in a film, has the same upper limit.
PlaceLight lightOnMoving(const LightField* field, const Environment& env, Vec3 p, bool held, float away = 1e9f, bool portrait = false, float least = kLeastLight, bool ownLamps = false);
struct DynamicInstance;
float leastLight(const DynamicInstance& i);
constexpr float kLeastOfSide = 0.42f;                            // of each of the six, where it is bright
constexpr float kBrightLight = 0.7f, kBrightRoom = 0.3f;         // of each of the six: from the first on it grows ever less, by the second at most
constexpr float kMostLightHeld = 0.8f;                           // of each of the six
constexpr float kHandsAway = 40, kHandsEnd = 80;                 // up to where that limit is whole, and from where on it is gone

// Merged geometry that is neither baked nor moves: puts the light of each vertex' place into its colour. The materials
// become copies that are `unlit` and scaled (kBakedScale), so that what moves can keep using the old ones.
constexpr float kBakedScale = 2;
void bakePlaceLight(Scene& scene, const LightField& field);

}  // namespace rage
