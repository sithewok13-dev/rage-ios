#include "resources.h"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <filesystem>
#include <map>
#include <mutex>
#include <system_error>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef _WIN32  // only for the tools
#include <io.h>
#include <windows.h>
#endif

#include "engine/formats/game_files.h"
#include "inflate.h"

namespace rage {
namespace {

constexpr uint32_t kMagic = 0x2294abcdu;
constexpr uint32_t kPieceSize = 24;
constexpr uint32_t kEntryTailSize = 20;
// Smallest possible entry: id, three empty strings, offset, size, packed size, piece count, tail.
constexpr uint32_t kMinEntrySize = 4 + 3 * 4 + 4 * 4 + kEntryTailSize;

#ifdef _WIN32
constexpr int kOpenFlags = O_RDONLY | O_BINARY;

ssize_t readPart(int fd, void* dst, size_t n, uint64_t offset) {
    OVERLAPPED at{};
    at.Offset = DWORD(offset), at.OffsetHigh = DWORD(offset >> 32);
    DWORD got = 0;
    if (::ReadFile(reinterpret_cast<HANDLE>(::_get_osfhandle(fd)), dst, DWORD(n), &got, &at)) return ssize_t(got);
    return ::GetLastError() == ERROR_HANDLE_EOF ? 0 : (errno = EIO, -1);
}
#else
constexpr int kOpenFlags = O_RDONLY | O_CLOEXEC;

ssize_t readPart(int fd, void* dst, size_t n, uint64_t offset) { return ::pread(fd, dst, n, off_t(offset)); }
#endif

uint32_t be32(const uint8_t* p) {
    return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
}

// Bounded cursor. After a failed read every later read fails too.
class Cursor {
public:
    Cursor(const uint8_t* data, size_t size) : p_(data), end_(data + size) {}

    bool ok() const { return ok_; }
    size_t left() const { return size_t(end_ - p_); }
    const uint8_t* skip(size_t n) {
        if (!ok_ || n > left()) {
            ok_ = false;
            return nullptr;
        }
        const uint8_t* p = p_;
        p_ += n;
        return p;
    }
    uint32_t u32() {
        const uint8_t* p = skip(4);
        return p ? be32(p) : 0;
    }
    // Strings have a little-endian length although everything else is big-endian.
    std::string_view string() {
        const uint8_t* p = skip(4);
        if (!p) return {};
        const uint32_t n = uint32_t(p[3]) << 24 | uint32_t(p[2]) << 16 | uint32_t(p[1]) << 8 | p[0];
        const uint8_t* s = skip(n);
        return s ? std::string_view(reinterpret_cast<const char*>(s), n) : std::string_view();
    }

private:
    const uint8_t* p_;
    const uint8_t* end_;
    bool ok_ = true;
};

std::string normalized(std::string_view s) {
    std::string out(s);
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
        if (c == '\\') c = '/';
    }
    return out;
}

char plain(char c) { return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c == '\\' ? '/' : c; }

bool sameText(std::string_view a, std::string_view b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) { return plain(x) == plain(y); });
}

// Of two names as sameText() sees them.
size_t hashOf(std::string_view type, std::string_view name) {
    uint32_t h = 2166136261u;  // FNV-1a
    const auto add = [&](char c) { h = (h ^ uint8_t(plain(c))) * 16777619u; };
    for (char c : type) add(c);
    add(0);
    for (char c : name) add(c);
    return h ^ h >> 15;
}

}  // namespace

RandomAccessFile::~RandomAccessFile() {
    if (fd_ >= 0) ::close(fd_);
}

bool RandomAccessFile::open(const std::string& path, std::string& error) {
    if (fd_ >= 0) {
        ::close(fd_);
        fd_ = -1;
        size_ = 0;
    }
    const int fd = ::open(path.c_str(), kOpenFlags);
    if (fd < 0) {
        error = path + ": " + std::strerror(errno);
        return false;
    }
    struct stat st;
    if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) {
        ::close(fd);
        error = path + ": not a regular file";
        return false;
    }
    fd_ = fd;
    size_ = uint64_t(st.st_size);
    return true;
}

bool RandomAccessFile::readAt(uint64_t offset, void* dst, size_t n, std::string& error) const {
    if (fd_ < 0) {
        error = "file is not open";
        return false;
    }
    if (offset > size_ || n > size_ - offset) {
        error = "read past the end of the file";
        return false;
    }
    uint8_t* p = static_cast<uint8_t*>(dst);
    while (n) {
        // Some systems reject single reads of 2 GB and more.
        const ssize_t got = readPart(fd_, p, std::min<size_t>(n, 1u << 30), offset);
        if (got < 0 && errno == EINTR) continue;
        if (got <= 0) {
            error = got < 0 ? std::string("read failed: ") + std::strerror(errno) : "file became shorter";
            return false;
        }
        p += got;
        offset += uint64_t(got);
        n -= size_t(got);
    }
    return true;
}

StreamPiece ResourceEntry::piece(uint32_t index) const {
    if (index >= pieceCount) return {};
    const uint8_t* p = pieceData + size_t(index) * kPieceSize;
    size_t n = 0;
    while (n < 16 && p[n]) ++n;
    return {std::string_view(reinterpret_cast<const char*>(p), n), be32(p + 16), be32(p + 20)};
}

bool ResourceArchive::open(const std::string& path, std::string& error) {
    path_ = path;
    entries_.clear();
    byFile_.clear();
    byName_.clear();
    directory_.clear();
    sortedById_ = 0;

    const auto fail = [&](const std::string& what) {
        entries_.clear();
        error = path + ": " + what;
        return false;
    };

    if (!file_.open(path, error)) return false;
    uint8_t header[12];
    std::string why;
    if (!file_.readAt(0, header, sizeof header, why)) return fail(why);
    if (be32(header) != kMagic) return fail("not a resource archive");
    const uint32_t dirOffset = be32(header + 4), dirSize = be32(header + 8);
    if (uint64_t(dirOffset) + dirSize > file_.size()) return fail("directory is outside the file (incomplete copy?)");
    directory_.resize(dirSize);
    if (!file_.readAt(dirOffset, directory_.data(), dirSize, why)) return fail(why);

    Cursor in(directory_.data(), directory_.size());
    const uint32_t count = in.u32();
    if (!in.ok() || count > in.left() / kMinEntrySize) return fail("bad entry count");
    entries_.reserve(count);
    for (uint32_t i = 0; i < count; ++i) {
        ResourceEntry e;
        e.id = in.u32();
        e.type = in.string();
        e.name = in.string();
        e.file = in.string();
        e.offset = in.u32();
        e.size = in.u32();
        e.packedSize = in.u32();
        e.pieceCount = in.u32();
        if (!in.ok() || e.pieceCount > in.left() / kPieceSize) return fail("damaged directory");
        e.pieceData = in.skip(size_t(e.pieceCount) * kPieceSize);
        in.skip(kEntryTailSize);
        if (!in.ok()) return fail("damaged directory");
        if (uint64_t(e.offset) + e.packedSize > file_.size()) return fail("entry is outside the file");
        entries_.push_back(e);
    }

    while (sortedById_ < count && (sortedById_ == 0 || entries_[sortedById_ - 1].id <= entries_[sortedById_].id))
        ++sortedById_;
    size_t places = 16;
    while (places < size_t(count) * 2) places *= 2;
    byFile_.assign(places, 0), byName_.assign(places, 0);
    // Whoever comes first is found first.
    const auto add = [&](std::vector<uint32_t>& to, size_t at, uint32_t i) {
        for (at &= places - 1; to[at]; at = (at + 1) & (places - 1)) {}
        to[at] = i + 1;
    };
    for (uint32_t i = 0; i < count; ++i) {
        if (!entries_[i].file.empty()) add(byFile_, hashOf({}, entries_[i].file), i);
        add(byName_, hashOf(entries_[i].type, entries_[i].name), i);
    }
    return true;
}

const ResourceEntry* ResourceArchive::findFile(std::string_view file) const {
    if (byFile_.empty() || file.empty()) return nullptr;
    for (size_t at = hashOf({}, file) & (byFile_.size() - 1); byFile_[at]; at = (at + 1) & (byFile_.size() - 1))
        if (const ResourceEntry& e = entries_[byFile_[at] - 1]; sameText(e.file, file)) return &e;
    return nullptr;
}

const ResourceEntry* ResourceArchive::find(std::string_view type, std::string_view name) const {
    if (byName_.empty()) return nullptr;
    for (size_t at = hashOf(type, name) & (byName_.size() - 1); byName_[at]; at = (at + 1) & (byName_.size() - 1))
        if (const ResourceEntry& e = entries_[byName_[at] - 1]; sameText(e.type, type) && sameText(e.name, name)) return &e;
    return nullptr;
}

std::pair<const ResourceEntry*, const ResourceEntry*> ResourceArchive::findId(uint32_t id) const {
    const ResourceEntry* begin = entries_.data();
    const ResourceEntry* end = begin + sortedById_;
    const auto first = std::lower_bound(begin, end, id, [](const ResourceEntry& e, uint32_t v) { return e.id < v; });
    auto last = first;
    while (last != end && last->id == id) ++last;
    return {first, last};
}

bool ResourceArchive::read(const ResourceEntry& entry, std::vector<uint8_t>& out, std::string& error) const {
    out.clear();
    if (entry.size == 0) return true;
    // Deflate cannot shrink data by more than a factor of 1032; refuse sizes that must be wrong.
    if (entry.packedSize == 0 || entry.size / 1040 > entry.packedSize) {
        error = std::string(entry.file) + ": impossible size";
        return false;
    }
    std::string why;
    if (entry.packedSize == entry.size) {
        out.resize(entry.size);
        if (file_.readAt(entry.offset, out.data(), out.size(), why)) return true;
    } else {
        std::vector<uint8_t> packed(entry.packedSize);
        if (file_.readAt(entry.offset, packed.data(), packed.size(), why)) {
            out.resize(entry.size);
            const InflateResult r = inflateRaw(packed.data(), packed.size(), out.data(), out.size());
            if (r == InflateResult::Ok) return true;
            why = inflateResultName(r);
        }
    }
    out.clear();
    error = std::string(entry.file) + ": " + why;
    return false;
}

bool MapResources::parse(const uint8_t* data, size_t size, std::string& error) {
    *this = MapResources();
    const auto fail = [&](const char* what) {
        *this = MapResources();
        error = std::string("mapresources: ") + what;
        return false;
    };
    Cursor in(data, size);

    uint32_t n = in.u32();
    if (n > uint32_t(kMaxLayers)) return fail("too many layers");
    for (uint32_t i = 0; i < n && in.ok(); ++i) layers.emplace_back(in.string());

    n = in.u32();
    if (!in.ok() || n > in.left() / 4) return fail("truncated layer list");
    for (uint32_t i = 0; i < n; ++i) {
        layerRefs.push_back(in.u32());
        if (layerRefs.back() >= layers.size()) return fail("bad layer index");
    }

    n = in.u32();
    if (!in.ok() || n > in.left() / 28) return fail("truncated resource list");
    items.resize(n);
    for (Item& item : items) {
        item.id = in.u32();
        std::memcpy(item.layers, in.skip(sizeof item.layers), sizeof item.layers);
    }

    n = in.u32();
    if (!in.ok() || n > in.left() / 4) return fail("truncated virtual texture list");
    for (uint32_t i = 0; i < n && in.ok(); ++i) virtualTextures.emplace_back(in.string());
    if (!in.ok()) return fail("truncated virtual texture list");
    if (in.left()) return fail("unexpected data at the end");
    return true;
}

namespace {

// The campaign and every level have the game open at the same time: one directory in memory is enough, and it is read once.
// Not if the file is another one by now.
std::shared_ptr<const ResourceArchive> sharedArchive(const std::string& path, std::string& error) {
    struct Known {
        std::weak_ptr<const ResourceArchive> archive;
        uint64_t file = 0, size = 0;
        int64_t written = 0;
    };
    static std::mutex lock;
    static std::map<std::string, Known> all;
    struct stat s {};
    const bool there = ::stat(path.c_str(), &s) == 0;
    const std::lock_guard<std::mutex> hold(lock);
    for (auto it = all.begin(); it != all.end();) it = it->second.archive.expired() ? all.erase(it) : std::next(it);
    if (const auto it = all.find(path); there && it != all.end() && it->second.file == uint64_t(s.st_ino) && it->second.size == uint64_t(s.st_size) && it->second.written == int64_t(s.st_mtime))
        if (std::shared_ptr<const ResourceArchive> a = it->second.archive.lock()) return a;
    auto a = std::make_shared<ResourceArchive>();
    if (!a->open(path, error)) return nullptr;
    if (there) all[path] = {a, uint64_t(s.st_ino), uint64_t(s.st_size), int64_t(s.st_mtime)};
    return a;
}

}  // namespace

bool GameData::open(const std::string& root, Mode mode, std::string& error) {
    namespace fs = std::filesystem;
    archives_.clear();
    streams_.clear();
    modeRoot_ = mode == Mode::Multiplayer ? root + "/mp" : root;
    const std::string base = realPath(modeRoot_, "base");

    std::shared_ptr<const ResourceArchive> archive = sharedArchive(realPath(base, "gameresources.resources"), error);
    if (!archive) return false;
    archives_.push_back(std::move(archive));

    std::error_code ec;
    textureFolders_.clear();
    for (fs::directory_iterator it(realPath(root, "dlc"), ec), end; !ec && it != end; it.increment(ec))
        textureFolders_.push_back(realPath(it->path().string(), "virtualtextures"));
    std::sort(textureFolders_.begin(), textureFolders_.end());
    textureFolders_.insert(textureFolders_.begin(), realPath(modeRoot_, "virtualtextures"));
    oddNames_.clear();
    for (const std::string& folder : textureFolders_) {
        ec.clear();
        for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec))
            if (const std::string name = it->path().filename().string(), lower = normalized(name); lower != name) oddNames_[folder + "/" + lower] = it->path().string();
    }

    std::vector<std::string> patches;
    ec.clear();
    for (fs::directory_iterator it(base, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string name = it->path().filename().string();
        const std::string lower = normalized(name);
        const auto endsWith = [&](std::string_view s) {
            return lower.size() > s.size() && lower.compare(lower.size() - s.size(), s.size(), s) == 0;
        };
        if (lower.rfind("gameresources_", 0) == 0 && endsWith(".patch")) patches.push_back(it->path().string());
        std::string language;
        if (lower == "streamed.resources") {
            // the language-neutral file
        } else if (endsWith(".streamed")) {
            language = lower.substr(0, lower.size() - 9);
        } else {
            continue;
        }
        auto stream = std::make_unique<RandomAccessFile>();
        std::string ignored;
        if (stream->open(it->path().string(), ignored)) streams_[language] = std::move(stream);
    }
    // Patches are numbered (gameresources_sp_01.patch), so name order is release order.
    std::sort(patches.begin(), patches.end());
    for (const std::string& path : patches) {
        archive = sharedArchive(path, error);
        if (!archive) {
            archives_.clear();
            return false;
        }
        archives_.push_back(std::move(archive));
    }
    preferLanguage("english");
    return true;
}

std::vector<std::string> GameData::languages() const {
    std::vector<std::string> out;
    for (const auto& [language, file] : streams_)
        if (!language.empty()) out.push_back(language);
    std::sort(out.begin(), out.end());
    return out;
}

void GameData::preferLanguage(const std::string& language) {
    const std::vector<std::string> there = languages();
    const auto has = [&](const std::string& l) { return std::find(there.begin(), there.end(), l) != there.end(); };
    language_ = has(language) ? language : has("english") || there.empty() ? "english" : there.front();
}

void GameData::readStrings(const std::function<void(std::string_view text)>& each) const {
    std::vector<uint8_t> bytes;
    std::string ignored;
    const auto read = [&](const std::string& language) {
        if (readFile("strings/" + language + ".lang", bytes, ignored)) each({reinterpret_cast<const char*>(bytes.data()), bytes.size()});
    };
    read("english");
    if (language_ != "english") read(language_);
}

GameData::Hit GameData::findFile(std::string_view file) const {
    for (auto it = archives_.rbegin(); it != archives_.rend(); ++it)
        if (const ResourceEntry* e = (*it)->findFile(file)) return {it->get(), e};
    return {};
}

GameData::Hit GameData::find(std::string_view type, std::string_view name) const {
    for (auto it = archives_.rbegin(); it != archives_.rend(); ++it)
        if (const ResourceEntry* e = (*it)->find(type, name)) return {it->get(), e};
    return {};
}

bool GameData::read(const Hit& hit, std::vector<uint8_t>& out, std::string& error) const {
    if (!hit) {
        out.clear();
        error = "no such resource";
        return false;
    }
    return hit.archive->read(*hit.entry, out, error);
}

bool GameData::readFile(std::string_view file, std::vector<uint8_t>& out, std::string& error) const {
    const Hit hit = findFile(file);
    if (hit) return read(hit, out, error);
    out.clear();
    error = std::string(file) + ": not in the archives";
    return false;
}

bool GameData::loadMapResources(std::string_view map, MapResources& list, std::vector<std::vector<Hit>>& hits,
                                std::string& error) const {
    hits.clear();
    if (archives_.empty()) {
        error = "game data is not open";
        return false;
    }
    const ResourceArchive& base = *archives_[0];
    const std::string suffix = "/" + normalized(map) + ".mapresources";
    for (const ResourceEntry& e : base.entries()) {
        if (e.file.size() < suffix.size() || e.file.substr(e.file.size() - suffix.size()) != suffix) continue;
        std::vector<uint8_t> bytes;
        if (!base.read(e, bytes, error) || !list.parse(bytes.data(), bytes.size(), error)) return false;
        hits.resize(list.items.size());
        for (size_t i = 0; i < list.items.size(); ++i) {
            const auto range = base.findId(list.items[i].id);
            if (range.first == range.second) {
                error = std::string(e.file) + ": unknown resource id";
                return false;
            }
            for (const ResourceEntry* r = range.first; r != range.second; ++r) {
                // Entries without a file have only a name; the others can be replaced one by one.
                const Hit newest = r->file.empty() ? find(r->type, r->name) : findFile(r->file);
                hits[i].push_back(newest && newest.archive != &base ? newest : Hit{&base, r});
            }
        }
        return true;
    }
    error = std::string(map) + ": no such map";
    return false;
}

bool GameData::readStream(const ResourceEntry& entry, std::string_view language, std::vector<uint8_t>& out,
                          std::string& error) const {
    out.clear();
    if (entry.type != "sample") {
        error = std::string(entry.name) + ": only samples have stream data";
        return false;
    }
    for (uint32_t i = 0; i < entry.pieceCount; ++i) {
        const StreamPiece piece = entry.piece(i);
        if (!piece.language.empty() && piece.language != language) continue;
        const auto it = streams_.find(std::string(piece.language));
        if (it == streams_.end()) {
            error = "missing stream file for " +
                    (piece.language.empty() ? std::string("streamed.resources") : std::string(piece.language));
            return false;
        }
        if (uint64_t(piece.offset) + piece.size > it->second->size()) {
            error = std::string(entry.name) + ": stream data is outside the file (incomplete copy?)";
            return false;
        }
        out.resize(piece.size);
        if (it->second->readAt(piece.offset, out.data(), out.size(), error)) return true;
        out.clear();
        return false;
    }
    error = std::string(entry.name) + ": no stream data for " + std::string(language);
    return false;
}

std::string GameData::virtualTexturePath(std::string_view name, std::string_view extension) const {
    const std::string file = "/" + normalized(name) + std::string(extension);
    for (const std::string& folder : textureFolders_) {
        std::error_code ec;
        if (std::filesystem::is_regular_file(folder + file, ec)) return folder + file;
        if (const auto odd = oddNames_.find(folder + file); odd != oddNames_.end()) return odd->second;
    }
    // A small extract with what is needed most, where there is no room for the whole; see rage_pages.
    const std::string small = "/" + normalized(name) + "_small" + std::string(extension);
    for (const std::string& folder : textureFolders_) {
        std::error_code ec;
        if (std::filesystem::is_regular_file(folder + small, ec)) return folder + small;
    }
    return modeRoot_ + "/virtualtextures" + file;
}

}  // namespace rage
