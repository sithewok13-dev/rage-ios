// The game's own words, looked up by key at run time from the user's copy.
#pragma once
#include <string>
#include <string_view>
#include <unordered_map>

namespace rage::game {

class StringTable {
public:
    // Reads a strings/<language>.lang file: pairs of quoted strings between braces. Translations have quotation marks in the
    // text that are not marked as such, so a text ends only where its line does, or another key or a brace follows. Those that
    // are known already are replaced. Returns how many there are.
    size_t load(std::string_view text);
    // The text for "#str_...". Other text and unknown keys come back as they are, except that an unknown key gives
    // the fallback.
    std::string get(std::string_view key, std::string_view fallback = {}) const;
    size_t size() const { return strings_.size(); }

private:
    std::unordered_map<std::string, std::string> strings_;
};

}  // namespace rage::game
