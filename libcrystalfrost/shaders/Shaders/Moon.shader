// This file is derived from the Firestorm viewer's shaders and is licensed under the GNU Lesser General Public
// License, version 2.1 (LICENSE.txt).
Shader "Hidden/Firestorm/Moon"
{
    SubShader
    {
        Tags { "FirestormProgram" = "Deferred Windlight Moon Program" }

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

            float4 color;
            float3 moon_dir;
            float  moon_brightness;
            Texture2D diffuseMap;

            struct Varyings
            {
                float4 positionCS     : SV_POSITION;
                float2 vary_texcoord0 : TEXCOORD0;
            };

            Varyings vert(CfSkyVertex input)
            {
                Varyings output;
                //transform vertex
                // SL-19283 - finagle the moon position to be between clouds and stars.
                output.positionCS = CfSkyPosition(input.position.xyz, 2.0);
                output.vary_texcoord0 = input.texcoord0;
                return output;
            }

            float4 frag(Varyings input) : SV_Target
            {
                // Restore Pre-EEP alpha fade moon near horizon
                float fade = 1.0;
                if( moon_dir.z > 0 )
                    fade = clamp( moon_dir.z*moon_dir.z*4.0, 0.0, 1.0 );

                float4 c      = diffuseMap.Sample(cf_trilinear_clamp_sampler, input.vary_texcoord0.xy);

                // Moon texture has transparent pixels <0x55,0x55,0x55,0x00>
                if (c.a <= 2./255.) // 0.00784
                {
                    discard;
                }

                c.rgb *= moon_brightness;
                c.a   *= fade;

                return float4(c.rgb, c.a);
            }
            ENDHLSL
        }
    }
}
