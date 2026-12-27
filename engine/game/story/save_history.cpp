#include "engine/game/story/save_history.h"

#include <filesystem>
#include <system_error>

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
}  // namespace

std::string earlierSave(const std::string& file, int n) { return beside(file, "earlier " + std::to_string(n)); }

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

}  // namespace rage::game
