// HLSL port of Firestorm's water haze: "Water Haze Shader" = class3/deferred/waterHazeV.glsl + waterHazeF.glsl, as
// LLPipeline::doWaterHaze() draws it over everything opaque before the water surface (blend: color One, SrcAlpha;
// alpha Zero, SrcAlpha): the water fog of what lies below the water plane.
//
// Two passes, one per way Firestorm draws it (pick by the recorded above_water: -1 under water, 1 above):
//   pass 0 "UnderWater"  above_water < 0 (LLPipeline::sUnderWaterRender): a full-screen draw, no depth test
//                        (CoreUtils.DrawFullScreen: the vertex positions come from SV_VertexID)
//   pass 1 "AboveWater"  above_water > 0: the water mesh (cf_sky_frame.water, agent space, as Water.shader), depth
//                        test against the camera's depth buffer (bound as the depth target), no depth write, no
//                        culling; Firestorm also depth-tests by hand in the fragment program, kept here
//
// Renderer interface:
//   _FsEyeToAgent, HDRP's camera globals: ShaderLibrary/CrystalFrostWater.hlsl
//   HDRP's camera depth (LoadCameraDepth: _CameraDepthTexture, Firestorm's depthMap: the scene depth copy)
//   The "Water Haze Shader" draw's values by GLSL name: above_water, waterPlane (agent space, as the haze's),
//     waterFogColor, waterFogDensity, waterFogKS
//   exclusionTex (water exclusion surfaces): Firestorm's mWaterExclusionMask (R8, white = water, black = an exclusion
//     surface in front of the water there), built by the renderer as LLPipeline::doWaterExclusionMask does
//
// This file is derived from the Firestorm viewer's shaders and is licensed under the GNU Lesser General Public
// License, version 2.1 (LICENSE.txt).
Shader "Hidden/Firestorm/WaterHaze"
{
    HLSLINCLUDE
    #pragma target 4.5

    #include "Packages/com.unity.render-pipelines.high-definition/Runtime/RenderPipeline/RenderPass/CustomPass/CustomPassCommon.hlsl"
    #include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostCommon.hlsl"
    #include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostWater.hlsl"

    float above_water;

    Texture2D exclusionTex;

    // waterHazeV.glsl, above water: modelview_projection_matrix * position
    float4 VertPatch(CfWaterVertex input) : SV_POSITION
    {
        return mul(UNITY_MATRIX_P, float4(CfAgentToEyePos(input.position.xyz), 1.0));
    }

    // waterHazeF.glsl
    float4 FragWaterHaze(float4 positionCS)
    {
        float2 tc       = CfScreenTc(positionCS);
        float  depth    = LoadCameraDepth((uint2)positionCS.xy);
        float  mask     = CfSampleScreen(exclusionTex, tc.xy).r;

        if (above_water > 0)
        {
            // Just discard if we're in the exclusion mask.
            // The previous invisiprim hack we're replacing would also crank up water fog desntiy.
            // But doing that makes exclusion surfaces very slow as we'd need to render even more into the mask.
            // - Geenz 2025-02-06
            if (mask < 1)
            {
                discard;
            }

            // we want to depth test when the camera is above water, but some GPUs have a hard time
            // with depth testing against render targets that are bound for sampling in the same shader
            // so we do it manually here

            float cur_depth = positionCS.z;     // this fragment's depth, the renderer's depth convention
#if UNITY_REVERSED_Z
            if (cur_depth < depth)
#else
            if (cur_depth > depth)
#endif
            {
                discard;
            }
        }

        // getPositionWithDepth(tc, depth): the scene's eye-space position
        PositionInputs posInput = GetPositionInput(positionCS.xy, _ScreenSize.zw, depth, UNITY_MATRIX_I_VP, UNITY_MATRIX_V);
        float3 pos = mul(UNITY_MATRIX_V, float4(posInput.positionWS, 1.0)).xyz;

        float4 fogged = getWaterFogView(pos.xyz);
        fogged.a = max(pow(fogged.a, 1.7), 0);

        return max(fogged, float4(0, 0, 0, 0)); //output linear since local lights will be added to this shader's results
    }
    ENDHLSL

    SubShader
    {
        Tags { "FirestormProgram" = "Water Haze Shader" }

        Pass
        {
            Name "UnderWater"
            Cull Off
            ZWrite Off
            ZTest Always
            Blend One SrcAlpha, Zero SrcAlpha

            HLSLPROGRAM
            #pragma vertex Vert
            #pragma fragment frag

            float4 frag(Varyings varyings) : SV_Target
            {
                UNITY_SETUP_STEREO_EYE_INDEX_POST_VERTEX(varyings);
                return FragWaterHaze(varyings.positionCS);
            }
            ENDHLSL
        }

        Pass
        {
            Name "AboveWater"
            Cull Off
            ZWrite Off
            ZTest LEqual
            Blend One SrcAlpha, Zero SrcAlpha

            HLSLPROGRAM
            #pragma vertex VertPatch
            #pragma fragment frag

            float4 frag(float4 positionCS : SV_POSITION) : SV_Target
            {
                return FragWaterHaze(positionCS);
            }
            ENDHLSL
        }
    }
}
