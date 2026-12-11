// HLSL port of what Firestorm's deferred lighting does to sky pixels: class3/deferred/softenLightF.glsl, its
// GBUFFER_FLAG_SKIP_ATMOS branch and final scale. Input: the sky's emissive target (_FsSkyEmissive). Pass 0 for
// the sky cubemap (every pixel), pass 1 for the camera (pixels at the far plane only).
//
// This file is derived from the Firestorm viewer's shaders and is licensed under the GNU Lesser General Public
// License, version 2.1 (LICENSE.txt).
Shader "Hidden/Firestorm/SkyComposite"
{
    HLSLINCLUDE
    #include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostCommon.hlsl"

    Texture2D _FsSkyEmissive;
    SamplerState cf_point_clamp_sampler;

    // the deferred lighting program's environment uniforms
    float sky_hdr_scale;
    float classic_mode;

    struct Attributes
    {
        uint vertexID : SV_VertexID;
    };

    struct Varyings
    {
        float4 positionCS : SV_POSITION;
        float2 uv         : TEXCOORD0;
    };

    Varyings vert(Attributes input)
    {
        Varyings output;
        output.positionCS = GetFullScreenTriangleVertexPosition(input.vertexID, UNITY_RAW_FAR_CLIP_VALUE);
        output.uv = GetFullScreenTriangleTexCoord(input.vertexID);
        return output;
    }

    float4 frag(Varyings input) : SV_Target
    {
        float3 colorEmissive = _FsSkyEmissive.Sample(cf_point_clamp_sampler, input.uv).rgb;

        //should only be true of WL sky, port over base color value and scale for fake HDR
        float3 color = colorEmissive.rgb;
        color = srgb_to_linear(color);
        color *= sky_hdr_scale;

        //color.r = classic_mode > 0 ? 1.0 : 0.0;
        float final_scale = 1;
        if (classic_mode > 0)
            final_scale = 1.1;

        return float4(clampHDRRange(color.rgb * final_scale), 1.0); //output linear since local lights will be added to this shader results
    }
    ENDHLSL

    SubShader
    {
        Tags { "FirestormProgram" = "Deferred Soften Shader" }

        Pass
        {
            Name "Cubemap"
            Cull Off ZWrite Off ZTest Always Blend Off
            HLSLPROGRAM
            #pragma target 4.5
            #pragma vertex vert
            #pragma fragment frag
            ENDHLSL
        }

        Pass
        {
            Name "Camera"
            Cull Off ZWrite Off ZTest LEqual Blend Off
            HLSLPROGRAM
            #pragma target 4.5
            #pragma vertex vert
            #pragma fragment frag
            ENDHLSL
        }
    }
}
