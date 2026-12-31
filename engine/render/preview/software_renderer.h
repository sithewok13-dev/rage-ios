// CPU renderer for checking scenes without a GPU. Follows the same shading rules as the app:
// shading in screen space (engine/render/look.h), reversed depth, back-face culling, trilinear repeat sampling.
#pragma once
#include <memory>
#include <map>
#include <vector>

#include "engine/render/draw_list.h"
#include "engine/render/look.h"
#include "engine/render/occlusion.h"
#include "engine/render/page_streamer.h"

namespace rage {

struct Image {
    uint32_t width = 0, height = 0;
    std::vector<uint8_t> rgba;  // sRGB, rows top to bottom
    const uint8_t* pixel(uint32_t x, uint32_t y) const { return &rgba[(size_t(y) * width + x) * 4]; }
};

enum class ViewMode { Shaded, Albedo, Normals, Uv, Triangles };

struct RenderParams {
    uint32_t width = 1280, height = 720;
    uint32_t supersample = 1;  // N x N samples per pixel
    Mat4 view;
    Vec3 eye;
    float fovY = radians(65);
    float nearPlane = 0.05f;
    ViewMode mode = ViewMode::Shaded;
    bool cullBackFaces = true;
    unsigned threads = 0;  // 0: one per core
    const DynamicFrame* dynamic = nullptr;
    std::map<uint32_t, std::shared_ptr<const void>>* decoded = nullptr;  // keeps the textures of this scene for the next picture
    float minSize = kMinDrawSize;
    const Vec3* chosenFrom = nullptr;  // from where the shapes for the distance are chosen; null: the eye
    Occluders* walls = nullptr;  // built for the scene; null: what they hide is drawn too
    float time = 0;  // seconds, for water
    const Look* look = nullptr;  // null: the one of the place where the eye is
    RenderQuality quality;
};

// The scene's virtual textures as a renderer has them: only as many pages as the pool holds.
class SoftwarePages {
public:
    explicit SoftwarePages(const Scene& scene, unsigned threads = 3);
    ~SoftwarePages();
    // Moves to a view and copies pages in: at most `most`, or everything that the view asks for.
    void update(const PageStreamer::View& view, const std::vector<PagePlan::Dynamic>& dynamic = {}, size_t most = SIZE_MAX);
    void addFeedback(std::vector<PageStreamer::Seen>* copy = nullptr);  // reports the pages that sample() wanted since the last call
    // Derivatives per pixel. `shine`: of the second picture, if there is one.
    Vec4 sample(const Material& m, Vec2 uv, Vec2 dx, Vec2 dy, Vec4* shine = nullptr) const;
    PageStreamer& streamer() { return streamer_; }

    // How much coarser the pages are than in `whole`, where all have come: of the pixels that sample() was asked for since the
    // last call, how many looked at one, how many by one level or more, and by two or more. A small picture can stand for one
    // `scale` times as fine. For one drawing at a time.
    struct Late {
        size_t pixels = 0, some = 0, much = 0;
    };
    void compareWith(const SoftwarePages* whole, float scale) { whole_ = whole, scale_ = scale; }
    Late late();

private:
    struct Tile;
    struct Wishes;
    PageStreamer streamer_;
    std::vector<std::vector<std::unique_ptr<Tile>>> tiles_;  // by pool and slot
    std::unique_ptr<Wishes> wishes_;
    const SoftwarePages* whole_ = nullptr;
    float scale_ = 1;
};
PageStreamer::View streamingView(const RenderParams& params);

struct RenderStats {
    size_t drawsVisible = 0, drawsTotal = 0, trianglesDrawn = 0;
    size_t drawCalls = 0, trianglesSubmitted = 0;  // as the app counts them, with instancing
    size_t sprites = 0;
    double wallsMs = 0;  // for RenderParams::walls
    float covered = 0, blended = 0;  // pixels shaded that hide or that blend with what is behind, in pictures full
};

// The scene must validate(). Without `pages` the virtual textures are read for this picture alone.
Image renderSoftware(const Scene& scene, const RenderParams& params, RenderStats* stats = nullptr,
                     const SoftwarePages* pages = nullptr);
bool writePng(const std::string& path, const Image& image);

}  // namespace rage
