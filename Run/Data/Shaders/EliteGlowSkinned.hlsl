struct VertexInput
{
    float3 a_position     : VERTEX_POSITION;
    float4 a_color        : VERTEX_COLOR;
    float2 a_uvTexCoords  : VERTEX_UVTEXCOORDS;
    float3 a_tangent      : VERTEX_TANGENT;
    float3 a_bitangent    : VERTEX_BITANGENT;
    float3 a_normal       : VERTEX_NORMAL;
    int4   a_jointIndices : VERTEX_JOINTINDICES;
    float4 a_jointWeights : VERTEX_JOINTWEIGHTS;
};

struct VertexOutPixelIn
{
    float4 v_position    : SV_Position;
    float3 v_worldPos    : WORLD_POSITION;
    float3 v_worldNormal : WORLD_NORMAL;
};

cbuffer CameraConstants : register( b2 )
{
    float4x4 c_renderToClip;
    float4x4 c_cameraToRender;
    float4x4 c_worldToCamera;
    float3 c_cameraWorldPos;
    float EMPTY_PADDING0;
};

cbuffer ModelConstants : register( b3 )
{
    float4x4 c_modelToWorld;
    float4 c_modelTint;
};

cbuffer SkinConstants : register( b7 )
{
    float4x4 c_skinMatrices[ 128 ];
};

cbuffer MaterialConstants : register( b9 )
{
    float c_rimWidth;
    float c_roughness;
    float c_ambientOcclusion;
    float EMPTY_PADDING2;
    float4 c_emissiveColor;
    float c_emissiveIntensity;
    float3 EMPTY_PADDING3;
};

VertexOutPixelIn VertexMain( VertexInput input )
{
    VertexOutPixelIn output;
    float4 modelPos = float4( input.a_position, 1.0f );

    int joint0 = input.a_jointIndices.x;
    int joint1 = input.a_jointIndices.y;
    int joint2 = input.a_jointIndices.z;
    int joint3 = input.a_jointIndices.w;

    float weight0 = input.a_jointWeights.x;
    float weight1 = input.a_jointWeights.y;
    float weight2 = input.a_jointWeights.z;
    float weight3 = input.a_jointWeights.w;

    float4x4 skinMatrix = c_skinMatrices[joint0] * weight0 + c_skinMatrices[joint1] * weight1 + c_skinMatrices[joint2] * weight2 + c_skinMatrices[joint3] * weight3;
    float4 skinnedPos = mul( skinMatrix, modelPos );
    skinnedPos.w = 1.0f;

    float4 worldPos = mul( c_modelToWorld, skinnedPos );
    float4 cameraPos = mul( c_worldToCamera, worldPos );
    float4 renderPos = mul( c_cameraToRender, cameraPos );
    output.v_position = mul( c_renderToClip, renderPos );

    float3 skinnedNormal = mul( (float3x3) skinMatrix, input.a_normal );
    output.v_worldPos = worldPos.xyz;
    output.v_worldNormal = mul( c_modelToWorld, float4( skinnedNormal, 0.0f ) ).xyz;
    return output;
}

float4 PixelMain( VertexOutPixelIn input ) : SV_Target0
{
    float3 toCamera = c_cameraWorldPos - input.v_worldPos;
    float normalLengthSquared = dot( input.v_worldNormal, input.v_worldNormal );
    float viewLengthSquared = dot( toCamera, toCamera );
    if ( c_rimWidth <= 0.0f || c_emissiveIntensity <= 0.0f || normalLengthSquared <= 1.0e-12f || viewLengthSquared <= 1.0e-12f )
    {
        return 0.0f;
    }

    float3 normal = input.v_worldNormal * rsqrt( normalLengthSquared );
    float3 view = toCamera * rsqrt( viewLengthSquared );
    float facing = abs( dot( normal, view ) );
    float rim = 1.0f - smoothstep( 0.0f, c_rimWidth, facing );
    float3 glowColor = pow( saturate( c_emissiveColor.rgb ), 2.2f );
    return float4( glowColor * c_emissiveIntensity * rim, 0.0f );
}
