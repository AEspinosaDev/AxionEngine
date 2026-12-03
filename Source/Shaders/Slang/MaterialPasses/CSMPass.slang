
#include "Defines.slang" // PUSH_CONSTANT / SPACE_* / DECLARE_* macros
import MaterialCommon;
import IMaterial;
import MeshObject;  // MeshInstance
import MeshShading; // MS_GROUP_SIZE, isMeshletVisible
#include "Shadows.slang"

static const uint AS_GROUP_SIZE = 32; // Meshlets tested per amplification group, one wave (must match Config::VIS_AMPLIFICATION_GROUP_SIZE)

// -----------------------------------------------------------
// PASS I/O (Space 1): instances to draw, packed per command (GPU culled list, or the full sorted list without culling)
// -----------------------------------------------------------
DECLARE_BUFFER( StructuredBuffer<uint>, gDrawInstances, 0 );

// Amplification shared memory
struct CSMPayload {
    uint instanceID;
    uint layerID;
    uint meshletIndices[AS_GROUP_SIZE];
};
groupshared CSMPayload gsPayload;

struct CSMPushConstant {
    uint baseInstanceID;
    uint packedCullingShadowID; 
};
DECLARE_PUSH_CONSTANT( CSMPushConstant, gPush );


// -----------------------------------------------------------
// SHADER WITH SPECIALIZATION PER MATERIAL ! (generic only to share the pass specialization)
[shader( "amplification" )]
[numthreads( AS_GROUP_SIZE, 1, 1 )]
void asCSM<T : IMaterial>( uint groupThreadID: SV_GroupThreadID, uint3 groupID: SV_GroupID ) {
    //Fetch mesh Data
    const uint            instanceID   = gDrawInstances[gPush.baseInstanceID + groupID.y];
    const GPUInstance     instance     = getInstanceData( instanceID );
    const GPUMesh         mesh         = getMeshData( instance.meshID );
    const uint            meshletID    = groupID.x * AS_GROUP_SIZE + groupThreadID;

    //Fetch Shadow Data
    const uint      shadowID            = gPush.packedCullingShadowID & 0xFFFFu;
    const uint      meshletConeCulling  = (gPush.packedCullingShadowID >> 16) & 0xFFFFu;
    const uint      currentLayerID      = groupID.z;
    const GPUShadow CSMData             = gShadows[shadowID];

    bool visible = meshletID < mesh.meshletCount && isMeshletVisible( getMeshlet( mesh, meshletID ), 
            instance, 
            gShadowViews[CSMData.firstView + currentLayerID].frustrumPlanes,
            meshletConeCulling != 0, 
            float4( CSMData.direction, 0.0f) );


    // Compact the visible meshlets (the group is a single wave)
    const uint slot = WavePrefixCountBits( visible );
    if ( visible )
        gsPayload.meshletIndices[slot] = meshletID;
    if ( groupThreadID == 0 ){
        gsPayload.instanceID = instanceID;
        gsPayload.layerID = groupID.z;

    }

    DispatchMesh( WaveActiveCountBits( visible ), 1, 1, gsPayload );
}

// -----------------------------------------------------------
// SHADER WITH SPECIALIZATION PER MATERIAL !
[shader( "mesh" )]
[outputtopology( "triangle" )]
[numthreads( MS_GROUP_SIZE, 1, 1 )]
void msCSM<T : IMaterial>( uint                                                  groupThreadID: SV_GroupThreadID,
                           uint3                                                 groupID: SV_GroupID,
                           in payload CSMPayload                                 payload,
                           OutputVertices<ShadowVertex, MESHLET_MAX_VERTICES>       verts,
                           OutputIndices<uint3, MESHLET_MAX_TRIANGLES>           tris,
                           OutputPrimitives<ShadowPrimitive, MESHLET_MAX_TRIANGLES> prims ) {
    //Fetch mesh Data                        
    const uint            meshletID       = payload.meshletIndices[groupID.x];
    const uint            instanceID      = payload.instanceID;
    const MeshInstance    object          = MeshInstance( instanceID );
    const GPUMesh         mesh            = getMeshData( object.getMeshID() );
    const Meshlet         meshlet         = getMeshlet( mesh, meshletID );
    
    SetMeshOutputCounts( meshlet.vertexCount, meshlet.triangleCount );

    //Fetch Shadow Data
    const uint      shadowID            = gPush.packedCullingShadowID & 0xFFFFu;
    const uint      currentLayerID      = payload.layerID;
    const GPUShadow CSMData             = gShadows[shadowID];
    const float4x4  currentLightProj    = gShadowViews[CSMData.firstView + currentLayerID].viewProj;

    // Vertices
    if ( groupThreadID < meshlet.vertexCount )
        verts[groupThreadID] = buildShadowVertex<T>( object, mesh, meshlet, currentLightProj, groupThreadID );

    // Triangles
    if ( groupThreadID < meshlet.triangleCount )
    {
        tris[groupThreadID]  = getMeshletTriangle( mesh, meshlet, groupThreadID );
        prims[groupThreadID] = buildShadowPrimitive( object.getMaterialID(), currentLayerID );
    }
}

// -----------------------------------------------------------
// SHADER WITH SPECIALIZATION PER MATERIAL !
[shader( "fragment" )]
void psCSM<T : IMaterial>( ShadowVertex input, ShadowPrimitive prim ) {
    //Just depth writes

    // Alpha clipping
    T material;
    material.init( prim.materialID );

    SurfaceData surface = {};
    surface.uv = input.uv;
    if ( material.evalOpacity( surface ) < 0.5 )
    {
        discard;
    }
}

