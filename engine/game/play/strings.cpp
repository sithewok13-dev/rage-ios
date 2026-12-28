#include "engine/game/play/strings.h"

#include "engine/game/world/fields.h"

namespace rage::game {

namespace {
// Whether a quotation mark is the last one of a text: `s` is what comes after it.
bool ends(std::string_view s) {
    const size_t i = s.find_first_not_of(" \t");
    if (i == s.npos) return true;
    s.remove_prefix(i);
    return s[0] == '\n' || s[0] == '\r' || s[0] == '}' || s.substr(0, 2) == "//" || s.substr(0, 2) == "\"#";
}
}  // namespace

size_t StringTable::load(std::string_view s) {
    size_t i = 0;
    std::string key;
    bool haveKey = false;
    while (i < s.size()) {
        if (s[i] == '/' && i + 1 < s.size() && s[i + 1] == '/') {
            while (i < s.size() && s[i] != '\n') ++i;
            continue;
        }
        if (s[i++] != '"') continue;
        std::string word;
        bool closed = false;
        while (i < s.size()) {
            const char c = s[i++];
            if (c == '"' && (!haveKey || ends(s.substr(i)))) {
                closed = true;
                break;
            }
            if (c == '\\' && i < s.size()) {
                const char e = s[i++];
                word += e == 'n' ? '\n' : e == 't' ? '\t' : e;
                continue;
            }
            word += c;
        }
        if (!closed) break;
        if (haveKey) strings_[lowerName(key)] = std::move(word);
        else key = std::move(word);
        haveKey = !haveKey;
    }
    return strings_.size();
}

std::string StringTable::get(std::string_view key, std::string_view fallback) const {
    if (key.empty() || key[0] != '#') return std::string(key.empty() ? fallback : key);
    const auto it = strings_.find(lowerName(key));
    return it == strings_.end() ? std::string(fallback) : it->second;
}

}  // namespace rage::game
