// This file is derived from the Firestorm viewer's shaders and is licensed under the GNU Lesser General Public
// License, version 2.1 (LICENSE.txt).
Shader "Hidden/Firestorm/SunDisc"
{
    SubShader
    {
        Tags { "FirestormProgram" = "Deferred Windlight Sun Program" }

        Pass
        {
            Cull Off
            ZWrite On
            ZTest Always
            Blend SrcAlpha OneMinusSrcAlpha

            HLSLPROGRAM
            #pragma target 4.5
            #pragma vertex vert
            #pragma fragment frag

            #include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostCommon.hlsl"

            Texture2D diffuseMap;
            Texture2D altDiffuseMap;
            float blend_factor; // interp factor between sunDisc A/B

            struct Varyings
            {
                float4 positionCS     : SV_POSITION;
                float2 vary_texcoord0 : TEXCOORD0;
                float  sun_fade       : TEXCOORD1;
            };

            Varyings vert(CfSkyVertex input)
            {
                Varyings output;
                //transform vertex
                float3 offset = float3(0, 0, 50);
                float3 vert = input.position.xyz - offset;
                output.sun_fade = smoothstep(0.3, 1.0, (input.position.z + 50) / 512.0f);
                output.positionCS = CfSkyPosition(vert, 1.0);
                output.vary_texcoord0 = input.texcoord0;
                return output;
            }

            float4 frag(Varyings input) : SV_Target
            {
                float4 sunDiscA = diffuseMap.Sample(cf_trilinear_clamp_sampler, input.vary_texcoord0.xy);
                float4 sunDiscB = altDiffuseMap.Sample(cf_trilinear_clamp_sampler, input.vary_texcoord0.xy);
                float4 c     = lerp(sunDiscA, sunDiscB, blend_factor);

                // SL-9806 stars poke through
                //c.a *= sun_fade;

                return c;
            }
            ENDHLSL
        }
    }
}
