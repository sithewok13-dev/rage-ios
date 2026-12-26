// Ordinary pictures of the game as textures, apart from what a level's surfaces need: for what lies on the screen.
#pragma once
#include <map>
#include <string>
#include <vector>

#include "engine/formats/resources.h"
#include "engine/scene/scene.h"

namespace rage {

// As it is stored; false if there is none, or if it is of a kind that says more than its colours.
bool loadPlainImage(const GameData& game, const std::string& name, Texture& out);

// Such pictures by name, and their way into a scene.
class PlainImages {
public:
    void add(const GameData& game, const std::string& name);  // nothing happens if there is no such picture
    void add(const std::string& name, Texture texture) { waiting_.emplace_back(name, std::move(texture)); }
    void bind(Scene& scene);                         // adds them to its textures, before it goes to the renderer
    uint32_t find(const std::string& name) const;    // of Scene::textures; kNone if there is none

private:
    std::vector<std::pair<std::string, Texture>> waiting_;
    std::map<std::string, uint32_t> bound_;
};

}  // namespace rage
