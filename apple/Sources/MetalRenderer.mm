#import "MetalRenderer.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <thread>
#include <unordered_map>

#include "engine/render/etc2.h"
#include "engine/render/run_log.h"

using namespace rage;

namespace {

// For what is written and read within one pass only: it never leaves the tiles of the GPU.
#if TARGET_OS_SIMULATOR
constexpr MTLStorageMode kOnlyInTiles = MTLStorageModePrivate;
#else
constexpr MTLStorageMode kOnlyInTiles = MTLStorageModeMemoryless;
#endif


constexpr size_t kPagesPerFrame = 48;      // some 0.5 MB; with fewer the readers wait for the picture
constexpr size_t kFirstPages = 1536;       // read before the level is shown
constexpr uint32_t kFeedbackEvery = 6;     // frames
constexpr NSUInteger kUniformStride = 512;
enum { UniformsWorld = 0, UniformsViewModel = 1, UniformsFeedback = 2, UniformsCount = 3 };
static_assert(sizeof(FrameUniforms) <= kUniformStride, "uniform blocks would overlap");

// What the shader reads per vertex: rage::Vertex without the tangent, of which only plants use anything.
struct GpuVertex {
    Vec3 position;
    Vec2 uv;
    int8_t normal[4];
    uint8_t color[4];
};
static_assert(sizeof(GpuVertex) == 28, "must match VertexData in Shaders.metal");

GpuVertex pack(const Vertex& v) {
    GpuVertex g;
    g.position = v.position, g.uv = v.uv;
    auto n = [](float f) { return int8_t(clampf(f, -1, 1) * 127 + (f < 0 ? -0.5f : 0.5f)); };
    g.normal[0] = n(v.normal.x), g.normal[1] = n(v.normal.y), g.normal[2] = n(v.normal.z), g.normal[3] = n(v.tangent.x);
    memcpy(g.color, v.color, 4);
    return g;
}

NSUInteger alignUp(NSUInteger v, NSUInteger a) { return (v + a - 1) / a * a; }

simd_float4 v4(Vec3 v, float w = 0) { return simd_make_float4(v.x, v.y, v.z, w); }
simd_float4 v4(Vec4 v) { return simd_make_float4(v.x, v.y, v.z, v.w); }
simd_float4x4 toSimd(const Mat4& m) {
    simd_float4x4 r;
    memcpy(&r, m.m, sizeof(r));
    return r;
}
// `tint` is encoded for the screen.
InstanceUniforms instanceUniforms(const Mat4& m, Vec4 tint, uint32_t firstJoint, const PlaceLight* light) {
    const NormalMatrix n = normalMatrix(m);
    InstanceUniforms u{};
    const Vec3 sun = light ? light->sun : Vec3{};
    u.model = toSimd(m), u.normal0 = v4(n.c0, sun.x), u.normal1 = v4(n.c1, sun.y), u.normal2 = v4(n.c2, sun.z);
    u.tint = v4(tint), u.firstJoint = firstJoint;
    for (int i = 0; light && i < 6; ++i) u.light[i] = v4(light->cube[i]);
    return u;
}

// Never the sRGB variants: shaders want colours as they are stored.
MTLPixelFormat pixelFormat(TextureFormat f) {
    if (f == TextureFormat::RGBA8) return MTLPixelFormatRGBA8Unorm;
    if (f == TextureFormat::ETC2) return MTLPixelFormatETC2_RGB8;
    if (f == TextureFormat::ETC2A) return MTLPixelFormatEAC_RGBA8;
    if (@available(iOS 16.4, *)) switch (f) {
        case TextureFormat::RGBA8:
        case TextureFormat::ETC2:
        case TextureFormat::ETC2A: break;
        case TextureFormat::BC1: return MTLPixelFormatBC1_RGBA;
        case TextureFormat::BC2: return MTLPixelFormatBC2_RGBA;
        case TextureFormat::BC3: return MTLPixelFormatBC3_RGBA;
        case TextureFormat::BC4: return MTLPixelFormatBC4_RUnorm;
        case TextureFormat::BC5: return MTLPixelFormatBC5_RGUnorm;
    }
    return MTLPixelFormatInvalid;
}

NSUInteger bytesPerRow(const Texture& t, const MipLevel& m) {
    return m.size / (t.format == TextureFormat::RGBA8 ? m.height : (m.height + 3) / 4);
}

// A page into its place, with all its mips. `offset`: of what is free in the staging buffer.
void copyTile(id<MTLBlitCommandEncoder> blit, id<MTLBuffer> staging, NSUInteger& offset, const Texture& tile, uint32_t mips, id<MTLTexture> to,
              NSUInteger layer, NSUInteger x, NSUInteger y) {
    for (uint32_t l = 0; l < mips; ++l) {
        const MipLevel& m = tile.mips[l];
        memcpy(static_cast<uint8_t*>(staging.contents) + offset, tile.data.data() + m.offset, m.size);
        [blit copyFromBuffer:staging
                   sourceOffset:offset
              sourceBytesPerRow:bytesPerRow(tile, m)
            sourceBytesPerImage:m.size
                     sourceSize:MTLSizeMake(m.width, m.height, 1)
                      toTexture:to
               destinationSlice:layer
               destinationLevel:l
              destinationOrigin:MTLOriginMake(x * m.width, y * m.height, 0)];
        offset += alignUp(m.size, 64);
    }
}

std::string hex(const uint8_t bytes[8]) {
    std::string s;
    for (int i = 0; i < 8; ++i) {
        char two[4];
        std::snprintf(two, sizeof(two), "%02x", unsigned(bytes[i]));
        s += two;
    }
    return s;
}

std::string describe(NSError* e, const char* fallback) {
    return e ? std::string(e.localizedDescription.UTF8String) : std::string(fallback);
}

}  // namespace

std::unique_ptr<MetalRenderer> MetalRenderer::create(id<MTLDevice> device, Passes passes, std::string& error) {
    if (!device) {
        error = "Metal is not available on this device.";
        return nullptr;
    }
    auto r = std::make_unique<MetalRenderer>();
    r->device_ = device;
    r->queue_ = [device newCommandQueue];
    r->uploadQueue_ = [device newCommandQueue];
    r->inFlight_ = dispatch_semaphore_create(kFramesInFlight);
    // Older iPhone GPUs cannot sample BC textures but every one can sample ETC2. What a GPU cannot sample
    // is expanded to RGBA8 on upload.
    if (@available(iOS 16.4, *)) r->nativeBC_ = device.supportsBCTextureCompression;
    r->nativeETC_ = [device supportsFamily:MTLGPUFamilyApple2];
    r->tryETC2();

    NSError* e = nil;
    id<MTLLibrary> lib = [device newDefaultLibrary];
    if (!lib) {
        error = "The app's shaders are missing.";
        return nullptr;
    }
    auto function = [&](NSString* name, bool mask, bool isVirtual, bool skinned, bool blend) -> id<MTLFunction> {
        MTLFunctionConstantValues* values = [MTLFunctionConstantValues new];
        [values setConstantValue:&mask type:MTLDataTypeBool atIndex:ConstantMask];
        [values setConstantValue:&isVirtual type:MTLDataTypeBool atIndex:ConstantVirtual];
        [values setConstantValue:&skinned type:MTLDataTypeBool atIndex:ConstantSkinned];
        [values setConstantValue:&blend type:MTLDataTypeBool atIndex:ConstantBlend];
        return [lib newFunctionWithName:name constantValues:values error:&e];
    };
    auto pipeline = [&](AlphaMode mode, bool isVirtual, bool skinned, bool softEdge = false) -> id<MTLRenderPipelineState> {
        MTLRenderPipelineDescriptor* d = [MTLRenderPipelineDescriptor new];
        d.vertexFunction = function(@"sceneVertex", false, false, skinned, false);
        d.fragmentFunction = function(@"sceneFragment", mode == AlphaMode::Mask, isVirtual, false, mode == AlphaMode::Blend);
        if (!d.vertexFunction || !d.fragmentFunction) return nil;
        d.rasterSampleCount = kSamples;
        d.alphaToCoverageEnabled = softEdge;
        d.depthAttachmentPixelFormat = kDepthFormat;
        d.colorAttachments[0].pixelFormat = kColorFormat;
        if (mode == AlphaMode::Blend) {
            d.colorAttachments[0].blendingEnabled = YES;
            d.colorAttachments[0].sourceRGBBlendFactor = MTLBlendFactorOne;  // the shader multiplies
            d.colorAttachments[0].destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
            d.colorAttachments[0].sourceAlphaBlendFactor = MTLBlendFactorOneMinusDestinationAlpha;  // hides what shines behind: glare.h
            d.colorAttachments[0].destinationAlphaBlendFactor = MTLBlendFactorOne;
            d.colorAttachments[1].writeMask = MTLColorWriteMaskNone;
        }
        if (softEdge) {  // its alpha says how much of a pixel is covered, not what shines
            d.colorAttachments[0].blendingEnabled = YES;
            d.colorAttachments[0].sourceAlphaBlendFactor = MTLBlendFactorZero;
            d.colorAttachments[0].destinationAlphaBlendFactor = MTLBlendFactorOne;
        }
        d.colorAttachments[1].pixelFormat = kBehindFormat;
        return [device newRenderPipelineStateWithDescriptor:d error:&e];
    };
    bool built = true;
    for (int mode = 0; mode < 3; ++mode)
        for (int isVirtual = 0; isVirtual < 2; ++isVirtual)
            for (int skinned = 0; skinned < 2; ++skinned) {
                id<MTLRenderPipelineState> p = pipeline(AlphaMode(mode), isVirtual, skinned);
                r->pipelines_[mode][isVirtual][skinned] = p;
                built = built && p;
            }
    r->softEdgePipeline_ = pipeline(AlphaMode::Mask, false, false, true);
    bool reflects = true;
    for (int kind = 0; kind < 4; ++kind) {
        MTLRenderPipelineDescriptor* d = [MTLRenderPipelineDescriptor new];
        d.vertexFunction = function(@"reflectVertex", false, true, kind & 1, false);
        d.fragmentFunction = function(@"reflectFragment", kind & 2, true, false, false);
        reflects = reflects && d.vertexFunction && d.fragmentFunction;
        if (!reflects) break;
        d.rasterSampleCount = kSamples;
        d.depthAttachmentPixelFormat = kDepthFormat;
        d.colorAttachments[0].pixelFormat = kColorFormat;
        d.colorAttachments[1].pixelFormat = kBehindFormat;
        r->reflectPipelines_[kind >> 1][kind & 1] = [device newRenderPipelineStateWithDescriptor:d error:&e];
        reflects = reflects && r->reflectPipelines_[kind >> 1][kind & 1];
    }
    if (!reflects)
        for (auto& of : r->reflectPipelines_) of[0] = of[1] = nil;
    // What glass reflects, added to it.
    for (int skinned = 0; skinned < 2; ++skinned) {
        MTLRenderPipelineDescriptor* d = [MTLRenderPipelineDescriptor new];
        d.vertexFunction = function(@"reflectVertex", false, true, skinned, false);
        d.fragmentFunction = [lib newFunctionWithName:@"mirrorFragment"];
        if (!d.vertexFunction || !d.fragmentFunction) break;
        d.rasterSampleCount = kSamples;
        d.depthAttachmentPixelFormat = kDepthFormat;
        d.colorAttachments[0].pixelFormat = kColorFormat;
        d.colorAttachments[0].blendingEnabled = YES;
        d.colorAttachments[0].sourceRGBBlendFactor = d.colorAttachments[0].destinationRGBBlendFactor = MTLBlendFactorOne;
        d.colorAttachments[0].sourceAlphaBlendFactor = MTLBlendFactorZero, d.colorAttachments[0].destinationAlphaBlendFactor = MTLBlendFactorOne;
        d.colorAttachments[1].pixelFormat = kBehindFormat;
        d.colorAttachments[1].writeMask = MTLColorWriteMaskNone;
        r->mirrorPipelines_[skinned] = [device newRenderPipelineStateWithDescriptor:d error:&e];
    }
    e = nil;
    // Where somebody was hurt.
    bool wounds = true;
    for (int kind = 0; wounds && kind < 4; ++kind) {
        const bool mask = kind & 2, shines = kind & 1, yes = true;
        MTLFunctionConstantValues* values = [MTLFunctionConstantValues new];
        [values setConstantValue:&mask type:MTLDataTypeBool atIndex:ConstantMask];
        [values setConstantValue:&yes type:MTLDataTypeBool atIndex:ConstantVirtual];
        [values setConstantValue:&yes type:MTLDataTypeBool atIndex:ConstantSkinned];
        [values setConstantValue:&shines type:MTLDataTypeBool atIndex:ConstantReflects];
        MTLRenderPipelineDescriptor* d = [MTLRenderPipelineDescriptor new];
        d.vertexFunction = [lib newFunctionWithName:@"woundVertex" constantValues:values error:&e];
        d.fragmentFunction = [lib newFunctionWithName:@"woundFragment" constantValues:values error:&e];
        d.rasterSampleCount = kSamples;
        d.depthAttachmentPixelFormat = kDepthFormat;
        d.colorAttachments[0].pixelFormat = kColorFormat;
        d.colorAttachments[1].pixelFormat = kBehindFormat;
        if (d.vertexFunction && d.fragmentFunction) r->woundPipelines_[kind >> 1][kind & 1] = [device newRenderPipelineStateWithDescriptor:d error:&e];
        wounds = r->woundPipelines_[kind >> 1][kind & 1];
    }
    if (!wounds) {
        NSLog(@"RAGE: wounds cannot be shown: %@", e.localizedDescription);
        for (auto& of : r->woundPipelines_) of[0] = of[1] = nil;
    }
    e = nil;
    // Sprites, water and what fades.
    auto special = [&](id<MTLFunction> vertex, NSString* fragmentName, MTLBlendFactor source) -> id<MTLRenderPipelineState> {
        MTLRenderPipelineDescriptor* d = [MTLRenderPipelineDescriptor new];
        d.vertexFunction = vertex;
        d.fragmentFunction = [lib newFunctionWithName:fragmentName];
        if (!d.vertexFunction || !d.fragmentFunction) return nil;
        d.rasterSampleCount = kSamples;
        d.depthAttachmentPixelFormat = kDepthFormat;
        d.colorAttachments[0].pixelFormat = kColorFormat;
        d.colorAttachments[0].blendingEnabled = YES;
        d.colorAttachments[0].sourceRGBBlendFactor = source;
        d.colorAttachments[0].destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        // As above, but a filter hides nothing.
        d.colorAttachments[0].sourceAlphaBlendFactor = source == MTLBlendFactorDestinationColor ? MTLBlendFactorZero : MTLBlendFactorOneMinusDestinationAlpha;
        d.colorAttachments[0].destinationAlphaBlendFactor = MTLBlendFactorOne;
        d.colorAttachments[1].pixelFormat = kBehindFormat;
        d.colorAttachments[1].writeMask = MTLColorWriteMaskNone;
        return [device newRenderPipelineStateWithDescriptor:d error:&e];
    };
    id<MTLFunction> spriteVertex = [lib newFunctionWithName:@"spriteVertex"];
    r->spritePipeline_ = special(spriteVertex, @"spriteFragment", MTLBlendFactorOne);
    r->waterPipeline_ = special([lib newFunctionWithName:@"waterVertex"], @"waterFragment", MTLBlendFactorSourceAlpha);
    r->filterPipeline_ = special(spriteVertex, @"filterFragment", MTLBlendFactorDestinationColor);
    r->filteredBlackPipeline_ = special(spriteVertex, @"filteredBlackFragment", MTLBlendFactorOne);  // it goes without
    id<MTLFunction> fadeVertex = [lib newFunctionWithName:@"fadeVertex"];
    r->fadePipelines_[1] = special(fadeVertex, @"fadeFragmentTwoPasses", MTLBlendFactorOne);
    r->glowPipelines_[1] = special(spriteVertex, @"glowFragmentTwoPasses", MTLBlendFactorOne);
    for (int skinned = 0; skinned < 2; ++skinned) {
        r->tintPipelines_[skinned] = special(function(@"sceneVertex", false, false, skinned, false), @"tintFragment", MTLBlendFactorDestinationColor);
        built = built && r->tintPipelines_[skinned];
    }
    id<MTLFunction> thrownVertex = [lib newFunctionWithName:@"thrownVertex"];
    r->thrownPipelines_[1] = special(thrownVertex, @"thrownFragmentTwoPasses", MTLBlendFactorDestinationColor);
    built = built && r->glowPipelines_[1] && r->spritePipeline_ && r->filterPipeline_ && r->waterPipeline_ && r->fadePipelines_[1];
    MTLRenderPipelineDescriptor* fd = [MTLRenderPipelineDescriptor new];
    fd.vertexFunction = function(@"sceneVertex", false, false, false, false);
    fd.fragmentFunction = function(@"pageFragment", false, false, false, false);
    fd.depthAttachmentPixelFormat = kDepthFormat;
    fd.colorAttachments[0].pixelFormat = MTLPixelFormatRG32Uint;
    if (built && fd.vertexFunction && fd.fragmentFunction) r->feedbackPipeline_ = [device newRenderPipelineStateWithDescriptor:fd error:&e];
    if (!r->feedbackPipeline_) {
        error = describe(e, "Could not build the render pipelines.");
        return nullptr;
    }
    if (passes == Passes::Try) {
        r->onePassFailure_ = r->tryOnePass(lib);
        if (r->onePassFailure_.empty()) {
            e = nil;
            r->fadePipelines_[0] = special(fadeVertex, @"fadeFragment", MTLBlendFactorOne);
            r->glowPipelines_[0] = special(spriteVertex, @"glowFragment", MTLBlendFactorOne);
            r->thrownPipelines_[0] = special(thrownVertex, @"thrownFragment", MTLBlendFactorDestinationColor);
            // Lights on walls are no reason for two passes if they cannot be drawn in those either.
            if (!r->fadePipelines_[0] || !r->glowPipelines_[0] || (r->thrownPipelines_[1] && !r->thrownPipelines_[0]))
                r->onePassFailure_ = describe(e, "the pipelines cannot be made");
        }
    } else if (passes == Passes::TestFail || passes == Passes::TestLate) {
        // Something that can be drawn in one pass anywhere.
        r->testFail_ = passes == Passes::TestFail, r->testLate_ = passes == Passes::TestLate;
        r->fadePipelines_[0] = r->pipelines_[int(AlphaMode::Blend)][0][0], r->glowPipelines_[0] = r->spritePipeline_;
    } else {
        r->onePassFailure_ = "not tried";
    }
    r->useTwoPasses(false);
    auto onScreen = [&](NSString* vertex, NSString* fragment, bool blend) -> id<MTLRenderPipelineState> {
        MTLRenderPipelineDescriptor* d = [MTLRenderPipelineDescriptor new];
        d.vertexFunction = [lib newFunctionWithName:vertex], d.fragmentFunction = [lib newFunctionWithName:fragment];
        if (!d.vertexFunction || !d.fragmentFunction) return nil;
        d.colorAttachments[0].pixelFormat = kColorFormat;
        d.colorAttachments[0].blendingEnabled = blend;
        d.colorAttachments[0].sourceRGBBlendFactor = MTLBlendFactorOne;
        d.colorAttachments[0].destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        d.colorAttachments[0].sourceAlphaBlendFactor = MTLBlendFactorZero;
        d.colorAttachments[0].destinationAlphaBlendFactor = MTLBlendFactorOne;
        return [device newRenderPipelineStateWithDescriptor:d error:&e];
    };
    r->screenPipeline_ = onScreen(@"screenVertex", @"screenFragment", false);
    r->screenPicturePipeline_ = onScreen(@"screenPictureVertex", @"screenPictureFragment", true);
    r->glarePipeline_ = onScreen(@"screenVertex", @"glareFragment", false);
    r->glareBlurPipeline_ = onScreen(@"screenVertex", @"glareBlurFragment", false);
    auto shine = [&](id<MTLFunction> vertex, id<MTLFunction> fragment) -> id<MTLRenderPipelineState> {
        if (!vertex || !fragment) return nil;
        MTLRenderPipelineDescriptor* d = [MTLRenderPipelineDescriptor new];
        d.vertexFunction = vertex, d.fragmentFunction = fragment;
        d.rasterSampleCount = kSamples;
        d.depthAttachmentPixelFormat = kDepthFormat;
        d.colorAttachments[0].pixelFormat = kColorFormat;
        d.colorAttachments[0].writeMask = MTLColorWriteMaskAlpha;
        d.colorAttachments[0].blendingEnabled = YES;
        d.colorAttachments[0].sourceAlphaBlendFactor = MTLBlendFactorZero;
        d.colorAttachments[0].destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        d.colorAttachments[1].pixelFormat = kBehindFormat;
        d.colorAttachments[1].writeMask = MTLColorWriteMaskNone;
        return [device newRenderPipelineStateWithDescriptor:d error:&e];
    };
    for (int isVirtual = 0; isVirtual < 2; ++isVirtual)
        for (int skinned = 0; skinned < 2; ++skinned)
            r->shinePipelines_[isVirtual][skinned] = shine(function(@"sceneVertex", false, false, skinned, false), function(@"shineFragment", false, isVirtual, false, true));
    r->shineSpritePipeline_ = shine(spriteVertex, [lib newFunctionWithName:@"shineSpriteFragment"]);
    if (!r->shinePipelines_[0][0] || !r->shinePipelines_[0][1] || !r->shinePipelines_[1][0] || !r->shinePipelines_[1][1] || !r->shineSpritePipeline_ || !r->glareBlurPipeline_)
        r->glarePipeline_ = nil;

    MTLDepthStencilDescriptor* ds = [MTLDepthStencilDescriptor new];
    ds.depthCompareFunction = MTLCompareFunctionGreater;  // reversed depth
    ds.depthWriteEnabled = YES;
    r->depthWrite_ = [device newDepthStencilStateWithDescriptor:ds];
    ds.depthWriteEnabled = NO;
    r->depthTest_ = [device newDepthStencilStateWithDescriptor:ds];
    ds.depthCompareFunction = MTLCompareFunctionLess;  // only what lies behind what is there
    r->depthBefore_ = [device newDepthStencilStateWithDescriptor:ds];

    MTLSamplerDescriptor* sd = [MTLSamplerDescriptor new];
    sd.minFilter = sd.magFilter = MTLSamplerMinMagFilterLinear;
    sd.mipFilter = MTLSamplerMipFilterLinear;
    sd.sAddressMode = sd.tAddressMode = MTLSamplerAddressModeRepeat;
    sd.maxAnisotropy = 4;
    r->sampler_ = [device newSamplerStateWithDescriptor:sd];
    sd.sAddressMode = sd.tAddressMode = MTLSamplerAddressModeClampToEdge;
    r->pageSampler_ = [device newSamplerStateWithDescriptor:sd];

    for (FrameSlot& s : r->slots_) {
        s.uniforms = [device newBufferWithLength:kUniformStride * UniformsCount options:MTLResourceStorageModeShared];
        s.instances = [device newBufferWithLength:256 * sizeof(InstanceUniforms) options:MTLResourceStorageModeShared];
    }

    id<MTLCommandBuffer> cmd = [r->uploadQueue_ commandBuffer];
    id<MTLBlitCommandEncoder> blit = [cmd blitCommandEncoder];
    Texture white = makeTextureRGBA8("white", 1, 1, {255, 255, 255, 255});
    Texture effects = effectPictures();
    id<MTLBuffer> staging = [device newBufferWithLength:r->stagingSize(white) + r->stagingSize(effects) options:MTLResourceStorageModeShared];
    NSUInteger offset = 0;
    r->white_ = r->uploadTexture(white, blit, staging, offset);
    MTLTextureDescriptor* nothing = [MTLTextureDescriptor textureCubeDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm size:1 mipmapped:NO];
    nothing.storageMode = MTLStorageModePrivate, nothing.usage = MTLTextureUsageShaderRead;
    r->nothingAround_ = [device newTextureWithDescriptor:nothing];
    r->effects_ = r->uploadTexture(effects, blit, staging, offset);
    [blit endEncoding];
    [cmd commit];
    [cmd waitUntilCompleted];
    return r;
}

NSUInteger MetalRenderer::stagingSize(const Texture& t) const {
    NSUInteger n = 0;
    for (const MipLevel& m : t.mips)
        n += alignUp(uploadsNatively(t.format) ? m.size : NSUInteger(m.width) * m.height * 4, 256);
    return n;
}

id<MTLTexture> MetalRenderer::uploadTexture(const Texture& t, id<MTLBlitCommandEncoder> blit,
                                            id<MTLBuffer> staging, NSUInteger& offset) {
    bool native = uploadsNatively(t.format);
    TextureFormat f = native ? t.format : TextureFormat::RGBA8;
    MTLTextureDescriptor* d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:pixelFormat(f)
                                                                                 width:t.width
                                                                                height:t.height
                                                                             mipmapped:NO];
    d.mipmapLevelCount = t.mips.size();
    d.storageMode = MTLStorageModePrivate;
    d.usage = MTLTextureUsageShaderRead;
    if (f == TextureFormat::BC4)
        d.swizzle = MTLTextureSwizzleChannelsMake(MTLTextureSwizzleRed, MTLTextureSwizzleRed, MTLTextureSwizzleRed,
                                                  MTLTextureSwizzleOne);
    id<MTLTexture> tex = [device_ newTextureWithDescriptor:d];
    if (!tex) return nil;
    tex.label = @(t.name.c_str());
    for (size_t l = 0; l < t.mips.size(); ++l) {
        const MipLevel& m = t.mips[l];
        uint8_t* dst = static_cast<uint8_t*>(staging.contents) + offset;
        NSUInteger bytes;
        if (native) {
            bytes = m.size;
            memcpy(dst, t.data.data() + m.offset, bytes);
        } else {
            std::vector<uint8_t> px = decodeMip(t, l);
            bytes = px.size();
            memcpy(dst, px.data(), bytes);
        }
        NSUInteger rows = f == TextureFormat::RGBA8 ? m.height : (m.height + 3) / 4;
        [blit copyFromBuffer:staging
                   sourceOffset:offset
              sourceBytesPerRow:bytes / rows
            sourceBytesPerImage:bytes
                     sourceSize:MTLSizeMake(m.width, m.height, 1)
                      toTexture:tex
               destinationSlice:0
               destinationLevel:l
              destinationOrigin:MTLOriginMake(0, 0, 0)];
        offset += alignUp(bytes, 256);
    }
    return tex;
}

std::shared_ptr<GpuScene> MetalRenderer::upload(const Scene& s, std::string& error) { return upload(s, nullptr, error, {}); }
std::shared_ptr<GpuScene> MetalRenderer::uploadAndRelease(Scene& s, std::string& error, const std::function<void(float)>& progress) { return upload(s, &s, error, progress); }

std::shared_ptr<GpuScene> MetalRenderer::upload(const Scene& s, Scene* release, std::string& error, const std::function<void(float)>& progress) {
    auto g = std::make_shared<GpuScene>();
    g->draws.build(s);
    g->dynamic.build(s);
    g->dynamic.showWounds = woundPipelines_[0][0] != nil;
    g->walls.build(s, g->draws);
    g->materials = s.materials;
    g->environment = s.environment, g->light = s.light;
    g->thrown = s.thrown;
    for (const DrawItem& item : g->draws.items()) {
        const bool lit = !s.materials[item.material].unlit;
        const PlaceLight light = lit ? lightAt(s.light.get(), s.environment, item.bounds.center()) : PlaceLight();
        g->instances.push_back(instanceUniforms(s.instances[item.instance].transform, {1, 1, 1, 1}, 0, lit ? &light : nullptr));
    }
    // It needs the vertices. The memory for its pages waits until all else has moved, or a large level would be there twice
    // beside them; and of pages there can be fewer, of the rest not.
    if (!s.virtualTextures.empty()) g->streamer = std::make_unique<PageStreamer>(s, s.virtualPoolBytes);

    // Pack many meshes into each buffer: vertices, indices, skin, mesh after mesh.
    constexpr NSUInteger kChunk = 32 << 20;
    g->meshes.resize(s.meshes.size());
    for (size_t first = 0; first < s.meshes.size();) {
        if (progress) progress(0.1f * float(first) / float(s.meshes.size()));
        NSUInteger size = 0;
        size_t last = first;
        for (; last < s.meshes.size(); ++last) {
            const Mesh& m = s.meshes[last];
            const bool small = m.vertices.size() <= 0x10000;
            NSUInteger vb = alignUp(m.vertices.size() * sizeof(GpuVertex), 16), ib = alignUp(m.indices.size() * (small ? 2 : 4), 16);
            NSUInteger sb = alignUp(m.skin.size() * sizeof(VertexSkin), 16);
            if (last > first && size + vb + ib + sb > kChunk) break;
            g->meshes[last] = {uint32_t(g->buffers.size()), size, size + vb, size + vb + ib,
                               small ? MTLIndexTypeUInt16 : MTLIndexTypeUInt32};
            size += vb + ib + sb;
        }
        id<MTLBuffer> buffer = size <= device_.maxBufferLength
                                   ? [device_ newBufferWithLength:std::max<NSUInteger>(size, 16)
                                                          options:MTLResourceStorageModeShared]
                                   : nil;
        if (!buffer) {
            error = "Not enough graphics memory for the level's geometry.";
            return nullptr;
        }
        uint8_t* base = static_cast<uint8_t*>(buffer.contents);
        for (size_t i = first; i < last; ++i) {
            const Mesh& m = s.meshes[i];
            const GpuScene::Range& at = g->meshes[i];
            auto* vertices = reinterpret_cast<GpuVertex*>(base + at.vertexOffset);
            for (size_t v = 0; v < m.vertices.size(); ++v) vertices[v] = pack(m.vertices[v]);
            if (at.indexType == MTLIndexTypeUInt16) {
                auto* out = reinterpret_cast<uint16_t*>(base + at.indexOffset);
                for (size_t k = 0; k < m.indices.size(); ++k) out[k] = uint16_t(m.indices[k]);
            } else {
                memcpy(base + at.indexOffset, m.indices.data(), m.indices.size() * 4);
            }
            if (!m.skin.empty()) memcpy(base + at.skinOffset, m.skin.data(), m.skin.size() * sizeof(VertexSkin));
            if (release) {
                Mesh& done = release->meshes[i];
                std::vector<Vertex>().swap(done.vertices);
                std::vector<uint32_t>().swap(done.indices);
                std::vector<VertexSkin>().swap(done.skin);
            }
        }
        g->bytes += size;
        g->buffers.push_back(buffer);
        first = last;
    }

    for (size_t first = 0; first < s.textures.size();) {
        if (progress) progress(0.1f + 0.1f * float(first) / float(s.textures.size()));
        @autoreleasepool {
            NSUInteger size = 0;
            size_t last = first;
            for (; last < s.textures.size(); ++last) {
                NSUInteger n = stagingSize(s.textures[last]);
                if (last > first && size + n > kChunk) break;
                size += n;
            }
            id<MTLBuffer> staging = [device_ newBufferWithLength:size options:MTLResourceStorageModeShared];
            bool ok = staging != nil;
            NSError* failure = nil;
            if (ok)
                failure = runUpload([&](id<MTLBlitCommandEncoder> blit) {
                    NSUInteger offset = 0;
                    ok = true;
                    g->textures.resize(first);
                    for (size_t i = first; ok && i < last; ++i) {
                        id<MTLTexture> t = uploadTexture(s.textures[i], blit, staging, offset);
                        ok = t != nil;
                        if (ok) g->textures.push_back(t);
                    }
                });
            if (!ok || failure) {
                error = describe(failure, "Not enough graphics memory for the level's textures.");
                return nullptr;
            }
            for (size_t i = first; i < last; ++i) {
                g->bytes += g->textures[i].allocatedSize;
                if (release) std::vector<uint8_t>().swap(release->textures[i].data);
            }
            first = last;
        }
    }
    uploadAround(*g);
    if (g->streamer && !createPages(s, *g, error, progress)) return nullptr;
    return g;
}

// ---- Virtual textures -------------------------------------------------------------------------

void MetalRenderer::setInBackground(bool background) {
    {
        std::lock_guard<std::mutex> lock(backgroundLock_);
        background_ = background;
    }
    foreground_.notify_all();
}

NSError* MetalRenderer::runUpload(const std::function<void(id<MTLBlitCommandEncoder>)>& encode) {
    for (int refused = 0;; ++refused) {
        {
            std::unique_lock<std::mutex> lock(backgroundLock_);
            foreground_.wait(lock, [&] { return !background_; });
        }
        id<MTLCommandBuffer> cmd = [uploadQueue_ commandBuffer];
        id<MTLBlitCommandEncoder> blit = [cmd blitCommandEncoder];
        encode(blit);
        [blit endEncoding];
        [cmd commit];
        [cmd waitUntilCompleted];
        if (cmd.status != MTLCommandBufferStatusError) return nil;
        NSError* error = cmd.error ?: [NSError errorWithDomain:MTLCommandBufferErrorDomain code:0 userInfo:nil];
        // The app can be on its way to the background before it is told.
        if (error.code != MTLCommandBufferErrorNotPermitted || refused >= 20) return error;
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }
}

id<MTLTexture> MetalRenderer::makePool(const PagePool& p) {
    MTLTextureDescriptor* d = [MTLTextureDescriptor new];
    d.textureType = MTLTextureType2DArray;
    d.pixelFormat = pixelFormat(p.format);
    d.width = d.height = p.tilesPerSide * p.pageSize;
    d.arrayLength = p.layers;
    d.mipmapLevelCount = p.mips;
    d.storageMode = MTLStorageModePrivate;
    d.usage = MTLTextureUsageShaderRead;
    id<MTLTexture> t = [device_ newTextureWithDescriptor:d];
    t.label = @"pages";
    return t;
}

id<MTLTexture> MetalRenderer::makeShinePool(const PagePool& p) {
    if (!p.shines || !uploadsNatively(p.shineFormat)) return nil;
    PagePool small = p;
    small.format = p.shineFormat, small.srgb = false, small.pageSize = p.pageSize / kShinePart;
    return makePool(small);
}

// Nothing depends on it: without memory for one nothing reflects there.
void MetalRenderer::uploadAround(GpuScene& g) {
    g.around.clear();
    for (Surroundings& s : g.environment.around) {
        id<MTLTexture> t = nil;
        size_t size = 0;
        for (uint32_t l = 0; l < s.mips; ++l) size += size_t(s.size >> l) * (s.size >> l) * 24;
        if (s.mips && s.size && s.rgba.size() == size) {
            MTLTextureDescriptor* d = [MTLTextureDescriptor textureCubeDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm size:s.size mipmapped:NO];
            d.mipmapLevelCount = s.mips;
            d.storageMode = MTLStorageModePrivate;
            d.usage = MTLTextureUsageShaderRead;
            id<MTLBuffer> staging = [device_ newBufferWithBytes:s.rgba.data() length:size options:MTLResourceStorageModeShared];
            t = staging ? [device_ newTextureWithDescriptor:d] : nil;
            t.label = @"surroundings";
            if (t && runUpload([&](id<MTLBlitCommandEncoder> blit) {
                    for (uint32_t l = 0; l < s.mips; ++l)
                        for (uint32_t face = 0; face < 6; ++face) {
                            const NSUInteger wide = s.size >> l;
                            [blit copyFromBuffer:staging
                                       sourceOffset:s.offset(l, face)
                                  sourceBytesPerRow:wide * 4
                                sourceBytesPerImage:wide * wide * 4
                                         sourceSize:MTLSizeMake(wide, wide, 1)
                                          toTexture:t
                                   destinationSlice:face
                                   destinationLevel:l
                                  destinationOrigin:MTLOriginMake(0, 0, 0)];
                        }
                }))
                t = nil;
            g.bytes += t.allocatedSize;
        }
        g.around.push_back(t);
        std::vector<uint8_t>().swap(s.rgba);
    }
}

bool MetalRenderer::readBack(NSString* name, id<MTLTexture> first, id<MTLTexture> second, simd_uint4 at, simd_float4 out[2]) {
    id<MTLLibrary> lib = [device_ newDefaultLibrary];
    id<MTLFunction> function = [lib newFunctionWithName:name];
    if (!function || !first) return false;
    NSError* e = nil;
    id<MTLComputePipelineState> pipeline = [device_ newComputePipelineStateWithFunction:function error:&e];
    id<MTLBuffer> result = [device_ newBufferWithLength:2 * sizeof(simd_float4) options:MTLResourceStorageModeShared];
    if (!pipeline || !result) return false;
    id<MTLCommandBuffer> cmd = [queue_ commandBuffer];
    id<MTLComputeCommandEncoder> enc = [cmd computeCommandEncoder];
    [enc setComputePipelineState:pipeline];
    [enc setTexture:first atIndex:0];
    if (second) [enc setTexture:second atIndex:1];
    [enc setBytes:&at length:sizeof(at) atIndex:0];
    [enc setBuffer:result offset:0 atIndex:1];
    [enc dispatchThreadgroups:MTLSizeMake(1, 1, 1) threadsPerThreadgroup:MTLSizeMake(1, 1, 1)];
    [enc endEncoding];
    [cmd commit];
    [cmd waitUntilCompleted];
    if (cmd.status != MTLCommandBufferStatusCompleted) return false;
    memcpy(out, result.contents, 2 * sizeof(simd_float4));
    return true;
}

// The first block of what lies in a texture at a place, as it is stored.
bool MetalRenderer::firstBlock(id<MTLTexture> from, NSUInteger layer, NSUInteger x, NSUInteger y, uint8_t out[16]) {
    id<MTLBuffer> result = from ? [device_ newBufferWithLength:256 options:MTLResourceStorageModeShared] : nil;
    if (!result) return false;
    const bool plain = from.pixelFormat == MTLPixelFormatRGBA8Unorm;
    const NSUInteger row = plain || from.pixelFormat == MTLPixelFormatEAC_RGBA8 ? 16 : 8;
    id<MTLCommandBuffer> cmd = [queue_ commandBuffer];
    id<MTLBlitCommandEncoder> blit = [cmd blitCommandEncoder];
    [blit copyFromTexture:from
                     sourceSlice:layer
                     sourceLevel:0
                    sourceOrigin:MTLOriginMake(x, y, 0)
                      sourceSize:MTLSizeMake(4, 4, 1)
                        toBuffer:result
               destinationOffset:0
          destinationBytesPerRow:row
        destinationBytesPerImage:plain ? row * 4 : row];
    [blit endEncoding];
    [cmd commit];
    [cmd waitUntilCompleted];
    if (cmd.status != MTLCommandBufferStatusCompleted) return false;
    memcpy(out, result.contents, 16);
    return true;
}

// A GPU may say that it can use ETC2 and yet show pages of it black, and with them every level of the game; the simulator's does.
// So a tile is copied into the last corner of the last layer, as copyPages() does it, and read. Where that comes out wrong, and
// the very same without compression right, pages are not compressed: they are less sharp then, but there. Where it cannot be
// tried at all, or both come out wrong, what the GPU says is believed.
void MetalRenderer::tryETC2() {
    if (!nativeETC_ || nativeBC_) return;
    struct Size { uint32_t tiles, layers; };
    enum class Came { Right, Wrong, Unknown };
    std::string all;
    const auto tryOne = [&](TextureFormat format, Size size) {
        const bool alpha = format == TextureFormat::ETC2A, plain = format == TextureFormat::RGBA8;
        const NSUInteger blockSize = alpha ? 16 : plain ? 4 : 8;
        PagePool p;
        p.format = format, p.pageSize = 128, p.mips = 2, p.tilesPerSide = size.tiles, p.layers = size.layers;
        Texture tile;
        tile.format = format, tile.width = tile.height = p.pageSize;
        tile.data.resize(layoutMips(tile, p.mips));
        uint8_t flat[64], block[16] = {}, wanted[64];
        for (int i = 0; i < 16; ++i) flat[i * 4] = 200, flat[i * 4 + 1] = 120, flat[i * 4 + 2] = 40, flat[i * 4 + 3] = alpha ? 160 : 255;
        if (plain) memcpy(block, flat, 16), memcpy(wanted, flat, 64);
        else if (alpha) encodeEacAlpha(flat, block), encodeEtc2Rgb(flat, block + 8), decodeEtc2Rgba(block, wanted);
        else encodeEtc2Rgb(flat, block), decodeEtc2Rgb(block, wanted);
        for (size_t i = 0; i < tile.data.size(); ++i) tile.data[i] = block[i % blockSize];
        char text[200];
        std::snprintf(text, sizeof(text), "%s%s, %u tiles, %u layers: ", all.empty() ? "" : "; ", plain ? "not compressed" : alpha ? "with alpha" : "ETC2", p.tilesPerSide, p.layers);
        all += text;
        id<MTLTexture> pool = makePool(p);
        id<MTLBuffer> staging = [device_ newBufferWithLength:4 * tile.data.size() options:MTLResourceStorageModeShared];
        simd_float4 seen[2] = {};
        bool read = pool && staging;
        if (read) {
            id<MTLCommandBuffer> cmd = [queue_ commandBuffer];
            id<MTLBlitCommandEncoder> blit = [cmd blitCommandEncoder];
            NSUInteger offset = 0;
            copyTile(blit, staging, offset, tile, p.mips, pool, 0, 0, 0);
            copyTile(blit, staging, offset, tile, p.mips, pool, p.layers - 1, p.tilesPerSide - 1, p.tilesPerSide - 1);
            [blit endEncoding];
            [cmd commit];
            const uint32_t middle = p.tilesPerSide * p.pageSize - p.pageSize / 2;
            read = readBack(@"readTexel", pool, nil, simd_make_uint4(middle, middle, p.layers - 1, 0), seen);
        }
        if (!read) return all += "cannot be tried", Came::Unknown;
        bool right = true;
        for (const simd_float4& s : seen)
            for (int c = 0; c < 4; ++c) right &= std::fabs(s[c] - float(wanted[c]) / 255) < 0.03f;
        if (right) return all += "right", Came::Right;
        uint8_t raw[16] = {};
        const NSUInteger last = (p.tilesPerSide - 1) * p.pageSize;
        const bool back = firstBlock(pool, p.layers - 1, last, last, raw);
        std::snprintf(text, sizeof(text), "WRONG (reads as %.3f %.3f %.3f %.3f, smaller %.3f, instead of %.3f; ", double(seen[0].x), double(seen[0].y), double(seen[0].z), double(seen[0].w), double(seen[1].x), double(wanted[0]) / 255);
        all += text + ("given " + hex(block)) + (back ? ", holds " + hex(raw) : ", cannot be copied back") + ")";
        return Came::Wrong;
    };
    std::vector<Size> sizes = {{2, 3}};
#if TARGET_OS_SIMULATOR
    sizes.push_back({16, 17});  // as a level has them
#endif
    bool wrong = false;
    for (const TextureFormat format : {TextureFormat::ETC2, TextureFormat::ETC2A})
        for (const Size size : sizes) wrong |= tryOne(format, size) == Came::Wrong;
    if (wrong) nativeETC_ = tryOne(TextureFormat::RGBA8, sizes[0]) != Came::Right;
    triedETC2_ = all;
    runlog::line("ETC2 tried: %s%s", all.c_str(), nativeETC_ ? "" : ". Pages are not compressed");
}

#if TARGET_OS_SIMULATOR
std::string MetalRenderer::lookAtPages(const std::shared_ptr<GpuScene>& scene) {
    std::string all = triedETC2_;
    if (!scene || !scene->streamer || scene->pageTables.empty()) return all + "; no pages";
    const GpuScene& g = *scene;
    const uint32_t pool = g.streamer->poolOf(0);
    const VirtualTextureInfo& v = g.streamer->info(0);
    const id<MTLTexture> pages = g.pagePools[pool];
    simd_float4 seen[2] = {};
    const bool read = readBack(@"readPage", g.pageTables[0], pages, simd_make_uint4(v.levels - 1, v.pageSize, 0, 0), seen);
    char text[400];
    std::snprintf(text, sizeof(text), "; the coarsest page is tile %.0f %.0f of layer %.0f, level %.0f, and reads as %.3f %.3f %.3f%s; the picture asked for %zu pages, %zu are there; %zu textures of %zu layers, format %d",
                  double(seen[0].x), double(seen[0].y), double(seen[0].z), double(seen[0].w), double(seen[1].x), double(seen[1].y), double(seen[1].z),
                  read ? "" : " (nothing could be read)", g.feedback ? g.feedback->wanted : size_t(0), g.streamer->stats().loaded, size_t(g.pagePools.size()),
                  size_t(pages.arrayLength), int(g.streamer->pools()[pool].format));
    all += text;
    // That page, and one of another layer: what the CPU gave, what lies in the texture, and what a shader makes of it.
    const auto tell = [&](uint32_t layer, uint32_t x, uint32_t y) {
        const auto given = g.handed.find({pool, layer, x, y});
        std::string line = "; layer " + std::to_string(layer) + " tile " + std::to_string(x) + " " + std::to_string(y) + " was given ";
        line += given == g.handed.end() ? "nothing" : hex(given->second.data());
        uint8_t block[16] = {};
        line += firstBlock(pages, layer, x * v.pageSize, y * v.pageSize, block) ? ", holds " + hex(block) : ", cannot be copied back";
        simd_float4 c[2] = {};
        if (readBack(@"readTexel", pages, nil, simd_make_uint4(x * v.pageSize + v.pageSize / 2, y * v.pageSize + v.pageSize / 2, layer, 0), c)) {
            std::snprintf(text, sizeof(text), ", reads as %.3f, smaller %.3f", double(c[0].x), double(c[1].x));
            line += text;
        }
        all += line;
    };
    const uint32_t layer = uint32_t(seen[0].z);
    if (read && seen[1].x >= 0) tell(layer, uint32_t(seen[0].x), uint32_t(seen[0].y));
    for (const auto& [at, bytes] : g.handed)
        if (at[0] == pool && at[1] != layer && at[1] < pages.arrayLength) {
            tell(at[1], at[2], at[3]);
            break;
        }
    return all;
}
#else
std::string MetalRenderer::lookAtPages(const std::shared_ptr<GpuScene>&) { return std::string(); }
#endif

bool MetalRenderer::shrinkPages(const std::shared_ptr<GpuScene>& scene, size_t bytes, bool keep) {
    GpuScene& g = *scene;
    {
        std::lock_guard<std::mutex> lock(backgroundLock_);
        if (background_) return false;
    }
    if (!g.streamer || !g.streamer->shrink(bytes, keep)) return false;
    id<MTLCommandBuffer> cmd = [queue_ commandBuffer];
    id<MTLBlitCommandEncoder> blit = [cmd blitCommandEncoder];
    if (keep) {
        for (size_t i = 0; i < g.pagePools.size(); ++i) {
            const PagePool& p = g.streamer->pools()[i];
            id<MTLTexture> old = g.pagePools[i];
            if (!old || old.arrayLength == p.layers) continue;
            id<MTLTexture> t = makePool(p);
            if (!t) continue;  // the old one does as well: it has all of these layers
            [blit copyFromTexture:old
                      sourceSlice:0
                      sourceLevel:0
                        toTexture:t
                 destinationSlice:0
                 destinationLevel:0
                       sliceCount:p.layers
                       levelCount:p.mips];
            g.pagePools[i] = t;
            g.bytes = g.bytes - old.allocatedSize + t.allocatedSize;
            id<MTLTexture> oldShine = g.shinePools[i], shine = oldShine ? makeShinePool(p) : nil;
            if (!shine) continue;
            [blit copyFromTexture:oldShine
                      sourceSlice:0
                      sourceLevel:0
                        toTexture:shine
                 destinationSlice:0
                 destinationLevel:0
                       sliceCount:p.layers
                       levelCount:p.mips];
            g.shinePools[i] = shine;
            g.bytes = g.bytes - oldShine.allocatedSize + shine.allocatedSize;
        }
    } else {
        // The old textures are gone once the frames under way are done with them.
        for (int i = 0; i < kFramesInFlight; ++i) dispatch_semaphore_wait(inFlight_, DISPATCH_TIME_FOREVER);
        for (int i = 0; i < kFramesInFlight; ++i) dispatch_semaphore_signal(inFlight_);
        for (;;) {
            for (size_t i = 0; i < g.pagePools.size(); ++i)
                if (g.pagePools[i] && g.pagePools[i].arrayLength != g.streamer->pools()[i].layers) {
                    g.bytes -= g.pagePools[i].allocatedSize + g.shinePools[i].allocatedSize;
                    g.pagePools[i] = g.shinePools[i] = nil;
                }
            if (fillPools(g)) break;
            // Not even that much is left. With no texture at all streamPages() tries again later.
            if (!g.streamer->shrink(bytes /= 2, false)) break;
        }
    }
    std::vector<PageStreamer::TableChange> changes;
    g.streamer->allTables(changes);
    if (!copyTables(blit, g, changes)) g.pagesLost = true;
    [blit endEncoding];
    auto shared = scene;
    [cmd addCompletedHandler:^(id<MTLCommandBuffer> c) {
        if (c.status == MTLCommandBufferStatusError) shared->pagesLost = true;
    }];
    [cmd commit];  // before the next frame, which goes to the same queue
    return true;
}

bool MetalRenderer::growPages(const std::shared_ptr<GpuScene>& scene, size_t bytes, void (^done)(double gpuMs)) {
    GpuScene& g = *scene;
    {
        std::lock_guard<std::mutex> lock(backgroundLock_);
        if (background_) return false;
    }
    if (!g.streamer) return false;
    const std::vector<PagePool> to = g.streamer->grown(bytes);
    if (to.size() != g.pagePools.size()) return false;  // empty: nothing gets larger, or not now
    // First all that is needed: with less than that everything stays as it is.
    std::vector<id<MTLTexture>> pages(to.size()), shines(to.size());
    for (size_t i = 0; i < to.size(); ++i) {
        if (!g.pagePools[i]) return false;  // lost for want of memory: streamPages() sees to that
        // Where shrinking got no smaller one, the old one may have enough layers.
        if (g.pagePools[i].arrayLength < to[i].layers && !(pages[i] = makePool(to[i]))) return false;
        if (g.shinePools[i] && g.shinePools[i].arrayLength < to[i].layers && !(shines[i] = makeShinePool(to[i]))) return false;
    }
    if (!g.streamer->grow(to)) return false;
    id<MTLCommandBuffer> cmd = [queue_ commandBuffer];
    id<MTLBlitCommandEncoder> blit = [cmd blitCommandEncoder];
    for (size_t i = 0; i < to.size(); ++i)
        for (const bool shine : {false, true}) {
            id<MTLTexture> larger = shine ? shines[i] : pages[i];
            id<MTLTexture> __strong& now = shine ? g.shinePools[i] : g.pagePools[i];
            if (!larger) continue;
            [blit copyFromTexture:now
                      sourceSlice:0
                      sourceLevel:0
                        toTexture:larger
                 destinationSlice:0
                 destinationLevel:0
                       sliceCount:now.arrayLength
                       levelCount:now.mipmapLevelCount];
            g.bytes = g.bytes - now.allocatedSize + larger.allocatedSize;
            now = larger;
        }
    [blit endEncoding];
    auto shared = scene;
    [cmd addCompletedHandler:^(id<MTLCommandBuffer> c) {
        if (c.status == MTLCommandBufferStatusError) shared->pagesLost = true;
        else if (done) done((c.GPUEndTime - c.GPUStartTime) * 1000);
    }];
    [cmd commit];  // before the next frame, which goes to the same queue
    return true;
}

// Makes the textures of pools that have none. False if there is no memory for one.
bool MetalRenderer::fillPools(GpuScene& g) {
    for (size_t i = 0; i < g.pagePools.size(); ++i) {
        if (g.pagePools[i]) continue;
        id<MTLTexture> t = makePool(g.streamer->pools()[i]);
        if (!t) return false;
        g.pagePools[i] = t, g.shinePools[i] = makeShinePool(g.streamer->pools()[i]);
        g.bytes += t.allocatedSize + g.shinePools[i].allocatedSize;
    }
    return true;
}

// Makes the pools and tables and fills them with what the start position needs most.
bool MetalRenderer::createPages(const Scene& s, GpuScene& g, std::string& error, const std::function<void(float)>& progress) {
    auto fail = [&] {
        error = "Not enough graphics memory for the level's textures.";
        return false;
    };
    for (const PagePool& p : g.streamer->pools())
        if (!uploadsNatively(p.format)) {
            error = "This GPU cannot use the level's texture format.";
            return false;
        }
    PageStreamer::View view;
    view.eye = s.spawn.position + Vec3{0, 0, 1.7f * s.unitsPerMeter};
    view.viewProjection = perspectiveReversedInfinite(radians(65), 2, 0.05f * s.unitsPerMeter) *
                          viewFromAngles(view.eye, s.spawn.yaw, s.spawn.pitch);
    g.streamer->setView(view);
    const size_t without = g.bytes, count = g.streamer->pools().size();
    g.pagePools.assign(count, nil), g.shinePools.assign(count, nil);
    for (bool made = false; !made;) {
        @autoreleasepool {  // or what was made of them would be there until the level has loaded
            if ((made = fillPools(g))) break;
            g.pagePools.assign(count, nil), g.shinePools.assign(count, nil), g.bytes = without;
        }
        size_t now = 0;
        for (const PagePool& p : g.streamer->pools()) now += p.bytes();
        if (now < size_t(24) << 20 || !g.streamer->shrink(now / 2, false, true)) return fail();
    }
    for (uint32_t i = 0; i < s.virtualTextures.size(); ++i) {
        const VirtualTextureInfo& v = g.streamer->info(i);
        MTLTextureDescriptor* d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR32Uint
                                                                                     width:v.widthPages
                                                                                    height:v.widthPages
                                                                                 mipmapped:NO];
        d.mipmapLevelCount = v.levels;
        d.storageMode = MTLStorageModePrivate;
        d.usage = MTLTextureUsageShaderRead;
        id<MTLTexture> t = [device_ newTextureWithDescriptor:d];
        if (!t) return fail();
        t.label = @"page table";
        g.pageTables.push_back(t);
        g.bytes += t.allocatedSize;
    }

    std::vector<PageStreamer::Upload> uploads;
    std::vector<PageStreamer::TableChange> changes;
    size_t tileBytes = 0;
    for (const PagePool& p : g.streamer->pools())
        for (uint32_t l = 0; l < p.mips; ++l) tileBytes = std::max(tileBytes, 2 * mipByteSize(p.format, p.pageSize, p.pageSize));
    id<MTLBuffer> staging = [device_ newBufferWithLength:tileBytes * 64 options:MTLResourceStorageModeShared];
    if (!staging) return fail();
    bool more = true;
    for (size_t done = 0; more;) {
        @autoreleasepool {
            more = done < kFirstPages && g.streamer->fetch(32);
            if (more) {
                g.streamer->take(64, uploads, changes);
                done += uploads.size();
                // What came before the pages took about a fifth of it.
                if (progress) progress(0.2f + 0.8f * float(std::min(done, kFirstPages)) / float(kFirstPages));
            } else {
                g.streamer->allTables(changes);
            }
            NSError* failure = runUpload([&](id<MTLBlitCommandEncoder> blit) {
                if (more) copyPages(blit, g, uploads, staging);
                else copyTables(blit, g, changes);
            });
            if (failure) return fail();
        }
    }
    g.feedback = std::make_shared<PageFeedback>();
    return true;
}

void MetalRenderer::copyPages(id<MTLBlitCommandEncoder> blit, GpuScene& g, const std::vector<PageStreamer::Upload>& uploads,
                              id<MTLBuffer> staging) {
    NSUInteger offset = 0;
    for (const PageStreamer::Upload& u : uploads) {
        const PagePool& pool = g.streamer->pools()[u.pool];
        if (!g.pagePools[u.pool]) continue;  // see streamPages
        copyTile(blit, staging, offset, u.tile, pool.mips, g.pagePools[u.pool], u.layer, u.x, u.y);
#if TARGET_OS_SIMULATOR
        if (u.tile.data.size() >= 8) memcpy(g.handed[{u.pool, u.layer, u.x, u.y}].data(), u.tile.data.data(), 8);
#endif
        // A quarter as wide, so there is room for it in twice the size of the finest level.
        if (!u.shine.data.empty() && g.shinePools[u.pool]) copyTile(blit, staging, offset, u.shine, pool.mips, g.shinePools[u.pool], u.layer, u.x, u.y);
    }
}

bool MetalRenderer::copyTables(id<MTLBlitCommandEncoder> blit, GpuScene& g, const std::vector<PageStreamer::TableChange>& changes) {
    NSUInteger size = 0, offset = 0;
    for (const PageStreamer::TableChange& c : changes) size += NSUInteger(c.width) * c.height * 4;
    if (!size) return true;
    id<MTLBuffer> staging = [device_ newBufferWithLength:size options:MTLResourceStorageModeShared];
    if (!staging) return false;
    for (const PageStreamer::TableChange& c : changes) {
        const uint32_t wide = g.streamer->info(c.texture).widthPages >> c.level;
        const uint32_t* table = g.streamer->table(c.texture, c.level);
        uint8_t* out = static_cast<uint8_t*>(staging.contents) + offset;
        for (uint32_t y = 0; y < c.height; ++y)
            memcpy(out + size_t(y) * c.width * 4, table + size_t(c.y + y) * wide + c.x, size_t(c.width) * 4);
        [blit copyFromBuffer:staging
                   sourceOffset:offset
              sourceBytesPerRow:NSUInteger(c.width) * 4
            sourceBytesPerImage:NSUInteger(c.width) * c.height * 4
                     sourceSize:MTLSizeMake(c.width, c.height, 1)
                      toTexture:g.pageTables[c.texture]
               destinationSlice:0
               destinationLevel:c.level
              destinationOrigin:MTLOriginMake(c.x, c.y, 0)];
        offset += NSUInteger(c.width) * c.height * 4;
    }
    return true;
}

// Tells the streamer where the camera is and copies the pages that are ready.
void MetalRenderer::streamPages(id<MTLCommandBuffer> cmd, GpuScene& g, const DynamicFrame* dynamic, NSUInteger height,
                                float fovY, FrameSlot& slot) {
    if (!g.streamer) return;
    PageFeedback& f = *g.feedback;
    if (f.state == 2) {
        std::unordered_map<uint64_t, uint32_t> pixels;
        for (NSUInteger y = 0; y < f.height; ++y) {
            const auto* row = reinterpret_cast<const uint64_t*>(static_cast<const uint8_t*>(f.result.contents) + y * alignUp(f.width * 8, 256));
            for (NSUInteger x = 0, from = 0; x < f.width; from = x) {  // neighbours mostly look at the same one
                while (x < f.width && row[x] == row[from]) ++x;
                if (row[from] >> 32) pixels[row[from]] += uint32_t(x - from);
            }
        }
        std::vector<PageStreamer::Seen> seen;
        for (const auto& [v, n] : pixels) seen.push_back(PageStreamer::Seen::unpack(uint32_t(v), uint32_t(v >> 32))), seen.back().pixels = n;
        f.wanted = seen.size();
        g.streamer->addFeedback(seen);
        f.state = 0;
    }
    PageStreamer::View view;
    view.eye = eye_, view.viewProjection = viewProjection_;
    view.pixelsPerRadian = float(height) / (2 * std::tan(fovY * 0.5f));
    g.streamer->setView(view, dynamic ? streamedMeshes(*dynamic, g.dynamic, eye_) : std::vector<PagePlan::Dynamic>());

    size_t tileBytes = 0;
    for (const PagePool& p : g.streamer->pools()) tileBytes = std::max(tileBytes, 2 * mipByteSize(p.format, p.pageSize, p.pageSize));
    if (slot.pages.length < tileBytes * kPagesPerFrame) {
        slot.pages = [device_ newBufferWithLength:tileBytes * kPagesPerFrame options:MTLResourceStorageModeShared];
        if (!slot.pages) return;
    }
    // A pool may have found no memory.
    bool lost = g.pagesLost.exchange(false);
    if (std::any_of(g.pagePools.begin(), g.pagePools.end(), [](id<MTLTexture> t) { return t == nil; }) && ++g.poolWait % 60 == 0) lost |= fillPools(g);
    if (lost) g.streamer->forget();
    // Reflections are the first to go when the phone gets warm or falls behind: then this goes slower as well.
    g.streamer->take(quality_.reflections ? kPagesPerFrame : kPagesPerFrame / 2, uploads_, tableChanges_);
    if (lost) g.streamer->allTables(tableChanges_);
    if (uploads_.empty() && tableChanges_.empty()) return;
    id<MTLBlitCommandEncoder> blit = [cmd blitCommandEncoder];
    copyPages(blit, g, uploads_, slot.pages);
    if (!copyTables(blit, g, tableChanges_)) g.pagesLost = true;
    [blit endEncoding];
}

// ---- Frames -----------------------------------------------------------------------------------

// Remembers what is bound, so that nothing is bound twice.
struct MetalRenderer::Pass {
    const MetalRenderer& r;
    const GpuScene& g;
    id<MTLRenderCommandEncoder> enc;
    FrameSlot& slot;
    bool feedback = false;
    uint32_t material = kNone, mesh = kNone;
    int mirrored = -1;
    id<MTLRenderPipelineState> pipeline = nil;

    // `shine`: what it adds to the glare instead of the surface itself.
    void bind(uint32_t index, uint32_t meshIndex, bool mirror, bool skinned, bool shine = false, bool wounds = false) {
        const Material& m = g.materials[index];
        const bool isVirtual = m.virtualTexture != kNone;
        const bool fades = m.alphaMode == AlphaMode::Blend && (m.softDepth > 0 || m.edgeFade) && !isVirtual && !skinned;
        const bool softEdge = m.softEdge && m.alphaMode == AlphaMode::Mask && !isVirtual && !skinned && r.softEdgePipeline_;
        const bool reflects = m.reflects && isVirtual && !feedback && !shine && m.alphaMode != AlphaMode::Blend && r.around_ &&
                              r.reflectPipelines_[0][0] && g.shinePools[g.streamer->poolOf(m.virtualTexture)];
        id<MTLRenderPipelineState> wanted = wounds ? r.woundPipelines_[m.alphaMode == AlphaMode::Mask][reflects] : reflects ? r.reflectPipelines_[m.alphaMode == AlphaMode::Mask][skinned] : feedback ? r.feedbackPipeline_ : shine ? r.shinePipelines_[isVirtual][skinned] : m.water > 0 ? r.waterPipeline_ : m.filter && m.alphaMode == AlphaMode::Blend && !isVirtual ? r.tintPipelines_[skinned] : fades ? r.fadePipelines_[r.twoPasses_] : softEdge ? r.softEdgePipeline_ : r.pipelines_[int(m.alphaMode)][isVirtual][skinned];
        if (wanted != pipeline) [enc setRenderPipelineState:pipeline = wanted];
        if (index != material) {
            material = index;
            MaterialUniforms u{};
            const Vec2 shift = shiftNow(m, r.time_, r.quality_.calm);
            u.shift[0] = shift.x, u.shift[1] = shift.y;
            u.baseColor = v4(colorNow(m, r.time_, r.quality_.calm)), u.virtualRect = v4(m.virtualRect);
            u.reflection = v4(screenColor(m.reflection), m.water), u.mirror = v4(screenColor(m.mirror)), u.grazing = v4(m.grazing), u.grazingShine = v4(m.grazingShine);
            u.alphaCutoff = softEdge ? 0.02f : m.alphaCutoff, u.lit = m.unlit ? 0 : 1, u.twoSided = m.twoSided ? 1 : 0;
            u.litByVertex = m.litByVertex ? 1 : 0, u.vertexScale = m.litByVertex ? kBakedScale : 1, u.glow = m.glow, u.sky = m.sky ? 1 : 0, u.nearFade = m.nearFade > 0 ? m.nearFade : 1e9f;
            u.softDepth = m.softDepth, u.sways = m.sways, u.reaches = m.reaches, u.edgeFade = m.edgeFade ? 1 : 0, u.textured = m.albedoTexture != kNone ? 1 : 0;
            u.shines = r.shares_[size_t(m.glare)], u.softEdge = softEdge ? 1 : 0;
            if (isVirtual) {
                const VirtualTextureInfo& v = g.streamer->info(m.virtualTexture);
                const uint32_t pool = g.streamer->poolOf(m.virtualTexture);
                u.virtualTexture = m.virtualTexture + 1;
                u.pagesWide = v.widthPages, u.lastLevel = float(v.levels - 1);
                u.pageSize = float(v.pageSize), u.pageBorder = float(v.border);
                u.poolSize = float(g.pagePools[pool].width);
                if (!feedback) {
                    [enc setFragmentTexture:g.pageTables[m.virtualTexture] atIndex:TexturePageTable];
                    [enc setFragmentTexture:g.pagePools[pool] atIndex:TexturePagePool];
                }
                if (reflects) {
                    [enc setFragmentTexture:g.shinePools[pool] atIndex:TextureShine];
                    [enc setFragmentTexture:r.around_ atIndex:TextureAround];
                    [enc setFragmentTexture:r.aroundBefore_ atIndex:TextureAroundBefore];
                }
            } else if (!feedback) {
                [enc setFragmentTexture:m.albedoTexture == kNone ? r.white_ : g.textures[m.albedoTexture] atIndex:TextureAlbedo];
                if (m.water > 0) {
                    for (int i = 0; i < 3; ++i) u.waterWaves[i] = v4(m.waterWaves[i]);
                    id<MTLTexture> all = r.quality_.reflections && m.waterAround < g.around.size() ? g.around[m.waterAround] : nil;
                    u.waterLevel = all ? float(std::clamp(m.waterRough - int(g.environment.around[m.waterAround].first), 0, int(all.mipmapLevelCount) - 1)) : -1;
                    [enc setFragmentTexture:all ? all : r.nothingAround_ atIndex:TextureAround];
                }
            }
            [enc setFragmentBytes:&u length:sizeof(u) atIndex:BufferMaterial];
            [enc setVertexBytes:&u length:sizeof(u) atIndex:BufferMaterial];
            [enc setCullMode:m.twoSided ? MTLCullModeNone : MTLCullModeBack];
            // For feedback, what is behind a fence should not vanish because of the fence.
            const bool writes = feedback ? m.alphaMode == AlphaMode::Opaque : m.alphaMode != AlphaMode::Blend;
            [enc setDepthStencilState:writes ? r.depthWrite_ : r.depthTest_];
        }
        if (int(mirror) != mirrored) {
            mirrored = mirror;
            [enc setFrontFacingWinding:mirrored ? MTLWindingClockwise : MTLWindingCounterClockwise];
        }
        if (meshIndex != mesh) {
            mesh = meshIndex;
            const GpuScene::Range& at = g.meshes[mesh];
            [enc setVertexBuffer:g.buffers[at.buffer] offset:at.vertexOffset atIndex:BufferVertices];
        }
        if (skinned) [enc setVertexBuffer:g.buffers[g.meshes[mesh].buffer] offset:g.meshes[mesh].skinOffset atIndex:BufferSkin];
    }
    // After bind() and draw() of the same: whether to draw it once more for what it reflects.
    bool mirror(uint32_t index, bool skinned) {
        if (!g.materials[index].mirrors() || g.materials[index].alphaMode != AlphaMode::Blend || !r.around_ || !r.mirrorPipelines_[skinned]) return false;
        [enc setRenderPipelineState:pipeline = r.mirrorPipelines_[skinned]];
        [enc setFragmentTexture:r.around_ atIndex:TextureAround];
        [enc setFragmentTexture:r.aroundBefore_ atIndex:TextureAroundBefore];
        return true;
    }
    void draw(uint32_t firstIndex, uint32_t indexCount, size_t instance, size_t count) {
        const GpuScene::Range& at = g.meshes[mesh];
        [enc setVertexBufferOffset:instance * sizeof(InstanceUniforms) atIndex:BufferInstances];
        if (!feedback) [enc setFragmentBufferOffset:instance * sizeof(InstanceUniforms) atIndex:BufferInstances];  // for reflectFragment
        [enc drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                        indexCount:indexCount
                         indexType:at.indexType
                       indexBuffer:g.buffers[at.buffer]
                 indexBufferOffset:at.indexOffset + NSUInteger(firstIndex) * (at.indexType == MTLIndexTypeUInt16 ? 2 : 4)
                     instanceCount:count];
    }
    // Quads that prepare() wrote into slot.sprites.
    void sprites(const std::vector<SpriteBatch>& batches) {
        if (batches.empty()) return;
        [enc setCullMode:MTLCullModeNone];
        [enc setDepthStencilState:r.depthTest_];
        [enc setVertexBuffer:slot.sprites offset:0 atIndex:BufferVertices];
        for (const SpriteBatch& b : batches) {
            id<MTLRenderPipelineState> wanted = b.filter ? r.filterPipeline_ : b.softDepth > 0 ? r.glowPipelines_[r.twoPasses_] : r.spritePipeline_;
            if (wanted != pipeline) [enc setRenderPipelineState:pipeline = wanted];
            if (b.softDepth > 0) [enc setFragmentBytes:&b.softDepth length:sizeof(float) atIndex:BufferMaterial];
            [enc setFragmentTexture:b.material == kNone ? r.effects_ : g.textures[g.materials[b.material].albedoTexture] atIndex:TextureAlbedo];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:NSUInteger(b.first) * 6 vertexCount:NSUInteger(b.count) * 6];
            if (b.filter && r.filteredBlackPipeline_) {
                [enc setRenderPipelineState:pipeline = r.filteredBlackPipeline_];
                [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:NSUInteger(b.first) * 6 vertexCount:NSUInteger(b.count) * 6];
            }
            if (!(r.shares_[size_t(b.glare)] > 0) || !(r.glareStrength_ > 0)) continue;
            const float shines = r.shares_[size_t(b.glare)];
            [enc setRenderPipelineState:pipeline = r.shineSpritePipeline_];
            [enc setFragmentBytes:&shines length:sizeof(shines) atIndex:BufferMaterial];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:NSUInteger(b.first) * 6 vertexCount:NSUInteger(b.count) * 6];
        }
        material = mesh = kNone;
    }
    // After everything solid.
    void thrown(const std::vector<ThrownDraw>& lights) {
        id<MTLRenderPipelineState> wanted = r.thrownPipelines_[r.twoPasses_];
        if (lights.empty() || !wanted) return;
        [enc setRenderPipelineState:pipeline = wanted];
        [enc setCullMode:MTLCullModeNone];
        static_assert(sizeof(Vec3) == 12, "packed_float3 in the shader");
        for (const ThrownDraw& t : lights) {
            if (t.corners.empty() || t.corners.size() > kMostThrownCorners) continue;
            ThrownUniforms u{};
            u.across = v4(t.across), u.up = v4(t.up), u.along = v4(t.along);
            u.turned[0] = v4(t.turned[0]), u.turned[1] = v4(t.turned[1]);
            u.color = v4(t.color, t.shades ? 1 : 0), u.fogged = simd_make_float4(t.fogged ? 1 : 0, 0, 0, 0);
            [enc setDepthStencilState:t.nearSides ? r.depthTest_ : r.depthBefore_];
            [enc setVertexBytes:t.corners.data() length:t.corners.size() * sizeof(Vec3) atIndex:BufferVertices];
            [enc setFragmentBytes:&u length:sizeof(u) atIndex:BufferMaterial];
            [enc setFragmentTexture:t.picture < g.textures.size() ? g.textures[t.picture] : r.white_ atIndex:TextureAlbedo];
            [enc setFragmentTexture:t.falloff < g.textures.size() ? g.textures[t.falloff] : r.white_ atIndex:TextureOther];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:t.corners.size()];
        }
        material = mesh = kNone;
    }
    void frame(int uniforms) {
        [enc setVertexBuffer:slot.uniforms offset:uniforms * kUniformStride atIndex:BufferFrame];
        [enc setFragmentBuffer:slot.uniforms offset:uniforms * kUniformStride atIndex:BufferFrame];
        [enc setVertexBuffer:slot.instances offset:0 atIndex:BufferInstances];
        [enc setFragmentBuffer:slot.instances offset:0 atIndex:BufferInstances];
        [enc setVertexBuffer:slot.joints offset:0 atIndex:BufferJoints];
        [enc setFragmentBuffer:slot.joints offset:0 atIndex:BufferJoints];  // for woundFragment
        [enc setFragmentSamplerState:r.sampler_ atIndex:SamplerRepeat];
        [enc setFragmentSamplerState:r.pageSampler_ atIndex:SamplerPages];
    }
};

// Films on screens. Each new picture goes into the oldest of a few copies of the texture, which no frame under way uses.
void MetalRenderer::showPictures(GpuScene& g, const DynamicFrame* dynamic) {
    if (!dynamic) return;
    // A game that starts again in the same level may have no film running there.
    for (auto& [texture, film] : g.films) {
        if (!film.shown || std::any_of(dynamic->pictures.begin(), dynamic->pictures.end(), [&, at = texture](const MovingPicture& p) { return p.texture == at; })) continue;
        g.textures[texture] = film.before;
        film.shown = false;
    }
    for (const MovingPicture& p : dynamic->pictures) {
        if (p.texture >= g.textures.size() || !p.pixels) continue;
        GpuScene::Film& film = g.films[p.texture];
        if (film.shown && film.stamp == p.stamp) continue;
        id<MTLTexture> now = g.textures[p.texture];
        const NSUInteger w = now.width, h = now.height;
        if (now.pixelFormat != MTLPixelFormatRGBA8Unorm && now.pixelFormat != MTLPixelFormatRGBA8Unorm_sRGB) continue;
        const NSUInteger levels = now.mipmapLevelCount;
        size_t bytes = 0;
        for (NSUInteger l = 0; l < levels; ++l) bytes += std::max<size_t>(1, w >> l) * std::max<size_t>(1, h >> l) * 4;
        if (p.pixels->size() != bytes) continue;
        static_assert(sizeof(film.copies) / sizeof(film.copies[0]) == size_t(kFramesInFlight) + 1);
        film.next = (film.next + 1) % (kFramesInFlight + 1);
        __strong id<MTLTexture>& copy = film.copies[film.next];
        if (!copy) {
            MTLTextureDescriptor* d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:now.pixelFormat width:w height:h mipmapped:NO];
            d.mipmapLevelCount = levels;
            d.storageMode = MTLStorageModeShared;
            d.usage = MTLTextureUsageShaderRead;
            copy = [device_ newTextureWithDescriptor:d];
        }
        if (!copy) continue;
        const uint8_t* from = p.pixels->data();
        for (NSUInteger l = 0; l < levels; ++l) {
            const NSUInteger lw = std::max<NSUInteger>(1, w >> l), lh = std::max<NSUInteger>(1, h >> l);
            [copy replaceRegion:MTLRegionMake2D(0, 0, lw, lh) mipmapLevel:l withBytes:from bytesPerRow:lw * 4];
            from += lw * lh * 4;
        }
        if (!film.before) film.before = now;
        g.textures[p.texture] = copy;
        film.stamp = p.stamp, film.shown = true;
    }
}

// Whether anything in view shines. After buildSprites().
bool MetalRenderer::glareInView(const GpuScene& g) const {
    const auto shines = [&](uint32_t material) { return shares_[size_t(g.materials[material].glare)] > 0; };
    for (uint32_t i : visible_.blended)
        if (shines(g.draws.items()[i].material)) return true;
    for (const auto* draws : {&g.dynamic.blended, &g.dynamic.viewBlended})
        for (const DynamicDraw& d : *draws)
            if (shines(d.material)) return true;
    for (const auto* batches : {&sprites_.decals, &sprites_.glows, &sprites_.sprites})
        for (const SpriteBatch& b : *batches)
            if (shares_[size_t(b.glare)] > 0) return true;
    return false;
}

// Decides what is visible and writes the frame's uniforms.
void MetalRenderer::prepare(GpuScene& g, const FrameCamera& cam, const DynamicFrame* dynamic, NSUInteger width,
                            NSUInteger height, FrameSlot& slot) {
    const float aspect = float(width) / float(std::max<NSUInteger>(1, height));
    viewProjection_ = perspectiveReversedInfinite(cam.fovY, aspect, cam.nearPlane) * cam.view;
    eye_ = cam.eye, time_ = cam.time;
    g.draws.cull(viewProjection_, cam.eye, visible_, kMinDrawSize);
    static const DynamicFrame nothing;
    g.dynamic.cull(dynamic ? *dynamic : nothing, viewProjection_, cam.eye);
    stats_.behindWalls = 0;
    if (skipBehindWalls_) {
        const CFTimeInterval from = CACurrentMediaTime();
        if (g.walls.leaveOut(viewProjection_, cam.eye, cam.nearPlane, g.draws, visible_, g.dynamic)) wallTimes_.add((CACurrentMediaTime() - from) * 1000);
        stats_.behindWalls = g.walls.leftOut();
    }
    mergeBlended(g.draws, visible_, &g.dynamic, cam.eye, blended_);

    // Static instances first, in the order of visible_, then all dynamic ones.
    const size_t still = visible_.solid.size() + visible_.blended.size();
    const size_t moving = dynamic ? dynamic->world.size() + dynamic->viewModel.size() : 0;
    auto grow = [&](__strong id<MTLBuffer>& b, size_t bytes) {
        if (b.length < bytes) b = [device_ newBufferWithLength:bytes * 3 / 2 options:MTLResourceStorageModeShared];
    };
    grow(slot.instances, std::max<size_t>(1, still + moving) * sizeof(InstanceUniforms));
    grow(slot.joints, std::max<size_t>(1, dynamic ? dynamic->joints.size() * sizeof(PaletteMatrix) + dynamic->wounds.size() * sizeof(Vec4) : 0));
    if (slot.instances) {
        auto* out = static_cast<InstanceUniforms*>(slot.instances.contents);
        for (uint32_t i : visible_.solid) *out++ = g.instances[i];
        for (uint32_t i : visible_.blended) *out++ = g.instances[i];
        for (uint32_t i = 0; i < moving; ++i) {
            const DynamicInstance& d = DynamicDraws::instance(*dynamic, i);
            // What is held in the hands has the light of the eye, which does not jump when it moves.
            const bool world = i < dynamic->world.size(), seen = !world || lengthSq(g.dynamic.middles[i]) > 0;
            const PlaceLight light = seen ? lightOnMoving(g.light.get(), g.environment, world ? g.dynamic.middles[i] : cam.eye, !world, length(g.dynamic.middles[i] - cam.eye), d.portrait, leastLight(d), d.ownLamps) : PlaceLight();
            *out = instanceUniforms(d.transform, screenColor(d.tint), d.firstJoint, &light);
            out->firstWound = uint32_t(dynamic->joints.size() * 3) + d.firstWound, out->woundCount = d.woundCount, out->wounded = d.wounded;
            ++out;
        }
    }
    if (slot.joints && dynamic && !dynamic->joints.empty())
        memcpy(slot.joints.contents, dynamic->joints.data(), dynamic->joints.size() * sizeof(PaletteMatrix));
    if (slot.joints && dynamic && !dynamic->wounds.empty())
        memcpy(static_cast<char*>(slot.joints.contents) + dynamic->joints.size() * sizeof(PaletteMatrix), dynamic->wounds.data(), dynamic->wounds.size() * sizeof(Vec4));

    static const std::vector<Sprite> none;
    buildSprites(dynamic ? dynamic->sprites : none, g.materials, cam.view, viewProjection_, cam.eye, cam.nearPlane, sprites_, quality_, cam.fovY);
    addGlows(g.draws.glows(), g.dynamic.glows, g.materials, cam.view, viewProjection_, cam.eye, sprites_);
    if (sprites_.quads()) {
        grow(slot.sprites, sprites_.vertices.size() * sizeof(SpriteVertex));
        if (slot.sprites) memcpy(slot.sprites.contents, sprites_.vertices.data(), sprites_.vertices.size() * sizeof(SpriteVertex));
        else sprites_ = SpriteQuads();
    }

    const Environment& env = g.environment;
    FrameUniforms u{};
    u.eye = v4(cam.eye, cam.time);
    u.viewProjection = toSimd(viewProjection_);
    u.toSun = v4(normalize(-env.sunDirection)), u.sunColor = v4(env.sunColor);
    Look look = g.look.update(env, cam.eye, cam.time, dynamic);
    if (dynamic && dynamic->screen.lookShare > 0) look = mix(look, dynamic->screen.look, std::min(dynamic->screen.lookShare, 1.0f));
    const FinishTerms f = finishTerms(look, quality_);
    throwLights(g.thrown, dynamic, look, quality_, cam.time, viewProjection_, cam.eye, cam.fovY, thrown_);
    // It needs a way to the screen that is not tried before the picture itself has been seen to work.
    const bool way = glarePipeline_ && screenPipeline_ && screenPicturePipeline_ && !shared_->screenFailed && (twoPasses_ || shared_->onePassWorked);
    for (Glare how : {Glare::None, Glare::Light, Glare::Particle, Glare::Sky}) shares_[size_t(how)] = glareShare(how, look);
    glareStrength_ = quality_.glare && way && glareInView(g) ? glareStrength(look) * quality_.extras : 0;
    focus_ = focusTerms(look, quality_.focus && way && focusPipeline_, uint32_t(height)), nearPlane_ = cam.nearPlane;
    u.fogColor = v4(f.look.fogColor, f.look.exposure);
    u.fog = simd_make_float4(f.look.fogStart, std::max(0.0f, f.look.fogEnd), f.fog ? f.look.fogDensity : 0, f.graded ? 1 : 0);
    const GradingTerms& t = f.grading;
    u.shadow = v4(t.shadow, t.desaturate), u.midtone = v4(t.midtone), u.highlight = v4(t.highlight);
    u.less = v4(f.less), u.wind = quality_.wind(), u.lift = f.lift;
    u.bend = v4(t.bend, t.from), u.bendGain = v4(t.bendGain, f.bend);
    u.dodge = v4(t.dodge), u.burn = v4(t.burn), u.burnOffset = v4(t.burnOffset), u.toe = v4(t.toe, kToeTo);
    u.gain = v4(t.gain), u.under = v4(f.under, kUnderGlow);
    clear_ = finishColor(screenColor(env.skyColor), 0, 0, true, f);
    if (dynamic) {
        static_assert(sizeof(u.rings) == kMostRings * sizeof(u.rings[0]), "as many as in the shader");
        const size_t rings = std::min(dynamic->rings.size(), kMostRings);
        for (size_t i = 0; i < rings; ++i) u.rings[i] = v4(dynamic->rings[i]);
        u.ringCount = float(rings);
    }
    const auto aroundOf = [&](uint32_t i) -> id<MTLTexture> { return quality_.reflections && i < g.around.size() ? g.around[i] : nil; };
    around_ = aroundOf(look.around), aroundBefore_ = aroundOf(look.aroundBefore);
    // With only one of the two, that one counts from the start.
    float share = look.aroundShare;
    if (!around_ || !aroundBefore_ || around_ == aroundBefore_) share = 1;
    if (around_) {
        const auto& all = g.environment.around;
        if (!aroundBefore_) aroundBefore_ = around_;
        u.around = simd_make_float4(float(all[look.around].first), share < 1 ? float(all[look.aroundBefore].first) : 0, share, 0);
    }
    u.around.w = clampf(quality_.extras, 0, 1);
    u.derivativeScale = 1;
    uint8_t* uniforms = static_cast<uint8_t*>(slot.uniforms.contents);
    memcpy(uniforms + UniformsWorld * kUniformStride, &u, sizeof(u));
    if (dynamic) {
        const float near = dynamic->viewModelNear > 0 ? dynamic->viewModelNear : cam.nearPlane * 0.25f;
        u.viewProjection = toSimd(perspectiveReversedInfinite(dynamic->viewModelFovY, aspect, near) * cam.view);
    }
    memcpy(uniforms + UniformsViewModel * kUniformStride, &u, sizeof(u));
    const Vec2 shift = feedbackOffset(g.turn);
    Mat4 vp = viewProjection_;
    for (int c = 0; c < 4; ++c) {
        vp.at(0, c) += vp.at(3, c) * shift.x * 2 * float(kFeedbackScale) / float(std::max<NSUInteger>(1, width));
        vp.at(1, c) += vp.at(3, c) * shift.y * 2 * float(kFeedbackScale) / float(std::max<NSUInteger>(1, height));
    }
    u.viewProjection = toSimd(vp);
    u.derivativeScale = 1 / float(kFeedbackScale);
    memcpy(uniforms + UniformsFeedback * kUniformStride, &u, sizeof(u));
}

// Now and then draws the page numbers into a small picture that streamPages() reads a few frames later.
void MetalRenderer::encodeFeedback(id<MTLCommandBuffer> cmd, GpuScene& g, NSUInteger width, NSUInteger height, FrameSlot& slot) {
    if (!g.streamer || !slot.instances || g.frame++ % kFeedbackEvery || g.feedback->state != 0) return;
    PageFeedback& f = *g.feedback;
    const NSUInteger w = std::max<NSUInteger>(1, width / kFeedbackScale), h = std::max<NSUInteger>(1, height / kFeedbackScale);
    if (f.width != w || f.height != h) {
        auto target = [&](MTLPixelFormat format) {
            MTLTextureDescriptor* d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format width:w height:h mipmapped:NO];
            d.usage = MTLTextureUsageRenderTarget;
            d.storageMode = MTLStorageModePrivate;
            return [device_ newTextureWithDescriptor:d];
        };
        f.pages = target(MTLPixelFormatRG32Uint);
        f.depth = target(kDepthFormat);
        f.result = [device_ newBufferWithLength:alignUp(w * 8, 256) * h options:MTLResourceStorageModeShared];
        f.width = w, f.height = h;
    }
    if (!f.pages || !f.depth || !f.result) {
        f.width = 0;
        return;
    }
    MTLRenderPassDescriptor* d = [MTLRenderPassDescriptor renderPassDescriptor];
    d.colorAttachments[0].texture = f.pages;
    d.colorAttachments[0].loadAction = MTLLoadActionClear;
    d.colorAttachments[0].storeAction = MTLStoreActionStore;
    d.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 0);
    d.depthAttachment.texture = f.depth;
    d.depthAttachment.loadAction = MTLLoadActionClear;
    d.depthAttachment.storeAction = MTLStoreActionDontCare;
    d.depthAttachment.clearDepth = 0;
    id<MTLRenderCommandEncoder> enc = [cmd renderCommandEncoderWithDescriptor:d];
    Pass pass{*this, g, enc, slot};
    pass.feedback = true;
    pass.frame(UniformsFeedback);
    for (size_t i = 0; i < visible_.solid.size(); ++i) {
        const DrawItem& item = g.draws.items()[visible_.solid[i]];
        pass.bind(item.material, item.mesh, item.mirrored, false);
        pass.draw(item.firstIndex, item.indexCount, i, 1);
    }
    [enc endEncoding];
    id<MTLBlitCommandEncoder> blit = [cmd blitCommandEncoder];
    [blit copyFromTexture:f.pages
                     sourceSlice:0
                     sourceLevel:0
                    sourceOrigin:MTLOriginMake(0, 0, 0)
                      sourceSize:MTLSizeMake(w, h, 1)
                        toBuffer:f.result
               destinationOffset:0
          destinationBytesPerRow:alignUp(w * 8, 256)
        destinationBytesPerImage:alignUp(w * 8, 256) * h];
    [blit endEncoding];
    f.state = 1, ++g.turn;
    std::shared_ptr<PageFeedback> keep = g.feedback;
    [cmd addCompletedHandler:^(id<MTLCommandBuffer> c) {
        keep->state = c.status == MTLCommandBufferStatusCompleted ? 2 : 0;
    }];
}

void MetalRenderer::encodeScene(id<MTLCommandBuffer> cmd, MTLRenderPassDescriptor* target, const GpuScene& g, const DynamicFrame* dynamic,
                                NSUInteger width, NSUInteger height, FrameSlot& slot) {
    const auto& items = g.draws.items();
    const DynamicDraws& moving = g.dynamic;
    const size_t still = visible_.solid.size() + visible_.blended.size();
    stats_ = {still + moving.instances, items.size() + (dynamic ? dynamic->world.size() + dynamic->viewModel.size() : 0), 0, 0,
              shared_->gpuMs.load()};
    stats_.sceneBytes = g.bytes;
    stats_.sprites = sprites_.quads();
    stats_.glare = quality_.glare, stats_.thrown = quality_.thrown, stats_.reflections = quality_.reflections;
    for (const auto* pools : {&g.pagePools, &g.shinePools})
        for (id<MTLTexture> t : *pools) stats_.poolBytes += t.allocatedSize;
    if (g.streamer) {
        const PageStreamer::Stats s = g.streamer->stats();
        stats_.pagesLoaded = s.loaded, stats_.pagesWaiting = s.waiting, stats_.pagesMissing = s.missing, stats_.pagesAtRest = s.atRest, stats_.sharpness = s.sharpness;
    }
    if (!slot.instances || !slot.joints) return [[cmd renderCommandEncoderWithDescriptor:target] endEncoding];

    const MTLStoreAction lastStore = target.colorAttachments[0].storeAction, lastDepth = target.depthAttachment.storeAction;
    if (twoPasses_) {
        // Those of a view may be of a kind that cannot be kept from one pass to the next.
        const auto own = [&](id<MTLTexture> __strong& t, MTLPixelFormat format) {
            if (!t || t.width != width || t.height != height) {
                MTLTextureDescriptor* d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format width:width height:height mipmapped:NO];
                d.usage = MTLTextureUsageRenderTarget, d.storageMode = MTLStorageModePrivate;
                d.textureType = MTLTextureType2DMultisample, d.sampleCount = kSamples;
                t = [device_ newTextureWithDescriptor:d];
            }
            return t;
        };
        if (id<MTLTexture> color = own(color_, kColorFormat), depth = own(depth_, kDepthFormat); color && depth)
            target.colorAttachments[0].texture = color, target.depthAttachment.texture = depth;
        target.colorAttachments[0].storeAction = target.colorAttachments[1].storeAction = MTLStoreActionStore;
        target.depthAttachment.storeAction = MTLStoreActionStore;
    }
    Pass pass{*this, g, [cmd renderCommandEncoderWithDescriptor:target], slot};
    auto count = [&](uint32_t indices, size_t n) { ++stats_.drawCalls, stats_.triangles += indices / 3 * n; };
    auto drawDynamic = [&](const DynamicDraw& d) {
        const Glare glare = g.materials[d.material].glare;
        if (glare != Glare::Sky) {
            pass.bind(d.material, d.mesh, d.mirrored, d.skinned, false, d.wounds);
            pass.draw(d.firstIndex, d.indexCount, still + d.instance, 1);
            count(d.indexCount, 1);
        }
        if (pass.mirror(d.material, d.skinned)) pass.draw(d.firstIndex, d.indexCount, still + d.instance, 1), count(d.indexCount, 1);
        if (!(glareStrength_ > 0) || !(shares_[size_t(glare)] > 0)) return;
        pass.bind(d.material, d.mesh, d.mirrored, d.skinned, true);
        pass.draw(d.firstIndex, d.indexCount, still + d.instance, 1);
        count(d.indexCount, 1);
    };
    auto viewport = [&](double from, double to) { [pass.enc setViewport:{0, 0, double(width), double(height), from, to}]; };
    const bool viewModels = !moving.viewSolid.empty() || !moving.viewBlended.empty();
    if (viewModels) viewport(0, kViewModelDepth);

    pass.frame(UniformsWorld);
    const std::vector<uint32_t>& solid = visible_.solid;
    for (size_t i = 0; i < solid.size();) {
        const DrawItem& item = items[solid[i]];
        size_t n = 1;
        while (i + n < solid.size() && g.draws.sameDraw(solid[i], solid[i + n])) ++n;
        pass.bind(item.material, item.mesh, item.mirrored, false);
        pass.draw(item.firstIndex, item.indexCount, i, n);
        count(item.indexCount, n);
        i += n;
    }
    for (const DynamicDraw& d : moving.solid) drawDynamic(d);
    auto drawSprites = [&](const std::vector<SpriteBatch>& batches) {
        pass.sprites(batches);
        for (const SpriteBatch& b : batches) count(b.count * 6, 1);
    };
    drawSprites(sprites_.decals);
    if (twoPasses_) {
        [pass.enc endEncoding];
        target.colorAttachments[0].loadAction = target.colorAttachments[1].loadAction = target.depthAttachment.loadAction = MTLLoadActionLoad;
        target.colorAttachments[0].storeAction = lastStore;
        target.colorAttachments[1].storeAction = MTLStoreActionDontCare, target.depthAttachment.storeAction = lastDepth;
        // The pipelines still want something to write to; what is there does not matter.
        target.colorAttachments[1].texture = spare_, target.colorAttachments[1].loadAction = MTLLoadActionDontCare;
        pass.enc = [cmd renderCommandEncoderWithDescriptor:target];
        pass.pipeline = nil, pass.material = pass.mesh = kNone, pass.mirrored = -1;
        [pass.enc setFragmentTexture:behind_ atIndex:TextureBehind];
        if (viewModels) viewport(0, kViewModelDepth);
        pass.frame(UniformsWorld);
    }
    pass.thrown(thrown_);
    stats_.drawCalls += thrown_.size();
    // Static blended draws appear in blended_ in the same order as in visible_.
    size_t next = solid.size();
    for (const BlendedDraw& b : blended_) {
        if (b.dynamic) {
            drawDynamic(moving.blended[b.index]);
            continue;
        }
        const DrawItem& item = items[b.index];
        const Glare glare = g.materials[item.material].glare;
        ++next;
        if (glare != Glare::Sky) {
            pass.bind(item.material, item.mesh, item.mirrored, false);
            pass.draw(item.firstIndex, item.indexCount, next - 1, 1);
            count(item.indexCount, 1);
        }
        if (pass.mirror(item.material, false)) pass.draw(item.firstIndex, item.indexCount, next - 1, 1), count(item.indexCount, 1);
        if (!(glareStrength_ > 0) || !(shares_[size_t(glare)] > 0)) continue;
        pass.bind(item.material, item.mesh, item.mirrored, false, true);
        pass.draw(item.firstIndex, item.indexCount, next - 1, 1);
        count(item.indexCount, 1);
    }
    drawSprites(sprites_.glows);
    drawSprites(sprites_.sprites);
    if (!viewModels) return [pass.enc endEncoding];
    viewport(kViewModelDepth, 1);
    pass.frame(UniformsViewModel);
    for (const DynamicDraw& d : moving.viewSolid) drawDynamic(d);
    for (const DynamicDraw& d : moving.viewBlended) drawDynamic(d);
    [pass.enc endEncoding];
}

void MetalRenderer::finish(id<MTLCommandBuffer> cmd, const std::shared_ptr<GpuScene>& scene) {
    dispatch_semaphore_t sem = inFlight_;
    auto shared = shared_;
    auto keep = scene;  // the GPU may still be reading it when the app switches levels
    const bool first = scene && !twoPasses_ && !shared->onePassWorked, pretend = testFail_;
    const bool later = scene && !twoPasses_ && shared->onePassWorked, pretendLater = testLate_;
    const bool screen = screenUsed_ && !shared->screenWorked;
    screenUsed_ = false;
    [cmd addCompletedHandler:^(id<MTLCommandBuffer> c) {
        shared->gpuMs = (c.GPUEndTime - c.GPUStartTime) * 1000;
        shared->gpuTimes.add((c.GPUEndTime - c.GPUStartTime) * 1000);
        if (first && pretend) {
            std::lock_guard<std::mutex> l(shared->lock);
            shared->onePassError = "as asked for a test", shared->onePassFailed = true;
        } else if (first && c.status == MTLCommandBufferStatusCompleted) {
            shared->onePassWorked = true;
        }
        // Two passes need more memory still, so they are no help when that ran out.
        const bool failed = c.status == MTLCommandBufferStatusError && c.error.code != MTLCommandBufferErrorNotPermitted && c.error.code != MTLCommandBufferErrorOutOfMemory;
        if (later && !shared->onePassLate && (failed || pretendLater)) {
            std::lock_guard<std::mutex> l(shared->lock);
            shared->onePassError = failed ? describe(c.error, "GPU error") : "as asked for a test";
            shared->onePassLate = true;
        }
        if (screen && c.status == MTLCommandBufferStatusCompleted) shared->screenWorked = true;
        if (c.status == MTLCommandBufferStatusError) {
            if (keep) keep->pagesLost = true;  // if it had any to copy
            if (screen && !shared->screenWorked && c.error.code != MTLCommandBufferErrorNotPermitted) shared->screenFailed = true;
            if (first && !shared->onePassWorked && c.error.code != MTLCommandBufferErrorNotPermitted) {
                std::lock_guard<std::mutex> l(shared->lock);
                shared->onePassError = describe(c.error, "GPU error"), shared->onePassFailed = true;
            } else
            // One that came too late, on the way to the background, is nothing to tell.
            if (c.error.code != MTLCommandBufferErrorNotPermitted) {
                std::lock_guard<std::mutex> l(shared->lock);
                shared->error = describe(c.error, "GPU error");
            }
        }
        dispatch_semaphore_signal(sem);
    }];
    [cmd commit];
}

std::string MetalRenderer::lastGpuError() {
    std::lock_guard<std::mutex> l(shared_->lock);
    return shared_->error;
}

std::string MetalRenderer::onePassLateError() const {
    if (!shared_->onePassLate) return {};
    std::lock_guard<std::mutex> l(shared_->lock);
    return shared_->onePassError;
}

void MetalRenderer::checkFirstFrame() {
    if (twoPasses_ || !shared_->onePassFailed) return;
    std::lock_guard<std::mutex> l(shared_->lock);
    onePassFailure_ = "the first frame failed: " + shared_->onePassError;
    twoPasses_ = true;
}

// Draws a few pixels the way the game does and looks at the result: a GPU or driver could also do it wrongly without
// saying so.
std::string MetalRenderer::tryOnePass(id<MTLLibrary> lib) {
    constexpr NSUInteger size = 4;
    NSError* e = nil;
    auto pipeline = [&](NSString* fragment) {
        MTLRenderPipelineDescriptor* d = [MTLRenderPipelineDescriptor new];
        d.vertexFunction = [lib newFunctionWithName:@"tryVertex"];
        d.fragmentFunction = [lib newFunctionWithName:fragment];
        d.rasterSampleCount = kSamples;
        d.colorAttachments[0].pixelFormat = kColorFormat;
        d.colorAttachments[1].pixelFormat = kBehindFormat;
        return d.vertexFunction && d.fragmentFunction ? [device_ newRenderPipelineStateWithDescriptor:d error:&e] : nil;
    };
    id<MTLRenderPipelineState> write = pipeline(@"tryWrite"), read = pipeline(@"tryRead");
    if (!write || !read) return describe(e, "the pipelines cannot be made");
    auto texture = [&](MTLPixelFormat format, bool many, MTLStorageMode mode) {
        MTLTextureDescriptor* d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format width:size height:size mipmapped:NO];
        d.usage = MTLTextureUsageRenderTarget, d.storageMode = mode;
        if (many) d.textureType = MTLTextureType2DMultisample, d.sampleCount = kSamples;
        return [device_ newTextureWithDescriptor:d];
    };
    id<MTLTexture> result = texture(kColorFormat, false, MTLStorageModePrivate);
    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = texture(kColorFormat, true, MTLStorageModePrivate);
    pass.colorAttachments[0].resolveTexture = result;
    pass.colorAttachments[0].loadAction = MTLLoadActionClear;
    pass.colorAttachments[0].storeAction = MTLStoreActionMultisampleResolve;
    pass.colorAttachments[1].texture = texture(kBehindFormat, true, kOnlyInTiles);
    pass.colorAttachments[1].loadAction = MTLLoadActionClear;
    pass.colorAttachments[1].storeAction = MTLStoreActionDontCare;
    const NSUInteger row = 256;
    id<MTLBuffer> back = [device_ newBufferWithLength:row * size options:MTLResourceStorageModeShared];
    id<MTLCommandBuffer> cmd = [queue_ commandBuffer];
    if (!result || !pass.colorAttachments[0].texture || !pass.colorAttachments[1].texture || !back || !cmd) return "no memory for the trial";
    id<MTLRenderCommandEncoder> enc = [cmd renderCommandEncoderWithDescriptor:pass];
    if (!enc) return "the pass cannot be made";
    for (id<MTLRenderPipelineState> p : {write, read}) {
        [enc setRenderPipelineState:p];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    }
    [enc endEncoding];
    id<MTLBlitCommandEncoder> blit = [cmd blitCommandEncoder];
    [blit copyFromTexture:result
                     sourceSlice:0
                     sourceLevel:0
                    sourceOrigin:MTLOriginMake(0, 0, 0)
                      sourceSize:MTLSizeMake(size, size, 1)
                        toBuffer:back
               destinationOffset:0
          destinationBytesPerRow:row
        destinationBytesPerImage:row * size];
    [blit endEncoding];
    [cmd commit];
    [cmd waitUntilCompleted];
    if (cmd.status != MTLCommandBufferStatusCompleted) return describe(cmd.error, "the trial failed");
    const uint8_t* bgra = static_cast<const uint8_t*>(back.contents);
    for (NSUInteger y = 0; y < size; ++y)
        for (NSUInteger x = 0; x < size; ++x)
            if (const uint8_t* p = bgra + y * row + x * 4; std::abs(int(p[2]) - 191) > 2 || p[1] != 255)
                return "the trial shows " + std::to_string(int(p[2])) + " and " + std::to_string(int(p[1])) + " for 191 and 255";
    return {};
}

bool MetalRenderer::prepareFocus() {
    if (focusPipeline_) return true;
    if (![device_ supportsFamily:MTLGPUFamilyApple3]) return false;  // it has to resolve depths
    id<MTLLibrary> lib = [device_ newDefaultLibrary];
    MTLRenderPipelineDescriptor* d = [MTLRenderPipelineDescriptor new];
    d.vertexFunction = [lib newFunctionWithName:@"screenVertex"], d.fragmentFunction = [lib newFunctionWithName:@"screenFocusFragment"];
    d.colorAttachments[0].pixelFormat = kColorFormat;
    NSError* e = nil;
    if (d.vertexFunction && d.fragmentFunction) focusPipeline_ = [device_ newRenderPipelineStateWithDescriptor:d error:&e];
    return focusPipeline_ != nil;
}

// Where nothing is drawn, nothing is near.
void MetalRenderer::attachBehind(MTLRenderPassDescriptor* pass, NSUInteger width, NSUInteger height) {
    const bool kept = behind_ && (behind_.usage & MTLTextureUsageShaderRead);
    if (!behind_ || behind_.width != width || behind_.height != height || kept != twoPasses_) {
        color_ = depth_ = spare_ = nil;
        MTLTextureDescriptor* d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:kBehindFormat width:width height:height mipmapped:NO];
        d.usage = twoPasses_ ? MTLTextureUsage(MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead) : MTLTextureUsageRenderTarget;
        d.storageMode = twoPasses_ ? MTLStorageModePrivate : kOnlyInTiles;
        d.textureType = MTLTextureType2DMultisample, d.sampleCount = kSamples;
        behind_ = [device_ newTextureWithDescriptor:d];
        d.usage = MTLTextureUsageRenderTarget, d.storageMode = kOnlyInTiles;
        if (twoPasses_) spare_ = [device_ newTextureWithDescriptor:d];
    }
    pass.colorAttachments[1].texture = behind_;
    pass.colorAttachments[1].loadAction = MTLLoadActionClear;
    pass.colorAttachments[1].storeAction = MTLStoreActionDontCare;
    pass.colorAttachments[1].clearColor = MTLClearColorMake(65000, 0, 0, 0);
}

id<MTLTexture> MetalRenderer::takeAside(MTLRenderPassDescriptor* pass, const DynamicFrame* dynamic, NSUInteger width, NSUInteger height) {
    screenUsed_ = false;
    if (!((dynamic && dynamic->screen.active()) || glareStrength_ > 0 || focus_.most > 0) || !screenPipeline_ || !screenPicturePipeline_ || shared_->screenFailed) {
        if (aside_ && ++asideUnused_ > 1800) aside_ = glare_[0] = glare_[1] = depthAside_ = nil;  // up to 17 MB
        return nil;
    }
    id<MTLTexture> target = pass.colorAttachments[0].resolveTexture;
    if (!target) return nil;
    if (!aside_ || aside_.width != width || aside_.height != height) {
        MTLTextureDescriptor* d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:kColorFormat width:width height:height mipmapped:YES];
        d.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead, d.storageMode = MTLStorageModePrivate;
        aside_ = [device_ newTextureWithDescriptor:d];
        if (!aside_) return nil;
    }
    asideUnused_ = 0, screenUsed_ = true;
    pass.colorAttachments[0].resolveTexture = aside_;
    if (focus_.most > 0) {
        if (!depthAside_ || depthAside_.width != width || depthAside_.height != height) {
            MTLTextureDescriptor* d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:kDepthFormat width:width height:height mipmapped:NO];
            d.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead, d.storageMode = MTLStorageModePrivate;
            depthAside_ = [device_ newTextureWithDescriptor:d];
        }
        if (depthAside_) pass.depthAttachment.resolveTexture = depthAside_, pass.depthAttachment.storeAction = MTLStoreActionMultisampleResolve;
        else focus_ = {};
    }
    return target;
}

void MetalRenderer::encodeGlare(id<MTLCommandBuffer> cmd) {
    const NSUInteger w = glareSide(uint32_t(aside_.width)), h = glareSide(uint32_t(aside_.height));
    for (id<MTLTexture> __strong& t : glare_) {
        if (t && t.width == w && t.height == h) continue;
        MTLTextureDescriptor* d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:kColorFormat width:w height:h mipmapped:NO];
        d.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead, d.storageMode = MTLStorageModePrivate;
        t = [device_ newTextureWithDescriptor:d];
    }
    if (!glare_[0] || !glare_[1]) {
        glareStrength_ = 0;
        return;
    }
    const auto step = [&](id<MTLRenderPipelineState> pipeline, id<MTLTexture> from, id<MTLTexture> to, float x, float y) {
        MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
        pass.colorAttachments[0].texture = to;
        pass.colorAttachments[0].loadAction = MTLLoadActionDontCare;
        pass.colorAttachments[0].storeAction = MTLStoreActionStore;
        id<MTLRenderCommandEncoder> enc = [cmd renderCommandEncoderWithDescriptor:pass];
        GlareUniforms u{};
        u.step = simd_make_float2(x, y);
        [enc setRenderPipelineState:pipeline];
        [enc setFragmentTexture:from atIndex:TextureScene];
        [enc setFragmentBytes:&u length:sizeof(u) atIndex:BufferMaterial];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [enc endEncoding];
        ++stats_.drawCalls;
    };
    const float apart = glareStep(uint32_t(h));
    step(glarePipeline_, aside_, glare_[0], 0, 0);
    step(glareBlurPipeline_, glare_[0], glare_[1], apart / float(w), 0);
    step(glareBlurPipeline_, glare_[1], glare_[0], 0, apart / float(h));
}

void MetalRenderer::encodeScreen(id<MTLCommandBuffer> cmd, id<MTLTexture> target, const GpuScene& g, const ScreenEffects& e) {
    if (glareStrength_ > 0) encodeGlare(cmd);
    const float most = float(aside_.mipmapLevelCount - 1), blur = clampf(e.blur, 0, most);
    const bool focused = focus_.most > 0;
    if (blur > 0.01f || focused) {
        id<MTLBlitCommandEncoder> blit = [cmd blitCommandEncoder];
        [blit generateMipmapsForTexture:aside_];
        [blit endEncoding];
    }
    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = target;
    pass.colorAttachments[0].loadAction = MTLLoadActionDontCare;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> enc = [cmd renderCommandEncoderWithDescriptor:pass];
    ScreenUniforms u{};
    u.levels = simd_make_float4(blur, e.radialReach, e.radialShare, clampf(e.drained, 0, 1));
    u.places = simd_make_float4(e.doubleVision.x, e.doubleVision.y, e.radialAt.x, e.radialAt.y);
    if (focused) {
        const bool hands = !g.dynamic.viewSolid.empty() || !g.dynamic.viewBlended.empty();
        u.focus = simd_make_float4(focus_.focus, focus_.byNear, focus_.byFar, focus_.most);
        u.depths = simd_make_float4((hands ? kViewModelDepth : 1) * nearPlane_, hands ? kViewModelDepth : 1, focus_.tall, 0);
        [enc setFragmentTexture:depthAside_ atIndex:TextureDepth];
    }
    [enc setRenderPipelineState:focused ? focusPipeline_ : screenPipeline_];
    u.glare = simd_make_float4(glareStrength_, 0, 0, 0);
    [enc setFragmentTexture:aside_ atIndex:TextureScene];
    [enc setFragmentTexture:glareStrength_ > 0 ? glare_[0] : white_ atIndex:TextureGlare];
    [enc setFragmentBytes:&u length:sizeof(u) atIndex:BufferMaterial];
    [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    ++stats_.drawCalls;
    [enc setRenderPipelineState:screenPicturePipeline_];
    for (const ScreenPicture& p : e.pictures) {
        if (!drawable(p, g.textures.size())) continue;
        Vec2 c[4];
        screenCorners(p, float(target.width) / float(std::max<NSUInteger>(1, target.height)), c);
        ScreenPictureUniforms v{};
        v.corners[0] = simd_make_float4(c[0].x, c[0].y, c[1].x, c[1].y), v.corners[1] = simd_make_float4(c[2].x, c[2].y, c[3].x, c[3].y);
        v.rect = v4(p.rect), v.color = v4(p.color, p.strength);
        v.bend = p.bend, v.blur = blur, v.kind = (unsigned int)(p.kind), v.glare = glareStrength_;
        [enc setVertexBytes:&v length:sizeof(v) atIndex:BufferMaterial];
        [enc setFragmentBytes:&v length:sizeof(v) atIndex:BufferMaterial];
        [enc setFragmentTexture:g.textures[p.texture] atIndex:TextureAlbedo];
        [enc setFragmentTexture:p.other < g.textures.size() ? g.textures[p.other] : white_ atIndex:TextureOther];
        [enc drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4];
        ++stats_.drawCalls;
    }
    [enc endEncoding];
}

void MetalRenderer::draw(MTKView* view, const std::shared_ptr<GpuScene>& scene, const FrameCamera& camera,
                         const DynamicFrame* dynamic) {
    checkFirstFrame();
    const CFTimeInterval before = CACurrentMediaTime();
    dispatch_semaphore_wait(inFlight_, DISPATCH_TIME_FOREVER);
    view.clearDepth = 0;
    MTLRenderPassDescriptor* pass = view.currentRenderPassDescriptor;
    id<CAMetalDrawable> drawable = view.currentDrawable;
    waitedMs_ = (CACurrentMediaTime() - before) * 1000;
    id<MTLCommandBuffer> cmd = pass && drawable ? [queue_ commandBuffer] : nil;
    if (!cmd) {
        dispatch_semaphore_signal(inFlight_);
        return;
    }
    FrameSlot& slot = slots_[slot_ = (slot_ + 1) % kFramesInFlight];
    const NSUInteger width = drawable.texture.width, height = drawable.texture.height;
    if (scene) {
        showPictures(*scene, dynamic);
        prepare(*scene, camera, dynamic, width, height, slot);
        streamPages(cmd, *scene, dynamic, height, camera.fovY, slot);
        encodeFeedback(cmd, *scene, width, height, slot);
    }
    const Vec3 clear = scene ? clear_ : Vec3{0.15f, 0.15f, 0.17f};
    pass.colorAttachments[0].clearColor = MTLClearColorMake(clear.x, clear.y, clear.z, 1);
    attachBehind(pass, width, height);
    if (scene) {
        id<MTLTexture> screen = takeAside(pass, dynamic, width, height);
        encodeScene(cmd, pass, *scene, dynamic, width, height, slot);
        if (screen) encodeScreen(cmd, screen, *scene, dynamic ? dynamic->screen : ScreenEffects());
    }
    if (!scene) {
        [[cmd renderCommandEncoderWithDescriptor:pass] endEncoding];
        around_ = aroundBefore_ = nil;  // of the level that is gone: the next one needs the memory
    }
    [cmd presentDrawable:drawable];
    finish(cmd, scene);
}

std::vector<uint8_t> MetalRenderer::capture(const std::shared_ptr<GpuScene>& scene, const FrameCamera& camera,
                                            NSUInteger width, NSUInteger height, const DynamicFrame* dynamic) {
    if (!scene) return {};
    checkFirstFrame();
    auto target = [&](MTLPixelFormat f, bool msaa) {
        MTLTextureDescriptor* d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:f width:width height:height mipmapped:NO];
        d.usage = MTLTextureUsageRenderTarget;
        d.storageMode = MTLStorageModePrivate;
        if (msaa) d.textureType = MTLTextureType2DMultisample, d.sampleCount = kSamples;
        return [device_ newTextureWithDescriptor:d];
    };
    id<MTLTexture> resolved = target(kColorFormat, false);
    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = target(kColorFormat, true);
    pass.colorAttachments[0].resolveTexture = resolved;
    pass.colorAttachments[0].loadAction = MTLLoadActionClear;
    pass.colorAttachments[0].storeAction = MTLStoreActionMultisampleResolve;
    pass.depthAttachment.texture = target(kDepthFormat, true);
    pass.depthAttachment.loadAction = MTLLoadActionClear;
    pass.depthAttachment.storeAction = MTLStoreActionDontCare;
    pass.depthAttachment.clearDepth = 0;

    NSUInteger row = alignUp(width * 4, 256);
    id<MTLBuffer> readback = [device_ newBufferWithLength:row * height options:MTLResourceStorageModeShared];
    dispatch_semaphore_wait(inFlight_, DISPATCH_TIME_FOREVER);
    FrameSlot& slot = slots_[slot_ = (slot_ + 1) % kFramesInFlight];
    id<MTLCommandBuffer> cmd = [queue_ commandBuffer];
    showPictures(*scene, dynamic);
    prepare(*scene, camera, dynamic, width, height, slot);
    pass.colorAttachments[0].clearColor = MTLClearColorMake(clear_.x, clear_.y, clear_.z, 1);
    attachBehind(pass, width, height);
    streamPages(cmd, *scene, dynamic, height, camera.fovY, slot);
    id<MTLTexture> screen = takeAside(pass, dynamic, width, height);
    encodeScene(cmd, pass, *scene, dynamic, width, height, slot);
    if (screen) encodeScreen(cmd, screen, *scene, dynamic ? dynamic->screen : ScreenEffects());
    id<MTLBlitCommandEncoder> blit = [cmd blitCommandEncoder];
    [blit copyFromTexture:resolved
                     sourceSlice:0
                     sourceLevel:0
                    sourceOrigin:MTLOriginMake(0, 0, 0)
                      sourceSize:MTLSizeMake(width, height, 1)
                        toBuffer:readback
               destinationOffset:0
          destinationBytesPerRow:row
        destinationBytesPerImage:row * height];
    [blit endEncoding];
    finish(cmd, scene);
    [cmd waitUntilCompleted];
    if (cmd.status != MTLCommandBufferStatusCompleted || (testFail_ && !twoPasses_)) {
        const bool two = twoPasses_;
        checkFirstFrame();
        return two == twoPasses_ ? std::vector<uint8_t>() : capture(scene, camera, width, height, dynamic);
    }
    std::vector<uint8_t> out(width * height * 4);
    for (NSUInteger y = 0; y < height; ++y)
        memcpy(&out[y * width * 4], static_cast<const uint8_t*>(readback.contents) + y * row, width * 4);
    return out;
}
