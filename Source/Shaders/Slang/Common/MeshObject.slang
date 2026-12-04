// MODULE: owners of the drawn meshes (instances, particles). import it.
// Every mesh shading pass and the resolve place the vertices through them, so all of them see the same triangles by construction.
// Only depends on MaterialCommon: modules found in /Slang/Common alone (BinClassify) can import it too.
import MaterialCommon;

public interface IMeshObject
{
    uint getMeshID();
    uint getMaterialID();

    // Mesh vertex -> world
    float4 placePosition( float3 position );
    /// @brief Mesh vertex -> world in the previous frame (velocity)
    float4 placePrevPosition( float3 position );
    float3 placeNormal( float3 normal );
    float3 placeShadingNormal( float3 normal );
};

public struct MeshInstance : IMeshObject {
    GPUInstance instance;

    public __init( uint instanceID ) {
        instance = getInstanceData( instanceID );
    }

    public uint getMeshID() { return instance.meshID; }
    public uint getMaterialID() { return instance.materialID; }

    public float4 placePosition( float3 position ) {
        return mul( instance.modelMatrix, float4( position, 1.0 ) );
    }
    public float4 placePrevPosition( float3 position ) {
        return mul( instance.prevModelMatrix, float4( position, 1.0 ) );
    }
    public float3 placeNormal( float3 normal ) {
        return mul( (float3x3)instance.modelMatrix, normal );
    }
    public float3 placeShadingNormal( float3 normal ) {
        return mul( (float3x3)instance.modelMatrix, normal );
    }
};

// There is no matrix per particle: the model matrix of the system moves all of them
public struct MeshParticle : IMeshObject {
    GPUParticleSystem system;
    GPUParticle       particle;

    public __init( uint systemIndex, uint particleIndex ) {
        system = gParticleSystems[systemIndex];

        StructuredBuffer<GPUParticle> particles = getStructuredBuffer<GPUParticle>( system.bufferSRVHeapID );
        particle                                 = particles[particleIndex];
    }

    // From the second word of the visibility buffer
    public __init( uint packed ) {
        uint systemIndex, particleIndex;
        unpackVisibilityParticle( packed, systemIndex, particleIndex );
        this = MeshParticle( systemIndex, particleIndex );
    }

    public uint getMeshID() { return system.meshID; }
    public uint getMaterialID() { return system.materialID; }

    public float4 placePosition( float3 position ) {
        return mul( system.modelMatrix, float4( particle.position + rotate( position * system.getSize() * particle.scale ), 1.0 ) );
    }
    /// @brief TODO: no previous state of the particles or of the system yet: camera motion only
    public float4 placePrevPosition( float3 position ) {
        return placePosition( position );
    }
    public float3 placeNormal( float3 normal ) {
        return mul( (float3x3)system.modelMatrix, rotate( normal ) );
    }
    public float3 placeShadingNormal( float3 normal ) { return placeNormal( normal ); } //Same as above

    // By the unit quaternion of the particle
    float3 rotate( float3 v ) {
        const float3 q = particle.orientation.xyz;
        return v + 2.0 * cross( q, cross( q, v ) + particle.orientation.w * v );
    }
};

/// @brief True if the instance word of the visibility buffer belongs to a particle
public bool isMeshParticle( uint instanceID ) {
    return ( instanceID & VIS_PARTICLE_FLAG ) != 0;
}
