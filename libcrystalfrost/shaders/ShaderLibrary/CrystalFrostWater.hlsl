// This file is derived from the Firestorm viewer's shaders and is licensed under the GNU Lesser General Public
// License, version 2.1 (LICENSE.txt).
#ifndef FIRESTORM_WATER_INCLUDED
#define FIRESTORM_WATER_INCLUDED

float4x4 _FsEyeToAgent;


float3 CfAgentToEyeDir(float3 v)
{
    return mul(v, (float3x3)_FsEyeToAgent);
}

float3 CfEyeToAgentDir(float3 v)
{
    return mul((float3x3)_FsEyeToAgent, v);
}

float3 CfAgentToEyePos(float3 p)
{
    return mul(p - _FsEyeToAgent._m03_m13_m23, (float3x3)_FsEyeToAgent);
}

float4 CfAgentPlaneToEye(float4 plane)
{
    return mul(transpose(_FsEyeToAgent), plane);
}

float2 CfScreenTc(float4 positionCS)
{
    return positionCS.xy * _ScreenSize.zw;
}

float2 CfEyeToScreenTc(float3 pos)
{
    float4 clip = mul(UNITY_MATRIX_P, float4(pos, 1.0));
#if UNITY_UV_STARTS_AT_TOP
    clip.y = -clip.y;
#endif
    return (clip.xy / clip.w) * 0.5 + 0.5;
}

int2 CfScreenPixel(float2 tc)
{
    return clamp((int2)floor(tc * _ScreenSize.xy), int2(0, 0), (int2)_ScreenSize.xy - 1);
}

float4 CfLoadScreen(Texture2D tex, float2 tc)
{
    return tex.Load(int3(CfScreenPixel(tc), 0));
}

float4 CfSampleScreen(Texture2D tex, float2 tc)
{
    float2 p = tc * _ScreenSize.xy - 0.5;
    int2 i = (int2)floor(p);
    float2 f = p - floor(p);
    int2 maxPixel = (int2)_ScreenSize.xy - 1;
    float4 a = tex.Load(int3(clamp(i,              int2(0, 0), maxPixel), 0));
    float4 b = tex.Load(int3(clamp(i + int2(1, 0), int2(0, 0), maxPixel), 0));
    float4 c = tex.Load(int3(clamp(i + int2(0, 1), int2(0, 0), maxPixel), 0));
    float4 d = tex.Load(int3(clamp(i + int2(1, 1), int2(0, 0), maxPixel), 0));
    return lerp(lerp(a, b, f.x), lerp(c, d, f.x), f.y);
}

float CfEyeZ(float deviceDepth)
{
    return -LinearEyeDepth(deviceDepth, _ZBufferParams);
}


float4 waterPlane;
float4 waterFogColor;
float  waterFogDensity;
float  waterFogKS;

float4 CfWaterPlane()
{
    return CfAgentPlaneToEye(waterPlane);
}

// get a water fog color that will apply the appropriate haze to a color given
// a blend function of (ONE, SOURCE_ALPHA)
float4 getWaterFogViewNoClip(float3 pos)
{
    float4 water_plane = CfWaterPlane();

    float3 view = normalize(pos);
    //normalize view vector
    float es = -(dot(view, water_plane.xyz));

    //find intersection point with water plane and eye vector

    //get eye depth
    float e0 = max(-water_plane.w, 0.0);

    float3 int_v = water_plane.w > 0.0 ? view * water_plane.w/es : float3(0.0, 0.0, 0.0);

    //get object depth
    float depth = length(pos - int_v);

    //get "thickness" of water
    float l = max(depth, 0.1);

    float kd = waterFogDensity;
    float ks = waterFogKS;
    float4 kc = waterFogColor;

    float F = 0.98;

    float t1 = -kd * pow(F, ks * e0);
    float t2 = kd + ks * es;
    float t3 = pow(F, t2*l) - 1.0;

    float L = pow(min(t1/t2*t3, 1.0), 1.0/1.7);

    float D = pow(0.98, l*kd);

    return float4(srgb_to_linear(kc.rgb)*L, D);
}

float4 getWaterFogView(float3 pos)
{
    float4 water_plane = CfWaterPlane();
    if (dot(pos, water_plane.xyz) + water_plane.w > 0.0)
    {
        return float4(0,0,0,1);
    }

    return getWaterFogViewNoClip(pos);
}

float4 applyWaterFogView(float3 pos, float4 color)
{
    float4 fogged = getWaterFogView(pos);

    color.rgb = color.rgb * fogged.a + fogged.rgb;

    return color;
}

float4 applyWaterFogViewLinearNoClip(float3 pos, float4 color)
{
    float4 fogged = getWaterFogViewNoClip(pos);
    color.rgb *= fogged.a;
    color.rgb += fogged.rgb;
    return color;
}

float4 applyWaterFogViewLinear(float3 pos, float4 color)
{
    float4 water_plane = CfWaterPlane();
    if (dot(pos, water_plane.xyz) + water_plane.w > 0.0)
    {
        return color;
    }

    return applyWaterFogViewLinearNoClip(pos, color);
}


float2 waveDir1;
float2 waveDir2;
float  time;
float3 eyeVec;
float  waterHeight;
float3 lightDir;

struct CfWaterVertex
{
    float3 position : POSITION;
};

struct CfWaterVaryings
{
    float4 positionCS     : SV_POSITION;
    float4 refCoord       : TEXCOORD0;
    float4 littleWave     : TEXCOORD1;
    float4 view           : TEXCOORD2;
    float3 vary_position  : TEXCOORD3;
    float3 vary_light_dir : TEXCOORD4;
    float3 vary_tangent   : TEXCOORD5;
    float3 vary_normal    : TEXCOORD6;
};

float wave(float2 v, float t, float f, float2 d, float s)
{
   return (dot(d, v)*f + t*s)*f;
}

CfWaterVaryings CfWaterVert(CfWaterVertex input)
{
    CfWaterVaryings output = (CfWaterVaryings)0;

    //transform vertex
    float4 pos = float4(input.position.xyz, 1.0);

    output.vary_position = CfAgentToEyePos(pos.xyz);
    output.vary_light_dir = CfAgentToEyeDir(lightDir);
    output.vary_normal = CfAgentToEyeDir(float3(0, 0, 1));
    output.vary_tangent = CfAgentToEyeDir(float3(1, 0, 0));

    float4 oPosition;

    //get view vector
    float3 oEyeVec;
    oEyeVec.xyz = pos.xyz-eyeVec;

    float d = max(length(oEyeVec.xy), 1e-6);
    float ld = min(d, 2560.0);

    pos.xy = eyeVec.xy + oEyeVec.xy/d*ld;
    output.view.xyz = oEyeVec;


    oPosition = mul(UNITY_MATRIX_P, float4(output.vary_position, 1.0));


    //get wave position parameter (create sweeping horizontal waves)
    float3 v = pos.xyz;
    v.x += (cos(v.x*0.08/*+time*0.01*/)+sin(v.y*0.02))*6.0;


    //pass wave parameters to pixel shader
    float2 bigWave =  (v.xy) * float2(0.04,0.04)  + waveDir1 * time * 0.055;
    //get two normal map (detail map) texture coordinates
    output.littleWave.xy = (v.xy) * float2(0.45, 0.9)   + waveDir2 * time * 0.13;
    output.littleWave.zw = (v.xy) * float2(0.1, 0.2) + waveDir1 * time * 0.1;
    output.view.w = bigWave.y;
    output.refCoord.w = bigWave.x;

    output.positionCS = oPosition;
    return output;
}


#if defined(CF_WATER_REFLECTIONS)

TEXTURECUBE(_CFWaterSkyCube);
float max_probe_lod;

#if defined(SSR)
#include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostScreenSpaceReflections.hlsl"
#endif

void sampleReflectionProbesWater(inout float3 ambenv, inout float3 glossenv,
        float2 tc, float3 pos, float3 norm, float glossiness, float3 amblit)
{
    float reflection_lods = max_probe_lod;

    float3 refnormpersp = reflect(pos.xyz, norm.xyz);

    ambenv = amblit;

    float lod = (1.0-glossiness)*reflection_lods;
    float3 dir = CfEyeToAgentDir(normalize(refnormpersp));
    glossenv = SAMPLE_TEXTURECUBE_LOD(_CFWaterSkyCube, cf_trilinear_clamp_sampler, dir.xzy, lod).rgb;

#if defined(SSR)
    if (glossiness >= 0.9)
    {
        float4 ssr = float4(0, 0, 0, 0);
        tapScreenSpaceReflection(1, tc, pos, norm, ssr, glossiness);

        glossenv = lerp(glossenv, ssr.rgb, ssr.a);
    }
#endif

}

#endif

#endif
