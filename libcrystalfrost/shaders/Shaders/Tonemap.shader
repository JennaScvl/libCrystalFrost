// HLSL port of Firestorm's tonemap: class1/deferred/postDeferredTonemap.glsl with tonemapUtilF.glsl's toneMap(), as
// LLPipeline::tonemap() runs it. The recorded flags pick Firestorm's program variants: cf_no_post (NO_POST) and
// cf_legacy_gamma (LEGACY_GAMMA, which Firestorm applies in its gamma-correct or CAS pass).
//
// Renderer interface: _FsSceneColor (a copy of the lit frame; diffuseRect), _FsExposure (the 1x1 dynamic
// exposure; exposureMap). The output is linear, clamped to [0, 1]: the renderer converts it for the display as
// Firestorm's linear_to_srgb() does (the legacy gamma variant converts to sRGB and back around legacyGamma()).
// CF-CUT: Firestorm's CAS sharpening.
//
// This file is derived from the Firestorm viewer's shaders and is licensed under the GNU Lesser General Public
// License, version 2.1 (LICENSE.txt).
Shader "Hidden/Firestorm/Tonemap"
{
    SubShader
    {
        Tags { "FirestormProgram" = "Deferred Tonemap Post Process" }

        Pass
        {
            Name "Tonemap"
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

            Texture2D _FsSceneColor;
            Texture2D _FsExposure;

            float gamma;
            float exposure;
            float tonemap_mix;
            float tonemap_type;
            float cf_no_post;
            float cf_legacy_gamma;

            //===============================================================
            // tone mapping taken from Khronos sample implementation
            //===============================================================

            // sRGB => XYZ => D65_2_D60 => AP1 => RRT_SAT (GLSL mat3 constructor: column-major)
            static const float3x3 ACESInputMat = transpose(float3x3
            (
                0.59719, 0.07600, 0.02840,
                0.35458, 0.90834, 0.13383,
                0.04823, 0.01566, 0.83777
            ));

            // ODT_SAT => XYZ => D60_2_D65 => sRGB
            static const float3x3 ACESOutputMat = transpose(float3x3
            (
                1.60475, -0.10208, -0.00327,
                -0.53108,  1.10813, -0.07276,
                -0.07367, -0.00605,  1.07602
            ));

            // ACES filmic tone map approximation
            // see https://github.com/TheRealMJP/BakingLab/blob/master/BakingLab/ACES.hlsl
            float3 RRTAndODTFit(float3 color)
            {
                float3 a = color * (color + 0.0245786) - 0.000090537;
                float3 b = color * (0.983729 * color + 0.4329510) + 0.238081;
                return a / b;
            }

            // tone mapping
            float3 toneMapACES_Hill(float3 color)
            {
                color = mul(ACESInputMat, color);

                // Apply RRT and ODT
                color = RRTAndODTFit(color);

                color = mul(ACESOutputMat, color);

                // Clamp to [0, 1]
                color = clamp(color, 0.0, 1.0);

                return color;
            }

            // Khronos Neutral tonemapping
            // https://github.com/KhronosGroup/ToneMapping/tree/main
            // Input color is non-negative and resides in the Linear Rec. 709 color space.
            // Output color is also Linear Rec. 709, but in the [0, 1] range.
            float3 PBRNeutralToneMapping( float3 color )
            {
              const float startCompression = 0.8 - 0.04;
              const float desaturation = 0.15;

              float x = min(color.r, min(color.g, color.b));
              float offset = x < 0.08 ? x - 6.25 * x * x : 0.04;
              color -= offset;

              float peak = max(color.r, max(color.g, color.b));
              if (peak < startCompression) return color;

              const float d = 1. - startCompression;
              float newPeak = 1. - d * d / (peak + d - startCompression);
              color *= newPeak / peak;

              float g = 1. - 1. / (desaturation * (peak - newPeak) + 1.);
              return lerp(color, newPeak * float3(1, 1, 1), g);
            }

            float3 toneMap(float3 color)
            {
                if (cf_no_post < 0.5)
                {
                    float3 linear_input_color = color;

                    float exp_scale = _FsExposure.Load(int3(0, 0, 0)).r;
                    float final_exposure = exposure * exp_scale;
                    float3 exposed_color = color * final_exposure;

                    float3 tonemapped_color = exposed_color;
                    switch((int)tonemap_type)
                    {
                    case 0:
                        tonemapped_color = PBRNeutralToneMapping(exposed_color);
                        break;
                    case 1:
                        tonemapped_color = toneMapACES_Hill(exposed_color);
                        break;
                    }

                    float3 exposed_linear_input = linear_input_color * final_exposure;
                    color = lerp(exposed_linear_input, tonemapped_color, tonemap_mix);

                    color = clamp(color, 0.0, 1.0);
                }
                else
                {
                    color *= exposure * _FsExposure.Load(int3(0, 0, 0)).r;
                    color = clamp(color, 0.0, 1.0);
                }

                return color;
            }

            float3 legacyGamma(float3 color)
            {
                float3 c = 1. - clamp(color, 0., 1.);
                c = 1. - pow(c, gamma); // s/b inverted already CPU-side

                return c;
            }

            float4 frag(Varyings varyings) : SV_Target
            {
                //this is the one of the rare spots where diffuseRect contains linear color values (not sRGB)
                float4 diff = _FsSceneColor.Load(int3(varyings.positionCS.xy, 0));

                diff.rgb = toneMap(diff.rgb);

                if (cf_legacy_gamma > 0.5)
                {
                    // GAMMA_CORRECT + LEGACY_GAMMA, then back to linear: the renderer encodes for the display
                    diff.rgb = linear_to_srgb(diff.rgb);
                    diff.rgb = legacyGamma(diff.rgb);
                    diff.rgb = srgb_to_linear(clamp(diff.rgb, 0.0, 1.0));
                }

                diff.rgb = clamp(diff.rgb, 0.0, 1.0); // We should always be 0-1 past this point

                return float4(diff.rgb, 1.0);
            }
            ENDHLSL
        }
    }
}
