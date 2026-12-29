#include "engine/game/app/feedback.h"

#include <algorithm>
#include <cstring>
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

// All but the log.
std::string facts(const FeedbackFacts& f) {
    constexpr size_t kNamed = 20;
    std::string out;
    if (!f.answers.empty()) out += "Compared with the original:\n" + f.answers + "\n";
    const auto say = [&](const char* what, const std::string& value) {
        if (!value.empty()) out += std::string(what) + ": " + runlog::withoutPlaces(value) + "\n";
    };
    const auto list = [&](const char* what, const std::vector<std::string>& lines) {
        if (lines.empty()) return;
        out += std::string("\n") + what + ":\n";
        for (const std::string& l : lines) out += "  " + runlog::withoutPlaces(l) + "\n";
    };
    say("App and device", f.about);
    say("Heat", f.heat);
    say("How it runs", f.running);
    say("Place", f.place.empty() ? "no level" : f.place);
    say("Position", f.where);
    say("Objective", f.next);
    say("Difficulty", f.difficulty);
    say("Settings", changed(f.settings));
    say("Levels on the device", std::to_string(f.levels));
    for (size_t i = 0; i < std::min(kNamed, f.missing.size()); ++i) say("Missing", f.missing[i]);
    if (f.missing.size() > kNamed) out += "and " + std::to_string(f.missing.size() - kNamed) + " more missing\n";
    say("Last time", f.lastEnd);
    list("Speed and memory, place by place", f.speeds);
    list("The same, the time before", f.speedsBefore);
    list("The last half minute", f.doings);
    list("The last half minute before the app ended last time", f.doingsThen);
    return out;
}

// Older parts of it may have been written before anything was left out.
std::string cleaned(const std::string& log) {
    std::string out;
    std::istringstream lines(log);
    for (std::string l; std::getline(lines, l);) out += runlog::withoutPlaces(l) + "\n";
    return out;
}

constexpr const char* kLogTitle = "\n---- The log, the newest at the end\n";

}  // namespace

std::string feedbackText(const FeedbackFacts& f) {
    return runlog::readable("Feedback about the app " + std::string(kAppName) + "\n\nWhat happened:\n" + (f.words.empty() ? std::string("(nothing written)") : f.words) + "\n\n" + facts(f) + kLogTitle + cleaned(f.log));
}

const std::vector<std::string>& reportQuestions() {
    static const std::vector<std::string> kQuestions = {"Where were you?", "What happened?", "What did you expect?"};
    return kQuestions;
}

std::string reportText(const FeedbackFacts& f) {
    std::string out = "Report about the app " + std::string(kAppName) + "\n\n";
    for (size_t i = 0; i < reportQuestions().size(); ++i) out += std::to_string(i + 1) + ". " + reportQuestions()[i] + "\n\n\n";
    // Between these marks a web page leaves the lines as they are, and what is no web page shows them as nothing much.
    out += "The app wrote the rest:\n```\n" + facts(f);
    const std::string end = "```\n", cut = "(older lines are left out)\n";
    std::string log = cleaned(f.log);
    const size_t taken = out.size() + std::strlen(kLogTitle) + end.size() + cut.size();
    const size_t room = kMostReport > taken ? kMostReport - taken : 0;
    if (log.size() > room) {
        // From the beginning of a line on.
        const size_t from = log.find('\n', log.size() - room - 1);
        log = cut + (from == std::string::npos ? std::string() : log.substr(from + 1));
    }
    return runlog::readable(out + kLogTitle + log + end);
}

std::string endKey(const std::string& version, const std::string& lastEnd) {
    std::string s = version + ": ";
    for (char c : lastEnd)
        if (c < '0' || c > '9') s += c;
    return s;
}

std::string endedText() { return "Sorry, the app stopped by itself last time. A report helps us find out why: copy it, then paste it " + std::string(kWhereToWrite) + "."; }

std::string copiedText() { return "Now paste it " + std::string(kWhereToWrite) + ", and answer the three questions at the top."; }

}  // namespace rage::app
