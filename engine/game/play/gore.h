// How a body comes apart, and what a thing breaks into: the decls of the types "gore" and "breakable". What it comes apart into are models that lie as the parts of a
// body do that stands with its arms down, looking along -y.
#pragma once
#include <functional>
#include <string>
#include <vector>

#include "engine/core/math.h"
#include "engine/game/world/decl_library.h"

namespace rage {
class GameData;
}

namespace rage::game {

struct GoreDef {
    struct Piece {
        std::string model;  // a prop
        Mat4 place;         // in that body; of a whole head: about the joint that it sat on
        Vec3 half;          // of its box, whose middle is the piece's own; zero if that is not known
        std::string stain;  // material of the mark that it leaves where it first hits something; may be empty
        float stainMin = 0, stainMax = 0;
        bool trails = false;  // blood, as it flies
        // Only of a thing: what it leaves behind, one every so many units, from a speed on and for so many seconds.
        std::string trail;
        float trailEvery = 0, trailFrom = 0, trailFor = 0;
    };
    struct Limb {
        std::string joint, holder;        // where it is cut off, and what it hung on
        std::vector<std::string> groups;  // damage groups; a hit there may cost it
        std::string stub;                 // a prop that closes the wound
        std::string sound;
        std::vector<Piece> pieces;
        bool whole = false;               // it stays in one piece, whose place is about the joint
        float needs = 0, chance = 1;      // the damage of the hit
        bool dismembers = false, beheads = false;  // by which kinds of harm
        bool sprays = false;
    };
    std::vector<Limb> limbs;   // no more than 31
    std::vector<Piece> body;   // all of it; empty: it stays whole
    std::string bodySound;

    std::vector<std::string> models() const, stains() const;
};

struct BreakDef {
    std::vector<GoreDef::Piece> pieces;
    std::string blast;  // an fx; may be empty
    float gravity = 750, bounce = 0.3f, seconds = 7;
    Vec3 from;                      // where in the thing the push comes from
    float push = 0, turns = 50;     // how hard, and how much it turns the pieces, in the units of the data
};

// The name of the decl of what a thing breaks into: its own model may be one, "breakable/….break". Empty: just gone.
std::string breaksInto(const Field& fields);

// Where the pieces of a broken model belong in the whole.
struct BrokenPiece {
    BrokenPiece(const Mat4& at, Vec3 box = {}) : place(at), half(box) {}
    Mat4 place;
    Vec3 half;
};
using BrokenSource = std::function<std::vector<BrokenPiece>(const std::string& model)>;
std::vector<BrokenPiece> brokenPieces(const GameData& game, const std::string& model);
GoreDef readGore(DeclLibrary& decls, const std::string& name, const BrokenSource& broken);  // empty if there is no such decl
BreakDef readBreakable(DeclLibrary& decls, const std::string& name, const BrokenSource& broken);  // the same

}  // namespace rage::game
