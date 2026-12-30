#include "engine/game/app/sentences.h"

#include <algorithm>
#include <cctype>

namespace rage::app {
namespace {

// Whether the word before the full stop at `i` is a title and not the end.
bool shortened(const std::string& s, size_t i) {
    size_t from = i;
    while (from > 0 && std::isalpha(static_cast<unsigned char>(s[from - 1]))) --from;
    const std::string word = s.substr(from, i - from);
    return word.size() == 1 ? word != "I" && word != "a" : word == "Mr" || word == "Mrs" || word == "Ms" || word == "Dr" || word == "St" || word == "vs";
}

}  // namespace

std::string wholeSentences(const std::string& text, const std::string& more, const std::function<bool(const std::string&)>& fits) {
    if (fits(text)) return text;
    // Paragraphs would only take room.
    std::string s;
    for (const char c : text) {
        const bool space = std::isspace(static_cast<unsigned char>(c)) != 0;
        if (!space) s += c;
        else if (!s.empty() && s.back() != ' ') s += ' ';
    }
    std::string best;
    for (size_t i = 0; i < s.size(); ++i) {
        if ((s[i] != '.' && s[i] != '!' && s[i] != '?') || (s[i] == '.' && shortened(s, i))) continue;
        size_t end = i + 1;
        while (end < s.size() && (s[end] == '"' || s[end] == '\'' || s[end] == ')')) ++end;
        if (end < s.size() && s[end] != ' ') continue;
        const std::string now = s.substr(0, end);
        if (!fits(now)) break;
        best = now;
    }
    if (best.empty()) return text;
    return !more.empty() && best.size() < s.size() && fits(best + " " + more) ? best + " " + more : best;
}

}  // namespace rage::app
