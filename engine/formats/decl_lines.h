// Declarations that are written line by line, such as those of particles and effects.
#pragma once
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

#include "engine/core/math.h"

namespace rage::decl_lines {

using Words = std::vector<std::string>;

// The words of each line, without quotes; brackets are words. The declarations are written line by line.
inline std::vector<Words> readLines(std::string_view text) {
    std::vector<Words> lines(1);
    for (size_t i = 0; i < text.size();) {
        const char c = text[i];
        if (c == '\n') {
            if (!lines.back().empty()) lines.emplace_back();
            ++i;
        } else if (std::isspace(static_cast<unsigned char>(c)) || c == '\0') {
            ++i;
        } else if (c == '/' && i + 1 < text.size() && text[i + 1] == '/') {
            while (i < text.size() && text[i] != '\n') ++i;
        } else if (c == '"') {
            const size_t end = text.find_first_of("\"\n", i + 1);
            const size_t to = end == std::string_view::npos ? text.size() : end;
            lines.back().emplace_back(text.substr(i + 1, to - i - 1));
            i = to < text.size() && text[to] == '"' ? to + 1 : to;
        } else if (c == '{' || c == '}') {
            lines.back().emplace_back(1, c), ++i;
        } else {
            size_t to = i;
            while (to < text.size() && !std::isspace(static_cast<unsigned char>(text[to])) && text[to] != '{' && text[to] != '}' && text[to] != '"') ++to;
            lines.back().emplace_back(text.substr(i, to - i));
            i = to;
        }
    }
    return lines;
}

inline float number(const Words& w, size_t i, float otherwise = 0) {
    if (i >= w.size()) return otherwise;
    char* end = nullptr;
    const float v = std::strtof(w[i].c_str(), &end);
    return end != w[i].c_str() && std::isfinite(v) ? clampf(v, -1e6f, 1e6f) : otherwise;
}

inline std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

}  // namespace rage::decl_lines
