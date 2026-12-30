#include "engine/game/story/save_history.h"

#include <filesystem>
#include <optional>
#include <system_error>

#include "engine/game/story/save_file.h"

namespace rage::game {
namespace {
namespace fs = std::filesystem;

std::string beside(const std::string& file, const std::string& what) {
    const fs::path p(file);
    return (p.parent_path() / (p.stem().string() + " (" + what + ")" + p.extension().string())).string();
}
std::string aside(const std::string& file, int n) { return beside(file, n == 1 ? "old" : "old " + std::to_string(n)); }
bool there(const std::string& file) {
    std::error_code ec;
    return fs::is_regular_file(file, ec);
}
// "entrance new" is on its way to being the first. Should the app end there, it is found by what is in it.
std::string entrance(const std::string& file, int n) { return beside(file, n == 0 ? "entrance new" : "entrance " + std::to_string(n)); }
std::optional<Entrance> whichEntrance(const std::string& file) {
    std::vector<uint8_t> bytes;
    SaveInfo info;
    std::string why;
    if (!there(file) || !readSaveFile(file, bytes, why) || !Story::readInfo(bytes, info, why)) return std::nullopt;
    return Entrance{info.map, info.playSeconds, info.savedAt};
}
// A second name for a file, or where that cannot be, a copy.
bool alsoAs(const std::string& file, const std::string& name) {
    std::error_code ec;
    fs::remove(name, ec);
    fs::create_hard_link(file, name, ec);
    if (!ec) return true;
    fs::copy_file(file, name, fs::copy_options::overwrite_existing, ec);
    if (ec) fs::remove(name, ec);
    return there(name);
}
}  // namespace

std::string earlierSave(const std::string& file, int n) { return beside(file, "earlier " + std::to_string(n)); }

std::string suddenSave(const std::string& file) { return beside(file, "sudden end"); }
void deleteSudden(const std::string& file) {
    std::error_code ec;
    fs::remove(suddenSave(file), ec);
}

std::vector<std::string> earlierSaves(const std::string& file) {
    std::vector<std::string> all;
    for (int n = 1; n <= kEarlierSaves; ++n)
        if (std::string f = earlierSave(file, n); there(f)) all.push_back(std::move(f));
    for (int n = 1; n < 100 && there(aside(file, n)); ++n) all.push_back(aside(file, n));
    return all;
}

bool worthKeeping(const SaveInfo& was, const SaveInfo& is, const SaveInfo* kept) {
    // It is there already: the save after it could not be written, and this is the next try.
    if (kept && kept->map == was.map && kept->playSeconds == was.playSeconds && kept->savedAt == was.savedAt) return false;
    if (was.map != is.map || is.playSeconds < was.playSeconds) return true;
    const double before = kept ? kept->playSeconds : 0;
    // Before the one that was kept: another game was begun or gone back to since.
    return was.playSeconds < before || was.playSeconds - before >= kEarlierEvery;
}

void keepEarlier(const std::string& file) {
    std::error_code ec;
    int free = 1;
    while (free < kEarlierSaves && there(earlierSave(file, free))) ++free;
    for (int n = free; n > 1; --n) fs::rename(earlierSave(file, n - 1), earlierSave(file, n), ec);
    const std::string first = earlierSave(file, 1);
    // The same file under a second name: the next save replaces only the first name. Not every file system can do that.
    fs::create_hard_link(file, first, ec);
    if (!ec) return;
    fs::copy_file(file, first, fs::copy_options::overwrite_existing, ec);
    if (ec) fs::remove(first, ec);
}

std::vector<std::string> entranceSaves(const std::string& file, const std::vector<Entrance>& of) {
    std::vector<std::string> all(of.size());
    if (of.empty()) return all;
    for (int n = int(kEntrances); n >= 0; --n) {
        const std::string name = entrance(file, n);
        const std::optional<Entrance> is = whichEntrance(name);
        for (size_t i = 0; is && i < of.size(); ++i)
            if (all[i].empty() && of[i] == *is) all[i] = name;
    }
    return all;
}

bool keepEntrance(const std::string& file, const std::vector<uint8_t>& packed, const std::vector<Entrance>& all, bool inFile) {
    if (all.empty()) return true;
    const std::string first = entrance(file, 1), fresh = entrance(file, 0);
    const std::vector<std::string> have = entranceSaves(file, all);
    if (have[0] == first) return true;
    std::error_code ec;
    // Out of the way of the new one, and before anything else is touched.
    if (have.size() > 1 && have[1] == fresh) fs::rename(fresh, entrance(file, 2), ec);
    std::string why;
    if (inFile ? !alsoAs(file, fresh) : !writeSaveFile(fresh, packed, why)) return false;
    if (have.size() > 1 && have[1] == first) fs::rename(first, entrance(file, 2), ec);
    fs::rename(fresh, first, ec);
    return !ec;
}

void copyEntrances(const std::string& from, const std::string& to, const std::vector<Entrance>& all) {
    if (from == to) return;
    const std::vector<std::string> files = entranceSaves(from, all), have = entranceSaves(to, all);
    for (size_t i = files.size(); i-- > 0;)
        if (!files[i].empty() && have[i].empty()) alsoAs(files[i], entrance(to, int(i) + 1));
}

void deleteEntrances(const std::string& file) {
    std::error_code ec;
    for (int n = 0; n <= int(kEntrances); ++n) fs::remove(entrance(file, n), ec);
}

}  // namespace rage::game
