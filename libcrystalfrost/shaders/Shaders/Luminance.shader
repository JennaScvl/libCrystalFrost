// This file is derived from the Firestorm viewer's shaders and is licensed under the GNU Lesser General Public
// License, version 2.1 (LICENSE.txt).
Shader "Hidden/Firestorm/Luminance"
{
    SubShader
    {
        Tags { "FirestormProgram" = "Luminance" }

        Pass
        {
            Name "Luminance"
            Cull Off
            ZWrite Off
            ZTest Always
            Blend Off

            HLSLPROGRAM
            #pragma target 4.5
            #pragma vertex Vert
            #pragma fragment frag

            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/RenderPipeline/RenderPass/CustomPass/CustomPassCommon.hlsl"
            #include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostCommon.hlsl"

            float4 _FsTargetSize;
            float4 _FsSourceSize;
            float diffuse_luminance_scale;

            float lum(float3 col)
            {
                float3 l = float3(0.2126, 0.7152, 0.0722);
                return dot(l, col);
            }

            float4 frag(Varyings varyings) : SV_Target
            {
                float2 vary_fragcoord = varyings.positionCS.xy / _FsTargetSize.xy;
                vary_fragcoord.y = 1.0 - vary_fragcoord.y;

                float2 tc = vary_fragcoord*0.6+0.2;
                tc.y -= 0.1; // HACK - nudge exposure sample down a little bit to favor ground over sky

                uint2 pixel = uint2(tc.x * _FsSourceSize.x, (1.0 - tc.y) * _FsSourceSize.y);
                float3 c = CustomPassLoadCameraColor(pixel, 0).rgb;

                if (CustomPassLoadCameraDepth(pixel) != UNITY_RAW_FAR_CLIP_VALUE)
                {
                    // Apply the diffuse luminance scale to objects but not the sky
                    // Prevents underexposing when looking at bright environments
                    // while still allowing for realistically bright skies.
                    c *= diffuse_luminance_scale;
                }

                float L = lum(c);
                return max(L, 0.0);
            }
            ENDHLSL
        }
    }
}
