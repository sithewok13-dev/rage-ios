#include "engine/formats/installation.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <map>
#include <memory>
#include <system_error>

#ifdef __APPLE__
#include <fcntl.h>
#endif

#include "engine/formats/resources.h"

namespace rage {
namespace {

namespace fs = std::filesystem;

struct Close {
    void operator()(std::FILE* f) const { std::fclose(f); }
};
using File = std::unique_ptr<std::FILE, Close>;

bool endsWith(std::string_view s, std::string_view end) { return s.size() > end.size() && s.substr(s.size() - end.size()) == end; }

std::string lowered(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return s;
}

InstallationFile fileAt(const fs::path& root, const std::string& path) {
    InstallationFile f;
    f.path = path;
    std::error_code ec;
    f.there = fs::is_regular_file(root / path, ec) && !ec;
    if (f.there) f.size = fs::file_size(root / path, ec);
    if (ec) f.there = false, f.size = 0;
    return f;
}

bool hasGame(const fs::path& folder) {
    std::error_code ec;
    return fs::is_regular_file(folder / "base" / "gameresources.resources", ec) && !ec;
}

// "well" or "wasteland1/", for "game/wasteland1/well".
bool isOf(const std::string& level, const std::string& only) {
    const size_t slash = level.rfind('/');
    if (only.empty() || only.back() != '/') return level.substr(slash + 1) == only;
    if (slash == level.npos) return false;
    const std::string folder = level.substr(0, slash + 1);
    return folder == only || endsWith(folder, "/" + only);
}

bool complete(const std::string& outDir, const InstallationFile& f) {
    std::error_code ec;
    const uint64_t size = fs::file_size(fs::path(outDir) / f.path, ec);
    return !ec && size == f.size;
}

}  // namespace

std::string findInstallation(const std::string& folder) {
    std::vector<fs::path> here{folder};
    for (int depth = 0; depth < 3; ++depth) {
        std::vector<fs::path> next;
        for (const fs::path& p : here) {
            if (hasGame(p)) return p.string();
            std::error_code ec;
            for (fs::directory_iterator it(p, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end && next.size() < 1000; it.increment(ec)) {
                std::error_code none;
                // Not in the other half of the game, which has a base of its own.
                if (it->is_directory(none) && lowered(it->path().filename().string()) != "mp") next.push_back(it->path());
            }
        }
        std::sort(next.begin(), next.end());
        here = std::move(next);
    }
    return {};
}

uint64_t Installation::bytesLeft(const std::string& outDir) const {
    uint64_t sum = 0;
    for (const InstallationFile& f : files)
        if (f.there && !complete(outDir, f)) sum += f.size;
    return sum;
}

uint64_t Installation::bytes() const {
    uint64_t sum = 0;
    for (const InstallationFile& f : files) sum += f.size;
    return sum;
}

std::vector<std::string> Installation::missing() const {
    std::vector<std::string> out;
    for (const InstallationFile& f : files)
        if (!f.there) out.push_back(f.path);
    return out;
}

bool readInstallation(const std::string& root, const InstallationChoice& choice, Installation& out, std::string& error) {
    out = Installation();
    GameData game;
    if (!game.open(root, GameData::Mode::SinglePlayer, error)) return false;

    const std::string language = lowered(choice.language);
    std::vector<std::string> base{"base/gameresources.resources", "base/streamed.resources", "base/" + language + ".streamed"};
    std::error_code ec;
    for (fs::directory_iterator it(fs::path(root) / "base", ec), end; !ec && it != end; it.increment(ec)) {
        const std::string name = it->path().filename().string(), lower = lowered(name);
        if (lower.rfind("gameresources_", 0) == 0 && endsWith(lower, ".patch")) base.push_back("base/" + name);
        if (endsWith(lower, ".streamed")) out.languages.push_back(lower.substr(0, lower.size() - 9));
    }
    std::sort(base.begin() + 1, base.end());
    std::sort(out.languages.begin(), out.languages.end());
    for (const std::string& path : base) out.files.push_back(fileAt(root, path));
    // The pictures of people, things and menus. An extract has another name.
    const auto page = [&](const std::string& name) {
        const std::string found = game.virtualTexturePath(name, ".pages");
        return found.size() > root.size() + 1 ? found.substr(root.size() + 1) : "virtualtextures/" + name + ".pages";
    };
    out.files.push_back(fileAt(root, page("_vmtr")));

    std::map<std::string, std::vector<std::string>> pages;
    const std::string folder = "generated/buildgame/", ending = ".mapresources";
    for (const ResourceEntry& e : game.archives()[0]->entries()) {
        if (e.file.size() <= folder.size() + ending.size() || e.file.substr(0, folder.size()) != folder || !endsWith(e.file, ending)) continue;
        const std::string level(e.file.substr(folder.size(), e.file.size() - folder.size() - ending.size()));
        if (!choice.only.empty() && std::none_of(choice.only.begin(), choice.only.end(), [&](const std::string& o) { return isOf(level, o); })) continue;
        std::vector<uint8_t> bytes;
        MapResources list;
        if (!game.archives()[0]->read(e, bytes, error) || !list.parse(bytes.data(), bytes.size(), error)) return false;
        if (level.find('/') != std::string::npos) out.levels.push_back(level);
        for (const std::string& t : list.virtualTextures) {
            // It ends up in a path.
            if (t.empty() || t.find_first_of("/\\") != std::string::npos || t.find("..") != std::string::npos || t.find('\0') != std::string::npos) continue;
            std::vector<std::string>& of = pages[lowered(t)];
            if (std::find(of.begin(), of.end(), level) == of.end()) of.push_back(level);
        }
    }
    for (const std::string& name : choice.only)
        if (std::none_of(out.levels.begin(), out.levels.end(), [&](const std::string& l) { return isOf(l, name); }))
            return error = "there is no level named " + name, false;
    std::sort(out.levels.begin(), out.levels.end());
    for (auto& [name, levels] : pages) {
        InstallationFile f = fileAt(root, page(name));
        f.levels = std::move(levels);
        out.files.push_back(std::move(f));
    }
    return true;
}

bool readFirstPart(const std::string& root, const std::string& language, Installation& out, std::string& error) {
    // Only what the race of the first town needs is among the tracks.
    if (readInstallation(root, {language, {"wasteland1/", "tracks/"}}, out, error)) return true;
    if (readInstallation(root, {language, {"wasteland1/"}}, out, error)) return true;
    return readInstallation(root, {language, {}}, out, error);
}

bool isInsideInstallation(const std::string& folder) {
    std::error_code ec;
    if (fs::is_regular_file(fs::path(folder) / "gameresources.resources", ec)) return true;
    for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec))
        if (endsWith(lowered(it->path().filename().string()), ".pages")) return true;
    return false;
}

double readSpeed(const std::string& root, const Installation& what, double seconds) {
    const auto largest = std::max_element(what.files.begin(), what.files.end(), [](const auto& a, const auto& b) { return a.size < b.size; });
    if (largest == what.files.end() || largest->size < (16u << 20)) return 0;
    File in(std::fopen((fs::path(root) / largest->path).string().c_str(), "rb"));
    if (!in) return 0;
#ifdef __APPLE__
    fcntl(fileno(in.get()), F_NOCACHE, 1);  // or a second look would find it in memory
#endif
    std::vector<uint8_t> piece(1 << 20);
    if (std::fread(piece.data(), 1, piece.size(), in.get()) != piece.size()) return 0;  // a drive may have to wake up
    const auto begun = std::chrono::steady_clock::now();
    double read = 0, took = 0;
    while (took < seconds) {
        const size_t n = std::fread(piece.data(), 1, piece.size(), in.get());
        read += double(n);
        took = std::chrono::duration<double>(std::chrono::steady_clock::now() - begun).count();
        if (n != piece.size()) break;
    }
    return took > 0 && read > 0 ? read / took : 0;
}

void removeUnfinished(const std::string& outDir) {
    std::error_code ec;
    std::vector<fs::path> left;
    for (fs::recursive_directory_iterator it(outDir, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec))
        if (endsWith(it->path().filename().string(), ".pages.part") || endsWith(it->path().filename().string(), ".resources.part") ||
            endsWith(it->path().filename().string(), ".streamed.part") || endsWith(it->path().filename().string(), ".patch.part"))
            left.push_back(it->path());
    for (const fs::path& p : left) fs::remove(p, ec);
}

bool copyInstallation(const std::string& root, const Installation& what, const std::string& outDir, std::string& error, const std::function<bool(float)>& progress) {
    std::error_code ec;
    if (fs::weakly_canonical(root, ec) == fs::weakly_canonical(outDir, ec)) return error = "this is the folder of the game itself", false;
    fs::create_directories(outDir, ec);
    const uint64_t total = what.bytes(), needed = what.bytesLeft(outDir);
    uint64_t done = 0;
    const fs::space_info space = fs::space(outDir, ec);
    if (!ec && space.available < needed) return error = "there is not enough free space: " + std::to_string((needed - space.available) / 1000000 + 1) + " MB more are needed", false;
    std::vector<uint8_t> piece(1 << 20);
    for (const InstallationFile& f : what.files) {
        if (!f.there) continue;
        if (complete(outDir, f)) {
            done += f.size;
            continue;
        }
        const fs::path target = fs::path(outDir) / f.path;
        fs::path partial = target;
        partial += ".part";
        fs::create_directories(target.parent_path(), ec);
        File in(std::fopen((fs::path(root) / f.path).string().c_str(), "rb")), copy(std::fopen(partial.string().c_str(), "wb"));
        std::string problem = !in ? "cannot be read" : !copy ? "cannot be written" : "";
        for (uint64_t left = f.size; left && problem.empty();) {
            const size_t n = size_t(std::min<uint64_t>(left, piece.size()));
            if (std::fread(piece.data(), 1, n, in.get()) != n) problem = "cannot be read to its end";
            else if (std::fwrite(piece.data(), 1, n, copy.get()) != n) problem = "cannot be written; is the disk full?";
            left -= n, done += n;
            if (problem.empty() && progress && !progress(float(double(done) / double(total)))) problem = "was not copied, as asked";
        }
        if (copy && std::fclose(copy.release()) != 0 && problem.empty()) problem = "cannot be written; is the disk full?";
        if (problem.empty()) {
            fs::rename(partial, target, ec);
            if (ec) problem = "cannot be written: " + ec.message();
        }
        if (!problem.empty()) {
            fs::remove(partial, ec);
            return error = f.path + " " + problem, false;
        }
    }
    return true;
}

}  // namespace rage
