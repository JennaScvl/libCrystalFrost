// Part of libcrystalfrost (LGPL 2.1). Translated from Firestorm's indra/newview/llsettingswater.cpp and

using System;

namespace CrystalFrost.Runtime
{
    public static class LLSettingsWaterMath
    {
        public static float GetModifiedWaterFogDensity(float waterFogDensity, float fogMod, bool underwater)
        {
            float fog_density = waterFogDensity;
            float underwater_fog_mod = fogMod;
            if (underwater && underwater_fog_mod > 0.0f)
            {
                underwater_fog_mod = Math.Clamp(underwater_fog_mod, 0.0f, 10.0f);
                // BUG-233797/BUG-233798 -ve underwater fog density can cause (unrecoverable) blackout.
                if (fog_density < 0.0f && underwater_fog_mod != (float)MathF.Round(underwater_fog_mod, MidpointRounding.AwayFromZero))
                {
                    fog_density = 1.0f;
                }
                fog_density = MathF.Pow(fog_density, underwater_fog_mod);
            }
            return fog_density;
        }

        public static float BlurMultiplierUniform(float blurMultiplier) => MathF.Max(0f, blurMultiplier) * 2f;

        public static float RefScaleUniform(float scaleAbove, float scaleBelow, bool underwater)
            => underwater ? scaleBelow : scaleAbove;
    }
}
