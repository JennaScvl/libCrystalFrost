// libcrystalfrost - the media half of the build tools' Texture tab (FSPanelFace's media section, newview/fspanelface.cpp
// refreshMedia's media-data half and updateMediaSettings), and the parts of LLSelectMgr / LLObjectSelection the media
// code runs on the selection (getSelectedTEValue, isMultipleTEValue, selectionSetMedia's syncMediaData /
// sendMediaDataUpdate half).
//
// CF-DEVIATION: FSPanelFace itself is native (port/fspanelface.cpp); the TE media data (LLTextureEntry::getMediaData)
// lives here (MediaObject), so the native refreshMedia publishes the selection as its media code reads it (the
// bridge's "selection_media" event: the nodes with their selected TEs, the permission and capability checks it makes
// natively) and this runs the rest, in Firestorm's order: the media title, updateMediaSettings, then
// LLFloaterMediaSettings::initValues / clearValues. The Add / Delete buttons' enabled states stay native (they only
// read the TE media flags, which the library has). The renderer draws "media_info" from MediaTitle.
// Media worker thread, except Current (any thread).
// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
// version 2.1.
using System;
using System.Collections.Generic;
using CrystalFrost.Runtime.Teleport;

namespace CrystalFrost.Runtime.Media
{
    /// <summary>
    /// The selection as FSPanelFace's media code reads it (LLObjectSelectionHandle), from the native refreshMedia
    /// (cf_media_bridge.h selectionMedia). The object list is in LLObjectSelection's iteration order.
    /// </summary>
    public sealed class MediaSelection
    {
        public sealed class Node
        {
            public LLUUID Id;
            public int NumTEs;
            public HashSet<int> TEs = new HashSet<int>();
            public int LastTE = -1;      // getLastSelectedTE() when this is the primary object, else -1
            public bool Modify;          // permModify()
            public bool Volume;          // dynamic_cast<LLVOVolume*>
            public MediaObject Object => MediaObjects.Find(Id);
            public bool isTESelected(int te) => TEs.Contains(te);
        }

        public readonly List<Node> Nodes = new List<Node>();
        public bool FirstOk;
        public bool DisplayOnly;
        public bool HasMediaCapability;
        public bool NonpermanentEnforced;
        public bool FirstModify;
        public bool SelectedMediaEditable;
        public bool MultipleTESelected;
        public bool GroupIdentical;
        public LLUUID GroupId;
        public string GroupName = "";

        public static readonly MediaSelection Empty = new MediaSelection();

        public static MediaSelection FromEvent(JsonValue e)
        {
            var s = new MediaSelection
            {
                FirstOk = e["first_ok"].AsBool(),
                DisplayOnly = e["display_only"].AsBool(),
                HasMediaCapability = e["has_media_capability"].AsBool(),
                NonpermanentEnforced = e["nonpermanent_enforced"].AsBool(),
                FirstModify = e["first_modify"].AsBool(),
                SelectedMediaEditable = e["selected_media_editable"].AsBool(),
                MultipleTESelected = e["multiple_te_selected"].AsBool(),
                GroupIdentical = e["group_identical"].AsBool(),
                GroupId = e["group_id"].AsUUID(),
                GroupName = e["group_name"].AsString() ?? "",
            };
            foreach (JsonValue n in e["nodes"].Items)
            {
                var node = new Node
                {
                    Id = n["id"].AsUUID(),
                    NumTEs = n["num_tes"].AsInt(),
                    LastTE = n.Has("last_te") ? n["last_te"].AsInt() : -1,
                    Modify = n["modify"].AsBool(),
                    Volume = n["volume"].AsBool(),
                };
                foreach (JsonValue te in n["tes"].Items)
                {
                    node.TEs.Add(te.AsInt());
                }
                s.Nodes.Add(node);
            }
            return s;
        }

        /// <summary>The TE media data of a selected face (object->getTE(face)->getMediaData()), null when none.</summary>
        public static LLMediaEntry MediaData(Node node, int face) => node.Object?.getTEMediaData(face);

        /// <summary>
        /// LLObjectSelection::getSelectedTEValue (llselectmgr.h), verbatim: the primary object's last selected TE's value
        /// wins; identical when every selected TE gives the same value.
        /// </summary>
        public bool getSelectedTEValue<T>(Func<Node, int, T> get, ref T res, IEqualityComparer<T> comparer = null)
        {
            comparer ??= EqualityComparer<T>.Default;
            bool have_first = false;
            bool have_selected = false;
            T selected_value = default;

            // Now iterate through all TEs to test for sameness
            bool identical = true;
            foreach (Node node in Nodes)
            {
                int selected_te = node.LastTE;
                for (int te = 0; te < node.NumTEs; ++te)
                {
                    if (!node.isTESelected(te))
                    {
                        continue;
                    }
                    T value = get(node, te);
                    if (!have_first)
                    {
                        have_first = true;
                        if (!have_selected)
                        {
                            selected_value = value;
                        }
                    }
                    else
                    {
                        if (!comparer.Equals(value, selected_value))
                        {
                            identical = false;
                        }
                        if (te == selected_te)
                        {
                            selected_value = value;
                            have_selected = true;
                        }
                    }
                }
                if (!identical && have_selected)
                {
                    break;
                }
            }
            if (have_first || have_selected)
            {
                res = selected_value;
            }
            return identical;
        }

        /// <summary>
        /// LLObjectSelection::isMultipleTEValue, verbatim (Firestorm's quirk kept: selected_value is never set from the
        /// first value, so any value other than T() and the ignored one counts as "multiple").
        /// </summary>
        public bool isMultipleTEValue<T>(Func<Node, int, T> get, T ignore_value, IEqualityComparer<T> comparer = null)
        {
            comparer ??= EqualityComparer<T>.Default;
            bool have_first = false;
            T selected_value = default;

            // Now iterate through all TEs to test for sameness
            bool unique = true;
            foreach (Node node in Nodes)
            {
                for (int te = 0; te < node.NumTEs; ++te)
                {
                    if (!node.isTESelected(te))
                    {
                        continue;
                    }
                    T value = get(node, te);
                    if (comparer.Equals(value, ignore_value))
                    {
                        continue;
                    }
                    if (!have_first)
                    {
                        have_first = true;
                    }
                    else
                    {
                        if (!comparer.Equals(value, selected_value))
                        {
                            unique = false;
                            return !unique;
                        }
                    }
                }
            }
            return !unique;
        }
    }

    /// <summary>std::vector&lt;std::string&gt; equality for the whitelist functor.</summary>
    internal sealed class StringListComparer : IEqualityComparer<List<string>>
    {
        public static readonly StringListComparer Instance = new StringListComparer();

        public bool Equals(List<string> a, List<string> b)
        {
            if (ReferenceEquals(a, b)) return true;
            if (a == null || b == null || a.Count != b.Count) return false;
            for (int i = 0; i < a.Count; i++)
            {
                if (a[i] != b[i]) return false;
            }
            return true;
        }

        public int GetHashCode(List<string> l) => l == null ? 0 : l.Count;
    }

    public static class LLPanelFaceMedia
    {
        // LLTextureEntry::MF_HAS_MEDIA
        public const int MF_HAS_MEDIA = 0x1;
        // LLTrans::getString("Multiple Media")
        public const string MULTIPLE_MEDIA = "Multiple Media";
        // LLPanelContents
        public const string TENTATIVE_SUFFIX = "_tentative";
        public const string PERMS_OWNER_INTERACT_KEY = "perms_owner_interact";
        public const string PERMS_OWNER_CONTROL_KEY = "perms_owner_control";
        public const string PERMS_GROUP_INTERACT_KEY = "perms_group_interact";
        public const string PERMS_GROUP_CONTROL_KEY = "perms_group_control";
        public const string PERMS_ANYONE_INTERACT_KEY = "perms_anyone_interact";
        public const string PERMS_ANYONE_CONTROL_KEY = "perms_anyone_control";

        // CF-DEVIATION: Firestorm's refreshMedia runs on every selection refresh of the floater; the TE media data
        // arrives here later (the ObjectMedia fetch), so the last selection is refreshed again on this period while it
        // is non-empty.
        private const double REFRESH_PERIOD = 0.25;

        /// <summary>What the renderer shows for the media section ("media_info": mTitleMediaText). Any thread.</summary>
        public sealed class State
        {
            public string MediaTitle = "";
            public int Version;
        }

        private static volatile State sCurrent = new State();
        public static State Current => sCurrent;

        private static MediaSelection sSelection = MediaSelection.Empty;
        private static JsonValue mMediaSettings = JsonValue.Object();
        private static string mTitleMediaText = "";
        private static double sNextRefresh;
        private static bool sFromNative;
        private static string sLastFloaterInput = "";

        /// <summary>The selection FSPanelFace's media code last ran on (media thread).</summary>
        internal static MediaSelection Selection => sSelection;

        /// <summary>The bridge's build tools events (media thread).</summary>
        internal static void OnEvent(JsonValue e)
        {
            switch (e["ev"].AsString())
            {
                case "selection_media":
                    sSelection = MediaSelection.FromEvent(e);
                    refreshMedia(true);
                    break;
                case "media_settings":
                    LLFloaterMediaSettings.OnCommand(e["cmd"].AsString());
                    break;
                case "sync_media":
                {
                    // LLSelectMgr::selectionSetMedia: vo->syncMediaData(te, mMediaData, true/*merge*/, true/*ignore_agent*/)
                    MediaObject vo = MediaObjects.Find(e["id"].AsUUID());
                    if (vo != null)
                    {
                        vo.syncMediaData(e["te"].AsInt(), e["data"], e["merge"].AsBool(), e["ignore_agent"].AsBool());
                    }
                    break;
                }
                case "send_media_update":
                {
                    // It's okay to skip this object if hasMedia() is false...
                    // the sendTEUpdate() above would remove all media data if it were
                    // there.
                    MediaObject vo = MediaObjects.Find(e["id"].AsUUID());
                    if (null != vo && vo.hasMedia())
                    {
                        // Send updated media data FOR THE ENTIRE OBJECT
                        vo.sendMediaDataUpdate();
                    }
                    break;
                }
            }
        }

        /// <summary>Once per media tick.</summary>
        internal static void Tick()
        {
            double now = LLMediaDataClient.Now();
            if (sSelection.Nodes.Count > 0 && now >= sNextRefresh)
            {
                sNextRefresh = now + REFRESH_PERIOD;
                refreshMedia(false);
            }
            LLFloaterMediaSettings.Tick();
        }

        /// <summary>
        /// The selection changed in the media sense for the renderer only (logout): forget it.
        /// </summary>
        public static void Reset()
        {
            MediaService.Post(() =>
            {
                sSelection = MediaSelection.Empty;
                mTitleMediaText = "";
                Publish();
            });
        }

        // FSPanelFace::refreshMedia: the native half made the first_object, capability, permission checks and the
        // Add / Delete button states; this is the rest.
        // fromNative: FSPanelFace::refreshMedia ran natively; else the periodic refresh (CF-DEVIATION above), which
        // only passes LLFloaterMediaSettings::initValues / clearValues on when what they would set changed, so it never
        // undoes the user's unapplied edits on its own.
        private static void refreshMedia(bool fromNative)
        {
            sFromNative = fromNative;
            MediaSelection selected_objects = sSelection;

            if (!selected_objects.FirstOk)
            {
                // mBtnAddMedia->setEnabled(false) (native)
                mTitleMediaText = "";
                clearMediaSettings();
                Publish();
                return;
            }

            bool has_media_capability = selected_objects.HasMediaCapability;

            if (!has_media_capability)
            {
                // mBtnAddMedia->setEnabled(false) (native); "Media not enabled (no capability) in this region!"
                clearMediaSettings();
                Publish();
                return;
            }

            bool is_nonpermanent_enforced = selected_objects.NonpermanentEnforced;
            bool editable = is_nonpermanent_enforced && (selected_objects.FirstModify || selected_objects.SelectedMediaEditable);

            // Check modify permissions and whether any selected objects are in
            // the process of being fetched. If they are, then we're not editable
            if (editable)
            {
                foreach (MediaSelection.Node node in selected_objects.Nodes)
                {
                    if (node.Volume && !node.Modify)
                    {
                        // "Selection not editable due to lack of modify permissions on object id"
                        editable = false;
                        break;
                    }
                }
            }

            // Media settings
            bool bool_has_media = false;
            // media_functor: te->hasMedia()
            Func<MediaSelection.Node, int, bool> func = (node, face) => node.Object != null && node.Object.teHasMedia(face);

            // check if all faces have media (or, all don't have media)
            bool identical_has_media_info = selected_objects.getSelectedTEValue(func, ref bool_has_media);

            LLMediaEntry default_media_data = new LLMediaEntry();

            // functor_getter_media_data
            Func<MediaSelection.Node, int, LLMediaEntry> func_media_data = (node, face) =>
                MediaSelection.MediaData(node, face) ?? default_media_data;

            LLMediaEntry media_data_get = null;
            bool multiple_media = !(selected_objects.getSelectedTEValue(func_media_data, ref media_data_get));
            bool multiple_valid_media = false;

            string multi_media_info_str = MULTIPLE_MEDIA;
            string media_title = "";

            // update UI depending on whether "object" (prim or face) has media
            // and whether or not you are allowed to edit it.

            // mBtnAddMedia->setEnabled(editable) (native)

            // IF all the faces have media (or all don't have media)
            if (identical_has_media_info)
            {
                // TODO: get media title and set it.
                mTitleMediaText = "";

                // if identical is set, all faces are same (whether all empty or has the same media)
                if (!multiple_media)
                {
                    // media data is valid
                    if (media_data_get != null && media_data_get != default_media_data)
                    {
                        // initial media title is the media URL (until we get the name)
                        media_title = media_data_get.HomeURL;
                    }
                    // else all faces might be empty.
                }
                else // there are Different media been set on on the faces
                {
                    media_title = multi_media_info_str;
                }

                // mBtnDeleteMedia->setEnabled(bool_has_media && editable) (native)

                // TODO: display a list of all media on the face - use 'identical' flag
            }
            else // not all faces have media but at least one does
            {
                // seleted faces have not identical value
                multiple_valid_media = selected_objects.isMultipleTEValue(func_media_data, default_media_data);

                if (multiple_valid_media)
                {
                    media_title = multi_media_info_str;
                }
                else
                {
                    // Media data is valid
                    if (media_data_get != null && media_data_get != default_media_data)
                    {
                        // initial media title is the media URL (until we get the name)
                        media_title = media_data_get.HomeURL;
                    }
                }

                // mBtnDeleteMedia->setEnabled(true) (native)
            }

            // CF-PORT-NEXT(MEDIA): getCurrentMaterialType() == MATMEDIA_MEDIA -> navigateToTitleMedia(media_title)
            // (the "title_media" LLMediaCtrl that fetches the page's name is not ported), else unloadMedia()

            mTitleMediaText = media_title;

            // load values for media settings
            updateMediaSettings();

            // (CFBuildShowAllValues display-only button states: native)

            string input = mMediaSettings.ToString() + editable + identical_has_media_info + multiple_media + multiple_valid_media;
            if (sFromNative || input != sLastFloaterInput)
            {
                sLastFloaterInput = input;
                LLFloaterMediaSettings.initValues(mMediaSettings, editable, identical_has_media_info, multiple_media, multiple_valid_media);
            }
            Publish();
        }

        private static void clearMediaSettings()
        {
            if (!sFromNative && sLastFloaterInput == "clear")
            {
                return;
            }
            sLastFloaterInput = "clear";
            LLFloaterMediaSettings.clearValues(false);
        }

        // FSPanelFace::updateMediaSettings, verbatim (the functors read the C# TE media data)
        private static void updateMediaSettings()
        {
            bool identical = false;
            string base_key = "";
            string value_str = "";
            int value_int = 0;
            bool value_bool = false;
            MediaSelection selected_objects = sSelection;
            // TODO: (CP) refactor this using something clever or boost or both !!

            LLMediaEntry default_media_data = new LLMediaEntry();
            mMediaSettings = JsonValue.Object();

            // a getter: the face's media data's field, else the default's
            Func<MediaSelection.Node, int, T> Getter<T>(Func<LLMediaEntry, T> field, Func<T> fallback) =>
                (node, face) =>
                {
                    LLMediaEntry m = MediaSelection.MediaData(node, face);
                    return m != null ? field(m) : fallback();
                };

            // controls
            byte value_u8 = (byte)default_media_data.Controls;
            identical = selected_objects.getSelectedTEValue(
                Getter(m => (byte)m.Controls, () => (byte)default_media_data.Controls), ref value_u8);
            base_key = LLMediaEntry.CONTROLS_KEY;
            mMediaSettings.Set(base_key, (int)value_u8);
            mMediaSettings.Set(base_key + TENTATIVE_SUFFIX, !identical);

            // First click (formerly left click)
            value_bool = default_media_data.FirstClickInteract;
            identical = selected_objects.getSelectedTEValue(
                Getter(m => m.FirstClickInteract, () => default_media_data.FirstClickInteract), ref value_bool);
            base_key = LLMediaEntry.FIRST_CLICK_INTERACT_KEY;
            mMediaSettings.Set(base_key, value_bool);
            mMediaSettings.Set(base_key + TENTATIVE_SUFFIX, !identical);

            // Home URL
            value_str = default_media_data.HomeURL;
            identical = selected_objects.getSelectedTEValue(
                Getter(m => m.HomeURL, () => default_media_data.HomeURL), ref value_str);
            base_key = LLMediaEntry.HOME_URL_KEY;
            mMediaSettings.Set(base_key, value_str);
            mMediaSettings.Set(base_key + TENTATIVE_SUFFIX, !identical);

            // Current URL
            value_str = default_media_data.CurrentURL;
            identical = selected_objects.getSelectedTEValue(
                Getter(m => m.CurrentURL, () => default_media_data.CurrentURL), ref value_str);
            base_key = LLMediaEntry.CURRENT_URL_KEY;
            mMediaSettings.Set(base_key, value_str);
            mMediaSettings.Set(base_key + TENTATIVE_SUFFIX, !identical);

            // Auto zoom
            value_bool = default_media_data.AutoZoom;
            identical = selected_objects.getSelectedTEValue(
                Getter(m => m.AutoZoom, () => default_media_data.AutoZoom), ref value_bool);
            base_key = LLMediaEntry.AUTO_ZOOM_KEY;
            mMediaSettings.Set(base_key, value_bool);
            mMediaSettings.Set(base_key + TENTATIVE_SUFFIX, !identical);

            // Auto play
            //value_bool = default_media_data.getAutoPlay();
            // set default to auto play true -- angela EXT-5172
            value_bool = true;
            identical = selected_objects.getSelectedTEValue(
                Getter(m => m.AutoPlay, () => true /* set default to auto play true -- angela  EXT-5172 */), ref value_bool);
            base_key = LLMediaEntry.AUTO_PLAY_KEY;
            mMediaSettings.Set(base_key, value_bool);
            mMediaSettings.Set(base_key + TENTATIVE_SUFFIX, !identical);

            // Auto scale
            // set default to auto scale true -- angela EXT-5172
            //value_bool = default_media_data.getAutoScale();
            value_bool = true;
            identical = selected_objects.getSelectedTEValue(
                Getter(m => m.AutoScale, () => true /* set default to auto scale true -- angela EXT-5172 */), ref value_bool);
            base_key = LLMediaEntry.AUTO_SCALE_KEY;
            mMediaSettings.Set(base_key, value_bool);
            mMediaSettings.Set(base_key + TENTATIVE_SUFFIX, !identical);

            // Auto loop
            value_bool = default_media_data.AutoLoop;
            identical = selected_objects.getSelectedTEValue(
                Getter(m => m.AutoLoop, () => default_media_data.AutoLoop), ref value_bool);
            base_key = LLMediaEntry.AUTO_LOOP_KEY;
            mMediaSettings.Set(base_key, value_bool);
            mMediaSettings.Set(base_key + TENTATIVE_SUFFIX, !identical);

            // width pixels (if not auto scaled)
            value_int = default_media_data.WidthPixels;
            identical = selected_objects.getSelectedTEValue(
                Getter(m => (int)m.WidthPixels, () => (int)default_media_data.WidthPixels), ref value_int);
            base_key = LLMediaEntry.WIDTH_PIXELS_KEY;
            mMediaSettings.Set(base_key, value_int);
            mMediaSettings.Set(base_key + TENTATIVE_SUFFIX, !identical);

            // height pixels (if not auto scaled)
            value_int = default_media_data.HeightPixels;
            identical = selected_objects.getSelectedTEValue(
                Getter(m => (int)m.HeightPixels, () => (int)default_media_data.HeightPixels), ref value_int);
            base_key = LLMediaEntry.HEIGHT_PIXELS_KEY;
            mMediaSettings.Set(base_key, value_int);
            mMediaSettings.Set(base_key + TENTATIVE_SUFFIX, !identical);

            // Enable Alt image
            value_bool = default_media_data.AltImageEnable;
            identical = selected_objects.getSelectedTEValue(
                Getter(m => m.AltImageEnable, () => default_media_data.AltImageEnable), ref value_bool);
            base_key = LLMediaEntry.ALT_IMAGE_ENABLE_KEY;
            mMediaSettings.Set(base_key, value_bool);
            mMediaSettings.Set(base_key + TENTATIVE_SUFFIX, !identical);

            // Perms - owner interact
            PermBit(selected_objects, default_media_data, true, LLMediaEntry.PERM_OWNER, PERMS_OWNER_INTERACT_KEY);
            // Perms - owner control
            PermBit(selected_objects, default_media_data, false, LLMediaEntry.PERM_OWNER, PERMS_OWNER_CONTROL_KEY);
            // Perms - group interact
            PermBit(selected_objects, default_media_data, true, LLMediaEntry.PERM_GROUP, PERMS_GROUP_INTERACT_KEY);
            // Perms - group control
            PermBit(selected_objects, default_media_data, false, LLMediaEntry.PERM_GROUP, PERMS_GROUP_CONTROL_KEY);
            // Perms - anyone interact
            PermBit(selected_objects, default_media_data, true, LLMediaEntry.PERM_ANYONE, PERMS_ANYONE_INTERACT_KEY);
            // Perms - anyone control
            PermBit(selected_objects, default_media_data, false, LLMediaEntry.PERM_ANYONE, PERMS_ANYONE_CONTROL_KEY);

            // security - whitelist enable
            value_bool = default_media_data.WhiteListEnable;
            identical = selected_objects.getSelectedTEValue(
                Getter(m => m.WhiteListEnable, () => default_media_data.WhiteListEnable), ref value_bool);
            base_key = LLMediaEntry.WHITELIST_ENABLE_KEY;
            mMediaSettings.Set(base_key, value_bool);
            mMediaSettings.Set(base_key + TENTATIVE_SUFFIX, !identical);

            // security - whitelist URLs
            List<string> value_vector_str = new List<string>(default_media_data.WhiteList);
            identical = selected_objects.getSelectedTEValue(
                Getter(m => new List<string>(m.WhiteList), () => new List<string>(default_media_data.WhiteList)),
                ref value_vector_str, StringListComparer.Instance);
            base_key = LLMediaEntry.WHITELIST_KEY;
            JsonValue list = JsonValue.Array();
            foreach (string white_list_url in value_vector_str)
            {
                list.Add(JsonValue.String(white_list_url));
            }
            mMediaSettings.Set(base_key, list);
            mMediaSettings.Set(base_key + TENTATIVE_SUFFIX, !identical);
        }

        // updateMediaSettings' six permission bit getters (functor_getter_perms_*)
        private static void PermBit(MediaSelection selected_objects, LLMediaEntry default_media_data, bool interact, byte bit, string base_key)
        {
            bool value_bool = 0 != ((interact ? default_media_data.PermsInteract : default_media_data.PermsControl) & bit);
            bool identical = selected_objects.getSelectedTEValue((node, face) =>
            {
                LLMediaEntry m = MediaSelection.MediaData(node, face);
                if (m != null)
                {
                    return 0 != ((interact ? m.PermsInteract : m.PermsControl) & bit);
                }
                return 0 != ((interact ? default_media_data.PermsInteract : default_media_data.PermsControl) & bit);
            }, ref value_bool);
            mMediaSettings.Set(base_key, value_bool);
            mMediaSettings.Set(base_key + TENTATIVE_SUFFIX, !identical);
        }

        private static void Publish()
        {
            State cur = sCurrent;
            if (cur.MediaTitle == mTitleMediaText)
            {
                return;
            }
            sCurrent = new State { MediaTitle = mTitleMediaText, Version = cur.Version + 1 };
        }
    }
}
