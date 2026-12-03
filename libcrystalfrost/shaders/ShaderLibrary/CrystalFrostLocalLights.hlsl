// This file is derived from the Firestorm viewer's shaders and is licensed under the GNU Lesser General Public
// License, version 2.1 (LICENSE.txt).
#ifndef FIRESTORM_LOCAL_LIGHTS_INCLUDED
#define FIRESTORM_LOCAL_LIGHTS_INCLUDED

#define CF_RENDERING_LAYER_PBR (1u << 7)
#define CF_RENDERING_LAYER_UNUSED (1u << 6)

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

#include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostPbr.hlsl"

struct CfLightData
{
    float3 position;
    float3 forward;
    float3 right;
    float3 up;
    float3 color;
    float  mode;
    float  size;
    float  falloff;
    float  ambiance;
    float  centerOffset;
    float  nearClip;
    float  focus;
    float  range;
    float  projLod;
    float  textureSlot;
    float  lodOffset;
    float  shadowFade;
};

struct CfSurface
{
    float3 pos;
    float3 v;
    float3 n;
    bool   pbr;
    float3 diffuse;
    float4 spec;
    float  perceptualRoughness;
};

CfSurface CfMakeSurface(float3 positionRWS, float3 V, float3 N, float3 diffuseColor, float3 fresnel0,
                        float perceptualRoughness, uint renderingLayers)
{
    CfSurface s;
    s.pos = positionRWS;
    s.v = V;
    s.n = N;
    s.pbr = (renderingLayers & (CF_RENDERING_LAYER_PBR | CF_RENDERING_LAYER_UNUSED)) == CF_RENDERING_LAYER_PBR;
    s.perceptualRoughness = perceptualRoughness;
    if (s.pbr)
    {
        s.diffuse = diffuseColor * (1.0 - 0.04);
        s.spec = float4(fresnel0, 0.0);
    }
    else
    {
        s.diffuse = diffuseColor;
        float r2 = perceptualRoughness * perceptualRoughness;
        float n = 2.0 / max(r2 * r2, 1e-6) - 2.0;
        float glossiness = perceptualRoughness >= 1.0 ? 0.0 : sqrt(saturate(max(n, 0.0) / 368.0));
        s.spec = float4(fresnel0, glossiness);
    }
    return s;
}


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

float cf_lightFunc(float2 tc)
{
    return SAMPLE_TEXTURE2D_LOD(_FsLightFunc, s_linear_clamp_sampler, tc, 0).r;
}

float4 cf_projectionMap(CfLightData light, float2 tc, float lod)
{
    float4 ret = float4(1.0, 1.0, 1.0, 1.0);
#if !defined(_SURFACE_TYPE_TRANSPARENT)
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
        clipped = (positionLS.z < light.nearClip);
        proj_tc.xy = positionLS.xy / positionLS.z * 0.5 + 0.5;
        proj_tc.z = 1.0;
        proj_tc.w = 1.0;
    }

    return clipped;
}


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
        float metallic = 0.0;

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

float3 cf_spotLight(CfLightData light, CfSurface gb, float shadow_sample)
{
    float3 final_color = float3(0,0,0);
    float3 pos = gb.pos;
    float3 lv;

    float4 proj_tc;
    float dist, l_dist;
    float3 c = light.position + light.forward * light.centerOffset;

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
        float metallic = 0.0;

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

    }
    }

    //not sure why, but this line prevents MATBUG-194
    final_color = max(final_color, float3(0.0, 0.0, 0.0));
    return final_color;
}

float3 CfDeferredLocalLight(CfLightData light, CfSurface gb, float shadow_sample)
{
    float3 final_color = light.mode == CF_LIGHT_MODE_PROJECTOR ? cf_spotLight(light, gb, shadow_sample)
                                                               : cf_multiPointLight(light, gb);
    float final_scale = 1.0;
    if (_FsLightClassicMode.x > 0)
        final_scale = 0.9;
    return max(final_color * final_scale, float3(0, 0, 0));
}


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

float3 CrystalFrostShadeLocalLight(LightData light, float3 positionRWS, float3 V, float3 N, float3 diffuseColor, float3 fresnel0,
                                   float perceptualRoughness, uint renderingLayers, float shadow_sample)
{
    CfSurface gb = CfMakeSurface(positionRWS, V, N, diffuseColor, fresnel0, perceptualRoughness, renderingLayers);
    return CfDeferredLocalLight(CfLightDataFromHdrp(light), gb, shadow_sample);
}

float3 CrystalFrostForwardLights(float3 positionRWS, float3 V, float3 N, float3 diffuseColor, float3 fresnel0,
                                 float perceptualRoughness, uint renderingLayers)
{
    CfSurface gb = CfMakeSurface(positionRWS, V, N, diffuseColor, fresnel0, perceptualRoughness, renderingLayers);
    return CfForwardLocalLights(gb);
}

#endif
