// MODULE: GPU scene data types. import it.
// The structs (GPUFrame, GPUInstance, GPUMesh...) are defined once in GPUShared.h, shared with C++.
// Here only what is shader side: constants and getters, as extensions over the shared structs.
#include "../../../EngineCore/src/Render/GPUShared.h"

// ------------------------------------------------------------------
// FRAME
// ------------------------------------------------------------------
public extension GPUFrame {
    public float3 getCameraPos() { return camPos_Time.xyz; }
    public float  getTime() { return camPos_Time.w; }

    public float2 getResolution() { return res_Clip.xy; }
    public float2 getClippingPlanes() { return res_Clip.zw; } // x = near, y = far

    public uint getLightCount() { return (uint)sceneParams.x; }
    public uint getInstanceCount() { return (uint)sceneParams.y; }
    public uint getEnvCount() { return (uint)sceneParams.z; }

    public float3 getAABBMin() { return sceneAABBMin.xyz; }
    public float3 getAABBMax() { return sceneAABBMax.xyz; }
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
    public property bool isActive {
        get { return settings.w > 0.5; }
    }

    public property float spotInnerCos {
        get { return settings.x; }
    }
    public property float spotOuterCos {
        get { return settings.y; }
    }
    public property bool castShadows {
        get { return uint(settings.z) != 0xFFFFFFFFu }
    }
    public property float shadowDataID {
        get { return settings.z; }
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
