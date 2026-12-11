// HLSL port of Firestorm's legacy (Blinn-Phong) surface lighting, as an HDRP forward material for the renderer's
// LegacyLit shader (Shaders/LegacyLit.shader):
//
//   class3/deferred/softenLightF.glsl   main(), its legacy branch (opaque faces: ambient, sun, gloss and environment)
//   class3/deferred/materialF.glsl      main(), DIFFUSE_ALPHA_MODE_BLEND (alpha faces: the same lighting, forward)
//   class3/deferred/reflectionProbeF.glsl  sampleReflectionProbesLegacy(), applyGlossEnv(), applyLegacyEnv()
//   class1/deferred/deferredUtil.glsl   calcHalfVectors(), clampHDRRange()
//   and the local lights through CrystalFrostLocalLights.hlsl (multiPointLightF.glsl, spotLightF.glsl).
//
// HDRP drives it with its light loop (the material API: SurfaceData, BSDFData, PreLightData, EvaluateBSDF_*,
// PostEvaluateBSDF), and supplies what Firestorm's programs get from their own passes:
//   sunlit       the directional light's colour / 3 (the renderer sets it to Firestorm's deferred sunlit * 3)
//   scol         HDRP's directional shadow (and cloud shadow)
//   irradiance   HDRP's indirect diffuse (builtinData.bakeDiffuseLighting: the renderer's Firestorm ambient in the
//                opaque indirect diffuse slot, the ambient probe for alpha faces), times screen space AO
//   glossenv     HDRP's reflection probes and sky sampled at LOD (1 - glossiness) * 6, under its screen space or
//                ray traced reflection (the reflection buffer's alpha mixes them, as Firestorm's ssr.a does)
//   legacyenv    the same at LOD 0
//   local lights the lights the renderer flags as its own (LightData.crystalFrostLight0.x > 0), shaded by
//                CfDeferredLocalLight() as Firestorm's light programs shade them and added after the rest, as
//                Firestorm's light passes add theirs to softenLight's result
// The normal buffer gets the reflection the surface wants (HDRP traces / marches its reflection from it): a mirror
// when it has environment intensity (legacyenv is sampled at LOD 0), else perceptual roughness 1 - glossiness.
//
// Not ported: alpha faces' glare (materialF adds the environment's brightness to alpha), the hero probe, and
// classic mode's other differences outside this program.
//
// This file is derived from the Firestorm viewer's shaders and is licensed under the GNU Lesser General Public
// License, version 2.1 (LICENSE.txt).

#ifndef CRYSTALFROST_LEGACY_INCLUDED
#define CRYSTALFROST_LEGACY_INCLUDED

#include "Packages/com.unity.render-pipelines.high-definition/Runtime/Material/NormalBuffer.hlsl"

// LOD steps of the probes' and sky's convolved mips (Firestorm: max_probe_lod)
#define CF_LEGACY_REFLECTION_LODS 6.0

//-----------------------------------------------------------------------------
// Material data
//-----------------------------------------------------------------------------

// Firestorm's G-buffer values of a legacy face (materialF.glsl's frag_data), linear
struct SurfaceData
{
    float3 baseColor;       // frag_data[0].rgb: diffuse map * colour
    float  emissiveMask;    // frag_data[0].a: the EMISSIVE alpha mode's mask (getEmissive())
    float3 specularColor;   // frag_data[1].rgb: specular colour * specular map
    float  glossiness;      // frag_data[1].a (normal map alpha applied)
    float  envIntensity;    // frag_data[2].z: environment intensity * specular map alpha
    float3 normalWS;
    float3 geomNormalWS;
};

struct BSDFData
{
    float3 diffuseColor;        // baseColor
    float  emissiveMask;
    float3 fresnel0;            // specularColor (HDRP's generic code knows this name)
    float  glossiness;
    float  envIntensity;
    float3 normalWS;
    float3 geomNormalWS;
    float  perceptualRoughness; // the reflection's (see ReflectionPerceptualRoughness)
    float  ambientOcclusion;
    float  specularOcclusion;
};

struct PreLightData
{
    float  NdotV;
    float3 iblR;    // reflect(pos, n): refnormpersp
};

// The reflection the surface wants from HDRP's reflection passes
float ReflectionPerceptualRoughness(float glossiness, float envIntensity)
{
    return envIntensity > 0.0 ? 0.0 : 1.0 - glossiness;
}

//-----------------------------------------------------------------------------
// deferredUtil.glsl helpers
//-----------------------------------------------------------------------------

float3 cf_legacy_linear_to_srgb(float3 cl)
{
    cl = clamp(cl, 0.0, 1.0);
    float3 low_range = cl * 12.92;
    float3 high_range = 1.055 * pow(cl, 0.41666) - 0.055;
    bool3 lt = cl < 0.0031308;
    return lt ? low_range : high_range;
}

float3 cf_legacy_clampHDRRange(float3 color)
{
    color = isinf(color) ? float3(1.0, 1.0, 1.0) : color;
    color = isnan(color) ? float3(0.0, 0.0, 0.0) : color;
    return clamp(color, 0.0, 11.2);
}

//-----------------------------------------------------------------------------
// HDRP material API: conversions
//-----------------------------------------------------------------------------

float4 GetDiffuseOrDefaultColor(BSDFData bsdfData, float replace)
{
    return float4(bsdfData.diffuseColor, 0.0);
}

float3 GetNormalForShadowBias(BSDFData bsdfData)
{
    return bsdfData.geomNormalWS;
}

float GetAmbientOcclusionForMicroShadowing(BSDFData bsdfData)
{
    return bsdfData.ambientOcclusion;
}

void ApplyDebugToSurfaceData(float3x3 tangentToWorld, inout SurfaceData surfaceData)
{
}

void ApplyDebugToBSDFData(inout BSDFData bsdfData)
{
}

NormalData ConvertSurfaceDataToNormalData(SurfaceData surfaceData)
{
    NormalData normalData;
    normalData.normalWS = surfaceData.normalWS;
    normalData.perceptualRoughness = ReflectionPerceptualRoughness(surfaceData.glossiness, surfaceData.envIntensity);
    return normalData;
}

BSDFData ConvertSurfaceDataToBSDFData(uint2 positionSS, SurfaceData surfaceData)
{
    BSDFData bsdfData;
    ZERO_INITIALIZE(BSDFData, bsdfData);
    bsdfData.diffuseColor = surfaceData.baseColor;
    bsdfData.emissiveMask = surfaceData.emissiveMask;
    bsdfData.fresnel0 = surfaceData.specularColor;
    bsdfData.glossiness = surfaceData.glossiness;
    bsdfData.envIntensity = surfaceData.envIntensity;
    bsdfData.normalWS = surfaceData.normalWS;
    bsdfData.geomNormalWS = surfaceData.geomNormalWS;
    bsdfData.perceptualRoughness = ReflectionPerceptualRoughness(surfaceData.glossiness, surfaceData.envIntensity);
    bsdfData.ambientOcclusion = 1.0;
    bsdfData.specularOcclusion = 1.0;
    return bsdfData;
}

void GetSurfaceDataDebug(uint paramId, SurfaceData surfaceData, inout float3 result, inout bool needLinearToSRGB)
{
}

void GetBSDFDataDebug(uint paramId, BSDFData bsdfData, inout float3 result, inout bool needLinearToSRGB)
{
}

void GetPBRValidatorDebug(SurfaceData surfaceData, inout float3 result)
{
    result = surfaceData.baseColor;
}

// The sun's terms, kept apart from HDRP's DirectLighting until PostEvaluateBSDF composes them in Firestorm's order
// (the light loop evaluates the directional light once per pixel / hit)
static float3 s_cfSunContrib = float3(0.0, 0.0, 0.0);    // min(da, scol) * sunlit (classic: before the sRGB mix)
static float3 s_cfSunSpecular = float3(0.0, 0.0, 0.0);   // lit * scol * sunlit (times spec.rgb later)

void ClampRoughness(inout PreLightData preLightData, inout BSDFData bsdfData, float minRoughness)
{
}

PreLightData GetPreLightData(float3 V, PositionInputs posInput, inout BSDFData bsdfData)
{
    PreLightData preLightData;
    preLightData.NdotV = dot(bsdfData.normalWS, V);
    preLightData.iblR = reflect(-V, bsdfData.normalWS);
    s_cfSunContrib = 0.0;
    s_cfSunSpecular = 0.0;
    return preLightData;
}

// No MODIFY_BAKED_DIFFUSE_LIGHTING: builtinData.bakeDiffuseLighting stays the irradiance, PostEvaluateBSDF applies
// the albedo as Firestorm does (after adding the sun).

LightTransportData GetLightTransportData(SurfaceData surfaceData, BuiltinData builtinData, BSDFData bsdfData)
{
    LightTransportData lightTransportData;
    lightTransportData.diffuseColor = bsdfData.diffuseColor;
    lightTransportData.emissiveColor = builtinData.emissiveColor;
    return lightTransportData;
}

//-----------------------------------------------------------------------------
// HDRP material API: lighting
//-----------------------------------------------------------------------------

#ifdef HAS_LIGHTLOOP

bool IsNonZeroBSDF(float3 V, float3 L, PreLightData preLightData, BSDFData bsdfData)
{
    return true;    // Firestorm takes the sun's shadow for every pixel (min(da, scol) handles facing away)
}

// HDRP's generic CBSDF (unused by this material's light evaluation)
CBSDF EvaluateBSDF(float3 V, float3 L, PreLightData preLightData, BSDFData bsdfData)
{
    CBSDF cbsdf;
    ZERO_INITIALIZE(CBSDF, cbsdf);
    cbsdf.diffR = saturate(dot(bsdfData.normalWS, L)) * INV_PI;
    return cbsdf;
}

#define OVERRIDE_SHOULD_EVALUATE_THICK_OBJECT_TRANSMISSION
bool ShouldEvaluateThickObjectTransmission(float3 V, float3 L, PreLightData preLightData, BSDFData bsdfData, int shadowIndex)
{
    return false;
}

#include "Packages/com.unity.render-pipelines.high-definition/Runtime/Lighting/LightEvaluation.hlsl"
#include "Packages/com.unity.render-pipelines.high-definition/Runtime/Material/MaterialEvaluation.hlsl"

// Firestorm's G-buffer values for its local light shading
CfSurface CfLegacySurface(float3 positionRWS, float3 V, BSDFData bsdfData)
{
    CfSurface gb;
    gb.pos = positionRWS;
    gb.v = V;
    gb.n = bsdfData.normalWS;
    gb.pbr = false;
    gb.diffuse = bsdfData.diffuseColor;
    gb.spec = float4(bsdfData.fresnel0, bsdfData.glossiness);
    gb.perceptualRoughness = 1.0 - bsdfData.glossiness;
    return gb;
}

// The sun (softenLightF.glsl / materialF.glsl): the diffuse term and the Blinn-Phong highlight
DirectLighting EvaluateBSDF_Directional(LightLoopContext lightLoopContext,
                                        float3 V, PositionInputs posInput, PreLightData preLightData,
                                        DirectionalLightData lightData, BSDFData bsdfData,
                                        BuiltinData builtinData)
{
    DirectLighting lighting;
    ZERO_INITIALIZE(DirectLighting, lighting);
    if (lightData.lightDimmer <= 0.0)
    {
        return lighting;
    }

    float3 light_dir = -lightData.forward;
    float4 lightColor = EvaluateLight_Directional(lightLoopContext, posInput, lightData);
    float3 sunlit = lightColor.rgb * lightColor.a * lightData.diffuseDimmer / 3.0;

    float scol = EvaluateShadow_Directional(lightLoopContext, posInput, lightData, builtinData, GetNormalForShadowBias(bsdfData)).x;
#ifndef LIGHT_EVALUATION_NO_CLOUDS_SHADOWS
    if (_VolumetricCloudsShadowOriginToggle.w == 1.0)
    {
        scol *= EvaluateVolumetricCloudsShadows(lightData, posInput.positionWS);
    }
#endif

    bool classic_mode = _FsLightClassicMode.x > 0;
    if (classic_mode)
        sunlit *= 1.35;

    float3 sunlit_linear = sunlit;
    float3 n = bsdfData.normalWS;
    float da = clamp(dot(n, light_dir), 0.0, 1.0);

    if (classic_mode)
    {
        da = pow(da, 1.2);
        float3 sun_contrib = min(da, scol);
        // color.rgb = srgb_to_linear(color.rgb * 0.9 + (linear_to_srgb(sun_contrib) * sunlit_linear * 0.7)):
        // this is the second term; PostEvaluateBSDF does the rest
        s_cfSunContrib += cf_legacy_linear_to_srgb(sun_contrib) * sunlit_linear * 0.7;
        sunlit_linear = cf_srgb_to_linear(sunlit_linear);
    }
    else
    {
        s_cfSunContrib += min(da, scol) * sunlit_linear;
    }

    if (bsdfData.glossiness > 0.0)
    {
        float3 lv = light_dir;
        float3 h, l, v = V;
        float nh, nl, nv, vh, lightDist;
        cf_calcHalfVectors(lv, n, v, h, l, nh, nl, nv, vh, lightDist);

        if (nl > 0.0 && nh > 0.0)
        {
            float lit = min(nl * 6.0, 1.0);

            float sa = nh;
            float fres = pow(1 - vh, 5) * 0.4 + 0.5;
            float gtdenom = 2 * nh;
            float gt = max(0, (min(gtdenom * nv / vh, gtdenom * nl / vh)));

            float spec = scol * fres * cf_lightFunc(float2(nh, bsdfData.glossiness)) * gt / (nh * nl);
            s_cfSunSpecular += lit * spec * sunlit_linear * lightData.specularDimmer;
        }
    }

    return lighting;
}

// A local light: the renderer's own as Firestorm's light programs shade it (whole, into specular: it is added after
// the rest), any other HDRP light as plain diffuse
DirectLighting EvaluateBSDF_Punctual(LightLoopContext lightLoopContext,
                                     float3 V, PositionInputs posInput,
                                     PreLightData preLightData, LightData lightData,
                                     BSDFData bsdfData, BuiltinData builtinData)
{
    DirectLighting lighting;
    ZERO_INITIALIZE(DirectLighting, lighting);

    float3 L;
    float4 distances; // {d, d^2, 1/d, d_proj}
    GetPunctualLightVectors(posInput.positionWS, lightData, L, distances);

    if (lightData.crystalFrostLight0.x > 0.0)
    {
        float shadow = 1.0;
        if (lightData.shadowIndex >= 0)
            shadow = EvaluateShadow_Punctual(lightLoopContext, posInput, lightData, builtinData, GetNormalForShadowBias(bsdfData), L, distances).x;
        lighting.specular = CfDeferredLocalLight(CfLightDataFromHdrp(lightData), CfLegacySurface(posInput.positionWS, V, bsdfData), shadow);
    }
    else if (lightData.lightDimmer > 0.0)
    {
        float4 lightColor = EvaluateLight_Punctual(lightLoopContext, posInput, lightData, L, distances);
        lightColor.rgb *= lightColor.a;
        lighting.specular = bsdfData.diffuseColor * lightColor.rgb * saturate(dot(bsdfData.normalWS, L)) * INV_PI * lightData.diffuseDimmer;
    }
    return lighting;
}

DirectLighting EvaluateBSDF_Area(LightLoopContext lightLoopContext,
                                 float3 V, PositionInputs posInput,
                                 PreLightData preLightData, LightData lightData,
                                 BSDFData bsdfData, BuiltinData builtinData)
{
    DirectLighting lighting;
    ZERO_INITIALIZE(DirectLighting, lighting);
    return lighting;
}

// The screen space / ray traced reflection: Firestorm's SSR tap, mixed over both probe samples by its alpha
// (glossenv in specularReflected, legacyenv in specularTransmitted, premultiplied by the alpha; the probes fill
// the rest of the hierarchy weight)
IndirectLighting EvaluateBSDF_ScreenSpaceReflection(PositionInputs posInput,
                                                    PreLightData   preLightData,
                                                    BSDFData       bsdfData,
                                                    inout float    reflectionHierarchyWeight)
{
    IndirectLighting lighting;
    ZERO_INITIALIZE(IndirectLighting, lighting);

    float4 ssrLighting = LOAD_TEXTURE2D_X(_SsrLightingTexture, posInput.positionSS);
    InversePreExposeSsrLighting(ssrLighting);
    ApplyScreenSpaceReflectionWeight(ssrLighting);

    lighting.specularReflected = ssrLighting.rgb;
    lighting.specularTransmitted = ssrLighting.rgb;
    reflectionHierarchyWeight = ssrLighting.a;
    return lighting;
}

IndirectLighting EvaluateBSDF_ScreenspaceRefraction(LightLoopContext lightLoopContext,
                                                    float3 V, PositionInputs posInput,
                                                    PreLightData preLightData, BSDFData bsdfData,
                                                    EnvLightData envLightData,
                                                    inout float hierarchyWeight)
{
    IndirectLighting lighting;
    ZERO_INITIALIZE(IndirectLighting, lighting);
    return lighting;
}

// A reflection probe or the sky (sampleReflectionProbesLegacy()): glossenv at LOD (1 - glossiness) * lods into
// specularReflected, legacyenv at LOD 0 into specularTransmitted
IndirectLighting EvaluateBSDF_Env(LightLoopContext lightLoopContext,
                                  float3 V, PositionInputs posInput,
                                  PreLightData preLightData, EnvLightData lightData, BSDFData bsdfData,
                                  int influenceShapeType, int GPUImageBasedLightingType,
                                  inout float hierarchyWeight)
{
    IndirectLighting lighting;
    ZERO_INITIALIZE(IndirectLighting, lighting);

    if (GPUImageBasedLightingType == GPUIMAGEBASEDLIGHTINGTYPE_REFRACTION)
        return lighting;

    float weight = 1.0;
    float3 R = preLightData.iblR;
    EvaluateLight_EnvIntersection(posInput.positionWS, bsdfData.normalWS, lightData, influenceShapeType, R, weight);

    float3 glossenv = float3(0.0, 0.0, 0.0);
    float3 legacyenv = float3(0.0, 0.0, 0.0);
    float alpha = 1.0;
    if (bsdfData.glossiness > 0.0)
    {
        float lod = (1.0 - bsdfData.glossiness) * CF_LEGACY_REFLECTION_LODS;
        float4 s = SampleEnv(lightLoopContext, lightData.envIndex, R, lod, lightData.rangeCompressionFactorCompensation, posInput.positionNDC);
        glossenv = s.rgb;
        alpha = s.a;
    }
    if (bsdfData.envIntensity > 0.0)
    {
        float4 s = SampleEnv(lightLoopContext, lightData.envIndex, R, 0.0, lightData.rangeCompressionFactorCompensation, posInput.positionNDC);
        legacyenv = s.rgb;
        alpha = s.a;
    }
    weight *= alpha;   // planar probes discard pixels by alpha

    UpdateLightingHierarchyWeights(hierarchyWeight, weight);
    lighting.specularReflected = glossenv * weight * lightData.multiplier;
    lighting.specularTransmitted = legacyenv * weight * lightData.multiplier;
    return lighting;
}

// reflectionProbeF.glsl applyGlossEnv()
void cf_applyGlossEnv(inout float3 color, float3 glossenv, float4 spec, float3 V, float3 norm)
{
    glossenv = clamp(glossenv, 0.0, 10.0);  // sampleReflectionProbesLegacy()
    glossenv *= 0.5; // fudge darker
    float fresnel = clamp(1.0 + dot(-V, norm), 0.3, 1.0);
    fresnel *= fresnel;
    fresnel *= spec.a;
    glossenv *= spec.rgb * fresnel;
    glossenv *= float3(1.0, 1.0, 1.0) - color; // fake energy conservation
    color.rgb += glossenv * 0.5;
}

// reflectionProbeF.glsl applyLegacyEnv()
void cf_applyLegacyEnv(inout float3 color, float3 legacyenv, float3 V, float3 norm, float envIntensity)
{
    float3 reflected_color = legacyenv;
    float fresnel = 1.0 + dot(-V, norm);
    fresnel *= fresnel;
    fresnel = min(fresnel + envIntensity, 1.0);
    reflected_color *= (envIntensity * fresnel);
    color = lerp(color, reflected_color * 0.5, envIntensity);
}

// softenLightF.glsl's legacy branch from "apply lambertian IBL only" on, then the local lights on top
void PostEvaluateBSDF(LightLoopContext lightLoopContext,
                      float3 V, PositionInputs posInput,
                      PreLightData preLightData, BSDFData bsdfData, BuiltinData builtinData, AggregateLighting lighting,
                      out LightLoopOutput lightLoopOutput)
{
    float3 baseColor = bsdfData.diffuseColor;
    float4 spec = float4(bsdfData.fresnel0, bsdfData.glossiness);
    float3 n = bsdfData.normalWS;
    bool classic_mode = _FsLightClassicMode.x > 0;

    // adjustIrradiance(irradiance, ambocc)
    float3 irradiance = builtinData.bakeDiffuseLighting * bsdfData.ambientOcclusion;
#if !defined(SHADER_STAGE_RAY_TRACING)
    irradiance *= GetScreenSpaceAmbientOcclusion(posInput.positionSS);
#endif

    float3 color = irradiance;
    if (classic_mode)
        color = cf_srgb_to_linear(color * 0.9 + s_cfSunContrib);
    else
        color += s_cfSunContrib;

    color *= baseColor;

    if (spec.a > 0.0)
    {
        color += s_cfSunSpecular * spec.rgb;
        // add radiance map
        cf_applyGlossEnv(color, lighting.indirect.specularReflected, spec, V, n);
    }

    // fullbright: the unlit colour, which exposure must not scale
    color = lerp(color, baseColor * GetInverseCurrentExposureMultiplier(), bsdfData.emissiveMask);

    if (bsdfData.envIntensity > 0.0)
    {
        // add environment map
        cf_applyLegacyEnv(color, lighting.indirect.specularTransmitted, V, n, bsdfData.envIntensity);
    }

    float final_scale = 1;
    if (classic_mode)
        final_scale = 1.1;
    color = cf_legacy_clampHDRRange(color * final_scale);

    // the light passes add the local lights to softenLight's result
    lightLoopOutput.diffuseLighting = color + lighting.direct.specular + builtinData.emissiveColor;
    lightLoopOutput.specularLighting = float3(0.0, 0.0, 0.0);
}

#endif // HAS_LIGHTLOOP

#endif // CRYSTALFROST_LEGACY_INCLUDED
