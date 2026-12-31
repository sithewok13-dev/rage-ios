// Draws a rage::Scene with Metal. Objective-C++ (ARC).
#pragma once
#import <MetalKit/MetalKit.h>

#include <array>
#include <atomic>
#include <condition_variable>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "ShaderTypes.h"
#include "engine/render/draw_list.h"
#include "engine/render/effects.h"
#include "engine/render/occlusion.h"
#include "engine/render/frame_times.h"
#include "engine/render/glare.h"
#include "engine/render/look.h"
#include "engine/render/thrown.h"
#include "engine/render/page_streamer.h"
#include "engine/render/screen.h"
#include "engine/scene/light_field.h"

struct FrameCamera {
    rage::Mat4 view;
    rage::Vec3 eye;
    float fovY = rage::radians(65);
    float nearPlane = 0.05f;
    float time = 0;  // seconds, for water and changes of light
};

// The small picture that tells which pages of the virtual textures are in view.
struct PageFeedback {
    id<MTLTexture> pages, depth;
    id<MTLBuffer> result;
    NSUInteger width = 0, height = 0;
    std::atomic<int> state{0};  // 0 idle, 1 being drawn, 2 ready to read
    size_t wanted = 0;          // pages that the last one asked for
};

// A scene living on the GPU. Independent of the rage::Scene it was made from.
struct GpuScene {
    // How many there are, with those that only frames under way hold. The first member, so it goes last.
    static int there() { return Counted::all; }
    struct Counted {
        static inline std::atomic<int> all{0};
        Counted() { ++all; }
        ~Counted() { --all; }
        Counted(const Counted&) = delete;
        Counted& operator=(const Counted&) = delete;
    } counted;
    struct Range {
        uint32_t buffer = 0;
        NSUInteger vertexOffset = 0, indexOffset = 0, skinOffset = 0;
        MTLIndexType indexType = MTLIndexTypeUInt32;
    };
    rage::DrawList draws;
    std::vector<InstanceUniforms> instances;  // one per draw item
    std::vector<Range> meshes;
    std::vector<rage::Material> materials;
    std::vector<id<MTLBuffer>> buffers;
    std::vector<id<MTLTexture>> textures;
    struct Film {
        id<MTLTexture> before;  // what the level has there without a film
        id<MTLTexture> copies[4];  // one more than there are frames under way
        int next = 0;
        uint64_t stamp = 0;
        bool shown = false;
    };
    std::map<uint32_t, Film> films;  // by texture; see DynamicFrame::pictures
    rage::Environment environment;
    std::shared_ptr<const rage::LightField> light;
    std::vector<rage::ThrownLight> thrown;
    rage::DynamicDraws dynamic;
    rage::Occluders walls;
    rage::LookBlend look;

    // Virtual textures. Null without any. Used on the main thread once upload() is done.
    std::unique_ptr<rage::PageStreamer> streamer;
    std::vector<id<MTLTexture>> pagePools, pageTables;  // by pool; by virtual texture
    std::vector<id<MTLTexture>> shinePools;  // by pool, the second texture; nil if it has none or there was no memory
    std::vector<id<MTLTexture>> around;      // by Environment::around; nil likewise
    std::shared_ptr<PageFeedback> feedback;
    uint32_t frame = 0, turn = 0;  // turn: for feedbackOffset(), goes on only when one is drawn
    size_t bytes = 0;  // of graphics memory
    // The GPU did not do what filled the pages, for example because the app was just leaving the screen. They are read
    // again with the next frame. Set by completion handlers.
    std::atomic<bool> pagesLost{false};
    std::map<std::array<uint32_t, 4>, std::array<uint8_t, 8>> handed;  // in the simulator only: how each page began, by pool, layer and tile
    uint32_t poolWait = 0;  // frames since a pool without a texture was tried again
};

struct FrameStats {
    size_t drawsVisible = 0, drawsTotal = 0, drawCalls = 0, triangles = 0;
    double gpuMs = 0;  // of a recent frame
    size_t pagesLoaded = 0, pagesWaiting = 0;  // of virtual textures
    size_t pagesMissing = 0;                   // of those waiting, in view
    bool pagesAtRest = false;                  // PageStreamer::Stats::atRest
    float sharpness = 1;                       // PageStreamer::Stats::sharpness
    size_t sceneBytes = 0;                     // graphics memory of the scene
    size_t poolBytes = 0;                      // of that, for pages
    size_t sprites = 0;
    size_t behindWalls = 0;                    // draws that were left out
    bool glare = false, thrown = false, reflections = false;        // what the quality allows: see RenderQuality
};

class MetalRenderer {
public:
    static constexpr MTLPixelFormat kColorFormat = MTLPixelFormatBGRA8Unorm;  // colours are encoded already: look.h
    static constexpr MTLPixelFormat kDepthFormat = MTLPixelFormatDepth32Float;
    static constexpr MTLPixelFormat kBehindFormat = MTLPixelFormatR16Float;  // see ScenePixel in Shaders.metal
    static constexpr NSUInteger kSamples = 4;

    // What fades in front of something needs its distance. A GPU of a phone reads that while it draws, in one pass.
    // Where that does not work, the frame is drawn in two passes, which needs more memory and time.
    enum class Passes {
        Try,       // one, if a small trial and then the first frame go well
        Two,
        TestFail,  // for the simulator check: pretends that the first frame in one pass failed
        TestLate,  // the same for a later one
    };

    // Returns null and sets `error` if the device or shaders are unusable.
    static std::unique_ptr<MetalRenderer> create(id<MTLDevice> device, Passes passes, std::string& error);

    // Main thread; from the next frame on. Without `two` it is one pass again, unless that has failed.
    // Of all frames since the last call.
    rage::FrameTimes::Result takeGpuTimes() { return shared_->gpuTimes.take(); }
    // The processor's time for finding what walls hide, of the frames where that was done.
    rage::FrameTimes::Result takeWallTimes() { return wallTimes_.take(); }
    void skipBehindWalls(bool skip) { skipBehindWalls_ = skip; }
    // How long the last draw() waited for the GPU and the display.
    double waitedMs() const { return waitedMs_; }
    void useTwoPasses(bool two) { twoPasses_ = two || !onePassFailure_.empty(); }
    bool twoPasses() const { return twoPasses_; }
    // Why one pass does not work here; empty as long as it does or nobody has tried.
    const std::string& onePassFailure() const { return onePassFailure_; }
    bool onePassProven() const { return shared_->onePassWorked; }
    // What went wrong in one pass after that, if anything: this renderer goes on, the next had better use two.
    std::string onePassLateError() const;

    // Safe to call on a background thread while frames are being drawn. The scene must validate().
    std::shared_ptr<GpuScene> upload(const rage::Scene& scene, std::string& error);
    // The same, but frees vertices, indices and texture data piece by piece as they are copied, so that
    // a level is never in memory twice. All else in the scene stays, including names and submeshes.
    // `progress`: told on this thread how far it is, 0 to 1.
    std::shared_ptr<GpuScene> uploadAndRelease(rage::Scene& scene, std::string& error, const std::function<void(float)>& progress = {});

    // Main thread. `scene` may be null, which just clears the view. `dynamic` is what moves; it is only read
    // during the call. Pages of virtual textures are loaded in the background as the camera moves.
    void draw(MTKView* view, const std::shared_ptr<GpuScene>& scene, const FrameCamera& camera,
              const rage::DynamicFrame* dynamic = nullptr);
    // Renders off screen and waits; returns top-to-bottom BGRA rows (sRGB). Empty on failure.
    std::vector<uint8_t> capture(const std::shared_ptr<GpuScene>& scene, const FrameCamera& camera,
                                 NSUInteger width, NSUInteger height, const rage::DynamicFrame* dynamic = nullptr);

    // Main thread. Makes do with at most `bytes` for the pages of virtual textures. With `keep`, what is loaded and
    // still fits stays, but for a moment old and new textures exist together. False if nothing could be freed, which
    // is always so in the background: it takes the GPU.
    bool shrinkPages(const std::shared_ptr<GpuScene>& scene, size_t bytes, bool keep);
    // Main thread. The way back, up to `bytes`: for a moment old and new textures exist together. False if nothing
    // changes, as for want of memory, while the streamer makes a plan, or in the background. `done` is told on another
    // thread how long the GPU took to copy, in ms.
    bool growPages(const std::shared_ptr<GpuScene>& scene, size_t bytes, void (^done)(double gpuMs));

    // Main thread. iOS refuses GPU work of apps in the background, so uploads wait until this is over.
    void setInBackground(bool background);

    // RenderQuality::focus counts from then on. False if it cannot be done here, which changes nothing. What it
    // makes has never been seen to draw: see FocusTerms.
    bool prepareFocus();
    void setQuality(const rage::RenderQuality& q) { quality_ = q; }  // main thread; from the next frame on

    const FrameStats& stats() const { return stats_; }
    std::string lastGpuError();
    // Only the simulator knows: what became of two pages on their way to the GPU, for its test. Waits for it.
    std::string lookAtPages(const std::shared_ptr<GpuScene>& scene);
    bool nativeBC() const { return nativeBC_; }
    // For LoadOptions::blockFormats. Other formats still work: they are expanded to RGBA8.
    rage::BlockFormats blockFormats() const {
        return nativeBC_ ? rage::BlockFormats::BC : nativeETC_ ? rage::BlockFormats::ETC2 : rage::BlockFormats::None;
    }

private:
    static constexpr int kFramesInFlight = 3;
    struct FrameSlot {
        id<MTLBuffer> uniforms, instances, joints, pages, sprites;
    };
    struct Pass;  // state of the render encoder

    std::shared_ptr<GpuScene> upload(const rage::Scene& scene, rage::Scene* release, std::string& error, const std::function<void(float)>& progress);
    // Runs what `encode` puts into an encoder on the upload queue, and waits for it. It may be called again if the
    // app went to the background meanwhile. Returns the error, or nil.
    NSError* runUpload(const std::function<void(id<MTLBlitCommandEncoder>)>& encode);
    id<MTLTexture> makePool(const rage::PagePool& pool);
    id<MTLTexture> makeShinePool(const rage::PagePool& pool);
    void uploadAround(GpuScene& scene);
    bool fillPools(GpuScene& scene);
    bool createPages(const rage::Scene& scene, GpuScene& g, std::string& error, const std::function<void(float)>& progress);
    // Call in this order, all with the same slot.
    void showPictures(GpuScene& scene, const rage::DynamicFrame* dynamic);
    void prepare(GpuScene& scene, const FrameCamera& camera, const rage::DynamicFrame* dynamic, NSUInteger width,
                 NSUInteger height, FrameSlot& slot);
    void streamPages(id<MTLCommandBuffer> cmd, GpuScene& scene, const rage::DynamicFrame* dynamic, NSUInteger height,
                     float fovY, FrameSlot& slot);
    void encodeFeedback(id<MTLCommandBuffer> cmd, GpuScene& scene, NSUInteger width, NSUInteger height, FrameSlot& slot);
    // Has a compute function read out of two textures into two colours. False if that does not work.
    bool readBack(NSString* function, id<MTLTexture> first, id<MTLTexture> second, simd_uint4 at, simd_float4 out[2]);
    bool firstBlock(id<MTLTexture> from, NSUInteger layer, NSUInteger x, NSUInteger y, uint8_t out[16]);
    void tryETC2();  // on a GPU without BC
    std::string tryOnePass(id<MTLLibrary> lib);  // what is wrong with it, if anything
    void checkFirstFrame();
    // Everything that is to be seen, in one pass or in two.
    void encodeScene(id<MTLCommandBuffer> cmd, MTLRenderPassDescriptor* target, const GpuScene& scene, const rage::DynamicFrame* dynamic,
                     NSUInteger width, NSUInteger height, FrameSlot& slot);
    void copyPages(id<MTLBlitCommandEncoder> blit, GpuScene& scene, const std::vector<rage::PageStreamer::Upload>& uploads,
                   id<MTLBuffer> staging);
    bool copyTables(id<MTLBlitCommandEncoder> blit, GpuScene& scene,  // false without memory
                    const std::vector<rage::PageStreamer::TableChange>& changes);
    void attachBehind(MTLRenderPassDescriptor* pass, NSUInteger width, NSUInteger height);
    // Lets the pass draw into a texture instead, if there is something to do on the way to the screen. Returns where
    // that goes with encodeScreen(); nil: the pass draws to the screen itself.
    id<MTLTexture> takeAside(MTLRenderPassDescriptor* pass, const rage::DynamicFrame* dynamic, NSUInteger width, NSUInteger height);
    bool glareInView(const GpuScene& scene) const;
    void encodeGlare(id<MTLCommandBuffer> cmd);  // from aside_ into glare_[0]; without memory glareStrength_ becomes 0
    void encodeScreen(id<MTLCommandBuffer> cmd, id<MTLTexture> target, const GpuScene& scene, const rage::ScreenEffects& effects);
    void finish(id<MTLCommandBuffer> cmd, const std::shared_ptr<GpuScene>& scene);
    id<MTLTexture> uploadTexture(const rage::Texture& t, id<MTLBlitCommandEncoder> blit, id<MTLBuffer> staging,
                                 NSUInteger& offset);
    NSUInteger stagingSize(const rage::Texture& t) const;
    bool uploadsNatively(rage::TextureFormat f) const {
        return rage::isSupported(f, rage::BlockFormats::BC) ? f == rage::TextureFormat::RGBA8 || nativeBC_ : nativeETC_;
    }

    id<MTLDevice> device_;
    id<MTLCommandQueue> queue_, uploadQueue_;
    id<MTLRenderPipelineState> pipelines_[3][2][2];  // by AlphaMode, virtual texture, skin
    id<MTLRenderPipelineState> reflectPipelines_[2][2];  // Opaque and Mask, skinned; all nil: nothing reflects
    id<MTLRenderPipelineState> woundPipelines_[2][2];     // Opaque and Mask, reflecting; all nil: no wounds show
    id<MTLTexture> around_, aroundBefore_;            // what is reflected in this frame; nil: nothing
    id<MTLRenderPipelineState> softEdgePipeline_;    // Material::softEdge; nil: cut hard
    id<MTLRenderPipelineState> feedbackPipeline_, spritePipeline_, filterPipeline_, filteredBlackPipeline_, waterPipeline_, tintPipelines_[2];  // the last by skin
    id<MTLRenderPipelineState> mirrorPipelines_[2];  // Material::mirror, by skin; nil: glass reflects nothing
    id<MTLRenderPipelineState> fadePipelines_[2], glowPipelines_[2];  // for one pass, for two
    id<MTLRenderPipelineState> thrownPipelines_[2];  // the same; without them such lights are not drawn
    std::vector<rage::ThrownDraw> thrown_;  // in this frame
    id<MTLDepthStencilState> depthWrite_, depthTest_, depthBefore_;
    id<MTLSamplerState> sampler_, pageSampler_;
    id<MTLTexture> white_, effects_, behind_;
    id<MTLTexture> nothingAround_;  // bound where the shader wants one and there is none; never read
    id<MTLTexture> spare_, color_, depth_;  // only for two passes
    // For ScreenEffects. Without them, or once they failed, everything else is drawn all the same.
    id<MTLRenderPipelineState> screenPipeline_, screenPicturePipeline_;
    // For the glare around what shines, which needs the two above. Without them there is none.
    id<MTLRenderPipelineState> shinePipelines_[2][2], shineSpritePipeline_, glarePipeline_, glareBlurPipeline_;  // the first by virtual texture, skin
    id<MTLTexture> glare_[2];
    id<MTLRenderPipelineState> focusPipeline_;  // nil but after prepareFocus()
    id<MTLTexture> depthAside_;                 // while there is a focus: the depth of aside_
    rage::FocusTerms focus_;                    // in this frame
    float nearPlane_ = 1;                       // the same
    float time_ = 0;
    float glareStrength_ = 0;         // in this frame; 0: nothing that shines is in view
    float shares_[4] = {0, 1, 1, 1};  // glareShare(), by Glare
    id<MTLTexture> aside_;
    uint32_t asideUnused_ = 0;  // frames
    bool screenUsed_ = false;   // in this frame
    bool twoPasses_ = false, testFail_ = false, testLate_ = false;
    std::string onePassFailure_;
    dispatch_semaphore_t inFlight_;
    FrameSlot slots_[kFramesInFlight];
    int slot_ = 0;
    bool nativeBC_ = false, nativeETC_ = false;
    std::string triedETC2_;
    // Filled by prepare().
    rage::VisibleSet visible_;
    std::vector<rage::BlendedDraw> blended_;
    rage::SpriteQuads sprites_;
    rage::Mat4 viewProjection_;
    rage::Vec3 eye_, clear_;
    rage::RenderQuality quality_;
    std::vector<rage::PageStreamer::Upload> uploads_;
    std::vector<rage::PageStreamer::TableChange> tableChanges_;
    FrameStats stats_;
    std::mutex backgroundLock_;
    std::condition_variable foreground_;
    bool background_ = false;
    // Completion handlers may outlive the renderer, so what they touch is shared.
    struct Shared {
        std::atomic<double> gpuMs{0};
        rage::FrameTimes gpuTimes;
        std::mutex lock;
        std::string error;
        std::atomic<bool> onePassWorked{false}, onePassFailed{false}, onePassLate{false};
        std::string onePassError;  // for either
        std::atomic<bool> screenWorked{false}, screenFailed{false};
    };
    std::shared_ptr<Shared> shared_ = std::make_shared<Shared>();
    double waitedMs_ = 0;
    rage::FrameTimes wallTimes_;
    bool skipBehindWalls_ = true;
};
