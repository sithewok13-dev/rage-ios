// How level readers plug into the app and the preview tool.
//
// A reader (under engine/formats) implements LevelProvider and builds a CMake target named
// `rage_formats` that links `rage_engine` and defines registerFormatProviders(). When
// engine/formats/CMakeLists.txt exists the top-level build adds it, defines RAGE_HAVE_FORMATS,
// and both front ends list and load its levels with no further changes.
#pragma once
#include <functional>
#include <memory>

#include "engine/scene/scene.h"

namespace rage {

struct LevelInfo {
    std::string id;     // whatever load() needs to find it again
    std::string title;  // for people
};

struct LoadOptions {
    // Rough limit in bytes for the filled Scene, pages of virtual textures included; 0 = no limit.
    size_t memoryBudget = 0;
    // What the GPU can sample. Loaders give compressed textures in this form; ask the renderer.
    BlockFormats blockFormats = BlockFormats::BC;
    // Meshes to add besides what the level places, for DynamicInstance: characters, weapons, effects. They
    // keep their name in Scene::meshes; see findMesh(). The loader makes the materials.
    struct ExtraMesh {
        Mesh mesh;  // submesh materials are indices into `materials`. Without vertices: a static model of
                    // the game with the mesh's name is loaded (and left out if there is none)
        std::vector<std::string> materials;  // the game's names; uv are those of the material itself
    };
    std::vector<ExtraMesh> extraMeshes;
    // Says which placed entities the game may move or remove. Those become Scene::objects, the others are
    // merged into the level. Empty: nothing moves.
    std::function<bool(const std::string& entity, const std::string& className)> movable;
    // Those among them that carry a screen have a mesh, a material and a texture of their own. The texture is called
    // screenTexture(entity), is clear, and waits for a MovingPicture.
    // Whether Scene::collision is wanted. A game that is played has solids of its own (game/play/solids.h).
    bool collision = true;
    // Whether particles that only bend what is behind them, hot air and the waves of a blast, get their pictures: see
    // DynamicFrame::bends. Not yet for players.
    bool bends = false;
    // Fraction done and a short description. Return false to cancel. May be empty.
    std::function<bool(float, const char*)> progress;
};

constexpr uint32_t kScreenSize = 512;  // of that texture, both ways
inline std::string screenTexture(const std::string& entity) { return "screen of " + entity; }

class LevelProvider {
public:
    virtual ~LevelProvider() = default;
    // Lists the levels under `gameDir` (the user's "Rage" folder). Empty if it is not recognised;
    // `note` may then explain what is missing. Called off the main thread; keep it quick.
    virtual std::vector<LevelInfo> list(const std::string& gameDir, std::string* note) = 0;
    // Called off the main thread. Must cope with truncated or damaged files.
    virtual bool load(const std::string& gameDir, const std::string& id, const LoadOptions& options,
                      Scene& out, std::string& error) = 0;
};

class LevelRegistry {
public:
    struct Entry {
        LevelInfo info;
        LevelProvider* provider;
    };
    LevelRegistry() { registerCompiledIn(); }
    void add(std::unique_ptr<LevelProvider> p) { providers_.push_back(std::move(p)); }
    bool hasReaders() const { return !providers_.empty(); }
    std::vector<Entry> list(const std::string& gameDir, std::string* note = nullptr) const;
    // Loads, finalizes and validates. Exceptions from a reader become an error message.
    static bool load(const Entry& e, const std::string& gameDir, const LoadOptions& options, Scene& out,
                     std::string& error);

private:
    void registerCompiledIn();
    std::vector<std::unique_ptr<LevelProvider>> providers_;
};

void registerFormatProviders(LevelRegistry& registry);  // defined by rage_formats

// Inline because only the front ends, not rage_engine, are built with RAGE_HAVE_FORMATS.
#ifdef RAGE_HAVE_FORMATS
inline void LevelRegistry::registerCompiledIn() { registerFormatProviders(*this); }
#else
inline void LevelRegistry::registerCompiledIn() {}
#endif

}  // namespace rage
