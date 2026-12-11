// Part of libcrystalfrost (LGPL 2.1). The small llmath / llcommon / newview helpers the procedural motions call that the
// core math (LLMath.cs, LLMatrix4.cs) does not have, translated with the same arithmetic:
// llquaternion.cpp/.h (constrain, setQuat(roll, pitch, yaw), transQuat), v3math.h (are_parallel), m4math.cpp
// (rotate_vector), llrand.cpp (ll_frand), llframetimer.h (LLFrameTimer) and newview/noise.cpp/.h (noise2).

using System;

namespace CrystalFrost.Runtime.Character
{
    public static class LLMotionMath
    {
        /// <summary>
        /// LLQuaternion::constrain(radians) (llquaternion.cpp): constrains rotation to a cone angle specified in
        /// radians. Returns the constrained copy (Firestorm modifies in place and returns *this).
        /// </summary>
        public static LLQuaternion constrain(LLQuaternion q, float radians)
        {
            float cos_angle_lim = MathF.Cos(radians / 2);   // mQ[VW] limit
            float sin_angle_lim = MathF.Sin(radians / 2);   // rotation axis length limit

            if (q.W < 0f)
            {
                q.X *= -1f;
                q.Y *= -1f;
                q.Z *= -1f;
                q.W *= -1f;
            }

            // if rotation angle is greater than limit (cos is less than limit)
            if (q.W < cos_angle_lim)
            {
                q.W = cos_angle_lim;
                float axis_len = MathF.Sqrt(q.X * q.X + q.Y * q.Y + q.Z * q.Z); // sin(theta/2)
                float axis_mult_fact = sin_angle_lim / axis_len;
                q.X *= axis_mult_fact;
                q.Y *= axis_mult_fact;
                q.Z *= axis_mult_fact;
            }

            return q;
        }

        /// <summary>LLQuaternion::setQuat(F32 roll, F32 pitch, F32 yaw) (llquaternion.cpp).</summary>
        public static LLQuaternion setQuat(float roll, float pitch, float yaw)
        {
            roll *= 0.5f;
            pitch *= 0.5f;
            yaw *= 0.5f;
            float sinX = MathF.Sin(roll);
            float cosX = MathF.Cos(roll);
            float sinY = MathF.Sin(pitch);
            float cosY = MathF.Cos(pitch);
            float sinZ = MathF.Sin(yaw);
            float cosZ = MathF.Cos(yaw);
            var q = new LLQuaternion();
            q.W = cosX * cosY * cosZ - sinX * sinY * sinZ;
            q.X = sinX * cosY * cosZ + cosX * sinY * sinZ;
            q.Y = cosX * sinY * cosZ - sinX * cosY * sinZ;
            q.Z = cosX * cosY * sinZ + sinX * sinY * cosZ;
            return q;
        }

        /// <summary>LLQuaternion::transQuat() (deprecated; the same as conjQuat / transpose): negates x, y, z.</summary>
        public static LLQuaternion transQuat(LLQuaternion q) => new LLQuaternion(-q.X, -q.Y, -q.Z, q.W);

        /// <summary>v3math.h are_parallel(a, b, epsilon).</summary>
        public static bool are_parallel(LLVector3 a, LLVector3 b, float epsilon = LLMathConst.F_APPROXIMATELY_ZERO)
        {
            LLVector3 an = a;
            LLVector3 bn = b;
            an.normalize();
            bn.normalize();
            float dot = LLVector3.Dot(an, bn);
            if (1.0f - MathF.Abs(dot) < epsilon)
            {
                return true;
            }
            return false;
        }

        /// <summary>m4math.cpp rotate_vector(const LLVector3&amp; a, const LLMatrix4&amp; b): rotates but does not translate.</summary>
        public static LLVector3 rotate_vector(LLVector3 a, in LLMatrix4 b)
        {
            // Operate "to the left" on row-vector a
            return new LLVector3(
                a.X * b.M00 + a.Y * b.M10 + a.Z * b.M20,
                a.X * b.M01 + a.Y * b.M11 + a.Z * b.M21,
                a.X * b.M02 + a.Y * b.M12 + a.Z * b.M22);
        }

        /// <summary>vec4to3(v4).</summary>
        public static LLVector3 vec4to3(LLVector4 v) => new LLVector3(v.X, v.Y, v.Z);

        /// <summary>
        /// The generator behind ll_frand. CF-DEVIATION: Firestorm's gRandomGenerator (a time-seeded lagged Fibonacci
        /// generator); here System.Random, replaceable (e.g. seeded) by the embedding code or tests.
        /// </summary>
        public static Random sRandom = new Random();

        /// <summary>llrand.h ll_frand(): [0, 1).</summary>
        public static float ll_frand()
        {
            // ll_internal_random<F32>(): clamp with fmodf when the narrowed value is not in [0, 1)
            float rv = (float)sRandom.NextDouble();
            if (!((rv >= 0.0f) && (rv < 1.0f)))
            {
                return rv % 1.0f;
            }
            return rv;
        }

        /// <summary>llrand.h ll_frand(val): [0, val).</summary>
        public static float ll_frand(float val)
        {
            float rv = ll_frand() * val;
            if (val > 0)
            {
                if (rv >= val)
                {
                    return 0.0f;
                }
            }
            else
            {
                if (rv <= val)
                {
                    return 0.0f;
                }
            }
            return rv;
        }
    }

    /// <summary>
    /// llframetimer.h LLFrameTimer (the parts the motions use): elapsed time against the frame clock (sFrameTime,
    /// here ICharacterHost.getFrameTimeSeconds()). CF-DEVIATION: Firestorm's timer starts at construction against
    /// the global sFrameTime; here it reads the character's host and starts when bound (the motion's onInitialize).
    /// </summary>
    public sealed class LLFrameTimer
    {
        private ICharacterHost mHost;
        private double mStartTime;

        /// <summary>LLFrameTimer(): mStartTime = sFrameTime (started).</summary>
        public void start(ICharacterHost host)
        {
            mHost = host;
            mStartTime = host != null ? host.getFrameTimeSeconds() : 0.0;
        }

        /// <summary>getElapsedTimeF32(): (F32)(sFrameTime - mStartTime).</summary>
        public float getElapsedTimeF32() => mHost != null ? (float)(mHost.getFrameTimeSeconds() - mStartTime) : 0f;

        /// <summary>reset(): mStartTime = sFrameTime.</summary>
        public void reset()
        {
            if (mHost != null)
            {
                mStartTime = mHost.getFrameTimeSeconds();
            }
        }
    }

    /// <summary>
    /// newview/noise.cpp noise2 (Perlin's reference gradient noise) with noise.h's init(). CF-DEVIATION: init()
    /// seeds the C runtime's rand() with 42; the CRT generator differs by platform, so this uses the MSVC CRT's
    /// (the Windows viewer's) LCG, which reproduces the Windows viewer's gradient tables exactly.
    /// </summary>
    public static class LLNoise
    {
        private const int B = 0x100;
        private const int BM = 0xff;
        private const float NF32 = 4096f;

        private static readonly int[] p = new int[B + B + 2];
        private static readonly float[,] g2 = new float[B + B + 2, 2];
        private static readonly float[] g1 = new float[B + B + 2];
        private static readonly float[,] g3 = new float[B + B + 2, 3];
        private static bool gNoiseStart = true;
        private static uint sHoldRand;

        private static void srand(uint seed) => sHoldRand = seed;

        /// <summary>MSVC CRT rand(): RAND_MAX 0x7fff.</summary>
        private static int rand()
        {
            sHoldRand = sHoldRand * 214013u + 2531011u;
            return (int)((sHoldRand >> 16) & 0x7fff);
        }

        private static void normalize2(int i)
        {
            float s = 1f / MathF.Sqrt(g2[i, 0] * g2[i, 0] + g2[i, 1] * g2[i, 1]);
            g2[i, 0] = g2[i, 0] * s;
            g2[i, 1] = g2[i, 1] * s;
        }

        private static void normalize3(int i)
        {
            float s = 1f / MathF.Sqrt(g3[i, 0] * g3[i, 0] + g3[i, 1] * g3[i, 1] + g3[i, 2] * g3[i, 2]);
            g3[i, 0] = g3[i, 0] * s;
            g3[i, 1] = g3[i, 1] * s;
            g3[i, 2] = g3[i, 2] * s;
        }

        /// <summary>noise.h init(). CF-CUT(MISC): the trailing srand(time(NULL)) (re-seeds the CRT for others).</summary>
        private static void init()
        {
            // we want repeatable noise (e.g. for stable terrain texturing), so seed with known value
            srand(42);
            int i, j, k;

            for (i = 0; i < B; i++)
            {
                p[i] = i;

                g1[i] = (float)((rand() % (B + B)) - B) / B;

                for (j = 0; j < 2; j++)
                {
                    g2[i, j] = (float)((rand() % (B + B)) - B) / B;
                }
                normalize2(i);

                for (j = 0; j < 3; j++)
                {
                    g3[i, j] = (float)((rand() % (B + B)) - B) / B;
                }
                normalize3(i);
            }

            while (--i != 0)
            {
                k = p[i];
                p[i] = p[j = rand() % B];
                p[j] = k;
            }

            for (i = 0; i < B + 2; i++)
            {
                p[B + i] = p[i];
                g1[B + i] = g1[i];
                for (j = 0; j < 2; j++)
                {
                    g2[B + i, j] = g2[i, j];
                }
                for (j = 0; j < 3; j++)
                {
                    g3[B + i, j] = g3[i, j];
                }
            }
        }

        /// <summary>noise.h fast_setup(vec, b0, b1, r0, r1).</summary>
        private static void fast_setup(float vec, out byte b0, out byte b1, out float r0, out float r1)
        {
            int t_S32;

            r1 = vec + NF32;
            t_S32 = (int)r1; // lltrunc
            b0 = (byte)t_S32;
            b1 = (byte)(b0 + 1);
            r0 = r1 - t_S32;
            r1 = r0 - 1f;
        }

        private static float s_curve(float t) => t * t * (3f - 2f * t);

        private static float lerp_m(float t, float a, float b) => a + t * (b - a);

        /// <summary>noise.cpp noise2(F32* vec): vec[0], vec[1] as x, y.</summary>
        public static float noise2(float x, float y)
        {
            if (gNoiseStart)
            {
                gNoiseStart = false;
                init();
            }

            fast_setup(x, out byte bx0, out byte bx1, out float rx0, out float rx1);
            fast_setup(y, out byte by0, out byte by1, out float ry0, out float ry1);

            int i = p[bx0];
            int j = p[bx1];

            int b00 = p[i + by0];
            int b10 = p[j + by0];
            int b01 = p[i + by1];
            int b11 = p[j + by1];

            float sx = s_curve(rx0);
            float sy = s_curve(ry0);

            float u = rx0 * g2[b00, 0] + ry0 * g2[b00, 1];
            float v = rx1 * g2[b10, 0] + ry0 * g2[b10, 1];
            float a = lerp_m(sx, u, v);

            u = rx0 * g2[b01, 0] + ry1 * g2[b01, 1];
            v = rx1 * g2[b11, 0] + ry1 * g2[b11, 1];
            float b = lerp_m(sx, u, v);

            return lerp_m(sy, a, b);
        }
    }
}
