// A block of `key = value;` fields that owns its text, with the game's inheritance rule. Decls and map
// entities share this form. Compared with DeclNode it can be kept, merged and edited.
#pragma once
#include <string>
#include <string_view>
#include <vector>

#include "engine/core/math.h"
#include "engine/formats/decl.h"

namespace rage::game {

// Entity, decl and layer names are compared ignoring ASCII case.
bool sameName(std::string_view a, std::string_view b);
std::string lowerName(std::string_view s);
// For tables by name, whatever the case: std::unordered_set<std::string_view, NameHash, SameName>.
struct NameHash {
    size_t operator()(std::string_view s) const;
};
struct SameName {
    bool operator()(std::string_view a, std::string_view b) const { return sameName(a, b); }
};

struct Field {
    std::string key;
    std::string type;   // the quoted C++ type in front of the key, "idDeclJob*" for a pointer; often empty
    std::string value;  // without quotes; empty for a block
    bool quoted = false;    // the value was written in quotes
    bool block = false;     // has braces
    bool replaces = false;  // written `key = ! {`
    std::vector<Field> children;

    // First child with this key.
    const Field* child(std::string_view name) const;
    Field* child(std::string_view name);
    // Follows keys separated by dots, for example "aiEditable.death.trigger". Empty path: this field.
    const Field* find(std::string_view path) const;

    // The value at path, or the fallback if there is none of that type. text() is empty for NULL.
    std::string text(std::string_view path, std::string_view fallback = {}) const;
    double number(std::string_view path, double fallback = 0) const;
    bool boolean(std::string_view path, bool fallback = false) const;
    // { x = 1; z = 3; } with the missing parts taken from the fallback.
    Vec3 vector(std::string_view path, Vec3 fallback = {}) const;

    // item[0] .. item[num - 1] of the list at path; absent ones are skipped. A list without num ends
    // at its first gap.
    std::vector<const Field*> list(std::string_view path) const;
    // The same for a list of names. NULL and empty items are skipped.
    std::vector<std::string> names(std::string_view path) const;
};

// Converts the statements inside a parsed block. `node` may be null, giving an empty block.
Field fieldsFrom(const DeclNode* node);

// Lays `over` on `base`, as a child does with its parent:
//  - blocks are combined key by key, other values replaced; new keys go at the end;
//  - a list that `over` gives a num is cut to that length, so a shorter list hides the parent's items.
// `over` with `replaces` set drops the base block.
void inheritFields(Field& base, const Field& over);

}  // namespace rage::game
