// HLSL port of Firestorm's local light shading, for the renderer's light loop:
//
//   Opaque surfaces (Firestorm's deferred light programs, per light):
//     class3/deferred/multiPointLightF.glsl  main() loop body (point lights)
//     class3/deferred/spotLightF.glsl        main() (projectors), without the envIntensity reflection term
//   Transparent surfaces (Firestorm's forward programs, over its light slots 1..7):
//     class3/deferred/materialF.glsl         calcPointLightOrSpotLight() (legacy faces; alphaF.glsl's version gives the
//                                            same light when the face has no shine, which the library guarantees for
//                                            faces without a material), without the glare it adds to alpha
//     class1/deferred/deferredUtil.glsl      pbrCalcPointLightOrSpotLight() (PBR faces, pbralphaF.glsl)
//   and the deferredUtil.glsl helpers they call: calcLegacyDistanceAttenuation(), calcHalfVectors(), pbrPunctual()
//   (PBRInfo, diffuse(), specularReflection(), geometricOcclusion(), microfacetDistribution()),
//   getTexture2DLodDiffuse(), getTexture2DLodAmbient(), getProjectedLightDiffuseColor(), getProjectedLightAmbiance().
//
// Everything is in the renderer's camera-relative world space; Firestorm works in eye space, and only distances,
// dot products and the projection (proj_mat) enter the math, which are the same in both.
//
// Renderer interface
//   Per light (the HDRP light's data, see CfLightData below): mode, size, falloff, ambiance; the projector frame
//   (the light's position = Firestorm's proj_origin, forward = proj_n, and right/up scaled so that
//   positionLS.xy / positionLS.z * 0.5 + 0.5 is Firestorm's proj_tc); centre offset, near clip, focus, range,
//   proj_lod, projected texture slot, mip offset, shadow fade.
//   Globals:
//     _FsLightFunc                 Firestorm's lightFunc (cf_light_func_table), R16F, linear clamp
//     _FsProjectionMap64 .. _FsProjectionMap2048
//                                  the projected textures as Firestorm's GL textures hold them (raw texels, a full
//                                  mip chain), one array per size: side 64 << class
//     _FsLightClassicMode          x: the deferred light programs' classic_mode, y: the forward programs'
//     _FsHwLightPosition[8]        Firestorm's forward light slots (cf_sky_frame.hw_lights), world space (xyz)
//     _FsHwLightDirection[8]       spot axis (xyz)
//     _FsHwLightAttenuation[8]     light_attenuation
//     _FsHwLightDiffuse[8]         light_diffuse (rgb)
//     _FsHwLightDeferredAttenuation[8]  light_deferred_attenuation (xy)
//   Surfaces: a PBR surface carries CF_RENDERING_LAYER_PBR (and not CF_RENDERING_LAYER_UNUSED) in its rendering
//   layers; any other is legacy. Firestorm's
//   G-buffer values come back from the renderer's: PBR diffuseColor = baseColor * 0.96 * (1 - metallic) =
//   the renderer's diffuse colour * 0.96, specularColor = its fresnel0, roughness as is; legacy diffuse = its diffuse
//   colour, spec.rgb = its fresnel0, spec.a (glossiness) from its perceptual roughness (the inverse of the CF legacy
//   material's glossiness-to-smoothness mapping, exponent 368 = RenderSpecularExponent).
//
// This file is derived from the Firestorm viewer's shaders and is licensed under the GNU Lesser General Public
// License, version 2.1 (LICENSE.txt).
#ifndef FIRESTORM_LOCAL_LIGHTS_INCLUDED
#define FIRESTORM_LOCAL_LIGHTS_INCLUDED

#define CF_RENDERING_LAYER_PBR (1u << 7)
#define CF_RENDERING_LAYER_UNUSED (1u << 6)   // never set by the renderer

#define CF_LIGHT_MODE_POINT 1.0
#define CF_LIGHT_MODE_PROJECTOR 2.0

TEXTURE2D(_FsLightFunc);
TEXTURE2D_ARRAY(_FsProjectionMap64);
TEXTURE2D_ARRAY(_FsProjectionMap128);
TEXTURE2D_ARRAY(_FsProjectionMap256);
TEXTURE2D_ARRAY(_FsProjectionMap512);
TEXTURE2D_ARRAY(_FsProjectionMap1024);
TEXTURE2D_ARRAY(_FsProjectionMap2048);
float4 _FsLightClassicMode;
float4 _FsHwLightPosition[8];
float4 _FsHwLightDirection[8];
float4 _FsHwLightAttenuation[8];
float4 _FsHwLightDiffuse[8];
float4 _FsHwLightDeferredAttenuation[8];

#include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostPbr.hlsl"   // CF_M_PI, cf_pbrPunctual()

// The per-light values (LightData's application data, as the renderer packs them)
struct CfLightData
{
    float3 position;    // camera-relative: the point light's centre, or the projector's proj_origin
    float3 forward;     // proj_n
    float3 right;       // proj_mat's x row (scaled: x / z * 0.5 + 0.5 is proj_tc.x)
    float3 up;          // proj_mat's y row (scaled likewise)
    float3 color;       // linear, the light's colour as Firestorm's light programs get it
    float  mode;        // CF_LIGHT_MODE_*
    float  size;
    float  falloff;
    float  ambiance;    // proj_ambiance
    float  centerOffset;// the light's centre along forward from proj_origin
    float  nearClip;    // proj_near (from proj_origin)
    float  focus;       // proj_focus
    float  range;       // proj_range
    float  projLod;     // proj_lod: log2 of the projected texture's width
    float  textureSlot; // class * 4096 + slice, or -1: white (LLViewerFetchedTexture::sWhiteImagep)
    float  lodOffset;   // the slot's mip 0 is this many mips above the texture's own
    float  shadowFade;  // mSpotLightFade (the shader gets 1 - it)
};

// Firestorm's G-buffer values (getGBuffer()) of a surface
struct CfSurface
{
    float3 pos;         // camera-relative position (Firestorm: eye-space pos)
    float3 v;           // -normalize(pos): surface to camera
    float3 n;
    bool   pbr;         // GBUFFER_FLAG_HAS_PBR
    float3 diffuse;     // legacy: gb.albedo (linear); PBR: diffuseColor
    float4 spec;        // legacy: spec.rgb (linear), spec.a = glossiness; PBR: specularColor (rgb)
    float  perceptualRoughness;
};

CfSurface CfMakeSurface(float3 positionRWS, float3 V, float3 N, float3 diffuseColor, float3 fresnel0,
                        float perceptualRoughness, uint renderingLayers)
{
    CfSurface s;
    s.pos = positionRWS;
    s.v = V;
    s.n = N;
    // (HDRP's deferred lighting reads all layers set when light layers are off: that reads as legacy)
    s.pbr = (renderingLayers & (CF_RENDERING_LAYER_PBR | CF_RENDERING_LAYER_UNUSED)) == CF_RENDERING_LAYER_PBR;
    s.perceptualRoughness = perceptualRoughness;
    if (s.pbr)
    {
        // diffuseColor = baseColor.rgb*(vec3(1.0)-f0); diffuseColor *= 1.0 - metallic; (f0 = 0.04)
        s.diffuse = diffuseColor * (1.0 - 0.04);
        // specularColor = mix(f0, baseColor.rgb, metallic);
        s.spec = float4(fresnel0, 0.0);
    }
    else
    {
        s.diffuse = diffuseColor;
        // roughness^4 = 2 / (n + 2), n = glossiness^2 * 368
        float r2 = perceptualRoughness * perceptualRoughness;
        float n = 2.0 / max(r2 * r2, 1e-6) - 2.0;
        float glossiness = perceptualRoughness >= 1.0 ? 0.0 : sqrt(saturate(max(n, 0.0) / 368.0));
        s.spec = float4(fresnel0, glossiness);
    }
    return s;
}

// ---------------------------------------------------------------------------------------------------------------
// deferredUtil.glsl
// ---------------------------------------------------------------------------------------------------------------

float3 cf_srgb_to_linear(float3 cs)
{
    float3 low_range = cs / 12.92;
    float3 high_range = pow(max((cs + 0.055) / 1.055, 0.0), 2.4);
    bool3 lte = cs <= 0.04045;
    return lte ? low_range : high_range;
}

float cf_calcLegacyDistanceAttenuation(float distance, float falloff)
{
    float dist_atten = 1.0 - clamp((distance + falloff)/(1.0 + falloff), 0.0, 1.0);
    dist_atten *= dist_atten;

    // Tweak falloff slightly to match pre-EEP attenuation
    // NOTE: this magic number also shows up in a great many other places, search for dist_atten *= to audit
    dist_atten *= 2.0;
    return dist_atten;
}

void cf_calcHalfVectors(float3 lv, float3 n, float3 v,
    out float3 h, out float3 l, out float nh, out float nl, out float nv, out float vh, out float lightDist)
{
    l  = normalize(lv);
    h  = normalize(l + v);

    // lower bound to avoid divide by zero
    float eps = 0.000001;
    nh = clamp(dot(n, h), eps, 1.0);
    nl = clamp(dot(n, l), eps, 1.0);
    nv = clamp(dot(n, v), eps, 1.0);
    vh = clamp(dot(v, h), eps, 1.0);

    lightDist = length(lv);
}

// lightFunc, sampled as GL samples it (linear, clamped)
float cf_lightFunc(float2 tc)
{
    return SAMPLE_TEXTURE2D_LOD(_FsLightFunc, s_linear_clamp_sampler, tc, 0).r;
}

// textureLod(projectionMap, tc, lod): the light's texture (GL: trilinear, repeat)
float4 cf_projectionMap(CfLightData light, float2 tc, float lod)
{
    float4 ret = float4(1.0, 1.0, 1.0, 1.0);    // no texture: white.tga
#if !defined(_SURFACE_TYPE_TRANSPARENT)
    // Transparent surfaces: no projected texture (Firestorm's forward lights have none either), which also keeps the
    // six projection arrays out of the transparent shaders (they would pass D3D12's texture slot limit)
    if (light.textureSlot >= 0.0)
    {
        int slot = (int)light.textureSlot;
        int sizeClass = slot >> 12;
        float slice = (float)(slot & 4095);
        lod += light.lodOffset;
        if (sizeClass == 0)
            ret = SAMPLE_TEXTURE2D_ARRAY_LOD(_FsProjectionMap64, s_trilinear_repeat_sampler, tc, slice, lod);
        else if (sizeClass == 1)
            ret = SAMPLE_TEXTURE2D_ARRAY_LOD(_FsProjectionMap128, s_trilinear_repeat_sampler, tc, slice, lod);
        else if (sizeClass == 2)
            ret = SAMPLE_TEXTURE2D_ARRAY_LOD(_FsProjectionMap256, s_trilinear_repeat_sampler, tc, slice, lod);
        else if (sizeClass == 3)
            ret = SAMPLE_TEXTURE2D_ARRAY_LOD(_FsProjectionMap512, s_trilinear_repeat_sampler, tc, slice, lod);
        else if (sizeClass == 4)
            ret = SAMPLE_TEXTURE2D_ARRAY_LOD(_FsProjectionMap1024, s_trilinear_repeat_sampler, tc, slice, lod);
        else
            ret = SAMPLE_TEXTURE2D_ARRAY_LOD(_FsProjectionMap2048, s_trilinear_repeat_sampler, tc, slice, lod);
    }
#endif
    return ret;
}

float4 cf_getTexture2DLodAmbient(CfLightData light, float2 tc, float lod)
{
    float4 ret = cf_projectionMap(light, tc, lod);
    ret.rgb = cf_srgb_to_linear(ret.rgb);

    float2 dist = tc-float2(0.5, 0.5);
    float d = dot(dist,dist);
    ret *= min(clamp((0.25-d)/0.25, 0.0, 1.0), 1.0);

    return ret;
}

float4 cf_getTexture2DLodDiffuse(CfLightData light, float2 tc, float lod)
{
    float4 ret = cf_projectionMap(light, tc, lod);
    ret.rgb = cf_srgb_to_linear(ret.rgb);

    float proj_lod = light.projLod;
    float2 dist = float2(0.5, 0.5) - abs(tc-float2(0.5, 0.5));
    float det = min(lod/(proj_lod*0.5), 1.0);
    float d = min(dist.x, dist.y);
    float edge = 0.25*det;
    ret *= clamp(d/edge, 0.0, 1.0);

    return ret;
}

float3 cf_getProjectedLightAmbiance(CfLightData light, float amb_da, float attenuation, float lit, float nl, float noise, float2 projected_uv)
{
    float4 amb_plcol = cf_getTexture2DLodAmbient(light, projected_uv, light.projLod);
    float3 amb_rgb   = amb_plcol.rgb * amb_plcol.a;

    amb_da += light.ambiance;
    amb_da += (nl*nl*0.5+0.5) * light.ambiance;
    amb_da *= attenuation * noise;
    amb_da = min(amb_da, 1.0-lit);

    return (amb_da * light.color.rgb * amb_rgb);
}

float3 cf_getProjectedLightDiffuseColor(CfLightData light, float light_distance, float2 projected_uv)
{
    float diff = clamp((light_distance - light.focus)/light.range, 0.0, 1.0);
    float lod = diff * light.projLod;
    float4 plcol = cf_getTexture2DLodDiffuse(light, projected_uv.xy, lod);

    return light.color.rgb * plcol.rgb * plcol.a;
}

// clipProjectedLightVars(): true when the point is outside the light. proj_tc from the scaled light frame
// (Firestorm's proj_mat * pos, divided by w).
bool cf_clipProjectedLightVars(CfLightData light, float3 light_center, float3 pos, out float dist, out float l_dist, out float3 lv, out float4 proj_tc)
{
    lv = light_center - pos.xyz;
    dist = length(lv);
    bool clipped = (dist >= light.size);
    l_dist = 0.0;
    proj_tc = 0.0;
    if ( !clipped )
    {
        dist /= light.size;

        l_dist = -dot(lv, light.forward);
        float3 fromOrigin = pos - light.position;
        float3 positionLS = float3(dot(fromOrigin, light.right), dot(fromOrigin, light.up), dot(fromOrigin, light.forward));
        // projected_point.z < 0: before the near plane
        clipped = (positionLS.z < light.nearClip);
        proj_tc.xy = positionLS.xy / positionLS.z * 0.5 + 0.5;
        proj_tc.z = 1.0;    // past the near plane (spotLightF's legacy branch tests proj_tc.z > 0)
        proj_tc.w = 1.0;
    }

    return clipped;
}

// ---------------------------------------------------------------------------------------------------------------
// Opaque surfaces: the deferred light programs
// ---------------------------------------------------------------------------------------------------------------

// multiPointLightF.glsl, one light of its loop
float3 cf_multiPointLight(CfLightData light, CfSurface gb)
{
    float3 final_color = float3(0, 0, 0);
    float3 pos = gb.pos;
    float3 n = gb.n;
    float4 spec = gb.spec;
    float3 diffuse = gb.diffuse;

    float3 h, l, v = gb.v;
    float nh, nv, vh, lightDist;

    if (gb.pbr)
    {
        float perceptualRoughness = gb.perceptualRoughness;
        float metallic = 0.0;   // not used by pbrPunctual()

        float3 diffuseColor = diffuse;
        float3 specularColor = spec.rgb;

        float3 lightColor = light.color; // Already in linear, see pipeline.cpp: volume->getLightLinearColor();
        float  falloff    = light.falloff;
        float  lightSize  = light.size;
        float3 lv         = light.position - pos;

        lightDist = length(lv);

        float dist = lightDist / lightSize;
        if (dist <= 1.0)
        {
            lv /= lightDist;

            float dist_atten = cf_calcLegacyDistanceAttenuation(dist, falloff);

            float3 intensity = dist_atten * lightColor * 3.25;
            float nl = 0;
            float3 diff = float3(0, 0, 0);
            float3 specPunc = float3(0, 0, 0);
            cf_pbrPunctual(diffuseColor, specularColor, perceptualRoughness, metallic, n.xyz, v, lv, nl, diff, specPunc);
            final_color += intensity * clamp(nl * (diff + specPunc), float3(0, 0, 0), float3(10, 10, 10));
        }
    }
    else
    {
        float3 lv   = light.position - pos;
        float dist = length(lv);
        dist /= light.size;
        if (dist <= 1.0)
        {
            float nl = dot(n, lv);
            if (nl > 0.0)
            {
                float lightDist2;
                cf_calcHalfVectors(lv, n, v, h, l, nh, nl, nv, vh, lightDist2);

                float fa         = light.falloff;
                float dist_atten = cf_calcLegacyDistanceAttenuation(dist, fa);

                float lit = nl * dist_atten;

                float3 col = light.color * lit * diffuse;

                if (spec.a > 0.0)
                {
                    lit        = min(nl * 6.0, 1.0) * dist_atten;
                    float fres = pow(1 - vh, 5) * 0.4 + 0.5;

                    float gtdenom = 2 * nh;
                    float gt      = max(0, min(gtdenom * nv / vh, gtdenom * nl / vh));

                    if (nh > 0.0)
                    {
                        float scol = fres * cf_lightFunc(float2(nh, spec.a)) * gt / (nh * nl);
                        col += lit * scol * light.color * spec.rgb;
                    }
                }

                final_color += col;
            }
        }
    }
    return final_color;
}

// spotLightF.glsl main(), without the envIntensity reflection
float3 cf_spotLight(CfLightData light, CfSurface gb, float shadow_sample)
{
    float3 final_color = float3(0,0,0);
    float3 pos = gb.pos;
    float3 lv;

    float4 proj_tc;
    float dist, l_dist;
    float3 c = light.position + light.forward * light.centerOffset;

    // (GLSL: discard when clipped or unattenuated; here as conditions, one exit for FXC)
    bool clipped = cf_clipProjectedLightVars(light, c, pos, dist, l_dist, lv, proj_tc);

    float shadow = 1.0;

    if (light.shadowFade >= 0.0)
    {
        shadow = shadow_sample;
        shadow += 1.0 - light.shadowFade;
        shadow = clamp(shadow, 0.0, 1.0);
    }

    float3 n = gb.n;

    float dist_atten = clipped ? 0.0 : cf_calcLegacyDistanceAttenuation(dist, light.falloff);
    if (!clipped && dist_atten > 0.0)
    {
    lv = light.position-pos.xyz;
    float3 h, l, v = gb.v;
    float nh, nl, nv, vh, lightDist;
    cf_calcHalfVectors(lv, n, v, h, l, nh, nl, nv, vh, lightDist);

    float3 diffuse = gb.diffuse;
    float4 spec    = gb.spec;
    float3 dlit    = float3(0, 0, 0);
    float3 slit    = float3(0, 0, 0);

    float3 amb_rgb = float3(0, 0, 0);

    if (gb.pbr)
    {
        float perceptualRoughness = gb.perceptualRoughness;
        float metallic = 0.0;   // not used by pbrPunctual()

        float3 diffuseColor = diffuse;
        float3 specularColor = spec.rgb;
        float3 diffPunc = float3(0, 0, 0);
        float3 specPunc = float3(0, 0, 0);

        // We need this additional test inside a light's frustum since a spotlight's ambiance can be applied
        if (proj_tc.x > 0.0 && proj_tc.x < 1.0
        &&  proj_tc.y > 0.0 && proj_tc.y < 1.0)
        {
            float lit = 0.0;
            float amb_da = 0.0;

            lv = normalize(lv);

            if (nl > 0.0)
            {
                amb_da += (nl*0.5 + 0.5) * light.ambiance;

                dlit = cf_getProjectedLightDiffuseColor(light, l_dist, proj_tc.xy );

                float3 intensity = dist_atten * dlit * 3.25 * shadow; // Legacy attenuation, magic number to balance with legacy materials

                cf_pbrPunctual(diffuseColor, specularColor, perceptualRoughness, metallic, n.xyz, v, normalize(lv), nl, diffPunc, specPunc);

                final_color += intensity * clamp(nl * (diffPunc + specPunc), float3(0, 0, 0), float3(10, 10, 10));
            }

            amb_rgb = cf_getProjectedLightAmbiance(light, amb_da, dist_atten, lit, nl, 1.0, proj_tc.xy ) * 3.25; //magic number to balance with legacy ambiance
            cf_pbrPunctual(diffuseColor, specularColor, perceptualRoughness, metallic, n.xyz, v, normalize(lv), nl, diffPunc, specPunc);

            final_color += amb_rgb * clamp(nl * (diffPunc + specPunc), float3(0, 0, 0), float3(10, 10, 10));
        }
    }
    else
    {
        if (proj_tc.z > 0.0 &&
            proj_tc.x < 1.0 &&
            proj_tc.y < 1.0 &&
            proj_tc.x > 0.0 &&
            proj_tc.y > 0.0)
        {
            float amb_da = 0;
            float lit = 0.0;

            if (nl > 0.0)
            {
                lit = nl * dist_atten;

                dlit = cf_getProjectedLightDiffuseColor(light, l_dist, proj_tc.xy );

                final_color = dlit*lit*diffuse*shadow;

                // unshadowed for consistency between forward and deferred?
                amb_da += (nl*0.5+0.5) /* * (1.0-shadow) */ * light.ambiance;
            }

            amb_rgb = cf_getProjectedLightAmbiance(light, amb_da, dist_atten, lit, nl, 1.0, proj_tc.xy );
            final_color += diffuse.rgb * amb_rgb * max(dot(-normalize(lv), n), 0.0);
        }

        if (spec.a > 0.0)
        {
            dlit *= min(nl*6.0, 1.0) * dist_atten;

            float fres = pow(1 - vh, 5)*0.4+0.5;

            float gtdenom = 2 * nh;
            float gt = max(0, min(gtdenom * nv / vh, gtdenom * nl / vh));

            if (nh > 0.0)
            {
                float scol = fres*cf_lightFunc(float2(nh, spec.a))*gt/(nh*nl);
                float3 speccol = dlit*scol*spec.rgb*shadow;
                speccol = clamp(speccol, float3(0, 0, 0), float3(1, 1, 1));
                final_color += speccol;
            }
        }

        // CF-CUT(GBUFFER): the envIntensity reflection of the projected texture (the renderer's G-buffer keeps no
        // environment intensity)
    }
    }

    //not sure why, but this line prevents MATBUG-194
    final_color = max(final_color, float3(0.0, 0.0, 0.0));
    return final_color;
}

// The light one of the light programs adds to an opaque surface, as their output (frag_color.rgb)
float3 CfDeferredLocalLight(CfLightData light, CfSurface gb, float shadow_sample)
{
    float3 final_color = light.mode == CF_LIGHT_MODE_PROJECTOR ? cf_spotLight(light, gb, shadow_sample)
                                                               : cf_multiPointLight(light, gb);
    float final_scale = 1.0;
    if (_FsLightClassicMode.x > 0)
        final_scale = 0.9;
    return max(final_color * final_scale, float3(0, 0, 0));
}

// ---------------------------------------------------------------------------------------------------------------
// Transparent surfaces: the forward programs' light slots
// ---------------------------------------------------------------------------------------------------------------

// materialF.glsl calcPointLightOrSpotLight() (glare: CF-CUT, the renderer has fixed the alpha by now)
float3 cf_calcPointLightOrSpotLight(float3 light_col, float3 npos, float3 diffuse, float4 spec, float3 v, float3 n, float4 lp, float3 ln, float la, float fa, float is_pointlight, float ambiance)
{
    // SL-14895 inverted attenuation work-around
    // This routine is tweaked to match deferred lighting, but previously used an inverted la value. To reconstruct
    // that previous value now that the inversion is corrected, we reverse the calculations in LLPipeline::setupHWLights()
    // to recover the `adjusted_radius` value previously being sent as la.
    float falloff_factor = (12.0 * fa) - 9.0;
    float inverted_la = falloff_factor / la;
    // Yes, it makes me want to cry as well. DJH

    float3 col = float3(0, 0, 0);

    //get light vector
    float3 lv = lp.xyz - v;

    //get distance
    float dist = length(lv);
    float da = 1.0;

    dist /= inverted_la;

    if (dist > 0.0 && inverted_la > 0.0)
    {
        //normalize light vector
        lv = normalize(lv);

        //distance attenuation
        float dist_atten = clamp(1.0 - (dist - 1.0*(1.0 - fa)) / fa, 0.0, 1.0);
        dist_atten *= dist_atten;
        dist_atten *= 2.0f;

        // (GLSL: if (dist_atten <= 0.0) return col; as a condition, one exit for FXC)
        if (dist_atten > 0.0)
        {
        // spotlight coefficient.
        float spot = max(dot(-ln, lv), is_pointlight);
        da *= spot*spot; // GL_SPOT_EXPONENT=2

        //angular attenuation
        da *= dot(n, lv);

        float lit = 0.0f;

        if (da >= 0)
        {
            lit = clamp(da * dist_atten, 0.0, 1.0);
            col = lit * light_col * diffuse;
        }

        if (spec.a > 0.0)
        {
            //vec3 ref = dot(pos+lv, norm);
            float3 h = normalize(lv + npos);
            float nh = dot(n, h);
            float nv = dot(n, npos);
            float vh = dot(npos, h);
            float fres = pow(1 - dot(h, npos), 5)*0.4 + 0.5;

            float gtdenom = 2 * nh;
            float gt = max(0, min(gtdenom * nv / vh, gtdenom * da / vh));

            if (nh > 0.0)
            {
                float scol = fres*cf_lightFunc(float2(nh, spec.a)) * gt / (nh*da);
                float3 speccol = lit*scol*light_col.rgb*spec.rgb;
                speccol = clamp(speccol, float3(0, 0, 0), float3(1, 1, 1));
                col += speccol;
            }
        }
        }
    }
    float final_scale = 1.0;
    if (_FsLightClassicMode.y > 0)
        final_scale = 0.9;
    return max(col * final_scale, float3(0.0, 0.0, 0.0));
}

// deferredUtil.glsl pbrCalcPointLightOrSpotLight()
float3 cf_pbrCalcPointLightOrSpotLight(float3 diffuseColor, float3 specularColor,
                    float perceptualRoughness,
                    float metallic,
                    float3 n, // normal
                    float3 p, // pixel position
                    float3 v, // view vector (negative normalized pixel position)
                    float3 lp, // light position
                    float3 ld, // light direction (for spotlights)
                    float3 lightColor,
                    float lightSize, float falloff, float is_pointlight, float ambiance)
{
    float3 color = float3(0,0,0);

    float3 lv = lp.xyz - p;

    float lightDist = length(lv);

    float dist = lightDist / lightSize;
    if (dist <= 1.0)
    {
        lv /= lightDist;

        float dist_atten = cf_calcLegacyDistanceAttenuation(dist, falloff);

        // spotlight coefficient.
        float spot = max(dot(-ld, lv), is_pointlight);
        // spot*spot => GL_SPOT_EXPONENT=2
        float spot_atten = spot*spot;

        float3 intensity = spot_atten * dist_atten * lightColor * 3.0; //magic number to balance with legacy materials

        float nl = 0;
        float3 diffPunc = float3(0, 0, 0);
        float3 specPunc = float3(0, 0, 0);

        cf_pbrPunctual(diffuseColor, specularColor, perceptualRoughness, metallic, n.xyz, v, lv, nl, diffPunc, specPunc);
        color = intensity * clamp(nl * (diffPunc + specPunc), float3(0, 0, 0), float3(10, 10, 10));
    }
    float final_scale = 1.0;
    if (_FsLightClassicMode.y > 0)
        final_scale = 0.9;
    return color * final_scale;
}

// The forward programs' LIGHT_LOOP(1..7) sum, times their output scale (frag_color: color * final_scale)
float3 CfForwardLocalLights(CfSurface gb)
{
    float3 light = float3(0, 0, 0);
    float3 pos = gb.pos;
    float3 npos = gb.v;
    [unroll]
    for (int i = 1; i < 8; ++i)
    {
        float3 lp = GetCameraRelativePositionWS(_FsHwLightPosition[i].xyz);
        float4 atten = _FsHwLightAttenuation[i];
        if (gb.pbr)
        {
            light += cf_pbrCalcPointLightOrSpotLight(gb.diffuse, gb.spec.rgb, gb.perceptualRoughness, 0.0, gb.n, pos, gb.v,
                                                     lp, _FsHwLightDirection[i].xyz, _FsHwLightDiffuse[i].rgb,
                                                     _FsHwLightDeferredAttenuation[i].x, _FsHwLightDeferredAttenuation[i].y,
                                                     atten.z, atten.w);
        }
        else
        {
            light += cf_calcPointLightOrSpotLight(_FsHwLightDiffuse[i].rgb, npos, gb.diffuse, gb.spec, pos, gb.n,
                                                  float4(lp, 1.0), _FsHwLightDirection[i].xyz, atten.x, atten.y, atten.z, atten.w);
        }
    }
    float final_scale = 1;
    if (_FsLightClassicMode.y > 0)
        final_scale = 1.1;
    return light * final_scale;
}

// ---------------------------------------------------------------------------------------------------------------
// The HDRP light loop's hooks (the embedded HDRP's "CrystalFrost patch": LightEvaluation.hlsl includes this file)
// ---------------------------------------------------------------------------------------------------------------

// The renderer's light data (LocalLights.cs packs it):
//   crystalFrostLight0 = (mode, size, falloff, ambiance)
//   crystalFrostLight1 = (centre offset, near clip, focus, range)
//   crystalFrostLight2 = (proj_lod, texture slot, mip offset, shadow fade or -1: no shadow)
// The light's colour is Firestorm's (HDRP's color = normalized colour * intensity); positionRWS is the point
// light's centre or the projector's proj_origin; a projector is a pyramid light, whose right/up HDRP scales by
// 2 / the frustum's width / height.
CfLightData CfLightDataFromHdrp(LightData light)
{
    CfLightData d;
    d.position = light.positionRWS;
    d.forward = light.forward;
    d.right = light.right;
    d.up = light.up;
    d.color = light.color;
    d.mode = light.crystalFrostLight0.x;
    d.size = light.crystalFrostLight0.y;
    d.falloff = light.crystalFrostLight0.z;
    d.ambiance = light.crystalFrostLight0.w;
    d.centerOffset = light.crystalFrostLight1.x;
    d.nearClip = light.crystalFrostLight1.y;
    d.focus = light.crystalFrostLight1.z;
    d.range = light.crystalFrostLight1.w;
    d.projLod = light.crystalFrostLight2.x;
    d.textureSlot = light.crystalFrostLight2.y;
    d.lodOffset = light.crystalFrostLight2.z;
    d.shadowFade = light.crystalFrostLight2.w;
    return d;
}

// One light on an opaque surface. shadow_sample: the light's shadow map (1 when it has none).
float3 CrystalFrostShadeLocalLight(LightData light, float3 positionRWS, float3 V, float3 N, float3 diffuseColor, float3 fresnel0,
                                   float perceptualRoughness, uint renderingLayers, float shadow_sample)
{
    CfSurface gb = CfMakeSurface(positionRWS, V, N, diffuseColor, fresnel0, perceptualRoughness, renderingLayers);
    return CfDeferredLocalLight(CfLightDataFromHdrp(light), gb, shadow_sample);
}

// All the forward light slots on a transparent surface
float3 CrystalFrostForwardLights(float3 positionRWS, float3 V, float3 N, float3 diffuseColor, float3 fresnel0,
                                 float perceptualRoughness, uint renderingLayers)
{
    CfSurface gb = CfMakeSurface(positionRWS, V, N, diffuseColor, fresnel0, perceptualRoughness, renderingLayers);
    return CfForwardLocalLights(gb);
}

#endif // FIRESTORM_LOCAL_LIGHTS_INCLUDED
