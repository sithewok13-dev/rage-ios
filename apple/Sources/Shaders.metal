#include <metal_stdlib>
#include "ShaderTypes.h"
using namespace metal;

// Must match GpuVertex in MetalRenderer.mm (28 bytes).
struct VertexData {
    packed_float3 position;
    packed_float2 uv;
    packed_char4 normal;  // -127..127; w: how much of MaterialUniforms::sways
    packed_uchar4 color;
};

// Must match rage::VertexSkin.
struct SkinData {
    packed_uchar4 joints;
    packed_uchar4 weights;
};

struct Varyings {
    float4 position [[position]];
    float2 uv;
    half4 color;  // with the light
    float depth;
};

constant bool alphaMask [[function_constant(ConstantMask)]];
constant bool virtualTextured [[function_constant(ConstantVirtual)]];
constant bool plainTextured = !virtualTextured;
constant bool skinned [[function_constant(ConstantSkinned)]];
constant bool blended [[function_constant(ConstantBlend)]];
constant bool reflective [[function_constant(ConstantReflects)]];

// See bendOf() in engine/render/look.h.
static half3 bent(half3 c, half3 by, constant FrameUniforms& frame) {
    const half3 over = max(c - half(frame.bend.w), half3(0.0h));
    return min(c - over + over / (1 + over * by), half3(1.0h));
}

// The last steps for every pixel: exposure, fog, grading. The same as finishColor() in engine/render/look.cpp.
static half3 finishColor(half3 c, float depth, half glow, float sky, constant FrameUniforms& frame) {
    c = bent(c * half(frame.fogColor.w), half3(frame.bendGain.w), frame);
    if (frame.fog.z > 0 && sky < 0.5f) {
        half left = half(exp2(-clamp(depth - frame.fog.x, 0.0f, frame.fog.y) * frame.fog.z));
        c = mix(half3(frame.fogColor.xyz) * (1 - glow), c, left);
    }
    if (frame.fog.w > 0.5f) {
        c = saturate(c + half(frame.under.w) * glow);
        c = mix(c, half3(dot(c, half3(0.33h, 0.59h, 0.11h))), half(frame.shadow.w));
        const half3 plain = c - half(frame.under.w) * glow;
        half3 u = 1 - c;
        c += c * u * (half3(frame.shadow.xyz) * u + half3(frame.midtone.xyz) + half3(frame.highlight.xyz) * c);
        c = bent(c * half3(frame.dodge.xyz), half3(frame.bend.xyz), frame);
        c = c * half3(frame.burn.xyz) + half3(frame.burnOffset.xyz);
        const half3 below = max(half(frame.toe.w) - c, half3(0.0h));
        c = max(c + below - below / (1 + below * half3(frame.toe.xyz)), half3(0.0h));
        c = max(bent(c * half3(frame.gain.xyz), half3(frame.bendGain.xyz), frame), half3(0.0h));
        c -= half3(frame.under.xyz) * glow;
        if (frame.less.w > 0) {
            const float away = depth - frame.less.x;
            c = mix(c, plain, half(min(saturate(away < 0 ? -away * frame.less.y : away * frame.less.z) * frame.less.w, 1.0f)));
        }
    }
    if (frame.lift != 1.0f) {  // the player's brightness
        const half lift = half(frame.lift), under = 0.1h * glow;  // kUnderLift
        c = saturate(c + under);
        c = c / (lift + c * (1 - lift)) - under / (lift + under * (1 - lift));
    }
    return saturate(c);
}

// The second attachment keeps the distance of what is solid, for surfaces that fade in front of it. It never leaves
// the GPU's tiles. Blended surfaces do not write it.
struct ScenePixel {
    half4 color [[color(0)]];
    float behind [[color(1)]];
};

// Three rows per joint; see DynamicFrame in scene.h.
static void pose(const device SkinData& skin, const device float4* joints, thread float4& p, thread float3& n) {
    float4 r0(0.0f), r1(0.0f), r2(0.0f);
    const uchar4 joint = skin.joints;
    const float4 weight = float4(uchar4(skin.weights)) / 255.0f;
    for (uint i = 0; i < 4; ++i) {
        const device float4* m = joints + joint[i] * 3;
        if (weight[i] == 0) continue;
        r0 += m[0] * weight[i], r1 += m[1] * weight[i], r2 += m[2] * weight[i];
    }
    p = float4(dot(r0, p), dot(r1, p), dot(r2, p), 1);
    n = float3(dot(r0.xyz, n), dot(r1.xyz, n), dot(r2.xyz, n));
}

// PlaceLight::on() in engine/scene/light_field.h.
static float3 lightOn(float3 n, const device InstanceUniforms& inst, float3 toSun) {
    const float3 light = inst.light[n.x < 0 ? 1 : 0].xyz * abs(n.x) + inst.light[n.y < 0 ? 3 : 2].xyz * abs(n.y) +
                         inst.light[n.z < 0 ? 5 : 4].xyz * abs(n.z);
    return light + float3(inst.normal0.w, inst.normal1.w, inst.normal2.w) * max(0.0f, dot(n, toSun) - 0.2f);
}

// swayNow() in engine/render/effects.cpp
static float2 sway(float2 at, float time) {
    const float t = time * (6.2831853f / 1000), along = at.x * 0.011f + at.y * 0.007f;
    const float gust = 0.6f + 0.4f * sin(t * 70 - along * 0.3f);
    const float a = sin(t * 310 - along) * 0.35f * gust, b = sin(t * 790 - along * 2.3f) * 0.15f * gust;
    return {a * 0.8f - b * 0.6f, a * 0.6f + b * 0.8f};
}

vertex Varyings sceneVertex(uint vid [[vertex_id]], uint iid [[instance_id]],
                            const device VertexData* vertices [[buffer(BufferVertices)]],
                            constant FrameUniforms& frame [[buffer(BufferFrame)]],
                            const device InstanceUniforms* instances [[buffer(BufferInstances)]],
                            constant MaterialUniforms& mat [[buffer(BufferMaterial)]],
                            const device SkinData* skin [[buffer(BufferSkin), function_constant(skinned)]],
                            const device float4* joints [[buffer(BufferJoints), function_constant(skinned)]]) {
    const device VertexData& v = vertices[vid];
    const device InstanceUniforms& inst = instances[iid];
    float4 p = float4(float3(v.position), 1);
    float3 n = float3(char4(v.normal).xyz);
    if (skinned) pose(skin[vid], joints + inst.firstJoint * 3, p, n);
    if (mat.sways > 0) p.xy += sway(p.xy, frame.eye.w) * (mat.sways * frame.wind * max(0.0f, float(char4(v.normal).w) / 127));
    Varyings out;
    float4 at = inst.model * p;
    out.position = frame.viewProjection * at;
    out.depth = out.position.w;
    out.uv = float2(v.uv) + float2(mat.shift[0], mat.shift[1]);
    float4 color = float4(uchar4(v.color)) / 255.0f;
    // reachLeft() in engine/render/effects.h
    if (mat.reaches > 0) color.a = saturate((mat.reaches * color.a - distance(at.xyz, frame.eye.xyz)) / max(mat.reaches * color.a * 0.2f, 1e-3f));
    color *= inst.tint;
    color.rgb *= mat.vertexScale;
    if (mat.lit > 0.5f) {
        n = normalize(inst.normal0.xyz * n.x + inst.normal1.xyz * n.y + inst.normal2.xyz * n.z);
        if (mat.twoSided > 0.5f && dot(n, frame.eye.xyz - at.xyz) < 0) n = -n;
        color.rgb *= lightOn(n, inst, frame.toSun.xyz);
    }
    out.color = half4(color);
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
struct PagePlace {
    float2 at, dx, dy;  // in the pool, 0..1, the same for both of its textures
    uint layer;
    bool there;
};

static PagePlace placeInPool(float2 uv, constant FrameUniforms& frame, constant MaterialUniforms& mat, texture2d<uint> table) {
    PagePlace p;
    Footprint f = footprint(uv, frame, mat);
    uint level = uint(f.level);
    uint entry = table.read(pageAt(f.uv, mat.pagesWide >> level), level).r;
    p.there = entry != 0xffffffffu;
    uint wide = mat.pagesWide >> (entry >> 28);
    float payload = mat.pageSize - 2 * mat.pageBorder;
    float2 inPage = f.uv * float(wide) - float2(pageAt(f.uv, wide));
    float2 tile = float2(entry & 255, entry >> 8 & 255);
    p.at = (tile * mat.pageSize + mat.pageBorder + inPage * payload) / mat.poolSize;
    float scale = float(wide) * payload / mat.poolSize;
    p.dx = f.dx * scale, p.dy = f.dy * scale;
    p.layer = entry >> 16 & 4095;
    return p;
}

static half4 sampleVirtual(float2 uv, constant FrameUniforms& frame, constant MaterialUniforms& mat,
                           texture2d<uint> table, texture2d_array<half> pool, sampler smp) {
    const PagePlace p = placeInPool(uv, frame, mat, table);
    if (!p.there) return half4(0.2h, 0.2h, 0.2h, 1.0h);
    return pool.sample(smp, p.at, p.layer, gradient2d(p.dx, p.dy));
}

// Keep in step with the software renderer (engine/render/preview): CI compares the two.
fragment ScenePixel sceneFragment(Varyings in [[stage_in]],
                             constant FrameUniforms& frame [[buffer(BufferFrame)]],
                             constant MaterialUniforms& mat [[buffer(BufferMaterial)]],
                             texture2d<half> albedo [[texture(TextureAlbedo), function_constant(plainTextured)]],
                             texture2d<uint> table [[texture(TexturePageTable), function_constant(virtualTextured)]],
                             texture2d_array<half> pool [[texture(TexturePagePool), function_constant(virtualTextured)]],
                             sampler repeating [[sampler(SamplerRepeat)]], sampler pages [[sampler(SamplerPages)]]) {
    half4 c = half4(mat.baseColor) * in.color;
    if (virtualTextured) c *= sampleVirtual(in.uv, frame, mat, table, pool, pages);
    else c *= albedo.sample(repeating, in.uv);
    // edgeSteepness() in engine/render/look.h
    if (plainTextured && alphaMask && mat.softEdge > 0.5f) c.a = saturate((c.a - 0.5h) * half(clamp(0.5f * exp2(-albedo.calculate_unclamped_lod(repeating, in.uv)), 1.0f, 64.0f)) + 0.5h);
    if (alphaMask && c.a < half(mat.alphaCutoff)) discard_fragment();
    c.rgb = finishColor(c.rgb, in.depth, half(mat.glow), mat.sky, frame);
    if (blended) {
        c.a = saturate(c.a) * half(saturate(in.depth * mat.nearFade));
        return {half4(c.rgb * c.a, c.a * (1 - half(mat.glow))), in.depth};
    }
    // The picture's alpha tells what shines: see engine/render/glare.h. A soft edge needs it to cover its share of the pixel.
    if (!alphaMask || mat.softEdge < 0.5f) c.a = 1;
    return {c, in.depth};
}

// ---- What reflects: engine/render/shine.h -----------------------------------------------------------
//
// Also lights what is not baked pixel by pixel, by how the surface leans there.

struct ReflectVaryings {
    float4 position [[position]];
    float2 uv;
    half4 color;
    float depth;
    float3 normal, ray;  // from the eye
    uint instance [[flat]];
};

vertex ReflectVaryings reflectVertex(uint vid [[vertex_id]], uint iid [[instance_id]],
                                     const device VertexData* vertices [[buffer(BufferVertices)]],
                                     constant FrameUniforms& frame [[buffer(BufferFrame)]],
                                     const device InstanceUniforms* instances [[buffer(BufferInstances)]],
                                     constant MaterialUniforms& mat [[buffer(BufferMaterial)]],
                                     const device SkinData* skin [[buffer(BufferSkin), function_constant(skinned)]],
                                     const device float4* joints [[buffer(BufferJoints), function_constant(skinned)]]) {
    const device VertexData& v = vertices[vid];
    const device InstanceUniforms& inst = instances[iid];
    float4 p = float4(float3(v.position), 1);
    float3 n = float3(char4(v.normal).xyz);
    if (skinned) pose(skin[vid], joints + inst.firstJoint * 3, p, n);
    const float4 at = inst.model * p;
    ReflectVaryings out;
    out.instance = iid;
    out.position = frame.viewProjection * at;
    out.depth = out.position.w;
    out.uv = float2(v.uv);
    float4 color = float4(uchar4(v.color)) / 255.0f * inst.tint;
    color.rgb *= mat.vertexScale;
    out.color = half4(color);
    out.normal = inst.normal0.xyz * n.x + inst.normal1.xyz * n.y + inst.normal2.xyz * n.z;
    out.ray = at.xyz - frame.eye.xyz;
    return out;
}

static ScenePixel reflecting(ReflectVaryings in, bool front, constant FrameUniforms& frame, constant MaterialUniforms& mat,
                             const device InstanceUniforms* instances, texture2d<uint> table, texture2d_array<half> pool,
                             texture2d_array<half> shines, texturecube<half> around, texturecube<half> before, sampler pages) {
    constexpr sampler cube(filter::linear, mip_filter::nearest, address::clamp_to_edge);
    const float3 right = dfdx(in.ray), below = dfdy(in.ray);
    const float2 uvRight = dfdx(in.uv), uvBelow = dfdy(in.uv);
    const PagePlace p = placeInPool(in.uv, frame, mat, table);
    half4 c = half4(0.2h, 0.2h, 0.2h, 1.0h), shine = half4(0.5h, 0.5h, 0.0h, 0.0h);
    if (p.there) {
        c = pool.sample(pages, p.at, p.layer, gradient2d(p.dx, p.dy));
        shine = shines.sample(pages, p.at, p.layer, gradient2d(p.dx, p.dy));
    }
    c *= half4(mat.baseColor);
    if (alphaMask && c.a * in.color.a < half(mat.alphaCutoff)) discard_fragment();
    // alongTexture() and leaning()
    float3 n = normalize(in.normal);
    if (!front) n = -n;
    const float turn = uvRight.x * uvBelow.y - uvBelow.x * uvRight.y, way = turn < 0 ? -1.0f : 1.0f;
    float3 along = (right * uvBelow.y - below * uvRight.y) * way, up = (below * uvRight.x - right * uvBelow.x) * way;
    along -= n * dot(along, n), up -= n * dot(up, n);
    const float a = length_squared(along), b = length_squared(up);
    half3 more = half3(0.0h);
    if (a > 0 && b > 0) {
        const float2 lean = float2(shine.rg) * 2 - 256.0f / 255;
        const float3 facing = along * (lean.x / sqrt(a)) + up * (lean.y / sqrt(b)) + n * sqrt(max(0.0f, 1 - length_squared(lean)));
        const float3 d = in.ray - facing * (2 * dot(in.ray, facing));
        n = facing;
        const float rough = floor(clamp((1 - float(shine.b)) * 4, 0.0f, 3.0f));
        half3 light = around.sample(cube, d, level(max(rough - frame.around.x, 0.0f))).rgb;
        if (frame.around.z < 1) light = mix(before.sample(cube, d, level(max(rough - frame.around.y, 0.0f))).rgb, light, half(frame.around.z));
        half3 much = half3(shine.a);
        if (mat.grazing.w > 0 && (mat.lit > 0.5f || mat.litByVertex > 0.5f)) {  // grazingShare()
            const half side = half(saturate((mat.grazing.w - abs(dot(n, normalize(in.ray)))) / mat.grazing.w) * frame.around.w);
            much = mix(much, half3(mat.grazingShine.xyz), side), c.rgb = mix(c.rgb, half3(mat.grazing.xyz), side);
        }
        more = light * much * half(frame.around.w);
    }
    // reflectionOfLit() and reflection()
    if (mat.lit > 0.5f) c.rgb = (c.rgb + more) * in.color.rgb * half3(lightOn(n, instances[in.instance], frame.toSun.xyz));
    else if (mat.litByVertex > 0.5f) c.rgb = (c.rgb + more) * in.color.rgb;
    else c.rgb = c.rgb * in.color.rgb + more * (2 / half(max(frame.fogColor.w, 0.05f)));
    c.rgb = finishColor(c.rgb, in.depth, 0, 0, frame);
    c.a = 1;
    return {c, in.depth};
}

fragment ScenePixel reflectFragment(ReflectVaryings in [[stage_in]], bool front [[front_facing]],
                                    constant FrameUniforms& frame [[buffer(BufferFrame)]],
                                    constant MaterialUniforms& mat [[buffer(BufferMaterial)]],
                                    const device InstanceUniforms* instances [[buffer(BufferInstances)]],
                                    texture2d<uint> table [[texture(TexturePageTable)]],
                                    texture2d_array<half> pool [[texture(TexturePagePool)]],
                                    texture2d_array<half> shines [[texture(TextureShine)]],
                                    texturecube<half> around [[texture(TextureAround)]],
                                    texturecube<half> before [[texture(TextureAroundBefore)]],
                                    sampler pages [[sampler(SamplerPages)]]) {
    return reflecting(in, front, frame, mat, instances, table, pool, shines, around, before, pages);
}

// What glass adds to what is seen through it: reflectionOfGlass().
fragment half4 mirrorFragment(ReflectVaryings in [[stage_in]], bool front [[front_facing]],
                              constant FrameUniforms& frame [[buffer(BufferFrame)]],
                              constant MaterialUniforms& mat [[buffer(BufferMaterial)]],
                              texture2d<half> picture [[texture(TextureAlbedo)]],
                              texturecube<half> around [[texture(TextureAround)]],
                              texturecube<half> before [[texture(TextureAroundBefore)]],
                              sampler repeating [[sampler(SamplerRepeat)]]) {
    constexpr sampler cube(filter::linear, mip_filter::nearest, address::clamp_to_edge);
    const float3 n = normalize(in.normal) * (front ? 1 : -1), d = in.ray - n * (2 * dot(in.ray, n));
    half3 light = around.sample(cube, d, level(0)).rgb;
    if (frame.around.z < 1) light = mix(before.sample(cube, d, level(0)).rgb, light, half(frame.around.z));
    light *= half(frame.around.w) * half3(mat.mirror.xyz) * mix(half3(1), picture.sample(repeating, in.uv).rgb, half(mat.mirror.w));
    return half4(finishColor(light, in.depth, 1, 0, frame), 0);
}

// ---- Where somebody was hurt: engine/render/wounds.h -----------------------------------------------

struct WoundVaryings {
    float4 position [[position]];
    float2 uv;
    half4 color;
    float depth;
    float3 normal, ray;  // from the eye
    float3 place;        // in the pose in which the mesh is stored
    uint instance [[flat]];
};

// Always skinned: see DynamicDraw::wounds.
vertex WoundVaryings woundVertex(uint vid [[vertex_id]], uint iid [[instance_id]],
                                 const device VertexData* vertices [[buffer(BufferVertices)]],
                                 constant FrameUniforms& frame [[buffer(BufferFrame)]],
                                 const device InstanceUniforms* instances [[buffer(BufferInstances)]],
                                 constant MaterialUniforms& mat [[buffer(BufferMaterial)]],
                                 const device SkinData* skin [[buffer(BufferSkin)]],
                                 const device float4* joints [[buffer(BufferJoints)]]) {
    const device VertexData& v = vertices[vid];
    const device InstanceUniforms& inst = instances[iid];
    float4 p = float4(float3(v.position), 1);
    float3 n = float3(char4(v.normal).xyz);
    WoundVaryings out;
    out.place = p.xyz;
    pose(skin[vid], joints + inst.firstJoint * 3, p, n);
    const float4 at = inst.model * p;
    out.instance = iid;
    out.position = frame.viewProjection * at;
    out.depth = out.position.w;
    out.uv = float2(v.uv) + (reflective ? float2(0) : float2(mat.shift[0], mat.shift[1]));
    out.ray = at.xyz - frame.eye.xyz;
    n = inst.normal0.xyz * n.x + inst.normal1.xyz * n.y + inst.normal2.xyz * n.z;
    out.normal = n;
    float4 color = float4(uchar4(v.color)) / 255.0f * inst.tint;
    color.rgb *= mat.vertexScale;
    if (!reflective && mat.lit > 0.5f) {
        n = normalize(n);
        if (mat.twoSided > 0.5f && dot(n, out.ray) > 0) n = -n;
        color.rgb *= lightOn(n, inst, frame.toSun.xyz);
    }
    out.color = half4(color);
    return out;
}

// woundAt()
static float woundAt(float3 p, const device float4* wounds, uint count) {
    float deep = -1;
    for (uint i = 0; i < count; ++i) deep = max(deep, 1 - length(p - wounds[i].xyz) / max(wounds[i].w, 0.01f));
    const float ragged = sin(p.x * 0.9f + 1.7f * sin(p.z * 0.55f)) * sin(p.y * 0.8f + p.z * 0.7f) +
                         0.8f * sin(p.x * 2.3f + p.z * 1.1f) * sin(p.y * 2.1f - p.z * 1.9f);
    return saturate((deep + 0.25f * ragged) * 9);
}

fragment ScenePixel woundFragment(WoundVaryings in [[stage_in]], bool front [[front_facing]],
                                  constant FrameUniforms& frame [[buffer(BufferFrame)]],
                                  constant MaterialUniforms& mat [[buffer(BufferMaterial)]],
                                  const device InstanceUniforms* instances [[buffer(BufferInstances)]],
                                  const device float4* joints [[buffer(BufferJoints)]],
                                  texture2d<uint> table [[texture(TexturePageTable)]],
                                  texture2d_array<half> pool [[texture(TexturePagePool)]],
                                  texture2d_array<half> shines [[texture(TextureShine), function_constant(reflective)]],
                                  texturecube<half> around [[texture(TextureAround), function_constant(reflective)]],
                                  texturecube<half> before [[texture(TextureAroundBefore), function_constant(reflective)]],
                                  sampler pages [[sampler(SamplerPages)]]) {
    // showsWound()
    constexpr uchar order[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
    const device InstanceUniforms& inst = instances[in.instance];
    const uint2 at = uint2(in.position.xy) & 3;
    const bool shows = woundAt(in.place, joints + inst.firstWound, inst.woundCount) > (float(order[at.y * 4 + at.x]) + 0.5f) / 16;
    if (shows != (inst.wounded != 0)) discard_fragment();
    if (reflective) {
        const ReflectVaryings v = {in.position, in.uv, in.color, in.depth, in.normal, in.ray, in.instance};
        return reflecting(v, front, frame, mat, instances, table, pool, shines, around, before, pages);
    }
    half4 c = half4(mat.baseColor) * in.color * sampleVirtual(in.uv, frame, mat, table, pool, pages);
    if (alphaMask && c.a < half(mat.alphaCutoff)) discard_fragment();
    return {half4(finishColor(c.rgb, in.depth, half(mat.glow), mat.sky, frame), 1), in.depth};
}

// ---- The glare around what shines: engine/render/glare.h ------------------------------------------
//
// What shines is drawn once more, only into the alpha of the picture.

static half shining(half3 c, half alpha, float depth, float sky, constant FrameUniforms& frame) {
    float left = saturate(float(max3(c.r, c.g, c.b)) * frame.fogColor.w) * saturate(float(alpha));
    if (frame.fog.z > 0 && sky < 0.5f) left *= exp2(-clamp(depth - frame.fog.x, 0.0f, frame.fog.y) * frame.fog.z);
    return half(left);
}

fragment half4 shineFragment(Varyings in [[stage_in]],
                             constant FrameUniforms& frame [[buffer(BufferFrame)]],
                             constant MaterialUniforms& mat [[buffer(BufferMaterial)]],
                             texture2d<half> albedo [[texture(TextureAlbedo), function_constant(plainTextured)]],
                             texture2d<uint> table [[texture(TexturePageTable), function_constant(virtualTextured)]],
                             texture2d_array<half> pool [[texture(TexturePagePool), function_constant(virtualTextured)]],
                             sampler repeating [[sampler(SamplerRepeat)]], sampler pages [[sampler(SamplerPages)]]) {
    half4 c = half4(mat.baseColor) * in.color;
    if (virtualTextured) c *= sampleVirtual(in.uv, frame, mat, table, pool, pages);
    else c *= albedo.sample(repeating, in.uv);
    c.a = saturate(c.a) * half(saturate(in.depth * mat.nearFade));
    return half4(0, 0, 0, saturate(shining(c.rgb, c.a, in.depth, mat.sky, frame) * half(mat.shines)));
}

// ---- Light in the air, and other blended surfaces with softDepth or edgeFade ------------------------
//
// Only for those, as reading what is behind makes the GPU shade every sample.

struct FadeVaryings {
    float4 position [[position]];
    float2 uv;
    float4 color;
    float depth;
    float3 normal, toEye;
};

vertex FadeVaryings fadeVertex(uint vid [[vertex_id]], uint iid [[instance_id]],
                               const device VertexData* vertices [[buffer(BufferVertices)]],
                               constant FrameUniforms& frame [[buffer(BufferFrame)]],
                               const device InstanceUniforms* instances [[buffer(BufferInstances)]],
                               constant MaterialUniforms& mat [[buffer(BufferMaterial)]]) {
    const device VertexData& v = vertices[vid];
    const device InstanceUniforms& inst = instances[iid];
    const float4 at = inst.model * float4(float3(v.position), 1);
    const float3 n = float3(char4(v.normal).xyz);
    FadeVaryings out;
    out.position = frame.viewProjection * at;
    out.depth = out.position.w;
    out.uv = float2(v.uv) + float2(mat.shift[0], mat.shift[1]);
    out.color = float4(uchar4(v.color)) / 255.0f * inst.tint;
    out.color.rgb *= mat.vertexScale;
    out.normal = normalize(inst.normal0.xyz * n.x + inst.normal1.xyz * n.y + inst.normal2.xyz * n.z);
    out.toEye = frame.eye.xyz - at.xyz;
    return out;
}

// What needs the second attachment comes twice: the simulator cannot read an attachment while it draws, so there the
// frame is drawn in two passes and the second one reads what the first one left in a texture.
static half4 fade(FadeVaryings in, float behind, constant FrameUniforms& frame, constant MaterialUniforms& mat, texture2d<float> albedo, sampler repeating) {
    const float4 c = mat.baseColor * in.color * albedo.sample(repeating, in.uv);
    const half3 rgb = finishColor(half3(c.rgb), in.depth, half(mat.glow), mat.sky, frame);
    float a = saturate(c.a) * saturate(in.depth * mat.nearFade);
    if (mat.softDepth > 0) a *= saturate((behind - in.depth) / mat.softDepth);
    if (mat.edgeFade > 0.5f) a *= saturate(dot(normalize(in.normal), normalize(in.toEye)));
    return half4(rgb * half(a), half(a) * (1 - half(mat.glow)));
}

fragment half4 fadeFragment(FadeVaryings in [[stage_in]], float behind [[color(1)]],
                            constant FrameUniforms& frame [[buffer(BufferFrame)]],
                            constant MaterialUniforms& mat [[buffer(BufferMaterial)]],
                            texture2d<float> albedo [[texture(TextureAlbedo)]], sampler repeating [[sampler(SamplerRepeat)]]) {
    return fade(in, behind, frame, mat, albedo, repeating);
}

fragment half4 fadeFragmentTwoPasses(FadeVaryings in [[stage_in]], uint sample [[sample_id]],
                                     texture2d_ms<float, access::read> behind [[texture(TextureBehind)]],
                                     constant FrameUniforms& frame [[buffer(BufferFrame)]],
                                     constant MaterialUniforms& mat [[buffer(BufferMaterial)]],
                                     texture2d<float> albedo [[texture(TextureAlbedo)]], sampler repeating [[sampler(SamplerRepeat)]]) {
    return fade(in, behind.read(uint2(in.position.xy), sample).r, frame, mat, albedo, repeating);
}

// To find out whether an attachment can be read while drawing: one triangle leaves a distance, a second one shows it.
vertex float4 tryVertex(uint vid [[vertex_id]]) { return float4(vid == 1 ? 3 : -1, vid == 2 ? 3 : -1, 0.5, 1); }
fragment ScenePixel tryWrite() { return {half4(0, 0, 0, 1), 0.75f}; }
fragment half4 tryRead(float behind [[color(1)]]) { return half4(half(behind), 1, 0, 1); }

// For MetalRenderer::tryETC2(): what the GPU itself reads out of one of several layers, and out of its next smaller size.
kernel void readTexel(texture2d_array<half> many [[texture(0)]], constant uint4& at [[buffer(0)]], device float4* out [[buffer(1)]]) {
    out[0] = float4(many.read(at.xy, at.z, 0));
    out[1] = float4(many.read(at.xy / 2, at.z, 1));
}
// The page at the coarsest level, which is always there: what its entry in the table says, and its middle.
kernel void readPage(texture2d<uint> table [[texture(0)]], texture2d_array<half> pool [[texture(1)]], constant uint4& at [[buffer(0)]],
                     device float4* out [[buffer(1)]]) {
    const uint entry = table.read(uint2(0), at.x).r;
    const uint2 tile = uint2(entry & 255, entry >> 8 & 255);
    out[0] = float4(float2(tile), float(entry >> 16 & 4095), float(entry >> 28));
    out[1] = entry == 0xffffffffu ? float4(-1) : float4(pool.read(tile * at.y + at.y / 2, entry >> 16 & 4095));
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

// ---- Sprites and decals ---------------------------------------------------------------------------

// Must match rage::SpriteVertex. Four per quad.
struct SpriteData {
    packed_float3 position;
    packed_float2 uv;
    packed_float4 color;
    float glow;
};

struct SpriteVaryings {
    float4 position [[position]];
    float2 uv;
    float4 color;
    float glow;
    float depth;
};

vertex SpriteVaryings spriteVertex(uint vid [[vertex_id]], const device SpriteData* corners [[buffer(BufferVertices)]],
                                   constant FrameUniforms& frame [[buffer(BufferFrame)]]) {
    const uint k = vid % 6;
    const device SpriteData& v = corners[vid / 6 * 4 + (k < 3 ? k : k == 3 ? 2 : k == 4 ? 1 : 3)];
    SpriteVaryings out;
    out.position = frame.viewProjection * float4(float3(v.position), 1);
    out.uv = float2(v.uv);
    out.color = float4(v.color);
    out.glow = v.glow;
    out.depth = out.position.w;
    return out;
}

// The colour is already multiplied with alpha; what glows leaves more of what is behind it.
fragment float4 spriteFragment(SpriteVaryings in [[stage_in]], constant FrameUniforms& frame [[buffer(BufferFrame)]],
                               texture2d<float> picture [[texture(TextureAlbedo)]], sampler repeating [[sampler(SamplerRepeat)]]) {
    float4 c = picture.sample(repeating, in.uv) * in.color;
    c.a = saturate(c.a);
    c.rgb = float3(finishColor(half3(c.rgb), in.depth, half(in.glow), 0.0f, frame));
    return float4(c.rgb * c.a, c.a * (1 - in.glow));
}

// The glow of a lamp, which fades in front of what is solid.
static half4 glow(SpriteVaryings in, float behind, constant FrameUniforms& frame, float softDepth, texture2d<float> picture, sampler repeating) {
    const float4 c = picture.sample(repeating, in.uv) * in.color;
    const float a = saturate(c.a) * saturate((behind - in.depth) / softDepth);
    const half3 rgb = finishColor(half3(c.rgb), in.depth, half(in.glow), 0.0f, frame);
    return half4(rgb * half(a), half(a * (1 - in.glow)));
}

fragment half4 glowFragment(SpriteVaryings in [[stage_in]], float behind [[color(1)]],
                            constant FrameUniforms& frame [[buffer(BufferFrame)]], constant float& softDepth [[buffer(BufferMaterial)]],
                            texture2d<float> picture [[texture(TextureAlbedo)]], sampler repeating [[sampler(SamplerRepeat)]]) {
    return glow(in, behind, frame, softDepth, picture, repeating);
}

fragment half4 glowFragmentTwoPasses(SpriteVaryings in [[stage_in]], uint sample [[sample_id]],
                                     texture2d_ms<float, access::read> behind [[texture(TextureBehind)]],
                                     constant FrameUniforms& frame [[buffer(BufferFrame)]], constant float& softDepth [[buffer(BufferMaterial)]],
                                     texture2d<float> picture [[texture(TextureAlbedo)]], sampler repeating [[sampler(SamplerRepeat)]]) {
    return glow(in, behind.read(uint2(in.position.xy), sample).r, frame, softDepth, picture, repeating);
}

fragment half4 shineSpriteFragment(SpriteVaryings in [[stage_in]], constant FrameUniforms& frame [[buffer(BufferFrame)]],
                                   constant float& shines [[buffer(BufferMaterial)]],
                                   texture2d<float> picture [[texture(TextureAlbedo)]], sampler repeating [[sampler(SamplerRepeat)]]) {
    const float4 c = picture.sample(repeating, in.uv) * in.color;
    return half4(0, 0, 0, saturate(shining(half3(c.rgb), half(saturate(c.a)), in.depth, 0.0f, frame) * half(shines)));
}

// For decals that multiply what is behind them (Material::filter): source times what is there, plus what is there
// times one minus alpha.
fragment float4 filterFragment(SpriteVaryings in [[stage_in]], texture2d<float> picture [[texture(TextureAlbedo)]],
                               sampler repeating [[sampler(SamplerRepeat)]]) {
    float4 c = picture.sample(repeating, in.uv) * in.color;
    c.a = saturate(c.a);
    return float4(c.rgb * c.a, c.a);
}

// Drawn after it. The game corrects the colours when all is drawn, here every pixel is as it is drawn: what a filter makes
// black would be darker than anything else in the picture, so it gets back what black looks like at this place.
fragment float4 filteredBlackFragment(SpriteVaryings in [[stage_in]], constant FrameUniforms& frame [[buffer(BufferFrame)]],
                                      texture2d<float> picture [[texture(TextureAlbedo)]], sampler repeating [[sampler(SamplerRepeat)]]) {
    const float4 c = picture.sample(repeating, in.uv) * in.color;
    return float4(float3(finishColor(half3(0.0h), in.depth, 0, 0, frame)) * saturate(1 - c.rgb) * saturate(c.a), 0);
}

// The same as filterFragment for surfaces: glass.
fragment half4 tintFragment(Varyings in [[stage_in]], constant MaterialUniforms& mat [[buffer(BufferMaterial)]],
                            texture2d<half> picture [[texture(TextureAlbedo)]], sampler repeating [[sampler(SamplerRepeat)]]) {
    half4 c = half4(mat.baseColor) * in.color * picture.sample(repeating, in.uv);
    c.a = saturate(c.a) * half(saturate(in.depth * mat.nearFade));
    return half4(c.rgb * c.a, c.a);
}

// ---- Lights that are thrown on the walls: engine/render/thrown.h ----------------------------------------
//
// The far or the near sides of the box of such a light are drawn; how far away what is seen there is tells where in the box
// it stands.

constexpr sampler clamped(coord::normalized, address::clamp_to_edge, filter::linear, mip_filter::linear);

struct ThrownVaryings {
    float4 position [[position]];
    float3 world;
    float depth;
};

vertex ThrownVaryings thrownVertex(uint vid [[vertex_id]], constant packed_float3* corners [[buffer(BufferVertices)]],
                                   constant FrameUniforms& frame [[buffer(BufferFrame)]]) {
    ThrownVaryings out;
    out.world = float3(corners[vid]);
    out.position = frame.viewProjection * float4(out.world, 1);
    out.depth = out.position.w;
    return out;
}

// Source times what is there, plus what is there times one minus alpha.
static float4 thrown(ThrownVaryings in, float behind, constant FrameUniforms& frame, constant ThrownUniforms& light,
                     texture2d<float> picture, texture2d<float> falloff) {
    const float4 at = float4(frame.eye.xyz + (in.world - frame.eye.xyz) * (behind / max(in.depth, 1e-3f)), 1);
    const float3 inBox = float3(dot(light.across, at), dot(light.up, at), dot(light.along, at));
    if (any(inBox < 0) || any(inBox > 1)) return 0;
    const float4 a = picture.sample(clamped, float2(dot(light.turned[0], at), dot(light.turned[1], at)), level(0));
    const float4 b = falloff.sample(clamped, float2(inBox.z, 0.5f), level(0));
    float w = a.w * b.w;
    if (light.fogged.x > 0 && frame.fog.z > 0) w *= exp2(-clamp(behind - frame.fog.x, 0.0f, frame.fog.y) * frame.fog.z);
    const float3 c = saturate(a.xyz * b.xyz * light.color.xyz * w);
    return light.color.w > 0.5f ? float4(1 - c, 1) : float4(c, 0);
}

fragment float4 thrownFragment(ThrownVaryings in [[stage_in]], float behind [[color(1)]],
                               constant FrameUniforms& frame [[buffer(BufferFrame)]], constant ThrownUniforms& light [[buffer(BufferMaterial)]],
                               texture2d<float> picture [[texture(TextureAlbedo)]], texture2d<float> falloff [[texture(TextureOther)]]) {
    return thrown(in, behind, frame, light, picture, falloff);
}

fragment float4 thrownFragmentTwoPasses(ThrownVaryings in [[stage_in]], uint sample [[sample_id]],
                                        texture2d_ms<float, access::read> behind [[texture(TextureBehind)]],
                                        constant FrameUniforms& frame [[buffer(BufferFrame)]], constant ThrownUniforms& light [[buffer(BufferMaterial)]],
                                        texture2d<float> picture [[texture(TextureAlbedo)]], texture2d<float> falloff [[texture(TextureOther)]]) {
    return thrown(in, behind.read(uint2(in.position.xy), sample).r, frame, light, picture, falloff);
}

// ---- The screen -----------------------------------------------------------------------------------
//
// The finished scene comes as a texture and goes to the screen from there. The same as engine/render/screen.cpp.


struct ScreenVaryings {
    float4 position [[position]];
    float2 uv;  // within the picture
    float2 at;  // on the screen
};

vertex ScreenVaryings screenVertex(uint vid [[vertex_id]]) {
    ScreenVaryings out;
    out.at = out.uv = float2(vid == 1 ? 2 : 0, vid == 2 ? 2 : 0);
    out.position = float4(out.at.x * 2 - 1, 1 - out.at.y * 2, 0.5f, 1);
    return out;
}

// Makes a small picture of what shines, as addGlare() in engine/render/glare.cpp does: 16 pixels become one.
fragment float4 glareFragment(ScreenVaryings in [[stage_in]], constant GlareUniforms& g [[buffer(BufferMaterial)]],
                              texture2d<float> scene [[texture(TextureScene)]]) {
    const int2 last = int2(scene.get_width(), scene.get_height()) - 1, from = int2(in.position.xy) * 4;
    float3 sum = 0;
    for (int i = 0; i < 16; ++i) {
        const float4 c = scene.read(uint2(min(from + int2(i & 3, i >> 2), last)));
        sum += c.rgb * ((1 - c.a) / max(max3(c.r, c.g, c.b), 1.0f / 255));
    }
    return float4(sum / 16, 1);
}

fragment float4 glareBlurFragment(ScreenVaryings in [[stage_in]], constant GlareUniforms& g [[buffer(BufferMaterial)]],
                                  texture2d<float> glare [[texture(TextureScene)]]) {
    const float bell[8] = {0.134598f, 0.127325f, 0.107778f, 0.081638f, 0.055335f, 0.033562f, 0.018216f, 0.008847f};  // kGlareBell
    float3 sum = glare.sample(clamped, in.at, level(0)).rgb * bell[0];
    for (int i = 1; i < 8; ++i)
        sum += (glare.sample(clamped, in.at + g.step * float(i), level(0)).rgb + glare.sample(clamped, in.at - g.step * float(i), level(0)).rgb) * bell[i];
    return float4(sum, 1);
}

// `blur`: which of the scene's smaller sizes is seen.
static float4 finishedScreen(ScreenVaryings in, constant ScreenUniforms& e, float blur, texture2d<float> scene, texture2d<float> glare) {
    const float2 off = in.at * 2 - 1, apart = e.places.xy * saturate(0.8f - off * off), one = in.at + apart;
    float3 c = scene.sample(clamped, one, level(blur)).rgb;
    if (e.levels.y > 0 && e.levels.z > 0) {
        constexpr int steps = 16;  // kRadialSteps
        float3 sum = 0;
        float all = 0;
        for (int i = 0; i < steps; ++i) {
            const float k = 1 - e.levels.y * float(i) / float(steps - 1), w = float(steps - i);
            sum += scene.sample(clamped, k * one + (1 - k) * e.places.zw, level(0)).rgb * (w * w);
            all += w * w;
        }
        sum = min(sum * (4.0f / 3 / all), 1.0f);
        c = mix(c, sum, sqrt(saturate(saturate(dot(sum, float3(0.33f, 0.59f, 0.11f))) * e.levels.z)));
    }
    if (any(e.places.xy != 0)) c = mix(c, scene.sample(clamped, in.at - apart, level(blur)).rgb, 0.5f);
    if (e.glare.x > 0) c = min(c + glare.sample(clamped, in.at, level(0)).rgb * e.glare.x, 1.0f);
    c = mix(c, float3(dot(c, float3(0.33f, 0.59f, 0.11f))), e.levels.w);
    return float4(c, 1);
}

fragment float4 screenFragment(ScreenVaryings in [[stage_in]], constant ScreenUniforms& e [[buffer(BufferMaterial)]],
                               texture2d<float> scene [[texture(TextureScene)]], texture2d<float> glare [[texture(TextureGlare)]]) {
    return finishedScreen(in, e, e.levels.x, scene, glare);
}

// The same with what is far, or near, out of focus: rage::FocusTerms::level().
fragment float4 screenFocusFragment(ScreenVaryings in [[stage_in]], constant ScreenUniforms& e [[buffer(BufferMaterial)]],
                                    texture2d<float> scene [[texture(TextureScene)]], texture2d<float> glare [[texture(TextureGlare)]],
                                    depth2d<float> depths [[texture(TextureDepth)]]) {
    const float d = depths.read(uint2(in.position.xy)), away = e.depths.x / max(d, 1e-9f) - e.focus.x;
    const float share = min(1.0f, away < 0 ? -away * e.focus.y : away * e.focus.z);
    const float further = d > e.depths.y ? 0.0f : log2(1 + (exp2(share * e.focus.w) - 1) * e.depths.z);
    return finishedScreen(in, e, e.levels.x + further, scene, glare);
}

vertex ScreenVaryings screenPictureVertex(uint vid [[vertex_id]], constant ScreenPictureUniforms& p [[buffer(BufferMaterial)]]) {
    ScreenVaryings out;
    out.uv = float2(vid & 1, vid >> 1);
    const float4 pair = p.corners[vid >> 1];
    out.at = vid & 1 ? pair.zw : pair.xy;
    out.position = float4(out.at.x * 2 - 1, 1 - out.at.y * 2, 0.5f, 1);
    return out;
}

static float2 mirrored(float2 at) { return 1 - abs(1 - 2 * at); }

// The scene with the glare around what shines, as screenFragment shows it.
static float3 behindGlass(texture2d<float> scene, texture2d<float> glare, float2 at, constant ScreenPictureUniforms& p) {
    const float3 c = scene.sample(clamped, at, level(p.blur)).rgb;
    return p.glare > 0 ? min(c + glare.sample(clamped, at, level(0)).rgb * p.glare, 1.0f) : c;
}

fragment float4 screenPictureFragment(ScreenVaryings in [[stage_in]], constant ScreenPictureUniforms& p [[buffer(BufferMaterial)]],
                                      texture2d<float> picture [[texture(TextureAlbedo)]], texture2d<float> other [[texture(TextureOther)]],
                                      texture2d<float> scene [[texture(TextureScene)]], texture2d<float> glare [[texture(TextureGlare)]]) {
    const float s = p.color.w;
    const float2 uv = p.rect.xy + in.uv * p.rect.zw;
    float3 c = 0;
    float a = 0;
    switch (p.kind) {  // ScreenPicture::Kind
        case 0: {
            const float4 t = picture.sample(clamped, uv);
            c = t.rgb * p.color.rgb, a = t.a * s;
            break;
        }
        case 1: {
            const float4 t = picture.sample(clamped, mirrored(in.uv));
            c = (behindGlass(scene, glare, in.at, p) + 0.2f) * t.rgb * p.color.rgb * 0.5f, a = smoothstep(1 - s, 1.27f - s, t.a);
            break;
        }
        case 2: {
            const float ring = picture.sample(clamped, uv).a;
            c = other.sample(clamped, float2(clamp(ring, 0.01f, 0.99f), 0.5f), level(0)).rgb * p.color.rgb, a = ring * s;
            break;
        }
        case 3: {
            float spike = picture.sample(clamped, float2(1 - uv.y, uv.x)).b;
            spike = clamp(spike * smoothstep(1 - s, 1.2f - s, spike), 0.001f, 0.99f);
            c = other.sample(clamped, float2(spike, 0.5f), level(0)).rgb * p.color.rgb, a = spike;
            break;
        }
        case 4: {
            const float4 t = other.sample(clamped, mirrored(in.at), level(0));
            c = t.rgb * p.color.rgb, a = t.a * picture.sample(clamped, uv).g * s;
            break;
        }
        case 5: {
            const float4 t = picture.sample(clamped, uv);
            c = behindGlass(scene, glare, in.at + (t.xy * 2 - 1) * p.bend, p) * (p.color.rgb + t.z) + t.w;
            a = saturate(1 - t.z * 1.65f) * s;
            break;
        }
        case 6: {
            const float4 t = picture.sample(clamped, uv);
            c = behindGlass(scene, glare, in.at + (t.xy * 2 - 1) * (p.bend * t.w * s), p) * p.color.rgb, a = saturate(t.w * s * 8);
            break;
        }
    }
    a = saturate(a);
    return float4(saturate(c) * a, a);
}

// ---- Water ----------------------------------------------------------------------------------------

struct WaterVaryings {
    float4 position [[position]];
    float3 world;
    float depth;
    half4 masks;  // red: churns, green: foam, alpha: there is water
    float2 uv;
};

vertex WaterVaryings waterVertex(uint vid [[vertex_id]], uint iid [[instance_id]],
                                 const device VertexData* vertices [[buffer(BufferVertices)]],
                                 constant FrameUniforms& frame [[buffer(BufferFrame)]],
                                 const device InstanceUniforms* instances [[buffer(BufferInstances)]]) {
    const device VertexData& v = vertices[vid];
    float4 at = instances[iid].model * float4(float3(v.position), 1);
    WaterVaryings out;
    out.position = frame.viewProjection * at;
    out.world = at.xyz;
    out.depth = out.position.w;
    out.masks = half4(uchar4(v.color)) / 255.0h;
    out.uv = float2(v.uv);
    return out;
}

// The same steps as shadeWater() in engine/render/effects.cpp.
fragment float4 waterFragment(WaterVaryings in [[stage_in]], constant FrameUniforms& frame [[buffer(BufferFrame)]],
                              constant MaterialUniforms& mat [[buffer(BufferMaterial)]],
                              texture2d<float> picture [[texture(TextureAlbedo)]], texturecube<half> around [[texture(TextureAround)]],
                              sampler repeating [[sampler(SamplerRepeat)]]) {
    constexpr sampler cube(filter::linear, mip_filter::nearest, address::clamp_to_edge);
    const float4 waves[4] = {float4(0.80f, 0.60f, 1.00f, 0.100f), float4(-0.55f, 0.84f, 1.73f, 0.090f),
                             float4(0.25f, -0.97f, 3.10f, 0.085f), float4(-0.92f, -0.39f, 5.30f, 0.070f)};
    const float speeds[4] = {175, 255, 366, 493};  // so often in kPictureSeconds: see engine/render/effects.h
    const float ripple = mat.reflection.w;
    float3 toEye = frame.eye.xyz - in.world;
    float away = length(toEye);
    float calm = 1 / (1 + away / (30 * ripple));
    float2 slope = float2(0.0f);
    float foam = 0, white = 1;
    if (mat.textured > 0) {
        const float4 large = mat.waterWaves[0], small = mat.waterWaves[1], white3 = mat.waterWaves[2];
        float t = frame.eye.w;
        float2 a = picture.sample(repeating, in.uv * large.xy + large.zw * t).xy, b = picture.sample(repeating, in.uv * small.xy + small.zw * t).xy;
        slope = (a + b - 1) * (1.2f + 3 * float(in.masks.r));
        float4 f = picture.sample(repeating, in.uv * white3.xy + slope * 0.03f + white3.zw * t);
        foam = saturate(f.z * 1.6f) * float(in.masks.g), white = 0.6f + 1.2f * f.w;
    } else {
        for (uint i = 0; i < 4; ++i) {
            float4 w = waves[i];
            float phase = dot(in.world.xy, w.xy) * w.z * 6.2831853f / ripple + frame.eye.w * speeds[i] * (6.2831853f / 1000);
            slope += w.xy * (cos(phase) * w.w * calm);
        }
    }
    for (int i = 0; i < int(frame.ringCount); ++i) {
        float4 r = frame.rings[i];
        float2 d = in.world.xy - r.xy;
        float l = length(d), from = (l - r.z) * 0.08f;
        slope += d * (r.w * sin(from * 4.5f) * exp(-from * from) / max(l, 1.0f));
    }
    float3 n = normalize(float3(-slope, 1.0f)), v = toEye / max(away, 1e-6f);
    float mirror = 0.04f + 0.96f * pow(1 - saturate(abs(dot(n, v))), 5.0f);
    float glint = pow(saturate(dot(n, normalize(v + frame.toSun.xyz))), 300.0f) * calm;
    float up = saturate(2 * dot(n, v) * n.z - v.z);
    float3 shown = mat.reflection.xyz * (0.75f + 0.5f * up);
    if (mat.waterLevel >= 0) shown = mix(shown, float3(around.sample(cube, n * (2 * dot(n, v)) - v, level(mat.waterLevel)).rgb), frame.around.w);
    float3 c = mix(mat.baseColor.xyz, shown, mirror) * clamp(1 - 0.8f * dot(slope, v.xy), 0.4f, 2.0f) + frame.sunColor.xyz * glint;
    c = mix(c, mat.reflection.xyz * white, foam);
    float a = saturate(mat.baseColor.w + (1 - mat.baseColor.w) * mirror + glint + foam) * float(in.masks.a);
    c = float3(finishColor(half3(c), in.depth, 0.0h, 0.0f, frame));
    return float4(c, a);
}
