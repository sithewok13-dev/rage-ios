#include "engine/game/world/decl_library.h"

#include "engine/formats/resources.h"

namespace rage::game {
namespace {
constexpr int kMaxInherit = 32;  // the shipped decls go 7 deep
}

DeclLibrary DeclLibrary::fromGame(const GameData& game) {
    return DeclLibrary([&game](const std::string& type, const std::string& name, std::string& text) {
        const GameData::Hit hit = game.findFile((type == "maps" ? "generated/" : "generated/decls/") + type + "/" + name + ".decl");
        std::vector<uint8_t> bytes;
        std::string error;
        if (!hit || !game.read(hit, bytes, error)) return false;
        text.assign(bytes.begin(), bytes.end());
        return true;
    });
}

const Field* DeclLibrary::find(std::string_view type, std::string_view name) {
    return name.empty() ? nullptr : load(lowerName(type), lowerName(name), 0);
}

const Field* DeclLibrary::load(const std::string& type, const std::string& name, int depth) {
    const std::string id = type + "/" + name;
    const auto [it, fresh] = decls_.try_emplace(id);
    Slot& slot = it->second;  // references into an unordered_map survive inserts
    if (!fresh) {
        if (slot.loading) problems_.push_back(id + ": inherits from itself");
        return slot.decl.get();
    }
    std::string text, error;
    if (depth > kMaxInherit) {
        problems_.push_back(id + ": inherits too deeply");
        return nullptr;
    }
    if (!reader_ || !reader_(type, name, text)) {
        problems_.push_back(id + ": not found");
        return nullptr;
    }
    Decl parsed;
    if (!parsed.parse(std::move(text), error)) {
        problems_.push_back(id + ": " + error);
        return nullptr;
    }
    auto own = std::make_unique<Field>(fieldsFrom(&parsed.body()));
    if (const std::string parent = own->text("inherit"); !parent.empty()) {
        slot.loading = true;
        if (const Field* base = load(type == "maps" ? "entitydef" : type, lowerName(parent), depth + 1)) {
            auto merged = std::make_unique<Field>(*base);
            inheritFields(*merged, *own);
            own = std::move(merged);
        }
        slot.loading = false;
    }
    slot.decl = std::move(own);
    return slot.decl.get();
}

const Field* DeclLibrary::entityDef(std::string_view name) {
    const std::string file = lowerName(name), maps = "generated/maps/", end = ".decl";
    if (file.compare(0, maps.size(), maps) != 0) return find("entitydef", file);
    const bool whole = file.size() > maps.size() + end.size() && file.compare(file.size() - end.size(), end.size(), end) == 0;
    return find("maps", file.substr(maps.size(), whole ? file.size() - maps.size() - end.size() : std::string::npos));
}

Field DeclLibrary::withInherited(std::string_view entityDef, const Field& edit) {
    const Field* def = find("entitydef", entityDef);
    const Field* base = def ? def->child("edit") : nullptr;
    if (!base) return edit;
    Field out = *base;
    inheritFields(out, edit);
    return out;
}

}  // namespace rage::game
