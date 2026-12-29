#include "engine/game/story/save_file.h"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <memory>

#include <fcntl.h>
#include <unistd.h>

#include "engine/game/world/state_io.h"

namespace rage::game {
namespace {

constexpr uint8_t kMagic[4] = {'R', 'G', 'S', 'V'};
constexpr uint32_t kVersion = 1;
constexpr size_t kHeader = 24;
constexpr size_t kMost = 64u << 20;  // far more than a save can be

uint64_t checksum(const uint8_t* file, size_t size) {
    // Of the header up to the checksum, and all behind it.
    return hashBytes(file + kHeader, size - kHeader, hashBytes(file, kHeader - 8));
}

bool toDisk(int fd) {
#ifdef __APPLE__
    if (fcntl(fd, F_FULLFSYNC) == 0) return true;  // fsync alone leaves it in the drive's memory there
#endif
    return fsync(fd) == 0;
}

std::string reason(const std::string& what, const std::string& path) { return what + " " + path + ": " + std::strerror(errno); }

}  // namespace

const char* const kNewerSave = "it was saved by a newer version of the app; update the app to go on with it";

std::vector<uint8_t> packSave(const std::vector<uint8_t>& bytes) {
    StateIo io;
    uint32_t version = kVersion;
    uint64_t size = bytes.size(), sum = 0;
    io.bytes().assign(kMagic, kMagic + 4);
    io.io(version), io.io(size), io.io(sum);
    std::vector<uint8_t> file = std::move(io.bytes());
    file.insert(file.end(), bytes.begin(), bytes.end());
    sum = checksum(file.data(), file.size());
    for (int i = 0; i < 8; ++i) file[kHeader - 8 + size_t(i)] = uint8_t(sum >> (8 * i));
    return file;
}

bool unpackSave(const std::vector<uint8_t>& file, std::vector<uint8_t>& bytes, std::string& error) {
    if (file.size() < kHeader || std::memcmp(file.data(), kMagic, 4) != 0) return error = "this is not a saved game", false;
    StateIo io(file.data() + 4, kHeader - 4);
    uint32_t version = 0;
    uint64_t size = 0, sum = 0;
    io.io(version), io.io(size), io.io(sum);
    if (version > kVersion && version < 1000) return error = kNewerSave, false;  // more is damage
    if (version != kVersion) return error = "the save is from another version of the app", false;
    if (size != file.size() - kHeader || sum != checksum(file.data(), file.size())) return error = "the save is damaged", false;
    bytes.assign(file.begin() + kHeader, file.end());
    return true;
}

bool writeSaveFile(const std::string& path, const std::vector<uint8_t>& bytes, std::string& error) {
    const std::vector<uint8_t> file = packSave(bytes);
    const std::string part = path + ".part";
    const int fd = open(part.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return error = reason("cannot write", part), false;
    bool ok = true;
    for (size_t at = 0; ok && at < file.size();) {
        const ssize_t n = write(fd, file.data() + at, file.size() - at);
        if (n > 0)
            at += size_t(n);
        else
            ok = n < 0 && errno == EINTR;
    }
    ok = ok && toDisk(fd);
    if (!ok) error = reason("cannot write", part);
    if (close(fd) != 0 && ok) ok = false, error = reason("cannot write", part);
    if (ok && std::rename(part.c_str(), path.c_str()) != 0) ok = false, error = reason("cannot replace", path);
    if (!ok) {
        unlink(part.c_str());
        return false;
    }
    // The new name has to last as well. Not every file system can do this for a folder, so no error.
    const size_t slash = path.rfind('/');
    const int folder = open(slash == path.npos ? "." : path.substr(0, slash + 1).c_str(), O_RDONLY);
    if (folder >= 0) toDisk(folder), close(folder);
    return true;
}

bool readSaveFile(const std::string& path, std::vector<uint8_t>& bytes, std::string& error) {
    const std::unique_ptr<FILE, int (*)(FILE*)> f(std::fopen(path.c_str(), "rb"), std::fclose);
    if (!f) return error = reason("cannot read", path), false;
    std::vector<uint8_t> file;
    uint8_t block[65536];
    while (const size_t n = std::fread(block, 1, sizeof block, f.get())) {
        file.insert(file.end(), block, block + n);
        if (file.size() > kMost) return error = "this is not a saved game", false;
    }
    if (std::ferror(f.get())) return error = reason("cannot read", path), false;
    return unpackSave(file, bytes, error);
}

}  // namespace rage::game
