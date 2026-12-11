// HLSL port of Firestorm's WindLight clouds: class1/deferred/cloudsV.glsl and cloudsF.glsl. Output: the G-buffer's
// emissive colour (HAS_EMISSIVE), alpha blended.
//
// This file is derived from the Firestorm viewer's shaders and is licensed under the GNU Lesser General Public
// License, version 2.1 (LICENSE.txt).
Shader "Hidden/Firestorm/WLCloud"
{
    SubShader
    {
        Tags { "FirestormProgram" = "Deferred Windlight Cloud Program" }

        Pass
        {
            // LLDrawPoolWLSky::renderSkyCloudsDeferred(): LLGLSPipelineBlendSkyBox (BT_ALPHA); in front of the sun,
            // moon and stars (README)
            Cull Off
            ZWrite Off
            ZTest Always
            Blend SrcAlpha OneMinusSrcAlpha

            HLSLPROGRAM
            #pragma target 4.5
            #pragma vertex vert
            #pragma fragment frag

            #include "Packages/com.crystalfrost.crystalfrost-shaders/ShaderLibrary/CrystalFrostCommon.hlsl"

            Texture2D cloud_noise_texture;
            Texture2D cloud_noise_texture_next;
            float  blend_factor;
            float3 cloud_pos_density1;
            float3 cloud_pos_density2;
            float  cloud_scale;
            float  cloud_variance;

            float3 camPosLocal;

            float3 lightnorm;
            float3 sunlight_color;
            float3 moonlight_color;
            float  sun_up_factor;
            float3 ambient_color;
            float3 blue_horizon;
            float3 blue_density;
            float  haze_horizon;
            float  haze_density;

            float  cloud_shadow;
            float  density_multiplier;
            float  max_y;

            float3 glow;
            float  sun_moon_glow_factor;

            float3 cloud_color;

            struct Varyings
            {
                float4 positionCS     : SV_POSITION;
                float3 pos            : TEXCOORD0;
                float2 vary_texcoord0 : TEXCOORD1;
                float2 vary_texcoord1 : TEXCOORD2;
                float2 vary_texcoord2 : TEXCOORD3;
                float2 vary_texcoord3 : TEXCOORD4;
            };

            // cloudsV.glsl
            Varyings vert(CfSkyVertex input)
            {
                Varyings output;
                // World / view / projection
                output.pos = input.position.xyz;
                output.positionCS = CfSkyPosition(input.position.xyz, 0.0);

                // Texture coords
                // SL-13084 EEP added support for custom cloud textures -- flip them horizontally to match the preview of Clouds > Cloud Scroll
                output.vary_texcoord0 = float2(-input.texcoord0.x, input.texcoord0.y);  // See: LLSettingsVOSky::applySpecial

                output.vary_texcoord0.xy -= 0.5;
                output.vary_texcoord0.xy /= cloud_scale;
                output.vary_texcoord0.xy += 0.5;

                output.vary_texcoord1 = output.vary_texcoord0;
                output.vary_texcoord1.x += lightnorm.x * 0.0125;
                output.vary_texcoord1.y += lightnorm.z * 0.0125;

                output.vary_texcoord2 = output.vary_texcoord0 * 16.;
                output.vary_texcoord3 = output.vary_texcoord1 * 16.;
                return output;
            }

            float4 cloudNoise(float2 uv)
            {
                float4 a = cloud_noise_texture.Sample(cf_trilinear_repeat_sampler, uv);
                float4 b = cloud_noise_texture_next.Sample(cf_trilinear_repeat_sampler, uv);
                float4 cloud_noise_sample = lerp(a, b, blend_factor);
                return cloud_noise_sample;
            }

            // cloudsF.glsl
            float4 frag(Varyings input) : SV_Target
            {
                if (cloud_scale < 0.001)
                {
                    discard;
                }

                // Set variables
                float2 uv1 = input.vary_texcoord0.xy;
                float2 uv2 = input.vary_texcoord1.xy;
                float2 uv3 = input.vary_texcoord2.xy;
                float2 uv4 = input.vary_texcoord3.xy;

                // Get relative position
                float3 rel_pos = input.pos.xyz - camPosLocal.xyz + float3(0, 50, 0);

                float altitude_blend_factor = clamp((rel_pos.y + 512.0) / max_y, 0.0, 1.0);

                // Set altitude
                if (rel_pos.y > 0)
                {
                    rel_pos *= (max_y / rel_pos.y);
                }
                if (rel_pos.y < 0)
                {
                    altitude_blend_factor = 0; // SL-11589 Fix clouds drooping below horizon
                    rel_pos *= (-32000. / rel_pos.y);
                }

                // Can normalize then
                float3 rel_pos_norm = normalize(rel_pos);
                float  rel_pos_len  = length(rel_pos);

                // Initialize temp variables
                float3 sunlight = sunlight_color;
                float3 light_atten;

                // Sunlight attenuation effect (hue and brightness) due to atmosphere
                // this is used later for sunlight modulation at various altitudes
                light_atten = (blue_density + haze_density * 0.25) * (density_multiplier * max_y);

                // Calculate relative weights
                float3 combined_haze = abs(blue_density) + abs(haze_density);
                float3 blue_weight   = blue_density / combined_haze;
                float3 haze_weight   = haze_density / combined_haze;

                // Compute sunlight from rel_pos & lightnorm (for long rays like sky)
                float off_axis = 1.0 / max(1e-6, max(0., rel_pos_norm.y) + lightnorm.y);
                sunlight *= exp(-light_atten * off_axis);

                // Distance
                float density_dist = rel_pos_len * density_multiplier;

                // Transparency (-> combined_haze)
                combined_haze = exp(-combined_haze * density_dist);

                // Compute haze glow
                float haze_glow = 1.0 - dot(rel_pos_norm, lightnorm.xyz);
                // haze_glow is 0 at the sun and increases away from sun
                haze_glow = max(haze_glow, .001);
                // Set a minimum "angle" (smaller glow.y allows tighter, brighter hotspot)
                haze_glow *= glow.x;
                // Higher glow.x gives dimmer glow (because next step is 1 / "angle")
                haze_glow = pow(haze_glow, glow.z);
                // glow.z should be negative, so we're doing a sort of (1 / "angle") function

                haze_glow *= sun_moon_glow_factor;

                // Add "minimum anti-solar illumination"
                // For sun, add to glow.  For moon, remove glow entirely. SL-13768
                haze_glow = (sun_moon_glow_factor < 1.0) ? 0.0 : (haze_glow + 0.25);

                // Increase ambient when there are more clouds
                float3 tmpAmbient = ambient_color;
                tmpAmbient += (1. - tmpAmbient) * cloud_shadow * 0.5;

                // Dim sunlight by cloud shadow percentage
                sunlight *= (1. - cloud_shadow);

                // Haze color below cloud
                float3 additiveColorBelowCloud =
                    (blue_horizon * blue_weight * (sunlight + tmpAmbient) + (haze_horizon * haze_weight) * (sunlight * haze_glow + tmpAmbient));

                // CLOUDS
                sunlight = sunlight_color;
                off_axis = 1.0 / max(1e-6, lightnorm.y * 2.);
                sunlight *= exp(-light_atten * off_axis);

                // Cloud color out
                float3 cloudColorSun = (sunlight * haze_glow) * cloud_color;
                float3 cloudColorAmbient = tmpAmbient * cloud_color;

                // Attenuate cloud color by atmosphere
                combined_haze = sqrt(combined_haze);  // less atmos opacity (more transparency) below clouds
                cloudColorSun *= combined_haze;
                cloudColorAmbient *= combined_haze;
                float3 oHazeColorBelowCloud = additiveColorBelowCloud * (1. - combined_haze);

                // Make a nice cloud density based on the cloud_shadow value that was passed in.
                float cloudDensity = 2. * (cloud_shadow - 0.25);

                // Combine these to minimize register use
                cloudColorAmbient += oHazeColorBelowCloud;

                // Cloud Fragment
                float2 disturbance  = float2(cloudNoise(uv1 / 8.0f).x, cloudNoise((uv3 + uv1) / 16.0f).x) * cloud_variance * (1.0f - cloud_scale * 0.25f);
                float2 disturbance2 = float2(cloudNoise((uv1 + uv3) / 4.0f).x, cloudNoise((uv4 + uv2) / 8.0f).x) * cloud_variance * (1.0f - cloud_scale * 0.25f);

                // Offset texture coords
                uv1 += cloud_pos_density1.xy + (disturbance * 0.2);    //large texture, visible density
                uv2 += cloud_pos_density1.xy;   //large texture, self shadow
                uv3 += cloud_pos_density2.xy;   //small texture, visible density
                uv4 += cloud_pos_density2.xy;   //small texture, self shadow

                float density_variance = min(1.0, (disturbance.x* 2.0 + disturbance.y* 2.0 + disturbance2.x + disturbance2.y) * 4.0);

                cloudDensity *= 1.0 - (density_variance * density_variance);

                // Compute alpha1, the main cloud opacity

                float alpha1 = (cloudNoise(uv1).x - 0.5) + (cloudNoise(uv3).x - 0.5) * cloud_pos_density2.z;
                alpha1 = min(max(alpha1 + cloudDensity, 0.) * 10 * cloud_pos_density1.z, 1.);

                // And smooth
                alpha1 = 1. - alpha1 * alpha1;
                alpha1 = 1. - alpha1 * alpha1;

                alpha1 *= altitude_blend_factor;
                alpha1 = clamp(alpha1, 0.0, 1.0);

                // Compute alpha2, for self shadowing effect
                // (1 - alpha2) will later be used as percentage of incoming sunlight
                float alpha2 = (cloudNoise(uv2).x - 0.5);
                alpha2 = min(max(alpha2 + cloudDensity, 0.) * 2.5 * cloud_pos_density1.z, 1.);

                // And smooth
                alpha2 = 1. - alpha2;
                alpha2 = 1. - alpha2 * alpha2;

                // Combine
                float3 color;
                color = (cloudColorSun*(1.-alpha2) + cloudColorAmbient);
                color.rgb = clamp(color.rgb, 0, 1);
                color.rgb *= 2.0;

                // frag_data[3] (HAS_EMISSIVE)
                return float4(color.rgb, alpha1);
            }
            ENDHLSL
        }
    }
}
