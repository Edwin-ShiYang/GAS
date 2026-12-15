// -----------------------------------------------------------------------------
// Constants
// -----------------------------------------------------------------------------

struct Light
{
    float4 c_color;
    float3 c_worldPosition;
    float EMPTY_PADDING;

    float3 c_spotForward;
    float c_ambience;

    float c_innerRadius;
    float c_outerRadius;
    float c_innerDotThreshold;
    float c_outerDotThreshold;
};

cbuffer CameraConstants : register(b2)
{
    float4x4 c_renderToClip;
    float4x4 c_cameraToRender;
    float4x4 c_worldToCamera;
    float3 c_cameraWorldPos;
    float EMPTY_PADDING0;
};

cbuffer ModelConstants : register(b3)
{
    float4x4 c_modelToWorld;
    float4 c_modelTint;
};

#define MAX_LIGHTS 8

cbuffer LightConstants : register(b4)
{
    float4 c_sunColor;
    float3 c_sunNormal;
    int c_numLights;

    Light c_lightsArray[MAX_LIGHTS];

    float4x4 c_lightViewMatrix;
    float4x4 c_lightCameraToRenderMatrix;
    float4x4 c_lightProjectionMatrix;

    float4 c_iblSettings;
};

cbuffer MaterialConstants : register(b9)
{
    float c_metallic;
    float c_roughness;
    float c_ambientOcclusion;
    float EMPTY_PADDING2;

    float4 c_emissiveColor;
    float c_emissiveIntensity;
    float3 EMPTY_PADDING3;
};

// -----------------------------------------------------------------------------
// Textures
// -----------------------------------------------------------------------------

Texture2D<float4> t_diffuseTexture : register(t0);
SamplerState s_diffuseSampler : register(s0);

Texture2D<float4> t_normalTexture : register(t1);
SamplerState s_normalSampler : register(s1);

Texture2D<float4> t_specGlossEmitTexture : register(t2);
SamplerState s_specGlossEmitSampler : register(s2);

Texture2D<float4> t_roughnessTexture : register(t3);
SamplerState s_roughnessSampler : register(s3);

Texture2D<float4> t_aoTexture : register(t4);
SamplerState s_aoSampler : register(s4);

Texture2D<float4> t_metallicTexture : register(t5);
SamplerState s_metallicSampler : register(s5);

Texture2D<float> t_shadowMapTexture : register(t10);
SamplerComparisonState s_shadowMapSampler : register(s10);

TextureCube<float4> t_irradianceCubemap : register(t12);
SamplerState s_irradianceSampler : register(s12);

TextureCube<float4> t_prefilteredCubemap : register(t13);
SamplerState s_prefilteredSampler : register(s13);

Texture2D<float2> t_brdfLUT : register(t14);
SamplerState s_brdfLUTSampler : register(s14);

// -----------------------------------------------------------------------------
// Shader input / output
// -----------------------------------------------------------------------------

struct VertexInput
{
    float3 a_position : VERTEX_POSITION;
    float4 a_color : VERTEX_COLOR;
    float2 a_uvTexCoords : VERTEX_UVTEXCOORDS;

    float3 a_tangent : VERTEX_TANGENT;
    float3 a_bitangent : VERTEX_BITANGENT;
    float3 a_normal : VERTEX_NORMAL;
};

struct VertexToPixel
{
    float4 position : SV_Position;
    float2 ndc : TEXCOORD0;
};

struct PixelOutput
{
    float4 color : SV_Target0;
    float depth : SV_Depth;
};

// -----------------------------------------------------------------------------
// Helpers
// -----------------------------------------------------------------------------

float3 AdjustSaturation(float3 color, float saturation)
{
    float luminance = dot(
        color,
        float3(0.2126f, 0.7152f, 0.0722f)
    );

    return lerp(luminance.xxx, color, saturation);
}

float3 FresnelSchlickRoughness(
    float cosTheta,
    float3 baseReflectivity,
    float roughness)
{
    float3 grazingReflectivity = max(
        float3(
            1.0f - roughness,
            1.0f - roughness,
            1.0f - roughness
        ),
        baseReflectivity
    );

    return baseReflectivity
        + (grazingReflectivity - baseReflectivity)
        * pow(saturate(1.0f - cosTheta), 5.0f);
}

float CalculateShadow(float3 worldPosition, float normalDotLight)
{
    float4 lightCameraPosition = mul(c_lightViewMatrix, float4(worldPosition, 1.0f));
    float4 lightRenderPosition = mul(c_lightCameraToRenderMatrix, lightCameraPosition);
    float4 lightClipPosition = mul(c_lightProjectionMatrix, lightRenderPosition);
    float safeW = max(lightClipPosition.w, 0.000001f);
    float3 shadowNDC = lightClipPosition.xyz / safeW;
    float2 shadowUV = float2(shadowNDC.x * 0.5f + 0.5f, -shadowNDC.y * 0.5f + 0.5f);
    float currentDepth = shadowNDC.z;
    bool insideShadowMap = lightClipPosition.w > 0.0f &&
        shadowUV.x >= 0.0f && shadowUV.x <= 1.0f &&
        shadowUV.y >= 0.0f && shadowUV.y <= 1.0f &&
        currentDepth >= 0.0f && currentDepth <= 1.0f;
    float shadowFactor = 1.0f;
    if (insideShadowMap)
    {
        uint shadowWidth = 0;
        uint shadowHeight = 0;
        t_shadowMapTexture.GetDimensions(shadowWidth, shadowHeight);
        float2 texelSize = 1.0f / max(float2(shadowWidth, shadowHeight), float2(1.0f, 1.0f));
        float bias = max(0.0008f * (1.0f - normalDotLight), 0.0001f);
        float compareDepth = currentDepth - bias;
        float visibility = 0.0f;
        float totalWeight = 0.0f;
        [unroll]
        for (int y = -2; y <= 2; ++y)
        {
            [unroll]
            for (int x = -2; x <= 2; ++x)
            {
                float weight = (3.0f - abs((float) x)) * (3.0f - abs((float) y));
                float2 sampleUV = shadowUV + float2(x, y) * texelSize;
                float sampleVisibility = t_shadowMapTexture.SampleCmpLevelZero(s_shadowMapSampler, sampleUV, compareDepth);
                visibility += sampleVisibility * weight;
                totalWeight += weight;
            }
        }
        visibility /= max(totalWeight, 0.000001f);
        shadowFactor = lerp(0.25f, 1.0f, visibility);
    }
    return shadowFactor;
}
VertexToPixel VertexMain(VertexInput input)
{
    VertexToPixel output;

    output.position = float4(input.a_position.xy, 0.0f, 1.0f);
    output.ndc = input.a_position.xy;

    return output;
}

// -----------------------------------------------------------------------------
// Pixel shader
// 当前使用透视相机；地面固定在 z = 0。
// -----------------------------------------------------------------------------

PixelOutput PixelMain(VertexToPixel input)
{
    // -------------------------------------------------------------------------
    // Infinite ground intersection
    // -------------------------------------------------------------------------

    float3 renderDirection = float3(
        input.ndc.x / c_renderToClip[0][0],
        input.ndc.y / c_renderToClip[1][1],
        1.0f
    );

    float3 cameraDirection = mul(
        transpose((float3x3) c_cameraToRender),
        renderDirection
    );

    float3 worldDirection = mul(
        transpose((float3x3) c_worldToCamera),
        cameraDirection
    );

    float safeZ = min(worldDirection.z, -0.000001f);
    float groundT = -c_cameraWorldPos.z / safeZ;

    float3 worldPosition =
        c_cameraWorldPos + groundT * worldDirection;

    // 每 4 个世界单位重复整张纹理。
    float2 uv = worldPosition.xy / 4.0f;

    // 在 discard 之前计算梯度。
    float2 uvDx = ddx(uv);
    float2 uvDy = ddy(uv);

    if (worldDirection.z >= -0.000001f || groundT <= 0.0f)
        discard;

    float4 cameraPosition = mul(
        c_worldToCamera,
        float4(worldPosition, 1.0f)
    );

    float4 renderPosition = mul(
        c_cameraToRender,
        cameraPosition
    );

    float4 clipPosition = mul(
        c_renderToClip,
        renderPosition
    );

    if (clipPosition.w <= 0.0f)
        discard;

    float groundDepth = clipPosition.z / clipPosition.w;

    if (groundDepth < 0.0f || groundDepth > 1.0f)
        discard;

    // -------------------------------------------------------------------------
    // Material sampling
    // -------------------------------------------------------------------------

    float4 diffuseTexel = t_diffuseTexture.SampleGrad(
        s_diffuseSampler, uv, uvDx, uvDy
    );

    // 与现有 PBR 一致：纹理按非 sRGB 加载，在 shader 中转换。
    diffuseTexel.rgb = pow(
        saturate(diffuseTexel.rgb),
        float3(2.2f, 2.2f, 2.2f)
    );

    float4 normalTexel = t_normalTexture.SampleGrad(
        s_normalSampler, uv, uvDx, uvDy
    );

    float roughnessSample = t_roughnessTexture.SampleGrad(
        s_roughnessSampler, uv, uvDx, uvDy
    ).r;

    float metallicSample = t_metallicTexture.SampleGrad(
        s_metallicSampler, uv, uvDx, uvDy
    ).r;

    float aoSample = t_aoTexture.SampleGrad(
        s_aoSampler, uv, uvDx, uvDy
    ).r;

    float3 emissiveSample = t_specGlossEmitTexture.SampleGrad(
        s_specGlossEmitSampler, uv, uvDx, uvDy
    ).rgb;

    float4 diffuseColor = diffuseTexel * c_modelTint;

    if (diffuseColor.a <= 0.001f)
        discard;

    float3 baseColor = diffuseColor.rgb;

    float roughness = clamp(
        roughnessSample * c_roughness,
        0.04f,
        1.0f
    );

    float metallic = saturate(
        metallicSample * c_metallic
    );

    float ambientOcclusion = saturate(
        aoSample * c_ambientOcclusion
    );

    // -------------------------------------------------------------------------
    // Ground normal / view / light directions
    // -------------------------------------------------------------------------

    float3 tangentWorld = float3(1.0f, 0.0f, 0.0f);
    float3 bitangentWorld = float3(0.0f, 1.0f, 0.0f);
    float3 normalWorld = float3(0.0f, 0.0f, 1.0f);

    float3 normalTangentSpace = normalize(
        normalTexel.rgb * 2.0f - 1.0f
    );

    float3x3 tbnToWorld = float3x3(
        tangentWorld,
        bitangentWorld,
        normalWorld
    );

    float3 N = normalize(mul(normalTangentSpace, tbnToWorld));
    float3 V = normalize(c_cameraWorldPos - worldPosition);
    float3 L = normalize(-c_sunNormal);
    float3 H = normalize(V + L);

    float NdotL = saturate(dot(N, L));
    float NdotV = saturate(dot(N, V));
    float NdotH = saturate(dot(N, H));
    float HdotV = saturate(dot(H, V));

    // -------------------------------------------------------------------------
    // Direct PBR lighting
    // -------------------------------------------------------------------------

    float3 baseReflectivity = lerp(
        float3(0.04f, 0.04f, 0.04f),
        baseColor,
        metallic
    );

    float roughnessSquared = roughness * roughness;
    float roughnessFourthPower =
        roughnessSquared * roughnessSquared;

    float distributionBase =
        NdotH * NdotH * (roughnessFourthPower - 1.0f) + 1.0f;

    float distributionDenominator =
        3.14159265359f * distributionBase * distributionBase;

    float normalDistribution =
        roughnessFourthPower /
        max(distributionDenominator, 0.000001f);

    float fresnelPower = pow(1.0f - HdotV, 5.0f);

    float3 fresnelReflectance =
        baseReflectivity +
        (1.0f - baseReflectivity) * fresnelPower;

    float geometryRoughness = roughness + 1.0f;
    float geometryFactor =
        geometryRoughness * geometryRoughness / 8.0f;

    float geometryFromCamera =
        NdotV /
        max(
            NdotV * (1.0f - geometryFactor) + geometryFactor,
            0.000001f
        );

    float geometryFromLight =
        NdotL /
        max(
            NdotL * (1.0f - geometryFactor) + geometryFactor,
            0.000001f
        );

    float geometryOcclusion =
        geometryFromCamera * geometryFromLight;

    float3 specularReflection =
        normalDistribution *
        fresnelReflectance *
        geometryOcclusion /
        max(4.0f * NdotV * NdotL, 0.000001f);

    float3 diffuseEnergyContribution =
        (1.0f - fresnelReflectance) * (1.0f - metallic);

    float3 diffuseReflection =
        diffuseEnergyContribution * baseColor / 3.14159265359f;

    float3 incomingLightRadiance =
        c_sunColor.rgb * c_sunColor.w;

    float3 directLighting =
        (diffuseReflection + specularReflection) *
        incomingLightRadiance *
        NdotL;

    // 阴影只作用于直接光，保持与现有 PBR 一致。
    directLighting *= CalculateShadow(worldPosition, NdotL);

    // -------------------------------------------------------------------------
    // Image-based lighting
    // -------------------------------------------------------------------------

    float3 iblFresnel = FresnelSchlickRoughness(
        NdotV,
        baseReflectivity,
        roughness
    );

    float3 diffuseIBLEnergy =
        (1.0f - iblFresnel) * (1.0f - metallic);

    // 指定 LOD，避免 discard 后依赖隐式屏幕梯度。
    float3 irradiance = t_irradianceCubemap.SampleLevel(
        s_irradianceSampler,
        N,
        0.0f
    ).rgb;

    irradiance =
        AdjustSaturation(irradiance, c_iblSettings.y) *
        c_iblSettings.x;

    float3 diffuseIBL = irradiance * baseColor;

    float3 reflectionDirection = reflect(-V, N);

    float3 prefilteredColor = t_prefilteredCubemap.SampleLevel(
        s_prefilteredSampler,
        reflectionDirection,
        roughness * 4.0f
    ).rgb;

    prefilteredColor =
        AdjustSaturation(prefilteredColor, c_iblSettings.w) *
        c_iblSettings.z;

    float2 integratedBRDF = t_brdfLUT.SampleLevel(
        s_brdfLUTSampler,
        float2(NdotV, roughness),
        0.0f
    ).rg;

    float3 specularIBL =
        prefilteredColor *
        (iblFresnel * integratedBRDF.x + integratedBRDF.y);

    float3 ambientLighting =
        (diffuseIBLEnergy * diffuseIBL + specularIBL) *
        ambientOcclusion;

    // -------------------------------------------------------------------------
    // Final HDR color and ground depth
    // -------------------------------------------------------------------------

    float3 emissiveLighting =
        emissiveSample *
        c_emissiveColor.rgb *
        c_emissiveIntensity;

    PixelOutput output;

    output.color = float4(
        directLighting + ambientLighting + emissiveLighting,
        diffuseColor.a
    );

    output.depth = groundDepth;

    return output;
}
