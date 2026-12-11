// Part of libcrystalfrost (LGPL 2.1). Translated from Firestorm's indra/llmessage/lldatapacker.cpp/.h
// (LLDataPackerBinaryBuffer, the unpack side LLKeyframeMotion::deserialize uses), little-endian as htolememcpy.

using System;

namespace CrystalFrost.Runtime.Character
{
    /// <summary>
    /// lldatapacker.h LLDataPackerBinaryBuffer over a byte array (read side). Every unpack verifies the remaining
    /// length first (verifyLength) and returns false, consuming nothing, if the field does not fit.
    /// </summary>
    public sealed class LLDataPackerBinaryBuffer
    {
        private readonly byte[] mBufferp;
        private readonly int mBufferSize;
        private int mCurBufferp;
        private readonly bool mWriteEnabled;

        public LLDataPackerBinaryBuffer(byte[] bufferp, int size)
        {
            mBufferp = bufferp;
            mBufferSize = size;
            mCurBufferp = 0;
            mWriteEnabled = true;
        }

        public int getCurrentSize() => mCurBufferp;
        public int getBufferSize() => mBufferSize;
        public bool hasNext() => getCurrentSize() < getBufferSize();

        private bool verifyLength(int data_size, string name)
        {
            if (mWriteEnabled && mCurBufferp > mBufferSize - data_size)
            {
                LLCharacterLog.warn("Buffer overflow in BinaryBuffer length verify, field name " + name + "!");
                return false;
            }
            return true;
        }

        /// <summary>
        /// unpackString(value, name): a NUL-terminated string. CF-DEVIATION: Firestorm's strlen runs past an
        /// unterminated buffer; here the scan stops at the end, so an unterminated string fails verifyLength.
        /// Bytes map 1:1 to chars (Latin-1), keeping std::string's byte-wise comparisons.
        /// </summary>
        public bool unpackString(out string value, string name)
        {
            value = "";
            int end = mCurBufferp;
            while (end < mBufferSize && mBufferp[end] != 0)
            {
                end++;
            }
            int length = end - mCurBufferp + 1;
            if (!verifyLength(length, name))
            {
                return false;
            }
            var chars = new char[length - 1];
            for (int i = 0; i < chars.Length; i++)
            {
                chars[i] = (char)mBufferp[mCurBufferp + i];
            }
            value = new string(chars);
            mCurBufferp += length;
            return true;
        }

        public bool unpackBinaryDataFixed(byte[] value, int size, string name)
        {
            if (!verifyLength(size, name))
            {
                return false;
            }
            Buffer.BlockCopy(mBufferp, mCurBufferp, value, 0, size);
            mCurBufferp += size;
            return true;
        }

        public bool unpackU8(out byte value, string name)
        {
            value = 0;
            if (!verifyLength(1, name))
            {
                return false;
            }
            value = mBufferp[mCurBufferp];
            mCurBufferp++;
            return true;
        }

        public bool unpackU16(out ushort value, string name)
        {
            value = 0;
            if (!verifyLength(2, name))
            {
                return false;
            }
            value = (ushort)(mBufferp[mCurBufferp] | (mBufferp[mCurBufferp + 1] << 8));
            mCurBufferp += 2;
            return true;
        }

        public bool unpackU32(out uint value, string name)
        {
            value = 0;
            if (!verifyLength(4, name))
            {
                return false;
            }
            value = BitConverter.ToUInt32(mBufferp, mCurBufferp);
            if (!BitConverter.IsLittleEndian)
            {
                value = (value >> 24) | ((value >> 8) & 0xFF00) | ((value << 8) & 0xFF0000) | (value << 24);
            }
            mCurBufferp += 4;
            return true;
        }

        public bool unpackS32(out int value, string name)
        {
            bool ok = unpackU32(out uint v, name);
            value = (int)v;
            return ok;
        }

        public bool unpackF32(out float value, string name)
        {
            bool ok = unpackU32(out uint v, name);
            value = BitConverter.Int32BitsToSingle((int)v);
            return ok;
        }

        public bool unpackVector3(out LLVector3 value, string name)
        {
            value = default;
            if (!verifyLength(12, name))
            {
                return false;
            }
            unpackF32(out float x, name);
            unpackF32(out float y, name);
            unpackF32(out float z, name);
            value = new LLVector3(x, y, z);
            return true;
        }
    }
}
