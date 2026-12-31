#include "zip_unpack.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <memory>
#include <system_error>
#include <map>
#include <vector>

#include <strings.h>
#include <unistd.h>

#include "engine/formats/game_files.h"
#include "engine/formats/inflate.h"
#include "engine/formats/installation.h"

namespace rage {
namespace {

namespace fs = std::filesystem;

struct Close {
    void operator()(std::FILE* f) const { std::fclose(f); }
};
using File = std::unique_ptr<std::FILE, Close>;

uint32_t le16(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8; }
uint32_t le32(const uint8_t* p) { return le16(p) | le16(p + 2) << 16; }
uint64_t le64(const uint8_t* p) { return le32(p) | uint64_t(le32(p + 4)) << 32; }

bool readAt(std::FILE* f, uint64_t offset, void* out, size_t size) {
    return fseeko(f, off_t(offset), SEEK_SET) == 0 && std::fread(out, 1, size, f) == size;
}

// Eight bytes at a time: there are gigabytes to check.
uint32_t crcUpdate(uint32_t crc, const uint8_t* p, size_t n) {
    static const auto table = [] {
        std::array<std::array<uint32_t, 256>, 8> t{};
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c >> 1) ^ ((c & 1) ? 0xedb88320u : 0u);
            t[0][i] = c;
        }
        for (size_t k = 1; k < 8; ++k)
            for (size_t i = 0; i < 256; ++i) t[k][i] = (t[k - 1][i] >> 8) ^ t[0][t[k - 1][i] & 0xff];
        return t;
    }();
    for (; n >= 8; p += 8, n -= 8) {
        const uint32_t a = crc ^ le32(p), b = le32(p + 4);
        crc = table[7][a & 0xff] ^ table[6][(a >> 8) & 0xff] ^ table[5][(a >> 16) & 0xff] ^ table[4][a >> 24] ^
              table[3][b & 0xff] ^ table[2][(b >> 8) & 0xff] ^ table[1][(b >> 16) & 0xff] ^ table[0][b >> 24];
    }
    for (; n; ++p, --n) crc = table[0][(crc ^ *p) & 0xff] ^ (crc >> 8);
    return crc;
}

struct Entry {
    std::string name;
    uint64_t header = 0, size = 0, packed = 0;
    uint32_t crc = 0;
    bool deflated = false;
};

constexpr const char* kUnknownKind = "it is damaged, or of a kind that this app cannot read";

// All that is in it, but no folders.
bool readDirectory(std::FILE* f, uint64_t fileSize, std::vector<Entry>& out, std::string& error) {
    const auto fail = [&](const char* why) { return error = why, false; };
    // The end record is within the last 64 KB plus its own 22 bytes.
    const size_t tailSize = size_t(std::min<uint64_t>(fileSize, 65557));
    std::vector<uint8_t> tail(tailSize);
    size_t end = tailSize;
    if (tailSize >= 22 && readAt(f, fileSize - tailSize, tail.data(), tailSize))
        for (size_t i = tailSize - 22 + 1; i-- > 0;)
            if (std::memcmp(&tail[i], "PK\5\6", 4) == 0) {
                end = i;
                break;
            }
    if (end == tailSize) return fail("it is not complete; wait for the copy to finish, or make it or download it again");
    if (const uint32_t part = le16(&tail[end + 4]); part != 0 && part != 0xffff) return fail("it is one of several parts. Unpack them on the computer, and copy the folder");
    const uint64_t endAt = fileSize - tailSize + end;
    uint64_t count = le16(&tail[end + 10]), dirSize = le32(&tail[end + 12]), dirAt = le32(&tail[end + 16]);
    bool large = false;
    if (uint8_t where[20], record[56]; endAt >= sizeof where && readAt(f, endAt - sizeof where, where, sizeof where) && std::memcmp(where, "PK\6\7", 4) == 0) {
        const uint64_t at = le64(where + 8);
        if (at > endAt || endAt - at < sizeof record || !readAt(f, at, record, sizeof record) || std::memcmp(record, "PK\6\6", 4) != 0) return fail(kUnknownKind);
        count = le64(record + 32), dirSize = le64(record + 40), dirAt = le64(record + 48), large = true;
    } else if (fileSize > 0xffffffffu && dirSize <= endAt && uint32_t(endAt - dirSize) == dirAt) {
        // A Mac's Finder writes only the lower half of such numbers in a zip of more than 4 GB.
        dirAt = endAt - dirSize;
    }
    if (dirAt > fileSize || dirSize > fileSize - dirAt || dirSize > (64u << 20)) return fail(kUnknownKind);
    std::vector<uint8_t> dir{};
    dir.resize(size_t(dirSize));
    if (dirSize && !readAt(f, dirAt, dir.data(), dir.size())) return fail("it could not be read");
    size_t at = 0;
    uint64_t before = 0, wrapped = 0;  // for the same Mac: its files are in order
    for (uint64_t i = 0; i < count; ++i) {
        const uint8_t* p = dir.data() + at;
        if (dir.size() - at < 46 || std::memcmp(p, "PK\1\2", 4) != 0) return fail("its list of files is damaged");
        const size_t nameSize = le16(p + 28), extraSize = le16(p + 30), total = 46 + nameSize + extraSize + le16(p + 32);
        if (dir.size() - at < total) return fail("its list of files is damaged");
        at += total;
        Entry e;
        e.name.assign(reinterpret_cast<const char*>(p + 46), nameSize);
        e.size = le32(p + 24), e.packed = le32(p + 20), e.header = le32(p + 42), e.crc = le32(p + 16);
        // What does not fit into 32 bits is in a field of its own.
        for (size_t x = 46 + nameSize, last = x + extraSize; x + 4 <= last;) {
            const size_t id = le16(p + x), n = le16(p + x + 2);
            x += 4;
            if (n > last - x) break;
            size_t y = x;
            for (uint64_t* v : {&e.size, &e.packed, &e.header})
                if (id == 1 && *v == 0xffffffffu && y + 8 <= x + n) *v = le64(p + y), y += 8, large = true;
            x += n;
        }
        if (!large && fileSize > 0xffffffffu) {
            if (e.header < before) wrapped += uint64_t(1) << 32;
            before = e.header, e.header += wrapped;
        }
        std::replace(e.name.begin(), e.name.end(), '\\', '/');  // as some programs for Windows write it
        if (e.name.empty() || e.name.back() == '/') continue;  // a folder
        const uint32_t method = le16(p + 10);
        if (le16(p + 8) & 1) return fail("it is locked with a password. Make one without a password, or unpack it on the computer");
        if (method != 0 && method != 8) return fail("it is compressed in a way that this app cannot unpack. Unpack it on the computer, and copy the folder");
        e.deflated = method == 8;
        // Nothing gets smaller than to a thousandth: whoever says so wants to fill the device.
        if (e.size > (uint64_t(1) << 40) || (e.deflated && e.size / 1100 > e.packed)) return fail(kUnknownKind);
        if ((!e.deflated && e.packed != e.size) || e.header > fileSize || e.packed > fileSize - e.header) return fail(kUnknownKind);
        out.push_back(std::move(e));
    }
    return true;
}

// The files of the game, where they belong. Of two alike the one that is not as deep: the other may be somebody's copy.
bool chooseGame(std::vector<Entry>& entries, std::string& error) {
    std::map<std::string, const Entry*> chosen;
    const auto depth = [](const Entry& e) { return std::count(e.name.begin(), e.name.end(), '/'); };
    for (const Entry& e : entries) {
        std::string name = e.name;
        for (char& c : name) c = char(std::tolower(uint8_t(c)));
        for (const char* console : {".xex", "eboot.bin", "ps3_disc.sfb"})
            if (name.size() >= std::strlen(console) && name.compare(name.size() - std::strlen(console), std::string::npos, console) == 0)
                return error = "the game in it is for a PlayStation or an Xbox. The app needs the version for Windows", false;
        const std::string place = placeInGame(e.name);
        if (place.empty()) continue;
        const Entry*& best = chosen[place];
        if (!best || depth(e) < depth(*best)) best = &e;
    }
    std::vector<Entry> out;
    for (const auto& [place, e] : chosen) out.push_back(*e), out.back().name = place;
    entries = std::move(out);
    if (entries.empty()) error = "the game is not in it";
    return !entries.empty();
}

constexpr uint64_t kSpare = 64u << 20;  // for saves and the log
constexpr const char* kGone = "it cannot be read to its end";  // the drive was pulled out
constexpr const char* kDamaged = "it is damaged; make it or download it again";
constexpr const char* kStopped = "was not unpacked, as asked";

// The state of the checksum after everything that `path` holds. False if it can't be read to its end.
bool crcOfFile(const fs::path& path, uint64_t size, std::vector<uint8_t>& piece, uint32_t& crc, const std::function<void(size_t)>& read) {
    const File f(std::fopen(path.c_str(), "rb"));
    if (!f) return false;
    crc = 0xffffffffu;
    while (size) {
        const size_t n = size_t(std::min<uint64_t>(size, piece.size()));
        if (std::fread(piece.data(), 1, n, f.get()) != n) return false;
        crc = crcUpdate(crc, piece.data(), n);
        size -= n;
        read(n);
    }
    return true;
}

uint64_t sizeOf(const fs::path& p) {
    std::error_code ec;
    const uint64_t n = fs::is_regular_file(p, ec) ? fs::file_size(p, ec) : 0;
    return ec ? 0 : n;
}

std::string sizeInWords(uint64_t bytes) {
    const uint64_t tenths = bytes / 100'000'000 + 1;
    return bytes < 1'000'000'000 ? std::to_string(bytes / 1'000'000 + 1) + " MB" : std::to_string(tenths / 10) + "." + std::to_string(tenths % 10) + " GB";
}

bool there(const fs::path& p, uint64_t size) {
    std::error_code ec;
    return fs::is_regular_file(p, ec) && sizeOf(p) == size;
}

fs::path partOf(const fs::path& target) { return fs::path(target) += ".part"; }

uint64_t bytesLeft(const std::vector<Entry>& entries, const std::string& outDir) {
    uint64_t left = 0;
    for (const Entry& e : entries) {
        const fs::path target = fs::path(outDir) / e.name;
        const uint64_t had = e.deflated ? 0 : sizeOf(partOf(target));
        if (!there(target, e.size)) left += had <= e.size ? e.size - had : e.size;
    }
    return left;
}

}  // namespace

bool unpackGameZip(const std::string& zipPath, const std::string& outDir, std::string& error, const std::function<bool(float)>& progress, uint64_t room) {
    std::error_code ec;
    const uint64_t fileSize = fs::file_size(zipPath, ec);
    File in(ec ? nullptr : std::fopen(zipPath.c_str(), "rb"));
    if (!in) {
        error = "it could not be opened";
        return false;
    }
    std::vector<Entry> entries;
    if (!readDirectory(in.get(), fileSize, entries, error) || !chooseGame(entries, error)) return false;

    // Before anything is written: is there room for all of it?
    fs::create_directories(outDir, ec);
    uint64_t total = 0, done = 0;
    const uint64_t needed = bytesLeft(entries, outDir);
    for (const Entry& e : entries) total += e.size;
    const bool asks = room == kAskDevice;
    if (asks) {
        const fs::space_info space = fs::space(outDir, ec);
        room = ec ? kAskDevice : uint64_t(space.available);
    }
    if (needed && room < needed + kSpare) {
        error = "there is not enough free space on this device. Unpacking needs " + sizeInWords(needed + kSpare - room) + " more";
        return false;
    }

    // Never to the brim, or no game could be saved any more. Something else may be filling it too.
    uint64_t written = 0;
    const auto brim = [&](size_t n) {
        if ((written += n) < (64u << 20) || !asks) return false;
        written = 0;
        const fs::space_info space = fs::space(outDir, ec);
        return !ec && space.available < kSpare / 2;
    };
    std::vector<uint8_t> piece(1 << 20);
    bool stop = false;
    size_t damaged = 0;  // one that is does not keep the others back
    const auto tell = [&](size_t n) {
        done += n;
        if (progress && total && !progress(std::min(1.0f, float(double(done) / double(total))))) stop = true;
    };
    for (const Entry& e : entries) {
        const fs::path target = fs::path(outDir) / e.name, partial = partOf(target), note = fs::path(partial) += ".info";
        const uint64_t before = done;
        uint32_t crc = 0;
        if (stop) return error = kStopped, false;
        // The zip may be removed in the end, so what is there already has to be the same to the last byte.
        if (there(target, e.size) && crcOfFile(target, e.size, piece, crc, tell) && (crc ^ 0xffffffffu) == e.crc) continue;
        fs::create_directories(target.parent_path(), ec);
        // One with a note is of a copy from a folder (installation.h), perhaps of another edition.
        if (fs::exists(note, ec)) fs::remove(partial, ec), fs::remove(note, ec);
        uint8_t local[30];
        if (!readAt(in.get(), e.header, local, sizeof local) || std::memcmp(local, "PK\3\4", 4) != 0) {
            if (std::ferror(in.get())) return error = kGone, false;
            ++damaged, done = before + e.size;
            continue;
        }
        const uint64_t data = e.header + 30 + le16(local + 26) + le16(local + 28);
        if (data > fileSize || e.packed > fileSize - data) {
            ++damaged, done = before + e.size;
            continue;
        }
        const char* problem = nullptr;
        for (bool again = true; again;) {
            again = false, problem = nullptr, done = before, crc = 0xffffffffu;
            // Where the last run broke off. Whether that part is sound shows in the end.
            uint64_t had = e.deflated ? 0 : sizeOf(partial);
            if (had > e.size || (had && !crcOfFile(partial, had, piece, crc, tell))) had = 0, crc = 0xffffffffu, done = before;
            File out(std::fopen(partial.c_str(), had ? "ab" : "wb"));
            if (!out) problem = "its files could not be written";
            else if (fseeko(in.get(), off_t(data + had), SEEK_SET) != 0) problem = kDamaged;
            constexpr const char* kFull = "its files could not be written; is the device full?";
            if (e.deflated && !problem) {
                uint64_t packed = e.packed;
                const InflateResult r = inflateStream(
                    [&](uint8_t* to, size_t most) {
                        const size_t n = std::fread(to, 1, size_t(std::min<uint64_t>(most, packed)), in.get());
                        return packed -= n, n;
                    },
                    e.size,
                    [&](const uint8_t* p, size_t n) {
                        crc = crcUpdate(crc, p, n);
                        if (std::fwrite(p, 1, n, out.get()) != n || brim(n)) return problem = kFull, false;
                        tell(n);
                        return !stop;
                    });
                if (!problem && !stop && r != InflateResult::Ok) problem = std::ferror(in.get()) ? kGone : kDamaged;
            }
            for (uint64_t left = e.deflated ? 0 : e.size - had; left && !problem && !stop;) {
                const size_t n = size_t(std::min<uint64_t>(left, piece.size()));
                if (std::fread(piece.data(), 1, n, in.get()) != n) problem = std::ferror(in.get()) ? kGone : kDamaged;
                else if (std::fwrite(piece.data(), 1, n, out.get()) != n || brim(n)) problem = kFull;
                crc = crcUpdate(crc, piece.data(), n);
                left -= n;
                tell(n);
            }
            // Really on the disk before it gets its name: the battery may give out.
            if (stop && !problem) return error = kStopped, false;  // what is there of it stays
            if (!problem && (std::fflush(out.get()) != 0 || fsync(fileno(out.get())) != 0)) problem = kFull;
            if (out && std::fclose(out.release()) != 0 && !problem) problem = kFull;
            if (!problem && (crc ^ 0xffffffffu) != e.crc) problem = kDamaged, again = had > 0;
            // A part that is packed cannot be gone on with, and one that is damaged is of no use.
            if (problem && problem != kGone && (e.deflated || problem == kDamaged)) fs::remove(partial, ec);
        }
        // Whoever made the zip had only a part of this one, and here it is whole.
        if (!problem && fs::exists(target, ec) && !pagesWhole(partial.string()) && pagesWhole(target.string())) {
            fs::remove(partial, ec);
            continue;
        }
        if (!problem) {
            fs::rename(partial, target, ec);
            if (ec) problem = "its files could not be written", fs::remove(partial, ec);
        }
        if (problem == kDamaged) ++damaged;
        else if (problem) return error = problem, false;
    }
    if (damaged) error = kDamaged;
    return damaged == 0;
}

bool isUnpacked(const std::string& zipPath, const std::string& outDir, const std::function<bool(float)>& progress) {
    std::error_code ec;
    const uint64_t fileSize = fs::file_size(zipPath, ec);
    const File in(ec ? nullptr : std::fopen(zipPath.c_str(), "rb"));
    std::vector<Entry> entries;
    std::string error;
    if (!in || !readDirectory(in.get(), fileSize, entries, error) || !chooseGame(entries, error)) return false;
    uint64_t total = 0, done = 0;
    for (const Entry& e : entries) total += e.size;
    std::vector<uint8_t> piece(1 << 20);
    bool stop = false;
    for (const Entry& e : entries) {
        const fs::path target = fs::path(outDir) / e.name;
        uint32_t crc = 0;
        const auto tell = [&](size_t n) {
            done += n;
            if (progress && !progress(float(double(done) / double(total)))) stop = true;
        };
        if (stop || !there(target, e.size) || !crcOfFile(target, e.size, piece, crc, tell) || (crc ^ 0xffffffffu) != e.crc) return false;
    }
    return !stop;
}

GameZip lookIntoZip(const std::string& zipPath, const std::string& outDir) {
    GameZip z;
    std::error_code ec;
    const uint64_t fileSize = fs::file_size(zipPath, ec);
    const File in(ec ? nullptr : std::fopen(zipPath.c_str(), "rb"));
    std::vector<Entry> entries;
    std::string error;
    if (!in) return z.error = "it could not be opened", z;
    if (!readDirectory(in.get(), fileSize, entries, error)) return z.error = error, z;
    const size_t all = size_t(std::count_if(entries.begin(), entries.end(), [](const Entry& e) {
        const std::string name = e.name.substr(e.name.rfind('/') + 1);
        return e.name.compare(0, 9, "__MACOSX/") != 0 && name != ".DS_Store";
    }));
    if (!chooseGame(entries, error)) {
        if (!entries.empty()) z.error = error;
        return z;
    }
    z.game = true, z.files = entries.size(), z.others = all - entries.size(), z.left = bytesLeft(entries, outDir);
    for (const Entry& e : entries) z.bytes += e.size, z.archive |= e.name == "base/gameresources.resources";
    for (const Entry& e : entries)
        if (const std::string l = voicesIn(e.name); !l.empty()) z.languages.push_back(l);
    return z;
}

std::vector<std::string> findGameZips(const std::string& folder, std::vector<UselessZip>* useless) {
    std::vector<std::string> out;
    std::vector<fs::path> here{folder};
    size_t looked = 0;
    for (int depth = 0; depth < 2 && out.empty(); ++depth) {
        std::vector<fs::path> next;
        for (const fs::path& p : here) {
            std::error_code ec;
            for (fs::directory_iterator it(p, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end && ++looked < 2000; it.increment(ec)) {
                std::error_code none;
                std::string name = it->path().filename().string();
                const bool isFolder = it->is_directory(none);
                const auto endsWith = [&](const char* end) { return name.size() > std::strlen(end) && strcasecmp(name.c_str() + name.size() - std::strlen(end), end) == 0; };
                const auto tell = [&](const std::string& what, const std::string& why) { if (useless) useless->push_back({what, why}); };
                // What a browser is still at; Safari's is a folder with the zip in it.
                const char* const loads[] = {".zip.download", ".zip.crdownload", ".zip.part", ".zip.partial"};
                if (const auto l = std::find_if(std::begin(loads), std::end(loads), endsWith); l != std::end(loads)) {
                    tell(name.substr(0, name.size() - std::strlen(*l) + 4), "it is still downloading, or the download stopped too early");
                    continue;
                }
                if (isFolder) next.push_back(it->path());
                const bool away = !isFolder && isPromise(it->path().string());
                if (away && name[0] == '.') name = name.substr(1, name.size() - 8);  // ".a.zip.icloud"
                if (isFolder || name[0] == '.' || !endsWith(".zip")) continue;
                if (away) {
                    tell(name, "it is still in iCloud or another online storage. In the Files app, touch and hold it and choose “Download Now”");
                    continue;
                }
                const GameZip z = lookIntoZip(it->path().string(), folder);
                if (z.game) out.push_back(it->path().string());
                else if (!z.error.empty()) tell(name, z.error);
            }
        }
        here = std::move(next);
    }
    std::sort(out.begin(), out.end());
    if (useless) std::sort(useless->begin(), useless->end(), [](const UselessZip& a, const UselessZip& b) { return a.name < b.name; });
    return out;
}

}  // namespace rage
