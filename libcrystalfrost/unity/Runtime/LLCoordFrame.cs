// Part of libcrystalfrost (LGPL 2.1). Translated from Firestorm's indra/llmath/llcoordframe.cpp/.h: the subset the
// camera and agent ports use, with the same arithmetic and order of operations.

using System;

namespace CrystalFrost.Runtime
{
    /// <summary>
    /// llcoordframe.h LLCoordFrame: an origin and three axes (X at, Y left, Z up). A struct: Firestorm copies frames by
    /// value (LLCoordFrame frameCamera = *camera), and a field of this type is mutated in place by its methods.
    /// CF-DEVIATION: C# 9 structs have no parameterless constructor; use Create() for Firestorm's default frame
    /// (origin zero, identity axes). default(LLCoordFrame) has zero axes.
    /// </summary>
    public struct LLCoordFrame
    {
        public LLVector3 mOrigin;
        public LLVector3 mXAxis;
        public LLVector3 mYAxis;
        public LLVector3 mZAxis;

        /// <summary>LLCoordFrame::LLCoordFrame(): origin zero, identity axes.</summary>
        public static LLCoordFrame Create()
        {
            var f = new LLCoordFrame();
            f.reset();
            return f;
        }

        // CHECK_FINITE / CHECK_FINITE_OBJ: a non-finite frame resets (LL_WARNS cut)
        private void checkFiniteOrigin()
        {
            if (!mOrigin.isFinite())
            {
                reset();
            }
        }

        private void checkFiniteObj()
        {
            if (!isFinite())
            {
                reset();
            }
        }

        public bool isFinite() => mOrigin.isFinite() && mXAxis.isFinite() && mYAxis.isFinite() && mZAxis.isFinite();

        public void reset()
        {
            mOrigin = new LLVector3(0.0f, 0.0f, 0.0f);
            resetAxes();
        }

        public void resetAxes()
        {
            mXAxis = new LLVector3(1.0f, 0.0f, 0.0f);
            mYAxis = new LLVector3(0.0f, 1.0f, 0.0f);
            mZAxis = new LLVector3(0.0f, 0.0f, 1.0f);
        }

        public void setOrigin(LLVector3 new_origin)
        {
            mOrigin = new_origin;
            checkFiniteOrigin();
        }

        /// <summary>setAxes(x, y, z): assumes orthonormal arguments.</summary>
        public void setAxes(LLVector3 x_axis, LLVector3 y_axis, LLVector3 z_axis)
        {
            mXAxis = x_axis;
            mYAxis = y_axis;
            mZAxis = z_axis;
            checkFiniteObj();
        }

        public void setAxes(LLMatrix3 rotation_matrix)
        {
            mXAxis = rotation_matrix.getFwdRow();
            mYAxis = rotation_matrix.getLeftRow();
            mZAxis = rotation_matrix.getUpRow();
            checkFiniteObj();
        }

        public void setAxes(LLQuaternion q)
        {
            setAxes(LLMatrix3.FromQuaternion(q));
            checkFiniteObj();
        }

        public void translate(LLVector3 v)
        {
            mOrigin += v;
            checkFiniteOrigin();
        }

        public void rotate(float angle, float x, float y, float z)
        {
            rotate(LLQuaternion.AngleAxis(angle, new LLVector3(x, y, z)));
            checkFiniteObj();
        }

        public void rotate(float angle, LLVector3 rotation_axis)
        {
            rotate(LLQuaternion.AngleAxis(angle, rotation_axis));
            checkFiniteObj();
        }

        public void rotate(LLQuaternion q)
        {
            rotate(LLMatrix3.FromQuaternion(q));
            checkFiniteObj();
        }

        public void rotate(LLMatrix3 rotation_matrix)
        {
            mXAxis = mXAxis * rotation_matrix;     // rotVec(rotation_matrix)
            mYAxis = mYAxis * rotation_matrix;
            orthonormalize();
            checkFiniteObj();
        }

        // static rotate2(source, target, angle): rotate 2 normalized orthogonal vectors from source towards target
        private static void rotate2(ref LLVector3 source, ref LLVector3 target, float angle)
        {
            float sx = source.X, sy = source.Y, sz = source.Z;
            float tx = target.X, ty = target.Y, tz = target.Z;
            float c = MathF.Cos(angle), s = MathF.Sin(angle);

            source = new LLVector3(sx * c + tx * s, sy * c + ty * s, sz * c + tz * s);
            target = new LLVector3(tx * c - sx * s, ty * c - sy * s, tz * c - sz * s);
        }

        public void roll(float angle) => rotate2(ref mYAxis, ref mZAxis, angle);

        public void pitch(float angle) => rotate2(ref mZAxis, ref mXAxis, angle);

        public void yaw(float angle) => rotate2(ref mXAxis, ref mYAxis, angle);

        public LLVector3 getOrigin() => mOrigin;
        public LLVector3 getXAxis() => mXAxis;
        public LLVector3 getYAxis() => mYAxis;
        public LLVector3 getZAxis() => mZAxis;
        public LLVector3 getAtAxis() => mXAxis;
        public LLVector3 getLeftAxis() => mYAxis;
        public LLVector3 getUpAxis() => mZAxis;

        /// <summary>getQuaternion(): LLQuaternion(mXAxis, mYAxis, mZAxis).</summary>
        public LLQuaternion getQuaternion() => LLQuaternion.FromAxes(mXAxis, mYAxis, mZAxis);

        public LLVector3 rotateToLocal(LLVector3 absolute_vector) => new LLVector3(
            LLVector3.Dot(mXAxis, absolute_vector),
            LLVector3.Dot(mYAxis, absolute_vector),
            LLVector3.Dot(mZAxis, absolute_vector));

        public LLVector3 rotateToAbsolute(LLVector3 local_vector) => new LLVector3(
            mXAxis.X * local_vector.X + mYAxis.X * local_vector.Y + mZAxis.X * local_vector.Z,
            mXAxis.Y * local_vector.X + mYAxis.Y * local_vector.Y + mZAxis.Y * local_vector.Z,
            mXAxis.Z * local_vector.X + mYAxis.Z * local_vector.Y + mZAxis.Z * local_vector.Z);

        /// <summary>orthonormalize(): X renormalized, Y kept in the X-Y plane, Z = X cross Y.</summary>
        public void orthonormalize()
        {
            mXAxis.normalize();
            mYAxis -= mXAxis * LLVector3.Dot(mXAxis, mYAxis);
            mYAxis.normalize();
            mZAxis = LLVector3.Cross(mXAxis, mYAxis);
        }

        public LLVector3 transformToLocal(LLVector3 absolute_vector) => rotateToLocal(absolute_vector - mOrigin);

        public LLVector3 transformToAbsolute(LLVector3 local_vector) => rotateToAbsolute(local_vector) + mOrigin;

        /// <summary>lookDir(at, up_direction): at and up_direction presumed normalized.</summary>
        public void lookDir(LLVector3 at, LLVector3 up_direction)
        {
            LLVector3 left = LLVector3.Cross(up_direction, at);
            if (left.isNull())
            {
                // tweak lookat pos so we don't get a degenerate matrix
                var tempat = new LLVector3(at.X + 0.01f, at.Y, at.Z);
                tempat.normalize();
                left = LLVector3.Cross(up_direction, tempat);
            }
            left.normalize();

            LLVector3 up = LLVector3.Cross(at, left);

            if (at.isFinite() && left.isFinite() && up.isFinite())
            {
                setAxes(at, left, up);
            }
        }

        public void lookDir(LLVector3 xuv) => lookDir(xuv, new LLVector3(0.0f, 0.0f, 1.0f));

        public void lookAt(LLVector3 origin, LLVector3 point_of_interest, LLVector3 up_direction)
        {
            setOrigin(origin);
            LLVector3 at = point_of_interest - origin;
            at.normalize();
            lookDir(at, up_direction);
        }

        public void lookAt(LLVector3 origin, LLVector3 point_of_interest) =>
            lookAt(origin, point_of_interest, new LLVector3(0.0f, 0.0f, 1.0f));
    }
}
