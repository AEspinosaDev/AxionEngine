
#include "Defines.slang" // PUSH_CONSTANT / SPACE_* / DECLARE_* macros
import MaterialCommon;
import IMaterial;
import MeshObject;   // MeshInstance
import MeshShading;  // MS_GROUP_SIZE, isMeshletVisible
#include "Vis.slang" // Vertex, primitive and pixel shader shared with the particles

static const uint AS_GROUP_SIZE = 32; // Meshlets tested per amplification group, one wave (must match Config::VIS_AMPLIFICATION_GROUP_SIZE)

// -----------------------------------------------------------
// PASS I/O (Space 1): instances to draw, packed per command (GPU culled list, or the full sorted list without culling)
// -----------------------------------------------------------
DECLARE_BUFFER( StructuredBuffer<uint>, gDrawInstances, 0 );

// Amplification -> mesh: instance + its visible meshlets (compacted)
struct VisPayload {
    uint instanceID;
    uint meshletIndices[AS_GROUP_SIZE];
};
groupshared VisPayload gsPayload;

// Indirect contract: baseInstanceID must be the first field (written by the command signature). Grid = ( meshlet chunks, instances, 1 )
struct VisPushConstant {
    uint baseInstanceID;
    uint meshletConeCulling; ///< Per batch (CPU): 1 if the PSO culls back faces
};
DECLARE_PUSH_CONSTANT( VisPushConstant, gPush );


// -----------------------------------------------------------
// SHADER WITH SPECIALIZATION PER MATERIAL ! (generic only to share the pass specialization)
[shader( "amplification" )]
[numthreads( AS_GROUP_SIZE, 1, 1 )]
void asVis<T : IMaterial>( uint groupThreadID: SV_GroupThreadID, uint3 groupID: SV_GroupID ) {
    uint         instanceID   = gDrawInstances[gPush.baseInstanceID + groupID.y];
    GPUInstance instance     = getInstanceData( instanceID );
    GPUMesh     mesh         = getMeshData( instance.meshID );
    uint         meshletIndex = groupID.x * AS_GROUP_SIZE + groupThreadID;

    bool visible = meshletIndex < mesh.meshletCount && isMeshletVisible( getMeshlet( mesh, meshletIndex ), instance, gFrame.camera.frustrumPlanes, gPush.meshletConeCulling != 0, float4(gFrame.camera.getPosition(), 1.0f) );

    // Compact the visible meshlets (the group is a single wave)
    uint slot = WavePrefixCountBits( visible );
    if ( visible )
        gsPayload.meshletIndices[slot] = meshletIndex;
    if ( groupThreadID == 0 )
        gsPayload.instanceID = instanceID;

    DispatchMesh( WaveActiveCountBits( visible ), 1, 1, gsPayload );
}

// -----------------------------------------------------------
// SHADER WITH SPECIALIZATION PER MATERIAL !
[shader( "mesh" )]
[outputtopology( "triangle" )]
[numthreads( MS_GROUP_SIZE, 1, 1 )]
void msVis<T : IMaterial>( uint                                                  groupThreadID: SV_GroupThreadID,
                           uint3                                                 groupID: SV_GroupID,
                           in payload VisPayload                                 payload,
                           OutputVertices<VisVertex, MESHLET_MAX_VERTICES>       verts,
                           OutputIndices<uint3, MESHLET_MAX_TRIANGLES>           tris,
                           OutputPrimitives<VisPrimitive, MESHLET_MAX_TRIANGLES> prims ) {
    uint        meshletIndex = payload.meshletIndices[groupID.x];
    uint        instanceID   = payload.instanceID;
    MeshInstance object      = MeshInstance( instanceID );
    GPUMesh    mesh         = getMeshData( object.getMeshID() );
    Meshlet     meshlet      = getMeshlet( mesh, meshletIndex );

    SetMeshOutputCounts( meshlet.vertexCount, meshlet.triangleCount );

    // Vertices
    if ( groupThreadID < meshlet.vertexCount )
        verts[groupThreadID] = buildVisVertex<T>( object, mesh, meshlet, groupThreadID );

    // Triangles
    if ( groupThreadID < meshlet.triangleCount )
    {
        tris[groupThreadID]  = getMeshletTriangle( mesh, meshlet, groupThreadID );
        prims[groupThreadID] = buildVisPrimitive( meshletIndex, groupThreadID, instanceID + 1, object.getMaterialID() );
    }
}
