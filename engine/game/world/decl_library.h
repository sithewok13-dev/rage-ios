// Named decls (jobs, notes, entityDefs, damage...) read on demand, with `inherit` chains resolved.
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>

#include "engine/game/world/fields.h"

namespace rage {
class GameData;
}

namespace rage::game {

class DeclLibrary {
public:
    // Gets the text of generated/decls/<type>/<name>.decl, or of generated/maps/<name>.decl for the type "maps". Both
    // are lower case. False if there is none.
    using Reader = std::function<bool(const std::string& type, const std::string& name, std::string& text)>;

    DeclLibrary() = default;
    explicit DeclLibrary(Reader reader) : reader_(std::move(reader)) {}
    // Reads from the game's archives, which must outlive the library.
    static DeclLibrary fromGame(const GameData& game);

    // The whole decl including what it inherits: entityDefs have class and edit, most others just edit.
    // Null if it is missing or damaged. A parent that is missing or closes a loop is ignored. The pointer
    // stays valid as long as the library. Not thread-safe.
    const Field* find(std::string_view type, std::string_view name);

    // An entityDef by its name, or by the file of one that belongs to a map, "generated/maps/<map>/<name>.decl".
    const Field* entityDef(std::string_view name);

    // Lays a map entity's fields on top of its entityDef. Shipped maps already repeat everything they
    // inherit, so this only matters for edited or generated entities.
    Field withInherited(std::string_view entityDef, const Field& edit);

    // Problems met so far, one line each.
    const std::vector<std::string>& problems() const { return problems_; }

private:
    const Field* load(const std::string& type, const std::string& name, int depth);

    struct Slot {
        bool loading = false;
        std::unique_ptr<Field> decl;  // null: known to be unusable
    };
    Reader reader_;
    std::unordered_map<std::string, Slot> decls_;  // "type/name"
    std::vector<std::string> problems_;
};

}  // namespace rage::game
