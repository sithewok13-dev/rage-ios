// Shared between Shaders.metal and the renderer.
#pragma once
#include <simd/simd.h>

enum { BufferVertices = 0, BufferFrame = 1, BufferInstances = 2, BufferMaterial = 3, BufferSkin = 4, BufferJoints = 5 };
enum { TextureAlbedo = 0, TexturePageTable = 1, TexturePagePool = 2 };
enum { SamplerRepeat = 0, SamplerPages = 1 };
enum { ConstantMask = 0, ConstantVirtual = 1, ConstantSkinned = 2 };

struct FrameUniforms {
    simd_float4x4 viewProjection;
    simd_float4 toSun;  // xyz unit direction towards the sun
    simd_float4 sunColor;
    simd_float4 ambientUp;
    simd_float4 ambientDown;
    simd_float4 eye;  // and the time in seconds
    float derivativeScale;  // 1, or less in the small picture that finds out which pages are in use
    float pad[3];
};

struct InstanceUniforms {
    simd_float4x4 model;
    simd_float4 normal0, normal1, normal2;  // columns of the normal matrix, w unused
    simd_float4 tint;
    unsigned int firstJoint;  // skinned only
    unsigned int pad[3];
};

struct MaterialUniforms {
    simd_float4 baseColor;
    simd_float4 virtualRect;
    simd_float4 reflection;  // of water, and the length of its ripples; 0 for all else
    float alphaCutoff;
    float unlit;     // 0 or 1
    float twoSided;  // 0 or 1
    unsigned int virtualTexture;  // number + 1; 0 for none
    // The rest is for virtual textures only.
    unsigned int pagesWide;  // at level 0
    float lastLevel;
    float pageSize, pageBorder;  // texels
    float poolSize;              // texels along a side of the pool
    float pad[3];
};
