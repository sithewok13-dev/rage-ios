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

uint32_t crcUpdate(uint32_t crc, const uint8_t* p, size_t n) {
    static const std::array<uint32_t, 256> table = [] {
        std::array<uint32_t, 256> t{};
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c >> 1) ^ ((c & 1) ? 0xedb88320u : 0u);
            t[i] = c;
        }
        return t;
    }();
    for (size_t i = 0; i < n; ++i) crc = table[(crc ^ p[i]) & 0xff] ^ (crc >> 8);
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
            error = "it is compressed; tap it in the Files app to unpack it instead";
            return false;
        }
        out.push_back(std::move(e));
    }
    return true;
}

}  // namespace

bool unpackStoredZip(const std::string& zipPath, const std::string& outDir, std::string& error,
                     const std::function<void(float)>& progress) {
    std::error_code ec;
    const uint64_t fileSize = fs::file_size(zipPath, ec);
    File in(ec ? nullptr : std::fopen(zipPath.c_str(), "rb"));
    if (!in) {
        error = "it could not be opened";
        return false;
    }
    std::vector<Entry> entries;
    if (!readDirectory(in.get(), fileSize, entries, error)) return false;

    uint64_t total = 0, done = 0;
    for (const Entry& e : entries) total += e.size;
    std::vector<uint8_t> piece(1 << 20);
    for (const Entry& e : entries) {
        const fs::path target = fs::path(outDir) / e.name;
        if (fs::is_regular_file(target, ec) && fs::file_size(target, ec) == e.size && !ec) {
            done += e.size;
            continue;
        }
        fs::create_directories(target.parent_path(), ec);
        fs::path partial = target;
        partial += ".part";
        fs::remove(partial, ec);
        const fs::space_info space = fs::space(target.parent_path(), ec);
        if (!ec && space.available < e.size) {
            error = "there is not enough free space on this device (" + std::to_string((e.size >> 20) + 1) + " MB more needed)";
            return false;
        }
        uint8_t local[30];
        if (!readAt(in.get(), e.header, local, sizeof local) || std::memcmp(local, "PK\3\4", 4) != 0 ||
            fseeko(in.get(), off_t(e.header + 30 + le16(local + 26) + le16(local + 28)), SEEK_SET) != 0) {
            error = "it is damaged; download it again";
            return false;
        }
        File out(std::fopen(partial.c_str(), "wb"));
        uint32_t crc = 0xffffffffu;
        uint64_t left = e.size;
        const char* problem = out ? nullptr : "its files could not be written";
        while (left && !problem) {
            const size_t n = size_t(std::min<uint64_t>(left, piece.size()));
            if (std::fread(piece.data(), 1, n, in.get()) != n) problem = "it is damaged; download it again";
            else if (std::fwrite(piece.data(), 1, n, out.get()) != n) problem = "its files could not be written; is the device full?";
            crc = crcUpdate(crc, piece.data(), n);
            left -= n, done += n;
            if (progress && total) progress(float(double(done) / double(total)));
        }
        if (!problem && std::fclose(out.release()) != 0) problem = "its files could not be written; is the device full?";
        if (!problem && (crc ^ 0xffffffffu) != e.crc) problem = "it is damaged; download it again";
        out.reset();
        if (!problem) {
            fs::rename(partial, target, ec);
            if (ec) problem = "its files could not be written";
        }
        if (problem) {
            fs::remove(partial, ec);
            error = problem;
            return false;
        }
    }
    return true;
}

}  // namespace rage
