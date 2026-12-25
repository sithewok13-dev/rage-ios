#include <metal_stdlib>
#include "ShaderTypes.h"
using namespace metal;

// Must match GpuVertex in MetalRenderer.mm (28 bytes).
struct VertexData {
    packed_float3 position;
    packed_float2 uv;
    packed_char4 normal;  // -127..127
    packed_uchar4 color;
};

// Must match rage::VertexSkin.
struct SkinData {
    packed_uchar4 joints;
    packed_uchar4 weights;
};

struct Varyings {
    float4 position [[position]];
    float3 normal;
    float2 uv;
    half4 color;
};

constant bool alphaMask [[function_constant(ConstantMask)]];
constant bool virtualTextured [[function_constant(ConstantVirtual)]];
constant bool plainTextured = !virtualTextured;
constant bool skinned [[function_constant(ConstantSkinned)]];

vertex Varyings sceneVertex(uint vid [[vertex_id]], uint iid [[instance_id]],
                            const device VertexData* vertices [[buffer(BufferVertices)]],
                            constant FrameUniforms& frame [[buffer(BufferFrame)]],
                            const device InstanceUniforms* instances [[buffer(BufferInstances)]],
                            const device SkinData* skin [[buffer(BufferSkin), function_constant(skinned)]],
                            const device float4* joints [[buffer(BufferJoints), function_constant(skinned)]]) {
    const device VertexData& v = vertices[vid];
    const device InstanceUniforms& inst = instances[iid];
    float4 p = float4(float3(v.position), 1);
    float3 n = float3(char4(v.normal).xyz);
    if (skinned) {
        // Three rows per joint; see DynamicFrame in scene.h.
        float4 r0(0.0f), r1(0.0f), r2(0.0f);
        const uchar4 joint = skin[vid].joints;
        const float4 weight = float4(uchar4(skin[vid].weights)) / 255.0f;
        for (uint i = 0; i < 4; ++i) {
            const device float4* m = joints + (inst.firstJoint + joint[i]) * 3;
            if (weight[i] == 0) continue;
            r0 += m[0] * weight[i], r1 += m[1] * weight[i], r2 += m[2] * weight[i];
        }
        p = float4(dot(r0, p), dot(r1, p), dot(r2, p), 1);
        n = float3(dot(r0.xyz, n), dot(r1.xyz, n), dot(r2.xyz, n));
    }
    Varyings out;
    out.position = frame.viewProjection * (inst.model * p);
    out.normal = normalize(inst.normal0.xyz * n.x + inst.normal1.xyz * n.y + inst.normal2.xyz * n.z);
    out.uv = v.uv;
    out.color = half4(uchar4(v.color)) / 255.0h * half4(inst.tint);
    return out;
}

// The size of a pixel in a virtual texture. Pages are chosen for the shorter side of its footprint, up to
// four times finer than the longer side, and the sampler's anisotropic filter covers the rest.
struct Footprint {
    float2 uv, dx, dy;  // uv clamped to 0..1; derivatives in the same units
    float level;
};

static Footprint footprint(float2 uv, constant FrameUniforms& frame, constant MaterialUniforms& mat) {
    Footprint f;
    uv = uv * mat.virtualRect.zw + mat.virtualRect.xy;
    f.dx = dfdx(uv) * frame.derivativeScale;
    f.dy = dfdy(uv) * frame.derivativeScale;
    f.uv = saturate(uv);
    float texels = float(mat.pagesWide) * (mat.pageSize - 2 * mat.pageBorder);
    float a = length_squared(f.dx * texels), b = length_squared(f.dy * texels);
    float width = max(min(a, b), max(a, b) / 16);
    f.level = clamp(0.5f * log2(max(width, 1e-12f)), 0.0f, mat.lastLevel);
    return f;
}

static uint2 pageAt(float2 uv, uint wide) { return min(uint2(uv * float(wide)), uint2(wide - 1)); }

// Page table entries are described in engine/render/page_streamer.h (PageEntry).
static half4 sampleVirtual(float2 uv, constant FrameUniforms& frame, constant MaterialUniforms& mat,
                           texture2d<uint> table, texture2d_array<half> pool, sampler smp) {
    Footprint f = footprint(uv, frame, mat);
    uint level = uint(f.level);
    uint entry = table.read(pageAt(f.uv, mat.pagesWide >> level), level).r;
    if (entry == 0xffffffffu) return half4(0.2h, 0.2h, 0.2h, 1.0h);
    uint wide = mat.pagesWide >> (entry >> 28);
    float payload = mat.pageSize - 2 * mat.pageBorder;
    float2 inPage = f.uv * float(wide) - float2(pageAt(f.uv, wide));
    float2 tile = float2(entry & 255, entry >> 8 & 255);
    float2 at = (tile * mat.pageSize + mat.pageBorder + inPage * payload) / mat.poolSize;
    float scale = float(wide) * payload / mat.poolSize;
    return pool.sample(smp, at, entry >> 16 & 4095, gradient2d(f.dx * scale, f.dy * scale));
}

// Keep in step with the software renderer (engine/render/preview): CI compares the two.
fragment half4 sceneFragment(Varyings in [[stage_in]], bool front [[front_facing]],
                             constant FrameUniforms& frame [[buffer(BufferFrame)]],
                             constant MaterialUniforms& mat [[buffer(BufferMaterial)]],
                             texture2d<half> albedo [[texture(TextureAlbedo), function_constant(plainTextured)]],
                             texture2d<uint> table [[texture(TexturePageTable), function_constant(virtualTextured)]],
                             texture2d_array<half> pool [[texture(TexturePagePool), function_constant(virtualTextured)]],
                             sampler repeating [[sampler(SamplerRepeat)]], sampler pages [[sampler(SamplerPages)]]) {
    half4 c = half4(mat.baseColor) * in.color;
    if (virtualTextured) c *= sampleVirtual(in.uv, frame, mat, table, pool, pages);
    else c *= albedo.sample(repeating, in.uv);
    if (alphaMask && c.a < half(mat.alphaCutoff)) discard_fragment();
    if (mat.unlit < 0.5f) {
        float3 n = normalize(in.normal);
        if (mat.twoSided > 0.5f && !front) n = -n;
        float3 light = mix(frame.ambientDown.xyz, frame.ambientUp.xyz, n.z * 0.5f + 0.5f);
        light += frame.sunColor.xyz * max(0.0f, dot(n, frame.toSun.xyz));
        c.rgb *= half3(light);
    }
    return c;
}

// Which page each pixel wants; read back by the CPU. See PageStreamer::Seen.
fragment uint2 pageFragment(Varyings in [[stage_in]], constant FrameUniforms& frame [[buffer(BufferFrame)]],
                            constant MaterialUniforms& mat [[buffer(BufferMaterial)]]) {
    if (mat.virtualTexture == 0) return uint2(0);
    Footprint f = footprint(in.uv, frame, mat);
    uint level = uint(f.level);
    uint2 page = pageAt(f.uv, mat.pagesWide >> level);
    return uint2(page.x | page.y << 14 | level << 28, mat.virtualTexture);
}
