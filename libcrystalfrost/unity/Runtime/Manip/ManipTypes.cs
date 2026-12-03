// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
using System;
using System.Collections.Generic;

namespace CrystalFrost.Runtime.Manip
{
    public enum EManipPart
    {
        LL_NO_PART = 0,

        // Translation
        LL_X_ARROW,
        LL_Y_ARROW,
        LL_Z_ARROW,

        LL_YZ_PLANE,
        LL_XZ_PLANE,
        LL_XY_PLANE,

        // Scale
        LL_CORNER_NNN,
        LL_CORNER_NNP,
        LL_CORNER_NPN,
        LL_CORNER_NPP,
        LL_CORNER_PNN,
        LL_CORNER_PNP,
        LL_CORNER_PPN,
        LL_CORNER_PPP,

        // Faces
        LL_FACE_POSZ,
        LL_FACE_POSX,
        LL_FACE_POSY,
        LL_FACE_NEGX,
        LL_FACE_NEGY,
        LL_FACE_NEGZ,

        // Edges
        LL_EDGE_NEGX_NEGY,
        LL_EDGE_NEGX_POSY,
        LL_EDGE_POSX_NEGY,
        LL_EDGE_POSX_POSY,

        LL_EDGE_NEGY_NEGZ,
        LL_EDGE_NEGY_POSZ,
        LL_EDGE_POSY_NEGZ,
        LL_EDGE_POSY_POSZ,

        LL_EDGE_NEGZ_NEGX,
        LL_EDGE_NEGZ_POSX,
        LL_EDGE_POSZ_NEGX,
        LL_EDGE_POSZ_POSX,

        // Rotation Manip
        LL_ROT_GENERAL,
        LL_ROT_X,
        LL_ROT_Y,
        LL_ROT_Z,
        LL_ROT_ROLL,

        LL_ARROW_MIN = LL_X_ARROW,
        LL_ARROW_MAX = LL_Z_ARROW,
        LL_CORNER_MIN = LL_CORNER_NNN,
        LL_CORNER_MAX = LL_CORNER_PPP,
        LL_FACE_MIN = LL_FACE_POSZ,
        LL_FACE_MAX = LL_FACE_NEGZ,
        LL_EDGE_MIN = LL_EDGE_NEGX_NEGY,
        LL_EDGE_MAX = LL_EDGE_POSZ_POSX,
    }

    public enum ESelectType
    {
        SELECT_TYPE_WORLD = 0,
        SELECT_TYPE_ATTACHMENT = 1,
        SELECT_TYPE_HUD = 2,
    }

    public enum EGridMode
    {
        GRID_MODE_WORLD = 0,
        GRID_MODE_LOCAL = 1,
        GRID_MODE_REF_OBJECT = 2,
    }

    public struct LLVector2
    {
        public float X, Y;

        public LLVector2(float x, float y)
        {
            X = x;
            Y = y;
        }

        public void setVec(float x, float y)
        {
            X = x;
            Y = y;
        }

        public float magVec() => MathF.Sqrt(X * X + Y * Y);
        public float magVecSquared() => X * X + Y * Y;

        public float normVec()
        {
            float mag = MathF.Sqrt(X * X + Y * Y);
            if (mag > LLMathConst.FP_MAG_THRESHOLD)
            {
                float oomag = 1f / mag;
                X *= oomag;
                Y *= oomag;
            }
            else
            {
                X = 0f;
                Y = 0f;
                mag = 0f;
            }
            return mag;
        }

        public static LLVector2 operator +(LLVector2 a, LLVector2 b) => new LLVector2(a.X + b.X, a.Y + b.Y);
        public static LLVector2 operator -(LLVector2 a, LLVector2 b) => new LLVector2(a.X - b.X, a.Y - b.Y);
        public static LLVector2 operator *(LLVector2 a, float k) => new LLVector2(a.X * k, a.Y * k);
        public static float operator *(LLVector2 a, LLVector2 b) => a.X * b.X + a.Y * b.Y;
    }

    public struct LLColor4
    {
        public float R, G, B, A;

        public LLColor4(float r, float g, float b, float a = 1f)
        {
            R = r;
            G = g;
            B = b;
            A = a;
        }

        public static readonly LLColor4 black = new LLColor4(0f, 0f, 0f, 1f);
        public static readonly LLColor4 white = new LLColor4(1f, 1f, 1f, 1f);

        public void setVec(float r, float g, float b, float a)
        {
            R = r;
            G = g;
            B = b;
            A = a;
        }

        public float this[int i]
        {
            get => i switch { 0 => R, 1 => G, 2 => B, _ => A };
            set
            {
                switch (i)
                {
                    case 0: R = value; break;
                    case 1: G = value; break;
                    case 2: B = value; break;
                    default: A = value; break;
                }
            }
        }

        public static LLColor4 operator *(LLColor4 a, float k) => new LLColor4(a.R * k, a.G * k, a.B * k, a.A * k);
    }

    public sealed class ManipState
    {
        public string Tool = "";
        public bool GuidelinesOnly;
        public ESelectType SelectType;
        public float HudZoom = 1f;
        public int Count;
        public int RootCount;
        public bool IsAttachment;
        public bool NoIndividual = true;
        public bool CanMove;
        public LLVector3 Pivot;
        public LLVector3 SavedPivot;
        public ManipBBox BBox = new ManipBBox();
        public ManipBBox SavedBBox = new ManipBBox();
        public bool HasFirstMoveable;
        public LLVector3 FirstMoveablePosition;
        public LLVector3 FirstMoveableSavedPosition;
        public bool HasRoot;
        public LLVector3 RootPositionEdit;
        public float RegionWidth = 256f;
        public LLVector3 GridOrigin;
        public LLQuaternion GridRotation = LLQuaternion.DEFAULT;
        public LLVector3 GridScale = new LLVector3(1f, 1f, 1f);
        public LLVector3 SnapGridOrigin;
        public LLQuaternion SnapGridRotation = LLQuaternion.DEFAULT;
        public LLVector3 SnapGridScale = new LLVector3(1f, 1f, 1f);
        public EGridMode GridMode;
        public LLVector3 AgentPosition;
        public float MaxDrag = -1f;
        public float MaxSelect = -1f;
        public string DecimalPoint = ".";
        public readonly Dictionary<string, bool> Bools = new Dictionary<string, bool>();
        public readonly Dictionary<string, float> Floats = new Dictionary<string, float>();
        public readonly Dictionary<string, LLColor4> Colors = new Dictionary<string, LLColor4>();
        public readonly Dictionary<string, string> Strings = new Dictionary<string, string>();
        public Dictionary<string, object> RotateExtras = new Dictionary<string, object>();
        public Dictionary<string, object> ScaleExtras = new Dictionary<string, object>();

        public static double ExtraNumber(Dictionary<string, object> map, string key, double fallback = 0.0) =>
            map != null && map.TryGetValue(key, out object o) ? ToNumber(o, fallback) : fallback;

        public static bool ExtraBool(Dictionary<string, object> map, string key, bool fallback = false) =>
            map != null && map.TryGetValue(key, out object o) && o is bool b ? b : fallback;

        public static string ExtraString(Dictionary<string, object> map, string key, string fallback = "") =>
            map != null && map.TryGetValue(key, out object o) && o is string s ? s : fallback;

        public static List<object> ExtraList(Dictionary<string, object> map, string key) =>
            map != null && map.TryGetValue(key, out object o) && o is List<object> l ? l : new List<object>();

        public static Dictionary<string, object> ExtraMap(Dictionary<string, object> map, string key) =>
            map != null && map.TryGetValue(key, out object o) && o is Dictionary<string, object> m ? m : new Dictionary<string, object>();

        public static LLVector3 ExtraVector3(object o)
        {
            if (o is List<object> l && l.Count >= 3)
            {
                return new LLVector3((float)ToNumber(l[0], 0), (float)ToNumber(l[1], 0), (float)ToNumber(l[2], 0));
            }
            return LLVector3.zero;
        }

        public static LLQuaternion ExtraQuaternion(object o)
        {
            if (o is List<object> l && l.Count >= 4)
            {
                return new LLQuaternion((float)ToNumber(l[0], 0), (float)ToNumber(l[1], 0), (float)ToNumber(l[2], 0), (float)ToNumber(l[3], 1));
            }
            return LLQuaternion.DEFAULT;
        }

        public static LLVector3 ExtraVector3(Dictionary<string, object> map, string key) =>
            map != null && map.TryGetValue(key, out object o) ? ExtraVector3(o) : LLVector3.zero;

        public static LLQuaternion ExtraQuaternion(Dictionary<string, object> map, string key) =>
            map != null && map.TryGetValue(key, out object o) ? ExtraQuaternion(o) : LLQuaternion.DEFAULT;

        private static double ToNumber(object o, double fallback) => o switch
        {
            double d => d,
            float f => f,
            int i => i,
            long n => n,
            bool b => b ? 1.0 : 0.0,
            _ => fallback,
        };

        public bool IsEmpty => string.IsNullOrEmpty(Tool) || Count == 0;

        public bool GetBOOL(string name, bool fallback = false) => Bools.TryGetValue(name, out bool b) ? b : fallback;
        public float GetF32(string name, float fallback = 0f) => Floats.TryGetValue(name, out float f) ? f : fallback;
        public int GetS32(string name, int fallback = 0) => Floats.TryGetValue(name, out float f) ? (int)f : fallback;
        public LLColor4 GetColor(string name) => Colors.TryGetValue(name, out LLColor4 c) ? c : LLColor4.white;
        public string GetString(string name) => Strings.TryGetValue(name, out string s) ? s : name;
    }

    public sealed class ManipBBox
    {
        public LLVector3 Center;
        public LLVector3 Extent;
        public LLVector3 Min;
        public LLVector3 Max;
        public LLVector3 Position;
        public LLQuaternion Rotation = LLQuaternion.DEFAULT;

        public LLVector3 getCenterAgent() => Center;
        public LLVector3 getExtentLocal() => Extent;
        public LLVector3 getMinLocal() => Min;
        public LLVector3 getMaxLocal() => Max;
        public LLVector3 getPositionAgent() => Position;
        public LLQuaternion getRotation() => Rotation;
        public LLVector3 getCenterLocal() => (Min + Max) * 0.5f;

        public LLVector3 localToAgent(LLVector3 v) => (v * Rotation) + Position;

        public LLVector3 agentToLocal(LLVector3 v) => (v - Position) * ~Rotation;

        public void CopyFrom(ManipBBox o)
        {
            Center = o.Center;
            Extent = o.Extent;
            Min = o.Min;
            Max = o.Max;
            Position = o.Position;
            Rotation = o.Rotation;
        }
    }

    public interface IManipHost
    {
        LLVector3 CameraOrigin { get; }
        LLVector3 CameraAtAxis { get; }
        LLVector3 CameraLeftAxis { get; }
        LLVector3 CameraUpAxis { get; }
        float CameraView { get; }
        float CameraAspect { get; }
        int ViewHeightInPixels { get; }
        float PixelMeterRatio { get; }
        int WorldViewWidthScaled { get; }
        int WorldViewHeightScaled { get; }
        int WorldViewHeightRaw { get; }
        float UiScale { get; }
        float FPSClamped { get; }
        double Now { get; }

        LLVector3 ProjectToNdc(LLVector3 pos_agent);

        bool ProjectPosAgentToScreen(LLVector3 pos_agent, out int x, out int y);

        LLVector3 MouseDirectionGlobal(int x, int y);

        void SetMousePositionScreen(int x, int y);

        void CameraOrbitAround(float radians);

        void Send(string tool, string action, params (string key, object value)[] fields);
    }
}
