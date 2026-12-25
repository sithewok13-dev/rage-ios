#import "MetalRenderer.h"

using namespace rage;

namespace {

NSUInteger alignUp(NSUInteger v, NSUInteger a) { return (v + a - 1) / a * a; }

simd_float4 v4(Vec3 v, float w = 0) { return simd_make_float4(v.x, v.y, v.z, w); }
simd_float4x4 toSimd(const Mat4& m) {
    simd_float4x4 r;
    memcpy(&r, m.m, sizeof(r));
    return r;
}

MTLPixelFormat pixelFormat(TextureFormat f, bool srgb) {
    if (f == TextureFormat::RGBA8) return srgb ? MTLPixelFormatRGBA8Unorm_sRGB : MTLPixelFormatRGBA8Unorm;
    if (@available(iOS 16.4, *)) switch (f) {
        case TextureFormat::RGBA8: break;
        case TextureFormat::BC1: return srgb ? MTLPixelFormatBC1_RGBA_sRGB : MTLPixelFormatBC1_RGBA;
        case TextureFormat::BC2: return srgb ? MTLPixelFormatBC2_RGBA_sRGB : MTLPixelFormatBC2_RGBA;
        case TextureFormat::BC3: return srgb ? MTLPixelFormatBC3_RGBA_sRGB : MTLPixelFormatBC3_RGBA;
        case TextureFormat::BC4: return MTLPixelFormatBC4_RUnorm;
        case TextureFormat::BC5: return MTLPixelFormatBC5_RGUnorm;
    }
    return MTLPixelFormatInvalid;
}

std::string describe(NSError* e, const char* fallback) {
    return e ? std::string(e.localizedDescription.UTF8String) : std::string(fallback);
}

}  // namespace

std::unique_ptr<MetalRenderer> MetalRenderer::create(id<MTLDevice> device, bool forbidBC, std::string& error) {
    if (!device) {
        error = "Metal is not available on this device.";
        return nullptr;
    }
    auto r = std::make_unique<MetalRenderer>();
    r->device_ = device;
    r->queue_ = [device newCommandQueue];
    r->uploadQueue_ = [device newCommandQueue];
    r->inFlight_ = dispatch_semaphore_create(kFramesInFlight);
    // Older iPhone GPUs cannot sample BC textures; those are expanded to RGBA8 on upload.
    if (@available(iOS 16.4, *)) r->nativeBC_ = !forbidBC && device.supportsBCTextureCompression;

    NSError* e = nil;
    id<MTLLibrary> lib = [device newDefaultLibrary];
    if (!lib) {
        error = "The app's shaders are missing.";
        return nullptr;
    }
    auto pipeline = [&](AlphaMode mode) -> id<MTLRenderPipelineState> {
        MTLFunctionConstantValues* values = [MTLFunctionConstantValues new];
        bool mask = mode == AlphaMode::Mask;
        [values setConstantValue:&mask type:MTLDataTypeBool atIndex:0];
        MTLRenderPipelineDescriptor* d = [MTLRenderPipelineDescriptor new];
        d.vertexFunction = [lib newFunctionWithName:@"sceneVertex"];
        d.fragmentFunction = [lib newFunctionWithName:@"sceneFragment" constantValues:values error:&e];
        if (!d.fragmentFunction) return nil;
        d.rasterSampleCount = kSamples;
        d.depthAttachmentPixelFormat = kDepthFormat;
        d.colorAttachments[0].pixelFormat = kColorFormat;
        if (mode == AlphaMode::Blend) {
            d.colorAttachments[0].blendingEnabled = YES;
            d.colorAttachments[0].sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
            d.colorAttachments[0].destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
            d.colorAttachments[0].sourceAlphaBlendFactor = MTLBlendFactorZero;
            d.colorAttachments[0].destinationAlphaBlendFactor = MTLBlendFactorOne;
        }
        return [device newRenderPipelineStateWithDescriptor:d error:&e];
    };
    r->opaque_ = pipeline(AlphaMode::Opaque);
    r->mask_ = pipeline(AlphaMode::Mask);
    r->blend_ = pipeline(AlphaMode::Blend);
    if (!r->opaque_ || !r->mask_ || !r->blend_) {
        error = describe(e, "Could not build the render pipelines.");
        return nullptr;
    }

    MTLDepthStencilDescriptor* ds = [MTLDepthStencilDescriptor new];
    ds.depthCompareFunction = MTLCompareFunctionGreater;  // reversed depth
    ds.depthWriteEnabled = YES;
    r->depthWrite_ = [device newDepthStencilStateWithDescriptor:ds];
    ds.depthWriteEnabled = NO;
    r->depthTest_ = [device newDepthStencilStateWithDescriptor:ds];

    MTLSamplerDescriptor* sd = [MTLSamplerDescriptor new];
    sd.minFilter = sd.magFilter = MTLSamplerMinMagFilterLinear;
    sd.mipFilter = MTLSamplerMipFilterLinear;
    sd.sAddressMode = sd.tAddressMode = MTLSamplerAddressModeRepeat;
    sd.maxAnisotropy = 4;
    r->sampler_ = [device newSamplerStateWithDescriptor:sd];

    for (FrameSlot& s : r->slots_) {
        s.uniforms = [device newBufferWithLength:sizeof(FrameUniforms) options:MTLResourceStorageModeShared];
        s.instances = [device newBufferWithLength:256 * sizeof(InstanceUniforms) options:MTLResourceStorageModeShared];
    }

    id<MTLCommandBuffer> cmd = [r->uploadQueue_ commandBuffer];
    id<MTLBlitCommandEncoder> blit = [cmd blitCommandEncoder];
    Texture white = makeTextureRGBA8("white", 1, 1, {255, 255, 255, 255});
    id<MTLBuffer> staging = [device newBufferWithLength:r->stagingSize(white) options:MTLResourceStorageModeShared];
    NSUInteger offset = 0;
    r->white_ = r->uploadTexture(white, blit, staging, offset);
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
    bool srgb = t.srgb && t.format != TextureFormat::BC4 && t.format != TextureFormat::BC5;
    TextureFormat f = native ? t.format : TextureFormat::RGBA8;
    MTLTextureDescriptor* d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:pixelFormat(f, srgb)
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

std::shared_ptr<GpuScene> MetalRenderer::upload(const Scene& s, std::string& error) {
    auto g = std::make_shared<GpuScene>();
    g->draws.build(s);
    g->materials = s.materials;
    g->environment = s.environment;
    for (const DrawItem& item : g->draws.items()) {
        const Mat4& m = s.instances[item.instance].transform;
        NormalMatrix n = normalMatrix(m);
        g->instances.push_back({toSimd(m), v4(n.c0), v4(n.c1), v4(n.c2)});
    }

    // Pack many meshes into each buffer: vertices then indices, mesh after mesh.
    constexpr NSUInteger kChunk = 32 << 20;
    g->meshes.resize(s.meshes.size());
    for (size_t first = 0; first < s.meshes.size();) {
        NSUInteger size = 0;
        size_t last = first;
        for (; last < s.meshes.size(); ++last) {
            const Mesh& m = s.meshes[last];
            NSUInteger vb = alignUp(m.vertices.size() * sizeof(Vertex), 16), ib = alignUp(m.indices.size() * 4, 16);
            if (last > first && size + vb + ib > kChunk) break;
            g->meshes[last] = {uint32_t(g->buffers.size()), size, size + vb};
            size += vb + ib;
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
            if (!m.vertices.empty()) memcpy(base + g->meshes[i].vertexOffset, m.vertices.data(), m.vertices.size() * sizeof(Vertex));
            if (!m.indices.empty()) memcpy(base + g->meshes[i].indexOffset, m.indices.data(), m.indices.size() * 4);
        }
        g->buffers.push_back(buffer);
        first = last;
    }

    for (size_t first = 0; first < s.textures.size();) {
        @autoreleasepool {
            NSUInteger size = 0;
            size_t last = first;
            for (; last < s.textures.size(); ++last) {
                NSUInteger n = stagingSize(s.textures[last]);
                if (last > first && size + n > kChunk) break;
                size += n;
            }
            id<MTLBuffer> staging = [device_ newBufferWithLength:size options:MTLResourceStorageModeShared];
            id<MTLCommandBuffer> cmd = [uploadQueue_ commandBuffer];
            id<MTLBlitCommandEncoder> blit = [cmd blitCommandEncoder];
            bool ok = staging && blit;
            NSUInteger offset = 0;
            for (size_t i = first; ok && i < last; ++i) {
                id<MTLTexture> t = uploadTexture(s.textures[i], blit, staging, offset);
                ok = t != nil;
                if (ok) g->textures.push_back(t);
            }
            [blit endEncoding];
            [cmd commit];
            [cmd waitUntilCompleted];
            if (!ok || cmd.status == MTLCommandBufferStatusError) {
                error = describe(cmd.error, "Not enough graphics memory for the level's textures.");
                return nullptr;
            }
            first = last;
        }
    }
    return g;
}

void MetalRenderer::encodeScene(id<MTLRenderCommandEncoder> enc, const GpuScene& g, const FrameCamera& cam,
                                float aspect, FrameSlot& slot) {
    Mat4 vp = perspectiveReversedInfinite(cam.fovY, aspect, cam.nearPlane) * cam.view;
    g.draws.cull(vp, cam.eye, visible_);
    const auto& items = g.draws.items();
    size_t count = visible_.solid.size() + visible_.blended.size();
    stats_ = {count, items.size(), 0, 0, shared_->gpuMs.load()};
    if (!count) return;

    if (slot.instances.length < count * sizeof(InstanceUniforms)) {
        slot.instances = [device_ newBufferWithLength:count * 3 / 2 * sizeof(InstanceUniforms)
                                              options:MTLResourceStorageModeShared];
        if (!slot.instances) return;
    }
    const Environment& env = g.environment;
    FrameUniforms u{toSimd(vp), v4(normalize(-env.sunDirection)), v4(env.sunColor), v4(env.ambientUp), v4(env.ambientDown)};
    memcpy(slot.uniforms.contents, &u, sizeof(u));

    [enc setVertexBuffer:slot.uniforms offset:0 atIndex:BufferFrame];
    [enc setFragmentBuffer:slot.uniforms offset:0 atIndex:BufferFrame];
    [enc setVertexBuffer:slot.instances offset:0 atIndex:BufferInstances];
    [enc setFragmentSamplerState:sampler_ atIndex:0];

    auto* out = static_cast<InstanceUniforms*>(slot.instances.contents);
    size_t written = 0;
    uint32_t material = kNone, mesh = kNone;
    int mirrored = -1;
    auto draw = [&](const std::vector<uint32_t>& list, bool batch) {
        for (size_t i = 0; i < list.size();) {
            const DrawItem& item = items[list[i]];
            size_t n = 1;
            while (batch && i + n < list.size() && g.draws.sameDraw(list[i], list[i + n])) ++n;
            for (size_t k = 0; k < n; ++k) out[written + k] = g.instances[list[i + k]];

            if (item.material != material) {
                material = item.material;
                const Material& m = g.materials[material];
                MaterialUniforms mu{simd_make_float4(m.baseColor.x, m.baseColor.y, m.baseColor.z, m.baseColor.w),
                                    m.alphaCutoff, m.unlit ? 1.0f : 0.0f, m.twoSided ? 1.0f : 0.0f, 0};
                [enc setFragmentBytes:&mu length:sizeof(mu) atIndex:BufferMaterial];
                [enc setFragmentTexture:m.albedoTexture == kNone ? white_ : g.textures[m.albedoTexture] atIndex:0];
                [enc setCullMode:m.twoSided ? MTLCullModeNone : MTLCullModeBack];
                [enc setRenderPipelineState:m.alphaMode == AlphaMode::Opaque ? opaque_
                                            : m.alphaMode == AlphaMode::Mask ? mask_
                                                                             : blend_];
                [enc setDepthStencilState:m.alphaMode == AlphaMode::Blend ? depthTest_ : depthWrite_];
            }
            if (int(item.mirrored) != mirrored) {
                mirrored = item.mirrored;
                [enc setFrontFacingWinding:mirrored ? MTLWindingClockwise : MTLWindingCounterClockwise];
            }
            const GpuScene::Range& r = g.meshes[item.mesh];
            if (item.mesh != mesh) {
                mesh = item.mesh;
                [enc setVertexBuffer:g.buffers[r.buffer] offset:r.vertexOffset atIndex:BufferVertices];
            }
            [enc setVertexBufferOffset:written * sizeof(InstanceUniforms) atIndex:BufferInstances];
            [enc drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                            indexCount:item.indexCount
                             indexType:MTLIndexTypeUInt32
                           indexBuffer:g.buffers[r.buffer]
                     indexBufferOffset:r.indexOffset + NSUInteger(item.firstIndex) * 4
                         instanceCount:n];
            ++stats_.drawCalls;
            stats_.triangles += item.indexCount / 3 * n;
            written += n;
            i += n;
        }
    };
    draw(visible_.solid, true);
    draw(visible_.blended, false);
}

void MetalRenderer::finish(id<MTLCommandBuffer> cmd, const std::shared_ptr<GpuScene>& scene) {
    dispatch_semaphore_t sem = inFlight_;
    auto shared = shared_;
    auto keep = scene;  // the GPU may still be reading it when the app switches levels
    [cmd addCompletedHandler:^(id<MTLCommandBuffer> c) {
        shared->gpuMs = (c.GPUEndTime - c.GPUStartTime) * 1000;
        if (c.status == MTLCommandBufferStatusError) {
            std::lock_guard<std::mutex> l(shared->lock);
            shared->error = describe(c.error, "GPU error");
        }
        (void)keep;
        dispatch_semaphore_signal(sem);
    }];
    [cmd commit];
}

std::string MetalRenderer::lastGpuError() {
    std::lock_guard<std::mutex> l(shared_->lock);
    return shared_->error;
}

static MTLClearColor clearColor(const std::shared_ptr<GpuScene>& s) {
    Vec3 c = s ? s->environment.skyColor : Vec3{0.02f, 0.02f, 0.025f};
    return MTLClearColorMake(c.x, c.y, c.z, 1);
}

void MetalRenderer::draw(MTKView* view, const std::shared_ptr<GpuScene>& scene, const FrameCamera& camera) {
    dispatch_semaphore_wait(inFlight_, DISPATCH_TIME_FOREVER);
    view.clearColor = clearColor(scene);
    view.clearDepth = 0;
    MTLRenderPassDescriptor* pass = view.currentRenderPassDescriptor;
    id<CAMetalDrawable> drawable = view.currentDrawable;
    id<MTLCommandBuffer> cmd = pass && drawable ? [queue_ commandBuffer] : nil;
    if (!cmd) {
        dispatch_semaphore_signal(inFlight_);
        return;
    }
    FrameSlot& slot = slots_[slot_ = (slot_ + 1) % kFramesInFlight];
    id<MTLRenderCommandEncoder> enc = [cmd renderCommandEncoderWithDescriptor:pass];
    CGSize size = view.drawableSize;
    if (scene) encodeScene(enc, *scene, camera, float(size.width / std::max(1.0, double(size.height))), slot);
    [enc endEncoding];
    [cmd presentDrawable:drawable];
    finish(cmd, scene);
}

std::vector<uint8_t> MetalRenderer::capture(const std::shared_ptr<GpuScene>& scene, const FrameCamera& camera,
                                            NSUInteger width, NSUInteger height) {
    if (!scene) return {};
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
    pass.colorAttachments[0].clearColor = clearColor(scene);
    pass.depthAttachment.texture = target(kDepthFormat, true);
    pass.depthAttachment.loadAction = MTLLoadActionClear;
    pass.depthAttachment.storeAction = MTLStoreActionDontCare;
    pass.depthAttachment.clearDepth = 0;

    NSUInteger row = alignUp(width * 4, 256);
    id<MTLBuffer> readback = [device_ newBufferWithLength:row * height options:MTLResourceStorageModeShared];
    dispatch_semaphore_wait(inFlight_, DISPATCH_TIME_FOREVER);
    FrameSlot& slot = slots_[slot_ = (slot_ + 1) % kFramesInFlight];
    id<MTLCommandBuffer> cmd = [queue_ commandBuffer];
    id<MTLRenderCommandEncoder> enc = [cmd renderCommandEncoderWithDescriptor:pass];
    encodeScene(enc, *scene, camera, float(width) / float(height), slot);
    [enc endEncoding];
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
    if (cmd.status != MTLCommandBufferStatusCompleted) return {};
    std::vector<uint8_t> out(width * height * 4);
    for (NSUInteger y = 0; y < height; ++y)
        memcpy(&out[y * width * 4], static_cast<const uint8_t*>(readback.contents) + y * row, width * 4);
    return out;
}
