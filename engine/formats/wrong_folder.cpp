#include "engine/formats/wrong_folder.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <system_error>

namespace rage {
namespace {

namespace fs = std::filesystem;
using Kind = WrongFolder::Kind;

std::string lowered(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return s;
}
bool endsWith(const std::string& s, const char* end) {
    const std::string e = end;
    return s.size() > e.size() && s.compare(s.size() - e.size(), e.size(), e) == 0;
}
bool endsWithAny(const std::string& s, std::initializer_list<const char*> ends) {
    return std::any_of(ends.begin(), ends.end(), [&](const char* e) { return endsWith(s, e); });
}

// "RAGE.zip" and "my rage", not "storage".
bool namesTheGame(const std::string& name) {
    for (size_t at = name.find("rage"); at != name.npos; at = name.find("rage", at + 1))
        if (at == 0 || name[at - 1] < 'a' || name[at - 1] > 'z') return true;
    return false;
}

// A zip has its list of files at the end, so one that is cut off has none.
bool zipWhole(const fs::path& path) {
    const std::unique_ptr<std::FILE, int (*)(std::FILE*)> f(std::fopen(path.string().c_str(), "rb"), std::fclose);
    std::error_code ec;
    const uint64_t size = fs::file_size(path, ec);
    if (!f || ec) return true;  // it cannot be told
    constexpr uint64_t kEnd = 22 + 65535;
    std::vector<uint8_t> tail(size_t(std::min(size, kEnd)));
    if (fseeko(f.get(), off_t(size - tail.size()), SEEK_SET) != 0 || std::fread(tail.data(), 1, tail.size(), f.get()) != tail.size()) return true;
    static constexpr uint8_t kMark[4] = {'P', 'K', 5, 6};
    return std::search(tail.begin(), tail.end(), std::begin(kMark), std::end(kMark)) != tail.end();
}

Kind kindOf(const std::string& name, bool folder) {
    const bool rage = namesTheGame(name);
    if (name == "ps3_game" || name == "ps3_disc.sfb" || name == "eboot.bin" || name == "$systemupdate" || endsWithAny(name, {".xex", ".xbe"})) return Kind::Console;
    if (name == "rage2.exe" || name == "archives_win64") return Kind::Rage2;
    // Safari's is a folder.
    if (endsWithAny(name, {".download", ".crdownload", ".opdownload", ".partial"}) || (folder && name == "downloading")) return Kind::Loading;
    if (folder) return name == "base" ? Kind::BaseName : endsWith(name, ".app") && rage ? Kind::MacApp : Kind::Nothing;
    if (name == "gameresources.resources") return Kind::BaseFiles;
    if (name == "rage.exe" || name == "rage64.exe") return Kind::NoBase;
    if (endsWith(name, ".zip")) return Kind::Zip;
    if (endsWithAny(name, {".rar", ".7z", ".tar", ".gz", ".001"})) return Kind::Packed;
    if (endsWithAny(name, {".iso", ".mdf", ".nrg", ".cue"})) return Kind::Disc;
    if (endsWithAny(name, {".lnk", ".url", ".webloc"})) return rage ? Kind::Shortcut : Kind::Nothing;
    if (name == "autorun.inf" || endsWith(name, ".msi")) return Kind::Installer;
    if (!endsWith(name, ".exe")) return endsWith(name, ".dmg") && rage ? Kind::MacApp : Kind::Nothing;
    for (const char* word : {"setup", "install", "steam"})
        if (name.find(word) != std::string::npos) return Kind::Installer;
    return Kind::OtherGame;
}

}  // namespace

WrongFolder whatIsInstead(const std::string& folder, const std::vector<std::string>& besides) {
    WrongFolder best;
    int least = 0;
    std::vector<fs::path> here{folder};
    size_t looked = 0;
    for (int depth = 0; depth < 2; ++depth) {
        std::vector<fs::path> next;
        for (const fs::path& p : here) {
            std::error_code ec;
            for (fs::directory_iterator it(p, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end && ++looked < 5000; it.increment(ec)) {
                std::error_code none;
                const std::string file = it->path().filename().string(), name = lowered(file);
                if (std::find(besides.begin(), besides.end(), name) != besides.end()) continue;
                const bool is = it->is_directory(none);
                Kind kind = kindOf(name, is);
                if (kind == Kind::BaseName && file == "base") kind = Kind::Nothing;  // it is empty, or the game would be there
                if (kind == Kind::Loading && name == "downloading" && fs::is_empty(it->path(), none)) kind = Kind::Nothing;  // Steam leaves it there
                if (kind == Kind::Zip && !zipWhole(it->path())) kind = Kind::HalfZip;
                if (is && kind == Kind::Nothing) next.push_back(it->path());
                if (kind == Kind::Nothing) continue;
                // What says the most. Among downloads and programs, which may have nothing to do with it, that is one with the
                // game's name; of two alike the first by name.
                const int rank = int(kind) + (kind >= Kind::Loading && kind != Kind::NoBase && !namesTheGame(name) ? 100 : 0);
                if (best.kind == Kind::Nothing || rank < least || (rank == least && file < best.name)) best = {kind, file}, least = rank;
            }
        }
        // Further in only where nothing is said here.
        if (best.kind != Kind::Nothing) break;
        here = std::move(next);
    }
    return best;
}

const char* nameOf(Kind kind) {
    switch (kind) {
    case Kind::Nothing: return "nothing known";
    case Kind::Console: return "console version";
    case Kind::Rage2: return "RAGE 2";
    case Kind::BaseFiles: return "files of base without the folder";
    case Kind::BaseName: return "base in large letters";
    case Kind::Loading: return "a download that is not done";
    case Kind::Zip: return "zip";
    case Kind::HalfZip: return "zip that is not complete";
    case Kind::Packed: return "packed";
    case Kind::Disc: return "image of a disc";
    case Kind::Installer: return "installer";
    case Kind::Shortcut: return "shortcut";
    case Kind::MacApp: return "Mac version";
    case Kind::NoBase: return "programs without base";
    case Kind::OtherGame: return "another program";
    }
    return "";
}

bool isMultiplayerHalf(const std::string& folder) {
    fs::path p(folder);
    if (p.filename().empty()) p = p.parent_path();
    return lowered(p.filename().string()) == "mp";
}

}  // namespace rage
