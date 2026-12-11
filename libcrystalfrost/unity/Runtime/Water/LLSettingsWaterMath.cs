// Part of libcrystalfrost (LGPL 2.1). Translated from Firestorm's indra/newview/llsettingswater.cpp and
// lldrawpoolwater.cpp: the water values a draw derives from an EEP water setting, with the same arithmetic, for
// renderer-side water surfaces (Crystal Frost water prims) drawn with Firestorm's water programs.

using System;

namespace CrystalFrost.Runtime
{
    /// <summary>LLSettingsWater's derived values.</summary>
    public static class LLSettingsWaterMath
    {
        /// <summary>LLSettingsWater::getModifiedWaterFogDensity(underwater).</summary>
        public static float GetModifiedWaterFogDensity(float waterFogDensity, float fogMod, bool underwater)
        {
            float fog_density = waterFogDensity;
            float underwater_fog_mod = fogMod;
            if (underwater && underwater_fog_mod > 0.0f)
            {
                underwater_fog_mod = Math.Clamp(underwater_fog_mod, 0.0f, 10.0f);
                // BUG-233797/BUG-233798 -ve underwater fog density can cause (unrecoverable) blackout.
                // raising a negative number to a non-integral power results in a non-real result (which is NaN for our
                // purposes): force density to 1 when underwater and the modifier is not an integer
                if (fog_density < 0.0f && underwater_fog_mod != (float)MathF.Round(underwater_fog_mod, MidpointRounding.AwayFromZero))
                {
                    fog_density = 1.0f;
                }
                fog_density = MathF.Pow(fog_density, underwater_fog_mod);
            }
            return fog_density;
        }

        /// <summary>LLDrawPoolWater::renderPostDeferred(): blurMultiplier as the water programs take it.</summary>
        public static float BlurMultiplierUniform(float blurMultiplier) => MathF.Max(0f, blurMultiplier) * 2f;

        /// <summary>
        /// LLDrawPoolWater::renderPostDeferred(): refScale, the refraction scale for the side the camera is on.
        /// </summary>
        public static float RefScaleUniform(float scaleAbove, float scaleBelow, bool underwater)
            => underwater ? scaleBelow : scaleAbove;
    }
}
