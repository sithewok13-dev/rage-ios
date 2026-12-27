// The mood of a level as its files describe it: fog and colours ("env" declarations), the boxes in which others apply,
// lights for what moves, the sun, and the grid of baked light.
#pragma once
#include <memory>
#include <string>

#include "engine/formats/level.h"
#include "engine/formats/resources.h"
#include "engine/scene/light_field.h"
#include "engine/scene/scene.h"

namespace rage {

// Reads one "env" declaration on top of what is in `look`. `parents` are the names it inherits from, in order.
bool parseLook(std::string_view text, Look& look, std::vector<std::string>& parents, std::string& error, std::string* around = nullptr);
// The same by name, with all it inherits. False if there is none.
// `around`: the picture of the surroundings that surfaces reflect.
bool loadLook(const GameData& game, const std::string& name, Look& look, std::string* around = nullptr);

// A picture of the surroundings that Look::around can stand for. False if it is missing or unusable.
bool loadSurroundings(const GameData& game, const std::string& name, Surroundings& out);

// Collects what is needed while the entities of a level are read: pass collect() to parseEntities.
class LevelMood {
public:
    void collect(const LevelEntity& e, const DeclNode* edit);
    struct Area {
        std::vector<std::string> layers;
        std::string look;
        LookArea box;
    };
    std::string look;  // of the level
    std::vector<Area> areas;
    std::vector<LightField::Lamp> lamps;
    std::vector<std::vector<std::string>> lampLayers;
    std::vector<LightField::Lamp> portrait;  // LIGHT_PRIVATE_...: for those who are "privateLightOnly"
    std::vector<std::vector<std::string>> portraitLayers;
    struct Thrown {  // its pictures come from the material
        std::string material;
        std::vector<std::string> layers;
        bool off = false;
        Vec4 color{1, 1, 1, 1};
        ThrownLight light;
    };
    std::vector<Thrown> thrown;
    bool hasSun = false;
    Vec3 toSun, sunColor{1, 1, 1};
};

// Fills Scene::environment and Scene::light. The scene's geometry must be there, for the shadows of the sun.
void applyMood(const GameData& game, const std::string& map, const LevelMood& mood, const EntityFile& entities, const Aabb& playable, Scene& scene);

}  // namespace rage
