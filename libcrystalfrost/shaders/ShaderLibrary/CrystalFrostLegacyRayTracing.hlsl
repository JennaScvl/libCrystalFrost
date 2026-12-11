// The LegacyLit shader's ray tracing hooks (Shaders/LegacyLit.shader): include where HDRP's materials include their
// *RayTracing.hlsl (before RaytracingLightLoop.hlsl; for the GBufferDXR pass after RayTracingCommon.hlsl).
//
// This file is derived from the Firestorm viewer's shaders and is licensed under the GNU Lesser General Public
// License, version 2.1 (LICENSE.txt).

#ifndef CRYSTALFROST_LEGACY_RAY_TRACING_INCLUDED
#define CRYSTALFROST_LEGACY_RAY_TRACING_INCLUDED

#if (SHADERPASS == SHADERPASS_RAYTRACING_GBUFFER)
// Ray traced reflections' and GI's deferred hits are shaded as HDRP's standard Lit (with the renderer's local light
// shading of legacy surfaces, which reads glossiness back from the perceptual roughness): the closest fit.
void FitToStandardLit(BSDFData bsdfData, BuiltinData builtinData, uint2 positionSS, out StandardBSDFData outStandardlit)
{
    ZERO_INITIALIZE(StandardBSDFData, outStandardlit);
    float env = bsdfData.envIntensity;
    float3 baseColor = bsdfData.diffuseColor;
    // the environment mixes the lit colour toward the mirror reflection; fullbright toward the unlit colour
    outStandardlit.baseColor = baseColor * (1.0 - env) * (1.0 - bsdfData.emissiveMask);
    outStandardlit.fresnel0 = bsdfData.glossiness > 0.0 ? bsdfData.fresnel0 : 0.0;
    outStandardlit.fresnel0 = max(outStandardlit.fresnel0, 0.5 * env * env * env);
    // glossiness as roughness: roughness^4 = 2 / (n + 2), n = glossiness^2 * 368 (RenderSpecularExponent)
    float n = bsdfData.glossiness * bsdfData.glossiness * 368.0;
    float perceptualRoughness = bsdfData.glossiness > 0.0 ? sqrt(sqrt(2.0 / (n + 2.0))) : 1.0;
    outStandardlit.perceptualRoughness = env > 0.0 ? 0.0 : perceptualRoughness;
    outStandardlit.specularOcclusion = 1.0;
    outStandardlit.normalWS = bsdfData.normalWS;
    outStandardlit.coatMask = 0.0;
    outStandardlit.emissiveAndBaked = builtinData.bakeDiffuseLighting * outStandardlit.baseColor
                                    + baseColor * bsdfData.emissiveMask * GetInverseCurrentExposureMultiplier();
    outStandardlit.renderingLayers = builtinData.renderingLayers;
    outStandardlit.shadowMasks = float4(1.0, 1.0, 1.0, 1.0);
    outStandardlit.isUnlit = 0;
}
#endif

// Multi-bounce ray traced GI's next bounce direction (EvaluateRayTracingIndirect.hlsl): the reflection's lobe
float3 SampleSpecularBRDF(BSDFData bsdfData, float2 theSample, float3 viewWS)
{
    float roughness = PerceptualRoughnessToRoughness(bsdfData.perceptualRoughness);
    float3x3 localToWorld = GetLocalFrame(bsdfData.normalWS);
    float NdotL, NdotH, VdotH;
    float3 sampleDir;
    SampleGGXDir(theSample, viewWS, localToWorld, roughness, sampleDir, NdotL, NdotH, VdotH);
    return sampleDir;
}

#ifdef HAS_LIGHTLOOP
// Recursive rendering's reflection (a mirror when the face has environment intensity): both probe samples
IndirectLighting EvaluateBSDF_RaytracedReflection(LightLoopContext lightLoopContext, BSDFData bsdfData,
                                                  PreLightData preLightData, float3 reflection)
{
    IndirectLighting lighting;
    ZERO_INITIALIZE(IndirectLighting, lighting);
    lighting.specularReflected = reflection;
    lighting.specularTransmitted = reflection;
    return lighting;
}

IndirectLighting EvaluateBSDF_RaytracedRefraction(LightLoopContext lightLoopContext, PreLightData preLightData,
                                                  float3 transmittedColor)
{
    IndirectLighting lighting;
    ZERO_INITIALIZE(IndirectLighting, lighting);
    return lighting;
}

float RecursiveRenderingReflectionPerceptualSmoothness(BSDFData bsdfData)
{
    return 1.0 - bsdfData.perceptualRoughness;
}
#endif

#endif // CRYSTALFROST_LEGACY_RAY_TRACING_INCLUDED
