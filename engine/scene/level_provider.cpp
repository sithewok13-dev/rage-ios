#include "engine/scene/level_provider.h"

#include <exception>

namespace rage {

std::vector<LevelRegistry::Entry> LevelRegistry::list(const std::string& dir, std::string* note) const {
    std::vector<Entry> out;
    for (auto& p : providers_) {
        try {
            for (LevelInfo& i : p->list(dir, note)) out.push_back({std::move(i), p.get()});
        } catch (const std::exception& e) {
            if (note) *note = std::string("Could not read the folder: ") + e.what();
        }
    }
    return out;
}

bool LevelRegistry::load(const Entry& e, const std::string& dir, const LoadOptions& options, Scene& out,
                         std::string& error) {
    try {
        out = Scene();
        if (!e.provider->load(dir, e.info.id, options, out, error)) {
            if (error.empty()) error = "The level could not be loaded.";
            return false;
        }
        if (out.name.empty()) out.name = e.info.title;
        finalize(out);
        return validate(out, &error);
    } catch (const std::exception& x) {
        error = x.what();
        return false;
    }
}

}  // namespace rage
