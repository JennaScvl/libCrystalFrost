// Part of libcrystalfrost (LGPL 2.1). Translated from Firestorm's indra/llmath m4math.cpp/.h, llquantize.h and
// llbboxlocal.cpp: only what the character ports use, with the same arithmetic and order of operations.

using System;

namespace CrystalFrost.Runtime
{
    /// <summary>
    /// m4math.h LLMatrix4 (row-vector convention: rows 0-2 are the scaled/rotated axes, row 3 the translation, as
    /// Firestorm stores it). M[r][c] is field Mrc.
    /// </summary>
    public struct LLMatrix4
    {
        public float M00, M01, M02, M03;
        public float M10, M11, M12, M13;
        public float M20, M21, M22, M23;
        public float M30, M31, M32, M33;

        /// <summary>LLMatrix4(): setIdentity(). CF-DEVIATION: C# 9 structs have no parameterless constructor; use Identity.</summary>
        public static LLMatrix4 Identity
        {
            get
            {
                var m = new LLMatrix4();
                m.setIdentity();
                return m;
            }
        }

        /// <summary>LLMatrix4(const LLQuaternion&amp; q): initRotation(q).</summary>
        public static LLMatrix4 FromQuaternion(LLQuaternion q)
        {
            var m = new LLMatrix4();
            m.initRotation(q);
            return m;
        }

        public float this[int r, int c]
        {
            get
            {
                switch (r * 4 + c)
                {
                    case 0: return M00; case 1: return M01; case 2: return M02; case 3: return M03;
                    case 4: return M10; case 5: return M11; case 6: return M12; case 7: return M13;
                    case 8: return M20; case 9: return M21; case 10: return M22; case 11: return M23;
                    case 12: return M30; case 13: return M31; case 14: return M32; default: return M33;
                }
            }
            set
            {
                switch (r * 4 + c)
                {
                    case 0: M00 = value; break; case 1: M01 = value; break; case 2: M02 = value; break; case 3: M03 = value; break;
                    case 4: M10 = value; break; case 5: M11 = value; break; case 6: M12 = value; break; case 7: M13 = value; break;
                    case 8: M20 = value; break; case 9: M21 = value; break; case 10: M22 = value; break; case 11: M23 = value; break;
                    case 12: M30 = value; break; case 13: M31 = value; break; case 14: M32 = value; break; default: M33 = value; break;
                }
            }
        }

        /// <summary>LLMatrix4::setIdentity().</summary>
        public void setIdentity()
        {
            M00 = 1f; M01 = 0f; M02 = 0f; M03 = 0f;
            M10 = 0f; M11 = 1f; M12 = 0f; M13 = 0f;
            M20 = 0f; M21 = 0f; M22 = 1f; M23 = 0f;
            M30 = 0f; M31 = 0f; M32 = 0f; M33 = 1f;
        }

        /// <summary>LLMatrix4::initMatrix(const LLMatrix3&amp;).</summary>
        public void initMatrix(LLMatrix3 mat)
        {
            M00 = mat.M00; M01 = mat.M01; M02 = mat.M02; M03 = 0f;
            M10 = mat.M10; M11 = mat.M11; M12 = mat.M12; M13 = 0f;
            M20 = mat.M20; M21 = mat.M21; M22 = mat.M22; M23 = 0f;
            M30 = 0f; M31 = 0f; M32 = 0f; M33 = 1f;
        }

        /// <summary>LLMatrix4::initRotation(q): initMatrix(LLMatrix3(q)).</summary>
        public void initRotation(LLQuaternion q) => initMatrix(q.getMatrix3());

        /// <summary>LLMatrix4::setTranslation(const LLVector3&amp;).</summary>
        public void setTranslation(LLVector3 t)
        {
            M30 = t.X;
            M31 = t.Y;
            M32 = t.Z;
        }

        /// <summary>LLMatrix4::getTranslation().</summary>
        public LLVector3 getTranslation() => new LLVector3(M30, M31, M32);

        /// <summary>LLMatrix4::initAll(scale, q, pos) (m4math.cpp).</summary>
        public void initAll(LLVector3 scale, LLQuaternion q, LLVector3 pos)
        {
            float sx = scale.X;
            float sy = scale.Y;
            float sz = scale.Z;

            float xx = q.X * q.X;
            float xy = q.X * q.Y;
            float xz = q.X * q.Z;
            float xw = q.X * q.W;

            float yy = q.Y * q.Y;
            float yz = q.Y * q.Z;
            float yw = q.Y * q.W;

            float zz = q.Z * q.Z;
            float zw = q.Z * q.W;

            M00 = (1f - 2f * (yy + zz)) * sx;
            M01 = (2f * (xy + zw)) * sx;
            M02 = (2f * (xz - yw)) * sx;

            M10 = (2f * (xy - zw)) * sy;
            M11 = (1f - 2f * (xx + zz)) * sy;
            M12 = (2f * (yz + xw)) * sy;

            M20 = (2f * (xz + yw)) * sz;
            M21 = (2f * (yz - xw)) * sz;
            M22 = (1f - 2f * (xx + yy)) * sz;

            M30 = pos.X;
            M31 = pos.Y;
            M32 = pos.Z;
            M33 = 1.0f;
        }

        /// <summary>LLMatrix4::invert() (m4math.cpp): only for orthonormal homogeneous transforms.</summary>
        public void invert()
        {
            float temp;
            temp = M01; M01 = M10; M10 = temp;
            temp = M02; M02 = M20; M20 = temp;
            temp = M12; M12 = M21; M21 = temp;

            // rotate the translation part by the new rotation (temporarily stored in the empty column)
            M03 = M30 * M00 + M31 * M10 + M32 * M20;
            M13 = M30 * M01 + M31 * M11 + M32 * M21;
            M23 = M30 * M02 + M31 * M12 + M32 * M22;

            M30 = -M03;
            M31 = -M13;
            M32 = -M23;

            M03 = M13 = M23 = 0.0f;
        }

        /// <summary>operator*=(LLMatrix4&amp; a, const LLMatrix4&amp; b) (m4math.h): a = a * b.</summary>
        public static LLMatrix4 operator *(LLMatrix4 a, LLMatrix4 b)
        {
            var mat = new LLMatrix4();
            for (int i = 0; i < 4; i++)
            {
                for (int j = 0; j < 4; j++)
                {
                    mat[j, i] = a[j, 0] * b[0, i] +
                                a[j, 1] * b[1, i] +
                                a[j, 2] * b[2, i] +
                                a[j, 3] * b[3, i];
                }
            }
            return mat;
        }

        /// <summary>LLMatrix4::getFwdRow4().</summary>
        public LLVector4 getFwdRow4() => new LLVector4(M00, M01, M02, M03);

        /// <summary>LLMatrix4::getLeftRow4().</summary>
        public LLVector4 getLeftRow4() => new LLVector4(M10, M11, M12, M13);

        /// <summary>LLMatrix4::getUpRow4().</summary>
        public LLVector4 getUpRow4() => new LLVector4(M20, M21, M22, M23);

        /// <summary>LLMatrix4::quaternion() (m4math.cpp).</summary>
        public LLQuaternion quaternion()
        {
            var quat = new LLQuaternion();
            float tr = M00 + M11 + M22;
            if (tr > 0f)
            {
                float s = (float)Math.Sqrt(tr + 1f);
                quat.W = s / 2f;
                s = 0.5f / s;
                quat.X = (M12 - M21) * s;
                quat.Y = (M20 - M02) * s;
                quat.Z = (M01 - M10) * s;
            }
            else
            {
                Span<int> nxt = stackalloc int[3] { 1, 2, 0 };
                int i = 0;
                if (M11 > M00)
                {
                    i = 1;
                }
                if (M22 > this[i, i])
                {
                    i = 2;
                }
                int j = nxt[i];
                int k = nxt[j];
                float s = (float)Math.Sqrt((this[i, i] - (this[j, j] + this[k, k])) + 1f);
                Span<float> q = stackalloc float[4];
                q[i] = s * 0.5f;
                if (s != 0f)
                {
                    s = 0.5f / s;
                }
                q[3] = (this[j, k] - this[k, j]) * s;
                q[j] = (this[i, j] + this[j, i]) * s;
                q[k] = (this[i, k] + this[k, i]) * s;
                // setQuat(q): copies and normalizes
                quat = new LLQuaternion(q[0], q[1], q[2], q[3]);
                quat.normalize();
            }
            return quat;
        }
    }

    /// <summary>llquantize.h.</summary>
    public static class LLQuantize
    {
        public const ushort U16MAX = 65535;
        public static readonly float OOU16MAX = 1f / (float)U16MAX;

        /// <summary>U16_to_F32(ival, lower, upper): zero within one step comes through as zero.</summary>
        public static float U16_to_F32(ushort ival, float lower, float upper)
        {
            float val = ival * OOU16MAX;
            float delta = (upper - lower);
            val *= delta;
            val += lower;

            float max_error = delta * OOU16MAX;

            // make sure that zero's come through as zero
            if (MathF.Abs(val) < max_error)
            {
                val = 0f;
            }
            return val;
        }

        /// <summary>F32_to_U16(val, lower, upper).</summary>
        public static ushort F32_to_U16(float val, float lower, float upper)
        {
            val = LLMathConst.llclamp(val, lower, upper);
            val -= lower;
            val /= (upper - lower);
            return (ushort)LLMathConst.llfloor(val * U16MAX);
        }
    }

    /// <summary>llbboxlocal.h LLBBoxLocal (min/max start at zero, as LLVector3's default constructor leaves them).</summary>
    public sealed class LLBBoxLocal
    {
        public LLVector3 mMin;
        public LLVector3 mMax;

        public LLVector3 getMin() => mMin;
        public LLVector3 getMax() => mMax;

        /// <summary>LLBBoxLocal::addPoint(p).</summary>
        public void addPoint(LLVector3 p)
        {
            mMin.X = LLMathConst.llmin(p.X, mMin.X);
            mMin.Y = LLMathConst.llmin(p.Y, mMin.Y);
            mMin.Z = LLMathConst.llmin(p.Z, mMin.Z);
            mMax.X = LLMathConst.llmax(p.X, mMax.X);
            mMax.Y = LLMathConst.llmax(p.Y, mMax.Y);
            mMax.Z = LLMathConst.llmax(p.Z, mMax.Z);
        }
    }
}
