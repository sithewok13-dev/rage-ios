// Keeps the pages of a Scene's virtual textures that matter for the current viewpoint in a pool of fixed
// size. It knows which pages every piece of geometry uses, where that is in the world and how finely it is
// textured, and so which pages would look blurred at each distance. Pages all around the viewer are kept as far
// as they fit, so turning round needs little or nothing new. Renderers can also report which pages were on screen.
//
// Used by renderers, which own the actual textures:
//   * One pool per page format: an array of square textures of tilesPerSide x tilesPerSide tiles.
//   * One page table per virtual texture: an entry per page and level saying where that page is, or
//     the nearest coarser one that is loaded.
// Each frame call setView(), then take() and copy what it returns before drawing. Reading and decoding happen on
// `threads` threads, choosing on another one. That goes on while the viewer moves, and the others never wait for it:
// they follow the plan before until the new one is there.
#pragma once
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "engine/render/draw_list.h"

namespace rage {

struct PagePool {
    TextureFormat format = TextureFormat::RGBA8;
    bool srgb = true;
    uint32_t pageSize = 0, border = 0, mips = 0;
    uint32_t tilesPerSide = 0, layers = 0;
    bool shines = false;  // there is a second texture, kShinePart times narrower, for VirtualTextureInfo::shines
    TextureFormat shineFormat = TextureFormat::RGBA8;
    uint32_t capacity = 0;  // pages; at most tilesPerSide^2 * layers
    size_t bytes() const;
};

// Page table entries. kNoPage: nothing is loaded there at all.
constexpr uint32_t kNoPage = 0xffffffffu;
struct PageEntry {
    uint32_t x, y, layer, level;  // tile position in the pool, and the level of the page that is there
    static uint32_t pack(uint32_t x, uint32_t y, uint32_t layer, uint32_t level) { return x | y << 8 | layer << 16 | level << 28; }
    static PageEntry unpack(uint32_t e) { return {e & 255, e >> 8 & 255, e >> 16 & 4095, e >> 28}; }
};

// A page of a virtual texture as one number.
struct PageKey {
    static uint64_t pack(uint32_t texture, uint32_t level, uint32_t x, uint32_t y) {
        return uint64_t(texture) << 32 | uint64_t(level) << 28 | y << 14 | x;
    }
    static uint32_t texture(uint64_t k) { return uint32_t(k >> 32); }
    static uint32_t level(uint64_t k) { return uint32_t(k >> 28 & 15); }
    static uint32_t x(uint64_t k) { return uint32_t(k & 0x3fff); }
    static uint32_t y(uint64_t k) { return uint32_t(k >> 14 & 0x3fff); }
    // The next coarser page. Not for the coarsest level.
    static uint64_t parent(uint64_t k) { return pack(texture(k), level(k) + 1, x(k) / 2, y(k) / 2); }
};

// A set of pages; much faster than the library's.
class PageSet {
public:
    explicit PageSet(size_t expected = 0);
    bool insert(uint64_t key);  // false if it was there
    bool has(uint64_t key) const;
    size_t size() const { return size_; }

private:
    static constexpr uint64_t kFree = ~uint64_t(0);
    size_t place(uint64_t key) const;
    std::vector<uint64_t> keys_;  // a power of two of them
    size_t size_ = 0;
};

// Which pages a scene uses, and which of them a view needs.
class PagePlan {
public:
    struct Dynamic {  // a mesh that is drawn as a DynamicInstance
        uint32_t mesh;
        float distance;
    };
    // How much a page is needed: how many screen pixels one texel would cover if the next coarser
    // page were shown instead. Above 1 the page improves the picture. `load` is the same with what is out
    // of view counted for less; it decides when there is not room for everything, and the order of reading.
    struct Page {
        uint64_t key;
        float need, load;
    };

    void build(const Scene& scene);
    // Every page with a need above 1, and all those of the coarsest levels. Each page's parent is there
    // too, with at least twice its values.
    void evaluate(Vec3 eye, const Frustum* frustum, float pixelsPerRadian, const std::vector<Dynamic>& dynamic,
                  std::vector<Page>& out) const;
    size_t pageCount(uint32_t texture) const { return counts_[texture]; }  // pages in all levels that can be used
    size_t bytes() const;

private:
    // Pages are tracked in cells of 4 x 4 at level 0. A cell has a use for each place in the world it shows up.
    struct Use {
        Aabb bounds;
        float density;  // texels per unit of length at level 0
        uint32_t cell;
        uint32_t mask;  // which of the 16 pages, row by row
    };
    struct Cell {  // or a coarser page
        uint32_t parent;  // index, or kNone
        uint16_t x, y;
    };
    struct Range {
        uint32_t first, texture, level;
    };
    std::vector<Cell> cells_;    // finer levels before coarser ones, texture by texture
    std::vector<Range> ranges_;  // of cells_, by first
    std::vector<Use> uses_;      // by cell
    std::vector<std::vector<Use>> meshUses_;  // of meshes without an Instance; bounds unused
    std::vector<size_t> counts_;
    float nearest_ = 1, hidden_ = 0;
};

// To find out which pages are seen a renderer draws a small picture, 1/kFeedbackScale as wide and high. Each of its pixels looks
// at another place in turn, so that every row and every column of the large one is looked at: a page of ground far away may be
// a single row high. Eight of them do for that; after all of the turns every pixel of the large one was looked at. Where, in
// small pixels from the middle.
constexpr uint32_t kFeedbackScale = 8, kFeedbackRows = 8, kFeedbackTurns = kFeedbackRows * 8;
inline Vec2 feedbackOffset(uint32_t turn) {
    constexpr uint8_t kRows[kFeedbackRows] = {0, 4, 2, 6, 1, 5, 3, 7};
    const uint32_t row = kRows[turn % kFeedbackRows], column = (row * 3 + kRows[turn / kFeedbackRows % 8]) % 8;
    return {(float(column) + 0.5f) / 8 - 0.5f, (float(row) + 0.5f) / float(kFeedbackRows) - 0.5f};
}

class PageStreamer {
public:
    // The scene may be released afterwards; the streamer holds on to the sources. Pools take up at
    // most `poolBytes`, less if the scene has fewer pages, but never less than 16 pages each.
    PageStreamer(const Scene& scene, size_t poolBytes, unsigned threads = 2);
    ~PageStreamer();
    PageStreamer(const PageStreamer&) = delete;
    PageStreamer& operator=(const PageStreamer&) = delete;

    struct View {
        Vec3 eye;
        Mat4 viewProjection;
        float pixelsPerRadian = 900;  // screen height in pixels / (2 tan(fovY / 2))
    };
    // Cheap: does nothing unless the view has changed enough. Call from one thread, together with take().
    void setView(const View& view, const std::vector<PagePlan::Dynamic>& dynamic = {});

    // Pages that the picture really used, at the level it wanted. Optional: when the pool is too small for
    // everything around the viewer, these come first, so nothing is wasted on what is behind a wall.
    struct Seen {
        uint32_t texture, level, x, y;
        uint32_t pixels = 1;  // of the small picture that wanted it
        // As the GPU writes it: place and level in one number (as in PageKey), texture + 1 in the other, 0 for no page.
        static Seen unpack(uint32_t page, uint32_t textureAndOne) {
            return {textureAndOne - 1, page >> 28, page & 0x3fff, page >> 14 & 0x3fff};
        }
    };
    // Give it one report per turn of feedbackOffset(), also an empty one. When the view has stood still for all of the turns, what
    // is loaded depends on the view alone and no longer on the way there: see Stats::atRest.
    void addFeedback(const std::vector<Seen>& pages);

    struct Upload {
        uint32_t pool, layer, x, y;  // tile position
        Texture tile, shine;         // as VirtualTextureSource::readPage gave them; the second one may be empty
    };
    struct TableChange {
        uint32_t texture, level, x, y, width, height;  // entries of table() to copy again
    };
    // Up to `most` finished pages, and the table changes that go with them. The pages replace others, so
    // the copies must take effect at the same time as far as drawing is concerned.
    void take(size_t most, std::vector<Upload>& uploads, std::vector<TableChange>& changes);
    // Waits until take() has something, or nothing more is to come: then returns false.
    bool wait();
    // The same for the time before anything is drawn: waits for `least` pages, or all there are, and reads along with this
    // thread and one more meanwhile.
    bool fetch(size_t least);
    // Gives up memory: the pools keep only as many layers as fit into `poolBytes`, at least one each. The pages in
    // the remaining layers stay where they are unless `keep` is false, and what is missing is read again as far as
    // there is room. Before the next take() the textures must be replaced by ones with the layers in pools(), and all
    // tables copied. False if nothing changes. May wait a moment for a plan that is being made.
    // `starts`: before anything was taken, with `keep` false. Then a last layer gets narrower as well, down to 4 x 4 pages, and
    // this is what there was at the start.
    bool shrink(size_t poolBytes, bool keep = true, bool starts = false);
    // The way back, up to what there was at the start. grown(): the pools as they would be with `poolBytes`, in whole layers
    // and never more than that; empty if none would get larger, or while a plan is made: ask again later. So a renderer can
    // first see whether it gets such textures. grow() then takes them. What is there keeps its place and the tables stay
    // as they are; before the next take() the textures must be those of pools(), with the old layers copied.
    std::vector<PagePool> grown(size_t poolBytes) const;
    bool grow(const std::vector<PagePool>& pools);
    // The textures lost what was copied into them: every page is read again. All tables have to be copied.
    void forget();
    // Every entry of every table, for the first copy.
    void allTables(std::vector<TableChange>& changes) const;

    const std::vector<PagePool>& pools() const { return pools_; }
    uint32_t poolOf(uint32_t texture) const { return textures_[texture].pool; }
    const VirtualTextureInfo& info(uint32_t texture) const { return textures_[texture].info; }
    // Row by row, (widthPages >> level) squared entries. Changed only by take().
    const uint32_t* table(uint32_t texture, uint32_t level) const { return textures_[texture].table[level].data(); }

    struct Stats {
        size_t pagesInUse = 0;    // in the scene, all levels
        size_t wanted = 0;        // by the current view, limited to the pool
        size_t loaded = 0;
        size_t waiting = 0;       // of `wanted`, still to be read or taken, also far away and behind the viewer
        size_t missing = 0;       // of those, on screen as far as addFeedback() told, when the plan was made
        bool atRest = false;      // the view stands still, every pixel of it was looked at, and all that is wanted is there
        size_t plans = 0;
        float planMs = 0;         // for the last one
        size_t read = 0, failed = 0;  // since the start
        size_t capacity = 0;
        float sharpness = 1;      // screen pixels per texel that the pool can sustain in view; 1 is full detail
        size_t bookkeepingBytes = 0;
    };
    Stats stats() const;

private:
    struct VirtualTexture {
        std::shared_ptr<VirtualTextureSource> source;
        VirtualTextureInfo info;
        uint32_t pool = 0;
        std::vector<std::vector<uint32_t>> table;
    };
    struct Slots {
        std::vector<uint64_t> page;       // by slot; kNoKey: free
        // Slots to use next, last first; free or no longer wanted when the plan was made. Look before using one.
        std::vector<uint32_t> available;
    };
    static constexpr uint64_t kNoKey = ~uint64_t(0);
    static constexpr size_t kMaxFinished = 64;  // pages being read or waiting for take()

    void read();
    void readNext(std::unique_lock<std::mutex>& lock);
    void choose();
    void plan(std::unique_lock<std::mutex>& lock);
    void setEntry(uint64_t page, uint32_t slot, std::vector<TableChange>& changes);  // kNone: not there
    void fill(VirtualTexture& t, uint32_t level, uint32_t x, uint32_t y, uint32_t entry, uint32_t& finest);
    bool allRead() const { return !planWanted_ && !planning_ && queue_.empty() && busy_.size() == finished_.size(); }
    bool canRead() const { return !queue_.empty() && busy_.size() < kMaxFinished; }
    bool idle() const { return !planWanted_ && !planning_ && queue_.empty() && busy_.empty(); }

    PagePlan plan_;
    std::vector<VirtualTexture> textures_;
    std::vector<PagePool> pools_, first_;  // now, and at the start
    mutable std::mutex mutex_;
    std::condition_variable wake_, planner_, ready_;
    std::unordered_map<uint64_t, uint32_t> slotOf_;  // of the pages that are loaded
    PageSet wanted_, onScreen_, failed_;             // by the last plan, but for the third
    std::unordered_set<uint64_t> busy_;              // being read, or read and not taken yet
    struct Report {
        std::vector<std::pair<uint64_t, uint32_t>> pages;  // and their pixels
        uint32_t still = 0;                                // the how manieth since the view stands still; 0 after all turns
    };
    struct Sighting {
        uint32_t report = 0, pixels = 0;  // of the last one
        uint32_t round = 0, all = 0;      // since when the view stands still, and the pixels of all turns
    };
    std::vector<Report> reports_;                    // from addFeedback(), for the next plan
    std::unordered_map<uint64_t, Sighting> seen_;    // the last report that had it; only for plan()
    uint32_t report_ = 0, round_ = 0;                // likewise
    uint32_t still_ = 0;                             // reports since the view last changed at all, up to kSettled
    bool failedNow_ = false;                         // pages turned out not to be there since that plan was made
    bool settled_ = false;                           // the last plan was made after all of them
    std::vector<uint64_t> evicted_;                  // by take() while a plan is made
    bool crowded_ = false;                           // there was no room for all that was on screen
    uint32_t sinceCrowded_ = 0;                      // reports since then
    std::vector<Slots> slots_;     // by pool
    std::vector<uint64_t> queue_;  // pages to read, most important last; some may have been read since
    struct Finished {
        uint64_t page;
        Texture tile, shine;
    };
    std::deque<Finished> finished_;
    bool stop_ = false, planWanted_ = false, planning_ = false, hurry_ = false;
    View view_, planned_, exact_;  // exact_: as it was last told
    std::vector<PagePlan::Dynamic> dynamic_, plannedDynamic_;
    bool haveView_ = false;
    float moveStep_ = 1;
    Stats stats_;
    std::vector<std::thread> threads_;
};

// The meshes of a frame's visible instances with their distances, for setView().
std::vector<PagePlan::Dynamic> streamedMeshes(const DynamicFrame& frame, const DynamicDraws& draws, Vec3 eye);

}  // namespace rage
