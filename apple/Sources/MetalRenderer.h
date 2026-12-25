// Draws a rage::Scene with Metal. Objective-C++ (ARC).
#pragma once
#import <MetalKit/MetalKit.h>

#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "ShaderTypes.h"
#include "engine/render/draw_list.h"

struct FrameCamera {
    rage::Mat4 view;
    rage::Vec3 eye;
    float fovY = rage::radians(65);
    float nearPlane = 0.05f;
};

// A scene living on the GPU. Independent of the rage::Scene it was made from.
struct GpuScene {
    struct Range {
        uint32_t buffer = 0;
        NSUInteger vertexOffset = 0, indexOffset = 0;
    };
    rage::DrawList draws;
    std::vector<InstanceUniforms> instances;  // one per draw item
    std::vector<Range> meshes;
    std::vector<rage::Material> materials;
    std::vector<id<MTLBuffer>> buffers;
    std::vector<id<MTLTexture>> textures;
    rage::Environment environment;
};

struct FrameStats {
    size_t drawsVisible = 0, drawsTotal = 0, drawCalls = 0, triangles = 0;
    double gpuMs = 0;  // of a recent frame
};

class MetalRenderer {
public:
    static constexpr MTLPixelFormat kColorFormat = MTLPixelFormatBGRA8Unorm_sRGB;
    static constexpr MTLPixelFormat kDepthFormat = MTLPixelFormatDepth32Float;
    static constexpr NSUInteger kSamples = 4;

    // Returns null and sets `error` if the device or shaders are unusable.
    // `forbidBC` expands block-compressed textures even where the GPU can sample them.
    static std::unique_ptr<MetalRenderer> create(id<MTLDevice> device, bool forbidBC, std::string& error);

    // Safe to call on a background thread while frames are being drawn. The scene must validate().
    std::shared_ptr<GpuScene> upload(const rage::Scene& scene, std::string& error);

    // Main thread. `scene` may be null, which just clears the view.
    void draw(MTKView* view, const std::shared_ptr<GpuScene>& scene, const FrameCamera& camera);
    // Renders off screen and waits; returns top-to-bottom BGRA rows (sRGB). Empty on failure.
    std::vector<uint8_t> capture(const std::shared_ptr<GpuScene>& scene, const FrameCamera& camera,
                                 NSUInteger width, NSUInteger height);

    const FrameStats& stats() const { return stats_; }
    std::string lastGpuError();
    bool nativeBC() const { return nativeBC_; }

private:
    static constexpr int kFramesInFlight = 3;
    struct FrameSlot {
        id<MTLBuffer> uniforms, instances;
    };

    void encodeScene(id<MTLRenderCommandEncoder> enc, const GpuScene& scene, const FrameCamera& camera,
                     float aspect, FrameSlot& slot);
    void finish(id<MTLCommandBuffer> cmd, const std::shared_ptr<GpuScene>& scene);
    id<MTLTexture> uploadTexture(const rage::Texture& t, id<MTLBlitCommandEncoder> blit, id<MTLBuffer> staging,
                                 NSUInteger& offset);
    NSUInteger stagingSize(const rage::Texture& t) const;
    bool uploadsNatively(rage::TextureFormat f) const { return f == rage::TextureFormat::RGBA8 || nativeBC_; }

    id<MTLDevice> device_;
    id<MTLCommandQueue> queue_, uploadQueue_;
    id<MTLRenderPipelineState> opaque_, mask_, blend_;
    id<MTLDepthStencilState> depthWrite_, depthTest_;
    id<MTLSamplerState> sampler_;
    id<MTLTexture> white_;
    dispatch_semaphore_t inFlight_;
    FrameSlot slots_[kFramesInFlight];
    int slot_ = 0;
    bool nativeBC_ = false;
    rage::VisibleSet visible_;
    FrameStats stats_;
    // Completion handlers may outlive the renderer, so what they touch is shared.
    struct Shared {
        std::atomic<double> gpuMs{0};
        std::mutex lock;
        std::string error;
    };
    std::shared_ptr<Shared> shared_ = std::make_shared<Shared>();
};
