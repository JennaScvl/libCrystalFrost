// HLSL port of Firestorm's haze pass: class3/deferred/hazeF.glsl, as LLPipeline::doAtmospherics() draws it over
// everything opaque after lighting (blend: color One, SrcAlpha; alpha Zero, SrcAlpha). The renderer runs it as a
// full-screen custom pass before transparent geometry.
//
// Renderer interface: _FsEyeToAgent maps eye space (the camera's view space) to the library's agent space (SL axes,
// metres); sun_dir, moon_dir and waterPlane are recorded in agent space (Firestorm transforms them to eye space
// before binding: bindDeferredShader(), LLSettingsVOWater::applySpecial()).
//
// This file is derived from the Firestorm viewer's shaders and is licensed under the GNU Lesser General Public
// License, version 2.1 (LICENSE.txt).
Shader "Hidden/Firestorm/Haze"
{
    SubShader
    {
        Tags { "FirestormProgram" = "Haze Shader" }

        Pass
        {
            Name "Haze"
            Cull Off
            ZWrite Off
            ZTest Always
            Blend One SrcAlpha, Zero SrcAlpha

            HLSLPROGRAM
            #pragma target 4.5
            #pragma vertex Vert
            #pragma fragment frag

            #include "Packages/com.unity.render-pipelines.high-definition/Runtime/RenderPipeline/RenderPass/CustomPass/CustomPassCommon.hlsl"
            #include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostCommon.hlsl"
            #include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostAtmospherics.hlsl"

            float4x4 _FsEyeToAgent;

            // Inputs
            float3 sun_dir;
            float3 moon_dir;

            float4 waterPlane;

            float sky_hdr_scale;

            float3 AgentToEye(float3 v)
            {
                // the inverse of _FsEyeToAgent's rotation: its transpose
                return mul(v, (float3x3)_FsEyeToAgent);
            }

            float4 frag(Varyings varyings) : SV_Target
            {
                UNITY_SETUP_STEREO_EYE_INDEX_POST_VERTEX(varyings);

                float depth = LoadCameraDepth(varyings.positionCS.xy);
                if (depth == UNITY_RAW_FAR_CLIP_VALUE)
                {
                    //should only be true of sky, clouds, sun/moon, and stars
                    discard;
                }
                PositionInputs posInput = GetPositionInput(varyings.positionCS.xy, _ScreenSize.zw, depth, UNITY_MATRIX_I_VP, UNITY_MATRIX_V);
                float3 pos = mul(UNITY_MATRIX_V, float4(posInput.positionWS, 1.0)).xyz;     // eye space

                float3 light_dir = (sun_up_factor == 1) ? AgentToEye(sun_dir) : AgentToEye(moon_dir);
                // the water plane in eye space: a point p is above it when dot(agent(p), n) + w > 0
                float4 water_plane = mul(transpose(_FsEyeToAgent), waterPlane);

                float3 color = 0;

                float3 sunlit;
                float3 amblit;
                float3 additive;
                float3 atten;

                calcAtmosphericVarsLinear(pos.xyz, float3(0, 0, 1), light_dir, sunlit, amblit, additive, atten);

                // mask off atmospherics below water (when camera is under water)
                bool do_atmospherics = false;

                if (dot(float3(0, 0, 0), water_plane.xyz) + water_plane.w > 0.0 ||
                    dot(pos.xyz, water_plane.xyz) + water_plane.w > 0.0)
                {
                    do_atmospherics = true;
                }

                float alpha = 0.0;

                if (do_atmospherics)
                {
                    alpha = atten.r;
                    color = srgb_to_linear(additive*2.0);
                    color *= sky_hdr_scale;
                }
                else
                {
                    color = float3(0,0,0);
                    alpha = 1.0;
                }

                return max(float4(color.rgb, alpha), 0); //output linear since local lights will be added to this shader results
            }
            ENDHLSL
        }
    }
}
