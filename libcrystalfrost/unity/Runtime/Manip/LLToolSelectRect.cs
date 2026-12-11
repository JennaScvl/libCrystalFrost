// libcrystalfrost - the build tools' rectangle selection, ported from newview/lltoolselectrect.cpp and
// llglsandbox.cpp (LLToolSelectRect::handleRectangleSelection), with LLViewerCamera::setPerspective(FOR_SELECTION),
// LLCamera::sphereInFrustum / pointInFrustum, LLViewerCamera::areVertsVisible and LLSelectMgr::highlightObjectOnly's
// filters. See port/cf_select_rect.h for the library's half.
// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
// version 2.1.
//
// Where the drag starts stays in the library (the composite tools' click handling ends in
// LLToolSelectRect::handlePick, which sends "rect_begin"); from there the drag is this class's: the slop, the
// rubber band, the selection frustum and every candidate filter, against the snapshot the library sends once per
// drag (CF_EVENT_RECT_SELECT). What it does to the selection goes back on the "manip" channel (tool "select_rect").
// Firestorm culls the candidates through the regions' spatial partitions first (LLSpatialPartition::cull); here
// every object of the snapshot is a candidate, and sphereInFrustum decides as it does after the cull.
using System;
using System.Collections.Generic;

namespace CrystalFrost.Runtime.Manip
{
    /// <summary>CF_EVENT_RECT_SELECT, parsed (include/libcrystalfrost.h cf_rect_select_*).</summary>
    public sealed class RectSelectSnapshot
    {
        // cf_rect_select_header.flags
        public const uint LIMIT_DISTANCE = 0x0001;
        public const uint INCLUSIVE = 0x0002;
        public const uint OWNED_ONLY = 0x0004;
        public const uint MOVABLE_ONLY = 0x0008;
        public const uint COPYABLE_ONLY = 0x0010;
        public const uint INCLUDE_GROUP = 0x0020;
        public const uint RLV_ENABLED = 0x0040;
        public const uint RLV_BLOCKED = 0x0080;
        public const uint FARTOUCH = 0x0100;

        // cf_rect_select_object.flags
        public const uint OBJ_VOLUME = 0x0001;
        public const uint OBJ_ATTACHMENT = 0x0002;
        public const uint OBJ_SELECTED = 0x0004;
        public const uint OBJ_HIGHLIGHTED = 0x0008;
        public const uint OBJ_YOU_OWNER = 0x0010;
        public const uint OBJ_MOVE = 0x0020;
        public const uint OBJ_PERMANENT_ENFORCED = 0x0040;
        public const uint OBJ_COPY = 0x0080;
        public const uint OBJ_GROUP_OWNER = 0x0100;
        public const uint OBJ_RLV_CAN_EDIT = 0x0200;

        public const int HeaderSize = 80;
        public const int ObjectSize = 96;

        public sealed class Object
        {
            public ulong Key;
            public uint Flags;
            public int Volume;                 // index into Volumes, -1 none
            public LLVector3 PositionAgent;    // the bounding sphere's centre
            public float Radius;
            public LLVector3 WorldPosition;    // the distance limit's
            public readonly float[] Transform = new float[12];   // volume space -> agent, rows x, y, z, translation

            public bool Has(uint flag) => (Flags & flag) != 0;
        }

        public uint Serial;
        public uint Flags;
        public LLVector3 AgentPosition;
        public float MaxSelectDistance;
        public float FartouchDistance;
        public float DrawDistance;
        public float CameraNear;
        public readonly List<Object> Objects = new List<Object>();
        public readonly Dictionary<ulong, Object> ByKey = new Dictionary<ulong, Object>();
        public readonly List<float[]> Volumes = new List<float[]>();   // xyz per vertex, every face in order

        public bool Has(uint flag) => (Flags & flag) != 0;

        /// <summary>The event's bytes; null when they don't add up.</summary>
        public static RectSelectSnapshot Parse(byte[] data, int size)
        {
            if (data == null || size < HeaderSize || size > data.Length)
            {
                return null;
            }
            var s = new RectSelectSnapshot
            {
                Serial = BitConverter.ToUInt32(data, 0),
                Flags = BitConverter.ToUInt32(data, 12),
                AgentPosition = Vec3(data, 16),
                MaxSelectDistance = BitConverter.ToSingle(data, 28),
                FartouchDistance = BitConverter.ToSingle(data, 32),
                DrawDistance = BitConverter.ToSingle(data, 36),
                CameraNear = BitConverter.ToSingle(data, 40),
            };
            uint objects = BitConverter.ToUInt32(data, 4);
            uint volumes = BitConverter.ToUInt32(data, 8);
            long offset = HeaderSize;
            if (offset + (long)objects * ObjectSize > size)
            {
                return null;
            }
            for (uint i = 0; i < objects; i++, offset += ObjectSize)
            {
                int o = (int)offset;
                var obj = new Object
                {
                    Key = BitConverter.ToUInt64(data, o),
                    Flags = BitConverter.ToUInt32(data, o + 8),
                    Volume = BitConverter.ToInt32(data, o + 12),
                    PositionAgent = Vec3(data, o + 16),
                    Radius = BitConverter.ToSingle(data, o + 28),
                    WorldPosition = Vec3(data, o + 32),
                };
                for (int k = 0; k < 12; k++)
                {
                    obj.Transform[k] = BitConverter.ToSingle(data, o + 48 + k * 4);
                }
                s.Objects.Add(obj);
                s.ByKey[obj.Key] = obj;
            }
            for (uint v = 0; v < volumes; v++)
            {
                if (offset + 4 > size)
                {
                    return null;
                }
                uint count = BitConverter.ToUInt32(data, (int)offset);
                offset += 4;
                if (offset + (long)count * 12 > size)
                {
                    return null;
                }
                var positions = new float[count * 3];
                Buffer.BlockCopy(data, (int)offset, positions, 0, (int)count * 12);
                offset += (long)count * 12;
                s.Volumes.Add(positions);
            }
            return s;
        }

        private static LLVector3 Vec3(byte[] data, int at) => new LLVector3(
            BitConverter.ToSingle(data, at), BitConverter.ToSingle(data, at + 4), BitConverter.ToSingle(data, at + 8));
    }

    public sealed class LLToolSelectRect
    {
        public const string ToolName = "select_rect";

        // lltoolselectrect.cpp
        private const int SLOP_RADIUS = 5;

        private readonly IManipHost mHost;

        private bool mHasMouseCapture;
        private uint mSerial;
        private int mDragStartX;                    // scaled UI coordinates, from left
        private int mDragStartY;                    // scaled UI coordinates, from bottom
        private int mDragEndX;
        private int mDragEndY;
        private int mDragLastWidth;
        private int mDragLastHeight;
        private bool mMouseOutsideSlop;             // has mouse ever gone outside slop region?
        private int mLastMask;

        private RectSelectSnapshot mSnapshot;
        // LLSelectMgr::getHighlightedObjects() as this drag left it (the library highlights what this sends)
        private readonly HashSet<ulong> mHighlighted = new HashSet<ulong>();
        private readonly List<string> mAdd = new List<string>();
        private readonly List<string> mRemove = new List<string>();
        private readonly List<ulong> mScratch = new List<ulong>();
        private readonly SelectionCamera mCamera = new SelectionCamera();

        public LLToolSelectRect(IManipHost host)
        {
            mHost = host;
        }

        /// <summary>LLTool::hasMouseCapture(): a drag the library handed over and that hasn't ended.</summary>
        public bool hasMouseCapture() => mHasMouseCapture;

        /// <summary>The drag this tool runs ("rect_begin"'s serial), 0 when none.</summary>
        public uint Serial => mHasMouseCapture ? mSerial : 0;

        // ---- the library's messages -----------------------------------------------------------------------------

        /// <summary>
        /// "rect_begin": LLToolSelectRect::handlePick() started a drag at x, y (scaled UI coordinates). The renderer
        /// calls this only while the left button is still down.
        /// </summary>
        public void begin(uint serial, int x, int y)
        {
            mSerial = serial;
            mHasMouseCapture = true;
            mDragStartX = x;
            mDragStartY = y;
            mDragEndX = x;
            mDragEndY = y;
            mDragLastWidth = 0;
            mDragLastHeight = 0;
            mMouseOutsideSlop = false;
            mSnapshot = null;
            mHighlighted.Clear();
            mHost.Send(ToolName, "snapshot", ("serial", (int)serial));
        }

        /// <summary>"rect_cancel": the drag ended in the library (capture lost, a quick click).</summary>
        public void cancel(uint serial)
        {
            if (mHasMouseCapture && serial == mSerial)
            {
                Release();
            }
        }

        /// <summary>CF_EVENT_RECT_SELECT for this drag.</summary>
        public void setSnapshot(RectSelectSnapshot snapshot)
        {
            if (!mHasMouseCapture || snapshot == null || snapshot.Serial != mSerial)
            {
                return;
            }
            mSnapshot = snapshot;
            mHighlighted.Clear();
            foreach (RectSelectSnapshot.Object obj in snapshot.Objects)
            {
                if (obj.Has(RectSelectSnapshot.OBJ_HIGHLIGHTED))
                {
                    mHighlighted.Add(obj.Key);
                }
            }
            if (mMouseOutsideSlop)
            {
                // the rectangle was dragged before the snapshot came: select what it covers now
                mDragLastWidth = 0;
                mDragLastHeight = 0;
                handleRectangleSelection(mDragEndX, mDragEndY, mLastMask);
            }
        }

        // ---- the pointer ------------------------------------------------------------------------------------------

        public bool handleHover(int x, int y, int mask)
        {
            if (!mHasMouseCapture)
            {
                return false;
            }
            mLastMask = mask;
            if (mMouseOutsideSlop || outsideSlop(x, y, mDragStartX, mDragStartY))
            {
                if (!mMouseOutsideSlop && (mask & LLManip.MASK_SHIFT) == 0 && (mask & LLManip.MASK_CONTROL) == 0)
                {
                    // just started rect select, and not adding to current selection
                    mHost.Send(ToolName, "deselect_all", ("serial", (int)mSerial));
                    foreach (RectSelectSnapshot.Object obj in mSnapshot?.Objects ?? (IEnumerable<RectSelectSnapshot.Object>)Array.Empty<RectSelectSnapshot.Object>())
                    {
                        obj.Flags &= ~RectSelectSnapshot.OBJ_SELECTED;   // LLSelectMgr::deselectAll()
                    }
                }
                mMouseOutsideSlop = true;
                mDragEndX = x;
                mDragEndY = y;

                handleRectangleSelection(x, y, mask);
            }
            // else LLToolSelect::handleHover: the library keeps the cursor
            return true;
        }

        public bool handleMouseUp(int x, int y, int mask)
        {
            if (!mHasMouseCapture)
            {
                return false;
            }
            // the library does the rest (LLToolSelectRect::rendererEnd): select or deselect the highlighted objects,
            // or the click's own selection when the drag never left the slop region
            mHost.Send(ToolName, "end", ("serial", (int)mSerial), ("outside_slop", mMouseOutsideSlop), ("mask", mask));
            Release();
            return true;
        }

        /// <summary>The library or the renderer dropped the drag without a release (focus lost, logout).</summary>
        public void handleDeselect() => Release();

        private void Release()
        {
            mHasMouseCapture = false;
            mMouseOutsideSlop = false;
            mDragLastWidth = 0;
            mDragLastHeight = 0;
            mSnapshot = null;
            mHighlighted.Clear();
        }

        /// <summary>LLToolSelectRect::draw(): the rubber band, yellow, red while ctrl deselects.</summary>
        public void draw(ManipGL gl, int currentMask)
        {
            if (mHasMouseCapture && mMouseOutsideSlop)
            {
                bool deselect = currentMask == LLManip.MASK_CONTROL;
                int left = Math.Min(mDragStartX, mDragEndX);
                int top = Math.Max(mDragStartY, mDragEndY);
                int right = Math.Max(mDragStartX, mDragEndX);
                int bottom = Math.Min(mDragStartY, mDragEndY);
                gl.rect2d(left, top, right, bottom, deselect ? new LLColor4(1f, 0f, 0f, 0.1f) : new LLColor4(1f, 1f, 0f, 0.1f), true);
                gl.rect2d(left, top, right, bottom, deselect ? new LLColor4(1f, 0f, 0f, 1f) : new LLColor4(1f, 1f, 0f, 1f), false);
            }
        }

        // true if x,y outside small box around start_x,start_y
        private static bool outsideSlop(int x, int y, int start_x, int start_y)
        {
            int dx = x - start_x;
            int dy = y - start_y;

            return dx <= -SLOP_RADIUS || SLOP_RADIUS <= dx || dy <= -SLOP_RADIUS || SLOP_RADIUS <= dy;
        }

        // ---- llglsandbox.cpp ----------------------------------------------------------------------------------------

        // LLToolSelectRect::handleRectangleSelection()
        private void handleRectangleSelection(int x, int y, int mask)
        {
            RectSelectSnapshot snapshot = mSnapshot;
            if (snapshot == null)
            {
                return;     // setSnapshot() catches up
            }
// [RLVa:KB] - @edit* and @interact
            // Block rectangle selection if:
            //   - prevented from editing anything at all
            //   - prevented from interacting at all
            if (snapshot.Has(RectSelectSnapshot.RLV_BLOCKED))
            {
                return;
            }
// [/RLVa:KB]

            float maxSelectDistance = snapshot.MaxSelectDistance;
            LLVector3 av_pos = snapshot.AgentPosition;
            float select_dist_squared = maxSelectDistance * maxSelectDistance;

            bool deselect = mask == LLManip.MASK_CONTROL;
            int left = Math.Min(x, mDragStartX);
            int right = Math.Max(x, mDragStartX);
            int top = Math.Max(y, mDragStartY);
            int bottom = Math.Min(y, mDragStartY);

            float scale = mHost.UiScale;
            left = (int)MathF.Round(left * scale, MidpointRounding.AwayFromZero);
            right = (int)MathF.Round(right * scale, MidpointRounding.AwayFromZero);
            top = (int)MathF.Round(top * scale, MidpointRounding.AwayFromZero);
            bottom = (int)MathF.Round(bottom * scale, MidpointRounding.AwayFromZero);

            int width = right - left + 1;
            int height = top - bottom + 1;

            bool grow_selection = false;
            bool shrink_selection = false;

            if (height > mDragLastHeight || width > mDragLastWidth)
            {
                grow_selection = true;
            }
            if (height < mDragLastHeight || width < mDragLastWidth)
            {
                shrink_selection = true;
            }

            if (!grow_selection && !shrink_selection)
            {
                // nothing to do
                return;
            }

            mDragLastHeight = height;
            mDragLastWidth = width;

            int center_x = (left + right) / 2;
            int center_y = (top + bottom) / 2;

            LLVector3 origin = mHost.CameraOrigin;
            LLVector3 at = mHost.CameraAtAxis;
            float near_plane = snapshot.CameraNear;

            bool limit_select_distance = snapshot.Has(RectSelectSnapshot.LIMIT_DISTANCE);
            if (limit_select_distance)
            {
                // ...select distance from control
                LLVector3 relative_av_pos = av_pos - origin;

                float new_near = LLVector3.Dot(relative_av_pos, at) - maxSelectDistance;
                new_near = Math.Max(new_near, 0.1f);

                near_plane = new_near;     // camera.setNear (setFar is overridden by setPerspective's z_far)
            }
// [RLVa:KB] - Checked: 2010-04-11 (RLVa-1.2.0e) | Modified: RLVa-1.0.0g
            if (snapshot.Has(RectSelectSnapshot.FARTOUCH))
            {
                // We'll allow drag selection under fartouch, but only within the fartouch range
                // (just copy/paste the code above us to make that work, thank you Lindens!)
                LLVector3 relative_av_pos = av_pos - origin;

                float new_near = LLVector3.Dot(relative_av_pos, at) - snapshot.FartouchDistance;
                new_near = Math.Max(new_near, 0.1f);

                near_plane = new_near;

                // Usurp these two
                limit_select_distance = true;
                select_dist_squared = snapshot.FartouchDistance * snapshot.FartouchDistance;
            }
// [/RLVa:KB]

            // LLViewerCamera::setPerspective(FOR_SELECTION, center_x-width/2, center_y-height/2, width, height,
            // limit_select_distance): z_far = MaxSelectDistance when limited, else the draw distance (RLVa: the
            // fartouch distance)
            float z_far = limit_select_distance ? maxSelectDistance : snapshot.DrawDistance;
// [RLVa:KB] - Checked: RLVa-2.0.0
            if (snapshot.Has(RectSelectSnapshot.FARTOUCH))
            {
                z_far = snapshot.FartouchDistance;
            }
// [/RLVa:KB]
            int sel_x = center_x - width / 2;
            int sel_y = center_y - height / 2;
            mCamera.Set(mHost, sel_x + width / 2f, sel_y + height / 2f, width, height, near_plane, z_far);

            mAdd.Clear();
            mRemove.Clear();

            if (shrink_selection)
            {
                mScratch.Clear();
                mScratch.AddRange(mHighlighted);
                foreach (ulong key in mScratch)
                {
                    if (!snapshot.ByKey.TryGetValue(key, out RectSelectSnapshot.Object vobjp))
                    {
                        // beyond the snapshot: outside every selection frustum of this drag
                        Unhighlight(key);
                        continue;
                    }
                    if (!vobjp.Has(RectSelectSnapshot.OBJ_VOLUME) || vobjp.Has(RectSelectSnapshot.OBJ_ATTACHMENT))
                    {
                        continue;
                    }
                    int result = mCamera.sphereInFrustum(vobjp.PositionAgent, vobjp.Radius);
                    switch (result)
                    {
                        case 0:
                            Unhighlight(key);
                            break;
                        case 1:
                            // check vertices
                            if (!areVertsVisible(snapshot, vobjp, snapshot.Has(RectSelectSnapshot.INCLUSIVE)))
                            {
                                Unhighlight(key);
                            }
                            break;
                        default:
                            break;
                    }
                }
            }

            if (grow_selection)
            {
                foreach (RectSelectSnapshot.Object vobjp in snapshot.Objects)
                {
                    if (!vobjp.Has(RectSelectSnapshot.OBJ_VOLUME) ||
                        vobjp.Has(RectSelectSnapshot.OBJ_ATTACHMENT) ||
                        (deselect && !vobjp.Has(RectSelectSnapshot.OBJ_SELECTED)))
                    {
                        continue;
                    }

                    if (limit_select_distance && (vobjp.WorldPosition - av_pos).lengthSquared() > select_dist_squared)
                    {
                        continue;
                    }

// [RLVa:KB] - Checked: 2010-11-29 (RLVa-1.3.0c) | Added: RLVa-1.3.0c
                    if (snapshot.Has(RectSelectSnapshot.RLV_ENABLED) && !vobjp.Has(RectSelectSnapshot.OBJ_RLV_CAN_EDIT))
                    {
                        continue;
                    }
// [/RLVa:KB]

                    int result = mCamera.sphereInFrustum(vobjp.PositionAgent, vobjp.Radius);
                    if (result != 0)
                    {
                        switch (result)
                        {
                            case 1:
                                // check vertices
                                if (areVertsVisible(snapshot, vobjp, snapshot.Has(RectSelectSnapshot.INCLUSIVE)))
                                {
                                    highlightObjectOnly(snapshot, vobjp);
                                }
                                break;
                            case 2:
                                highlightObjectOnly(snapshot, vobjp);
                                break;
                            default:
                                break;
                        }
                    }
                }
            }

            if (mAdd.Count > 0 || mRemove.Count > 0)
            {
                mHost.Send(ToolName, "highlight", ("serial", (int)mSerial), ("add", mAdd.ToArray()), ("remove", mRemove.ToArray()));
            }
        }

        // llselectmgr.cpp LLSelectMgr::highlightObjectOnly(): its filters, then mRectSelectedObjects.insert
        private void highlightObjectOnly(RectSelectSnapshot snapshot, RectSelectSnapshot.Object objectp)
        {
            if (!objectp.Has(RectSelectSnapshot.OBJ_VOLUME))
            {
                return;
            }

            if ((snapshot.Has(RectSelectSnapshot.OWNED_ONLY) && !objectp.Has(RectSelectSnapshot.OBJ_YOU_OWNER))
                || (snapshot.Has(RectSelectSnapshot.MOVABLE_ONLY) && (!objectp.Has(RectSelectSnapshot.OBJ_MOVE) || objectp.Has(RectSelectSnapshot.OBJ_PERMANENT_ENFORCED))))
            {
                // only select my own objects
                return;
            }

            // <FS:Ansariel> FIRE-14593: Option to select only copyable objects
            if (!objectp.Has(RectSelectSnapshot.OBJ_COPY) && snapshot.Has(RectSelectSnapshot.COPYABLE_ONLY))
            {
                return;
            }
            // </FS:Ansariel>

            // <FS:Ansariel> FIRE-304: Option to exclude group owned objects
            if (objectp.Has(RectSelectSnapshot.OBJ_GROUP_OWNER) && !snapshot.Has(RectSelectSnapshot.INCLUDE_GROUP))
            {
                return;
            }
            // </FS:Ansariel>

            if (mHighlighted.Add(objectp.Key))
            {
                mAdd.Add(objectp.Key.ToString("x16"));
            }
        }

        // LLSelectMgr::unhighlightObjectOnly()
        private void Unhighlight(ulong key)
        {
            if (mHighlighted.Remove(key))
            {
                mRemove.Add(key.ToString("x16"));
            }
        }

        // llviewercamera.cpp LLViewerCamera::areVertsVisible(volumep, all_verts)
        private bool areVertsVisible(RectSelectSnapshot snapshot, RectSelectSnapshot.Object volumep, bool all_verts)
        {
            if (volumep.Volume < 0 || volumep.Volume >= snapshot.Volumes.Count)
            {
                return false;
            }
            float[] positions = snapshot.Volumes[volumep.Volume];
            float[] m = volumep.Transform;
            for (int v = 0; v + 2 < positions.Length; v += 3)
            {
                float px = positions[v], py = positions[v + 1], pz = positions[v + 2];
                var vec = new LLVector3(
                    px * m[0] + py * m[3] + pz * m[6] + m[9],
                    px * m[1] + py * m[4] + pz * m[7] + m[10],
                    px * m[2] + py * m[5] + pz * m[8] + m[11]);

                bool in_frustum = mCamera.pointInFrustum(vec) > 0;

                if ((!in_frustum && all_verts) ||
                     (in_frustum && !all_verts))
                {
                    return !all_verts;
                }
            }
            return all_verts;
        }

        /// <summary>
        /// The selection camera: LLViewerCamera after setPerspective(FOR_SELECTION, ...) and updateFrustumPlanes(): the
        /// part of the view inside the pick rectangle (glm::pickMatrix over the world view), from the near plane to
        /// z_far, as six agent-frame planes (LLCamera::mAgentPlanes, positive outside).
        /// </summary>
        private sealed class SelectionCamera
        {
            private readonly LLVector3[] mNormals = new LLVector3[6];
            private readonly float[] mDistances = new float[6];
            private readonly LLVector3[] mFrust = new LLVector3[8];

            /// <param name="pick_x">The pick rectangle's centre, raw window pixels from the world view's left.</param>
            /// <param name="pick_y">The same from its bottom.</param>
            public void Set(IManipHost host, float pick_x, float pick_y, int width, int height, float z_near, float z_far)
            {
                float viewWidth = Math.Max(host.WorldViewWidthScaled * host.UiScale, 1f);
                float viewHeight = Math.Max(host.WorldViewHeightRaw, 1);
                float tanY = MathF.Tan(host.CameraView * 0.5f);
                float tanX = tanY * host.CameraAspect;
                LLVector3 origin = host.CameraOrigin;
                LLVector3 at = host.CameraAtAxis;
                LLVector3 left = host.CameraLeftAxis;
                LLVector3 up = host.CameraUpAxis;

                // the viewport's corners through the pick matrix: the pick rectangle's corners in the full projection
                float x0 = (pick_x - width * 0.5f) / viewWidth * 2f - 1f;
                float x1 = (pick_x + width * 0.5f) / viewWidth * 2f - 1f;
                float y0 = (pick_y - height * 0.5f) / viewHeight * 2f - 1f;
                float y1 = (pick_y + height * 0.5f) / viewHeight * 2f - 1f;

                LLVector3 Corner(float nx, float ny, float d) =>
                    origin + at * d - left * (nx * tanX * d) + up * (ny * tanY * d);

                // updateFrustumPlanes' order: near 0-3 (bottom left, bottom right, top right, top left), far 4-7
                mFrust[0] = Corner(x0, y0, z_near);
                mFrust[1] = Corner(x1, y0, z_near);
                mFrust[2] = Corner(x1, y1, z_near);
                mFrust[3] = Corner(x0, y1, z_near);
                mFrust[4] = Corner(x0, y0, z_far);
                mFrust[5] = Corner(x1, y0, z_far);
                mFrust[6] = Corner(x1, y1, z_far);
                mFrust[7] = Corner(x0, y1, z_far);

                // LLCamera::calcAgentFrustumPlanes(): left, right, near, bottom, top, far
                Plane(0, mFrust[4], mFrust[0], mFrust[7]);
                Plane(1, mFrust[1], mFrust[5], mFrust[6]);
                Plane(2, mFrust[0], mFrust[1], mFrust[2]);
                Plane(3, mFrust[1], mFrust[0], mFrust[4]);
                Plane(4, mFrust[3], mFrust[2], mFrust[6]);
                Plane(5, mFrust[5], mFrust[4], mFrust[6]);

                // positive outside: orient each plane away from the frustum's centre
                LLVector3 center = LLVector3.zero;
                foreach (LLVector3 p in mFrust)
                {
                    center = center + p;
                }
                center = center * (1f / 8f);
                for (int i = 0; i < 6; i++)
                {
                    if (Dist(i, center) > 0f)
                    {
                        mNormals[i] = -mNormals[i];
                        mDistances[i] = -mDistances[i];
                    }
                }
            }

            // planeFromPoints(p1, p2, p3): n = normalize((p2 - p1) % (p3 - p1)), through p1
            private void Plane(int i, LLVector3 p1, LLVector3 p2, LLVector3 p3)
            {
                LLVector3 n = LLVector3.Cross(p2 - p1, p3 - p1);
                n.normVec();
                mNormals[i] = n;
                mDistances[i] = -LLVector3.Dot(n, p1);
            }

            private float Dist(int i, LLVector3 p) => LLVector3.Dot(mNormals[i], p) + mDistances[i];

            // llcamera.cpp LLCamera::sphereInFrustum(): 1 if the sphere is in the frustum, 2 if fully in, else 0
            public int sphereInFrustum(LLVector3 sphere_center, float radius)
            {
                bool res = false;
                for (int i = 0; i < 6; i++)
                {
                    float d = Dist(i, sphere_center);

                    if (d > radius)
                    {
                        return 0;
                    }
                    res = res || (d > -radius);
                }

                return res ? 1 : 2;
            }

            // llcamera.h LLCamera::pointInFrustum()
            public int pointInFrustum(LLVector3 point) => sphereInFrustum(point, 0f);
        }
    }
}
