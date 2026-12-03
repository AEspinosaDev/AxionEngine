// MODULE: engine global shader parameters (space 0). import it (usually through MaterialCommon).
#include "Defines.slang"   // Register / space macros
__exported import Scene;    // Types of space 0 buffers
__exported import Bindless; // Textures & samplers access

// ============================================================================
// GLOBAL LAYOUT CONTRACT (must match RasterizerConfig.h / RasterizerConfig.cpp)
//   space0 : Frame data                  (descriptor table)
//   space1 : Pass I/O                    (declared by each pass shader, DECLARE_* macros in Defines.slang)
//   space2 : Push constants              (declared by each pass / material shader)
//
//   Persistent buffers (geometry pages, materials), textures & samplers are pure bindless:
//   accessed by index into the global shader-visible heaps (Bindless.slang). Heap IDs live in
//   GPUMesh (geometry page) and GPUFrame (materials, defaults).
// ============================================================================

// ============================================================================
// SPACE 0: FRAME DATA (Updated Per-Frame)
// ============================================================================
public ConstantBuffer<GPUFrame>             gFrame                      : register( b0, SPACE_FRAME );
public StructuredBuffer<GPUMesh>            gMeshes                     : register( t0, SPACE_FRAME );
public StructuredBuffer<GPUMaterial>        gMaterials                  : register( t1, SPACE_FRAME );
public StructuredBuffer<GPUInstance>        gInstances                  : register( t2, SPACE_FRAME );
public StructuredBuffer<GPULight>           gLights                     : register( t3, SPACE_FRAME );
public StructuredBuffer<GPUEnvironment>     gEnvs                       : register( t4, SPACE_FRAME );
public StructuredBuffer<uint>               gInstanceRedirection        : register( t5, SPACE_FRAME );
public StructuredBuffer<GPUTexture>         gTextures                   : register( t6, SPACE_FRAME );
public StructuredBuffer<GPUParticleSystem>  gParticleSystems            : register( t7, SPACE_FRAME );
public StructuredBuffer<GPUShadow>          gShadows                    : register( t8, SPACE_FRAME );
public StructuredBuffer<GPUShadowView>      gShadowViews                : register( t9, SPACE_FRAME );
