#include "engine/formats/game_files.h"

#include <sys/stat.h>

#include <algorithm>
#include <filesystem>
#include <functional>
#include <system_error>

namespace rage {
namespace {

namespace fs = std::filesystem;

constexpr size_t kMostEntries = 5000;  // somebody may have chosen all of a drive

std::string lowered(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return s;
}

bool endsWith(const std::string& s, const std::string& end) { return s.size() > end.size() && s.compare(s.size() - end.size(), end.size(), end) == 0; }

std::vector<std::string> parts(const std::string& path) {
    std::vector<std::string> out(1);
    for (const char c : path) {
        if (c != '/' && c != '\\') out.back() += c;
        else if (!out.back().empty()) out.emplace_back();
    }
    if (out.back().empty()) out.pop_back();
    return out;
}

// Every file down to the fourth folder, without the half of the game for several players.
void eachFile(const std::string& folder, const std::function<void(const fs::directory_entry&)>& tell) {
    std::vector<fs::path> here{folder};
    size_t looked = 0;
    for (int depth = 0; depth < 5 && !here.empty(); ++depth) {
        std::vector<fs::path> next;
        for (const fs::path& p : here) {
            std::error_code ec;
            for (fs::directory_iterator it(p, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end && looked < kMostEntries; it.increment(ec), ++looked) {
                std::error_code none;
                if (!it->is_directory(none)) tell(*it);
                else if (lowered(it->path().filename().string()) != "mp") next.push_back(it->path());
            }
        }
        here = std::move(next);
    }
}

// From iOS 17 on, one that is only in iCloud looks as if it were there, with its full size.
bool isAway(const fs::directory_entry& e) { return isPromise(e.path().string()); }

}  // namespace

bool isPromise(const std::string& path) {
    const std::string name = path.substr(path.rfind('/') + 1);
    if (name[0] == '.' && endsWith(name, ".icloud")) return true;
#ifdef SF_DATALESS
    struct stat s;
    return lstat(path.c_str(), &s) == 0 && (s.st_flags & SF_DATALESS);
#else
    return false;
#endif
}

std::string realPath(const std::string& folder, const std::string& path) {
    std::error_code ec;
    const fs::path asked = fs::path(folder) / path;
    if (fs::exists(asked, ec)) return asked.string();
    fs::path at = folder;
    for (const std::string& part : parts(path)) {
        fs::path next = at / part;
        if (!fs::exists(next, ec)) {
            std::vector<fs::path> like;
            ec.clear();
            for (fs::directory_iterator it(at, ec), end; !ec && it != end; it.increment(ec))
                if (lowered(it->path().filename().string()) == lowered(part)) like.push_back(it->path());
            if (like.empty()) return asked.string();
            next = *std::min_element(like.begin(), like.end());
        }
        at = std::move(next);
    }
    return at.string();
}

const std::vector<std::string>& voiceLanguages() {
    static const std::vector<std::string> all{"english", "french", "german", "italian", "japanese", "polish", "russian", "spanish"};
    return all;
}

std::string voicesIn(const std::string& path) {
    const std::string name = lowered(path.substr(path.find_last_of("/\\") + 1)), end = ".streamed";
    if (!endsWith(name, end)) return {};
    const std::string language = name.substr(0, name.size() - end.size());
    return std::count(voiceLanguages().begin(), voiceLanguages().end(), language) ? language : std::string();
}

std::string placeInGame(const std::string& path) {
    const std::vector<std::string> p = parts(lowered(path));
    if (p.empty() || std::any_of(p.begin(), p.end(), [](const std::string& s) { return s == "mp" || s == "__macosx" || s == ".." || s == "."; })) return {};
    const std::string& name = p.back();
    if (name[0] == '.') return {};  // a Mac's notes about a file have its name, with "._" in front
    if (name == "streamed.resources" || !voicesIn(name).empty() || name == "gameresources.resources" || (name.compare(0, 14, "gameresources_") == 0 && endsWith(name, ".patch"))) return "base/" + name;
    if (name == "rage_intro.mp4" || name == "rage_outro.mp4") return "base/video/" + name;
    if (!endsWith(name, ".pages")) return {};
    if (p.size() >= 4 && p[p.size() - 4] == "dlc" && p[p.size() - 2] == "virtualtextures") return "dlc/" + p[p.size() - 3] + "/virtualtextures/" + name;
    return "virtualtextures/" + name;
}

NotLoaded notLoaded(const std::string& folder) {
    NotLoaded out;
    eachFile(folder, [&](const fs::directory_entry& e) {
        const std::string name = e.path().filename().string();
        // Up to iOS 16 there is a small file in its place: ".well.pages.icloud".
        if (name[0] == '.' && endsWith(name, ".icloud")) {
            const std::string real = name.substr(1, name.size() - 8);
            if (const bool zip = endsWith(lowered(real), ".zip"); zip || !placeInGame(real).empty()) ++out.files, out.zips += zip;
            return;
        }
        std::error_code ec;
        if (const bool zip = endsWith(lowered(name), ".zip"); (zip || !placeInGame(name).empty()) && isAway(e)) ++out.files, out.zips += zip, out.bytes += e.file_size(ec);
    });
    return out;
}

std::string strayPictures(const std::string& root) {
    std::string stray;
    bool right = false;
    const fs::path top = (fs::path(root) / "x").parent_path();
    eachFile(root, [&](const fs::directory_entry& e) {
        if (!endsWith(lowered(e.path().filename().string()), ".pages")) return;
        const std::string in = e.path().parent_path().filename().string();
        // Additions have such a folder too, further in.
        if (lowered(in) == "virtualtextures") right |= e.path().parent_path().parent_path() == top;
        else if (stray.empty() || in < stray) stray = in;
    });
    return right ? std::string() : stray;
}

uint64_t folderState(const std::string& folder, uint64_t* bytes) {
    uint64_t state = 0, sum = 0;
    eachFile(folder, [&](const fs::directory_entry& e) {
        std::error_code ec;
        const std::string name = e.path().filename().string();
        // Others may change all the time: the app has its log in there.
        if (placeInGame(name).empty() && !endsWith(lowered(name), ".zip") && !endsWith(name, ".icloud")) return;
        const uint64_t size = e.file_size(ec);
        // In whatever order they come.
        state += std::hash<std::string>()(e.path().string() + " " + std::to_string(ec ? 0 : size) + (isAway(e) ? " away" : ""));
        if (!ec) sum += size;
    });
    if (bytes) *bytes = sum;
    return state;
}

}  // namespace rage
