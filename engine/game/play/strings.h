// The game's own words, looked up by key at run time from the user's copy.
#pragma once
#include <string>
#include <string_view>
#include <unordered_map>

namespace rage::game {

class StringTable {
public:
    // Reads a strings/<language>.lang file: pairs of quoted strings between braces. Returns how many.
    size_t load(std::string_view text);
    // The text for "#str_...". Other text and unknown keys come back as they are, except that an unknown key gives
    // the fallback.
    std::string get(std::string_view key, std::string_view fallback = {}) const;
    size_t size() const { return strings_.size(); }

private:
    std::unordered_map<std::string, std::string> strings_;
};

}  // namespace rage::game
