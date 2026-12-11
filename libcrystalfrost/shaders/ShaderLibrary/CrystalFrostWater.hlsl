// HLSL port of the shared parts of Firestorm's water programs: class1/environment/waterV.glsl (the vertex program of
// "Water Shader" and "Underwater Shader"), class1/environment/waterFogF.glsl (the water fog), the deferredUtil.glsl
// position helpers they use, and the reflectionProbeF.glsl entry point the water uses (sampleReflectionProbesWater()).
//
// Spaces: Firestorm's eye space (GL: x right, y up, looking down -z) is the renderer's camera view space; the library
// records agent-space values (SL axes, metres): waterPlane, lightDir, eyeVec, the water mesh. They are moved to eye
// space here with _FsEyeToAgent, the same transform the haze pass uses (Haze.shader).
//
// Renderer interface (shared by Water.shader, Underwater.shader and WaterHaze.shader):
//   float4x4 _FsEyeToAgent   the camera's view space -> the library's agent space (KillerFrostPassUtils.EyeToAgent:
//                            the camera's rotation, Unity's axes to SL's, then the camera's agent origin)
//   HDRP's camera globals    UNITY_MATRIX_P (clip from view space, so depth matches HDRP's depth buffer),
//                            _ScreenSize, _ZBufferParams: the passes run as custom passes of the camera
//   Screen-sized textures (screenTex, depthMap, sceneMap, sceneDepth, _CFWaterSunShadow) are read with Load at
//   pixel = uv * _ScreenSize.xy (pixel (0, 0) = the viewport's first pixel), so plain copies of HDRP's camera
//   buffers (RTHandles of any scale) work. HDRP's screen space is y-up like GL's, so Firestorm's screen
//   coordinates (ndc * 0.5 + 0.5) are SV_Position.xy * _ScreenSize.zw unchanged.
//
// This file is derived from the Firestorm viewer's shaders and is licensed under the GNU Lesser General Public
// License, version 2.1 (LICENSE.txt).
#ifndef FIRESTORM_WATER_INCLUDED
#define FIRESTORM_WATER_INCLUDED

float4x4 _FsEyeToAgent;

// ---------------------------------------------------------------------------------------------------------------
// Spaces and screen
// ---------------------------------------------------------------------------------------------------------------

// An agent-space direction in eye space (normal_matrix *): the inverse of _FsEyeToAgent's rotation, its transpose
float3 CfAgentToEyeDir(float3 v)
{
    return mul(v, (float3x3)_FsEyeToAgent);
}

// An eye-space direction in agent space (Firestorm's env_mat *)
float3 CfEyeToAgentDir(float3 v)
{
    return mul((float3x3)_FsEyeToAgent, v);
}

// An agent-space point in eye space (modelview_matrix *)
float3 CfAgentToEyePos(float3 p)
{
    return mul(p - _FsEyeToAgent._m03_m13_m23, (float3x3)_FsEyeToAgent);
}

// An agent-space plane (n, w: dot(p, n) + w = 0) in eye space
float4 CfAgentPlaneToEye(float4 plane)
{
    return mul(transpose(_FsEyeToAgent), plane);
}

// Firestorm's screen coordinate (GL: ndc.xy * 0.5 + 0.5) of a fragment
float2 CfScreenTc(float4 positionCS)
{
    return positionCS.xy * _ScreenSize.zw;
}

// Firestorm's screen coordinate of an eye-space point (projection_matrix * pos, xy / w * 0.5 + 0.5)
float2 CfEyeToScreenTc(float3 pos)
{
    float4 clip = mul(UNITY_MATRIX_P, float4(pos, 1.0));
#if UNITY_UV_STARTS_AT_TOP
    // HDRP's clip space is flipped; its screen space is y-up (Common.hlsl ComputeClipSpacePosition())
    clip.y = -clip.y;
#endif
    return (clip.xy / clip.w) * 0.5 + 0.5;
}

int2 CfScreenPixel(float2 tc)
{
    return clamp((int2)floor(tc * _ScreenSize.xy), int2(0, 0), (int2)_ScreenSize.xy - 1);
}

// texture(tex, tc) of a screen-sized texture: nearest (depth, shadow)
float4 CfLoadScreen(Texture2D tex, float2 tc)
{
    return tex.Load(int3(CfScreenPixel(tc), 0));
}

// texture(tex, tc) of a screen-sized texture: bilinear, clamped to the viewport (GL's linear filtering of
// Firestorm's screen copies)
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

// The eye-space z (negative in front of the camera) of a depth buffer value (the renderer's depth convention);
// Firestorm: getPositionWithNDC(vec3(tc * 2 - 1, depth * 2 - 1)).z
float CfEyeZ(float deviceDepth)
{
    return -LinearEyeDepth(deviceDepth, _ZBufferParams);
}

// ---------------------------------------------------------------------------------------------------------------
// waterFogF.glsl
// ---------------------------------------------------------------------------------------------------------------

float4 waterPlane;          // agent space (as the Haze Shader's); eye space below via CfWaterPlane()
float4 waterFogColor;
float  waterFogDensity;
float  waterFogKS;

// Firestorm binds waterPlane in eye space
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

// ---------------------------------------------------------------------------------------------------------------
// waterV.glsl (both water programs)
// ---------------------------------------------------------------------------------------------------------------

float2 waveDir1;
float2 waveDir2;
float  time;
float3 eyeVec;          // agent space: the camera's origin
float  waterHeight;     // camera height - water height
float3 lightDir;        // agent space

struct CfWaterVertex
{
    float3 position : POSITION;     // the water mesh (cf_sky_frame.water), agent space
};

struct CfWaterVaryings
{
    float4 positionCS     : SV_POSITION;    // refCoord.xyz: CfScreenTc() of the fragment gives refCoord.xy/refCoord.z*0.5+0.5
    float4 refCoord       : TEXCOORD0;      // .w only (bigWave.x)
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

    // libcrystalfrost: max(): a vertex right below the camera would divide by zero
    float d = max(length(oEyeVec.xy), 1e-6);
    float ld = min(d, 2560.0);

    pos.xy = eyeVec.xy + oEyeVec.xy/d*ld;
    output.view.xyz = oEyeVec;

    // (d = clamp(ld/1536.0-0.5, 0.0, 1.0); d *= d; feeds only the removed SL-11589 horizon line)

    // oPosition = modelview_projection_matrix * vec4(position, 1.0): the renderer's projection of the eye position
    oPosition = mul(UNITY_MATRIX_P, float4(output.vary_position, 1.0));

    // refCoord.xyz = oPosition.xyz + vec3(0,0,0.2): Firestorm's screen coordinate refCoord.xy/refCoord.z*0.5+0.5 is
    // the fragment's own (the 0.2 makes GL's clip z its w), so the fragment uses CfScreenTc(positionCS) instead

    //get wave position parameter (create sweeping horizontal waves)
    float3 v = pos.xyz;
    v.x += (cos(v.x*0.08/*+time*0.01*/)+sin(v.y*0.02))*6.0;

    // CF-CUT: "push position for further horizon effect" and calcAtmospherics(pos): they only feed the vertex
    // atmospherics varyings, which the class3 water fragment programs do not read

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

// ---------------------------------------------------------------------------------------------------------------
// reflectionProbeF.glsl sampleReflectionProbesWater()
// ---------------------------------------------------------------------------------------------------------------
//
// Firestorm: the manual reflection probes around pos plus probe 0 (the void probe, which holds the sky), the
// radiance mip (1 - glossiness) * max_probe_lod in the reflected direction, SSR over it (SSR, glossiness >= 0.9),
// then the hero probe (mirrors). Here: the sky cube _CFWaterSkyCube stands in for the probes' radiance (the
// renderer has no radiance cube array; gap: manual probes and hero probes are not reflected, and the cube's mips
// are whatever the renderer gives them rather than Firestorm's GGX-filtered radiance), SSR as Firestorm.

#if defined(CF_WATER_REFLECTIONS)

TEXTURECUBE(_CFWaterSkyCube);   // the sky's radiance (linear), Unity world axes, with mips
float max_probe_lod;            // Firestorm's radiance mip count - 1 (LLReflectionMapManager::mMaxProbeLOD)

#if defined(SSR)
#include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostScreenSpaceReflections.hlsl"
#endif

void sampleReflectionProbesWater(inout float3 ambenv, inout float3 glossenv,
        float2 tc, float3 pos, float3 norm, float glossiness, float3 amblit)
{
    // doProbeSample()
    float reflection_lods = max_probe_lod;

    float3 refnormpersp = reflect(pos.xyz, norm.xyz);

    // CF-CUT: sampleProbeAmbient(): the water programs do not use the irradiance (ambenv)
    ambenv = amblit;

    float lod = (1.0-glossiness)*reflection_lods;
    // sampleProbes(pos, normalize(refnormpersp), lod): env_mat * dir, as a lookup into a cube in Unity's axes
    float3 dir = CfEyeToAgentDir(normalize(refnormpersp));
    glossenv = SAMPLE_TEXTURECUBE_LOD(_CFWaterSkyCube, cf_trilinear_clamp_sampler, dir.xzy, lod).rgb;

#if defined(SSR)
    // (cube_snapshot: the renderer draws water only for its world camera)
    if (glossiness >= 0.9)
    {
        float4 ssr = float4(0, 0, 0, 0);
        // transparent == false
        tapScreenSpaceReflection(1, tc, pos, norm, ssr, glossiness);

        glossenv = lerp(glossenv, ssr.rgb, ssr.a);
    }
#endif

    // CF-CUT: tapHeroProbe() (mirrors)
}

#endif // CF_WATER_REFLECTIONS

#endif // FIRESTORM_WATER_INCLUDED
