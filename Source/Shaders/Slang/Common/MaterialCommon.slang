// MaterialCommon.slang
__exported import GlobalLayouts;
__exported import Constants;

// -----------------------------------------------------------
// GLOBAL DEFINITIONS
// -----------------------------------------------------------

public static const uint INVALID_TEX_ID  = 0xFFFFFFFF;
public static const uint INVALID_SAMPLER = 0xFFFFFFFF;

// -----------------------------------------------------------
// HELPER FUNCTIONS
// -----------------------------------------------------------

// baseInstanceID comes from each pass push constant (first field, written by the indirect command signature)
public uint getRedirectedInstanceID( uint baseInstanceID, uint hwInstanceID ) {
    return gInstanceRedirection[baseInstanceID + hwInstanceID];
}

public GPUInstance getInstanceData( uint instanceID ) {
    return gInstances[instanceID];
}

public GPUMesh getMeshData( uint meshID ) {
    return gMeshes[meshID];
}

public GPUMaterial getMaterialData( uint materialID ) {
    return gMaterials[materialID];
}

// Resolves a material texture slot (GPUScene cache slot stored in payloads) to its bindless texture.
// Falls back to the default texture while the real one is still being streamed.
public Texture2D getMaterialTexture2D( uint texSlot ) {
    uint heapID = gTextures[texSlot].heapID;
    return getTexture2D( heapID != INVALID_TEX_ID ? heapID : gFrame.fallbackTex2DID );
}

public SamplerState getDefaultSampler() {
    return getSampler( gFrame.linearSamplerID );
}


// Material payloads (GPUMaterial.bufferOffset). Single global buffer, bindless
public ByteAddressBuffer getMaterialBuffer() {
    return getByteAddressBuffer( gFrame.materialBufferID );
}

// -----------------------------------------------------------
// CANONICAL VERTEX
// -----------------------------------------------------------

public struct CanonVertex {
    public uint heapID; // Vertex buffer of the mesh geometry page
    public uint address;

    public static CanonVertex fromIndex( uint vertexID, GPUMesh mesh ) {
        CanonVertex v;
        v.heapID  = mesh.vertexHeapID;
        v.address = mesh.vertexOffset + ( vertexID * CANON_VERTEX_STRIDE );
        return v;
    }

    public property float3 position {
        get { return asfloat( getByteAddressBuffer( heapID ).Load3( address ) ); }
    }

    public property float3 normal {
        get { return asfloat( getByteAddressBuffer( heapID ).Load3( address + 12 ) ); }
    }

    public property float2 uv {
        get { return asfloat( getByteAddressBuffer( heapID ).Load2( address + 24 ) ); }
    }

    public property float4 tangent {
        get { return asfloat( getByteAddressBuffer( heapID ).Load4( address + 32 ) ); }
    }

    public property float4 color {
        get { return asfloat( getByteAddressBuffer( heapID ).Load4( address + 48 ) ); }
    }
};

// -----------------------------------------------------------
// MESHLETS (cooked by meshoptimizer, see Assets::Meshlet)
// -----------------------------------------------------------

public struct Meshlet {
    public uint vertexOffset;   // Into the mesh meshlet vertices (elements)
    public uint vertexCount;
    public uint triangleOffset; // Into the mesh meshlet primitives (bytes)
    public uint triangleCount;

    public float3 center; // Culling bounds
    public float  radius;
    public float3 coneApex;
    public uint   packedCone; // s8 x3 axis | s8 cutoff
};

public Meshlet getMeshlet( GPUMesh mesh, uint meshletIndex ) {
    return getByteAddressBuffer( mesh.meshletHeapID ).Load<Meshlet>( mesh.meshletOffset + meshletIndex * MESHLET_STRIDE );
}

// Mesh local vertex index (feeds CanonVertex.fromIndex)
public uint getMeshletVertexIndex( GPUMesh mesh, Meshlet meshlet, uint localVertex ) {
    return getByteAddressBuffer( mesh.meshletVertexHeapID ).Load( mesh.meshletVertexOffset + ( meshlet.vertexOffset + localVertex ) * 4 ); // u32 indices
}

// Meshlet local triangle. u8 x3 packed, not 4 B aligned: may straddle two words
public uint3 getMeshletTriangle( GPUMesh mesh, Meshlet meshlet, uint localTriangle ) {
    ByteAddressBuffer primitives  = getByteAddressBuffer( mesh.meshletPrimitiveHeapID );
    uint              byteAddress = mesh.meshletPrimitiveOffset + meshlet.triangleOffset + localTriangle * 3;
    uint              wordAddress = byteAddress & ~3u;
    uint              shift       = ( byteAddress & 3u ) * 8;
    uint              lo          = primitives.Load( wordAddress );
    uint              hi          = primitives.Load( wordAddress + 4 );
    uint packed      = shift == 0 ? lo : ( lo >> shift ) | ( hi << ( 32 - shift ) );
    return uint3( packed & 0xFF, ( packed >> 8 ) & 0xFF, ( packed >> 16 ) & 0xFF );
}

public uint packVisibilityTriangle( uint meshletIndex, uint localTriangle ) {
    return ( meshletIndex << VIS_TRIANGLE_BITS ) | localTriangle;
}

public void unpackVisibilityTriangle( uint packed, out uint meshletIndex, out uint localTriangle ) {
    meshletIndex  = packed >> VIS_TRIANGLE_BITS;
    localTriangle = packed & VIS_TRIANGLE_MASK;
}

public uint packVisibilityParticle( uint systemIndex, uint particleIndex ) {
    return VIS_PARTICLE_FLAG | ( systemIndex << VIS_PARTICLE_INDEX_BITS ) | particleIndex;
}

public void unpackVisibilityParticle( uint packed, out uint systemIndex, out uint particleIndex ) {
    systemIndex   = ( packed & ~VIS_PARTICLE_FLAG ) >> VIS_PARTICLE_INDEX_BITS;
    particleIndex = packed & VIS_PARTICLE_INDEX_MASK;
}

// Material binning: pixel coordinates in the bin list ( x | y << 16 )
public uint packBinPixel( uint2 pixel ) {
    return pixel.x | ( pixel.y << 16 );
}

public uint2 unpackBinPixel( uint packed ) {
    return uint2( packed & 0xFFFF, packed >> 16 );
}

// -----------------------------------------------------------
// CULLING
// -----------------------------------------------------------

// Max axis scale of a model matrix (bounding sphere radius to world)
public float getMaxScale( float4x4 modelMatrix ) {
    return max( length( modelMatrix[0].xyz ), max( length( modelMatrix[1].xyz ), length( modelMatrix[2].xyz ) ) );
}

// World space sphere vs camera frustum
public bool isSphereInFrustum( float3 center, float radius, float4 frustrumPlanes[6] ) {
    [unroll]
    for ( uint i = 0; i < 6; ++i )
    {
        if ( dot( float4( center, 1.0 ), frustrumPlanes[i] ) < -radius )
            return false;
    }
    return true;
}

// Meshlet normal cone (meshoptimizer s8 SNORM, decode x / 127): xyz = axis, w = cutoff
public float4 unpackMeshletCone( uint packedCone ) {
    int4 c = int4( (int)( packedCone << 24 ) >> 24, (int)( packedCone << 16 ) >> 24, (int)( packedCone << 8 ) >> 24, (int)packedCone >> 24 );
    return float4( c ) / 127.0;
}

// Every triangle of the cluster faces away from the camera (perspective formula, meshoptimizer docs)
public bool isConeBackfacing( float3 apex, float3 axis, float cutoff, float4 viewData ) {
    return dot( normalize( viewData.w == 1.0f ? apex - viewData.xyz : viewData.xyz ), axis ) >= cutoff;
}

// -----------------------------------------------------------
// LIGHT EVALUATION
// -----------------------------------------------------------

public float3 evalLight( GPULight light, float3 worldPos, out float3 outL ) {
    float attenuation = 1.0;

    if ( light.type == LIGHT_TYPE_DIR )
    {
        outL        = -normalize( light.direction );
        attenuation = 1.0;

    } else // Point & Spot
    {
        float3 lightVec = light.position - worldPos;
        float  dist     = length( lightVec );

        outL = lightVec / max( dist, 0.0001 );

        float range  = light.range;
        float factor = dist / range;

        if ( factor >= 1.0 )
            return float3( 0.0 );

        float smoothFactor = saturate( 1.0 - factor * factor * factor * factor );
        float distSq       = dist * dist;
        attenuation        = ( smoothFactor * smoothFactor ) / ( distSq + 1.0 );
    }

    // (Only Spot)
    if ( light.type == LIGHT_TYPE_SPOT )
    {
        float theta = dot( -outL, light.direction );

        float epsilon       = light.spotInnerCos - light.spotOuterCos;
        float spotIntensity = clamp( ( theta - light.spotOuterCos ) / epsilon, 0.0, 1.0 );

        attenuation *= spotIntensity;
    }


    return light.color * light.intensity * attenuation;
}

public float evalVisibilityMap( GPULight light, float3 worldPos, float3 viewPos ){

    if ( light.type == LIGHT_TYPE_DIR )
    {
        //Evaluate CSM
        if(light.castShadows){

            const GPUShadow shadowData = gShadows[light.shadowDataID];
            const float depthValue = abs(viewPos.z);
    
            int layer = 0;
            [unroll]
            //This  should be lower than AXION_MAX_CASCADES, its controled on CPU side, but keep an eye on
            for (int i = 0; i < shadowData.viewCount; ++i)
            {
                if (depthValue < shadowData.splitsFar[i])
                {
                    layer = i;
                    break;
                }
            }

            const GPUShadowView shadowView = gShadowViews[shadowData.firstView + layer];
    
            const float4 lightSpacePos = shadowView.viewProj * float4(worldPos, 1.0);

            const float2 uv = (lightSpacePos.xy / lightSpacePos.w) * 0.5f + 0.f; 
            const float fragDepth = lightSpacePos.z / lightSpacePos.w; 

            const float3 location = float3(uv, float(layer));
            const float sampledDepth = getTexture2DArray( shadowData.mapSRVHeapID ).SampleLevel( getComparisonSampler(shadowData.samplerID), location, 0 );

            // No PCF filter for now tho maybe a 2x2 kernel here + the already linear filter is good ?
            if (fragDepth  > 1.0)
            {
                return 0.0;
            }
            
            // vec3 normal = normalize(fs_in.Normal);
            // float bias = max(0.05 * (1.0 - dot(normal, lightDir)), 0.005);
            // if (layer == cascadeCount)
            // {
            //     bias *= 1 / (farPlane * 0.5f);
            // }
            // else
            // {
            //     bias *= 1 / (cascadePlaneDistances[layer] * 0.5f);
            // }
            
            return fragDepth - bias > sampledDepth ? 1.0 : 0.0; 





        }

    } else // Point & Spot
    {
    }

}

//TODO
public float evalVisibilityRT( GPULight light, float3 worldPos ){
}

// -----------------------------------------------------------
// ENVIROMENT EVALUATION
// -----------------------------------------------------------

float calculateVolumeWeight( float3 worldPos, GPUEnvironment env ) {
    if ( env.procSettings.w < 0.5 )
        return 1.0;

    // TBD ....
    return 0.0;
}

public float3 evalEnviroment( GPUEnvironment env, float3 N ) {
    float3 envIrradiance = float3( 0.0 );

    float  hemiFactor   = 0.5 * N.y + 0.5;
    float3 ambientColor = lerp( env.groundColor, env.skyColor, hemiFactor );
    envIrradiance       = ambientColor * env.intensity;
    return envIrradiance;
    // switch ( env.type )
    // {
    //     case ENV_TYPE_CONST:

    //     case ENV_TYPE_PROC:
    //         return float3( 0.0 ); // TBD ...

    //     case ENV_TYPE_HDRI:
    //         return float3( 0.0 ); // TBD ...
    // }
}

// DispatchMesh grid of a particle system: ( meshlets, Y, Z ), with Y * Z covering its visible particles.
// A single dimension wouldn't be enough: it is limited to 65535 groups, and the whole grid to 4.19 million.
// Used by whoever writes the command and by the mesh shader, which needs Y to rebuild the particle index.
public uint3 getParticleDispatchGrid( uint visibleCount, uint meshletCount ) {
    if ( visibleCount == 0 || meshletCount == 0 )
        return uint3( 0, 0, 0 );

    const uint maxParticles = MESH_DISPATCH_MAX_GROUPS / meshletCount;
    const uint count        = min( visibleCount, maxParticles );
    const uint z            = ( count + MESH_DISPATCH_MAX_GROUPS_PER_DIMENSION - 1 ) / MESH_DISPATCH_MAX_GROUPS_PER_DIMENSION;
    const uint y            = min( ( count + z - 1 ) / z, maxParticles / z );
    return uint3( meshletCount, y, z );
}
