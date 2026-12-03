// Part of libcrystalfrost (LGPL 2.1). Translated from Firestorm's indra/llcommon/llcriticaldamp.cpp/.h

using System;

namespace CrystalFrost.Runtime
{
    public sealed class LLSmoothInterpolation
    {
        public float sTimeDelta;

        public void updateInterpolants(float frame_delta_seconds)
        {
            sTimeDelta = frame_delta_seconds;
        }

        public float getInterpolant(float time_constant, bool use_cache = true)
        {
            if (time_constant == 0f)
            {
                return 1f;
            }
            return calcInterpolant(time_constant);
        }

        public float lerp(float a, float b, float time_constant)
        {
            float interpolant = getInterpolant(time_constant);
            return (a * (1f - interpolant)) + (b * interpolant);
        }

        private float calcInterpolant(float time_constant) =>
            LLMathConst.llclamp(1f - MathF.Pow(2f, -sTimeDelta / time_constant), 0f, 1f);
    }
}
