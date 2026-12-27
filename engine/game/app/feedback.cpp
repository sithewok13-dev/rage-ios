#include "engine/game/app/feedback.h"

#include <algorithm>
#include <sstream>

#include "engine/game/app/app_name.h"
#include "engine/render/run_log.h"

namespace rage::app {

namespace {

// Only what is not as usual tells anything.
std::string changed(const Settings& settings) {
    std::istringstream now(settings.text()), usual(Settings().text());
    std::vector<std::string> known;
    for (std::string l; std::getline(usual, l);) known.push_back(l);
    std::string out;
    for (std::string l; std::getline(now, l);)
        if (!l.empty() && std::find(known.begin(), known.end(), l) == known.end()) out += (out.empty() ? "" : ", ") + l;
    return out.empty() ? "as usual" : out;
}

}  // namespace

std::string feedbackText(const FeedbackFacts& f) {
    constexpr size_t kNamed = 20;
    std::string out = "Feedback about the app " + std::string(kAppName) + "\n\nWhat happened:\n" + (f.words.empty() ? std::string("(nothing written)") : f.words) + "\n\n";
    if (!f.answers.empty()) out += "Compared with the original:\n" + f.answers + "\n";
    const auto say = [&](const char* what, const std::string& value) {
        if (!value.empty()) out += std::string(what) + ": " + runlog::withoutPlaces(value) + "\n";
    };
    say("App and device", f.about);
    say("How it runs", f.running);
    say("Place", f.place.empty() ? "no level" : f.place);
    say("Position", f.where);
    say("Objective", f.next);
    say("Settings", changed(f.settings));
    say("Levels on the device", std::to_string(f.levels));
    for (size_t i = 0; i < std::min(kNamed, f.missing.size()); ++i) say("Missing", f.missing[i]);
    if (f.missing.size() > kNamed) out += "and " + std::to_string(f.missing.size() - kNamed) + " more missing\n";
    say("Last time", f.lastEnd);
    out += "\n---- The log, the newest at the end\n";
    // Older parts of it may have been written before anything was left out.
    std::istringstream log(f.log);
    for (std::string l; std::getline(log, l);) out += runlog::withoutPlaces(l) + "\n";
    return out;
}

}  // namespace rage::app
