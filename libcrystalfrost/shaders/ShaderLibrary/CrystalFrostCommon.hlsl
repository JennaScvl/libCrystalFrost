// This file is derived from the Firestorm viewer's shaders (indra/newview/app_settings/shaders) and is licensed
// under the GNU Lesser General Public License, version 2.1 (LICENSE.txt).
#ifndef FIRESTORM_COMMON_INCLUDED
#define FIRESTORM_COMMON_INCLUDED

#include "Packages/com.unity.render-pipelines.core/ShaderLibrary/Common.hlsl"


float4x4 modelview_projection_matrix;

SamplerState cf_trilinear_repeat_sampler;
SamplerState cf_trilinear_clamp_sampler;

struct CfSkyVertex
{
    float3 position  : POSITION;
    float2 texcoord0 : TEXCOORD0;
    float4 color     : COLOR;
};

float CfSkyDepth(float layer)
{
    return UNITY_RAW_FAR_CLIP_VALUE + (UNITY_NEAR_CLIP_VALUE - UNITY_RAW_FAR_CLIP_VALUE) * (layer * 1.0e-5);
}

float4 CfSkyPosition(float3 position, float layer)
{
    float4 pos = mul(modelview_projection_matrix, float4(position, 1.0));
    pos.z = CfSkyDepth(layer) * pos.w;
    return pos;
}


float cf_mod(float x, float y)
{
    return x - y * floor(x / y);
}

float3 srgb_to_linear(float3 cs)
{
    float3 low_range = cs / 12.92;
    float3 high_range = pow((cs + 0.055) / 1.055, 2.4);
    bool3 lte = cs <= 0.04045;
    return lte ? low_range : high_range;
}

float3 linear_to_srgb(float3 cl)
{
    cl = clamp(cl, 0, 1);
    float3 low_range  = cl * 12.92;
    float3 high_range = 1.055 * pow(cl, 0.41666) - 0.055;
    bool3 lt = cl < 0.0031308;
    return lt ? low_range : high_range;
}

float3 clampHDRRange(float3 color)
{
    // Why do this?
    // There are situations where the color range will go to something insane - potentially producing infs and NaNs even.
    // This is a safety measure to prevent that.
    // As to the specific number there - allegedly some HDR displays expect values to be in the 0-11.2 range. Citation needed.
    // -Geenz 2025-03-05
    color = lerp(color, float3(1, 1, 1), (float3)isinf(color));
    color = lerp(color, float3(0, 0, 0), (float3)isnan(color));
    return clamp(color, 0.0, 11.2);
}

#endif
