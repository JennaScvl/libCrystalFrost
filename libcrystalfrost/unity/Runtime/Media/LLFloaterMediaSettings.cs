// libcrystalfrost - newview/llfloatermediasettings.cpp (LLFloaterMediaSettings), its three panels
// (llpanelmediasettingsgeneral.cpp, llpanelmediasettingssecurity.cpp, llpanelmediasettingspermissions.cpp) and
// llfloaterwhitelistentry.cpp (LLFloaterWhiteListEntry) in C#.
//
// The logic is Firestorm's, in its order; llui's widgets are a small model here (Ctrl: value, enabled, visible,
// tentative), published in the Frost Glass binder's format ("widgets" by XUI name, the whitelist's rows) for the
// renderer, which draws floater_media_settings.xml / panel_media_settings_*.xml / floater_whitelist_entry.xml and sends
// the user's input back through PostInput.
//
// CF-DEVIATION:
//  - The floater's draw() logic (and the panels') runs once per media tick, not per frame.
//  - LLFloaterMediaSettings::apply's LLSelectMgr::selectionSetMedia is native (the TE media flags and sendTEUpdate):
//    it goes there as the bridge op selection_set_media; its syncMediaData / sendMediaDataUpdate half comes back as
//    events (LLPanelFaceMedia), and postApply runs on the "applied" event that follows them.
//  - hasFocus() is the renderer's (SetFocus): the Unity window is the focused window.
//  - The renderer owns which tab shows (LastMediaSettingsTab is not used).
//  - commitFields: the renderer's text field commits when it loses focus, which a click on OK / Apply does first.
// Media worker thread, except Current / PostInput / SetFocus (any thread, never block).
// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
// version 2.1.
using System;
using System.Collections.Generic;
using CrystalFrost.Runtime.Teleport;

namespace CrystalFrost.Runtime.Media
{
    public static class LLFloaterMediaSettings
    {
        // ---- the widget model --------------------------------------------------------------------------------------

        internal enum CtrlKind { Check, Spin, Line, Text, Combo, Button, List, Other }

        /// <summary>An llui control as these panels use it.</summary>
        internal sealed class Ctrl
        {
            public readonly string Name;
            public readonly CtrlKind Kind;
            public JsonValue Value;
            public bool Enabled = true;
            public bool Visible = true;
            public bool Tentative;
            public int Rev;
            public double Min, Max = 2048, Increment = 1;
            public string[] Items;              // combo items (labels = values)

            public Ctrl(string name, CtrlKind kind, JsonValue initial = null)
            {
                Name = name;
                Kind = kind;
                Value = initial ?? DefaultValue(kind);
            }

            private static JsonValue DefaultValue(CtrlKind kind) => kind switch
            {
                CtrlKind.Check => JsonValue.Bool(false),
                CtrlKind.Spin => JsonValue.Number(0),
                CtrlKind.Combo => JsonValue.Number(-1),
                _ => JsonValue.String(""),
            };

            // LLUICtrl::clear (LLCheckBoxCtrl: false, LLSpinCtrl: its minimum, editors / text: empty, combo: no item)
            public void clear()
            {
                Value = Kind == CtrlKind.Spin ? JsonValue.Number(Min) : DefaultValue(Kind);
                if (Kind == CtrlKind.Line) Rev++;
            }

            public void setValue(JsonValue v)
            {
                v ??= DefaultValue(Kind);
                // the renderer re-applies an editor's text only when its rev changes
                if (Kind == CtrlKind.Line && v.ToString() != Value.ToString()) Rev++;
                Value = v;
            }

            public void setText(string text) => setValue(JsonValue.String(text ?? ""));
            public void set(bool v) => setValue(JsonValue.Bool(v));
            public void setEnabled(bool v) => Enabled = v;
            public void setVisible(bool v) => Visible = v;
            public void setTentative(bool v) => Tentative = v;
            public bool getTentative() => Tentative;

            public bool getBool() => Value.Kind == JsonKind.String ? !string.IsNullOrEmpty(Value.AsString()) : Value.AsBool();
            public int getInt() => (int)Value.AsDouble();
            public string getString() => Value.AsString() ?? "";
            // LLComboBox::setCurrentByIndex / getCurrentIndex
            public void setCurrentByIndex(int index) => Value = JsonValue.Number(Items != null && index >= 0 && index < Items.Length ? index : -1);
            public int getCurrentIndex() => getInt();

            public JsonValue ToWidget()
            {
                JsonValue w = JsonValue.Object().Set("visible", Visible).Set("enabled", Enabled);
                if (Tentative) w.Set("tentative", true);
                switch (Kind)
                {
                    case CtrlKind.Check: w.Set("value", getBool()); break;
                    case CtrlKind.Spin:
                        w.Set("value", getInt()).Set("min", Min).Set("max", Max).Set("increment", Increment)
                         .Set("text", getInt().ToString(System.Globalization.CultureInfo.InvariantCulture));
                        break;
                    case CtrlKind.Line: w.Set("text", getString()).Set("rev", Rev); break;
                    case CtrlKind.Text: w.Set("text", getString()); break;
                    case CtrlKind.Combo:
                    {
                        JsonValue items = JsonValue.Array();
                        foreach (string i in Items ?? Array.Empty<string>())
                        {
                            items.Add(JsonValue.Object().Set("label", i).Set("value", i));
                        }
                        w.Set("items", items).Set("index", getCurrentIndex());
                        break;
                    }
                }
                return w;
            }
        }

        /// <summary>A whitelist row (LLScrollListItem: the icon column and the entry column).</summary>
        internal sealed class WhiteListRow
        {
            public string Id;
            public string Icon;     // "" or "Parcel_Exp_Color"
            public string Entry;
        }

        // ---- LLPanelMediaSettingsGeneral ---------------------------------------------------------------------------

        internal sealed class PanelGeneral
        {
            // CHECKERBOARD_DATA_URL: the preview's "preview goes here" page (CF-PORT-NEXT(MEDIA): the preview)
            public readonly Ctrl mAutoLoop = new Ctrl(LLMediaEntry.AUTO_LOOP_KEY, CtrlKind.Check);
            public readonly Ctrl mAutoPlay = new Ctrl(LLMediaEntry.AUTO_PLAY_KEY, CtrlKind.Check);
            public readonly Ctrl mAutoScale = new Ctrl(LLMediaEntry.AUTO_SCALE_KEY, CtrlKind.Check);
            public readonly Ctrl mAutoZoom = new Ctrl(LLMediaEntry.AUTO_ZOOM_KEY, CtrlKind.Check);
            public readonly Ctrl mCurrentURL = new Ctrl(LLMediaEntry.CURRENT_URL_KEY, CtrlKind.Text) { Enabled = false };
            public readonly Ctrl mFirstClick = new Ctrl(LLMediaEntry.FIRST_CLICK_INTERACT_KEY, CtrlKind.Check) { Visible = false, Enabled = false };
            public readonly Ctrl mHeightPixels = new Ctrl(LLMediaEntry.HEIGHT_PIXELS_KEY, CtrlKind.Spin, JsonValue.Number(256));
            public readonly Ctrl mHomeURL = new Ctrl(LLMediaEntry.HOME_URL_KEY, CtrlKind.Line);
            public readonly Ctrl mWidthPixels = new Ctrl(LLMediaEntry.WIDTH_PIXELS_KEY, CtrlKind.Spin, JsonValue.Number(256));
            public readonly Ctrl mFailWhiteListText = new Ctrl("home_fails_whitelist_label", CtrlKind.Other) { Visible = false };
            public readonly Ctrl mResetBtn = new Ctrl("current_url_reset_btn", CtrlKind.Button);
            public readonly Ctrl mCurrentUrlLabel = new Ctrl("current_url_label", CtrlKind.Other);
            public bool mMediaEditable;

            public IEnumerable<Ctrl> All => new[]
            {
                mAutoLoop, mAutoPlay, mAutoScale, mAutoZoom, mCurrentURL, mFirstClick, mHeightPixels, mHomeURL,
                mWidthPixels, mFailWhiteListText, mResetBtn, mCurrentUrlLabel,
            };

            // LLPanelMediaSettingsGeneral::draw
            public void draw()
            {
                // TODO: we need to call this repeatedly until the floater panels are fully
                // created but once we have a valid answer, we should stop looking here - the
                // commit callback will handle it
                checkHomeUrlPassesWhitelist();

                // enable/disable pixel values image entry based on auto scale checkbox
                if (!mAutoScale.getBool())
                {
                    mWidthPixels.setEnabled(true);
                    mHeightPixels.setEnabled(true);
                }
                else
                {
                    mWidthPixels.setEnabled(false);
                    mHeightPixels.setEnabled(false);
                }

                // enable/disable UI based on type of media
                bool reset_button_is_active = true;
                // CF-PORT-NEXT(MEDIA): mPreviewMedia (LLMediaCtrl "preview_media") is not ported: no media plugin, so
                // the pluginSupportsMediaTime() branch (current URL / reset / auto loop states) never runs, as when
                // Firestorm's preview has no plugin yet

                // current URL can change over time, update it here
                updateCurrentUrl();

                bool user_can_press_reset = mMediaEditable;

                // several places modify this widget so we must collect states in one place
                if (reset_button_is_active)
                {
                    // user has perms to press reset button and it is active
                    if (user_can_press_reset)
                    {
                        mResetBtn.setEnabled(true);
                    }
                    // user does not has perms to press reset button and it is active
                    else
                    {
                        mResetBtn.setEnabled(false);
                    }
                }
                else
                // reset button is inactive so we just slam it to off - other states don't matter
                {
                    mResetBtn.setEnabled(false);
                }
            }

            // static
            public void clearValues(bool editable, bool update_preview = true)
            {
                mAutoLoop.clear();
                mAutoPlay.clear();
                mAutoScale.clear();
                mAutoZoom.clear();
                mCurrentURL.clear();
                mFirstClick.clear();
                mHeightPixels.clear();
                mHomeURL.clear();
                mWidthPixels.clear();
                mAutoLoop.setEnabled(editable);
                mAutoPlay.setEnabled(editable);
                mAutoScale.setEnabled(editable);
                mAutoZoom.setEnabled(editable);
                mCurrentURL.setEnabled(editable);
                mFirstClick.setEnabled(editable);
                mHeightPixels.setEnabled(editable);
                mHomeURL.setEnabled(editable);
                mWidthPixels.setEnabled(editable);
                if (update_preview)
                {
                    updateMediaPreview();
                }
            }

            // static
            public static bool isMultiple()
            {
                // IF all the faces have media (or all dont have media)
                if (mIdenticalHasMediaInfo)
                {
                    if (mMultipleMedia)
                    {
                        return true;
                    }
                }
                else
                {
                    if (mMultipleValidMedia)
                    {
                        return true;
                    }
                }
                return false;
            }

            // static
            public void initValues(JsonValue _media_settings, bool editable)
            {
                mMediaEditable = editable;

                JsonValue media_settings = _media_settings.Clone();

                if (isMultiple())
                {
                    // *HACK:  "edit" the incoming media_settings
                    media_settings.Set(LLMediaEntry.CURRENT_URL_KEY, LLPanelFaceMedia.MULTIPLE_MEDIA);
                    media_settings.Set(LLMediaEntry.HOME_URL_KEY, LLPanelFaceMedia.MULTIPLE_MEDIA);
                }

                (string key_name, Ctrl ctrl_ptr, string ctrl_type)[] data_set =
                {
                    (LLMediaEntry.AUTO_LOOP_KEY, mAutoLoop, "LLCheckBoxCtrl"),
                    (LLMediaEntry.AUTO_PLAY_KEY, mAutoPlay, "LLCheckBoxCtrl"),
                    (LLMediaEntry.AUTO_SCALE_KEY, mAutoScale, "LLCheckBoxCtrl"),
                    (LLMediaEntry.AUTO_ZOOM_KEY, mAutoZoom, "LLCheckBoxCtrl"),
                    (LLMediaEntry.CURRENT_URL_KEY, mCurrentURL, "LLTextBox"),
                    (LLMediaEntry.HEIGHT_PIXELS_KEY, mHeightPixels, "LLSpinCtrl"),
                    (LLMediaEntry.HOME_URL_KEY, mHomeURL, "LLLineEditor"),
                    (LLMediaEntry.FIRST_CLICK_INTERACT_KEY, mFirstClick, "LLCheckBoxCtrl"),
                    (LLMediaEntry.WIDTH_PIXELS_KEY, mWidthPixels, "LLSpinCtrl"),
                };

                foreach (var d in data_set)
                {
                    string base_key = d.key_name;
                    string tentative_key = base_key + LLPanelFaceMedia.TENTATIVE_SUFFIX;
                    // TODO: CP - I bet there is a better way to do this using Boost
                    if (media_settings.Has(base_key))
                    {
                        if (d.ctrl_type == "LLLineEditor")
                        {
                            d.ctrl_ptr.setText(media_settings[base_key].AsString());
                        }
                        else if (d.ctrl_type == "LLCheckBoxCtrl")
                        {
                            d.ctrl_ptr.setValue(JsonValue.Bool(media_settings[base_key].AsBool()));
                        }
                        else if (d.ctrl_type == "LLComboBox")
                        {
                            d.ctrl_ptr.setCurrentByIndex(media_settings[base_key].AsInt());
                        }
                        else if (d.ctrl_type == "LLSpinCtrl")
                        {
                            d.ctrl_ptr.setValue(JsonValue.Number(media_settings[base_key].AsInt()));
                        }
                        else
                        {
                            // LLTextBox::setValue
                            d.ctrl_ptr.setValue(JsonValue.String(media_settings[base_key].AsString() ?? ""));
                        }

                        d.ctrl_ptr.setEnabled(mMediaEditable);
                        d.ctrl_ptr.setTentative(media_settings[tentative_key].AsBool());
                    }
                }
            }

            // Helper to set media control to media URL as required
            public void updateMediaPreview()
            {
                if (LLPanelFaceMedia.MULTIPLE_MEDIA == mHomeURL.getString())
                {
                    return;
                }
                // CF-PORT-NEXT(MEDIA): mPreviewMedia->navigateTo(home URL, or CHECKERBOARD_DATA_URL when it is empty):
                // the preview browser (LLMediaCtrl) is not ported; the renderer draws its area as unported
            }

            // virtual
            public void onClose(bool app_quitting)
            {
                // CF-PORT-NEXT(MEDIA): mPreviewMedia->unloadMediaSource()
            }

            public void checkHomeUrlPassesWhitelist()
            {
                // parent floater has not constructed the security panel yet
                if (sSecurity == null)
                    return;

                string home_url = getHomeUrl();
                if (string.IsNullOrEmpty(home_url) || sSecurity.urlPassesWhiteList(home_url))
                {
                    // Home URL is empty or passes the white list so hide the warning message
                    mFailWhiteListText.setVisible(false);
                }
                else
                {
                    // Home URL does not pass the white list so show the warning message
                    mFailWhiteListText.setVisible(true);
                }
            }

            // static
            public void onCommitHomeURL()
            {
                // check home url passes whitelist and display warning if not
                checkHomeUrlPassesWhitelist();

                updateMediaPreview();
            }

            // static
            public void onBtnResetCurrentUrl()
            {
                navigateHomeSelectedFace(false);
            }

            public void preApply()
            {
                // Make sure the home URL entry is committed
                // (the renderer committed it: its text field lost focus to the button)
                onCommitHomeURL();
            }

            public void getValues(JsonValue fill_me_in, bool include_tentative = true)
            {
                if (include_tentative || !mAutoLoop.getTentative()) fill_me_in.Set(LLMediaEntry.AUTO_LOOP_KEY, mAutoLoop.getBool());
                if (include_tentative || !mAutoPlay.getTentative()) fill_me_in.Set(LLMediaEntry.AUTO_PLAY_KEY, mAutoPlay.getBool());
                if (include_tentative || !mAutoScale.getTentative()) fill_me_in.Set(LLMediaEntry.AUTO_SCALE_KEY, mAutoScale.getBool());
                if (include_tentative || !mAutoZoom.getTentative()) fill_me_in.Set(LLMediaEntry.AUTO_ZOOM_KEY, mAutoZoom.getBool());
                //Don't fill in current URL: this is only supposed to get changed via navigate
                // if (include_tentative || !mCurrentURL->getTentative()) fill_me_in[LLMediaEntry::CURRENT_URL_KEY] = mCurrentURL->getValue();
                if (include_tentative || !mHeightPixels.getTentative()) fill_me_in.Set(LLMediaEntry.HEIGHT_PIXELS_KEY, mHeightPixels.getInt());
                // Don't fill in the home URL if it is the special "Multiple Media" string!
                if ((include_tentative || !mHomeURL.getTentative())
                    && LLPanelFaceMedia.MULTIPLE_MEDIA != mHomeURL.getString())
                    fill_me_in.Set(LLMediaEntry.HOME_URL_KEY, mHomeURL.getString());
                if (include_tentative || !mFirstClick.getTentative()) fill_me_in.Set(LLMediaEntry.FIRST_CLICK_INTERACT_KEY, mFirstClick.getBool());
                if (include_tentative || !mWidthPixels.getTentative()) fill_me_in.Set(LLMediaEntry.WIDTH_PIXELS_KEY, mWidthPixels.getInt());
            }

            public void postApply()
            {
                // Make sure to navigate to the home URL if the current URL is empty and
                // autoplay is on
                navigateHomeSelectedFace(true);
            }

            public bool navigateHomeSelectedFace(bool only_if_current_is_empty)
            {
                // functor_navigate_media
                Func<MediaSelection.Node, int, bool> functor_navigate_media = (node, face) =>
                {
                    MediaObject @object = node.Object;
                    if (@object != null && node.Modify)
                    {
                        LLMediaEntry media_data = @object.getTEMediaData(face);
                        if (media_data != null)
                        {
                            if (!only_if_current_is_empty || (string.IsNullOrEmpty(media_data.CurrentURL) && media_data.AutoPlay))
                            {
                                LLViewerMediaImpl media_impl = LLViewerMedia.getMediaImplFromTextureID(media_data.MediaID);
                                if (media_impl != null)
                                {
                                    media_impl.setPriority(EPriority.PRIORITY_NORMAL);
                                    media_impl.navigateHome();

                                    if (!only_if_current_is_empty)
                                    {
                                        JsonValue md = JsonValue.Object().Set(LLMediaEntry.CURRENT_URL_KEY, "");
                                        @object.mergeIntoTEMediaData(face, md);
                                    }
                                    return true;
                                }
                            }
                        }
                    }
                    return false;
                };

                bool all_face_media_navigated = false;
                MediaSelection selected_objects = LLPanelFaceMedia.Selection;
                selected_objects.getSelectedTEValue(functor_navigate_media, ref all_face_media_navigated);

                if (all_face_media_navigated)
                {
                    // functor_sync_to_server
                    foreach (MediaSelection.Node node in selected_objects.Nodes)
                    {
                        MediaObject volume = node.Object;
                        if (volume != null)
                        {
                            volume.sendMediaDataUpdate();
                        }
                    }
                }

                // Note: we don't update the 'current URL' field until the media data itself changes

                return all_face_media_navigated;
            }

            public string getHomeUrl() => mHomeURL.getString();

            public void updateCurrentUrl()
            {
                // Get the current URL from the selection
                LLMediaEntry default_media_data = new LLMediaEntry();
                string value_str = default_media_data.CurrentURL;
                bool identical = LLPanelFaceMedia.Selection.getSelectedTEValue((node, face) =>
                {
                    LLMediaEntry m = MediaSelection.MediaData(node, face);
                    return m != null ? m.CurrentURL : default_media_data.CurrentURL;
                }, ref value_str);
                mCurrentURL.setText(value_str);
                mCurrentURL.setTentative(identical);

                if (isMultiple())
                {
                    mCurrentURL.setText(LLPanelFaceMedia.MULTIPLE_MEDIA);
                }
            }
        }

        // ---- LLPanelMediaSettingsSecurity --------------------------------------------------------------------------

        internal sealed class PanelSecurity
        {
            public const string ListName = LLMediaEntry.WHITELIST_KEY;
            public readonly Ctrl mEnableWhiteList = new Ctrl(LLMediaEntry.WHITELIST_ENABLE_KEY, CtrlKind.Check);
            public readonly Ctrl mWhiteListList = new Ctrl(LLMediaEntry.WHITELIST_KEY, CtrlKind.List);
            public readonly Ctrl mHomeUrlFailsWhiteListText = new Ctrl("home_url_fails_whitelist", CtrlKind.Other);
            public readonly List<WhiteListRow> Rows = new List<WhiteListRow>();
            public readonly HashSet<string> Selected = new HashSet<string>();
            public int RowsRev;
            private int mNextRowId;

            public IEnumerable<Ctrl> All => new[] { mEnableWhiteList, mHomeUrlFailsWhiteListText };

            // static
            public void initValues(JsonValue media_settings, bool editable)
            {
                (string key_name, Ctrl ctrl_ptr, string ctrl_type)[] data_set =
                {
                    (LLMediaEntry.WHITELIST_ENABLE_KEY, mEnableWhiteList, "LLCheckBoxCtrl"),
                    (LLMediaEntry.WHITELIST_KEY, mWhiteListList, "LLScrollListCtrl"),
                };

                foreach (var d in data_set)
                {
                    string base_key = d.key_name;
                    string tentative_key = base_key + LLPanelFaceMedia.TENTATIVE_SUFFIX;

                    bool enabled_overridden = false;

                    // TODO: CP - I bet there is a better way to do this using Boost
                    if (media_settings.Has(base_key))
                    {
                        if (d.ctrl_type == "LLCheckBoxCtrl")
                        {
                            d.ctrl_ptr.setValue(JsonValue.Bool(media_settings[base_key].AsBool()));
                        }
                        else if (d.ctrl_type == "LLScrollListCtrl")
                        {
                            // get control
                            deleteAllItems();

                            // points to list of white list URLs
                            JsonValue url_list = media_settings[base_key];

                            // If tentative, don't add entries
                            if (media_settings[tentative_key].AsBool())
                            {
                                mWhiteListList.setEnabled(false);
                                enabled_overridden = true;
                            }
                            else
                            {
                                // iterate over them and add to scroll list
                                foreach (JsonValue iter in url_list.Items)
                                {
                                    string entry = iter.AsString() ?? "";
                                    addWhiteListEntry(entry);
                                }
                            }
                        }
                        if (!enabled_overridden) d.ctrl_ptr.setEnabled(editable);
                        d.ctrl_ptr.setTentative(media_settings[tentative_key].AsBool());
                    }
                }

                // initial update - hides/shows status messages etc.
                updateWhitelistEnableStatus();
            }

            // static
            public void clearValues(bool editable)
            {
                mEnableWhiteList.clear();
                deleteAllItems();
                mEnableWhiteList.setEnabled(editable);
                mWhiteListList.setEnabled(editable);
            }

            public void preApply()
            {
                // no-op
            }

            public void getValues(JsonValue fill_me_in, bool include_tentative = true)
            {
                if (include_tentative || !mEnableWhiteList.getTentative())
                    fill_me_in.Set(LLMediaEntry.WHITELIST_ENABLE_KEY, mEnableWhiteList.getBool());

                if (include_tentative || !mWhiteListList.getTentative())
                {
                    // iterate over white list and extract items
                    // *NOTE: need actually set the key to be an emptyArray(), or the merge
                    // we do with this LLSD will think there's nothing to change.
                    JsonValue list = JsonValue.Array();
                    foreach (WhiteListRow row in Rows)
                    {
                        list.Add(JsonValue.String(row.Entry));
                    }
                    fill_me_in.Set(LLMediaEntry.WHITELIST_KEY, list);
                }
            }

            public void postApply()
            {
                // no-op
            }

            // Try to make a valid URL if a fragment (
            // white list list box widget and build a list to test against. Can also
            public static string makeValidUrl(string src_url)
            {
                // use LLURI to determine if we have a valid scheme
                LLURI candidate_url = new LLURI(src_url ?? "");
                if (string.IsNullOrEmpty(candidate_url.Scheme))
                {
                    // build a URL comprised of default scheme and the original fragment
                    const string default_scheme = "https://";
                    return default_scheme + src_url;
                }

                // we *could* test the "default scheme" + "original fragment" URL again
                // using LLURI to see if it's valid but I think the outcome is the same
                // in either case - our only option is to return the original URL

                // we *think* the original url passed in was valid
                return src_url;
            }

            // wrapper for testing a URL against the whitelist. We grab entries from
            // white list list box widget and build a list to test against.
            public bool urlPassesWhiteList(string test_url)
            {
                // If the whitlelist list is tentative, it means we have multiple settings.
                // In that case, we have no choice but to return true
                if (mWhiteListList.getTentative()) return true;

                // the checkUrlAgainstWhitelist(..) function works on a vector
                // of strings for the white list entries - in this panel, the white list
                // is stored in the widgets themselves so we need to build something compatible.
                var whitelist_strings = new List<string>();

                // step through whitelist widget entries and grab them as strings
                foreach (WhiteListRow row in Rows)
                {
                    whitelist_strings.Add(row.Entry);
                }

                // possible the URL is just a fragment so we validize it
                string valid_url = makeValidUrl(test_url);

                // indicate if the URL passes whitelist
                return LLMediaEntry.CheckUrlAgainstWhitelist(valid_url, whitelist_strings);
            }

            public void updateWhitelistEnableStatus()
            {
                // get the value for home URL and make it a valid URL
                string valid_url = makeValidUrl(getHomeUrl());

                // now check to see if the home url passes the whitelist in its entirity
                if (urlPassesWhiteList(valid_url))
                {
                    mEnableWhiteList.setEnabled(true);
                    mHomeUrlFailsWhiteListText.setVisible(false);
                }
                else
                {
                    mEnableWhiteList.set(false);
                    mEnableWhiteList.setEnabled(false);
                    mHomeUrlFailsWhiteListText.setVisible(true);
                }
            }

            // Add an entry to the whitelist scrollbox and indicate if the current
            // home URL passes this entry or not using an icon
            public void addWhiteListEntry(string entry)
            {
                // grab the home url
                string home_url = getHomeUrl();

                // try to make a valid URL based on what the user entered - missing scheme for example
                string valid_url = makeValidUrl(home_url);

                // check the home url against this single whitelist entry
                var whitelist_entries = new List<string> { entry };
                bool home_url_passes_entry = LLMediaEntry.CheckUrlAgainstWhitelist(valid_url, whitelist_entries);

                // build an icon cell based on whether or not the home url pases it or not
                var row = new WhiteListRow { Id = (++mNextRowId).ToString(System.Globalization.CultureInfo.InvariantCulture), Entry = entry };
                if (home_url_passes_entry || string.IsNullOrEmpty(home_url))
                {
                    row.Icon = "";
                }
                else
                {
                    row.Icon = "Parcel_Exp_Color";
                }

                // add to the white list scroll box
                Rows.Add(row);
                RowsRev++;
            }

            public void deleteAllItems()
            {
                Rows.Clear();
                Selected.Clear();
                RowsRev++;
            }

            // LLScrollListCtrl::deleteSelectedItems
            public void deleteSelectedItems()
            {
                Rows.RemoveAll(r => Selected.Contains(r.Id));
                Selected.Clear();
                RowsRev++;
            }

            // static
            public void onBtnAdd()
            {
                LLFloaterWhiteListEntry.show();
            }

            // static
            public void onBtnDel()
            {
                deleteSelectedItems();

                // contents of whitelist changed so recheck it against home url
                updateWhitelistEnableStatus();
            }

            private static string getHomeUrl() => sGeneral != null ? sGeneral.getHomeUrl() : "";
        }

        // ---- LLPanelMediaSettingsPermissions -----------------------------------------------------------------------

        internal sealed class PanelPermissions
        {
            public readonly Ctrl mControls = new Ctrl(LLMediaEntry.CONTROLS_KEY, CtrlKind.Combo) { Items = new[] { "Standard", "Mini" } };
            public readonly Ctrl mPermsOwnerInteract = new Ctrl(LLPanelFaceMedia.PERMS_OWNER_INTERACT_KEY, CtrlKind.Check);
            public readonly Ctrl mPermsOwnerControl = new Ctrl(LLPanelFaceMedia.PERMS_OWNER_CONTROL_KEY, CtrlKind.Check);
            public readonly Ctrl mPermsGroupInteract = new Ctrl(LLPanelFaceMedia.PERMS_GROUP_INTERACT_KEY, CtrlKind.Check);
            public readonly Ctrl mPermsGroupControl = new Ctrl(LLPanelFaceMedia.PERMS_GROUP_CONTROL_KEY, CtrlKind.Check);
            public readonly Ctrl mPermsWorldInteract = new Ctrl(LLPanelFaceMedia.PERMS_ANYONE_INTERACT_KEY, CtrlKind.Check);
            public readonly Ctrl mPermsWorldControl = new Ctrl(LLPanelFaceMedia.PERMS_ANYONE_CONTROL_KEY, CtrlKind.Check);
            public readonly Ctrl mPermsGroupName = new Ctrl("perms_group_name", CtrlKind.Text) { Enabled = false };
            public readonly Ctrl mControlsLabel = new Ctrl("controls_label", CtrlKind.Other);
            public readonly Ctrl mOwnerLabel = new Ctrl("owner_label", CtrlKind.Other) { Enabled = false };
            public readonly Ctrl mGroupLabel = new Ctrl("group_label", CtrlKind.Other) { Enabled = false };
            public readonly Ctrl mAnyoneLabel = new Ctrl("anyone_label", CtrlKind.Other) { Enabled = false };

            public IEnumerable<Ctrl> All => new[]
            {
                mControls, mPermsOwnerInteract, mPermsOwnerControl, mPermsGroupInteract, mPermsGroupControl,
                mPermsWorldInteract, mPermsWorldControl, mPermsGroupName, mControlsLabel, mOwnerLabel, mGroupLabel,
                mAnyoneLabel,
            };

            // virtual
            public void draw()
            {
                mPermsGroupName.setText("");
                // LLSelectMgr::selectGetGroup and the LLNameBox's name (the native selection record)
                MediaSelection sel = LLPanelFaceMedia.Selection;
                bool groups_identical = sel.GroupIdentical;
                if (groups_identical)
                {
                    mPermsGroupName.setText(sel.GroupId.isNull() ? "" : sel.GroupName);
                }
                else
                {
                    mPermsGroupName.setText("");
                }
            }

            // static
            public void clearValues(bool editable)
            {
                mControls.clear();
                mPermsOwnerInteract.clear();
                mPermsOwnerControl.clear();
                mPermsGroupInteract.clear();
                mPermsGroupControl.clear();
                mPermsWorldInteract.clear();
                mPermsWorldControl.clear();

                mControls.setEnabled(editable);
                mPermsOwnerInteract.setEnabled(editable);
                mPermsOwnerControl.setEnabled(editable);
                mPermsGroupInteract.setEnabled(editable);
                mPermsGroupControl.setEnabled(editable);
                mPermsWorldInteract.setEnabled(editable);
                mPermsWorldControl.setEnabled(editable);

                mControlsLabel.setEnabled(editable);
                mOwnerLabel.setEnabled(editable);
                mGroupLabel.setEnabled(editable);
                mPermsGroupName.setEnabled(editable);
                mAnyoneLabel.setEnabled(editable);
            }

            // static
            public void initValues(JsonValue media_settings, bool editable)
            {
                (string key_name, Ctrl ctrl_ptr, string ctrl_type)[] data_set =
                {
                    (LLMediaEntry.CONTROLS_KEY, mControls, "LLComboBox"),
                    (LLPanelFaceMedia.PERMS_OWNER_INTERACT_KEY, mPermsOwnerInteract, "LLCheckBoxCtrl"),
                    (LLPanelFaceMedia.PERMS_OWNER_CONTROL_KEY, mPermsOwnerControl, "LLCheckBoxCtrl"),
                    (LLPanelFaceMedia.PERMS_GROUP_INTERACT_KEY, mPermsGroupInteract, "LLCheckBoxCtrl"),
                    (LLPanelFaceMedia.PERMS_GROUP_CONTROL_KEY, mPermsGroupControl, "LLCheckBoxCtrl"),
                    (LLPanelFaceMedia.PERMS_ANYONE_INTERACT_KEY, mPermsWorldInteract, "LLCheckBoxCtrl"),
                    (LLPanelFaceMedia.PERMS_ANYONE_CONTROL_KEY, mPermsWorldControl, "LLCheckBoxCtrl"),
                };

                foreach (var d in data_set)
                {
                    string base_key = d.key_name;
                    string tentative_key = base_key + LLPanelFaceMedia.TENTATIVE_SUFFIX;

                    // TODO: CP - I bet there is a better way to do this using Boost
                    if (media_settings.Has(base_key))
                    {
                        if (d.ctrl_type == "LLCheckBoxCtrl")
                        {
                            // Most recent change to the "sense" of these checkboxes
                            // means the value in the checkbox matches that on the server
                            d.ctrl_ptr.setValue(JsonValue.Bool(media_settings[base_key].AsBool()));
                        }
                        else if (d.ctrl_type == "LLComboBox")
                        {
                            d.ctrl_ptr.setCurrentByIndex(media_settings[base_key].AsInt());
                        }

                        d.ctrl_ptr.setEnabled(editable);
                        d.ctrl_ptr.setTentative(media_settings[tentative_key].AsBool());
                    }
                }

                // *NOTE: If any of a particular flavor is tentative, we have to disable
                // them all because of an architectural issue: namely that we represent
                // these as a bit field, and we can't selectively apply only one bit to all selected
                // faces if they don't match.  Also see the *NOTE below.
                if (mPermsOwnerInteract.getTentative() ||
                    mPermsGroupInteract.getTentative() ||
                    mPermsWorldInteract.getTentative())
                {
                    mPermsOwnerInteract.setEnabled(false);
                    mPermsGroupInteract.setEnabled(false);
                    mPermsWorldInteract.setEnabled(false);
                }
                if (mPermsOwnerControl.getTentative() ||
                    mPermsGroupControl.getTentative() ||
                    mPermsWorldControl.getTentative())
                {
                    mPermsOwnerControl.setEnabled(false);
                    mPermsGroupControl.setEnabled(false);
                    mPermsWorldControl.setEnabled(false);
                }

                mControlsLabel.setEnabled(editable);
                mOwnerLabel.setEnabled(editable);
                mGroupLabel.setEnabled(editable);
                mPermsGroupName.setEnabled(editable);
                mAnyoneLabel.setEnabled(editable);
            }

            public void preApply()
            {
                // no-op
            }

            public void getValues(JsonValue fill_me_in, bool include_tentative = true)
            {
                // moved over from the 'General settings' tab
                if (include_tentative || !mControls.getTentative()) fill_me_in.Set(LLMediaEntry.CONTROLS_KEY, mControls.getCurrentIndex());

                const byte none = LLMediaEntry.PERM_NONE;
                const byte owner = LLMediaEntry.PERM_OWNER;
                const byte group = LLMediaEntry.PERM_GROUP;
                const byte anyone = LLMediaEntry.PERM_ANYONE;
                int control =
                    (mPermsOwnerControl.getBool() ? owner : none) |
                    (mPermsGroupControl.getBool() ? group : none) |
                    (mPermsWorldControl.getBool() ? anyone : none);
                int interact =
                    (mPermsOwnerInteract.getBool() ? owner : none) |
                    (mPermsGroupInteract.getBool() ? group : none) |
                    (mPermsWorldInteract.getBool() ? anyone : none);

                // *TODO: This will fill in the values of all permissions values, even if
                // one or more is tentative.  This is not quite the user expectation...what
                // it should do is only change the bit that was made "untentative", but in
                // a multiple-selection situation, this isn't possible given the architecture
                // for how settings are applied.
                if (include_tentative ||
                    !mPermsOwnerControl.getTentative() ||
                    !mPermsGroupControl.getTentative() ||
                    !mPermsWorldControl.getTentative())
                {
                    fill_me_in.Set(LLMediaEntry.PERMS_CONTROL_KEY, control);
                }
                if (include_tentative ||
                    !mPermsOwnerInteract.getTentative() ||
                    !mPermsGroupInteract.getTentative() ||
                    !mPermsWorldInteract.getTentative())
                {
                    fill_me_in.Set(LLMediaEntry.PERMS_INTERACT_KEY, interact);
                }
            }

            public void postApply()
            {
                // no-op
            }
        }

        // ---- LLFloaterWhiteListEntry -------------------------------------------------------------------------------

        internal static class LLFloaterWhiteListEntry
        {
            public static bool Visible;
            public static int ShowSerial;

            public static void show()
            {
                Visible = true;
                ShowSerial++;
            }

            // static
            public static void onBtnOK(string text)
            {
                PanelSecurity panel = sSecurity;
                if (panel != null)
                {
                    string white_list_item = text ?? "";

                    panel.addWhiteListEntry(white_list_item);
                    panel.updateWhitelistEnableStatus();
                }

                closeFloater();
            }

            // static
            public static void onBtnCancel() => closeFloater();

            public static void closeFloater() => Visible = false;
        }

        // ---- LLFloaterMediaSettings --------------------------------------------------------------------------------

        /// <summary>What the renderer draws (immutable; swapped whole).</summary>
        public sealed class State
        {
            public bool Visible;
            /// <summary>Bumped when the floater is shown (the renderer opens / raises its window).</summary>
            public int ShowSerial;
            /// <summary>Bumped when Widgets or Lists change.</summary>
            public int Version;
            /// <summary>{"widgets": {...}, "lists": {"whitelist": {visible, enabled}}} (the binder's "state").</summary>
            public string Widgets = "{\"widgets\":{}}";
            /// <summary>{"list": "whitelist", "rows": [...], "selected": [...]} (the binder's "list").</summary>
            public string WhiteList = "{\"list\":\"whitelist\",\"rows\":[]}";
            public bool WhiteListEntryVisible;
            public int WhiteListEntryShowSerial;
        }

        private static volatile State sCurrent = new State();
        public static State Current => sCurrent;

        private static volatile bool sHasFocus;

        /// <summary>The renderer: whether its window is the focused one (LLFloater::hasFocus). Any thread.</summary>
        public static void SetFocus(bool hasFocus) => sHasFocus = hasFocus;

        /// <summary>
        /// The user's input from the renderer's windows, in the binder's form: window "media_settings" (actions
        /// "button" {name}, "commit" {name, value | index | text}, "edit" {name, text}, "select" {list, ids}, "close")
        /// or "whitelist_entry" ("ok" {text}, "close"). Any thread; runs on the media thread in order.
        /// </summary>
        public static void PostInput(string window, string action, JsonValue fields)
        {
            MediaService.Post(() => OnInput(window, action, fields ?? JsonValue.Object()));
        }

        // sInstance: the floater exists (LLFloaterReg's instance)
        private static bool sInstance;
        private static bool sVisible;
        private static int sShowSerial;
        private static PanelGeneral sGeneral;
        private static PanelSecurity sSecurity;
        private static PanelPermissions sPermissions;
        private static bool mIdenticalHasMediaInfo = true;
        private static bool mMultipleMedia;
        private static bool mMultipleValidMedia;
        private static JsonValue mInitialValues = JsonValue.Object();
        private static readonly Ctrl mApplyBtn = new Ctrl("Apply", CtrlKind.Button);
        private static readonly Ctrl mOKBtn = new Ctrl("OK", CtrlKind.Button);
        private static readonly Ctrl mCancelBtn = new Ctrl("Cancel", CtrlKind.Button);
        private static string sLastWidgets = "";
        private static string sLastList = "";
        private static int sVersion;

        // LLFloaterMediaSettings::getInstance / LLFloaterReg::getTypedInstance: the constructor and postBuild
        private static void getInstance()
        {
            if (sInstance)
            {
                return;
            }
            sGeneral = new PanelGeneral();
            sPermissions = new PanelPermissions();
            sSecurity = new PanelSecurity();
            mIdenticalHasMediaInfo = true;
            mMultipleMedia = false;
            mMultipleValidMedia = false;
            mInitialValues = JsonValue.Object();
            // (restore the last tab viewed: the renderer's)
            sInstance = true;
        }

        /// <summary>The bridge's "media_settings" commands (media thread).</summary>
        internal static void OnCommand(string cmd)
        {
            switch (cmd)
            {
                case "create":
                    getInstance();
                    break;
                case "show":
                    // LLFloaterReg::showInstance("media_settings")
                    getInstance();
                    if (!sVisible)
                    {
                        sVisible = true;
                        onOpen();
                    }
                    sShowSerial++;
                    Publish();
                    break;
                case "hide":
                    // if (LLFloaterReg::instanceVisible("media_settings")) LLFloaterReg::hideInstance("media_settings");
                    if (sInstance && sVisible)
                    {
                        closeFloater();
                    }
                    break;
                case "applied":
                    if (sInstance && sPendingPostApply)
                    {
                        sPendingPostApply = false;
                        sGeneral.postApply();
                        sSecurity.postApply();
                        sPermissions.postApply();
                    }
                    break;
            }
        }

        private static bool sPendingPostApply;

        //static
        private static void apply()
        {
            if (haveValuesChanged())
            {
                JsonValue settings = JsonValue.Object();
                sGeneral.preApply();
                sGeneral.getValues(settings, false);
                sSecurity.preApply();
                sSecurity.getValues(settings, false);
                sPermissions.preApply();
                sPermissions.getValues(settings, false);

                // LLSelectMgr::getInstance()->selectionSetMedia(LLTextureEntry::MF_HAS_MEDIA, settings) (native)
                MediaNative.Op(JsonValue.Object()
                    .Set("op", "selection_set_media")
                    .Set("flags", LLPanelFaceMedia.MF_HAS_MEDIA)
                    .Set("data", settings));

                // postApply: on the bridge's "applied" event, after the native selectionSetMedia's media events
                sPendingPostApply = true;
            }
        }

        private static void onOpen()
        {
            if (sGeneral != null)
            {
                // media is expensive, so only load it when nessesary.
                // If we need to preload it, set volume to 0 and any pause
                // if applicable, then unpause here
                sGeneral.updateMediaPreview();
            }
        }

        private static void onClose(bool app_quitting)
        {
            sGeneral?.onClose(app_quitting);
            // LLFloaterReg::hideInstance("whitelist_entry")
            LLFloaterWhiteListEntry.closeFloater();
        }

        // LLFloater::closeFloater: onClose, then the instance is destroyed (~LLFloaterMediaSettings: sInstance = NULL)
        private static void closeFloater()
        {
            onClose(false);
            sVisible = false;
            sInstance = false;
            sGeneral = null;
            sSecurity = null;
            sPermissions = null;
            sPendingPostApply = false;
            Publish();
        }

        //static
        internal static void initValues(JsonValue media_settings, bool editable, bool has_media_info, bool multiple_media, bool multiple_valid_media)
        {
            if (!sInstance)
            {
                return;
            }
            mIdenticalHasMediaInfo = has_media_info;
            mMultipleMedia = multiple_media;
            mMultipleValidMedia = multiple_valid_media;
            if (sHasFocus) return;

            // Clear values
            sGeneral.clearValues(editable, false /*don't update preview*/);
            sSecurity.clearValues(editable);
            sPermissions.clearValues(editable);

            // update all panels with values from simulator
            sGeneral.initValues(media_settings, editable);

            sSecurity.initValues(media_settings, editable);

            sPermissions.initValues(media_settings, editable);

            // Squirrel away initial values
            mInitialValues = JsonValue.Object();
            sGeneral.getValues(mInitialValues);
            sSecurity.getValues(mInitialValues);
            sPermissions.getValues(mInitialValues);

            mApplyBtn.setEnabled(editable);
            mOKBtn.setEnabled(editable);
        }

        //static
        internal static void clearValues(bool editable)
        {
            if (sInstance)
            {
                // clean up all panels before updating
                sGeneral.clearValues(editable);
                sSecurity.clearValues(editable);
                sPermissions.clearValues(editable);
            }
        }

        // static
        private static void onBtnOK()
        {
            // commitFields(): the renderer's text field committed when it lost focus to the button

            apply();

            closeFloater();
        }

        // static
        private static void onBtnApply()
        {
            apply();

            mInitialValues = JsonValue.Object();
            sGeneral.getValues(mInitialValues);
            sSecurity.getValues(mInitialValues);
            sPermissions.getValues(mInitialValues);
        }

        // static
        private static void onBtnCancel()
        {
            closeFloater();
        }

        //private
        private static bool haveValuesChanged()
        {
            bool values_changed = false;
            // *NOTE: The code below is very inefficient.  Better to do this
            // only when data change.
            // Every frame, check to see what the values are.  If they are not
            // the same as the initial media data, enable the OK/Apply buttons
            JsonValue settings = JsonValue.Object();
            sGeneral.getValues(settings);
            sSecurity.getValues(settings);
            sPermissions.getValues(settings);
            foreach (KeyValuePair<string, JsonValue> iter in settings.Members)
            {
                string current_key = iter.Key;
                JsonValue current_value = iter.Value;
                if (!llsd_equals(current_value, mInitialValues[current_key]))
                {
                    values_changed = true;
                    break;
                }
            }
            return values_changed;
        }

        // llsdutil.cpp llsd_equals, for what the panels' getValues hold (bool, integer, string, array of strings)
        private static bool llsd_equals(JsonValue a, JsonValue b)
        {
            if (a.Kind != b.Kind) return false;
            return a.ToString() == b.ToString();
        }

        // ---- per media tick: draw() --------------------------------------------------------------------------------

        internal static void Tick()
        {
            if (!sInstance || !sVisible)
            {
                return;
            }
            // LLFloaterMediaSettings::draw: the Apply button's enabled state, then the panels' draw()
            mApplyBtn.setEnabled(haveValuesChanged());
            sGeneral.draw();
            sPermissions.draw();
            Publish();
        }

        // ---- the renderer's input ----------------------------------------------------------------------------------

        private static void OnInput(string window, string action, JsonValue f)
        {
            if (window == "whitelist_entry")
            {
                switch (action)
                {
                    case "ok": LLFloaterWhiteListEntry.onBtnOK(f["text"].AsString()); break;
                    case "close": LLFloaterWhiteListEntry.onBtnCancel(); break;
                }
                Publish();
                return;
            }
            if (!sInstance)
            {
                return;
            }
            string name = f["name"].AsString() ?? "";
            switch (action)
            {
                case "close":
                    closeFloater();
                    return;
                case "button":
                    switch (name)
                    {
                        case "OK": if (mOKBtn.Enabled) onBtnOK(); return;
                        case "Apply": if (mApplyBtn.Enabled) onBtnApply(); break;
                        case "Cancel": onBtnCancel(); return;
                        case "current_url_reset_btn": if (sGeneral.mResetBtn.Enabled) sGeneral.onBtnResetCurrentUrl(); break;
                        case "whitelist_add": sSecurity.onBtnAdd(); break;
                        case "whitelist_del": sSecurity.onBtnDel(); break;
                    }
                    break;
                case "edit":
                {
                    // LLLineEditor's keystroke: the text changes, no commit
                    Ctrl c = Find(name);
                    if (c != null && c.Kind == CtrlKind.Line && c.Enabled)
                    {
                        c.Value = JsonValue.String(f["text"].AsString() ?? "");
                        c.Tentative = false;
                    }
                    break;
                }
                case "commit":
                {
                    Ctrl c = Find(name);
                    if (c == null || !c.Enabled)
                    {
                        break;
                    }
                    // a user commit clears the control's tentative state (LLUICtrl::onCommit -> setTentative(false))
                    c.Tentative = false;
                    switch (c.Kind)
                    {
                        case CtrlKind.Check: c.Value = JsonValue.Bool(f["value"].AsBool()); break;
                        case CtrlKind.Spin:
                        {
                            double v = Math.Max(c.Min, Math.Min(c.Max, f["value"].AsDouble()));
                            c.Value = JsonValue.Number(Math.Round(v));
                            break;
                        }
                        case CtrlKind.Combo: c.setCurrentByIndex(f["index"].AsInt()); break;
                        case CtrlKind.Line:
                            c.Value = JsonValue.String(f.Has("text") ? f["text"].AsString() ?? "" : f["value"].AsString() ?? "");
                            break;
                    }
                    if (c == sGeneral.mHomeURL)
                    {
                        // childSetCommitCallback(LLMediaEntry::HOME_URL_KEY, onCommitHomeURL, this)
                        sGeneral.onCommitHomeURL();
                    }
                    break;
                }
                case "select":
                    if (f["list"].AsString() == PanelSecurity.ListName)
                    {
                        sSecurity.Selected.Clear();
                        foreach (JsonValue id in f["ids"].Items)
                        {
                            sSecurity.Selected.Add(id.AsString());
                        }
                    }
                    break;
            }
            Tick();
            Publish();
        }

        private static Ctrl Find(string name)
        {
            foreach (Ctrl c in AllCtrls())
            {
                if (c.Name == name) return c;
            }
            return null;
        }

        private static IEnumerable<Ctrl> AllCtrls()
        {
            if (!sInstance) yield break;
            foreach (Ctrl c in sGeneral.All) yield return c;
            foreach (Ctrl c in sSecurity.All) yield return c;
            foreach (Ctrl c in sPermissions.All) yield return c;
            yield return mApplyBtn;
            yield return mOKBtn;
            yield return mCancelBtn;
        }

        // ---- publishing --------------------------------------------------------------------------------------------

        private static void Publish()
        {
            string widgets = sLastWidgets;
            string list = sLastList;
            if (sInstance)
            {
                JsonValue w = JsonValue.Object();
                foreach (Ctrl c in AllCtrls())
                {
                    w.Set(c.Name, c.ToWidget());
                }
                JsonValue lists = JsonValue.Object().Set(PanelSecurity.ListName, JsonValue.Object()
                    .Set("visible", sSecurity.mWhiteListList.Visible)
                    .Set("enabled", sSecurity.mWhiteListList.Enabled));
                widgets = JsonValue.Object().Set("widgets", w).Set("lists", lists).ToString();

                JsonValue rows = JsonValue.Array();
                foreach (WhiteListRow r in sSecurity.Rows)
                {
                    JsonValue row = JsonValue.Object().Set("id", r.Id)
                        .Set("cols", JsonValue.Object().Set("0", "").Set("1", r.Entry));
                    if (!string.IsNullOrEmpty(r.Icon))
                    {
                        row.Set("icon", r.Icon);
                    }
                    rows.Add(row);
                }
                JsonValue selected = JsonValue.Array();
                foreach (string id in sSecurity.Selected)
                {
                    selected.Add(JsonValue.String(id));
                }
                list = JsonValue.Object().Set("list", PanelSecurity.ListName).Set("rows", rows).Set("selected", selected).ToString();
            }
            if (widgets != sLastWidgets || list != sLastList)
            {
                sLastWidgets = widgets;
                sLastList = list;
                sVersion++;
            }
            State cur = sCurrent;
            if (cur.Visible == sVisible && cur.ShowSerial == sShowSerial && cur.Version == sVersion &&
                cur.WhiteListEntryVisible == LLFloaterWhiteListEntry.Visible &&
                cur.WhiteListEntryShowSerial == LLFloaterWhiteListEntry.ShowSerial)
            {
                return;
            }
            sCurrent = new State
            {
                Visible = sVisible,
                ShowSerial = sShowSerial,
                Version = sVersion,
                Widgets = sLastWidgets,
                WhiteList = sLastList,
                WhiteListEntryVisible = LLFloaterWhiteListEntry.Visible,
                WhiteListEntryShowSerial = LLFloaterWhiteListEntry.ShowSerial,
            };
        }
    }
}
