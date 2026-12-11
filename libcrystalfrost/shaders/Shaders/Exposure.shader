// HLSL port of Firestorm's dynamic exposure: class1/deferred/exposureF.glsl (USE_LAST_EXPOSURE, the "Exposure"
// program LLPipeline::generateExposure() uses), into a 1x1 target.
//
// Renderer interface: _FsLuminance (the mipmapped luminance target; emissiveRect), _FsLastExposure (last frame's
// exposure; exposureMap). dt is the renderer's frame time.
//
// This file is derived from the Firestorm viewer's shaders and is licensed under the GNU Lesser General Public
// License, version 2.1 (LICENSE.txt).
Shader "Hidden/Firestorm/Exposure"
{
    SubShader
    {
        Tags { "FirestormProgram" = "Exposure" }

        Pass
        {
            Name "Exposure"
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

            Texture2D _FsLuminance;
            Texture2D _FsLastExposure;

            float dt;
            float2 noiseVec;

            float4 dynamic_exposure_params;
            float4 dynamic_exposure_params2;

            float lum(float3 col)
            {
                float3 l = float3(0.2126, 0.7152, 0.0722);
                return dot(l, col);
            }

            float4 frag(Varyings varyings) : SV_Target
            {
                float2 tc = float2(0.5,0.5);

                float L = _FsLuminance.SampleLevel(cf_trilinear_clamp_sampler, tc, 8).r;
                float max_L = dynamic_exposure_params.x;
                L = clamp(L, 0.0, max_L);
                L /= max_L;
                L = pow(L, 2.0);
                float s = lerp(dynamic_exposure_params.z, dynamic_exposure_params.y, L);

                float prev = _FsLastExposure.SampleLevel(cf_trilinear_clamp_sampler, float2(0.5,0.5), 0).r;

                float speed = -log(dynamic_exposure_params.w) / dynamic_exposure_params2.w;
                s = lerp(prev, s, 1 - exp(-speed * dt));

                return max(float4(s, s, s, dt), 0.0);
            }
            ENDHLSL
        }
    }
}
