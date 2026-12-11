// HLSL port of Firestorm's luminance sample: class1/deferred/luminanceF.glsl, as LLPipeline::generateLuminance()
// draws it into its 256x256 luminance map (then mipmapped). The renderer runs it as a custom pass after post
// processing, into its own 256x256 R16F target.
//
// Renderer interface: _FsTargetSize (the luminance target's size), _FsSourceSize (the camera's size in pixels).
// The camera colour and depth come from the custom pass (CustomPassLoadCameraColor / CustomPassLoadCameraDepth).
// CF-CUT: emissiveRect (Firestorm's glow buffer) is not added; the renderer's bloom is already in the colour.
//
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
                // vary_fragcoord: this target's texture coordinate, GL orientation (v up)
                float2 vary_fragcoord = varyings.positionCS.xy / _FsTargetSize.xy;
                vary_fragcoord.y = 1.0 - vary_fragcoord.y;

                float2 tc = vary_fragcoord*0.6+0.2;
                tc.y -= 0.1; // HACK - nudge exposure sample down a little bit to favor ground over sky

                // the source pixel (point sampled, as Firestorm binds diffuseRect with TFO_POINT); rows run down
                uint2 pixel = uint2(tc.x * _FsSourceSize.x, (1.0 - tc.y) * _FsSourceSize.y);
                float3 c = CustomPassLoadCameraColor(pixel, 0).rgb;

                // the G-buffer flags HAS_HDRI / SKIP_ATMOS mark the sky: here, the far plane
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
