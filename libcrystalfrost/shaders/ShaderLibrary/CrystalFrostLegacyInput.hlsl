// The LegacyLit shader's inputs (Shaders/LegacyLit.shader): the renderer's per-face values and textures.
//
// Per-face values arrive as per-instance properties (BatchRendererGroup, DOTS instancing) or as the material's / a
// MaterialPropertyBlock's (attachments), all linear:
//   _CFColor          face colour (rgb) and alpha; batched draws: a = 1 when the vertex alpha is alpha, else 0
//   _CFEmissive       glow (the renderer's glow mask reads it; unused here)
//   _CFSpecular       specular colour (rgb), environment intensity (a)
//   _CFGlossiness     glossiness 0..1
//   _CFAlphaCutoff    cutout / discard threshold
//   _CFEmissiveMask   1: the diffuse map's alpha mixes the face toward unlit (the EMISSIVE alpha mode)
//   _CFUVDiffuse, _CFUVNormal, _CFUVSpecular   2x2 texture transforms
//   _CFUVOffset0 (diffuse.xy, normal.zw), _CFUVOffset1 (specular.xy)
// Per material (fixed for its life):
//   _CFBatched        1: Firestorm's merged geometry (vertex colour, normal map UV1, specular map UV2, UV3)
//   _CFIndexed        1: texture batching, UV3.x = index / 255 into _CFDiffuseMap, _CFDiffuseMap1.._CFDiffuseMap15
//   _CFNormalMapOn, _CFSpecularMapOn   1: the face has that map
// Textures: _CFDiffuseMap (sRGB), _CFNormalMap (linear; alpha scales glossiness), _CFSpecularMap (sRGB; alpha scales
// environment intensity).
//
// Ray tracing hit shaders cannot see BatchRendererGroup data: they read the values from the renderer's instance
// buffer (_CFRTInstances, by InstanceID(), each property at _CFRTOffset<name>); instances from 0x80000000 up are not
// batch slots and keep the material's values. _CFRTSimplified = 1: rays see the diffuse texture and colour only.
//
// Part of the Crystal Frost shader library; licensed under the GNU Lesser General Public License, version 2.1
// (LICENSE.txt).

#ifndef CRYSTALFROST_LEGACY_INPUT_INCLUDED
#define CRYSTALFROST_LEGACY_INPUT_INCLUDED

TEXTURE2D(_CFDiffuseMap);
SAMPLER(sampler_CFDiffuseMap);
TEXTURE2D(_CFNormalMap);
SAMPLER(sampler_CFNormalMap);
TEXTURE2D(_CFSpecularMap);
SAMPLER(sampler_CFSpecularMap);
TEXTURE2D(_CFDiffuseMap1);  TEXTURE2D(_CFDiffuseMap2);  TEXTURE2D(_CFDiffuseMap3);  TEXTURE2D(_CFDiffuseMap4);
TEXTURE2D(_CFDiffuseMap5);  TEXTURE2D(_CFDiffuseMap6);  TEXTURE2D(_CFDiffuseMap7);  TEXTURE2D(_CFDiffuseMap8);
TEXTURE2D(_CFDiffuseMap9);  TEXTURE2D(_CFDiffuseMap10); TEXTURE2D(_CFDiffuseMap11); TEXTURE2D(_CFDiffuseMap12);
TEXTURE2D(_CFDiffuseMap13); TEXTURE2D(_CFDiffuseMap14); TEXTURE2D(_CFDiffuseMap15);

CBUFFER_START(UnityPerMaterial)
    float4 _CFColor;
    float4 _CFEmissive;
    float4 _CFSpecular;
    float4 _CFUVDiffuse;
    float4 _CFUVNormal;
    float4 _CFUVSpecular;
    float4 _CFUVOffset0;
    float4 _CFUVOffset1;
    float  _CFGlossiness;
    float  _CFAlphaCutoff;
    float  _CFEmissiveMask;
    float  _CFBatched;
    float  _CFIndexed;
    float  _CFNormalMapOn;
    float  _CFSpecularMapOn;

    // HDRP's material values its shader passes read
    float  _AlphaCutoff;
    float  _BlendMode;
    float  _EnableBlendModePreserveSpecularLighting;
    float  _RayTracing;
CBUFFER_END

// Fed by the editor for scene selection (outside UnityPerMaterial for the SRP batcher)
int _ObjectId;
int _PassValue;
float4 _SelectionID;

#if defined(UNITY_DOTS_INSTANCING_ENABLED)
UNITY_DOTS_INSTANCING_START(MaterialPropertyMetadata)
    UNITY_DOTS_INSTANCED_PROP(float4, _CFColor)
    UNITY_DOTS_INSTANCED_PROP(float4, _CFEmissive)
    UNITY_DOTS_INSTANCED_PROP(float4, _CFSpecular)
    UNITY_DOTS_INSTANCED_PROP(float4, _CFUVDiffuse)
    UNITY_DOTS_INSTANCED_PROP(float4, _CFUVNormal)
    UNITY_DOTS_INSTANCED_PROP(float4, _CFUVSpecular)
    UNITY_DOTS_INSTANCED_PROP(float4, _CFUVOffset0)
    UNITY_DOTS_INSTANCED_PROP(float4, _CFUVOffset1)
    UNITY_DOTS_INSTANCED_PROP(float , _CFGlossiness)
    UNITY_DOTS_INSTANCED_PROP(float , _CFAlphaCutoff)
    UNITY_DOTS_INSTANCED_PROP(float , _CFEmissiveMask)
UNITY_DOTS_INSTANCING_END(MaterialPropertyMetadata)
#endif

#if defined(SHADER_STAGE_RAY_TRACING)

ByteAddressBuffer _CFRTInstances;
float _CFRTSimplified;
uint _CFRTOffset_CFColor;
uint _CFRTOffset_CFEmissive;
uint _CFRTOffset_CFSpecular;
uint _CFRTOffset_CFUVDiffuse;
uint _CFRTOffset_CFUVNormal;
uint _CFRTOffset_CFUVSpecular;
uint _CFRTOffset_CFUVOffset0;
uint _CFRTOffset_CFUVOffset1;
uint _CFRTOffset_CFGlossiness;
uint _CFRTOffset_CFAlphaCutoff;
uint _CFRTOffset_CFEmissiveMask;

#define CF_LEGACY_RT_NON_SLOT_ID 0x80000000u

float4 CfLegacyRTLoad(uint offset, float4 materialValue)
{
    uint id = InstanceID();
    return id < CF_LEGACY_RT_NON_SLOT_ID ? asfloat(_CFRTInstances.Load4(offset + id * 16u)) : materialValue;
}

float CfLegacyRTLoad(uint offset, float materialValue)
{
    uint id = InstanceID();
    return id < CF_LEGACY_RT_NON_SLOT_ID ? asfloat(_CFRTInstances.Load(offset + id * 4u)) : materialValue;
}

// CF_LEGACY_PROP(float4, _CFColor) -> CfLegacyRTLoad(_CFRTOffset_CFColor, _CFColor)
#define CF_LEGACY_PROP(type, name) CfLegacyRTLoad(_CFRTOffset##name, name)

bool CfLegacySimplified()
{
    return _CFRTSimplified > 0.5;
}

// Hit shaders have no derivatives: the top mip
#define CF_LEGACY_SAMPLE(tex, smp, uv) SAMPLE_TEXTURE2D_LOD(tex, smp, uv, 0)

#else

#if defined(UNITY_DOTS_INSTANCING_ENABLED)
#define CF_LEGACY_PROP(type, name) UNITY_ACCESS_DOTS_INSTANCED_PROP_WITH_DEFAULT(type, name)
#else
#define CF_LEGACY_PROP(type, name) name
#endif

bool CfLegacySimplified()
{
    return false;
}

#define CF_LEGACY_SAMPLE(tex, smp, uv) SAMPLE_TEXTURE2D(tex, smp, uv)

#endif

#endif // CRYSTALFROST_LEGACY_INPUT_INCLUDED
