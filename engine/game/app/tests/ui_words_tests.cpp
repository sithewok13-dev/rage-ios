// The tests that press buttons run on a Mac only, and for more than an hour. Whoever changes a word in the app finds out
// here which of them still look for the old one. It cannot see a word that is still there but no longer at that place.
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

#include "engine/game/play/tests/rig.h"

namespace {

std::string everything(const std::filesystem::path& dir) {
    std::string all;
    for (const auto& f : std::filesystem::directory_iterator(dir)) {
        const std::string e = f.path().extension().string();
        if (e != ".cpp" && e != ".h" && e != ".mm") continue;
        std::ostringstream s;
        s << std::ifstream(f.path()).rdbuf();
        all += s.str();
    }
    return all;
}

// Put together while the app runs, from a word and a name or number of the test's own.
const std::set<std::string> kMade = {"Throw Grenades", "Use Grenades", "10 / 38", "12 / 38", "0.2 mi", "40 mph", "Slot 1", "Bash TV"};
// Of the text of a report, whose own tests are in app_tests.cpp, and no words at all.
const std::set<std::string> kOther = {"App and device: Version ", "Difficulty: ", "Last time: ", "The last half minute:", "YES", "NO"};

}  // namespace

TEST(what_the_ui_tests_look_for_is_in_the_app) {
    const std::filesystem::path root = RAGE_SOURCE_DIR;
    std::string app;
    for (const char* dir : {"apple/Sources", "engine/game/app", "engine/game/play", "engine/game/town", "engine/game/race", "engine/game/cards", "engine/game/cinematic", "engine/game/opening"}) app += everything(root / dir);
    const std::string tests = everything(root / "apple/UITests");
    std::set<std::string> names;
    // What stands between the quotes from `at` on.
    const auto quoted = [&](size_t at) {
        std::string word;
        for (; at < tests.size() && tests[at] != '"'; ++at) {
            word += tests[at];
            if (tests[at] == '\\' && at + 1 < tests.size()) word += tests[++at];
        }
        return word;
    };
    for (const std::string kind : {"buttons", "staticTexts", "sliders", "otherElements", "switches", "alerts", "textFields"}) {
        const std::string before = kind + "[@\"";
        for (size_t at = 0; (at = tests.find(before, at)) != std::string::npos; at += before.size()) names.insert(quoted(at + before.size()));
    }
    // Lists that a loop goes through, without what is a path or the beginning of a line.
    for (size_t at = 0; (at = tests.find("for (NSString* ", at)) != std::string::npos; ++at) {
        const size_t list = tests.find(" in @[", at), end = tests.find(']', list);
        if (list == std::string::npos || list - at > 40 || end == std::string::npos) continue;
        for (size_t word = list; (word = tests.find("@\"", word)) < end; word += 2)
            if (const std::string w = quoted(word + 2); !w.empty() && w[0] >= 'A' && w[0] <= 'Z' && w.find_first_of(",/") == std::string::npos) names.insert(w);
    }
    CHECK(names.size() > 80);
    for (const std::string& n : names) {
        const bool there = kMade.count(n) || kOther.count(n) || app.find("\"" + n) != std::string::npos;
        if (!there) std::printf("  the UI tests look for \"%s\", which the app does not say\n", n.c_str());
        CHECK(there);
    }
}
