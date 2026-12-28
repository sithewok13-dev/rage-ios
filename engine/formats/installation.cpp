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

#include "engine/formats/game_files.h"
#include "engine/formats/resources.h"

namespace rage {
namespace {

namespace fs = std::filesystem;

struct Close {
    void operator()(std::FILE* f) const { std::fclose(f); }
};
using File = std::unique_ptr<std::FILE, Close>;

constexpr uint64_t kKeepFree = 100'000'000;    // for saved games and the log
constexpr uint8_t kPages[4] = {0x4, 0x99, 0x33, 0x77};  // how a .pages file begins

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
    const std::string on = realPath(root.string(), path);
    if (on != (root / path).string()) f.from = on.substr(std::min(on.size(), (root / "").string().size()));
    f.there = fs::is_regular_file(on, ec) && !ec;
    if (f.there) f.size = fs::file_size(on, ec);
    if (ec) f.there = false, f.size = 0;
    return f;
}

bool hasGame(const fs::path& folder) {
    std::error_code ec;
    return fs::is_regular_file(realPath(folder.string(), "base/gameresources.resources"), ec) && !ec;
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
    // Sounds that are longer here than there are from a better copy, and stay.
    return !ec && (size == f.size || (f.there && f.partly && size > f.size));
}

// What there is of a file whose copy broke off, and next to it a note of what it is a copy of.
fs::path partOf(const fs::path& target) { return fs::path(target) += ".part"; }
fs::path noteOf(const fs::path& target) { return fs::path(target) += ".part.info"; }

// The size and the date.
std::string stateOf(const fs::path& file) {
    std::error_code ec, none;
    const uint64_t size = fs::file_size(file, ec);
    const auto date = fs::last_write_time(file, none);
    return ec || none ? std::string() : std::to_string(size) + " " + std::to_string((long long)(date.time_since_epoch().count()));
}

uint64_t partThere(const fs::path& target, uint64_t whole) {
    std::error_code ec, none;
    const uint64_t size = fs::file_size(partOf(target), ec);
    return !ec && size <= whole && fs::is_regular_file(noteOf(target), none) ? size : 0;
}

bool seek(std::FILE* f, uint64_t to) {
#ifdef _WIN32
    return _fseeki64(f, int64_t(to), SEEK_SET) == 0;
#else
    return fseeko(f, off_t(to), SEEK_SET) == 0;
#endif
}

// Whether two files are the same in pieces spread over their first `size` bytes, the last ones among them: a device that
// lost its power may have kept less than it said.
bool samePieces(std::FILE* a, std::FILE* b, uint64_t size) {
    constexpr uint64_t kPieces = 16, kPiece = 1 << 18;
    std::vector<uint8_t> x(kPiece), y(kPiece);
    for (uint64_t i = 1; i <= kPieces; ++i) {
        const uint64_t end = size / kPieces * i + (i == kPieces ? size % kPieces : 0), from = end > kPiece ? end - kPiece : 0;
        const size_t n = size_t(end - from);
        if (!seek(a, from) || !seek(b, from) || std::fread(x.data(), 1, n, a) != n || std::fread(y.data(), 1, n, b) != n) return false;
        if (!std::equal(x.begin(), x.begin() + std::ptrdiff_t(n), y.begin())) return false;
    }
    return true;
}

// Where the copy of `from` can go on: 0 if what is there is of another file, or damaged.
uint64_t goOnAt(const fs::path& from, const fs::path& target, uint64_t whole) {
    const uint64_t there = partThere(target, whole);
    if (!there) return 0;
    std::string note;
    if (const File f{std::fopen(noteOf(target).string().c_str(), "rb")}) {
        char text[64];
        note.assign(text, std::fread(text, 1, sizeof text, f.get()));
    }
    if (note.empty() || note != stateOf(from)) return 0;
    const File a{std::fopen(from.string().c_str(), "rb")}, b{std::fopen(partOf(target).string().c_str(), "rb")};
    return a && b && samePieces(a.get(), b.get(), there) ? there : 0;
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
        if (f.there && !complete(outDir, f)) sum += f.size - partThere(fs::path(outDir) / f.path, f.size);
    return sum;
}

uint64_t Installation::bytes() const {
    uint64_t sum = 0;
    for (const InstallationFile& f : files) sum += f.size;
    return sum;
}

std::vector<std::string> Installation::partly() const {
    std::vector<std::string> out;
    for (const InstallationFile& f : files)
        if (f.partly) out.push_back(f.path);
    return out;
}

bool pagesWhole(const std::string& path) {
    const File f(std::fopen(path.c_str(), "rb"));
    uint8_t h[32];
    if (!f) return true;
    const size_t n = std::fread(h, 1, sizeof h, f.get());
    if (n == 0) return false;
    if (n < 4 || h[0] != kPages[0] || h[1] != kPages[1] || h[2] != kPages[2] || h[3] != kPages[3]) return true;
    uint64_t says = 0;
    for (size_t i = 0; i < 8 && n == sizeof h; ++i) says |= uint64_t(h[24 + i]) << (8 * i);
    std::error_code ec;
    const uint64_t size = fs::file_size(path, ec);
    return n == sizeof h && !ec && size >= says;
}

std::vector<std::string> Installation::missing() const {
    std::vector<std::string> out;
    for (const InstallationFile& f : files)
        if (!f.there || f.partly) out.push_back(f.path);
    return out;
}

bool readInstallation(const std::string& root, const InstallationChoice& choice, Installation& out, std::string& error) {
    out = Installation();
    GameData game;
    if (!game.open(root, GameData::Mode::SinglePlayer, error)) return false;

    const std::string language = lowered(choice.language);
    std::vector<std::string> base{"base/gameresources.resources", "base/streamed.resources"};
    std::error_code ec;
    for (fs::directory_iterator it(realPath(root, "base"), ec), end; !ec && it != end; it.increment(ec)) {
        const std::string name = it->path().filename().string(), lower = lowered(name);
        if (lower.rfind("gameresources_", 0) == 0 && endsWith(lower, ".patch")) base.push_back("base/" + lower);
        if (endsWith(lower, ".streamed")) out.languages.push_back(lower.substr(0, lower.size() - 9));
    }
    std::sort(out.languages.begin(), out.languages.end());
    if (!language.empty() || out.languages.empty()) base.push_back("base/" + (language.empty() ? "english" : language) + ".streamed");
    else for (const std::string& l : out.languages) base.push_back("base/" + l + ".streamed");
    std::sort(base.begin() + 1, base.end());
    // The files of sounds do not say how long they are, but the archives say what is in them.
    std::map<std::string, uint64_t> sounds;
    for (const auto& archive : game.archives())
        for (const ResourceEntry& e : archive->entries())
            for (uint32_t i = 0; i < e.pieceCount; ++i) {
                const StreamPiece p = e.piece(i);
                uint64_t& end = sounds[p.language.empty() ? "base/streamed.resources" : "base/" + std::string(p.language) + ".streamed"];
                end = std::max(end, uint64_t(p.offset) + p.size);
            }
    for (const std::string& path : base) {
        out.files.push_back(fileAt(root, path));
        InstallationFile& f = out.files.back();
        if (const auto s = sounds.find(lowered(path)); f.there && s != sounds.end() && f.size < s->second) f.partly = true;
    }
    const auto pages = [&](const std::string& path) {
        InstallationFile f = fileAt(root, path);
        if (f.there && !pagesWhole((fs::path(root) / (f.from.empty() ? path : f.from)).string())) f.partly = true, f.there = false, f.size = 0;
        return f;
    };
    // The pictures of people, things and menus. An extract has another name.
    const auto page = [&](const std::string& name) {
        const std::string found = game.virtualTexturePath(name, ".pages");
        return found.size() > root.size() + 1 ? lowered(found.substr(root.size() + 1)) : "virtualtextures/" + name + ".pages";
    };
    out.files.push_back(pages(page("_vmtr")));

    std::map<std::string, std::vector<std::string>> textures;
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
            std::vector<std::string>& of = textures[lowered(t)];
            if (std::find(of.begin(), of.end(), level) == of.end()) of.push_back(level);
        }
    }
    for (const std::string& name : choice.only)
        if (std::none_of(out.levels.begin(), out.levels.end(), [&](const std::string& l) { return isOf(l, name); }))
            return error = "there is no level named " + name, false;
    std::sort(out.levels.begin(), out.levels.end());
    for (auto& [name, levels] : textures) {
        InstallationFile f = pages(page(name));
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

bool hasPictures(const Installation& what) {
    return std::any_of(what.files.begin(), what.files.end(), [](const InstallationFile& f) { return (f.there || f.partly) && !f.levels.empty() && f.path.rfind("virtualtextures/", 0) == 0; });
}

bool hasStory(const Installation& what) {
    return std::any_of(what.levels.begin(), what.levels.end(), [](const std::string& l) { return isOf(l, "wasteland1/"); });
}

bool holdsAll(const Installation& part, const Installation& whole, const std::vector<std::string>& maps) {
    // Both lists are in order.
    return std::none_of(maps.begin(), maps.end(), [&](const std::string& m) {
        return std::binary_search(whole.levels.begin(), whole.levels.end(), m) && !std::binary_search(part.levels.begin(), part.levels.end(), m);
    });
}

bool isInsideInstallation(const std::string& folder) {
    std::error_code ec;
    if (fs::is_regular_file(realPath(folder, "gameresources.resources"), ec)) return true;
    for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec))
        if (endsWith(lowered(it->path().filename().string()), ".pages")) return true;
    return false;
}

double readSpeed(const std::string& root, const Installation& what, double seconds) {
    const auto largest = std::max_element(what.files.begin(), what.files.end(), [](const auto& a, const auto& b) { return a.size < b.size; });
    if (largest == what.files.end() || largest->size < (16u << 20)) return 0;
    File in(std::fopen((fs::path(root) / (largest->from.empty() ? largest->path : largest->from)).string().c_str(), "rb"));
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

std::string summaryOf(const Installation& what) {
    size_t there = 0, patches = 0;
    uint64_t archive = 0;
    std::string missing, partly, voices;
    const auto add = [](std::string& to, const std::string& s) { to += (to.empty() ? "" : ", ") + s; };
    for (const InstallationFile& f : what.files) {
        const std::string name = f.path.substr(f.path.rfind('/') + 1);
        if (f.partly) add(partly, name);
        else if (!f.there) add(missing, name);
        else ++there, patches += endsWith(name, ".patch");
        if (name == "gameresources.resources") archive = f.size;
    }
    for (const std::string& l : what.languages) add(voices, l);
    return std::to_string(there) + " of " + std::to_string(what.files.size()) + " files, " + std::to_string(what.levels.size()) + " levels, archive of " + std::to_string(archive) + " bytes, " + std::to_string(patches) +
           (patches == 1 ? " patch" : " patches") + ", voices: " + (voices.empty() ? "none" : voices) + (missing.empty() ? "" : "; missing: " + missing) + (partly.empty() ? "" : "; only in part: " + partly);
}

std::vector<InstallationFile> damagedCopies(const std::string& root, const Installation& what, const std::string& outDir) {
    constexpr uint64_t kPiece = 1 << 16, kPlaces = 3;
    std::vector<InstallationFile> out;
    std::vector<uint8_t> a(kPiece), b(kPiece);
    for (const InstallationFile& f : what.files) {
        if (!f.there || f.size == 0 || !complete(outDir, f) || f.partly) continue;
        if (GameData game; f.path == "base/gameresources.resources") {
            if (std::string error; !game.open(outDir, GameData::Mode::SinglePlayer, error)) out.push_back(f);
            continue;
        }
        const File here(std::fopen((fs::path(outDir) / f.path).string().c_str(), "rb"));
        File original;
        const size_t n = size_t(std::min(f.size, kPiece));
        for (uint64_t i = 0; here && i <= kPlaces; ++i) {
            const uint64_t at = (f.size - n) / kPlaces * i + (i == kPlaces ? (f.size - n) % kPlaces : 0);
            if (!seek(here.get(), at) || std::fread(a.data(), 1, n, here.get()) != n) break;
            if (std::any_of(a.begin(), a.begin() + std::ptrdiff_t(n), [](uint8_t v) { return v != 0; })) continue;
            if (!original) original.reset(std::fopen((fs::path(root) / (f.from.empty() ? f.path : f.from)).string().c_str(), "rb"));
            if (!original || !seek(original.get(), at) || std::fread(b.data(), 1, n, original.get()) != n) break;
            if (std::equal(a.begin(), a.begin() + std::ptrdiff_t(n), b.begin())) continue;
            out.push_back(f);
            break;
        }
    }
    return out;
}

void setAside(const std::vector<InstallationFile>& files, const std::string& outDir) {
    std::error_code ec;
    for (const InstallationFile& f : files) {
        const fs::path target = fs::path(outDir) / f.path;
        fs::remove(noteOf(target), ec), fs::rename(target, partOf(target), ec);  // without a note it is begun anew
    }
}

Reach reachOf(const std::string& folder) {
    std::error_code ec;
    const fs::directory_iterator it(folder, ec);
    return ec ? Reach::Gone : it == fs::directory_iterator() ? Reach::Empty : Reach::There;
}

void removeUnfinished(const std::string& outDir) {
    std::error_code ec;
    std::vector<fs::path> left;
    for (fs::recursive_directory_iterator it(outDir, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec))
        for (const char* kind : {".pages", ".resources", ".streamed", ".patch"}) {
            const std::string name = it->path().filename().string();
            if (endsWith(name, std::string(kind) + ".part") || endsWith(name, std::string(kind) + ".part.info")) left.push_back(it->path());
        }
    for (const fs::path& p : left) fs::remove(p, ec);
}

bool copyInstallation(const std::string& root, const Installation& what, const std::string& outDir, std::string& error, const std::function<bool(float)>& progress, const std::function<uint64_t()>& room) {
    std::error_code ec;
    if (fs::weakly_canonical(root, ec) == fs::weakly_canonical(outDir, ec)) return error = "this is the folder of the game itself", false;
    fs::create_directories(outDir, ec);
    const uint64_t total = what.bytes(), needed = what.bytesLeft(outDir);
    uint64_t done = 0;
    const auto available = [&] {
        std::error_code none;
        const fs::space_info space = room ? fs::space_info{} : fs::space(outDir, none);
        return room ? room() : none ? ~uint64_t(0) : uint64_t(space.available);
    };
    if (const uint64_t have = available(); needed && have < needed + kKeepFree) return error = "there is not enough free space: " + std::to_string((needed + kKeepFree - have) / 1000000 + 1) + " MB more are needed", false;
    size_t unread = 0;
    uint64_t written = 0;  // since the last look at what is free
    std::vector<uint8_t> piece(1 << 20);
    for (const InstallationFile& f : what.files) {
        if (!f.there) continue;
        if (complete(outDir, f)) {
            done += f.size;
            continue;
        }
        const fs::path from = fs::path(root) / (f.from.empty() ? f.path : f.from), target = fs::path(outDir) / f.path, partial = partOf(target);
        fs::create_directories(target.parent_path(), ec);
        const uint64_t had = goOnAt(from, target, f.size);
        const std::string state = stateOf(from);
        const uint64_t before = done;
        done += had;
        File in(std::fopen(from.string().c_str(), "rb")), copy(std::fopen(partial.string().c_str(), had ? "ab" : "wb"));
        bool original = !in || (had && !seek(in.get(), had));  // the trouble is with that, and not with this device
        std::string problem = original ? "cannot be read" : !copy ? "cannot be written" : "";
        if (problem.empty() && !had) {
            const File note{std::fopen(noteOf(target).string().c_str(), "wb")};
            if (note) std::fwrite(state.data(), 1, state.size(), note.get());  // without it the copy starts over next time
        }
        for (uint64_t left = f.size - had; left && problem.empty();) {
            const size_t n = size_t(std::min<uint64_t>(left, piece.size()));
            if (std::fread(piece.data(), 1, n, in.get()) != n) problem = "cannot be read to its end", original = true;
            else if (std::fwrite(piece.data(), 1, n, copy.get()) != n) problem = "cannot be written; is the disk full?";
            left -= n, done += n, written += n;
            if (problem.empty() && written >= (64u << 20)) {
                written = 0;
                if (left && available() < kKeepFree) problem = "cannot be written: the disk is almost full";
            }
            if (problem.empty() && progress && !progress(float(double(done) / double(total)))) problem = "was not copied, as asked";
        }
        if (copy && std::fclose(copy.release()) != 0 && problem.empty()) problem = "cannot be written; is the disk full?";
        if (problem.empty() && had && (fs::file_size(partial, ec) != f.size || ec || stateOf(from) != state || !goOnAt(from, target, f.size))) {
            fs::remove(partial, ec), fs::remove(noteOf(target), ec);
            problem = "was not copied right, and has to be read again from its beginning", original = true;
        }
        if (problem.empty()) {
            fs::rename(partial, target, ec);
            if (ec) problem = "cannot be written: " + ec.message();
            else fs::remove(noteOf(target), ec);
        }
        if (problem.empty()) continue;
        // What is there of it stays.
        if (unread == 0) error = f.path + " " + problem;
        if (!original || !hasGame(root)) return error = f.path + " " + problem, false;
        ++unread, done = before;
    }
    if (unread > 1) error += ", and " + std::to_string(unread - 1) + (unread == 2 ? " other file" : " other files");
    return unread == 0;
}

}  // namespace rage
