// MODULE: logic shared by every mesh shading pass (visibility, CSM...) and by the visibility resolves. import it.
// Nothing here may read the globals of a pass (gPush, DECLARE_* slots): what depends on the pass comes as a parameter.
import MaterialCommon;
import IMaterial; // SurfaceData
import MeshObject;

// One mesh shading group per meshlet: enough threads for all its vertices and triangles without looping
public static const uint MS_GROUP_SIZE = 128; // >= max( MESHLET_MAX_VERTICES, MESHLET_MAX_TRIANGLES )

// -----------------------------------------------------------
// AMPLIFICATION: meshlet culling
// -----------------------------------------------------------

/// @brief Meshlet against the camera frustum and, if enabled, its normal cone against the camera position
/// @param coneCulling Per batch (push constant of the pass): only valid if the PSO culls back faces
/// @param viewDirection If w is 0 = position, if 1 = direction
public bool isMeshletVisible( Meshlet meshlet, GPUInstance instance, float4 frustrumPlanes[6], bool coneCulling, float4 viewDirection ) {
    float3 center = mul( instance.modelMatrix, float4( meshlet.center, 1.0 ) ).xyz;
    if ( !isSphereInFrustum( center, meshlet.radius * getMaxScale( instance.modelMatrix ), frustrumPlanes ) )
        return false;

    if ( coneCulling )
    {
        float4 cone = unpackMeshletCone( meshlet.packedCone );
        float3 apex = mul( instance.modelMatrix, float4( meshlet.coneApex, 1.0 ) ).xyz;
        float3 axis = normalize( mul( (float3x3)instance.modelMatrix, cone.xyz ) ); // Uniform scale assumed (as the resolve normals)
        if ( isConeBackfacing( apex, axis, cone.w, viewDirection ) )
            return false;
    }
    return true;
}

// -----------------------------------------------------------
// RESOLVE: surface of a visibility buffer pixel
// -----------------------------------------------------------

/// @brief Perspective-correct barycentrics of a NDC point inside a clip-space triangle
public float3 computeBarycentrics( float4 p0, float4 p1, float4 p2, float2 ndc ) {
    float3 invW = rcp( float3( p0.w, p1.w, p2.w ) );
    float2 ndc0 = p0.xy * invW.x;
    float2 ndc1 = p1.xy * invW.y;
    float2 ndc2 = p2.xy * invW.z;

    float  invDet = rcp( determinant( float2x2( ndc2 - ndc1, ndc0 - ndc1 ) ) );
    float3 ddx    = float3( ndc1.y - ndc2.y, ndc2.y - ndc0.y, ndc0.y - ndc1.y ) * invDet * invW;
    float3 ddy    = float3( ndc2.x - ndc1.x, ndc0.x - ndc2.x, ndc1.x - ndc0.x ) * invDet * invW;

    float2 delta      = ndc - ndc0;
    float  interpInvW = invW.x + delta.x * dot( ddx, float3( 1.0 ) ) + delta.y * dot( ddy, float3( 1.0 ) );
    float  interpW    = rcp( interpInvW );

    return interpW * float3( invW.x + delta.x * ddx.x + delta.y * ddy.x,
                             delta.x * ddx.y + delta.y * ddy.y,
                             delta.x * ddx.z + delta.y * ddy.z );
}

/// @brief Surface of a pixel, seen through its owner. Specialized per owner at compile time: no more questions about what it is
public void loadMeshSurface<O : IMeshObject>( O object, uint triangleID, float2 ndc, out SurfaceData surface, out uint materialID ) {
    surface    = {};
    materialID = object.getMaterialID();

    GPUMesh mesh = getMeshData( object.getMeshID() );

    uint meshletIndex, localTriangle;
    unpackVisibilityTriangle( triangleID, meshletIndex, localTriangle );
    Meshlet meshlet = getMeshlet( mesh, meshletIndex );
    uint3   tri     = getMeshletTriangle( mesh, meshlet, localTriangle );

    CanonVertex v0 = CanonVertex.fromIndex( getMeshletVertexIndex( mesh, meshlet, tri.x ), mesh );
    CanonVertex v1 = CanonVertex.fromIndex( getMeshletVertexIndex( mesh, meshlet, tri.y ), mesh );
    CanonVertex v2 = CanonVertex.fromIndex( getMeshletVertexIndex( mesh, meshlet, tri.z ), mesh );

    // TODO: WPO is applied in the vis pass but not here (no material uses it yet)
    float4 wp0 = object.placePosition( v0.position );
    float4 wp1 = object.placePosition( v1.position );
    float4 wp2 = object.placePosition( v2.position );

    // The pixel was rasterized with the jittered matrix: the same one here, or the barycentrics shift by the jitter
    const float4x4 viewProj = gFrame.camera.jitteredViewProj;
    float3         bary     = computeBarycentrics( mul( viewProj, wp0 ), mul( viewProj, wp1 ), mul( viewProj, wp2 ), ndc );

    float3 localNrm = v0.normal * bary.x + v1.normal * bary.y + v2.normal * bary.z;

    surface.worldPos    = wp0.xyz * bary.x + wp1.xyz * bary.y + wp2.xyz * bary.z;
    surface.viewPos     = mul(gFrame.camera.view, float4(surface.worldPos, 1.0)).xyz;
    surface.shNormal    = normalize( object.placeShadingNormal( localNrm ) );
    float3 faceN = normalize( cross( wp1.xyz - wp0.xyz, wp2.xyz - wp0.xyz ) );
    surface.geoNormal = dot( faceN, surface.shNormal ) < 0.0 ? -faceN : faceN; 
    surface.uv          = v0.uv * bary.x + v1.uv * bary.y + v2.uv * bary.z;
    surface.V           = normalize( gFrame.camera.getPosition() - surface.worldPos );
}
