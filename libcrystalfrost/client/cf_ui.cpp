/*
 * libcrystalfrost - Firestorm's UI (llui) start-up, in Firestorm's order.
 * See cf_ui.h. Each step names the Firestorm function it comes from; the
 * lines are Firestorm's, with cuts marked CF-CUT(<category>).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "cf_ui.h"
#include "cf_audio.h"
#include "cf_ui_model.h"

#include "llagent.h"
#include "llaudioengine.h"
#include "lldeferredsounds.h"

#include "llconsole.h"
#include "llfocusmgr.h"
#include "lldir.h"
#include "llfloater.h"
#include "llkeyboard.h"
#include "llnotifications.h"
#include "llpanel.h"
#include "llrootview.h"
#include "lltrans.h"
#include "lltransutil.h"
#include "llui.h"
#include "lluicolortable.h"
#include "lluictrlfactory.h"
#include "llviewercontrol.h"
#include "llweb.h"
#include "llviewereventrecorder.h"
#include "fsfloatercontacts.h"
#include "fsfloaterimcontainer.h"
#include "fsfloaterim.h"
#include "llsyswellwindow.h"
#include "llchicletbar.h"
#include "fsfloaternearbychat.h"
#include "llfloaterreg.h"
#include "llfloatersearchreplace.h"
#include "llfloatersettingsdebug.h"
#include "llfloatertools.h"
#include "llfloaterbuildoptions.h"
#include "llfloatermap.h"
#include "llfloatersidepanelcontainer.h"
#include "llsidepanelinventory.h"
#include "llworldmapview.h"
#include "lltexteditor.h"
#include "llimview.h"
#include "lllayoutstack.h"
#include "llpopupview.h"
#include "lltoolbar.h"
#include "lltoolbarview.h"
#include "lltooltip.h"
#include "llviewermenu.h"
#include "llmoveview.h"
#include "rlvfloaters.h"
#include "llfloaterpreference.h"
#include "llstatusbar.h"
#include "cf_menu_unported.h"
#include "cf_build_model.h"
#include "cf_object_tools.h"
#include "cf_manip_model.h"
#include "cf_voice_model.h"
#include "cf_prefs_model.h"
#include "cf_colorpicker_model.h"
#include "cf_texturepicker_model.h"
#include "cf_inventory_model.h"
#include "cf_upload_model.h"
#include "cf_dnd_model.h"
#include "cf_streamtitle_model.h"
#include "cf_popup_mirror.h"
#include "cf_file_picker.h"
#include "llfloaterbvhpreview.h"
#include "llfloaterimagepreview.h"
#include "llfloaternamedesc.h"
#include "fsfloatervoicecontrols.h"
#include "llfloatervoicevolume.h"
#include "llpreviewnotecard.h"
#include "llpreviewscript.h"
#include "llfloaterscriptedprefs.h"
#include "llfloaterscriptdebug.h"
#include "llfloaterscriptrecover.h"
#include "llviewerhelp.h"
#include "cf_preview_model.h"
#include "llviewertexturelist.h"
#include "llviewerwindow.h"
#include "lltoolmgr.h"
#include "llwearabletype.h"
#include "llinventorysettings.h"
#include "llwindowcallbacks.h"
#include "llwindowheadless.h"
#include "llkeyboardheadless.h"
#include "llfontvertexbuffer.h"
#include "llviewertexture.h"
#include "cf_ui_draw.h"
#include "cf_ui_pixels.h"
#include "cf_notify_bridge.h"
#include "cf_chat_model.h"
#include "cf_profile_model.h"
#include "llfloaterpay.h"
#include "cf_group_model.h"
#include "cf_search_model.h"
#include "cf_world_map_model.h"
#include "cf_teleport.h"
#include "cf_toolbar_model.h"
#include "cf_menubar_model.h"
#include "cf_context_menu_model.h"
#include "cf_progress_model.h"
#include "cf_statusbar_model.h"
#include "cf_navbar_model.h"
#include "llnavigationbar.h"
#include "cf_pulldown_model.h"
#include "cf_chiclet_model.h"
#include "llgroupmgr.h"
#include "llurlaction.h"
#include "llnotificationmanager.h"
#include "llnotificationhandler.h"
#include "llcommunicationchannel.h"

#include <set>

#include "llspellcheck.h"
#include <boost/algorithm/string.hpp>

namespace cf
{
    namespace ui
    {
        namespace
        {
            class LLUITranslationBridge : public LLTranslationBridge
            {
            public:
                virtual std::string getString(const std::string &xml_desc)
                {
                    return LLTrans::getString(xml_desc);
                }
            };

            std::set<std::string> default_trans_args;
            void init_default_trans_args()
            {
                default_trans_args.insert("SECOND_LIFE"); // World
                default_trans_args.insert("APP_NAME");
                default_trans_args.insert("CAPITALIZED_APP_NAME");
                default_trans_args.insert("CURRENT_GRID"); //<FS:AW make CURRENT_GRID a default substitution>
                default_trans_args.insert("SECOND_LIFE_GRID");
                default_trans_args.insert("SUPPORT_SITE");
                // This URL shows up in a surprising number of places in various skin
                // files. We really only want to have to maintain a single copy of it.
                default_trans_args.insert("create_account_url");
                default_trans_args.insert("DOWNLOAD_URL"); //<FS:CR> Viewer download url
                default_trans_args.insert("VIEWER_GENERATION"); // <FS:Ansariel> Viewer generation (major version number)
                default_trans_args.insert("SHORT_VIEWER_GENERATION"); // <FS:Ansariel> Viewer generation (major version number)
                default_trans_args.insert("APP_NAME_ABBR"); // <FS:Ansariel> Appreviated application title
            }

            void ui_audio_callback(const LLUUID& uuid)
            {
                cf::audio::uiSound(uuid, false);
            }

            void deferred_ui_audio_callback(const LLUUID& uuid)
            {
                cf::audio::uiSound(uuid, true);
            }

            struct MainPanel : public LLPanel
            {
            };


            void routeChatFloaterCallbacks()
            {
                LLUICtrl::CommitCallbackRegistry::Registrar& reg = LLUICtrl::CommitCallbackRegistry::defaultRegistrar();
                reg.replace("Floater.Toggle", [](LLUICtrl* ctrl, const LLSD& param) -> void
                {
                    if (cf::chat::isRendererWindow(param.asStringRef()))
                        cf::chat::showWindow(param.asStringRef(), LLSD(), true, true);
                    else
                        LLFloaterReg::toggleInstance(param.asStringRef());
                });
                reg.replace("Floater.ToggleOrBringToFront", [](LLUICtrl* ctrl, const LLSD& param) -> void
                {
                    if (cf::chat::isRendererWindow(param.asStringRef()))
                        cf::chat::showWindow(param.asStringRef(), LLSD(), true, true);
                    else
                        LLFloaterReg::toggleInstanceOrBringToFront(param.asStringRef());
                });
                reg.replace("Floater.Show", [](LLUICtrl* ctrl, const LLSD& param) -> void
                {
                    if (cf::chat::isRendererWindow(param.asStringRef()))
                        cf::chat::showWindow(param.asStringRef(), LLSD(), false, false);
                    else
                        LLFloaterReg::showInstance(param.asStringRef(), LLSD(), false);
                });
                reg.replace("Floater.ShowOrBringToFront", [](LLUICtrl* ctrl, const LLSD& param) -> void
                {
                    if (cf::chat::isRendererWindow(param.asStringRef()))
                        cf::chat::showWindow(param.asStringRef(), LLSD(), false, true);
                    else
                        LLFloaterReg::showInstanceOrBringToFront(param.asStringRef(), LLSD());
                });
                reg.replace("Floater.Hide", [](LLUICtrl* ctrl, const LLSD& param) -> void
                {
                    if (cf::chat::isRendererWindow(param.asStringRef()))
                        cf::chat::hideWindow(param.asStringRef(), LLSD());
                    else
                        LLFloaterReg::hideInstance(param.asStringRef());
                });
                LLUICtrl::EnableCallbackRegistry::Registrar& enable = LLUICtrl::EnableCallbackRegistry::defaultRegistrar();
                const auto visible = [](LLUICtrl* ctrl, const LLSD& param) -> bool
                {
                    if (cf::chat::isRendererWindow(param.asStringRef()))
                        return cf::chat::windowVisible(param.asStringRef(), LLSD());
                    return LLFloaterReg::instanceVisible(param.asStringRef(), LLSD());
                };
                enable.replace("Floater.Visible", visible);
                enable.replace("Floater.IsOpen", visible);
            }

            void registerFloaters()
            {
                LLFloaterReg::add("im_well_window", "floater_sys_well.xml", (LLFloaterBuildFunc)&LLFloaterReg::build<LLIMWellWindow>);
                // <FS:Ansariel> Optional legacy notification well
                if (gSavedSettings.getBOOL("FSInternalLegacyNotificationWell"))
                {
                    LLFloaterReg::add("notification_well_window", "floater_sys_well.xml", (LLFloaterBuildFunc)&LLFloaterReg::build<LLNotificationWellWindow>);
                }
                // </FS:Ansariel>
                LLFloaterReg::add("build", "floater_tools.xml", (LLFloaterBuildFunc)&LLFloaterReg::build<LLFloaterTools>);
                LLFloaterReg::add("build_options", "floater_build_options.xml", (LLFloaterBuildFunc)&LLFloaterReg::build<LLFloaterBuildOptions>);
                LLFloaterReg::add("search_replace", "floater_search_replace.xml", (LLFloaterBuildFunc)&LLFloaterReg::build<LLFloaterSearchReplace>);
                LLFloaterReg::add("settings_debug", "floater_settings_debug.xml", (LLFloaterBuildFunc)&LLFloaterReg::build<LLFloaterSettingsDebug>);
                LLFloaterReg::add("inventory", "floater_my_inventory.xml", (LLFloaterBuildFunc)&LLFloaterReg::build<LLFloaterSidePanelContainer>);
                LLFloaterReg::add("upload_anim_bvh", "floater_animation_bvh_preview.xml", (LLFloaterBuildFunc)&LLFloaterReg::build<LLFloaterBvhPreview>, "upload");
                LLFloaterReg::add("upload_anim_anim", "floater_animation_anim_preview.xml", (LLFloaterBuildFunc)&LLFloaterReg::build<LLFloaterAnimPreview>, "upload");
                LLFloaterReg::add("upload_image", "floater_image_preview.xml", (LLFloaterBuildFunc)&LLFloaterReg::build<LLFloaterImagePreview>, "upload");
                LLFloaterReg::add("upload_script", "floater_script_preview.xml", (LLFloaterBuildFunc)&LLFloaterReg::build<LLFloaterScriptPreview>, "upload");
                LLFloaterReg::add("upload_sound", "floater_sound_preview.xml", (LLFloaterBuildFunc)&LLFloaterReg::build<LLFloaterSoundPreview>, "upload");
                LLFloaterReg::add("mini_map", "floater_map.xml", (LLFloaterBuildFunc)&LLFloaterReg::build<LLFloaterMap>);
                LLFloaterReg::add("moveview", "floater_moveview.xml", (LLFloaterBuildFunc)&LLFloaterReg::build<LLFloaterMove>);
                LLFloaterReg::add("preferences", "floater_preferences.xml", (LLFloaterBuildFunc)&LLFloaterReg::build<LLFloaterPreference>);
                LLFloaterReg::add("prefs_proxy", "floater_preferences_proxy.xml", (LLFloaterBuildFunc)&LLFloaterReg::build<LLFloaterPreferenceProxy>);
                LLFloaterReg::add("rlv_behaviours", "floater_rlv_behaviours.xml", (LLFloaterBuildFunc)&LLFloaterReg::build<RlvFloaterBehaviours>);
                LLFloaterReg::add("rlv_console", "floater_rlv_console.xml", (LLFloaterBuildFunc)&LLFloaterReg::build<RlvFloaterConsole>);
                LLFloaterReg::add("rlv_locks", "floater_rlv_locks.xml", (LLFloaterBuildFunc)&LLFloaterReg::build<RlvFloaterLocks>);
                LLFloaterReg::add("rlv_strings", "floater_rlv_strings.xml", (LLFloaterBuildFunc)&LLFloaterReg::build<RlvFloaterStrings>);
                LLFloaterReg::add("secondary_inventory", "floater_my_inventory.xml", (LLFloaterBuildFunc)&LLSidepanelInventory::createSecondaryInventoryWindow);
                LLFloaterVoiceVolumeUtil::registerFloater();
                LLFloaterReg::add("fs_voice_controls", "floater_fs_voice_controls.xml", (LLFloaterBuildFunc)&LLFloaterReg::build<FSFloaterVoiceControls>);
                LLFloaterReg::add("incoming_call", "floater_incoming_call.xml", (LLFloaterBuildFunc)&LLFloaterReg::build<LLIncomingCallDialog>);
                LLFloaterReg::add("outgoing_call", "floater_outgoing_call.xml", (LLFloaterBuildFunc)&LLFloaterReg::build<LLOutgoingCallDialog>);
                LLFloaterReg::add("preview_notecard", "floater_preview_notecard.xml", (LLFloaterBuildFunc)&LLFloaterReg::build<LLPreviewNotecard>/*, "preview"*/);
                LLFloaterReg::add("preview_script", "floater_script_preview.xml", (LLFloaterBuildFunc)&LLFloaterReg::build<LLPreviewLSL>, "preview_script" /*"preview"*/);
                LLFloaterReg::add("preview_scriptedit", "floater_live_lsleditor.xml", (LLFloaterBuildFunc)&LLFloaterReg::build<LLLiveLSLEditor>, "preview_script" /*"preview"*/);
                LLFloaterReg::add("script_colors", "floater_script_ed_prefs.xml", (LLFloaterBuildFunc)&LLFloaterReg::build<LLFloaterScriptEdPrefs>);
                LLFloaterReg::add("script_debug", "floater_script_debug.xml", (LLFloaterBuildFunc)&LLFloaterReg::build<LLFloaterScriptDebug>);
                LLFloaterReg::add("script_debug_output", "floater_script_debug_panel.xml", (LLFloaterBuildFunc)&LLFloaterReg::build<LLFloaterScriptDebugOutput>);
// [SL:KB] - Patch: Build-ScriptRecover | Checked: 2011-11-23 (Catznip-3.2.0) | Added: Catznip-3.2.0
                LLFloaterReg::add("script_recover", "floater_script_recover.xml", (LLFloaterBuildFunc)&LLFloaterReg::build<LLFloaterScriptRecover>);
// [/SL:KB]
            }

            class FSWindow : public LLWindowHeadless
            {
            public:
                using LLWindowHeadless::LLWindowHeadless;

                F32 getSystemUISize() override { return mSystemUISize; }
                F32 mSystemUISize = 1.f;

                void flashIcon(F32 seconds) override { cf::notify::flashWindow(seconds); }
                void spawnWebBrowser(const std::string& escaped_url, bool async) override
                {
                    cf::notify::openUrl(escaped_url);
                }

                LLCoordWindow mCursorPosition;
                S32 mClientWidth = 0;
                S32 mClientHeight = 0;

                bool getSize(LLCoordScreen *size) override
                {
                    if (!size)
                    {
                        return false;
                    }
                    size->mX = mClientWidth;
                    size->mY = mClientHeight;
                    return true;
                }

                bool getSize(LLCoordWindow *size) override
                {
                    if (!size)
                    {
                        return false;
                    }
                    size->mX = mClientWidth;
                    size->mY = mClientHeight;
                    return true;
                }

                bool setCursorPosition(LLCoordWindow position) override
                {
                    mCursorPosition = position;
                    return true;
                }

                void showCursor() override
                {
                    mCursorHidden = false;
                    mHideCursorPermanent = false;
                }

                void hideCursor() override
                {
                    mCursorHidden = true;
                    mHideCursorPermanent = true;
                }

                void showCursorFromMouseMove() override
                {
                    if (!mHideCursorPermanent)
                    {
                        showCursor();
                    }
                }

                bool isCursorHidden() override
                {
                    return mCursorHidden;
                }

                bool getCursorPosition(LLCoordWindow *position) override
                {
                    if (!position)
                    {
                        return false;
                    }

                    *position = mCursorPosition;
                    return true;
                }

                bool convertCoords(LLCoordGL from, LLCoordWindow *to) override
                {
                    if (NULL == to)
                    {
                        return false;
                    }
                    to->mX = from.mX;
                    to->mY = mClientHeight - from.mY - 1;
                    return true;
                }

                bool convertCoords(LLCoordWindow from, LLCoordGL* to) override
                {
                    if (NULL == to)
                    {
                        return false;
                    }
                    to->mX = from.mX;
                    to->mY = mClientHeight - from.mY - 1;
                    return true;
                }

                bool isClipboardTextAvailable() override
                {
                    return IsClipboardFormatAvailable(CF_UNICODETEXT);
                }

                bool pasteTextFromClipboard(LLWString &dst) override
                {
                    bool success = false;

                    if (IsClipboardFormatAvailable(CF_UNICODETEXT))
                    {
                        if (OpenClipboard(NULL))
                        {
                            HGLOBAL h_data = GetClipboardData(CF_UNICODETEXT);
                            if (h_data)
                            {
                                WCHAR *utf16str = (WCHAR*) GlobalLock(h_data);
                                if (utf16str)
                                {
                                    dst = ll_convert<LLWString>(std::wstring(utf16str));
                                    LLWStringUtil::removeWindowsCR(dst);
                                    GlobalUnlock(h_data);
                                    success = true;
                                }
                            }
                            CloseClipboard();
                        }
                    }

                    return success;
                }

                bool copyTextToClipboard(const LLWString& wstr) override
                {
                    bool success = false;

                    if (OpenClipboard(NULL))
                    {
                        EmptyClipboard();

                        // Provide a copy of the data in Unicode format.
                        LLWString sanitized_string(wstr);
                        LLWStringUtil::addCRLF(sanitized_string);
                        std::wstring out_utf16 = ll_convert<std::wstring>(sanitized_string);
                        const size_t size_utf16 = (out_utf16.length() + 1) * sizeof(wchar_t);

                        // Memory is allocated and then ownership of it is transfered to the system.
                        HGLOBAL hglobal_copy_utf16 = GlobalAlloc(GMEM_MOVEABLE, size_utf16);
                        if (hglobal_copy_utf16)
                        {
                            WCHAR* copy_utf16 = (WCHAR*) GlobalLock(hglobal_copy_utf16);
                            if (copy_utf16)
                            {
                                memcpy(copy_utf16, out_utf16.c_str(), size_utf16);  /* Flawfinder: ignore */
                                GlobalUnlock(hglobal_copy_utf16);

                                if (SetClipboardData(CF_UNICODETEXT, hglobal_copy_utf16))
                                {
                                    success = true;
                                }
                            }
                        }

                        CloseClipboard();
                    }

                    return success;
                }
            };

            class FSKeyboard : public LLKeyboardHeadless
            {
            public:
                MASK currentMask(bool for_mouse_event) override { return mMask; }
                MASK mMask = MASK_NONE;
            };

            FSWindow*           sWindow = nullptr;
            LLRootView*         sRootView = nullptr;
            MainPanel*          sMainView = nullptr;
            LLPopupView*        sPopupView = nullptr;
            LLPanel*            sChicletContainer = nullptr;
            LLView*             sFloaterSnapRegion = nullptr;
            LLNotificationChannelPtr sSystemChannel;
            LLNotificationChannelPtr sCommunicationChannel;
            LLNotificationChannelPtr sAlertsChannel;
            LLNotificationChannelPtr sModalAlertsChannel;

            bool initStrings(std::string& error)
            {
                LL_PROFILE_ZONE_SCOPED;

                std::string strings_file = "strings.xml";
                std::string strings_path_full = gDirUtilp->findSkinnedFilenameBaseLang(LLDir::XUI, strings_file);
                if (strings_path_full.empty() || !LLFile::isfile(strings_path_full))
                {
                    error = "The file '" + strings_file + "' is not found in the skins";
                    return false;
                }
                LLTransUtil::parseStrings(strings_file, default_trans_args);
                LLTransUtil::parseLanguageStrings("language_settings.xml");

                // parseStrings() sets up the LLTrans substitution table. Add this one item.
                LLTrans::setDefaultArg("[sourceid]", gSavedSettings.getString("sourceid"));

                // Now that we've set "[sourceid]", have to go back through
                // default_trans_args and reinitialize all those other keys because some
                // of them, in turn, reference "[sourceid]".
                for (const std::string& key : default_trans_args)
                {
                    std::string brackets(key), nobrackets(key);
                    // Invalid to inspect key[0] if key is empty(). But then, the entire
                    // body of this loop is pointless if key is empty().
                    if (key.empty())
                        continue;

                    if (key[0] != '[')
                    {
                        // key was passed without brackets. That means that 'nobrackets'
                        // is correct but 'brackets' is not.
                        brackets = STRINGIZE('[' << brackets << ']');
                    }
                    else
                    {
                        // key was passed with brackets. That means that 'brackets' is
                        // correct but 'nobrackets' is not. Erase the left bracket.
                        nobrackets.erase(0, 1);
                        std::string::size_type length(nobrackets.length());
                        if (length && nobrackets[length - 1] == ']')
                        {
                            nobrackets.erase(length - 1);
                        }
                    }
                    // Calling LLTrans::getString() is what embeds the other default
                    // translation strings into this one.
                    LLTrans::setDefaultArg(brackets, LLTrans::getString(nobrackets));
                }

                // <FS:Ansariel> Set version number in VIEWER_GENERATION default substitute automatically
                // </FS:Ansariel>
                return true;
            }
        }

        bool initClasses(std::string& error)
        {
            init_default_trans_args();
            const LLControlVariable* skinfolder = gSavedSettings.getControl("SkinCurrent");
            if (skinfolder && LLStringUtil::null != skinfolder->getValue().asString())
            {
                // Examining "Language" may not suffice -- see LLUI::getLanguage()
                // logic. Unfortunately LLUI::getLanguage() doesn't yet do us much
                // good because we haven't yet called LLUI::initClass().
// [SL:KB] - Patch: Viewer-Skins | Checked: 2012-12-26 (Catznip-3.4)
                gDirUtilp->setSkinFolder(skinfolder->getValue().asString(),
                                         gSavedSettings.getString("SkinCurrentTheme"),
                                         gSavedSettings.getString("Language"));
// [/SL:KB]
            }
            LLUIColorTable::instance().loadFromSettings();

            // Initialize settings early so that the defaults for ignorable dialogs are
            // picked up and then correctly re-saved after launching the updater (STORM-1268).
            LLUI::settings_map_t settings_map;
            settings_map["config"] = &gSavedSettings;
            settings_map["ignores"] = &gWarningSettings;
            settings_map["floater"] = &gSavedSettings; // *TODO: New settings file
            settings_map["account"] = &gSavedPerAccountSettings;

            // <FS:Ansariel> Optional legacy notification well
            gSavedSettings.setBOOL("FSInternalLegacyNotificationWell", gSavedSettings.getBOOL("FSLegacyNotificationWell"));

            LLUI::createInstance(settings_map,
                LLUIImageList::getInstance(),
                ui_audio_callback,
                deferred_ui_audio_callback);

            routeChatFloaterCallbacks();
            cf::chat::init();
            cf::profile::init();
            cf::pay::init();
            cf::group::init();
            cf::search::init();
            cf::worldmap::init();
            cf::toolbars::init();
            cf::streamtitle::init();
            cf::menubar::init();
            cf::contextmenu::init();
            cf::progress::init();
            cf::statusbar::init();
            cf::navbar::init();
            cf::pulldown::init();
            cf::build::init();
            cf::object_tools::init();
            cf::manip::init();
            cf::voice_ui::init();
            cf::prefs_ui::init();
            cf::color_picker::init();
            cf::texture_picker::init();
            cf::inventory::init();
            cf::upload::init();
            cf::dnd::init();
            cf::file_picker::init();
            cf::chiclets::init();
            cf::preview::init();

            if (gSavedSettings.getBOOL("SpellCheck"))
            {
                std::list<std::string> dict_list;
                std::string dict_setting = gSavedSettings.getString("SpellCheckDictionary");
                boost::split(dict_list, dict_setting, boost::is_any_of(std::string(",")));
                if (!dict_list.empty())
                {
                    LLSpellChecker::setUseSpellCheck(dict_list.front());
                    dict_list.pop_front();
                    LLSpellChecker::instance().setSecondaryDictionaries(dict_list);
                }
            }

            LL_INFOS("InitInfo") << "UI initialized." << LL_ENDL ;

            // NOW LLUI::getLanguage() should work. gDirUtilp must know the language
            // for this session ASAP so all the file-loading commands that follow,
            // that use findSkinnedFilenames(), will include the localized files.
// [SL:KB] - Patch: Viewer-Skins | Checked: 2012-12-26 (Catznip-3.4)
            gDirUtilp->setSkinFolder(gDirUtilp->getSkinFolder(), gDirUtilp->getSkinThemeFolder(),LLUI::getLanguage());
// [/SL:KB]


            // Setup LLTrans after LLUI::initClass has been called.
            if (!initStrings(error))
            {
                return false;
            }

            // <FS:Ansariel> Moved down here translation system has been initialized
            // initialize LLWearableType translation bridge.
            // Will immediately use LLTranslationBridge to init LLWearableDictionary
            LLTranslationBridge::ptr_t trans = std::make_shared<LLUITranslationBridge>();
            LLWearableType::initParamSingleton(trans);
            LLSettingsType::initParamSingleton(trans);
            // </FS:Ansariel>

            // Setup notifications after LLUI::initClass() has been called.
            LLNotifications::instance();
            LL_INFOS("InitInfo") << "Notifications initialized." << LL_ENDL ;

            // LLKeyboard relies on LLUI to know what some accelerator keys are called.
            LLKeyboard::setStringTranslatorFunc( LLTrans::getKeyboardString );

            //EXT-7013 - On windows for some locale (Japanese) standard
            //datetime formatting functions didn't support some parameters such as "weekday".
            //Names for days and months localized in xml are also useful for Polish locale(STORM-107).
            std::string language = gSavedSettings.getString("Language");
            if (language == "ja" || language == "pl")
            {
                LLStringOps::setupWeekDaysNames(LLTrans::getString("dateTimeWeekdaysNames"));
                LLStringOps::setupWeekDaysShortNames(LLTrans::getString("dateTimeWeekdaysShortNames"));
                LLStringOps::setupMonthNames(LLTrans::getString("dateTimeMonthNames"));
                LLStringOps::setupMonthShortNames(LLTrans::getString("dateTimeMonthShortNames"));
                LLStringOps::setupDayFormat(LLTrans::getString("dateTimeDayFormat"));

                LLStringOps::sAM = LLTrans::getString("dateTimeAM");
                LLStringOps::sPM = LLTrans::getString("dateTimePM");
            }

            LLUrlAction::setOpenURLCallback([](const std::string& url)
                                            { LLWeb::loadURL(url, LLStringUtil::null, LLStringUtil::null); });
            LLUrlAction::setOpenURLInternalCallback([](const std::string& url)
                                                    { LLWeb::loadURLInternal(url, LLStringUtil::null, LLStringUtil::null, false); });
            LLUrlAction::setOpenURLExternalCallback([](const std::string& url)
                                                    { LLWeb::loadURLExternal(url, true, LLStringUtil::null); });
            LLUrlAction::setExecuteSLURLCallback([](const std::string& url, bool trusted_content)
            {
                return cf::group::dispatchSlurl(url, trusted_content) ||
                       cf::worldmap::dispatchSlurl(url, trusted_content) ||
                       cf::teleport::dispatchSlurl(url, trusted_content);
            });
            cf::uimodel::registerHandler("web", [](const LLSD& in)
            {
                if (in["action"].asString() == "slurl")
                {
                    const std::string url = in["url"].asString();
                    if (!url.empty())
                    {
                        LLUrlAction::clickAction(url, false);
                    }
                }
            });
            LLUI::getInstance()->mHelpImpl = LLViewerHelp::getInstance();

            LL_INFOS("InitInfo") << "UI initialization is done." << LL_ENDL ;

            // Load translations for tooltips
            LLFloater::initClass();

            LLToolMgr::getInstance(); // Initialize tool manager if not already instantiated
            registerFloaters();

            LLGroupMgr::parseRoleActions("role_actions.xml");
            return true;
        }

        bool initWindow(int width, int height, std::string& error)
        {
            LLViewerEventRecorder::createInstance();

            gViewerWindow = new LLViewerWindow();
            sWindow = new FSWindow(gViewerWindow, "Firestorm", "Firestorm", 0, 0, width, height,
                                   0, false, false, false, false, false);
            sWindow->mClientWidth = width;
            sWindow->mClientHeight = height;
            delete gKeyboard;
            gKeyboard = new FSKeyboard();
            gKeyboard->setCallbacks(gViewerWindow);
            gViewerWindow->mWindow = sWindow;
            LLUI::getInstance()->mWindow = sWindow;

            gViewerWindow->mWindowRectRaw.set(0, height, width, 0);
            gViewerWindow->mWindowRectScaled = gViewerWindow->mWindowRectRaw;
            gViewerWindow->calcDisplayScale();

            sSystemChannel.reset(new LLNotificationChannel("System", "Visible", LLNotificationFilters::includeEverything));
            sCommunicationChannel.reset(new LLCommunicationChannel("Communication", "Visible"));
            sAlertsChannel.reset(new LLNotificationsUI::LLViewerAlertHandler("VW_alerts", "alert"));
            sModalAlertsChannel.reset(new LLNotificationsUI::LLViewerAlertHandler("VW_alertmodal", "alertmodal"));

            bool ignore = gSavedSettings.getBOOL("IgnoreAllNotifications");
            LLNotifications::instance().setIgnoreAllNotifications(ignore);
            if (ignore)
            {
                LL_INFOS("Window") << "NOTE: ALL NOTIFICATIONS THAT OCCUR WILL GET ADDED TO IGNORE LIST FOR LATER RUNS." << LL_ENDL;
            }

            gViewerWindow->mWindowRectScaled.set(0, ll_round((F32)height / gViewerWindow->getDisplayScale().mV[VY]),
                                                 ll_round((F32)width / gViewerWindow->getDisplayScale().mV[VX]), 0);
            LLUI::setScaleFactor(gViewerWindow->getDisplayScale());

            // Init font system, load default fonts and generate basic glyphs
            // currently it takes aprox. 0.5 sec and we would load these fonts anyway
            // before login screen.
            gViewerWindow->initFonts();
            LLFontVertexBuffer::enableBufferCollection(false);
            LLUIImage::enableDisplayListsCollection(false);
            LLFontWidthBuffer::enableBufferCollection(gSavedSettings.getBOOL("CollectFontVertexBuffers"));

            drawlist::setTextureNamer([](const LLTexture* texture) -> std::string
            {
                if (cf::uipixels::has(texture))
                {
                    const LLViewerTexture* viewer_texture = dynamic_cast<const LLViewerTexture*>(texture);
                    return viewer_texture ? "pixels:" + viewer_texture->getID().asString() : std::string();
                }
                const LLViewerFetchedTexture* fetched = dynamic_cast<const LLViewerFetchedTexture*>(texture);
                if (!fetched)
                {
                    return std::string();
                }
                const std::string& url = fetched->getUrl();
                if (url.compare(0, 7, "file://") == 0)
                {
                    return url;
                }
                return "uuid:" + fetched->getID().asString();
            });
            drawlist::setTexturePixels([](const LLTexture* texture, U32 have_version, U32& version, S32& width,
                                          S32& height, std::vector<U8>& rgba) -> bool
            {
                return cf::uipixels::get(texture, have_version, version, width, height, rgba);
            });

            LLUIImageList::getInstance()->initFromFile();

            const LLRect window_rect_scaled = gViewerWindow->getWindowRectScaled();
            width = window_rect_scaled.getWidth();
            height = window_rect_scaled.getHeight();

            // Create container for all sub-views
            LLView::Params rvp;
            rvp.name("root");
            rvp.rect(window_rect_scaled);
            rvp.mouse_opaque(false);
            rvp.follows.flags(FOLLOWS_NONE);
            sRootView = LLUICtrlFactory::create<LLRootView>(rvp);
            gViewerWindow->mRootView = sRootView;
            LLUI::getInstance()->setRootView(sRootView);

            LLRect full_window(0, height, width, 0);

            // Login screen and main_view.xml need edit menus for preferences and browser
            LL_DEBUGS("AppInit") << "initializing edit menu" << LL_ENDL;
            initialize_edit_menu();
            initialize_spellcheck_menu(); // <FS:Zi> Set up edit menu here to get the spellcheck callbacks assigned before anyone uses them

            // <FS:Ansariel> Move console further down in the view hierarchy to not float in front of floaters!
            // Console
            llassert( !gConsole );
            LLConsole::Params cp;
            cp.name("console");
            cp.max_lines(gSavedSettings.getS32("ConsoleBufferSize"));
            cp.rect(full_window);
            cp.parse_urls(true); // <FS:Ansariel> Enable URL parsing for the chat console
            cp.background_image("Rounded_Square"); // <FS:Ansariel> Configurable background for different console types
            cp.session_support(true); // <FS:Ansariel> Session support
            cp.persist_time(gSavedSettings.getF32("ChatPersistTime"));
            cp.font_size_index(gSavedSettings.getS32("ChatConsoleFontSize"));
            cp.follows.flags(FOLLOWS_LEFT | FOLLOWS_RIGHT | FOLLOWS_BOTTOM);
            gConsole = LLUICtrlFactory::create<LLConsole>(cp);
            sRootView->addChild(gConsole);
            // </FS:Ansariel>

            //<FS:KC> Centralize a some of these volume panel callbacks
            initialize_volume_controls_callbacks();
            //</FS:KC>

            // Create the floater view at the start so that other views can add children to it.
            // (But wait to add it as a child of the root view so that it will be in front of the
            // other views.)
            MainPanel* main_view = new MainPanel();
            if (!main_view->buildFromFile("main_view.xml"))
            {
                error = "Failed to initialize viewer: Viewer couldn't process file main_view.xml";
                return false;
            }
            main_view->setShape(full_window);
            sRootView->addChild(main_view);

            sMainView = main_view;
            gViewerWindow->mMainView = main_view;

            // <FS:Zi> Moved this from the end of this function up here, so all context menus
            //         created right after this get the correct parent assigned.
            gMenuHolder = gViewerWindow->getRootView()->getChild<LLViewerMenuHolderGL>("Menu Holder");
            LLMenuGL::sMenuContainer = gMenuHolder;
            // </FS:Zi>

            sPopupView = main_view->getChild<LLPopupView>("popup_holder");
            gViewerWindow->mPopupView = sPopupView;

            // Create the toolbar view
            // Get a pointer to the toolbar view holder
            LLPanel* panel_holder = main_view->getChild<LLPanel>("toolbar_view_holder");
            // Load the toolbar view from file
            gToolBarView = LLUICtrlFactory::getInstance()->createFromFile<LLToolBarView>("panel_toolbar_view.xml", panel_holder, LLDefaultChildRegistry::instance());
            if (!gToolBarView)
            {
                error = "Failed to initialize viewer: Viewer couldn't process file panel_toolbar_view.xml";
                return false;
            }
            gToolBarView->setShape(panel_holder->getLocalRect());
            // Hide the toolbars for the moment: we'll make them visible after logging in world (see LLViewerWindow::initWorldUI())
            gToolBarView->setVisible(false);

            sFloaterSnapRegion = gToolBarView->getChild<LLView>("floater_snap_region");
            // <FS:Ansariel> Group notices, IMs and chiclets position
            //mChicletContainer = gToolBarView->getChild<LLPanel>("chiclet_container");
            if (gSavedSettings.getBOOL("InternalShowGroupNoticesTopRight"))
            {
                sChicletContainer = gToolBarView->getChild<LLPanel>("chiclet_container");
                gToolBarView->getChildView("chiclet_container_bottom")->setVisible(false);
            }
            else
            {
                gToolBarView->getChildView("chiclet_container")->setVisible(false);
                sChicletContainer = gToolBarView->getChild<LLPanel>("chiclet_container_bottom");
            }
            // </FS:Ansariel>

            // Constrain floaters to inside the menu and status bar regions.
            gFloaterView = main_view->getChild<LLFloaterView>("Floater View");
            for (S32 i = 0; i < LLToolBarEnums::TOOLBAR_COUNT; ++i)
            {
                LLToolBar * toolbarp = gToolBarView->getToolbar((LLToolBarEnums::EToolBarLocation)i);
                if (toolbarp)
                {
                    toolbarp->getCenterLayoutPanel()->setReshapeCallback(boost::bind(&LLFloaterView::setToolbarRect, gFloaterView, _1, _2));
                }
            }
            gFloaterView->setFloaterSnapView(sFloaterSnapRegion->getHandle());

            // <FS:Ansariel> Prevent floaters being dragged under main chat bar
            LLLayoutPanel* chatbar_panel = dynamic_cast<LLLayoutPanel*>(gToolBarView->getChildView("default_chat_bar")->getParent());
            if (chatbar_panel)
            {
                chatbar_panel->setReshapePanelCallback(boost::bind(&LLFloaterView::setMainChatbarRect, gFloaterView, _1, _2));
                gFloaterView->setMainChatbarRect(chatbar_panel, chatbar_panel->getRect());
                chatbar_panel->setVisible(false);
                gFloaterView->setMainChatbarRect(chatbar_panel, LLRect());
            }

            // Utility bar on legacy skins
            LLLayoutPanel* legacy_chat_panel = LLUI::getInstance()->getRootView()->findChild<LLLayoutPanel>("chat_panel");
            if (legacy_chat_panel)
            {
                legacy_chat_panel->setReshapePanelCallback(boost::bind(&LLFloaterView::setUtilityBarRect, gFloaterView, _1, _2));
                gFloaterView->setUtilityBarRect(legacy_chat_panel, legacy_chat_panel->getRect());
            }
            // </FS:Ansariel>

            gToolTipView = gViewerWindow->getRootView()->getChild<LLToolTipView>("tooltip view");

            if (gMenuObject == NULL)
            {
                init_menus();
                cf::menu::markMenus();
            }
            gViewerWindow->setNormalControlsVisible( false );
            if (gLoginMenuBarView)
            {
                gLoginMenuBarView->setVisible( false );
                gLoginMenuBarView->setEnabled( false );
            }

            // <FS:Ansariel> Init group notices, IMs and chiclets position before the
            //               screenchannel gets created
            gSavedSettings.setBOOL("InternalShowGroupNoticesTopRight", gSavedSettings.getBOOL("ShowGroupNoticesTopRight"));

            LLNotificationsUI::LLNotificationManager::getInstance();

            LL_INFOS("InitInfo") << "UI window initialized: " << width << "x" << height
                                 << ", root view with " << sRootView->getChildCount() << " children" << LL_ENDL;
            return true;
        }

        void initWorldUI()
        {
            static bool sDone = false;
            if (sDone)
            {
                return;
            }
            sDone = true;

            // Initialize all our tools.  Must be done after saved settings loaded.
            LLToolMgr::getInstance()->initTools();

            gIMMgr = LLIMMgr::getInstance();

            if (!gNonInteractive)
            {
                LLChicletBar* chiclet_bar = LLChicletBar::getInstance();
                chiclet_bar->setShape(sChicletContainer->getLocalRect());
                chiclet_bar->setFollowsAll();
                sChicletContainer->addChild(chiclet_bar);
                sChicletContainer->setVisible(true);
            }

            cf::worldmap::initWorldUi();

            // Force gFloaterTools to initialize
            LLFloaterReg::getInstance("build");

            // Status bar
            LLPanel* status_bar_container = gViewerWindow->getRootView()->getChild<LLPanel>("status_bar_container");
            gStatusBar = new LLStatusBar(status_bar_container->getLocalRect());
            gStatusBar->setFollowsAll();
            gStatusBar->setShape(status_bar_container->getLocalRect());
            // sync bg color with menu bar
            gStatusBar->setBackgroundColor(gMenuBarView->getBackgroundColor().get());
            cf::statusbar::makeParent(status_bar_container)->addChild(gStatusBar);
            status_bar_container->setVisible(true);

            cf::navbar::adoptPanel(gViewerWindow->getRootView()->findChildView("navigation_bar"));
            LLNavigationBar::getInstance();
            // set navbar container visible which is initially hidden on the login screen,
            // the real visibility of navbar and favorites bar is done via visibility control -Zi
            LLNavigationBar::instance().getView()->setVisible(true);

            if (!gSavedSettings.getBOOL("ShowMenuBarLocation"))
            {
                gStatusBar->childSetVisible("parcel_info_panel", false);
            }

            LLPanel* panel_ssf_container = gToolBarView->getChild<LLPanel>("state_management_buttons_container");

            LLPanelStandStopFlying* panel_stand_stop_flying = LLPanelStandStopFlying::getInstance();
            panel_ssf_container->addChild(panel_stand_stop_flying);

            // <FS:Ansariel> Leave this out for now until somebody wants to adjust the panel_toolbar_view.xml files...
            //LLPanelHideBeacon* panel_hide_beacon = LLPanelHideBeacon::getInstance();
            //panel_ssf_container->addChild(panel_hide_beacon);

            panel_ssf_container->setVisible(true);


            // Load and make the toolbars visible
            // Note: we need to load the toolbars only *after* the user is logged in and IW
            if (gToolBarView)
            {
                if (gSavedSettings.getBOOL("ResetToolbarSettings"))
                {
                    gToolBarView->loadDefaultToolbars();
                    gSavedSettings.setBOOL("ResetToolbarSettings", false);
                }
                else
                {
                    gToolBarView->loadToolbars();
                }
                gToolBarView->setVisible(true);
            }

        }

        void update()
        {
            if (gViewerWindow && sRootView)
            {
                gViewerWindow->updateUI();
            }
        }

        void draw()
        {
            if (!sRootView)
            {
                return;
            }
            drawlist::beginFrame();
            cf::navbar::beforeDraw();
            cf::popups::Mirror::beforeDrawAll();
            gViewerWindow->draw();
            cf::navbar::afterDraw();
            cf::popups::Mirror::afterDrawAll();
            drawlist::endFrame((F32)gViewerWindow->getWindowWidthRaw(), (F32)gViewerWindow->getWindowHeightRaw());
        }

        void setWindowSize(int width, int height, float system_ui_size)
        {
            if (!gViewerWindow || !sWindow || width <= 0 || height <= 0)
            {
                return;
            }
            if (system_ui_size > 0.f)
            {
                sWindow->mSystemUISize = system_ui_size;
            }
            sWindow->mClientWidth = width;
            sWindow->mClientHeight = height;
            gViewerWindow->reshape(width, height);
        }

        void setCursorPosition(int x, int y)
        {
            if (sWindow)
            {
                sWindow->convertCoords(LLCoordGL(x, y), &sWindow->mCursorPosition);
            }
        }

        void setModifiers(unsigned int mask)
        {
            if (FSKeyboard* keyboard = dynamic_cast<FSKeyboard*>(gKeyboard))
            {
                keyboard->mMask = (MASK)mask;
            }
        }

        LLWindow* window()
        {
            return sWindow;
        }

        void cleanup()
        {
            cf::chat::shutdown();
            cf::profile::logout();
            cf::pay::logout();
            cf::group::logout();
            cf::search::logout();
            cf::worldmap::logout();
            cf::preview::logout();
            cf::worldmap::shutdown();

            // destroy menus after instantiating navbar above, as it needs
            // access to gMenuHolder
            cleanup_menus();
            gToolBarView = nullptr;
            gStatusBar = nullptr;
            gToolTipView = nullptr;
            sPopupView = nullptr;
            sChicletContainer = nullptr;
            sFloaterSnapRegion = nullptr;
            gIMMgr = nullptr;
            gFloaterView = nullptr;
            gConsole = nullptr;
            gMenuHolder = nullptr;
            LLMenuGL::sMenuContainer = nullptr;
            if (sRootView)
            {
                LLUI::getInstance()->setRootView(nullptr);
                gViewerWindow->mRootView = nullptr;
                delete sRootView;
                sRootView = nullptr;
                sMainView = nullptr;
                gViewerWindow->mMainView = nullptr;
            }
            if (sWindow)
            {
                LLUI::getInstance()->mWindow = nullptr;
                delete sWindow;
                sWindow = nullptr;
            }
            sModalAlertsChannel.reset();
            sAlertsChannel.reset();
            sCommunicationChannel.reset();
            sSystemChannel.reset();
            delete gViewerWindow;
            gViewerWindow = nullptr;
            if (LLViewerEventRecorder::instanceExists())
            {
                LLViewerEventRecorder::deleteSingleton();
            }
        }
    }
}
