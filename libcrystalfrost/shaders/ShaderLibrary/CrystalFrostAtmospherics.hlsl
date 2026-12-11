// HLSL port of Firestorm's atmospherics: class1/windlight/atmosphericsFuncs.glsl (calcAtmosphericVars(),
// ambientLighting(), calcAtmosphericVarsLinear()). Positions and directions are in eye space (GL convention: x right,
// y up, looking down -z), as Firestorm's deferred passes use them.
//
// This file is derived from the Firestorm viewer's shaders and is licensed under the GNU Lesser General Public
// License, version 2.1 (LICENSE.txt).
#ifndef FIRESTORM_ATMOSPHERICS_INCLUDED
#define FIRESTORM_ATMOSPHERICS_INCLUDED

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
float  distance_multiplier;
float  max_y;
float3 glow;
float  scene_light_strength;
float  sun_moon_glow_factor;
float  sky_sunlight_scale;
float  sky_ambient_scale;
float  classic_mode;

float getAmbientClamp() { return 1.0f; }

// return colors in sRGB space
void calcAtmosphericVars(float3 inPositionEye, float3 light_dir, float ambFactor, out float3 sunlit, out float3 amblit, out float3 additive,
                         out float3 atten)
{
    float3 rel_pos = inPositionEye;

    //(TERRAIN) limit altitude
    if (abs(rel_pos.y) > max_y) rel_pos *= (max_y / rel_pos.y);

    float3 rel_pos_norm = normalize(rel_pos);
    float  rel_pos_len  = length(rel_pos);

    float3 sunlight     = (sun_up_factor == 1) ? sunlight_color: moonlight_color;

    // sunlight attenuation effect (hue and brightness) due to atmosphere
    // this is used later for sunlight modulation at various altitudes
    float3 light_atten = (blue_density + haze_density * 0.25) * (density_multiplier * max_y);
    // I had thought blue_density and haze_density should have equal weighting,
    // but attenuation due to haze_density tends to seem too strong

    float3 combined_haze = max(blue_density + haze_density, 1e-6);
    float3 blue_weight   = blue_density / combined_haze;
    float3 haze_weight   = haze_density / combined_haze;

    //(TERRAIN) compute sunlight from lightnorm y component. Factor is roughly cosecant(sun elevation) (for short rays like terrain)
    float above_horizon_factor = 1.0 / max(1e-6, lightnorm.y);
    sunlight *= exp(-light_atten * above_horizon_factor);  // for sun [horizon..overhead] this maps to an exp curve [0..1]

    // main atmospheric scattering line integral
    float density_dist = rel_pos_len * density_multiplier;

    // Transparency (-> combined_haze)
    combined_haze = exp(-combined_haze * density_dist * distance_multiplier);

    // final atmosphere attenuation factor
    atten = combined_haze.rgb;

    // compute haze glow
    float haze_glow = dot(rel_pos_norm, lightnorm.xyz);

    // dampen sun additive contrib when not facing it...
    // SL-13539: This "if" clause causes an "additive" white artifact at roughly 77 degreees.
    //    if (length(light_dir) > 0.01)
    haze_glow *= max(0.0f, dot(light_dir, rel_pos_norm));

    haze_glow = 1. - haze_glow;
    // haze_glow is 0 at the sun and increases away from sun
    haze_glow = max(haze_glow, .001);  // set a minimum "angle" (smaller glow.y allows tighter, brighter hotspot)
    haze_glow *= glow.x;
    // higher glow.x gives dimmer glow (because next step is 1 / "angle")
    haze_glow = clamp(pow(haze_glow, glow.z), -100000, 100000);
    // glow.z should be negative, so we're doing a sort of (1 / "angle") function

    // add "minimum anti-solar illumination"
    haze_glow += .25;

    haze_glow *= sun_moon_glow_factor;

    float3 amb_color = ambient_color;

    // increase ambient when there are more clouds
    float3 tmpAmbient = amb_color + (1. - amb_color) * cloud_shadow * 0.5;

    // haze color
    float3 cs = sunlight.rgb * (1. - cloud_shadow);
    additive = (blue_horizon.rgb * blue_weight.rgb) * (cs + tmpAmbient.rgb) + (haze_horizon * haze_weight.rgb) * (cs * haze_glow + tmpAmbient.rgb);

    // brightness of surface both sunlight and ambient

    sunlit = sunlight.rgb;
    amblit = pow(tmpAmbient.rgb, 0.9) * 0.57;

    additive *= (1.0 - combined_haze);

    // sanity clamp haze contribution
    additive = min(additive, 10);
}

// provide a touch of lighting in the opposite direction of the sun light
    // so areas in shadow don't lose all detail
float ambientLighting(float3 norm, float3 light_dir)
{
    float ambient = min(abs(dot(norm.xyz, light_dir.xyz)), 1.0);
    ambient *= 0.5;
    ambient *= ambient;
    ambient = (1.0 - ambient);
    return ambient;
}

// return lit amblit in linear space, leave sunlit and additive in sRGB space
void calcAtmosphericVarsLinear(float3 inPositionEye, float3 norm, float3 light_dir, out float3 sunlit, out float3 amblit, out float3 additive,
                         out float3 atten)
{
    calcAtmosphericVars(inPositionEye, light_dir, 1.0, sunlit, amblit, additive, atten);

    amblit *= ambientLighting(norm, light_dir);

    if (classic_mode < 1)
    {
        amblit = srgb_to_linear(amblit);
        amblit = dot(amblit, float3(0.2126, 0.7152, 0.0722));
        sunlit = srgb_to_linear(sunlit);
    }

    // multiply to get similar colors as when the "scaleSoftClip" implementation was doubling color values
    // (allows for mixing of light sources other than sunlight e.g. reflection probes)
    sunlit *= sky_sunlight_scale;
    amblit *= sky_ambient_scale;
}

#endif // FIRESTORM_ATMOSPHERICS_INCLUDED
