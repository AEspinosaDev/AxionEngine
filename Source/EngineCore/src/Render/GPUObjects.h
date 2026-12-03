#pragma once
#include <Axion/Common/Math.h>
#include <Render/GPUShared.h> 

AXION_NAMESPACE_BEGIN

namespace Core::Render {

// Limits of a particle identifier in the visibility buffer: 1 bit flag | 8 bits system | 23 bits particle
constexpr u32 MAX_GPU_PARTICLE_SYSTEMS = 1u << 8;
constexpr u32 MAX_PARTICLES_PER_SYSTEM = 1u << 23;

// -----------------------------------------------------------------------------
// PERSISTENT DATA (CPU ONLY CACHE METADATA)
// -----------------------------------------------------------------------------

// Persistent side of a particle system: its GPU buffer outlives the per frame GPUParticleSystem.
// CPU only: never uploaded, its heap IDs are copied to GPUParticleSystem every frame.
struct GPUParticleBuffer {
    u32  srvHeapID            = AXION_INVALID_U32;
    u32  uavHeapID            = AXION_INVALID_U32;
    u32  visibleListSRVHeapID = AXION_INVALID_U32;
    u32  visibleListUAVHeapID = AXION_INVALID_U32;
    u32  particleCount        = 0; ///< Simulated particles the buffers hold
    u32  lastFrameUsed        = 0;
    u32  ownerEntity          = AXION_INVALID_U32;
    u32  seedingVersion       = 0; ///< Version of the settings the particles were seeded with
    bool valid                = false;
    bool needsReset           = false; ///< The buffers were just created, or the seeding settings changed
};

// Cascaded Shadow Map
struct GPUCascadedSM {
    u32 srvHeapID = AXION_INVALID_U32; // Depth formats have no UAV
    u32 res;                           // Base Resolution

    u32  lastFrameUsed = 0;
    u32  ownerEntity   = AXION_INVALID_U32;
    bool valid         = false;
    u32  pad;
};

// -----------------------------------------------------------------------------
// MESSAGE QUEUES  
// -----------------------------------------------------------------------------
// GPUScene cannot allocate GPU memory directly (it's API agnostic).
// It uses these structures to send "Orders" to the Renderer/Allocator.

// Order: "Please upload this raw CPU data to VRAM and tell me the offsets"
struct PendingMeshUpload {
    u32                                   GPUMeshID;    // Destination Slot in _meshCache
    std::shared_ptr<Assets::GeometryData> geometryData; // Optional meshlet data for AS-capable meshes
};

// Order: "This slot is empty, please mark this VRAM region as free"
struct PendingMeshFree {
    u32 geometryPageID; ///< Page whose allocators get the regions back

    u32 vertexOffset;
    u32 vertexSize;
    u32 indexOffset;
    u32 indexSize;
    u32 meshletOffset;
    u32 meshletSize;
    u32 meshletVertexOffset;
    u32 meshletVertexSize;
    u32 meshletPrimitiveOffset;
    u32 meshletPrimitiveSize;
    u32 GPUMeshID; // Slot to recycle
};

// // Order: "Please upload this raw CPU data to VRAM and tell me the offsets"
struct PendingMaterialUpload {
    u32                GPUMaterialID;
    STLW::Vector<byte> payload;
};

// // Order: "This slot is empty, please mark this VRAM region as free"
struct PendingMaterialFree {
    u32 bufferOffset;
    u32 payloadSize;
    u32 GPUMaterialID;
};

struct PendingTextureUpload {
    u32                                    slot;
    std::shared_ptr<Assets::TexturePixels> pixels;
    Graphics::Format                       format;
    Extent3D                               extent;
    String64                               name;
};

// Order: "Please create the GPU buffer of this slot and tell me its heap IDs"
struct PendingParticleBufferUpload {
    u32 slot; // Destination Slot in _particleBufferCache
    u32 particleCount;
};

//
struct PendingCSMUpload {
    u32 slot; // Destination Slot in _csmCache
    u32 shadowRes;
};

} // namespace Core::Render

AXION_NAMESPACE_END
