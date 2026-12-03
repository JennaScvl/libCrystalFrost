// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
using System;
using System.Collections.Generic;
using System.Numerics;

namespace CrystalFrost.Runtime.Manip
{
    public enum ManipDepthFunc
    {
        Always,
        LEqual,
        Greater,
    }

    public enum ManipBlend
    {
        Alpha,
        ZeroOneMinusSrcAlpha,
    }

    public sealed class ManipBatch
    {
        public bool Lines;
        public ManipDepthFunc Depth;
        public bool DepthWrite;
        public float LineWidth;
        public bool GridTexture;
        public ManipBlend Blend;
        public bool Shadow;
        public readonly List<Vector3> Positions = new List<Vector3>();
        public readonly List<LLColor4> Colors = new List<LLColor4>();
        public readonly List<Vector2> TexCoords = new List<Vector2>();

        internal bool SameState(ManipBatch o) =>
            Lines == o.Lines && Depth == o.Depth && DepthWrite == o.DepthWrite && LineWidth == o.LineWidth
            && GridTexture == o.GridTexture && Blend == o.Blend && Shadow == o.Shadow;
    }

    public enum ManipFont
    {
        SansSerif,
        SansSerifSmall,
    }

    public enum ManipTextAnchor
    {
        Left,
        Center,
        Right,
    }

    public struct ManipText
    {
        public string Text;
        public LLVector3 Position;
        public ManipFont Font;
        public ManipTextAnchor Anchor;
        public float XOffset;           // pixels
        public float YOffset;
        public LLColor4 Color;
        public bool DropShadow;
        public bool ShadowPass;
    }

    public struct ManipScreenText
    {
        public string Text;
        public float X;
        public float Y;
        public ManipFont Font;
        public LLColor4 Color;
    }

    public struct ManipScreenRect
    {
        public float X, Y, Width, Height;
        public LLColor4 Color;
        public bool Plain;
    }

    public sealed class ManipGL
    {
        public enum Mode
        {
            LINES,
            TRIANGLES,
            TRIANGLE_STRIP,
            TRIANGLE_FAN,
        }

        public readonly List<ManipBatch> Batches = new List<ManipBatch>();
        public readonly List<ManipText> Texts = new List<ManipText>();
        public readonly List<ManipScreenText> ScreenTexts = new List<ManipScreenText>();
        public readonly List<ManipScreenRect> ScreenRects = new List<ManipScreenRect>();
        public bool Hud;

        private readonly Stack<Matrix4x4> _stack = new Stack<Matrix4x4>();
        private Matrix4x4 _modelview = Matrix4x4.Identity;
        private Matrix4x4 _texture = Matrix4x4.Identity;
        private readonly Stack<Matrix4x4> _textureStack = new Stack<Matrix4x4>();
        private bool _textureMode;

        private LLColor4 _color = LLColor4.white;
        private Vector2 _texCoord;
        private Mode _mode;
        private bool _inBegin;
        private readonly List<Vector3> _verts = new List<Vector3>();
        private readonly List<LLColor4> _colors = new List<LLColor4>();
        private readonly List<Vector2> _uvs = new List<Vector2>();


        public ManipDepthFunc Depth = ManipDepthFunc.LEqual;
        public bool DepthWrite = true;
        public float LineWidth = 1f;
        public bool GridTexture;
        public ManipBlend Blend = ManipBlend.Alpha;
        public bool ShadowViewport;

        public void Clear()
        {
            Batches.Clear();
            Texts.Clear();
            ScreenTexts.Clear();
            ScreenRects.Clear();
            _stack.Clear();
            _textureStack.Clear();
            _modelview = Matrix4x4.Identity;
            _texture = Matrix4x4.Identity;
            _textureMode = false;
            _color = LLColor4.white;
            Depth = ManipDepthFunc.LEqual;
            DepthWrite = true;
            LineWidth = 1f;
            GridTexture = false;
            Blend = ManipBlend.Alpha;
            ShadowViewport = false;
            _inBegin = false;
        }

        public DepthScope DepthTest(bool enabled, bool write = true, ManipDepthFunc func = ManipDepthFunc.LEqual)
        {
            var scope = new DepthScope(this, Depth, DepthWrite);
            Depth = enabled ? func : ManipDepthFunc.Always;
            DepthWrite = enabled && write;
            return scope;
        }

        public readonly struct DepthScope : IDisposable
        {
            private readonly ManipGL _gl;
            private readonly ManipDepthFunc _depth;
            private readonly bool _write;

            public DepthScope(ManipGL gl, ManipDepthFunc depth, bool write)
            {
                _gl = gl;
                _depth = depth;
                _write = write;
            }

            public void Dispose()
            {
                _gl.Depth = _depth;
                _gl.DepthWrite = _write;
            }
        }


        public void matrixModeModelview() => _textureMode = false;
        public void matrixModeTexture() => _textureMode = true;

        public void pushMatrix()
        {
            if (_textureMode)
            {
                _textureStack.Push(_texture);
            }
            else
            {
                _stack.Push(_modelview);
            }
        }

        public void popMatrix()
        {
            if (_textureMode)
            {
                if (_textureStack.Count > 0) _texture = _textureStack.Pop();
            }
            else if (_stack.Count > 0)
            {
                _modelview = _stack.Pop();
            }
        }

        private void Apply(Matrix4x4 local)
        {
            if (_textureMode)
            {
                _texture = local * _texture;
            }
            else
            {
                _modelview = local * _modelview;
            }
        }

        public void translatef(float x, float y, float z) => Apply(Matrix4x4.CreateTranslation(x, y, z));

        public void scalef(float x, float y, float z) => Apply(Matrix4x4.CreateScale(x, y, z));

        public void rotatef(float degrees, float x, float y, float z)
        {
            var axis = new Vector3(x, y, z);
            float len = axis.Length();
            if (len < 1e-12f)
            {
                return;
            }
            Apply(Matrix4x4.CreateFromAxisAngle(axis / len, degrees * LLMathConst.DEG_TO_RAD));
        }

        public void rotate(LLQuaternion q)
        {
            q.getAngleAxis(out float angle, out LLVector3 axis);
            rotatef(angle * LLMathConst.RAD_TO_DEG, axis.X, axis.Y, axis.Z);
        }

        public LLVector3 Transform(LLVector3 v)
        {
            Vector3 p = Vector3.Transform(new Vector3(v.X, v.Y, v.Z), _modelview);
            return new LLVector3(p.X, p.Y, p.Z);
        }


        public void color4f(float r, float g, float b, float a) => _color = new LLColor4(r, g, b, a);
        public void color4fv(LLColor4 c) => _color = c;
        public void diffuseColor4fv(LLColor4 c) => _color = c;
        public void texCoord2f(float u, float v) => _texCoord = new Vector2(u, v);

        public void begin(Mode mode)
        {
            _mode = mode;
            _inBegin = true;
            _verts.Clear();
            _colors.Clear();
            _uvs.Clear();
        }

        public void vertex3f(float x, float y, float z)
        {
            Vector3 p = Vector3.Transform(new Vector3(x, y, z), _modelview);
            _verts.Add(p);
            _colors.Add(_color);
            Vector3 uv = Vector3.Transform(new Vector3(_texCoord.X, _texCoord.Y, 0f), _texture);
            _uvs.Add(new Vector2(uv.X, uv.Y));
        }

        public void vertex3fv(LLVector3 v) => vertex3f(v.X, v.Y, v.Z);

        public void end()
        {
            if (!_inBegin)
            {
                return;
            }
            _inBegin = false;
            bool lines = _mode == Mode.LINES;
            ManipBatch batch = Current(lines);
            switch (_mode)
            {
                case Mode.LINES:
                    for (int i = 0; i + 1 < _verts.Count; i += 2)
                    {
                        Add(batch, i);
                        Add(batch, i + 1);
                    }
                    break;
                case Mode.TRIANGLES:
                    for (int i = 0; i + 2 < _verts.Count; i += 3)
                    {
                        Add(batch, i);
                        Add(batch, i + 1);
                        Add(batch, i + 2);
                    }
                    break;
                case Mode.TRIANGLE_STRIP:
                    for (int i = 0; i + 2 < _verts.Count; i++)
                    {
                        Add(batch, i);
                        Add(batch, i + 1);
                        Add(batch, i + 2);
                    }
                    break;
                case Mode.TRIANGLE_FAN:
                    for (int i = 1; i + 1 < _verts.Count; i++)
                    {
                        Add(batch, 0);
                        Add(batch, i);
                        Add(batch, i + 1);
                    }
                    break;
            }
        }

        private void Add(ManipBatch batch, int i)
        {
            batch.Positions.Add(_verts[i]);
            batch.Colors.Add(_colors[i]);
            batch.TexCoords.Add(_uvs[i]);
        }

        private ManipBatch Current(bool lines)
        {
            var want = new ManipBatch
            {
                Lines = lines,
                Depth = Depth,
                DepthWrite = DepthWrite,
                LineWidth = lines ? LineWidth : 0f,
                GridTexture = GridTexture && !lines,
                Blend = Blend,
                Shadow = ShadowViewport,
            };
            if (Batches.Count > 0 && Batches[Batches.Count - 1].SameState(want))
            {
                return Batches[Batches.Count - 1];
            }
            Batches.Add(want);
            return want;
        }


        public void hudText(string text, LLVector3 pos, ManipFont font, ManipTextAnchor anchor, float x_offset, float y_offset,
            LLColor4 color, bool drop_shadow)
        {
            Texts.Add(new ManipText
            {
                Text = text,
                Position = Transform(pos),
                Font = font,
                Anchor = anchor,
                XOffset = x_offset,
                YOffset = y_offset,
                Color = color,
                DropShadow = drop_shadow,
                ShadowPass = ShadowViewport,
            });
        }

        public void screenText(string text, float x, float y, ManipFont font, LLColor4 color) =>
            ScreenTexts.Add(new ManipScreenText { Text = text, X = x, Y = y, Font = font, Color = color });

        public void screenRect(float x, float y, float width, float height, LLColor4 color) =>
            ScreenRects.Add(new ManipScreenRect { X = x, Y = y, Width = width, Height = height, Color = color });

        public void rect2d(int left, int top, int right, int bottom, LLColor4 color, bool filled = true)
        {
            if (filled)
            {
                ScreenRects.Add(new ManipScreenRect { X = left, Y = bottom, Width = right - left, Height = top - bottom, Color = color, Plain = true });
                return;
            }
            top--;
            right--;
            int w = Math.Max(right - left, 0), h = Math.Max(top - bottom, 0);
            ScreenRects.Add(new ManipScreenRect { X = left, Y = bottom, Width = 1, Height = h + 1, Color = color, Plain = true });
            ScreenRects.Add(new ManipScreenRect { X = right, Y = bottom, Width = 1, Height = h + 1, Color = color, Plain = true });
            ScreenRects.Add(new ManipScreenRect { X = left, Y = bottom, Width = w + 1, Height = 1, Color = color, Plain = true });
            ScreenRects.Add(new ManipScreenRect { X = left, Y = top, Width = w + 1, Height = 1, Color = color, Plain = true });
        }


        public void cone(int sides = 12)
        {
            begin(Mode.TRIANGLE_FAN);
            vertex3f(0, 0, 0);
            for (int i = 0; i < sides; i++)
            {
                float a = (float)i / sides * LLMathConst.F_PI * 2f;
                float x = MathF.Cos(a) * 0.5f;
                float y = MathF.Sin(a) * 0.5f;
                vertex3f(x, y, -.5f);
            }
            vertex3f(MathF.Cos(0f) * 0.5f, MathF.Sin(0f) * 0.5f, -0.5f);
            end();

            begin(Mode.TRIANGLE_FAN);
            vertex3f(0f, 0f, 0.5f);
            for (int i = 0; i < sides; i++)
            {
                float a = (float)i / sides * LLMathConst.F_PI * 2f;
                float x = MathF.Cos(a) * 0.5f;
                float y = MathF.Sin(a) * 0.5f;
                vertex3f(x, y, -0.5f);
            }
            vertex3f(MathF.Cos(0f) * 0.5f, MathF.Sin(0f) * 0.5f, -0.5f);
            end();
        }
    }
}
