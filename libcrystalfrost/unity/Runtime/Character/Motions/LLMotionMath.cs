// Part of libcrystalfrost (LGPL 2.1). The small llmath / llcommon / newview helpers the procedural motions call that the

using System;

namespace CrystalFrost.Runtime.Character
{
    public static class LLMotionMath
    {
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

        public static LLQuaternion transQuat(LLQuaternion q) => new LLQuaternion(-q.X, -q.Y, -q.Z, q.W);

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

        public static LLVector3 rotate_vector(LLVector3 a, in LLMatrix4 b)
        {
            // Operate "to the left" on row-vector a
            return new LLVector3(
                a.X * b.M00 + a.Y * b.M10 + a.Z * b.M20,
                a.X * b.M01 + a.Y * b.M11 + a.Z * b.M21,
                a.X * b.M02 + a.Y * b.M12 + a.Z * b.M22);
        }

        public static LLVector3 vec4to3(LLVector4 v) => new LLVector3(v.X, v.Y, v.Z);

        public static Random sRandom = new Random();

        public static float ll_frand()
        {
            float rv = (float)sRandom.NextDouble();
            if (!((rv >= 0.0f) && (rv < 1.0f)))
            {
                return rv % 1.0f;
            }
            return rv;
        }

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

    public sealed class LLFrameTimer
    {
        private ICharacterHost mHost;
        private double mStartTime;

        public void start(ICharacterHost host)
        {
            mHost = host;
            mStartTime = host != null ? host.getFrameTimeSeconds() : 0.0;
        }

        public float getElapsedTimeF32() => mHost != null ? (float)(mHost.getFrameTimeSeconds() - mStartTime) : 0f;

        public void reset()
        {
            if (mHost != null)
            {
                mStartTime = mHost.getFrameTimeSeconds();
            }
        }
    }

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

        private static void fast_setup(float vec, out byte b0, out byte b1, out float r0, out float r1)
        {
            int t_S32;

            r1 = vec + NF32;
            t_S32 = (int)r1;
            b0 = (byte)t_S32;
            b1 = (byte)(b0 + 1);
            r0 = r1 - t_S32;
            r1 = r0 - 1f;
        }

        private static float s_curve(float t) => t * t * (3f - 2f * t);

        private static float lerp_m(float t, float a, float b) => a + t * (b - a);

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
