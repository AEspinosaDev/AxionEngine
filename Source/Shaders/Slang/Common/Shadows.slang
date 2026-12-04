
struct ShadowVertex {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

struct ShadowPrimitive {
    nointerpolation uint materialID : DATA0;
    uint                 layerID    : SV_RenderTargetArrayIndex; ///< Cascade slice of the Texture2DArray
};

// Mesh shader vertex (vertex pulling through the meshlet vertex list), placed in the world by its owner
ShadowVertex buildShadowVertex<T : IMaterial, O : IMeshObject>( O object, GPUMesh mesh, Meshlet meshlet, float4x4 lightViewProj, uint vertexIndex ) {

    CanonVertex v            = CanonVertex.fromIndex( getMeshletVertexIndex( mesh, meshlet, vertexIndex ), mesh );
    float4      worldPos     = object.placePosition( v.position );

    // WPO
    T material;
    material.init( object.getMaterialID() );

    SurfaceData surface;
    surface.worldPos    = worldPos.xyz;
    surface.shNormal    = normalize( object.placeShadingNormal( v.normal ) );
    surface.uv          = v.uv;

    const float3 wpo = material.computeWPO( surface );
    worldPos.xyz += wpo;

    ShadowVertex output;
    output.position   = mul( lightViewProj, worldPos ); 
    output.uv         = v.uv;
    return output;
}

// Mesh shader primitive
ShadowPrimitive buildShadowPrimitive( uint materialID, uint layerID ) {
    ShadowPrimitive prim;
    prim.materialID = materialID;
    prim.layerID = layerID;
    return prim;
}
