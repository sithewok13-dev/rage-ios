#include <metal_stdlib>
#include "ShaderTypes.h"
using namespace metal;

// Must match rage::Vertex (52 bytes).
struct VertexData {
    packed_float3 position;
    packed_float3 normal;
    packed_float4 tangent;
    packed_float2 uv;
    uchar4 color;
};

struct Varyings {
    float4 position [[position]];
    float3 normal;
    float2 uv;
    half4 color;
};

constant bool alphaMask [[function_constant(0)]];

vertex Varyings sceneVertex(uint vid [[vertex_id]], uint iid [[instance_id]],
                            const device VertexData* vertices [[buffer(BufferVertices)]],
                            constant FrameUniforms& frame [[buffer(BufferFrame)]],
                            const device InstanceUniforms* instances [[buffer(BufferInstances)]]) {
    const device VertexData& v = vertices[vid];
    const device InstanceUniforms& inst = instances[iid];
    Varyings out;
    out.position = frame.viewProjection * (inst.model * float4(float3(v.position), 1));
    float3 n = v.normal;
    out.normal = normalize(inst.normal0.xyz * n.x + inst.normal1.xyz * n.y + inst.normal2.xyz * n.z);
    out.uv = v.uv;
    out.color = half4(v.color) / 255.0h;
    return out;
}

// Keep in step with the software renderer (engine/render/preview): CI compares the two.
fragment half4 sceneFragment(Varyings in [[stage_in]], bool front [[front_facing]],
                             constant FrameUniforms& frame [[buffer(BufferFrame)]],
                             constant MaterialUniforms& mat [[buffer(BufferMaterial)]],
                             texture2d<half> albedo [[texture(0)]], sampler smp [[sampler(0)]]) {
    half4 c = albedo.sample(smp, in.uv) * half4(mat.baseColor) * in.color;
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
