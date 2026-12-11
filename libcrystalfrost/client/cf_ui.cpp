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
#include "cf_tool_model.h"
#include "cf_voice_model.h"
#include "cf_about_model.h"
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
#include "llurldispatcher.h"     // LLURLDispatcher::dispatchFromTextEditor (port/llurldispatcher.cpp)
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
            // llappviewer.cpp, verbatim
            class LLUITranslationBridge : public LLTranslationBridge
            {
            public:
                virtual std::string getString(const std::string &xml_desc)
                {
                    return LLTrans::getString(xml_desc);
                }
            };

            // llappviewer.cpp, verbatim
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

            // llappviewer.cpp: the callbacks set in LLAppViewer::init(), verbatim (UI sounds: client/cf_audio.cpp)
            // libcrystalfrost: the renderer plays UI sounds (CF_EVENT_UI_SOUND), not the audio engine; the gain is
            // the one the engine would have used (client/cf_audio.cpp)
            void ui_audio_callback(const LLUUID& uuid)
            {
                cf::audio::uiSound(uuid, false);
            }

            void deferred_ui_audio_callback(const LLUUID& uuid)
            {
                cf::audio::uiSound(uuid, true);
            }

            // llviewerwindow.h, verbatim
            struct MainPanel : public LLPanel
            {
            };

            // llviewertexteditor.cpp's LLViewerTextEditor ("text_editor", a text editor with embedded inventory items) is
            // ported: port/llviewertexteditor.cpp registers it.

            // libcrystalfrost: llui's floater callbacks (LLUI::initClass(): "Floater.Toggle", "Floater.Show", ...,
            // "Floater.Visible", "Floater.IsOpen") for the chat windows the renderer builds (fs_im_container,
            // fs_nearby_chat, imcontacts, fs_impanel): the toolbar's "chat" button, the menus. They reach the renderer
            // (cf::chat::showWindow etc.); any other name goes to LLFloaterReg as before. Replaced before any XUI is
            // built (the widgets look the callbacks up when they are built).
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

            // llviewerfloaterreg.cpp LLViewerFloaterReg::registerFloaters(), verbatim lines for the floaters that are
            // ported. CF-PORT-NEXT(UI): the others, as they are ported.
            void registerFloaters()
            {
                // CF-CUT(UI): "fs_nearby_chat", "fs_impanel", "fs_im_container" and "imcontacts": the chat windows are the
                // renderer's (port/cf_chat_model.h). Their classes are seams; LLFloaterReg's floater callbacks for these
                // names reach the renderer (routeChatFloaterCallbacks() below).
                LLFloaterReg::add("im_well_window", "floater_sys_well.xml", (LLFloaterBuildFunc)&LLFloaterReg::build<LLIMWellWindow>);
                // <FS:Ansariel> Optional legacy notification well
                // CF-PORT-NEXT(NOTIFICATIONS): the tabbed well (LLFloaterNotificationsTabbed, Firestorm's default) isn't
                // ported; only the legacy well (FSLegacyNotificationWell) registers.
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
                // llviewerfloaterreg.cpp: the upload floaters (the File menu's and the inventory's Upload; llui draws
                // them, port/llviewermenufile.cpp opens them)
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
                // the notecard and script previews (the renderer draws them: port/cf_preview_model.h)
                LLFloaterReg::add("preview_notecard", "floater_preview_notecard.xml", (LLFloaterBuildFunc)&LLFloaterReg::build<LLPreviewNotecard>/*, "preview"*/);
                LLFloaterReg::add("preview_script", "floater_script_preview.xml", (LLFloaterBuildFunc)&LLFloaterReg::build<LLPreviewLSL>, "preview_script" /*"preview"*/);
                LLFloaterReg::add("preview_scriptedit", "floater_live_lsleditor.xml", (LLFloaterBuildFunc)&LLFloaterReg::build<LLLiveLSLEditor>, "preview_script" /*"preview"*/);
                // the script editors' floaters (the renderer draws them too: port/cf_preview_model.h "tool_open")
                LLFloaterReg::add("script_colors", "floater_script_ed_prefs.xml", (LLFloaterBuildFunc)&LLFloaterReg::build<LLFloaterScriptEdPrefs>);
                LLFloaterReg::add("script_debug", "floater_script_debug.xml", (LLFloaterBuildFunc)&LLFloaterReg::build<LLFloaterScriptDebug>);
                LLFloaterReg::add("script_debug_output", "floater_script_debug_panel.xml", (LLFloaterBuildFunc)&LLFloaterReg::build<LLFloaterScriptDebugOutput>);
// [SL:KB] - Patch: Build-ScriptRecover | Checked: 2011-11-23 (Catznip-3.2.0) | Added: Catznip-3.2.0
                LLFloaterReg::add("script_recover", "floater_script_recover.xml", (LLFloaterBuildFunc)&LLFloaterReg::build<LLFloaterScriptRecover>);
// [/SL:KB]
            }

            // libcrystalfrost: Firestorm's own headless window, with what LLWindowWin32 gives the UI that the renderer
            // provides here: the system UI scale (LLWindowWin32::getSystemUISize(), the monitor's DPI scale) and
            // the clipboard (LLWindowWin32's, verbatim but for the window handle: the clipboard belongs to no
            // window here).
            class FSWindow : public LLWindowHeadless
            {
            public:
                using LLWindowHeadless::LLWindowHeadless;

                F32 getSystemUISize() override { return mSystemUISize; }
                F32 mSystemUISize = 1.f;

                // LLWindowWin32::flashIcon() / spawnWebBrowser(): the window and the system browser are the
                // renderer's (CF_EVENT_FLASH_WINDOW, CF_EVENT_OPEN_URL through the notification bridge)
                void flashIcon(F32 seconds) override { cf::notify::flashWindow(seconds); }
                void spawnWebBrowser(const std::string& escaped_url, bool async) override
                {
                    cf::notify::openUrl(escaped_url);
                }

                // LLWindowWin32: the cursor position the window last reported (WM_MOUSEMOVE), in window coordinates
                // (y down), and the conversions between window and GL coordinates over the client height (here the
                // renderer's window height).
                LLCoordWindow mCursorPosition;
                S32 mClientWidth = 0;
                S32 mClientHeight = 0;

                // LLWindowWin32::getSize(): the window's size (here the renderer's client area: there is no frame).
                // LLWindowHeadless reports nothing, and llui places drop-down menus against it
                // (LLMenuItemBranchDownGL::openMenu() keeps a menu inside the window's width).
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

                // LLWindowWin32::setCursorPosition(): the warp (LLViewerWindow::moveCursorToCenter(), the tools that
                // hide the cursor). The renderer's pointer is locked while it is hidden (the UI state's
                // "cursor_hidden"), so only this window's position moves; the renderer then sends relative motion
                // (the "mouse_delta" op) from it.
                bool setCursorPosition(LLCoordWindow position) override
                {
                    mCursorPosition = position;
                    return true;
                }

                // LLWindowWin32, verbatim but for the system cursor (ShowCursor(): the renderer's)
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

            // libcrystalfrost: the headless keyboard, with the modifier keys the renderer reports
            // (LLKeyboardWin32::currentMask() reads them from the OS).
            class FSKeyboard : public LLKeyboardHeadless
            {
            public:
                MASK currentMask(bool for_mouse_event) override { return mMask; }
                MASK mMask = MASK_NONE;
            };

            // The LLViewerWindow members the UI start-up keeps.
            FSWindow*           sWindow = nullptr;  // gViewerWindow->mWindow (LLWindowManager::destroyWindow() deletes it)
            LLRootView*         sRootView = nullptr;
            MainPanel*          sMainView = nullptr;
            LLPopupView*        sPopupView = nullptr;           // LLViewerWindow::mPopupView
            LLPanel*            sChicletContainer = nullptr;    // LLViewerWindow::mChicletContainer
            LLView*             sFloaterSnapRegion = nullptr;   // LLViewerWindow::mFloaterSnapRegion
            // LLViewerWindow's notification channels (mSystemChannel, mCommunicationChannel, mAlertsChannel,
            // mModalAlertsChannel): the handlers' parent channels, and the alert hooks
            LLNotificationChannelPtr sSystemChannel;
            LLNotificationChannelPtr sCommunicationChannel;
            LLNotificationChannelPtr sAlertsChannel;
            LLNotificationChannelPtr sModalAlertsChannel;

            // llappviewer.cpp LLAppViewer::initStrings(), verbatim but for the missing-file crash report
            bool initStrings(std::string& error)
            {
                LL_PROFILE_ZONE_SCOPED;

                std::string strings_file = "strings.xml";
                std::string strings_path_full = gDirUtilp->findSkinnedFilenameBaseLang(LLDir::XUI, strings_file);
                if (strings_path_full.empty() || !LLFile::isfile(strings_path_full))
                {
                    // libcrystalfrost: Firestorm shows the missing-files message and LL_ERRS; the library reports it.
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
                // CF-CUT(MISC): LLVersionInfo is not in the library; the viewer generation stays the strings.xml default
                // LLStringUtil:: format_map_t gen_args;
                // gen_args["[VERSION]"] = llformat("%d", LLVersionInfo::getInstance()->getMajor());
                // LLTrans::setDefaultArg("[VIEWER_GENERATION]", LLTrans::getString("VIEWER_GENERATION", gen_args));
                // LLTrans::setDefaultArg("[SHORT_VIEWER_GENERATION]", LLTrans::getString("SHORT_VIEWER_GENERATION", gen_args));
                // </FS:Ansariel>
                return true;
            }
        }

        bool initClasses(std::string& error)
        {
            // LLAppViewer::initConfiguration(): the skin folders from the settings, then the colours.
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
                // CF-CUT(MISC): loadSettingsFromDirectory("CurrentSkin"): a skin's settings.xml overrides (the
                // shipped skins have none); its colors.xml is LLUIColorTable's, below
// [/SL:KB]
            }
            // LLAppViewer::loadColorSettings()
            LLUIColorTable::instance().loadFromSettings();

            // LLAppViewer::init()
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

            // libcrystalfrost: the chat windows' floater callbacks reach the renderer (see routeChatFloaterCallbacks()),
            // and the chat model's renderer channels (port/cf_chat_model.h)
            routeChatFloaterCallbacks();
            cf::chat::init();
            // libcrystalfrost: the profile and pay models' renderer channels (port/cf_profile_model.h)
            cf::profile::init();
            cf::pay::init();
            // libcrystalfrost: the group windows' models (port/cf_group_model.h)
            cf::group::init();
            // libcrystalfrost: the search window's and the avatar picker's models (port/cf_search_model.h)
            cf::search::init();
            // libcrystalfrost: the world map's model (port/cf_world_map_model.h)
            cf::worldmap::init();
            // libcrystalfrost: the toolbars, the bottom tray and the toybox (port/cf_toolbar_model.h)
            cf::toolbars::init();
            // libcrystalfrost: the stream title floater (port/cf_streamtitle_model.h)
            cf::streamtitle::init();
            // libcrystalfrost: the top menu bar (port/cf_menubar_model.h)
            cf::menubar::init();
            cf::contextmenu::init();      // libcrystalfrost: the right-click menus as the renderer's
            // libcrystalfrost: the progress screen (port/cf_progress_model.h)
            cf::progress::init();
            // libcrystalfrost: the status bar (port/cf_statusbar_model.h)
            cf::statusbar::init();
            // libcrystalfrost: the navigation bar (port/cf_navbar_model.h)
            cf::navbar::init();
            // libcrystalfrost: the status bar's pulldowns (port/cf_pulldown_model.h)
            cf::pulldown::init();
            // libcrystalfrost: the build floater (port/cf_build_model.h)
            cf::build::init();
            cf::object_tools::init();   // generic object tools for renderer windows (port/cf_object_tools.h)
            // libcrystalfrost: the build tools' manipulators (port/cf_manip_model.h)
            cf::manip::init();
            // libcrystalfrost: the renderer's LLToolMgr, mirrored (port/cf_tool_model.h)
            cf::tools::init();
            // libcrystalfrost: the voice floaters (port/cf_voice_model.h)
            cf::voice_ui::init();
            // libcrystalfrost: the About floater (port/cf_about_model.h)
            cf::about_ui::init();
            // libcrystalfrost: the preferences and the floaters they open (port/cf_prefs_model.h)
            cf::prefs_ui::init();
            // libcrystalfrost: the colour picker (port/cf_colorpicker_model.h)
            cf::color_picker::init();
            // libcrystalfrost: the texture picker (port/cf_texturepicker_model.h)
            cf::texture_picker::init();
            // libcrystalfrost: the inventory floaters (port/cf_inventory_model.h)
            cf::inventory::init();
            // libcrystalfrost: the upload floaters (port/cf_upload_model.h)
            cf::upload::init();
            // libcrystalfrost: drag and drop driven by the renderer (port/cf_dnd_model.h)
            cf::dnd::init();
            // libcrystalfrost: the OS file picker, opened by the renderer (port/cf_file_picker.h)
            cf::file_picker::init();
            // libcrystalfrost: the chiclet bar (port/cf_chiclet_model.h)
            cf::chiclets::init();
            // libcrystalfrost: the notecard and script windows (port/cf_preview_model.h)
            cf::preview::init();

            // the notecards' spell checking (llappviewer.cpp LLAppViewer::init, verbatim; port/llviewercontrol.cpp's
            // handleSpellCheckChanged applies later changes). Without hunspell (CF_HUNSPELL off) LLSpellChecker is the
            // disabled stand-in of port/stubs/cf_llui_stubs.cpp.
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

            // CF-CUT(MISC): loadLocalizedSettingsComments() (translated setting comments, for the debug settings floater)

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

            // LLAppViewer::init(), after the strings:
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

            // LLUrlAction's open-URL callbacks, as LLAppViewer::init sets them: LLWeb::loadURL applies
            // PreferredBrowserBehavior (system browser, or the built-in one: CF_EVENT_OPEN_URL to the renderer)
            LLUrlAction::setOpenURLCallback([](const std::string& url)
                                            { LLWeb::loadURL(url, LLStringUtil::null, LLStringUtil::null); });
            LLUrlAction::setOpenURLInternalCallback([](const std::string& url)
                                                    { LLWeb::loadURLInternal(url, LLStringUtil::null, LLStringUtil::null, false); });
            LLUrlAction::setOpenURLExternalCallback([](const std::string& url)
                                                    { LLWeb::loadURLExternal(url, true, LLStringUtil::null); });
            // llappviewer.cpp LLAppViewer::init(): LLUrlAction's SLURL callback (port/llurldispatcher.cpp; the command
            // handlers register themselves, see port/llcommandhandler.h)
            LLUrlAction::setExecuteSLURLCallback(&LLURLDispatcher::dispatchFromTextEditor);
            // The renderer's web views (LLMediaCtrl's clicked SLURLs, the "web" channel, port/cf_ui_model.h):
            //   {"action":"slurl", "url"}: a secondlife:// (or hop://) link the user clicked on a web page. As
            //   LLMediaCtrl's click does, untrusted (LLURLDispatcher's "clicked" from a browser): teleports and the
            //   like that untrusted pages may only reach on a click.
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
            LLUI::getInstance()->mHelpImpl = LLViewerHelp::getInstance();   // libcrystalfrost: restored (port/llviewerhelp.cpp)

            LL_INFOS("InitInfo") << "UI initialization is done." << LL_ENDL ;

            // Load translations for tooltips
            LLFloater::initClass();
            // CF-PORT-NEXT(UI): LLUrlFloaterDispatchHandler::registerInDispatcher();

            LLToolMgr::getInstance(); // Initialize tool manager if not already instantiated
            // LLAppViewer::init(): LLViewerFloaterReg::registerFloaters(), the floaters that are ported
            registerFloaters();

            // llappviewer.cpp LLAppViewer::init(): Load settings files
            LLGroupMgr::parseRoleActions("role_actions.xml");
            return true;
        }

        bool initWindow(int width, int height, std::string& error)
        {
            // LLAppViewer::init(), just before initWindow(): Initialize event recorder
            LLViewerEventRecorder::createInstance();

            // LLViewerWindow::LLViewerWindow(): the window. libcrystalfrost: Firestorm's own headless window (it also
            // creates the headless gKeyboard); Unity is the real one.
            // LLAppViewer::initWindow(): gViewerWindow = new LLViewerWindow(window_params); (port/seams/llviewerwindow.h)
            gViewerWindow = new LLViewerWindow();
            sWindow = new FSWindow(gViewerWindow, "Firestorm", "Firestorm", 0, 0, width, height,
                                   0, false, false, false, false, false);
            sWindow->mClientWidth = width;
            sWindow->mClientHeight = height;
            delete gKeyboard;   // libcrystalfrost: LLWindowHeadless's keyboard, replaced by FSKeyboard
            gKeyboard = new FSKeyboard();
            gKeyboard->setCallbacks(gViewerWindow);
            gViewerWindow->mWindow = sWindow;
            // LLAppViewer::initWindow()
            LLUI::getInstance()->mWindow = sWindow;

            // LLViewerWindow::LLViewerWindow(): the window rectangles and the display scale
            gViewerWindow->mWindowRectRaw.set(0, height, width, 0);
            gViewerWindow->mWindowRectScaled = gViewerWindow->mWindowRectRaw;
            gViewerWindow->calcDisplayScale();

            // LLViewerWindow::LLViewerWindow(), verbatim (the channels are held here)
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

            // CF-CUT(GL): LLVertexBuffer, gGL, LLFeatureManager, LLImageGL
            // Init font system, load default fonts and generate basic glyphs
            // currently it takes aprox. 0.5 sec and we would load these fonts anyway
            // before login screen.
            gViewerWindow->initFonts();
            // CF-CUT(GL): pipeline.cpp sets the font vertex buffer and UI image display list caches from
            // CollectFontVertexBuffers; the library draws every frame into the UI draw list, so no draw is
            // replayed from a cache.
            LLFontVertexBuffer::enableBufferCollection(false);
            LLUIImage::enableDisplayListsCollection(false);
            LLFontWidthBuffer::enableBufferCollection(gSavedSettings.getBOOL("CollectFontVertexBuffers"));

            // libcrystalfrost: the UI draw list names the textures it draws: a skin image by its file, any other
            // texture by its id.
            drawlist::setTextureNamer([](const LLTexture* texture) -> std::string
            {
                // a texture whose pixels the library owns (cf_ui_pixels.h: a local GL texture, a map tile)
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

            // gTextureList.init() -> LLViewerTextureList::doPreloadImages(), the UI part
            LLUIImageList::getInstance()->initFromFile();

            const LLRect window_rect_scaled = gViewerWindow->getWindowRectScaled();   // mWindowRectScaled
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

            // LLViewerWindow::initBase()
            LLRect full_window(0, height, width, 0);

            // Login screen and main_view.xml need edit menus for preferences and browser
            LL_DEBUGS("AppInit") << "initializing edit menu" << LL_ENDL;
            initialize_edit_menu();
            initialize_spellcheck_menu(); // <FS:Zi> Set up edit menu here to get the spellcheck callbacks assigned before anyone uses them
            // CF-CUT(GL): LLFontGL::loadCommonFonts();

            // <FS:Ansariel> Move console further down in the view hierarchy to not float in front of floaters!
            // Console
            llassert( !gConsole );
            LLConsole::Params cp;
            cp.name("console");
            cp.max_lines(gSavedSettings.getS32("ConsoleBufferSize"));
            // libcrystalfrost: LLViewerWindow::getChatConsoleRect(), CF-PORT-NEXT(UI) (it needs the toolbars); the
            // console spans the window until then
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
            // libcrystalfrost: the on-screen chat is the renderer's (FSConsoleUtils publishes the lines, port/cf_chat_model.h
            // "onscreen"); gConsole stays for the code that sets its options, gets no lines and draws nothing.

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

            // CF-PORT-NEXT(UI): the world view placeholder (the world is Unity's)
            sPopupView = main_view->getChild<LLPopupView>("popup_holder");
            gViewerWindow->mPopupView = sPopupView;
            // CF-PORT-NEXT(UI): the hint holder, the login panel holder, the status bar container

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
            // CF-PORT-NEXT(UI): <FS:Zi> UtilityBar::instance().init(); (the V1-style buttons next to the chat bar on
            // legacy skins)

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
            // CF-PORT-NEXT(UI): gSnapshotFloaterView

            // <FS:Ansariel> Prevent floaters being dragged under main chat bar
            LLLayoutPanel* chatbar_panel = dynamic_cast<LLLayoutPanel*>(gToolBarView->getChildView("default_chat_bar")->getParent());
            if (chatbar_panel)
            {
                chatbar_panel->setReshapePanelCallback(boost::bind(&LLFloaterView::setMainChatbarRect, gFloaterView, _1, _2));
                gFloaterView->setMainChatbarRect(chatbar_panel, chatbar_panel->getRect());
                // libcrystalfrost: the bottom chat bar is the renderer's (FSNearbyChat::showDefaultChatBar() publishes
                // "chatbar"): the llui bar's layout panel stays hidden, and nothing shows it again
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

            // CF-PORT-NEXT(UI): RecordToChatConsole (QAMode), gDebugView (LLDebugView is not ported)
            gToolTipView = gViewerWindow->getRootView()->getChild<LLToolTipView>("tooltip view");

            // llstartup.cpp STATE_LOGIN_SHOW (libcrystalfrost: there is no login screen; the menus are built once, with
            // the UI): Login screen needs menus for preferences, but we can enter this startup phase more than once.
            // (Only the right-click menus are built: port/llviewermenu.cpp.)
            if (gMenuObject == NULL)
            {
                init_menus();
                cf::menu::markMenus();      // libcrystalfrost: the items whose handler is not ported are drawn red
            }
            // llstartup.cpp STATE_LOGIN_SHOW: the normal controls are hidden until the agent reaches a region
            // (STATE_SEED_CAP_GRANTED, Session). libcrystalfrost: the login screen is Unity's, so the login menu bar
            // (menu_login.xml) is not shown either.
            gViewerWindow->setNormalControlsVisible( false );
            if (gLoginMenuBarView)
            {
                gLoginMenuBarView->setVisible( false );
                gLoginMenuBarView->setEnabled( false );
            }
            // CF-PORT-NEXT(UI): the do-not-disturb response, the progress views

            // llappviewer.cpp LLAppViewer::init(), after the window: the notification handlers and their channels.
            // Their windows are the renderer's (port/cf_notify_bridge.h).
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
            // libcrystalfrost: Firestorm runs this once per process (a relog is a new process); the library outlives
            // sessions, so only the first login does.
            static bool sDone = false;
            if (sDone)
            {
                return;
            }
            sDone = true;

            // llstartup.cpp STATE_WORLD_INIT, just before gViewerWindow->initWorldUI():
            // Initialize all our tools.  Must be done after saved settings loaded.
            LLToolMgr::getInstance()->initTools();

            // llviewerwindow.cpp LLViewerWindow::initWorldUI()
            gIMMgr = LLIMMgr::getInstance();

            if (!gNonInteractive)
            {
                LLChicletBar* chiclet_bar = LLChicletBar::getInstance();
                chiclet_bar->setShape(sChicletContainer->getLocalRect());
                chiclet_bar->setFollowsAll();
                sChicletContainer->addChild(chiclet_bar);
                sChicletContainer->setVisible(true);
            }
            // CF-PORT-NEXT(UI): gMorphView

            // libcrystalfrost: LLWorldMapView::initClass() (the static images the mini map draws too) and "Force
            // gFloaterWorldMap to initialize" (the world map's model, port/cf_world_map_model.h)
            cf::worldmap::initWorldUi();

            // Force gFloaterTools to initialize
            LLFloaterReg::getInstance("build");

            // CF-PORT-NEXT(UI): the world map floater
            // Status bar
            LLPanel* status_bar_container = gViewerWindow->getRootView()->getChild<LLPanel>("status_bar_container");
            gStatusBar = new LLStatusBar(status_bar_container->getLocalRect());
            gStatusBar->setFollowsAll();
            gStatusBar->setShape(status_bar_container->getLocalRect());
            // sync bg color with menu bar
            gStatusBar->setBackgroundColor(gMenuBarView->getBackgroundColor().get());
            // libcrystalfrost: into a parent that mutes it once the renderer draws it (port/cf_statusbar_model.h)
            //status_bar_container->addChildInBack(gStatusBar);
            cf::statusbar::makeParent(status_bar_container)->addChild(gStatusBar);
            status_bar_container->setVisible(true);

            // libcrystalfrost: main_view's navigation bar panel goes into a parent that mutes it once the renderer draws
            // it (port/cf_navbar_model.h)
            cf::navbar::adoptPanel(gViewerWindow->getRootView()->findChildView("navigation_bar"));
            LLNavigationBar::getInstance();
            // set navbar container visible which is initially hidden on the login screen,
            // the real visibility of navbar and favorites bar is done via visibility control -Zi
            LLNavigationBar::instance().getView()->setVisible(true);

            if (!gSavedSettings.getBOOL("ShowMenuBarLocation"))
            {
                gStatusBar->childSetVisible("parcel_info_panel", false);
            }

            // CF-PORT-NEXT(UI): gHUDView
            LLPanel* panel_ssf_container = gToolBarView->getChild<LLPanel>("state_management_buttons_container");

            LLPanelStandStopFlying* panel_stand_stop_flying = LLPanelStandStopFlying::getInstance();
            panel_ssf_container->addChild(panel_stand_stop_flying);

            // <FS:Ansariel> Leave this out for now until somebody wants to adjust the panel_toolbar_view.xml files...
            //LLPanelHideBeacon* panel_hide_beacon = LLPanelHideBeacon::getInstance();
            //panel_ssf_container->addChild(panel_hide_beacon);

            panel_ssf_container->setVisible(true);

            // CF-PORT-NEXT(UI): the pathfinding rebake button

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

            // CF-CUT(UI): preloading the CEF (web) floaters: destinations, the welcome pack, search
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
            // llviewerdisplay.cpp render_ui() -> gViewerWindow->draw(), recorded into the UI draw list
            // (cf_ui_draw.h): the renderer draws it.
            drawlist::beginFrame();
            cf::navbar::beforeDraw();   // libcrystalfrost: the menus the renderer draws are left out (port/cf_navbar_model.h)
            cf::popups::Mirror::beforeDrawAll();   // libcrystalfrost: popup menus the renderer draws (port/cf_popup_mirror.h)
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
            // LLWindowWin32 WM_SIZE -> LLViewerWindow::handleResize() -> reshape()
            sWindow->mClientWidth = width;
            sWindow->mClientHeight = height;
            gViewerWindow->reshape(width, height);
        }

        void setCursorPosition(int x, int y)
        {
            if (sWindow)
            {
                // GL coordinates (y up) to the window's (LLWindowWin32 keeps WM_MOUSEMOVE's client position)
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
            // libcrystalfrost: the chat model's seams (they observe singletons that outlive the UI)
            cf::chat::shutdown();
            // libcrystalfrost: the profile and pay windows' models observe singletons too (normally gone at logout)
            cf::profile::logout();
            cf::pay::logout();
            cf::group::logout();
            cf::search::logout();
            // libcrystalfrost: the world map's session state, then its floater model and the tracker
            cf::worldmap::logout();
            cf::preview::logout();
            cf::worldmap::shutdown();

            // llviewerwindow.cpp LLViewerWindow::shutdownViews(), the views created above
            // destroy menus after instantiating navbar above, as it needs
            // access to gMenuHolder
            cleanup_menus();
            gToolBarView = nullptr;     // a child of the main view
            gStatusBar = nullptr;       // a child of the status bar container
            gToolTipView = nullptr;     // a child of the root view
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
                delete sRootView;   // deletes the console and the main view with it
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
            // ~LLViewerWindow: its notification channels
            sModalAlertsChannel.reset();
            sAlertsChannel.reset();
            sCommunicationChannel.reset();
            sSystemChannel.reset();
            delete gViewerWindow;
            gViewerWindow = nullptr;
            // LLAppViewer::cleanup()
            if (LLViewerEventRecorder::instanceExists())
            {
                LLViewerEventRecorder::deleteSingleton();
            }
        }
    }
}
