// The LegacyLit shader's surface (Shaders/LegacyLit.shader): Firestorm's legacy G-buffer values of a face, from the
// renderer's inputs (CrystalFrostLegacyInput.hlsl), as materialF.glsl builds them (diffuse map * vertex / face
// colour, alphaMask(), getSpecular(), getNormal(), getEmissive(), env_intensity * spec.a). Include after the material
// (CrystalFrostLegacy.hlsl) and the vertex/varyings setup (CrystalFrostLegacySharePass.hlsl).
//
// Batched geometry (Firestorm's merged spatial-group buffers, LLFace::getGeometryVolume) bakes the per-face values
// into the vertices: colour = the TE colour (sRGB; alpha = TE alpha, or the shiny level outside the alpha pool),
// UV0 = texture coordinates with the TE transform and planar mapping, UV1 = the normal map's, UV2 = the specular
// map's, UV3.x = the texture index (texture batching), UV3.w = glow.
//
// This file is derived from the Firestorm viewer's shaders and is licensed under the GNU Lesser General Public
// License, version 2.1 (LICENSE.txt).

#ifndef CRYSTALFROST_LEGACY_DATA_INCLUDED
#define CRYSTALFROST_LEGACY_DATA_INCLUDED

#include "Packages/com.unity.render-pipelines.high-definition/Runtime/Material/BuiltinUtilities.hlsl"

// SL texture transform: rotate and scale about the face centre, then offset
float2 CfLegacyTransformUV(float2 uv, float4 m, float2 offset)
{
    float2 c = uv - 0.5;
    return float2(dot(m.xy, c), dot(m.zw, c)) + offset;
}

float3 CfLegacySrgbToLinear(float3 c)
{
    float3 lo = c / 12.92;
    float3 hi = pow(max((c + 0.055) / 1.055, 0.0), 2.4);
    return lerp(hi, lo, step(c, 0.04045));
}

// Texture batching: one draw holds faces with up to 16 diffuse maps (one shared sampler; derivatives taken before
// the branch, so neighbouring pixels on other textures still get the right mip)
float4 CfLegacyIndexedDiffuse(float index, float2 uv)
{
#if defined(SHADER_STAGE_RAY_TRACING)
    float2 dx = 0.0, dy = 0.0;
#else
    float2 dx = ddx(uv), dy = ddy(uv);
#endif
    int i = (int)round(index * 255.0);
    float4 c;
    [branch] switch (i)
    {
    case 1:  c = SAMPLE_TEXTURE2D_GRAD(_CFDiffuseMap1,  sampler_CFDiffuseMap, uv, dx, dy); break;
    case 2:  c = SAMPLE_TEXTURE2D_GRAD(_CFDiffuseMap2,  sampler_CFDiffuseMap, uv, dx, dy); break;
    case 3:  c = SAMPLE_TEXTURE2D_GRAD(_CFDiffuseMap3,  sampler_CFDiffuseMap, uv, dx, dy); break;
    case 4:  c = SAMPLE_TEXTURE2D_GRAD(_CFDiffuseMap4,  sampler_CFDiffuseMap, uv, dx, dy); break;
    case 5:  c = SAMPLE_TEXTURE2D_GRAD(_CFDiffuseMap5,  sampler_CFDiffuseMap, uv, dx, dy); break;
    case 6:  c = SAMPLE_TEXTURE2D_GRAD(_CFDiffuseMap6,  sampler_CFDiffuseMap, uv, dx, dy); break;
    case 7:  c = SAMPLE_TEXTURE2D_GRAD(_CFDiffuseMap7,  sampler_CFDiffuseMap, uv, dx, dy); break;
    case 8:  c = SAMPLE_TEXTURE2D_GRAD(_CFDiffuseMap8,  sampler_CFDiffuseMap, uv, dx, dy); break;
    case 9:  c = SAMPLE_TEXTURE2D_GRAD(_CFDiffuseMap9,  sampler_CFDiffuseMap, uv, dx, dy); break;
    case 10: c = SAMPLE_TEXTURE2D_GRAD(_CFDiffuseMap10, sampler_CFDiffuseMap, uv, dx, dy); break;
    case 11: c = SAMPLE_TEXTURE2D_GRAD(_CFDiffuseMap11, sampler_CFDiffuseMap, uv, dx, dy); break;
    case 12: c = SAMPLE_TEXTURE2D_GRAD(_CFDiffuseMap12, sampler_CFDiffuseMap, uv, dx, dy); break;
    case 13: c = SAMPLE_TEXTURE2D_GRAD(_CFDiffuseMap13, sampler_CFDiffuseMap, uv, dx, dy); break;
    case 14: c = SAMPLE_TEXTURE2D_GRAD(_CFDiffuseMap14, sampler_CFDiffuseMap, uv, dx, dy); break;
    case 15: c = SAMPLE_TEXTURE2D_GRAD(_CFDiffuseMap15, sampler_CFDiffuseMap, uv, dx, dy); break;
    default: c = SAMPLE_TEXTURE2D_GRAD(_CFDiffuseMap,   sampler_CFDiffuseMap, uv, dx, dy); break;
    }
    return c;
}

void GetSurfaceAndBuiltinData(FragInputs input, float3 V, inout PositionInputs posInput, out SurfaceData surfaceData, out BuiltinData builtinData RAY_TRACING_OPTIONAL_PARAMETERS)
{
#if !defined(SHADER_STAGE_RAY_TRACING) && defined(LOD_FADE_CROSSFADE)
    LODDitheringTransition(ComputeFadeMaskSeed(V, posInput.positionSS), unity_LODFade.x);
#endif

    ZERO_INITIALIZE(SurfaceData, surfaceData);

    bool batched = _CFBatched > 0.5;
    bool simplified = CfLegacySimplified();
    float2 uv0 = input.texCoord0.xy;
    float2 uvNormal = batched ? input.texCoord1.xy : uv0;
    float2 uvSpecular = batched ? input.texCoord2.xy : uv0;

    float4 color = CF_LEGACY_PROP(float4, _CFColor);
    float4 offset0 = CF_LEGACY_PROP(float4, _CFUVOffset0);
    float2 uvDiffuse = CfLegacyTransformUV(uv0, CF_LEGACY_PROP(float4, _CFUVDiffuse), offset0.xy);

    // diffcol = diffuse map * vertex colour (alpha: vertex alpha only where it is alpha)
    float4 diffcol = _CFIndexed > 0.5 ? CfLegacyIndexedDiffuse(input.texCoord3.x, uvDiffuse)
                                      : CF_LEGACY_SAMPLE(_CFDiffuseMap, sampler_CFDiffuseMap, uvDiffuse);
    float alpha;
    if (batched)
    {
        diffcol.rgb *= CfLegacySrgbToLinear(input.color.rgb);
        alpha = diffcol.a * lerp(1.0, input.color.a, color.a);
    }
    else
    {
        diffcol.rgb *= color.rgb;
        alpha = diffcol.a * color.a;
    }

    // alphaMask(diffcol.a) (opaque faces already passed it in the depth prepass)
    float alphaCutoff = CF_LEGACY_PROP(float, _CFAlphaCutoff);
#ifdef _ALPHATEST_ON
#if !(SHADERPASS == SHADERPASS_FORWARD && defined(SHADERPASS_FORWARD_BYPASS_ALPHA_TEST))
    GENERIC_ALPHA_TEST(alpha, alphaCutoff);
#endif
#endif

    // spec = getSpecular(): specular colour * specular map; env = env_intensity * spec.a
    float4 specular = CF_LEGACY_PROP(float4, _CFSpecular);
    float3 spec = specular.rgb;
    float env = specular.a;
    if (_CFSpecularMapOn > 0.5 && !simplified)
    {
        float2 uv = CfLegacyTransformUV(uvSpecular, CF_LEGACY_PROP(float4, _CFUVSpecular), CF_LEGACY_PROP(float4, _CFUVOffset1).xy);
        float4 specularMap = CF_LEGACY_SAMPLE(_CFSpecularMap, sampler_CFSpecularMap, uv);
        spec *= specularMap.rgb;
        env *= specularMap.a;
    }

    // norm = getNormal(glossiness): the normal map, its alpha scaling glossiness
    float glossiness = CF_LEGACY_PROP(float, _CFGlossiness);
    float3 normalTS = float3(0.0, 0.0, 1.0);
    if (_CFNormalMapOn > 0.5 && !simplified)
    {
        float2 uv = CfLegacyTransformUV(uvNormal, CF_LEGACY_PROP(float4, _CFUVNormal), offset0.zw);
        float4 bump = CF_LEGACY_SAMPLE(_CFNormalMap, sampler_CFNormalMap, uv);
        glossiness *= bump.a;
        normalTS = normalize(bump.xyz * 2.0 - 1.0);
    }

    // getEmissive(diffcol): the EMISSIVE alpha mode's mask
    float emissive = (CF_LEGACY_PROP(float, _CFEmissiveMask) > 0.5 && _CFIndexed < 0.5) ? diffcol.a : 0.0;

    surfaceData.baseColor = diffcol.rgb;
    surfaceData.emissiveMask = emissive;
    surfaceData.specularColor = simplified ? 0.0 : spec;
    surfaceData.glossiness = simplified ? 0.0 : glossiness;
    surfaceData.envIntensity = simplified ? 0.0 : env;
    surfaceData.geomNormalWS = input.tangentToWorld[2];
    surfaceData.normalWS = normalize(TransformTangentToWorld(normalTS, input.tangentToWorld));

    InitBuiltinData(posInput, alpha, surfaceData.normalWS, -input.tangentToWorld[2], input.texCoord1, input.texCoord2, builtinData);
    builtinData.emissiveColor = 0.0;   // glow is the renderer's glow pass, fullbright is the material's
#ifdef _ALPHATEST_ON
    builtinData.alphaClipTreshold = alphaCutoff;
#endif
    PostInitBuiltinData(V, posInput, surfaceData, builtinData);

    RAY_TRACING_OPTIONAL_ALPHA_TEST_PASS
}

#endif // CRYSTALFROST_LEGACY_DATA_INCLUDED
