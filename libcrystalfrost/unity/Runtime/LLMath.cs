// Part of libcrystalfrost (LGPL 2.1). Translated from Firestorm's indra/llmath (v3math, v3dmath, v4math, llquaternion,
// m3math, llmath.h) and newview/llsmoothstep.h: only what the ports in this package use, with the same arithmetic
// and the same order of operations, so results match the viewer's float for float.

using System;

namespace CrystalFrost.Runtime
{
    /// <summary>llmath.h constants.</summary>
    public static class LLMathConst
    {
        public const float FP_MAG_THRESHOLD = 0.0000001f;
        public const float GIMBAL_THRESHOLD = 0.000436f;
        public const float ONE_PART_IN_A_MILLION = 0.000001f;
        public const float F_ALMOST_ZERO = 0.0001f;
        public const float F_APPROXIMATELY_ZERO = 0.00001f;
        public const float F_PI = 3.1415926535897932384626433832795f;
        public const float F_PI_BY_TWO = 1.5707963267948966192313216916398f;
        public const float DEG_TO_RAD = 0.017453292519943295769236907684886f;
        public const float RAD_TO_DEG = 57.295779513082320876798154814105f;
        public const float F_TWO_PI = 6.283185307179586476925286766559f;
        public const float F_SQRT2 = 1.4142135623730950488016887242097f;
        public const float F_SQRT3 = 1.73205080756888288657986402541f;
        public const float F32_MAX = float.MaxValue;
        public const int INT_MAX = int.MaxValue;

        public static float llmax(float a, float b) => a > b ? a : b;
        public static float llmin(float a, float b) => a < b ? a : b;
        public static float llmin(float a, float b, float c) => llmin(llmin(a, b), c);
        public static double llmax(double a, double b) => a > b ? a : b;
        public static double llmin(double a, double b) => a < b ? a : b;
        public static float llabs(float a) => a < 0f ? -a : a;

        /// <summary>llmath.h lerp(F32 a, F32 b, F32 u).</summary>
        public static float lerp(float a, float b, float u) => a + ((b - a) * u);

        /// <summary>llsmoothstep.h llsmoothstep(edge0, edge1, value).</summary>
        public static float llsmoothstep(float edge0, float edge1, float value)
        {
            if (value < edge0)
            {
                return 0f;
            }
            if (value >= edge1)
            {
                return 1f;
            }
            float scaled_value = (value - edge0) / (edge1 - edge0);
            return scaled_value * scaled_value * (3 - 2 * scaled_value);
        }

        public static float llclamp(float a, float minval, float maxval) => a < minval ? minval : (a > maxval ? maxval : a);

        public static double llclamp(double a, double minval, double maxval) => a < minval ? minval : (a > maxval ? maxval : a);

        // llmath.h rescale / clamp_rescale
        public static float rescale(float x, float x1, float x2, float y1, float y2) => y1 + (x - x1) * (y2 - y1) / (x2 - x1);

        public static float clamp_rescale(float x, float x1, float x2, float y1, float y2)
        {
            if (y1 < y2)
            {
                return llclamp(rescale(x, x1, x2, y1, y2), y1, y2);
            }
            return llclamp(rescale(x, x1, x2, y1, y2), y2, y1);
        }

        public static int llmax(int a, int b) => a > b ? a : b;
        public static int llmin(int a, int b) => a < b ? a : b;
        public static int llclamp(int a, int minval, int maxval) => a < minval ? minval : (a > maxval ? maxval : a);

        /// <summary>llmath.h llfloor(F32) (64-bit build): (S32)floor(f).</summary>
        public static int llfloor(float f) => (int)Math.Floor(f);

        /// <summary>llmath.h ll_round(F32): llfloor(val + 0.5f).</summary>
        public static int ll_round(float val) => llfloor(val + 0.5f);

        /// <summary>llmath.h llclampf(a): clamp to [0, 1].</summary>
        public static float llclampf(float a) => llmin(1.0f, llmax(0.0f, a));

        /// <summary>llmath.h cubic_step(x): (x * x) * (3 - 2x) on llclampf(x).</summary>
        public static float cubic_step(float x)
        {
            x = llclampf(x);
            return (x * x) * (3.0f - 2.0f * x);
        }

        /// <summary>llmath.h llfinite.</summary>
        public static bool llfinite(float f) => float.IsFinite(f);
    }

    /// <summary>v3math.h LLVector3.</summary>
    public struct LLVector3 : IEquatable<LLVector3>
    {
        public float X, Y, Z;

        public static readonly LLVector3 zero = new LLVector3(0f, 0f, 0f);
        public static readonly LLVector3 z_axis = new LLVector3(0f, 0f, 1f);
        public static readonly LLVector3 x_axis = new LLVector3(1f, 0f, 0f);
        public static readonly LLVector3 y_axis = new LLVector3(0f, 1f, 0f);

        public LLVector3(float x, float y, float z)
        {
            X = x;
            Y = y;
            Z = z;
        }

        /// <summary>LLVector3(const LLVector3d&amp;) / setVec(const LLVector3d&amp;): each component cast to F32.</summary>
        public LLVector3(LLVector3d v)
        {
            X = (float)v.X;
            Y = (float)v.Y;
            Z = (float)v.Z;
        }

        /// <summary>operator/(a, k) (v3math.h): multiplies by 1/k.</summary>
        public static LLVector3 operator /(LLVector3 a, float k)
        {
            float t = 1f / k;
            return new LLVector3(a.X * t, a.Y * t, a.Z * t);
        }

        /// <summary>operator*(LLVector3, LLMatrix3) (m3math.cpp): the matrix operates from the right on a row vector.</summary>
        public static LLVector3 operator *(LLVector3 a, LLMatrix3 b) => new LLVector3(
            a.X * b.M00 + a.Y * b.M10 + a.Z * b.M20,
            a.X * b.M01 + a.Y * b.M11 + a.Z * b.M21,
            a.X * b.M02 + a.Y * b.M12 + a.Z * b.M22);

        /// <summary>LLVector3::isNull(): squared length below F_APPROXIMATELY_ZERO.</summary>
        public bool isNull() => LLMathConst.F_APPROXIMATELY_ZERO > X * X + Y * Y + Z * Z;

        public bool isFinite() => float.IsFinite(X) && float.IsFinite(Y) && float.IsFinite(Z);

        public float magVec() => MathF.Sqrt(X * X + Y * Y + Z * Z);

        public void clearVec()
        {
            X = 0f;
            Y = 0f;
            Z = 0f;
        }

        /// <summary>LLVector3::abs(): true if any component changed.</summary>
        public bool abs()
        {
            bool ret = false;
            if (X < 0f) { X = -X; ret = true; }
            if (Y < 0f) { Y = -Y; ret = true; }
            if (Z < 0f) { Z = -Z; ret = true; }
            return ret;
        }

        public static float dist_vec(LLVector3 a, LLVector3 b)
        {
            float x = a.X - b.X;
            float y = a.Y - b.Y;
            float z = a.Z - b.Z;
            return MathF.Sqrt(x * x + y * y + z * z);
        }

        public static LLVector3 parallel_component(LLVector3 a, LLVector3 b) => projected_vec(a, b);

        public static LLVector3 orthogonal_component(LLVector3 a, LLVector3 b) => a - projected_vec(a, b);

        public float this[int i]
        {
            get => i == 0 ? X : (i == 1 ? Y : Z);
            set
            {
                if (i == 0) X = value;
                else if (i == 1) Y = value;
                else Z = value;
            }
        }

        public static LLVector3 operator +(LLVector3 a, LLVector3 b) => new LLVector3(a.X + b.X, a.Y + b.Y, a.Z + b.Z);
        public static LLVector3 operator -(LLVector3 a, LLVector3 b) => new LLVector3(a.X - b.X, a.Y - b.Y, a.Z - b.Z);
        public static LLVector3 operator -(LLVector3 a) => new LLVector3(-a.X, -a.Y, -a.Z);
        public static LLVector3 operator *(LLVector3 a, float k) => new LLVector3(a.X * k, a.Y * k, a.Z * k);
        public static LLVector3 operator *(float k, LLVector3 a) => new LLVector3(a.X * k, a.Y * k, a.Z * k);

        /// <summary>operator* (dot product).</summary>
        public static float Dot(LLVector3 a, LLVector3 b) => a.X * b.X + a.Y * b.Y + a.Z * b.Z;

        /// <summary>operator% (cross product).</summary>
        public static LLVector3 Cross(LLVector3 a, LLVector3 b) =>
            new LLVector3(a.Y * b.Z - b.Y * a.Z, a.Z * b.X - b.Z * a.X, a.X * b.Y - b.X * a.Y);

        public float length() => MathF.Sqrt(X * X + Y * Y + Z * Z);

        public float magVecSquared() => X * X + Y * Y + Z * Z;

        public bool isExactlyZero() => X == 0f && Y == 0f && Z == 0f;

        /// <summary>LLVector3::lengthSquared().</summary>
        public float lengthSquared() => X * X + Y * Y + Z * Z;

        /// <summary>LLVector3::setVec(x, y, z).</summary>
        public void setVec(float x, float y, float z)
        {
            X = x;
            Y = y;
            Z = z;
        }

        /// <summary>LLVector3::scaleVec(vec): component-wise multiply in place.</summary>
        public void scaleVec(LLVector3 vec)
        {
            X *= vec.X;
            Y *= vec.Y;
            Z *= vec.Z;
        }

        /// <summary>LLVector3::scaledVec(vec).</summary>
        public LLVector3 scaledVec(LLVector3 vec) => new LLVector3(X * vec.X, Y * vec.Y, Z * vec.Z);

        /// <summary>LLVector3::rotVec(const LLQuaternion&amp; q): *this = *this * q.</summary>
        public void rotVec(LLQuaternion q)
        {
            this = this * q;
        }

        /// <summary>LLVector3::normVec(): the same as normalize().</summary>
        public float normVec() => normalize();

        /// <summary>LLVector3::normalize(): returns the old length; a vector shorter than FP_MAG_THRESHOLD becomes zero.</summary>
        public float normalize()
        {
            float mag = MathF.Sqrt(X * X + Y * Y + Z * Z);
            if (mag > LLMathConst.FP_MAG_THRESHOLD)
            {
                float oomag = 1f / mag;
                X *= oomag;
                Y *= oomag;
                Z *= oomag;
            }
            else
            {
                X = 0f;
                Y = 0f;
                Z = 0f;
                mag = 0f;
            }
            return mag;
        }

        /// <summary>LLVector3::clamp(min, max): true if any component changed.</summary>
        public bool clamp(float min, float max)
        {
            bool ret = false;
            if (X < min) { X = min; ret = true; }
            if (Y < min) { Y = min; ret = true; }
            if (Z < min) { Z = min; ret = true; }
            if (X > max) { X = max; ret = true; }
            if (Y > max) { Y = max; ret = true; }
            if (Z > max) { Z = max; ret = true; }
            return ret;
        }

        /// <summary>v3math.h lerp(a, b, u).</summary>
        public static LLVector3 lerp(LLVector3 a, LLVector3 b, float u) =>
            new LLVector3(a.X + (b.X - a.X) * u, a.Y + (b.Y - a.Y) * u, a.Z + (b.Z - a.Z) * u);

        public static float dist_vec_squared(LLVector3 a, LLVector3 b)
        {
            float x = a.X - b.X;
            float y = a.Y - b.Y;
            float z = a.Z - b.Z;
            return x * x + y * y + z * z;
        }

        /// <summary>v3math.h projected_vec(a, b): a projected onto b.</summary>
        public static LLVector3 projected_vec(LLVector3 a, LLVector3 b)
        {
            float bb = Dot(b, b);
            if (bb > LLMathConst.FP_MAG_THRESHOLD * LLMathConst.FP_MAG_THRESHOLD)
            {
                return (Dot(a, b) / bb) * b;
            }
            return zero;
        }

        /// <summary>v3math.h angle_between(a, b).</summary>
        public static float angle_between(LLVector3 a, LLVector3 b)
        {
            float ab = Dot(a, b);
            if (ab == -0.0f)
            {
                ab = 0.0f;
            }
            LLVector3 c = Cross(a, b);
            return MathF.Atan2(c.length(), ab);
        }

        public bool Equals(LLVector3 o) => X == o.X && Y == o.Y && Z == o.Z;
        public override bool Equals(object obj) => obj is LLVector3 o && Equals(o);
        public override int GetHashCode() => HashCode.Combine(X, Y, Z);
        public static bool operator ==(LLVector3 a, LLVector3 b) => a.Equals(b);
        public static bool operator !=(LLVector3 a, LLVector3 b) => !a.Equals(b);
        public override string ToString() => $"<{X}, {Y}, {Z}>";
    }

    /// <summary>v3dmath.h LLVector3d (global positions).</summary>
    public struct LLVector3d
    {
        public double X, Y, Z;

        public LLVector3d(double x, double y, double z)
        {
            X = x;
            Y = y;
            Z = z;
        }

        public LLVector3d(LLVector3 v)
        {
            X = v.X;
            Y = v.Y;
            Z = v.Z;
        }

        public static readonly LLVector3d zero = new LLVector3d(0.0, 0.0, 0.0);

        public double this[int i]
        {
            get => i == 0 ? X : (i == 1 ? Y : Z);
            set
            {
                if (i == 0) X = value;
                else if (i == 1) Y = value;
                else Z = value;
            }
        }

        public static LLVector3d operator +(LLVector3d a, LLVector3d b) => new LLVector3d(a.X + b.X, a.Y + b.Y, a.Z + b.Z);
        public static LLVector3d operator -(LLVector3d a, LLVector3d b) => new LLVector3d(a.X - b.X, a.Y - b.Y, a.Z - b.Z);
        public static LLVector3d operator -(LLVector3d a) => new LLVector3d(-a.X, -a.Y, -a.Z);
        public static LLVector3d operator *(LLVector3d a, double k) => new LLVector3d(a.X * k, a.Y * k, a.Z * k);
        public static LLVector3d operator *(double k, LLVector3d a) => new LLVector3d(a.X * k, a.Y * k, a.Z * k);

        /// <summary>operator/(a, k) (v3dmath.h): multiplies by 1/k.</summary>
        public static LLVector3d operator /(LLVector3d a, double k)
        {
            double t = 1.0 / k;
            return new LLVector3d(a.X * t, a.Y * t, a.Z * t);
        }

        /// <summary>operator*(LLVector3d, LLMatrix3) (m3math.cpp).</summary>
        public static LLVector3d operator *(LLVector3d a, LLMatrix3 b) => new LLVector3d(
            a.X * b.M00 + a.Y * b.M10 + a.Z * b.M20,
            a.X * b.M01 + a.Y * b.M11 + a.Z * b.M21,
            a.X * b.M02 + a.Y * b.M12 + a.Z * b.M22);

        public double magVec() => Math.Sqrt(X * X + Y * Y + Z * Z);

        public double magVecSquared() => X * X + Y * Y + Z * Z;

        public bool isExactlyZero() => X == 0.0 && Y == 0.0 && Z == 0.0;

        /// <summary>LLVector3d::isNull(): squared length below F_APPROXIMATELY_ZERO.</summary>
        public bool isNull() => LLMathConst.F_APPROXIMATELY_ZERO > X * X + Y * Y + Z * Z;

        public void clear()
        {
            X = 0.0;
            Y = 0.0;
            Z = 0.0;
        }

        /// <summary>
        /// LLVector3d::normalize() (also normVec()): the magnitude is computed through an F32 cast, as v3dmath.h does
        /// "for numerical stability"; returns it.
        /// </summary>
        public double normalize()
        {
            double mag = (float)Math.Sqrt(X * X + Y * Y + Z * Z);
            if (mag > LLMathConst.FP_MAG_THRESHOLD)
            {
                double oomag = 1.0 / mag;
                X *= oomag;
                Y *= oomag;
                Z *= oomag;
            }
            else
            {
                X = 0.0;
                Y = 0.0;
                Z = 0.0;
                mag = 0;
            }
            return mag;
        }

        /// <summary>LLVector3d::rotVec(F64 angle, F64 x, F64 y, F64 z) (v3dmath.cpp).</summary>
        public void rotVec(double angle, double x, double y, double z)
        {
            var vec = new LLVector3d(x, y, z);
            if (!vec.isExactlyZero() && angle != 0.0)
            {
                this = this * LLMatrix3.FromAngleAxis((float)angle, new LLVector3(vec));
            }
        }

        /// <summary>LLVector3d::rotVec(F64 angle, const LLVector3d&amp; vec) (v3dmath.cpp).</summary>
        public void rotVec(double angle, LLVector3d vec)
        {
            if (!vec.isExactlyZero() && angle != 0.0)
            {
                this = this * LLMatrix3.FromAngleAxis((float)angle, new LLVector3(vec));
            }
        }

        /// <summary>v3dmath.h lerp(a, b, u).</summary>
        public static LLVector3d lerp(LLVector3d a, LLVector3d b, double u) =>
            new LLVector3d(a.X + (b.X - a.X) * u, a.Y + (b.Y - a.Y) * u, a.Z + (b.Z - a.Z) * u);

        public static double dist_vec_squared(LLVector3d a, LLVector3d b)
        {
            double x = a.X - b.X;
            double y = a.Y - b.Y;
            double z = a.Z - b.Z;
            return x * x + y * y + z * z;
        }

        public bool Equals(LLVector3d o) => X == o.X && Y == o.Y && Z == o.Z;
        public override bool Equals(object obj) => obj is LLVector3d o && Equals(o);
        public override int GetHashCode() => HashCode.Combine(X, Y, Z);
        public static bool operator ==(LLVector3d a, LLVector3d b) => a.Equals(b);
        public static bool operator !=(LLVector3d a, LLVector3d b) => !a.Equals(b);
        public override string ToString() => $"<{X}, {Y}, {Z}>";
    }

    /// <summary>v4math.h LLVector4 (only what the camera's collide plane uses).</summary>
    public struct LLVector4
    {
        public float X, Y, Z, W;

        public LLVector4(float x, float y, float z, float w)
        {
            X = x;
            Y = y;
            Z = z;
            W = w;
        }

        public bool isExactlyZero() => X == 0f && Y == 0f && Z == 0f && W == 0f;

        public void clearVec()
        {
            X = 0f;
            Y = 0f;
            Z = 0f;
            W = 0f;
        }
    }

    /// <summary>
    /// llquaternion.h LLQuaternion: x, y, z, w with Linden's conventions (row vectors: v * q rotates v by q, and
    /// a * b is "a, then b").
    /// </summary>
    public struct LLQuaternion
    {
        public float X, Y, Z, W;

        public static readonly LLQuaternion DEFAULT = new LLQuaternion(0f, 0f, 0f, 1f);

        public LLQuaternion(float x, float y, float z, float w)
        {
            X = x;
            Y = y;
            Z = z;
            W = w;
        }

        /// <summary>LLQuaternion(x_axis, y_axis, z_axis): the rotation whose matrix rows are these axes.</summary>
        public static LLQuaternion FromAxes(LLVector3 x_axis, LLVector3 y_axis, LLVector3 z_axis)
        {
            var mat = new LLMatrix3(x_axis, y_axis, z_axis);
            LLQuaternion q = mat.quaternion();
            q.normalize();
            return q;
        }

        /// <summary>LLQuaternion(const LLMatrix3&amp;): mat.quaternion(), normalized.</summary>
        public static LLQuaternion FromMatrix(LLMatrix3 mat)
        {
            LLQuaternion q = mat.quaternion();
            q.normalize();
            return q;
        }

        /// <summary>LLQuaternion(const LLMatrix4&amp;): mat.quaternion(), normalized.</summary>
        public static LLQuaternion FromMatrix(LLMatrix4 mat)
        {
            LLQuaternion q = mat.quaternion();
            q.normalize();
            return q;
        }

        /// <summary>LLQuaternion::isFinite().</summary>
        public bool isFinite() => float.IsFinite(X) && float.IsFinite(Y) && float.IsFinite(Z) && float.IsFinite(W);

        /// <summary>LLQuaternion::isIdentity().</summary>
        public bool isIdentity() => X == 0f && Y == 0f && Z == 0f && W == 1f;

        /// <summary>LLQuaternion::loadIdentity().</summary>
        public void loadIdentity()
        {
            X = 0f;
            Y = 0f;
            Z = 0f;
            W = 1f;
        }

        /// <summary>LLQuaternion::packToVector3() (llquaternion.cpp).</summary>
        public LLVector3 packToVector3()
        {
            float x = X;
            float y = Y;
            float z = Z;
            float w = W;
            float mag = MathF.Sqrt(x * x + y * y + z * z + w * w);
            if (mag > LLMathConst.FP_MAG_THRESHOLD)
            {
                x /= mag;
                y /= mag;
                z /= mag;
            }
            if (W >= 0)
            {
                return new LLVector3(x, y, z);
            }
            return new LLVector3(-x, -y, -z);
        }

        /// <summary>LLQuaternion::unpackFromVector3(vec) (llquaternion.cpp).</summary>
        public void unpackFromVector3(LLVector3 vec)
        {
            X = vec.X;
            Y = vec.Y;
            Z = vec.Z;
            float t = 1f - vec.magVecSquared();
            if (t > 0)
            {
                W = MathF.Sqrt(t);
            }
            else
            {
                W = 0;
            }
        }

        /// <summary>LLQuaternion::Order.</summary>
        public enum Order
        {
            XYZ = 0,
            YZX = 1,
            ZXY = 2,
            XZY = 3,
            YXZ = 4,
            ZYX = 5
        }

        /// <summary>mayaQ(xRot, yRot, zRot, order) (llquaternion.cpp): three rotations in degrees in the given order.</summary>
        public static LLQuaternion mayaQ(float xRot, float yRot, float zRot, Order order)
        {
            LLQuaternion xQ = AngleAxis(xRot * LLMathConst.DEG_TO_RAD, new LLVector3(1.0f, 0.0f, 0.0f));
            LLQuaternion yQ = AngleAxis(yRot * LLMathConst.DEG_TO_RAD, new LLVector3(0.0f, 1.0f, 0.0f));
            LLQuaternion zQ = AngleAxis(zRot * LLMathConst.DEG_TO_RAD, new LLVector3(0.0f, 0.0f, 1.0f));
            LLQuaternion ret = DEFAULT;
            switch (order)
            {
                case Order.XYZ:
                    ret = xQ * yQ * zQ;
                    break;
                case Order.YZX:
                    ret = yQ * zQ * xQ;
                    break;
                case Order.ZXY:
                    ret = zQ * xQ * yQ;
                    break;
                case Order.XZY:
                    ret = xQ * zQ * yQ;
                    break;
                case Order.YXZ:
                    ret = yQ * xQ * zQ;
                    break;
                case Order.ZYX:
                    ret = zQ * yQ * xQ;
                    break;
            }
            return ret;
        }

        /// <summary>StringToOrder(str) (llquaternion.cpp): the first three characters, either case; XYZ otherwise.</summary>
        public static Order StringToOrder(string str)
        {
            string s = str.Length >= 3 ? str.Substring(0, 3) : str;
            if (s == "XYZ" || s == "xyz") return Order.XYZ;
            if (s == "YZX" || s == "yzx") return Order.YZX;
            if (s == "ZXY" || s == "zxy") return Order.ZXY;
            if (s == "XZY" || s == "xzy") return Order.XZY;
            if (s == "YXZ" || s == "yxz") return Order.YXZ;
            if (s == "ZYX" || s == "zyx") return Order.ZYX;
            return Order.XYZ;
        }

        /// <summary>operator~(a): the conjugate (the inverse of a unit quaternion).</summary>
        public static LLQuaternion operator ~(LLQuaternion a) => new LLQuaternion(-a.X, -a.Y, -a.Z, a.W);

        /// <summary>LLQuaternion::shortestArc(a, b) (llquaternion.cpp): the shortest rotation from a to b.</summary>
        public static LLQuaternion shortestArc(LLVector3 a, LLVector3 b)
        {
            float ab = LLVector3.Dot(a, b);
            LLVector3 c = LLVector3.Cross(a, b);
            float cc = LLVector3.Dot(c, c);
            if (ab * ab + cc != 0f)
            {
                if (cc > 0.0f)
                {
                    float s = MathF.Sqrt(ab * ab + cc) + ab;
                    float m = 1.0f / MathF.Sqrt(cc + s * s);
                    return new LLQuaternion(c.X * m, c.Y * m, c.Z * m, s * m);
                }
                if (ab < 0.0f)
                {
                    c = a - b;
                    float m = MathF.Sqrt(c.X * c.X + c.Y * c.Y);
                    if (m > LLMathConst.FP_MAG_THRESHOLD)
                    {
                        return new LLQuaternion(-c.Y / m, c.X / m, 0.0f, 0.0f);
                    }
                    return new LLQuaternion(1.0f, 0.0f, 0.0f, 0.0f);
                }
            }
            return DEFAULT;
        }

        /// <summary>LLQuaternion::getAngleAxis(F32* angle, LLVector3&amp; vec) (llquaternion.cpp).</summary>
        public void getAngleAxis(out float angle, out LLVector3 vec)
        {
            float v = MathF.Sqrt(X * X + Y * Y + Z * Z);
            if (v > LLMathConst.FP_MAG_THRESHOLD)
            {
                float oomag = 1.0f / v;
                float w = W;
                if (W < 0.0f)
                {
                    w = -w;
                    oomag = -oomag;
                }
                vec = new LLVector3(X * oomag, Y * oomag, Z * oomag);
                angle = 2.0f * MathF.Atan2(v, w);
            }
            else
            {
                angle = 0.0f;
                vec = new LLVector3(0.0f, 0.0f, 1.0f);
            }
        }

        /// <summary>operator*(a, b) (llquaternion.cpp).</summary>
        public static LLQuaternion operator *(LLQuaternion a, LLQuaternion b) => new LLQuaternion(
            b.W * a.X + b.X * a.W + b.Y * a.Z - b.Z * a.Y,
            b.W * a.Y + b.Y * a.W + b.Z * a.X - b.X * a.Z,
            b.W * a.Z + b.Z * a.W + b.X * a.Y - b.Y * a.X,
            b.W * a.W - b.X * a.X - b.Y * a.Y - b.Z * a.Z);

        /// <summary>operator*(LLVector3 a, LLQuaternion rot): a rotated by rot.</summary>
        public static LLVector3 operator *(LLVector3 a, LLQuaternion rot)
        {
            float rw = -rot.X * a.X - rot.Y * a.Y - rot.Z * a.Z;
            float rx = rot.W * a.X + rot.Y * a.Z - rot.Z * a.Y;
            float ry = rot.W * a.Y + rot.Z * a.X - rot.X * a.Z;
            float rz = rot.W * a.Z + rot.X * a.Y - rot.Y * a.X;

            float nx = -rw * rot.X + rx * rot.W - ry * rot.Z + rz * rot.Y;
            float ny = -rw * rot.Y + ry * rot.W - rz * rot.X + rx * rot.Z;
            float nz = -rw * rot.Z + rz * rot.W - rx * rot.Y + ry * rot.X;
            return new LLVector3(nx, ny, nz);
        }

        /// <summary>operator*(LLVector3d a, LLQuaternion rot).</summary>
        public static LLVector3d operator *(LLVector3d a, LLQuaternion rot)
        {
            double rw = -rot.X * a.X - rot.Y * a.Y - rot.Z * a.Z;
            double rx = rot.W * a.X + rot.Y * a.Z - rot.Z * a.Y;
            double ry = rot.W * a.Y + rot.Z * a.X - rot.X * a.Z;
            double rz = rot.W * a.Z + rot.X * a.Y - rot.Y * a.X;

            double nx = -rw * rot.X + rx * rot.W - ry * rot.Z + rz * rot.Y;
            double ny = -rw * rot.Y + ry * rot.W - rz * rot.X + rx * rot.Z;
            double nz = -rw * rot.Z + rz * rot.W - rx * rot.Y + ry * rot.X;
            return new LLVector3d(nx, ny, nz);
        }

        /// <summary>LLQuaternion::setQuat(angle, vec) (also setAngleAxis): normalizes vec itself.</summary>
        public static LLQuaternion AngleAxis(float angle, LLVector3 vec)
        {
            float mag = MathF.Sqrt(vec.X * vec.X + vec.Y * vec.Y + vec.Z * vec.Z);
            if (mag > LLMathConst.FP_MAG_THRESHOLD)
            {
                angle *= 0.5f;
                float c = MathF.Cos(angle);
                float s = MathF.Sin(angle) / mag;
                return new LLQuaternion(vec.X * s, vec.Y * s, vec.Z * s, c);
            }
            return DEFAULT;
        }

        /// <summary>LLQuaternion::normalize(): returns the old magnitude.</summary>
        public float normalize()
        {
            float mag = MathF.Sqrt(X * X + Y * Y + Z * Z + W * W);
            if (mag > LLMathConst.FP_MAG_THRESHOLD)
            {
                if (MathF.Abs(1f - mag) > LLMathConst.ONE_PART_IN_A_MILLION)
                {
                    float oomag = 1f / mag;
                    X *= oomag;
                    Y *= oomag;
                    Z *= oomag;
                    W *= oomag;
                }
            }
            else
            {
                X = 0f;
                Y = 0f;
                Z = 0f;
                W = 1f;
            }
            return mag;
        }

        public static float dot(LLQuaternion a, LLQuaternion b) => a.X * b.X + a.Y * b.Y + a.Z * b.Z + a.W * b.W;

        /// <summary>lerp(t, p, q) (llquaternion.cpp, the normalizing one).</summary>
        public static LLQuaternion lerp(float t, LLQuaternion p, LLQuaternion q)
        {
            float inv_t = 1f - t;
            var r = new LLQuaternion(
                t * q.X + (inv_t * p.X),
                t * q.Y + (inv_t * p.Y),
                t * q.Z + (inv_t * p.Z),
                t * q.W + (inv_t * p.W));
            r.normalize();
            return r;
        }

        /// <summary>slerp(u, a, b) (llquaternion.cpp).</summary>
        public static LLQuaternion slerp(float u, LLQuaternion a, LLQuaternion b)
        {
            float cos_t = a.X * b.X + a.Y * b.Y + a.Z * b.Z + a.W * b.W;
            bool bflip;
            if (cos_t < 0.0f)
            {
                cos_t = -cos_t;
                bflip = true;
            }
            else
            {
                bflip = false;
            }

            float alpha;
            float beta;
            if (1.0f - cos_t < 0.00001f)
            {
                beta = 1.0f - u;
                alpha = u;
            }
            else
            {
                float theta = MathF.Acos(cos_t);
                float sin_t = MathF.Sin(theta);
                beta = MathF.Sin(theta - u * theta) / sin_t;
                alpha = MathF.Sin(u * theta) / sin_t;
            }

            if (bflip)
            {
                beta = -beta;
            }

            return new LLQuaternion(
                beta * a.X + alpha * b.X,
                beta * a.Y + alpha * b.Y,
                beta * a.Z + alpha * b.Z,
                beta * a.W + alpha * b.W);
        }

        /// <summary>nlerp(t, a, b): lerp whenever possible.</summary>
        public static LLQuaternion nlerp(float t, LLQuaternion a, LLQuaternion b) =>
            dot(a, b) < 0f ? slerp(t, a, b) : lerp(t, a, b);

        /// <summary>LLQuaternion::getMatrix3().</summary>
        public LLMatrix3 getMatrix3()
        {
            float xx = X * X, xy = X * Y, xz = X * Z, xw = X * W;
            float yy = Y * Y, yz = Y * Z, yw = Y * W;
            float zz = Z * Z, zw = Z * W;
            var mat = new LLMatrix3();
            mat.M00 = 1f - 2f * (yy + zz);
            mat.M01 = 2f * (xy + zw);
            mat.M02 = 2f * (xz - yw);
            mat.M10 = 2f * (xy - zw);
            mat.M11 = 1f - 2f * (xx + zz);
            mat.M12 = 2f * (yz + xw);
            mat.M20 = 2f * (xz + yw);
            mat.M21 = 2f * (yz - xw);
            mat.M22 = 1f - 2f * (xx + yy);
            return mat;
        }

        /// <summary>LLQuaternion::getEulerAngles(roll, pitch, yaw).</summary>
        public void getEulerAngles(out float roll, out float pitch, out float yaw)
        {
            float sx = 2 * (X * W - Y * Z);
            float sy = 2 * (Y * W + X * Z);
            float ys = W * W - Y * Y;
            float xz = X * X - Z * Z;
            float cx = ys - xz;
            float cy = MathF.Sqrt(sx * sx + cx * cx);
            if (cy > LLMathConst.GIMBAL_THRESHOLD)
            {
                roll = MathF.Atan2(sx, cx);
                pitch = MathF.Atan2(sy, cy);
                yaw = MathF.Atan2(2 * (Z * W - X * Y), ys + xz);
            }
            else
            {
                if (sy > 0)
                {
                    pitch = LLMathConst.F_PI_BY_TWO;
                    yaw = 2 * MathF.Atan2(Z + X, W + Y);
                }
                else
                {
                    pitch = -LLMathConst.F_PI_BY_TWO;
                    yaw = 2 * MathF.Atan2(Z - X, W - Y);
                }
                roll = 0;
            }
        }

        public override string ToString() => $"{{{X}, {Y}, {Z}, {W}}}";
    }

    /// <summary>m3math.h LLMatrix3 (rows are the rotated axes).</summary>
    public struct LLMatrix3
    {
        public float M00, M01, M02, M10, M11, M12, M20, M21, M22;

        /// <summary>setRows(x_axis, y_axis, z_axis).</summary>
        public LLMatrix3(LLVector3 x, LLVector3 y, LLVector3 z)
        {
            M00 = x.X; M01 = x.Y; M02 = x.Z;
            M10 = y.X; M11 = y.Y; M12 = y.Z;
            M20 = z.X; M21 = z.Y; M22 = z.Z;
        }

        /// <summary>LLMatrix3(const LLQuaternion&amp;) / setRot(q): q.getMatrix3().</summary>
        public static LLMatrix3 FromQuaternion(LLQuaternion q) => q.getMatrix3();

        /// <summary>LLMatrix3(F32 angle, const LLVector3&amp; vec): setRot(LLQuaternion(angle, vec)).</summary>
        public static LLMatrix3 FromAngleAxis(float angle, LLVector3 vec) => LLQuaternion.AngleAxis(angle, vec).getMatrix3();

        /// <summary>
        /// LLMatrix3(roll, pitch, yaw) / setRot(roll, pitch, yaw) (m3math.cpp): about x by roll, then the old y by
        /// pitch, then the original z by yaw.
        /// </summary>
        public static LLMatrix3 FromEulerAngles(float roll, float pitch, float yaw)
        {
            float cx = (float)Math.Cos(roll);
            float sx = (float)Math.Sin(roll);
            float cy = (float)Math.Cos(pitch);
            float sy = (float)Math.Sin(pitch);
            float cz = (float)Math.Cos(yaw);
            float sz = (float)Math.Sin(yaw);
            float cxsy = cx * sy;
            float sxsy = sx * sy;
            var m = new LLMatrix3();
            m.M00 = cy * cz;
            m.M10 = -cy * sz;
            m.M20 = sy;
            m.M01 = sxsy * cz + cx * sz;
            m.M11 = -sxsy * sz + cx * cz;
            m.M21 = -sx * cy;
            m.M02 = -cxsy * cz + sx * sz;
            m.M12 = cxsy * sz + sx * cz;
            m.M22 = cx * cy;
            return m;
        }

        /// <summary>getFwdRow(): row 0.</summary>
        public LLVector3 getFwdRow() => new LLVector3(M00, M01, M02);

        /// <summary>getLeftRow(): row 1.</summary>
        public LLVector3 getLeftRow() => new LLVector3(M10, M11, M12);

        /// <summary>getUpRow(): row 2.</summary>
        public LLVector3 getUpRow() => new LLVector3(M20, M21, M22);

        private float Get(int r, int c) => r == 0 ? (c == 0 ? M00 : c == 1 ? M01 : M02)
                                         : r == 1 ? (c == 0 ? M10 : c == 1 ? M11 : M12)
                                                  : (c == 0 ? M20 : c == 1 ? M21 : M22);

        /// <summary>LLMatrix3::quaternion() (m3math.cpp).</summary>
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
                int[] nxt = { 1, 2, 0 };
                int i = 0;
                if (M11 > M00)
                {
                    i = 1;
                }
                if (M22 > Get(i, i))
                {
                    i = 2;
                }
                int j = nxt[i];
                int k = nxt[j];
                float s = (float)Math.Sqrt((Get(i, i) - (Get(j, j) + Get(k, k))) + 1f);
                var q = new float[4];
                q[i] = s * 0.5f;
                if (s != 0f)
                {
                    s = 0.5f / s;
                }
                q[3] = (Get(j, k) - Get(k, j)) * s;
                q[j] = (Get(i, j) + Get(j, i)) * s;
                q[k] = (Get(i, k) + Get(k, i)) * s;
                // setQuat(q): copies and normalizes
                quat = new LLQuaternion(q[0], q[1], q[2], q[3]);
                quat.normalize();
            }
            return quat;
        }
    }
}
