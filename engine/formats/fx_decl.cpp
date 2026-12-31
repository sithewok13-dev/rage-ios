#include "engine/formats/fx_decl.h"

#include <algorithm>
#include <cctype>

#include "engine/formats/decl_lines.h"

namespace rage {
namespace {

using decl_lines::Words;
using decl_lines::number;

std::vector<std::string> conditions(const Words& w) {
    std::vector<std::string> all;
    for (size_t i = 1; i < w.size() && i < 17; ++i) {
        std::string c = w[i];
        for (char& ch : c) ch = char(std::toupper(static_cast<unsigned char>(ch)));
        if (c != "FX_NONE") all.push_back(std::move(c));
    }
    return all;
}
std::string named(const Words& w) { return w.size() > 1 ? decl_lines::lower(w[1]) : ""; }
Vec3 three(const Words& w, size_t i) { return {number(w, i), number(w, i + 1), number(w, i + 2)}; }

void readPart(const Words& w, FxPart& p) {
    const std::string key = decl_lines::lower(w[0]);
    if (key == "name") p.name = named(w);
    else if (key == "startcondition") p.start = conditions(w);
    else if (key == "stopcondition") p.stop = conditions(w);
    else if (key == "extracondition") {
        p.extra = w.size() > 1;
        constexpr std::string_view kAmmo = "fx_extra_cond_weap_ammotype_";
        for (size_t i = 1; i < w.size(); ++i)
            if (const std::string c = decl_lines::lower(w[i]); c.size() == kAmmo.size() + 1 && c.compare(0, kAmmo.size(), kAmmo) == 0 && c.back() >= '0' && c.back() <= '9') p.ammo = c.back() - '0';
    }
    else if (key == "delay") p.delay[0] = clampf(number(w, 1), 0, 600), p.delay[1] = clampf(number(w, 2, p.delay[0]), p.delay[0], 600);
    else if (key == "duration") p.duration = clampf(number(w, 1), 0, 3600);
    else if (key == "fadein") p.fadeIn = clampf(number(w, 1), 0, 600);
    else if (key == "fadeout") p.fadeOut = clampf(number(w, 1), 0, 600);
    else if (key == "looping" || key == "restart") p.looping = p.looping || number(w, 1) != 0;
    else if (key == "multitagusetype") p.allTags = w.size() > 1 && w[1] == "FX_MULTI_TAG_USE_ALL";
    else if (key == "origintype") p.follows = w.size() > 1 && w[1].find("TRACK") != std::string::npos;
    else if (key == "tagname") p.tags.assign(w.begin() + 1, w.begin() + std::ptrdiff_t(std::min<size_t>(w.size(), 33)));
    else if (key == "offset") p.offset = three(w, 1);
    else if (key == "rotoffset") p.turn = three(w, 1);
    else if (key == "size") p.size = clampf(number(w, 1), 0, 10000);
    else if (key == "color") p.color = {number(w, 1, 1), number(w, 2, 1), number(w, 3, 1), number(w, 4, 1)};
    else if (key == "particle") p.particle = named(w);
    else if (key == "isscreenprt") p.onScreen = number(w, 1) != 0;
    else if (key == "distance") p.distance = number(w, 1);
    else if (key == "sound") p.sound = named(w);
    else if (key == "model") p.model = named(w);
    else if (key == "flare") p.flare = named(w), p.flareFrom = number(w, 6), p.flareTo = number(w, 7);
    else if (key == "trailspacing") p.spacing = number(w, 1) > 0 ? clampf(number(w, 1), 4, 10000) : 0;
    else if (key == "decal") p.mark = named(w), p.markSize = clampf(number(w, 3), 0, 10000);
    else if (key == "environment") p.environment = named(w), p.reach = number(w, 2);
    else if (key == "radialblur") p.reach = number(w, 1), p.radialBlur = clampf(number(w, 2), 0, 2);
    else if (key == "light") p.light = {{clampf(number(w, 2), 0, 10), clampf(number(w, 3), 0, 10), clampf(number(w, 4), 0, 10)}, clampf(std::max({number(w, 5), number(w, 6), number(w, 7)}), 0, 4000)};
    else if (key == "shake") p.shakes = true, p.shakePeriod = clampf(number(w, 1), 0.03f, 1), p.reach = number(w, 2), p.shakeMove = three(w, 3), p.shakeTurn = three(w, 6);
}

}  // namespace

bool FxPart::startsWith(std::string_view condition) const {
    return condition.empty() ? start.empty() : std::find(start.begin(), start.end(), condition) != start.end();
}
bool FxPart::stopsWith(std::string_view condition) const { return !condition.empty() && std::find(stop.begin(), stop.end(), condition) != stop.end(); }

bool parseFx(std::string_view text, FxDef& out, std::string& error) {
    out.parts.clear();
    int depth = 0;
    for (Words& w : decl_lines::readLines(text)) {
        if (w.empty()) continue;
        // Numbers are written with commas after them.
        for (std::string& s : w)
            if (s.size() > 1 && s.back() == ',') s.pop_back();
        w.erase(std::remove(w.begin(), w.end(), ","), w.end());
        if (w.empty()) continue;
        const int opened = int(std::count(w.begin(), w.end(), "{")), closed = int(std::count(w.begin(), w.end(), "}"));
        if (depth == 1 && opened == 1 && !closed) {
            if (out.parts.size() >= 128) break;
            out.parts.emplace_back();
        } else if (depth == 2 && !opened && !closed && !out.parts.empty()) {
            readPart(w, out.parts.back());
        }
        if ((depth += opened - closed) < 0) break;
    }
    if (depth != 0) return error = "brackets do not match", false;
    if (out.parts.empty()) error = "nothing in it";
    return !out.parts.empty();
}

}  // namespace rage
