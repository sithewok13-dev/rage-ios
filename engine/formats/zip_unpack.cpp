#include "zip_unpack.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <memory>
#include <system_error>
#include <vector>

#include <strings.h>
#include <unistd.h>

namespace rage {
namespace {

namespace fs = std::filesystem;

struct Close {
    void operator()(std::FILE* f) const { std::fclose(f); }
};
using File = std::unique_ptr<std::FILE, Close>;

uint32_t le16(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8; }
uint32_t le32(const uint8_t* p) { return le16(p) | le16(p + 2) << 16; }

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
    uint64_t header = 0, size = 0;
    uint32_t crc = 0;
};

// Only plain relative paths: nothing may land outside the output folder.
bool safeName(const std::string& name) {
    if (name.empty() || name[0] == '/' || name.find('\\') != std::string::npos ||
        name.find('\0') != std::string::npos)
        return false;
    for (const fs::path& part : fs::path(name))
        if (part == ".." || part == ".") return false;
    return true;
}

bool readDirectory(std::FILE* f, uint64_t fileSize, std::vector<Entry>& out, std::string& error) {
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
    if (end == tailSize) {
        error = "it is not complete; wait for the copy to finish or download it again";
        return false;
    }
    const uint32_t count = le16(&tail[end + 10]), dirSize = le32(&tail[end + 12]), dirAt = le32(&tail[end + 16]);
    if (count == 0xffff || dirAt == 0xffffffffu || uint64_t(dirAt) + dirSize > fileSize) {
        error = "it is damaged or of a kind this app can't read";
        return false;
    }
    std::vector<uint8_t> dir(dirSize);
    if (dirSize && !readAt(f, dirAt, dir.data(), dirSize)) {
        error = "it could not be read";
        return false;
    }
    size_t at = 0;
    for (uint32_t i = 0; i < count; ++i) {
        const uint8_t* p = dir.data() + at;
        if (dir.size() - at < 46 || std::memcmp(p, "PK\1\2", 4) != 0) {
            error = "its list of files is damaged";
            return false;
        }
        const size_t nameSize = le16(p + 28), total = 46 + nameSize + le16(p + 30) + le16(p + 32);
        if (dir.size() - at < total) {
            error = "its list of files is damaged";
            return false;
        }
        at += total;
        Entry e;
        e.name.assign(reinterpret_cast<const char*>(p + 46), nameSize);
        if (e.name.size() >= 5 && strncasecmp(e.name.c_str(), "Rage/", 5) == 0) e.name.erase(0, 5);
        if (e.name.empty() || e.name.back() == '/') continue;  // a folder
        if (!safeName(e.name)) {
            error = "it holds a file with an unusable name";
            return false;
        }
        e.size = le32(p + 24), e.header = le32(p + 42), e.crc = le32(p + 16);
        if ((le16(p + 8) & 1) || le16(p + 10) != 0 || le32(p + 20) != e.size || e.size == 0xffffffffu) {
            error = "it is compressed, and this app cannot unpack that. Tap it in the Files app to unpack it, then delete the zip";
            return false;
        }
        out.push_back(std::move(e));
    }
    return true;
}

constexpr uint64_t kSpare = 64u << 20;  // for saves and the log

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

bool there(const fs::path& p, uint64_t size) {
    std::error_code ec;
    return fs::is_regular_file(p, ec) && sizeOf(p) == size;
}

fs::path partOf(const fs::path& target) { return fs::path(target) += ".part"; }

}  // namespace

bool unpackStoredZip(const std::string& zipPath, const std::string& outDir, std::string& error,
                     const std::function<void(float)>& progress, uint64_t room) {
    std::error_code ec;
    const uint64_t fileSize = fs::file_size(zipPath, ec);
    File in(ec ? nullptr : std::fopen(zipPath.c_str(), "rb"));
    if (!in) {
        error = "it could not be opened";
        return false;
    }
    std::vector<Entry> entries;
    if (!readDirectory(in.get(), fileSize, entries, error)) return false;
    if (entries.empty()) {
        error = "there are no files in it";
        return false;
    }

    // Before anything is written: is there room for all of it?
    fs::create_directories(outDir, ec);
    uint64_t total = 0, done = 0, needed = 0;
    for (const Entry& e : entries) {
        const fs::path target = fs::path(outDir) / e.name;
        const uint64_t had = sizeOf(partOf(target));
        total += e.size;
        if (!there(target, e.size)) needed += had <= e.size ? e.size - had : e.size;
    }
    if (room == kAskDevice) {
        const fs::space_info space = fs::space(outDir, ec);
        room = ec ? kAskDevice : uint64_t(space.available);
    }
    if (needed && room < needed + kSpare) {
        error = "there is not enough free space on this device. Unpacking needs " + std::to_string((needed + kSpare - room) / 1000000 + 1) +
                " MB more. The zip is removed afterwards";
        return false;
    }

    std::vector<uint8_t> piece(1 << 20);
    const auto tell = [&](size_t n) {
        done += n;
        if (progress && total) progress(std::min(1.0f, float(double(done) / double(total))));
    };
    for (const Entry& e : entries) {
        const fs::path target = fs::path(outDir) / e.name, partial = partOf(target), note = fs::path(partial) += ".info";
        const uint64_t before = done;
        uint32_t crc = 0;
        // The zip is removed in the end, so what is there already has to be the same to the last byte.
        if (there(target, e.size) && crcOfFile(target, e.size, piece, crc, tell) && (crc ^ 0xffffffffu) == e.crc) continue;
        fs::create_directories(target.parent_path(), ec);
        // One with a note is of a copy from a folder (installation.h), perhaps of another edition.
        if (fs::exists(note, ec)) fs::remove(partial, ec), fs::remove(note, ec);
        uint8_t local[30];
        if (!readAt(in.get(), e.header, local, sizeof local) || std::memcmp(local, "PK\3\4", 4) != 0) {
            error = "it is damaged; download it again";
            return false;
        }
        const uint64_t data = e.header + 30 + le16(local + 26) + le16(local + 28);
        const char* problem = nullptr;
        for (bool again = true; again;) {
            again = false, problem = nullptr, done = before, crc = 0xffffffffu;
            // Where the last run broke off. Whether that part is sound shows in the end.
            uint64_t had = sizeOf(partial);
            if (had > e.size || (had && !crcOfFile(partial, had, piece, crc, tell))) had = 0, crc = 0xffffffffu, done = before;
            File out(std::fopen(partial.c_str(), had ? "ab" : "wb"));
            if (!out) problem = "its files could not be written";
            else if (fseeko(in.get(), off_t(data + had), SEEK_SET) != 0) problem = "it is damaged; download it again";
            for (uint64_t left = e.size - had; left && !problem;) {
                const size_t n = size_t(std::min<uint64_t>(left, piece.size()));
                if (std::fread(piece.data(), 1, n, in.get()) != n) problem = "it is damaged; download it again";
                else if (std::fwrite(piece.data(), 1, n, out.get()) != n) problem = "its files could not be written; is the device full?";
                crc = crcUpdate(crc, piece.data(), n);
                left -= n;
                tell(n);
            }
            // Really on the disk before it gets its name: the battery may give out.
            if (!problem && (std::fflush(out.get()) != 0 || fsync(fileno(out.get())) != 0)) problem = "its files could not be written; is the device full?";
            if (out && std::fclose(out.release()) != 0 && !problem) problem = "its files could not be written; is the device full?";
            if (!problem && (crc ^ 0xffffffffu) != e.crc) problem = "it is damaged; download it again", again = had > 0;
            if (problem) fs::remove(partial, ec);
        }
        if (!problem) {
            fs::rename(partial, target, ec);
            if (ec) problem = "its files could not be written", fs::remove(partial, ec);
        }
        if (problem) {
            error = problem;
            return false;
        }
    }
    return true;
}

}  // namespace rage
