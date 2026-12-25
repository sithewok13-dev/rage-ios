// Shared between Shaders.metal and the renderer.
#pragma once
#include <simd/simd.h>

enum { BufferVertices = 0, BufferFrame = 1, BufferInstances = 2, BufferMaterial = 3 };

struct FrameUniforms {
    simd_float4x4 viewProjection;
    simd_float4 toSun;  // xyz unit direction towards the sun
    simd_float4 sunColor;
    simd_float4 ambientUp;
    simd_float4 ambientDown;
};

struct InstanceUniforms {
    simd_float4x4 model;
    simd_float4 normal0, normal1, normal2;  // columns of the normal matrix, w unused
};

struct MaterialUniforms {
    simd_float4 baseColor;
    float alphaCutoff;
    float unlit;     // 0 or 1
    float twoSided;  // 0 or 1
    float pad;
};
