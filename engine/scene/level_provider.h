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
    size_t memoryBudget = 0;  // rough limit in bytes for the filled Scene; 0 = no limit
    // Fraction done and a short description. Return false to cancel. May be empty.
    std::function<bool(float, const char*)> progress;
};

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
