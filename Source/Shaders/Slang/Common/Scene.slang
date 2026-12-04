// MODULE: GPU scene data types. import it.
// The structs (GPUFrame, GPUInstance, GPUMesh...) are defined once in GPUShared.h, shared with C++.
// Here only what is shader side: constants and getters, as extensions over the shared structs.
#include "../../../EngineCore/src/Render/GPUShared.h"

// ------------------------------------------------------------------
// FRAME (gFrame.camera, gFrame.scene)
// ------------------------------------------------------------------
public extension GPUCamera {
    public float3 getPosition() { return camPos_Time.xyz; }

    public float2 getResolution() { return res_Clip.xy; }
    public float2 getClippingPlanes() { return res_Clip.zw; } ///< x = near, y = far
};

public extension GPUSceneInfo {
    public uint getLightCount() { return (uint)params.x; }
    public uint getInstanceCount() { return (uint)params.y; }
    public uint getEnvCount() { return (uint)params.z; }

    public float3 getAABBMin() { return aabbMin.xyz; }
    public float3 getAABBMax() { return aabbMax.xyz; }
};

/// @brief Render flags: the RENDER_FLAG_* macros are only visible inside this module, so they are read here
public extension GPUFrame {
    /// @brief TAA resolves this frame: stochastic filters may trade samples for noise that it integrates
    public property bool isTAAEnabled {
        get { return ( renderFlags & RENDER_FLAG_TAA_ENABLED ) != 0; }
    }
};

// ------------------------------------------------------------------
// PARTICLE SYSTEM
// ------------------------------------------------------------------
public static const uint PARTICLE_BEHAVIOR_ORBITALS = 0;

public extension GPUParticleSystem {
    public float3 getExtent() { return extent_Size.xyz; }
    public float  getSize() { return extent_Size.w; }
};

// ------------------------------------------------------------------
// MESH
// ------------------------------------------------------------------
public extension GPUMesh {
    public uint getTopology() { return (uint)aabbMax_Topology.w; }

    public float3 getAABBMin() { return aabbMin.xyz; }
    public float3 getAABBMax() { return aabbMax_Topology.xyz; }
};

// ------------------------------------------------------------------
// LIGHT
// ------------------------------------------------------------------
public static const uint LIGHT_TYPE_DIR   = 0;
public static const uint LIGHT_TYPE_POINT = 1;
public static const uint LIGHT_TYPE_SPOT  = 2;
public static const uint LIGHT_TYPE_AREA  = 3;

public extension GPULight {
    public property float3 position {
        get { return pos_Intensity.xyz; }
    }
    public property float intensity {
        get { return pos_Intensity.w; }
    }
    public property float3 color {
        get { return col_Radius.xyz; }
    }
    public property float range {
        get { return col_Radius.w; }
    }
    public property float3 direction {
        get { return dir_Type.xyz; }
    } // Directional/Spot only
    public property uint type {
        get { return (uint)dir_Type.w; }
    }
    public property bool isActive    { 
        get { return active != 0; } 
    }
    public property bool castShadows { 
        get { return shadowID != 0xFFFFFFFFu; }
    }

    // property float2 areaSize { get { return settings.zw; } } // Width/Height reusing slots
};

// ------------------------------------------------------------------
// SHADOW
// ------------------------------------------------------------------
public extension GPUShadow {
    public property float3 direction {
        get { return srcDir_Position.xyz; }
    }
   
};
public extension GPUShadowView {
    public property float texelWorldSize {
        get { return params.x; }
    }
    public property uint slice {
        get { return (uint)params.y; }
    }
};

// ------------------------------------------------------------------
// ENVIRONMENT
// ------------------------------------------------------------------
public static const uint ENV_TYPE_CONST = 0;
public static const uint ENV_TYPE_PROC  = 1;
public static const uint ENV_TYPE_HDRI  = 2;

public extension GPUEnvironment {
    public property float3 skyColor {
        get { return skyColor_Intensity.xyz; }
    }
    public property float3 groundColor {
        get { return groundColor_Type.xyz; }
    }
    public property float intensity {
        get { return skyColor_Intensity.w; }
    }
    public property uint type {
        get { return (uint)groundColor_Type.w; }
    }
};
