// Reads "fx" declarations: what is seen, heard and felt when something happens to a thing. Each is a list of parts that
// begin with one event, such as FX_PROP_USE, and end with another or after their time. "" stands for FX_NONE: they begin
// as soon as the effect as a whole does.
//
// What the numbers of `shake` mean is worked out from how they are used, not known.
#pragma once
#include <string>
#include <string_view>
#include <vector>

#include "engine/core/math.h"

namespace rage {

struct FxPart {
    std::string name;
    std::vector<std::string> start, stop;  // any of these conditions, in upper case; none: FX_NONE
    bool startsWith(std::string_view condition) const;  // "": as soon as the effect does
    bool stopsWith(std::string_view condition) const;
    bool extra = false;              // only for certain kinds of ammunition or engines
    int ammo = -1;                   // the number of that kind, if it is one
    float delay[2] = {0, 0};         // seconds, between these
    float duration = 0, fadeIn = 0, fadeOut = 0;
    bool looping = false;            // until it is stopped
    std::vector<std::string> tags;   // where on the thing; none: where it is
    bool allTags = false;            // else any one of them
    bool follows = false;            // the thing, as it moves
    Vec3 offset, turn;               // turn: pitch, yaw and roll in degrees
    float size = 0;                  // of a mark, 0: as declared; of a model, how many times its own
    Vec4 color{1, 1, 1, 1};

    // One of these, by what is set.
    std::string particle, sound, mark, environment, model, flare;
    float flareFrom = 0, flareTo = 0;  // how far away it fades, if the second is more
    float spacing = 0;               // of the particle: left behind, one every so many units of the way
    bool onScreen = false;           // the particle is on the lens, of players up to `distance` away
    float distance = 0;
    float markSize = 0;
    float reach = 0;                 // of environment, radial blur and shaking; below 0: everywhere
    float radialBlur = 0;
    bool shakes = false;
    float shakePeriod = 0;           // seconds
    Vec3 shakeMove, shakeTurn;
    struct Light {
        Vec3 color;
        float radius = 0;            // 0: none
    } light;
};

struct FxDef {
    std::vector<FxPart> parts;
};

bool parseFx(std::string_view text, FxDef& out, std::string& error);

}  // namespace rage
