// Part of libcrystalfrost (LGPL 2.1). Translated from Firestorm's indra/llcommon/llcriticaldamp.cpp/.h
// (LLSmoothInterpolation, a.k.a. LLCriticalDamp).

using System;

namespace CrystalFrost.Runtime
{
    /// <summary>
    /// LLSmoothInterpolation, as an instance stepped once per frame instead of a static driven by a global frame timer.
    /// CF-DEVIATION: Firestorm caches interpolants per time constant (recomputed in updateInterpolants()); the cache
    /// only ever holds calcInterpolant() of the same sTimeDelta, so every value is computed directly here.
    /// </summary>
    public sealed class LLSmoothInterpolation
    {
        /// <summary>sTimeDelta: seconds between the last two updateInterpolants() calls.</summary>
        public float sTimeDelta;

        /// <summary>
        /// updateInterpolants(): sTimeDelta = sInternalTimer.getElapsedTimeAndResetF32(), the frame-time delta
        /// (LLFrameTimer reads the frame time, so this is the delta between frame starts).
        /// </summary>
        public void updateInterpolants(float frame_delta_seconds)
        {
            sTimeDelta = frame_delta_seconds;
        }

        /// <summary>getInterpolant(time_constant, use_cache): 1 - 2^(-dt / time_constant), clamped to [0, 1].</summary>
        public float getInterpolant(float time_constant, bool use_cache = true)
        {
            if (time_constant == 0f)
            {
                return 1f;
            }
            return calcInterpolant(time_constant);
        }

        /// <summary>lerp(a, b, time_constant): a * (1 - interpolant) + b * interpolant.</summary>
        public float lerp(float a, float b, float time_constant)
        {
            float interpolant = getInterpolant(time_constant);
            return (a * (1f - interpolant)) + (b * interpolant);
        }

        private float calcInterpolant(float time_constant) =>
            LLMathConst.llclamp(1f - MathF.Pow(2f, -sTimeDelta / time_constant), 0f, 1f);
    }
}
