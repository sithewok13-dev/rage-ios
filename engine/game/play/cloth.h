// Flags, banners and curtains (idFuncCloth). A sheet is a net of knots. Its picture is an ordinary mesh that has a joint
// for each knot, so to the renderers it is one more figure.
#pragma once
#include <map>
#include <string>
#include <tuple>
#include <vector>

#include "engine/game/world/world.h"
#include "engine/scene/level_provider.h"

namespace rage::game {

// `across` knots of each row lie along the pole of a flag; the rows follow each other away from it.
struct ClothShape {
    int across = 8, rows = 8;
    float acrossStep = 8, rowStep = 16;  // units between knots
    std::string material;                // empty: there is nothing to show

    bool operator<(const ClothShape& o) const { return key() < o.key(); }

private:
    std::tuple<int, int, float, float, const std::string&> key() const { return {across, rows, acrossStep, rowStep, material}; }
};
// Of an entity, whose fields may differ from the declaration that it names.
ClothShape clothShape(const Field& fields, DeclLibrary& decls);

LoadOptions::ExtraMesh clothMesh(const ClothShape& shape);  // both sides
std::string clothMeshName(const ClothShape& shape);

class ClothSheet {
public:
    struct Place {  // of the entity
        Vec3 origin;
        Axis axis;
        Vec3 of(Vec3 p) const { return origin + axis.toWorld(p); }
    };
    struct Held {
        size_t knot = 0;
        Vec3 at;                 // relative to the entity
        bool atFirst = false;    // only says where it hangs in the beginning
    };
    struct Ball {
        Vec3 at;
        float radius = 0;
    };

    ClothSheet(const ClothShape& shape, const Field& fields, Vec3 levelWind);

    // `steps` of 1/60 s at once, 1 or 2. `balls`: in the world, what it hangs around.
    void step(const Place& place, const std::vector<Ball>& balls, double seconds, int steps = 1);
    void forget() { settled_ = false; }  // it was out of sight; next time it hangs anew
    bool touched() const { return touched_; }  // by a ball in the last step

    const ClothShape& shape() const { return shape_; }
    float reach() const { return reach_; }  // no knot gets farther from the entity
    const std::vector<Vec3>& knots() const { return now_; }  // in the world
    const std::vector<Ball>& around() const { return balls_; }  // that are always there, relative to the entity
    // From the mesh to the world, `ahead` of the way from the step before to the last one.
    void pose(float ahead, std::vector<PaletteMatrix>& out) const;

private:
    struct Gust {
        Vec3 wind;
        float least = 0.3f, seconds = 2;
    };
    void hang(const Place& place);
    void move(const Place& place, const std::vector<Ball>& balls, double seconds, float dt);
    void tighten(size_t a, size_t b, float length, float part = 1);
    size_t knot(int row, int column) const { return size_t(row * shape_.across + column); }
    Vec3 windAt(double seconds) const;
    Vec3 normalAt(const std::vector<Vec3>& p, int row, int column) const;

    ClothShape shape_;
    float acrossStep_ = 8, rowStep_ = 16, reach_ = 0;
    std::vector<Held> held_;
    std::vector<Ball> balls_;
    std::vector<Gust> gusts_;
    Vec3 gravity_;
    float phase_ = 0;
    bool settled_ = false, touched_ = false;
    std::vector<Vec3> now_, before_, speed_;
    std::vector<uint8_t> fixed_;
};

}  // namespace rage::game
