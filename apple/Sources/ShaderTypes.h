// Shared between Shaders.metal and the renderer.
#pragma once
#include <simd/simd.h>

enum { BufferVertices = 0, BufferFrame = 1, BufferInstances = 2, BufferMaterial = 3, BufferSkin = 4, BufferJoints = 5 };
enum { TextureAlbedo = 0, TexturePageTable = 1, TexturePagePool = 2, TextureBehind = 3, TextureOther = 4, TextureScene = 5, TextureGlare = 6, TextureShine = 7, TextureAround = 8, TextureAroundBefore = 9, TextureDepth = 10 };
enum { SamplerRepeat = 0, SamplerPages = 1 };
enum { ConstantMask = 0, ConstantVirtual = 1, ConstantSkinned = 2, ConstantBlend = 3, ConstantReflects = 4 };

// Colours are encoded for the screen, not linear; see engine/render/look.h.
struct FrameUniforms {
    simd_float4x4 viewProjection;
    simd_float4 toSun;  // xyz unit direction towards the sun
    simd_float4 sunColor;  // for the glint on water
    simd_float4 eye;  // and the time in seconds
    // rage::FinishTerms
    simd_float4 fogColor;                    // w: exposure
    simd_float4 fog;                         // start, end, density (0: no fog), 1 with grading
    simd_float4 shadow, midtone, highlight;  // w of the first: desaturate
    simd_float4 dodge, burn, burnOffset, gain, under;
    simd_float4 bend;       // w: from where on
    simd_float4 toe;        // w: up to where
    simd_float4 bendGain;   // w: the one after exposure
    float derivativeScale;  // 1, or less in the small picture that finds out which pages are in use
    float ringCount;
    float wind;  // RenderQuality::wind()
    float lift;  // rage::liftOf(); 1: nothing changes
    simd_float4 rings[8];  // rage::DynamicFrame::rings
    simd_float4 around;    // Surroundings::first of the two that are reflected, the share of the first one, and RenderQuality::extras: engine/render/shine.h
    simd_float4 less;      // rage::FinishTerms::less
};

struct InstanceUniforms {
    simd_float4x4 model;
    simd_float4 normal0, normal1, normal2;  // columns of the normal matrix; w: the sun's light here
    simd_float4 tint;
    simd_float4 light[6];     // rage::PlaceLight::cube
    unsigned int firstJoint;  // skinned only
    unsigned int firstWound, woundCount;  // as rows of the joints; engine/render/wounds.h
    unsigned int wounded;
};

struct MaterialUniforms {
    simd_float4 baseColor;
    simd_float4 virtualRect;
    simd_float4 mirror;      // rage::Material::mirror
    simd_float4 grazing, grazingShine;  // rage::Material
    simd_float4 reflection;  // of water, and the length of its ripples; 0 for all else
    simd_float4 waterWaves[3];  // rage::Material::waterWaves
    float alphaCutoff;
    float lit;       // 1: by InstanceUniforms, 0: not at all
    float twoSided;  // 0 or 1
    unsigned int virtualTexture;  // number + 1; 0 for none
    // These five are for virtual textures only.
    unsigned int pagesWide;  // at level 0
    float lastLevel;
    float pageSize, pageBorder;  // texels
    float poolSize;              // texels along a side of the pool
    float vertexScale;           // of the vertex colours
    float glow;                  // Material::glow
    float sky;                   // 1: no fog
    float nearFade;              // Material::nearFade, or so much that it changes nothing
    float softDepth;             // Material::softDepth
    float edgeFade;              // 0 or 1
    float textured;              // of water only: 1 with a texture, 0 without
    float shines;                // how much of its light goes into the glare around it: Material::glare
    float softEdge;              // Material::softEdge
    float shift[2];              // added to texture coordinates
    float litByVertex;           // Material::litByVertex: the vertex colour is the light
    float waterLevel;            // of water only: the level of what is around it that it shows; below 0: only the mean colour
    float sways;                 // Material::sways
    float reaches;               // Material::reaches
};

// rage::ScreenEffects
struct ScreenUniforms {
    simd_float4 levels;  // blur, radialReach, radialShare, drained
    simd_float4 places;  // doubleVision, radialAt
    simd_float4 glare;   // how strong it is
    // rage::FocusTerms; screenFocusFragment only
    simd_float4 focus;   // focus, byNear, byFar, most
    simd_float4 depths;  // depth 1 is so far away, from which depth on it is in the hands, tall
};

// ThrownDraw in engine/render/thrown.h
struct ThrownUniforms {
    simd_float4 across, up, along;
    simd_float4 turned[2];
    simd_float4 color;  // w: 1 takes light away, 0 adds it
    simd_float4 fogged;  // x: 0 or 1
};

// engine/render/glare.h
struct GlareUniforms {
    simd_float2 step;  // from one sample to the next, for blurring; one pixel of the large picture, for making it small
    simd_float2 pad;
};

// rage::ScreenPicture
struct ScreenPictureUniforms {
    simd_float4 corners[2];  // upper left, upper right; lower left, lower right
    simd_float4 rect;
    simd_float4 color;  // and strength
    float bend, blur;
    unsigned int kind;
    float glare;  // how strong it is
};
