import Constants

// -----------------------------------------------------------------
//Simple Random Functions
// -----------------------------------------------------------------
uint nextRandom(inout uint state) {
    state = state * 747796405 + 2891336453;
    uint result = ((state >> ((state >> 28) + 4)) ^ state) * 277803737;
    result = (result >> 22) ^ result;
    return result;
}
float randomFloat(inout uint state) { return nextRandom(state) / 4294967295.0; }

//Interleaved gradient noise 
float ign(float2 coord){
    float3 magic = float3(0.06711056, 0.00583715, 52.9829189);
    return frac(magic.z * frac(dot(coord, magic.xy)));
}

//Interleaved gradient noise TEMPORAL
float ignTemporal(float2 coord, uint t){
    coord += float(t % 64) * 5.588238;
    float3 magic = float3(0.06711056, 0.00583715, 52.9829189);
    return frac(magic.z * frac(dot(coord, magic.xy)));
}

// -----------------------------------------------------------------
// Advanced Random Functions
// -----------------------------------------------------------------
float2 hammersley( uint index, uint numSamples, uint2 random )
{
    float E1 = frac( (float)index / numSamples + float( random.x & 0xffff ) / ( 1 << 16 ) );
    float E2 = float( reversebits( index ) ^ random.y ) * 2.3283064365386963e-10;
    return float2( E1, E2 );
}

float2 hammersley16( uint index, uint numSamples, uint2 random )
{
    float E1 = frac( (float)index / numSamples + float( random.x ) * ( 1.0 / 65536.0 ) );
    float E2 = float( ( reversebits( index ) >> 16 ) ^ random.y ) * ( 1.0 / 65536.0 );
    return float2( E1, E2 );
}

// http://extremelearning.com.au/a-simple-method-to-construct-isotropic-quasirandom-blue-noise-point-sequences/
float2 R2Sequence( uint index )
{
    const float  Phi = 1.324717957244746;
    const float2 a   = float2( 1.0 / Phi, 1.0 / pow( Phi, 2.0 ) );
    return frac( a * index );
}


float2 vogelPoint( uint i, uint count, float c, float s ) {
    const float  r = sqrt( ( float( i ) + 0.5f ) / float( count ) ); // sqrt: uniform density over the area
    const float  a = float( i ) * GOLDEN_ANGLE;
    const float2 p = r * float2( cos( a ), sin( a ) );
    return float2( p.x * c - p.y * s, p.x * s + p.y * c );
}



