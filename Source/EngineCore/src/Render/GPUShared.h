// GPUShared.h
// GPU data types shared by C++ (GPUScene uploads) and Slang (Scene.slang includes this file)
// Only what the shaders read lives here. CPU-only bookkeeping stays in GPUObjects.h.
//

// Layout rules (both sides must agree byte by byte):
//  - No bool: 1 byte in C++, 4 bytes in shaders.
//  - float3 only when followed by a 4 byte scalar (glm::vec3 is 12 bytes, as in a StructuredBuffer).
//  - GPUFrame is a ConstantBuffer: arrays inside it only of 16 byte elements (cbuffer arrays pad every element to 16 bytes).
//  - Every struct has a size static_assert at the end of the file.
// Getters for the shaders go in Scene.slang as extensions, not here.

#pragma once

#ifdef __cplusplus
#include <Axion/Common/Math.h>

#define SHADER_PUBLIC                ///< Slang access modifier, nothing in C++
#define SHADER_INIT( value ) = value ///< C++ default member value. Shaders keep plain data

AXION_NAMESPACE_BEGIN

namespace Core::Render {

// Shader type names over the engine math types
using uint     = u32;
using float3   = Math::Vec3;
using float4   = Math::Vec4;
using float4x4 = Math::Mat4;

#else

#define SHADER_PUBLIC public // Visible to the modules that import Scene
#define SHADER_INIT( value )

#endif

// Render Flags (GPUFrame::renderFlags). Shaders read them through the GPUFrame extension in Scene.slang: macros don't leave that module
#define RENDER_FLAG_TAA_ENABLED ( 1u << 0 )

// Max global suported cascade slices
#define AXION_MAX_CASCADES 8u

// -----------------------------------------------------------------------------
// TRANSIENT DATA (PER-FRAME)
// -----------------------------------------------------------------------------
// Cleared and rebuilt every GPUScene update. Linear GPU access (StructuredBuffers, gFrame is a ConstantBuffer).

SHADER_PUBLIC struct GPUCamera {
    SHADER_PUBLIC float4x4 viewProj;
    SHADER_PUBLIC float4x4 jitteredViewProj;
    SHADER_PUBLIC float4x4 prevViewProj;
    SHADER_PUBLIC float4x4 invProj;
    SHADER_PUBLIC float4x4 view;
    SHADER_PUBLIC float4   camPos_Time; ///< xyz = camera position | w = time
    SHADER_PUBLIC float4   res_Clip;    ///< xy = resolution | zw = clipping planes (near, far)
    SHADER_PUBLIC float4   frustrumPlanes[6];
};

SHADER_PUBLIC struct GPUSceneInfo {
    SHADER_PUBLIC float4 params;  ///< x = light count | y = instance count | z = environment count | w = unused
    SHADER_PUBLIC float4 aabbMin; ///< xyz = AABB min | w = unused
    SHADER_PUBLIC float4 aabbMax; ///< xyz = AABB max | w = unused
};

/// @brief Global per-frame constants (gFrame, ConstantBuffer: 16 byte aligned)
SHADER_PUBLIC struct GPUFrame {
    SHADER_PUBLIC GPUCamera    camera; ///< Without SHADER_PUBLIC the modules that import Scene can't reach it
    SHADER_PUBLIC GPUSceneInfo scene;

    // Render Info
    SHADER_PUBLIC uint frameNum     SHADER_INIT( 0 );    ///< Animates the stochastic filters
    SHADER_PUBLIC float time        SHADER_INIT( 0.0f ); ///< Seconds since the start
    SHADER_PUBLIC float delta       SHADER_INIT( 0.0f ); ///< Seconds since the previous frame
    SHADER_PUBLIC uint renderFlags  SHADER_INIT( 0 );    ///< RENDER_FLAG_* (filled by the renderer)

    // Bindless defaults (filled by the renderer, not by GPUScene)
    SHADER_PUBLIC uint fallbackTex2DID  SHADER_INIT( AXION_INVALID_U32 ); ///< Used while a material texture is not uploaded yet
    SHADER_PUBLIC uint linearSamplerID  SHADER_INIT( AXION_INVALID_U32 );
    SHADER_PUBLIC uint materialBufferID SHADER_INIT( AXION_INVALID_U32 ); ///< Global material payloads (ByteAddressBuffer)
    SHADER_PUBLIC uint shadowSamplerID  SHADER_INIT( AXION_INVALID_U32 );
};

/// @brief Per-object data (gInstances)
SHADER_PUBLIC struct GPUInstance {
    SHADER_PUBLIC float4x4 modelMatrix;
    SHADER_PUBLIC float4x4 prevModelMatrix;
    SHADER_PUBLIC float4x4 normalMatrix;
    SHADER_PUBLIC uint     meshID;
    SHADER_PUBLIC uint     materialID;
    SHADER_PUBLIC uint     active;
    SHADER_PUBLIC uint     raytraced;
};

/// @brief Per-system data of a particle system (gParticleSystems)
SHADER_PUBLIC struct GPUParticleSystem {
    SHADER_PUBLIC float4x4 modelMatrix;

    // Drawing
    SHADER_PUBLIC uint                 meshID;
    SHADER_PUBLIC uint                 materialID;
    SHADER_PUBLIC uint                 count;
    SHADER_PUBLIC uint bufferSRVHeapID SHADER_INIT( AXION_INVALID_U32 ); ///< Read by the drawing. INVALID until the buffer exists

    // Simulation
    SHADER_PUBLIC float4 extent_Size; ///< xyz = extent | w = size
    SHADER_PUBLIC float  speed;
    SHADER_PUBLIC uint   atomicity;
    SHADER_PUBLIC uint   behavior;
    SHADER_PUBLIC uint   seed;

    // Flags
    SHADER_PUBLIC uint       visible;
    SHADER_PUBLIC uint       update;
    SHADER_PUBLIC uint reset SHADER_INIT( 0 ); ///< First frame with a new buffer: the simulation starts from the seed
    SHADER_PUBLIC uint       faceCamera;

    // Particle buffers
    SHADER_PUBLIC uint bufferUAVHeapID      SHADER_INIT( AXION_INVALID_U32 ); ///< Written by the simulation. INVALID until the buffer exists
    SHADER_PUBLIC uint bufferSlot           SHADER_INIT( AXION_INVALID_U32 ); ///< CPU bookkeeping: same index in GPUScene::particleBuffers() and GPUResources::particleBuffers
    SHADER_PUBLIC uint visibleListSRVHeapID SHADER_INIT( AXION_INVALID_U32 ); ///< Visible particles. Read by the drawing
    SHADER_PUBLIC uint visibleListUAVHeapID SHADER_INIT( AXION_INVALID_U32 ); ///< Visible particles. Written by the culling

    // Seeding
    SHADER_PUBLIC float sizeVariation SHADER_INIT( 1.0f ); ///< Each particle is seeded between size / variation and size * variation
    SHADER_PUBLIC uint                _pad[3] SHADER_INIT( {} );
};

/// @brief State of one simulated particle: element of a particle buffer. Only written and read by the GPU (must match Config::PARTICLE_DATA_STRIDE)
SHADER_PUBLIC struct GPUParticle {
    SHADER_PUBLIC float3 position;      ///< Entity space
    SHADER_PUBLIC float  scale;         ///< Over the size of the system
    SHADER_PUBLIC float4 orientation;   ///< Unit quaternion
    SHADER_PUBLIC float4 behaviorState; ///< Depends on the behavior
};

/// @brief Light (gLights)
SHADER_PUBLIC struct GPULight {
    SHADER_PUBLIC float4 pos_Intensity; ///< xyz = position | w = intensity
    SHADER_PUBLIC float4 col_Radius;    ///< xyz = color | w = radius
    SHADER_PUBLIC float4 dir_Type;      ///< xyz = direction / normal | w = type (LIGHT_TYPE_*)

    SHADER_PUBLIC float         spotInnerCos;
    SHADER_PUBLIC float         spotOuterCos;
    SHADER_PUBLIC uint shadowID SHADER_INIT( AXION_INVALID_U32 );
    SHADER_PUBLIC uint          active;
};

/// @brief Shadow of a light (gShadows)
SHADER_PUBLIC struct GPUShadow {
    SHADER_PUBLIC uint mapSRVHeapID;  ///< Texture2DArray (later: atlas)
    SHADER_PUBLIC uint shadowCacheID; ///< CPU bookkeeping: slot in the shadow cache
    SHADER_PUBLIC uint firstView;     ///< Into gShadowViews
    SHADER_PUBLIC uint viewCount;     ///< Slices

    SHADER_PUBLIC float  splitsFar[AXION_MAX_CASCADES]; ///< View-space far of each cascade (cascade selection in the resolve)
    SHADER_PUBLIC float4 srcDir_Position;               ///< Source light direction/position depending on type

    SHADER_PUBLIC uint  samplerID;    ///< Unused for now
    SHADER_PUBLIC float constantBias; ///< Subtracted from the receiver depth before the compare
    SHADER_PUBLIC float normalOffset; ///< Receiver offset along the normal, in texels of the cascade
    SHADER_PUBLIC uint  _pad;
};

/// @brief One rendered view of a shadow, a CSM cascade (gShadowViews)
SHADER_PUBLIC struct GPUShadowView {
    SHADER_PUBLIC float4x4 viewProj;
    SHADER_PUBLIC float4   params;            ///< x = texel world size (normal offset) | y = slice
    SHADER_PUBLIC float4   frustrumPlanes[6]; ///< Gribb-Hartmann, world space. [4] = near: not tested by the shadow culling (pancaking)
};

/// @brief Environment (gEnvs)
SHADER_PUBLIC struct GPUEnvironment {
    SHADER_PUBLIC float4                skyColor_Intensity;
    SHADER_PUBLIC float4                groundColor_Type;
    SHADER_PUBLIC uint colorCubeMapID   SHADER_INIT( AXION_INVALID_U32 );
    SHADER_PUBLIC uint irradianceMapID  SHADER_INIT( AXION_INVALID_U32 );
    SHADER_PUBLIC uint prefilteredMapID SHADER_INIT( AXION_INVALID_U32 );
    SHADER_PUBLIC uint brdfLUTID        SHADER_INIT( AXION_INVALID_U32 );
    SHADER_PUBLIC float4                rotation_BlendDist;
    SHADER_PUBLIC float4                procSettings;
};

// -----------------------------------------------------------------------------
// PERSISTENT DATA (CACHE METADATA)
// -----------------------------------------------------------------------------

/// @brief Geometry slot (gMeshes). Does NOT contain the vertex data: it tells WHERE in the geometry pool (page buffers + offsets) it is
SHADER_PUBLIC struct GPUMesh {
    // Geometry page bindless buffers: heap indices of the page holding the mesh (INVALID until it is resident)
    SHADER_PUBLIC uint vertexHeapID        SHADER_INIT( AXION_INVALID_U32 );
    SHADER_PUBLIC uint indexHeapID         SHADER_INIT( AXION_INVALID_U32 );
    SHADER_PUBLIC uint meshletHeapID       SHADER_INIT( AXION_INVALID_U32 );
    SHADER_PUBLIC uint meshletVertexHeapID SHADER_INIT( AXION_INVALID_U32 );

    // Last heap index + CPU bookkeeping (needed to release the allocations, unused by shaders)
    SHADER_PUBLIC uint meshletPrimitiveHeapID SHADER_INIT( AXION_INVALID_U32 );
    SHADER_PUBLIC uint geometryPageID         SHADER_INIT( AXION_INVALID_U32 ); ///< Page owning the allocations (INVALID = not resident yet)
    SHADER_PUBLIC uint                        meshletVertexCount;
    SHADER_PUBLIC uint                        meshletPrimitiveSize; ///< Bytes (u8 local indices)

    // Byte offsets into the page buffers
    SHADER_PUBLIC uint vertexOffset;
    SHADER_PUBLIC uint indexOffset;
    SHADER_PUBLIC uint vertexCount;
    SHADER_PUBLIC uint indexCount;

    SHADER_PUBLIC float4 bsphere;          ///< xyz = center | w = radius
    SHADER_PUBLIC float4 aabbMin;          ///< xyz = min | w = unused
    SHADER_PUBLIC float4 aabbMax_Topology; ///< xyz = max | w = topology ID

    // Flags and tracking
    SHADER_PUBLIC uint needsAS;
    SHADER_PUBLIC uint valid;
    SHADER_PUBLIC uint lastFrameUsed;
    SHADER_PUBLIC uint originalAssetID;

    // Meshlets: byte offsets into the page meshlet / meshlet vertex / meshlet primitive buffers (0 count if not cooked as meshlets)
    SHADER_PUBLIC uint meshletOffset;
    SHADER_PUBLIC uint meshletVertexOffset;
    SHADER_PUBLIC uint meshletPrimitiveOffset;
    SHADER_PUBLIC uint meshletCount;
};

/// @brief Material header (gMaterials). The payload lives in the global material ByteAddressBuffer
SHADER_PUBLIC struct GPUMaterial {
    SHADER_PUBLIC uint bufferOffset; ///< Into the global material payloads buffer
    SHADER_PUBLIC uint payloadSize;
    SHADER_PUBLIC uint psoBundleID; ///< MaterialLibrary pipeline bundle (archetype + render state)
    SHADER_PUBLIC uint valid;

    SHADER_PUBLIC uint lastFrameUsed;
    SHADER_PUBLIC uint originalAssetID;
    SHADER_PUBLIC uint uv[2];
};

/// @brief GPUScene texture cache slot (gTextures: material payloads store the slot, not the heap index)
SHADER_PUBLIC struct GPUTexture {
    SHADER_PUBLIC uint heapID   SHADER_INIT( AXION_INVALID_U32 ); ///< Bindless index in the global heap. Filled by the renderer once uploaded
    SHADER_PUBLIC uint          valid;
    SHADER_PUBLIC uint refCount SHADER_INIT( 0 ); ///< Owner materials (textures only exist through materials: no lastFrameUsed)
    SHADER_PUBLIC uint          originalAssetID;
};

#ifdef __cplusplus

AXION_STATIC_ASSERT( sizeof( GPUFrame ) == 528, "GPUFrame layout changed: check the ConstantBuffer packing rules" );
AXION_STATIC_ASSERT( sizeof( GPUInstance ) == 208, "GPUInstance layout changed" );
AXION_STATIC_ASSERT( sizeof( GPUParticleSystem ) == 160, "GPUParticleSystem layout changed" );
AXION_STATIC_ASSERT( sizeof( GPUParticle ) == 48, "GPUParticle layout changed: update Config::PARTICLE_DATA_STRIDE" );
AXION_STATIC_ASSERT( sizeof( GPULight ) == 64, "GPULight layout changed" );
AXION_STATIC_ASSERT( sizeof( GPUShadow ) == 48 + 4 * AXION_MAX_CASCADES, "GPUShadow layout changed" );
AXION_STATIC_ASSERT( sizeof( GPUShadowView ) == 176, "GPUShadowView layout changed" );
AXION_STATIC_ASSERT( sizeof( GPUEnvironment ) == 80, "GPUEnvironment layout changed" );
AXION_STATIC_ASSERT( sizeof( GPUMesh ) == 128, "GPUMesh layout changed" );
AXION_STATIC_ASSERT( sizeof( GPUMaterial ) == 32, "GPUMaterial layout changed" );
AXION_STATIC_ASSERT( sizeof( GPUTexture ) == 16, "GPUTexture layout changed" );

} // namespace Core::Render

AXION_NAMESPACE_END

#endif

#undef SHADER_PUBLIC
#undef SHADER_INIT
