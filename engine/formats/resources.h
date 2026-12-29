// Read access to the game's resource archives (.resources and .patch) and to the raw audio
// streams next to them. Files are read with pread: only the directory stays in memory.
//
// Quick start:
//   rage::GameData game;
//   std::string error;
//   if (!game.open(gameRoot, rage::GameData::Mode::SinglePlayer, error)) ...
//   std::vector<uint8_t> bytes;
//   game.readFile("maps/game/wasteland1/well.entities", bytes, error);
//
// After open, all const members may be called from several threads at once.
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace rage {

// A read-only file opened for positioned reads.
class RandomAccessFile {
public:
    RandomAccessFile() = default;
    ~RandomAccessFile();
    RandomAccessFile(const RandomAccessFile&) = delete;
    RandomAccessFile& operator=(const RandomAccessFile&) = delete;

    bool open(const std::string& path, std::string& error);
    bool isOpen() const { return fd_ >= 0; }
    uint64_t size() const { return size_; }
    // Reads exactly n bytes or fails.
    bool readAt(uint64_t offset, void* dst, size_t n, std::string& error) const;

private:
    int fd_ = -1;
    uint64_t size_ = 0;
};

// Points at sound data outside the archive. An empty language means streamed.resources, any
// other means <language>.streamed. Only entries of type "sample" have pieces that are file ranges.
struct StreamPiece {
    std::string_view language;
    uint32_t offset = 0;
    uint32_t size = 0;
};

struct ResourceEntry {
    static constexpr uint32_t kNoId = 0xffffffffu;

    uint32_t id = 0;            // see MapResources; entries of one resource share an id
    std::string_view type;      // "model", "material", "file", ...
    std::string_view name;      // the name other resources use
    std::string_view file;      // path of the stored file, empty when nothing is stored
    uint32_t offset = 0;
    uint32_t size = 0;          // unpacked
    uint32_t packedSize = 0;    // equal to size when stored unpacked
    uint32_t pieceCount = 0;
    const uint8_t* pieceData = nullptr;

    StreamPiece piece(uint32_t index) const;  // index < pieceCount
};

// One .resources or .patch file. Both have the same format.
class ResourceArchive {
public:
    bool open(const std::string& path, std::string& error);

    const std::string& path() const { return path_; }
    const std::vector<ResourceEntry>& entries() const { return entries_; }

    // Names are matched ignoring ASCII case and with \ equal to /. Null when absent.
    const ResourceEntry* findFile(std::string_view file) const;
    // The first entry of a resource. Some resources have several, all with the same id.
    const ResourceEntry* find(std::string_view type, std::string_view name) const;
    // Every entry with this id, as [first, last). Empty when there is none.
    std::pair<const ResourceEntry*, const ResourceEntry*> findId(uint32_t id) const;

    // The entry must belong to this archive.
    bool read(const ResourceEntry& entry, std::vector<uint8_t>& out, std::string& error) const;

private:
    std::string path_;
    RandomAccessFile file_;
    std::vector<uint8_t> directory_;  // the views in entries_ point into this
    std::vector<ResourceEntry> entries_;
    // Open hash tables of 1 + an index into entries_; 0 is free. There are 80,000 entries: maps would take 20 MB.
    std::vector<uint32_t> byFile_, byName_;
    uint32_t sortedById_ = 0;  // entries_[0, sortedById_) have ascending ids
};

// A generated/buildgame/**.mapresources file: what to load for one map, for all maps ("common")
// or at startup ("init").
struct MapResources {
    static constexpr int kMaxLayers = 191;

    struct Item {
        uint32_t id = 0;          // ResourceEntry::id in the archive the list was read from
        uint8_t layers[24] = {};  // bit n is layer n; bit 191 means always loaded

        bool always() const { return (layers[23] & 0x80) != 0; }
        bool usedByLayer(uint32_t layer) const {
            return layer < uint32_t(kMaxLayers) && ((layers[layer / 8] >> (layer % 8)) & 1) != 0;
        }
    };

    std::vector<std::string> layers;
    std::vector<uint32_t> layerRefs;  // indices into layers, probably the ones on at the start
    std::vector<Item> items;
    std::vector<std::string> virtualTextures;  // names of virtualtextures/<name>.pages

    bool parse(const uint8_t* data, size_t size, std::string& error);
};

// The archives of one game mode, with patches laid over the base archive.
class GameData {
public:
    enum class Mode { SinglePlayer, Multiplayer };

    struct Hit {
        const ResourceArchive* archive = nullptr;
        const ResourceEntry* entry = nullptr;
        explicit operator bool() const { return entry != nullptr; }
    };

    // root is the folder that holds base/, mp/ and virtualtextures/. Fails without the base archive;
    // missing stream files only make readStream fail.
    bool open(const std::string& root, Mode mode, std::string& error);

    // archives()[0] is the base archive; later ones override earlier ones.
    const std::vector<std::shared_ptr<const ResourceArchive>>& archives() const { return archives_; }

    Hit findFile(std::string_view file) const;
    Hit find(std::string_view type, std::string_view name) const;
    bool readFile(std::string_view file, std::vector<uint8_t>& out, std::string& error) const;
    bool read(const Hit& hit, std::vector<uint8_t>& out, std::string& error) const;

    // Loads the list for a map from the base archive and resolves each id to the newest version of
    // that resource. A patch's own lists use the numbering of a complete build that was never
    // shipped, so they cannot be resolved. map is a name such as "well", "common" or "init".
    bool loadMapResources(std::string_view map, MapResources& list, std::vector<std::vector<Hit>>& hits,
                          std::string& error) const;

    // The language that people talk, and that the texts are in: "english". Each has a file of voices, and most copies have only
    // one of them; the texts of all are in every copy that was looked at. English if it is there, else the first by name.
    const std::string& language() const { return language_; }
    std::vector<std::string> languages() const;        // those with voices
    void preferLanguage(const std::string& language);  // if there are voices in it; not while others read
    // strings/<language>.lang, and the English one for what that does not have. `each` gets one after the other.
    void readStrings(const std::function<void(std::string_view text)>& each) const;

    // Reads the sound data of a sample entry: the given language, or the language-neutral piece.
    bool readStream(const ResourceEntry& entry, std::string_view language, std::vector<uint8_t>& out,
                    std::string& error) const;

    // Path of <name><extension> (".pages", ".pageLines") in virtualtextures/, or in the same folder
    // of a dlc package when it is not there; else that of <name>_small, an extract, if there is one. The file may not exist at all.
    std::string virtualTexturePath(std::string_view name, std::string_view extension) const;

private:
    std::string modeRoot_;
    std::vector<std::string> textureFolders_;
    std::unordered_map<std::string, std::string> oddNames_;  // of files with large letters in them, by their small ones
    std::vector<std::shared_ptr<const ResourceArchive>> archives_;  // the same ones for all that have this game open
    std::unordered_map<std::string, std::unique_ptr<RandomAccessFile>> streams_;
    std::string language_ = "english";
};

}  // namespace rage
