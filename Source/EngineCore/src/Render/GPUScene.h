#pragma once
#include "Axion/Common/Helpers.h"
#include "Axion/Core/Scene/Entity.h"
#include "Axion/Core/Scene/Scene.h"
#include "Axion/Graphics/Handle.h"
#include <Axion/Common/Containers/STLWrapper/Lists.h>

#include <Render/GPUObjects.h>
#include <Render/MaterialLibrary.h>

#include <span>

AXION_NAMESPACE_BEGIN

namespace Core::Render {

// Flags to control the data transformation pipeline during the update.
enum GPUSceneUpdateFlags : u32
{
    GPUSceneNone               = 0,      // Must be 0: the flags are tested as ( flags & X ) != GPUSceneNone
    GPUSceneForceRaytrace      = 1 << 1, // Force all objects to be marked for Raytracing AS
    GPUSceneTransposeMatrices  = 1 << 2, // Required for DX12 (Row-Major vs Col-Major mismatch)
    GPUSceneForgetCache        = 1 << 3, // Force a full cache rebuild (useful for level reload)
    GPUSceneSortInstances      = 1 << 4, // Instances will be sorted by material archetype, primitive and distance if needed. Particle systems, by material bundle
    GPUSceneEnableCameraJitter = 1 << 5,
    GPUSceneProcessShadowMaps  = 1 << 6,
    // Enable camera Jitter for temporal filtering
};

struct GPUSceneShadowMapSettings {
    u32 maxCascades;
    u32 cascadedSMRes;
    u32 cascadedSMSamplerID;
    u32 shadowAtlasRes;
};

AXION_ENUM_CLASS_FLAG_OPERATORS( GPUSceneUpdateFlags );

// -----------------------------------------------------------------------------
// GPU SCENE MIDDLEWARE
// -----------------------------------------------------------------------------
/**
 * @brief Acts as a bridge between high-level ECS logic and low-level GPU buffers.
 * * Responsibilities:
 * 1. Data Transformation: Converts ECS Components to linear GPU-ready structs (PODs).
 * 2. Cache Management: Maps CPU Asset IDs to GPU Slots using O(1) LUTs.
 * 3. Memory Lifecycle: Detects unused assets (GC) and requests Uploads/Releases via queues.
 * * @note This class is Renderer-Agnostic. It prepares data, it does not issue Draw Calls.
 */
class GPUScene
{
public:
    GPUScene()  = default;
    ~GPUScene() = default;

    // -- Read-Write Accessors for the Renderer --
    // The Renderer consumes these vectors to fill the Volatile Allocators (LinearAllocators)
    GPUFrame&                        frame() { return _frame; }
    STLW::Vector<GPUInstance>&       instances() { return _instances; }
    STLW::Vector<GPULight>&          lights() { return _lights; }
    STLW::Vector<GPUEnvironment>&    environments() { return _environments; }
    STLW::Vector<GPUParticleSystem>& particleSystems() { return _particleSystems; }
    STLW::Vector<GPUShadow>&         shadows() { return _shadows; }
    STLW::Vector<GPUShadowView>&     shadowViews() { return _shadowViews; }

    STLW::Vector<u32>& CSMsInstanceRedirection() { return _csmInstanceRedirection; }

    // Persistent cache access (Used to bind SRVs for geometry)
    STLW::Vector<GPUMesh>& meshes() { return _meshCache.cache; }
    // Persistent cache access (Used to bind SRVs for materials)
    STLW::Vector<GPUMaterial>& materials() { return _materialCache.cache; }
    // Persistent cache access (Used to bind SRVs for textures)
    STLW::Vector<GPUTexture>& textures() { return _textureCache.cache; }
    // Persistent cache access (Used to create and release the particle buffers)
    STLW::Vector<GPUParticleBuffer>& particleBuffers() { return _particleBufferCache.cache; }
    // Persistent cache access (Used to create and release the CSMs)
    STLW::Vector<GPUCascadedSM>& CSMs() { return _csmCache.cache; }

    // Command Queues consumption
    STLW::Queue<PendingMeshUpload>&           pendingMeshUploads() { return _pendingMeshUploads; }
    STLW::Queue<PendingMeshFree>&             pendingMeshReleases() { return _pendingMeshReleases; }
    STLW::Queue<PendingMaterialUpload>&       pendingMaterialUploads() { return _pendingMtlUploads; }
    STLW::Queue<PendingMaterialFree>&         pendingMaterialReleases() { return _pendingMtlReleases; }
    STLW::Queue<PendingTextureUpload>&        pendingTextureUploads() { return _pendingTextureUploads; }
    STLW::Queue<u32>&                         pendingTextureReleases() { return _pendingTextureReleases; }
    STLW::Queue<PendingParticleBufferUpload>& pendingParticleBufferUploads() { return _pendingParticleBufferUploads; }
    STLW::Queue<u32>&                         pendingParticleBufferReleases() { return _pendingParticleBufferReleases; }
    STLW::Queue<PendingCSMUpload>&            pendingCSMUploads() { return _pendingCSMUploads; }
    STLW::Queue<u32>&                         pendingCSMReleases() { return _pendingCSMReleases; }

    struct SortKey {
        u64 key;
        u32 originalInstanceIdx;

        void unpack( u32& psoBundleID, u32& meshID ) const {
            psoBundleID = (u32)( ( key >> 40 ) & 0xFFFFFF );
            meshID      = (u32)( key & 0xFFFFFFFF );
        }
    };

    const STLW::Vector<SortKey>& getSortedKeys() const { return _sortedKeys; }

    // Query
    bool hasPendingUploads() const;
    bool hasPendingReleases() const;

    /**
     * @brief Main processing function. Rebuilds the transient data for the current frame.
     * @param cpuScene Source of truth (ECS Registry).
     * @param cameraEntity The point of view for this render pass (Culling/ViewProj).
     * @param flags Modifiers for the update pipeline (e.g., DX12 Transpose).
     */
    void update( const Scene::Scene&       cpuScene,
                 Scene::Entity&            cameraEntity,
                 IMaterialLibrary&         mtlLib,
                 const Extent2D&           resolution,
                 float                     deltaTime,
                 GPUSceneShadowMapSettings smSettings,
                 GPUSceneUpdateFlags       flags = GPUSceneNone );

    void setGCMode( Graphics::GCMode mode ) { _resourceTTL = (u32)mode; }

private:
    // -- Internal Pipeline Stages --
    void reset( float dt );

    void processInstances( const Scene::Scene& cpuScene,
                           IMaterialLibrary&   mtlLib,
                           bool                sort,
                           bool                transpose,
                           bool                forceRaytrace );
    void processParticles( const Scene::Scene& cpuScene, IMaterialLibrary& mtlLib, bool sort, bool transpose );
    u32  processMesh( const Axion::Core::Assets::AssetManager* assets, const Axion::Core::Assets::MeshHandle& cpuMeshHandle );
    u32  processMaterial( const Axion::Core::Assets::AssetManager*   assets,
                          IMaterialLibrary&                          mtlLib,
                          std::pair<const byte*, size_t>&            dirtyLUT,
                          const Axion::Core::Assets::MaterialHandle& cpuMtlHandle );
    u32  processTexture( const Axion::Core::Assets::AssetManager* assets, const Axion::Core::Assets::TextureHandle& cpuHandle, u32 materialGpuCacheIndex );

    u32 processParticleBuffer( ECS::EntityID entity, u32 particleCount );
    u32 processCSM( ECS::EntityID entity, u32 shadowRes );

    void processLights( const Scene::Scene&              cpuScene,
                        Scene::Entity&                   cameraEntity,
                        const Extent2D&                  resolution,
                        const GPUSceneShadowMapSettings& smSeetings,
                        bool                             transpose,
                        bool                             processShadows );

    void processFrame( Scene::Entity& cameraEntity, const Extent2D& resolution, bool transpose, bool jitter );
    void processEnvironments( const Scene::Scene& cpuScene );

    void runGC();

    /// @brief Velocity: world matrix of the entity in the previous frame, and stores the current one for the next.
    /// @return The current matrix if the entity was not processed in the previous frame (new or hidden): no velocity
    Math::Mat4 exchangePrevWorldMatrix( ECS::EntityID entity, const Math::Mat4& world );

    AXION_FORCE_INLINE u64 makeSortKey( u32 psoBundleID, u32 meshID ) {
        // [Bundle 24b] [Unused 8b] [Mesh 32b]
        return ( ( (u64)psoBundleID & 0xFFFFFF ) << 40 ) | (u64)meshID;
    }

    // -------------------------------------------------
    // -- Transient Data (Cleared every frame) --
    // -------------------------------------------------
    GPUFrame                        _frame;
    STLW::Vector<GPUInstance>       _instances;
    STLW::Vector<GPULight>          _lights;
    STLW::Vector<GPUEnvironment>    _environments;
    STLW::Vector<GPUParticleSystem> _particleSystems;
    STLW::Vector<GPUShadow>         _shadows;
    STLW::Vector<GPUShadowView>     _shadowViews;

    // Transient CSM data redirection
    STLW::Vector<u32> _csmInstanceRedirection;

    STLW::Vector<SortKey> _sortedKeys;

    // -------------------------------------------------
    // -- Persistent Data Cache --
    // -------------------------------------------------
    template <typename T>
    struct GPUCache {
        // The slot container. Indices here are stable until GC.
        STLW::Vector<T> cache;
        // Slots that were freed and can be reused.
        STLW::Queue<u64> freeIndexQueue;
        // O(1) Look-Up Table mapping [CPU_AssetID] -> [GPU_CacheSlot]
        STLW::Vector<int> assetToCacheLUT;
    };

    GPUCache<GPUMesh>           _meshCache;
    GPUCache<GPUMaterial>       _materialCache;
    GPUCache<GPUTexture>        _textureCache;
    GPUCache<GPUParticleBuffer> _particleBufferCache; ///< Its LUT is indexed by entity
    GPUCache<GPUCascadedSM>     _csmCache;            ///< Its LUT is indexed by entity

    // More material related
    constexpr static u64                               MAX_STACK_TEXTURES = 6ull;
    STLW::Vector<SmallVector<u32, MAX_STACK_TEXTURES>> _materialToTextureMap;

    // -------------------------------------------------
    // -- Deferred Queues --
    // -------------------------------------------------
    STLW::Queue<PendingMeshUpload>           _pendingMeshUploads;
    STLW::Queue<PendingMeshFree>             _pendingMeshReleases;
    STLW::Queue<PendingMaterialUpload>       _pendingMtlUploads;
    STLW::Queue<PendingMaterialFree>         _pendingMtlReleases;
    STLW::Queue<PendingTextureUpload>        _pendingTextureUploads;
    STLW::Queue<u32>                         _pendingTextureReleases;
    STLW::Queue<PendingParticleBufferUpload> _pendingParticleBufferUploads;
    STLW::Queue<u32>                         _pendingParticleBufferReleases;
    STLW::Queue<PendingCSMUpload>            _pendingCSMUploads;
    STLW::Queue<u32>                         _pendingCSMReleases;

    // Prev states
    struct PrevWorldMatrix {
        Math::Mat4 matrix = Math::Mat4( 1.0f );
        u32        frame  = AXION_INVALID_U32;
    };
    STLW::Vector<PrevWorldMatrix> _prevWorldMatrices;

    // -------------------------------------------------
    // -- State --
    // -------------------------------------------------
    bool       _forceRaytrace     = false;
    float      _accumulatedTime   = 0.0f;
    u32        _currentFrameIndex = 0;
    Math::Mat4 _prevViewProj      = Math::MTX::identity(); ///< Unjittered view-projection of the previous frame
    bool       _hasPrevViewProj   = false;                 ///< False on the first frame: previous = current (no velocity)

    u32 _resourceTTL = (u32)Graphics::GCMode::AvgMemory;
};

} // namespace Core::Render

AXION_NAMESPACE_END