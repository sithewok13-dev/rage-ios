#include "engine/game/app/notices.h"

namespace rage::app {

std::vector<GuidePart> notices() {
    std::vector<GuidePart> parts;
    std::string paragraph;
    const auto end = [&] {
        if (!paragraph.empty() && !parts.empty()) parts.push_back({"", paragraph});
        paragraph.clear();
    };
    std::string_view rest = noticesFile();
    while (!rest.empty()) {
        const size_t n = rest.find('\n');
        std::string_view line = rest.substr(0, n);
        rest.remove_prefix(n == rest.npos ? rest.size() : n + 1);
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.remove_suffix(1);
        while (!line.empty() && line.front() == ' ') line.remove_prefix(1);
        if (line.empty()) end();
        else if (line.substr(0, 3) == "## ") end(), parts.push_back({std::string(line.substr(3)), ""});
        else if (line.substr(0, 2) != "# ") paragraph += (paragraph.empty() ? "" : " ") + std::string(line);
    }
    end();
    return parts;
}

}  // namespace rage::app
