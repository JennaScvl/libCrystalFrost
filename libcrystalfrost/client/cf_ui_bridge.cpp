/*
 * libcrystalfrost - the UI bridge (see cf_ui_bridge.h).
 *
 * Snapshots (CF_EVENT_UI_VIEW, CF_EVENT_UI_VIEW_CLOSED) are off unless a test harness turns them on with
 * {"op":"snapshots","enabled":true}: the renderer draws the draw list and reads no snapshot, and a snapshot walks
 * every view (the inventory's rows included).
 *
 * Snapshot of a view (CF_EVENT_UI_VIEW json):
 *   {"id": view id, "kind": "floater" | "toolbar_view" | "console", "root": node, ...kind fields}
 *   floater:  "title", "key", "minimized", "host" (the hosting multi-floater's id, or "")
 *   console:  "now" (seconds), "persist" (ChatPersistTime), "fade" (seconds), "show" (FSShowOnscreenConsole),
 *             "font" (ChatConsoleFontSize),
 *             "paragraphs": [{"text", "added", "segments": [{"n": chars, "c": "rrggbbaa"}]}]
 * A node is {"n": name, "t": widget class, "r": [left, bottom, width, height] (in its parent, y up),
 *   "v": visible, "e": enabled, "val": value (controls), "txt": text, "cur": cursor (editors),
 *   "seg": [{"s": start, "l": length, "c": "rrggbbaa", "u": link}] (styled text), "on": toggle state (buttons),
 *   "c": [child nodes]}. An invisible node has no children listed. Sibling names repeat in XUI, so a repeated
 *   name gets "#<n>" (n = its index among the siblings sharing it); paths join node names with '/'.
 *
 * Input (cf_ui_input json), "view" is a view id and "path" a node path within it ("" = the view itself):
 *   {"op":"open", "floater": name, "key": key}      LLFloaterReg::showInstance
 *   {"op":"toggle", "floater": name, "key": key}    LLFloaterReg::toggleInstance
 *   {"op":"close", "view"}                          LLFloater::closeFloater
 *   {"op":"click", "view", "path"}                  the control's commit (a button's click)
 *   {"op":"set", "view", "path", "value", "commit"} setValue, then onCommit if "commit"
 *   {"op":"text", "view", "path", "text"}           a line or text editor's setText
 *   {"op":"char", "view", "path", "char": code}     typed character (focuses the control first)
 *   {"op":"key", "view", "path", "key": name, "mask": bits}  key press (LLKeyboard key names; mask
 *                                                   1 control, 2 alt, 4 shift); focuses the control first
 *   {"op":"focus", "view", "path"}
 *   {"op":"tab", "view", "path", "tab": name}       LLTabContainer::selectTabByName
 *   {"op":"rect", "view", "rect": [l, b, w, h]}     the user moved or resized a floater
 *   {"op":"user_quit", "from_user": bool}           the host's window was asked to close (LLViewerWindow::
 *                                                   handleCloseRequest: by the user (default) -> userQuit(), which
 *                                                   confirms; by the OS -> requestQuit()). CF_EVENT_QUIT follows.
 *   {"op":"init_world_ui"}                          test harnesses only: LLViewerWindow::initWorldUI() (the
 *                                                   toolbars) without a session; a login runs it at STATE_WORLD_INIT
 *   {"op":"rlv_enable"}                             test harnesses only: RlvHandler::setEnabled(true) without a
 *                                                   session; a login runs it at STATE_LOGIN_CLEANUP
 *   {"op":"inventory_fetch"}                        test harnesses only: LLInventoryModelBackgroundFetch::start()
 *                                                   without a session (a login runs it at STATE_INVENTORY_SEND)
 *   {"op":"snapshots", "enabled": bool}             test harnesses only: publish the view snapshots (off by default)
 *   {"op":"xui_dump", "file", "out", "width", "height"}  dev tool only: builds an XUI file with llui
 *                                                   (LLUICtrlFactory::createFromFile under a width x height panel)
 *                                                   and writes every view's class, name, rect and from_xui to "out"
 *                                                   as JSON, before any draw (the construction layout; checks
 *                                                   tools/xui_layout/xui_layout_gen.py). Floaters only:
 *                                                   "layout": true shows it and dumps after a few frames drew it;
 *                                                   "resize": [w, h] then resizes it as a user would (top left
 *                                                   fixed) and dumps after "settle" more frames (default 6; 0:
 *                                                   at once). "insert": {"file", "tabs", "at"} first builds that
 *                                                   panel file and adds it to the floater's tab container "tabs" at
 *                                                   insert_at "at", as a postBuild does. "panel_file": {"name",
 *                                                   "file"} builds the floater's panel of that name from that file
 *                                                   (a factory map panel with setXMLFilename). The dump also records
 *                                                   visibility, label / text widths, text line layouts and the
 *                                                   fonts' line heights (the C# layout runtime's checks). Registers
 *                                                   geometry stand-ins for name_list, texture_picker and
 *                                                   group_drop_target (Firestorm classes the library does not port)
 *   {"op":"notification", "id", "action", ...}      the renderer's notification window answered (see
 *                                                   port/cf_notify_bridge.h for the actions)
 *   {"op":"im_test", "from", "text", "from_id", "show"}  test harnesses only: an incoming IM (gIMMgr->addMessage);
 *                                                   "show" opens its IM window (FSFloaterIM::show)
 *   {"op":"notification_test", "what": "dialog"|"textbox"|"load_url"|"question"|"alert", "buttons", "message",
 *    "then": an answer ({"action", ...} as in "notification", sent at once for the new notification)}
 *                                                   test harnesses only: adds a script dialog etc. as the handlers would
 *   {"op":"model", "channel", "action", ...}       a UI model window's action (port/cf_ui_model.h; the channels'
 *                                                   messages and actions: port/cf_chat_model.h)
 *   {"op":"setting", "name", "value"}               sets an existing setting (gSavedSettings, else
 *                                                   gSavedPerAccountSettings; unknown names: a warning), the JSON
 *                                                   value converted to the control's type (see libcrystalfrost.h)
 *   {"op":"search_test", "what": ...}               test harnesses only: drives the search window's and the avatar
 *                                                   picker's models without a session (port/fsfloatersearch.cpp test())
 *   {"op":"map_test", "what": ...}                  test harnesses only: drives the world map's model without a session
 *                                                   (send init_world_ui first; port/cf_world_map_model.cpp test())
 *   {"op":"preview_test"}                           test harnesses only: the notecard and script windows' model state
 *                                                   (port/cf_preview_model.h) to the log
 *   {"op":"chat_test", "what": ...}                 test harnesses only: drives the chat model without a session:
 *                                                   "init" (the conversations container, contacts and nearby chat
 *                                                   as a login creates them), "nearby" (a nearby chat line through
 *                                                   LLNotificationManager::onChat: "from", "text", "from_id", "type"
 *                                                   say|shout|whisper|owner|debug, "source" agent|object|system),
 *                                                   "system" (LLIMMgr::addSystemMessage to nearby chat), "typing"
 *                                                   ("from_id", "typing": LLIMMgr::processIMTypingStart / Stop)
 *   {"op":"window", "width", "height", "ui_scale"}  the window's size in pixels and the system UI scale
 *                                                   (the monitor's DPI scale; LLViewerWindow::reshape())
 * Raw input, as Firestorm's window delivers it to LLViewerWindow (x, y in window pixels, y up from the bottom;
 * mask: 1 control, 2 alt, 4 shift; the modifiers held also set LLKeyboard::currentMask()):
 *   {"op":"mouse", "event": "move"|"down"|"up"|"double", "button": "left"|"right"|"middle", "x", "y", "mask"}
 *   {"op":"leave"}                                  the mouse left the window
 *   {"op":"wheel", "clicks", "h": false}            scroll wheel (positive = towards the user), h = horizontal
 *   {"op":"keydown", "key": name, "mask"}           LLKeyboard key names (LLKeyboard::keyFromString())
 *   {"op":"keyup", "key": name, "mask"}
 *   {"op":"unichar", "char": code, "mask"}          a typed character (WM_CHAR)
 *   {"op":"mouse_delta", "dx", "dy", "mask"}        relative motion while "cursor_hidden" (dy up)
 *
 * The draw list (CF_EVENT_UI_DRAW): data = the frame (client/cf_ui_draw.cpp), json = the UI's input state:
 *   {"hover": a view has the mouse (else the world), "captor": a view or the world's tool (a grab) captured
 *    the mouse, "hud": the mouse is over a HUD attachment (the world's tool has it, not the camera),
 *    "cursor_hidden": the library hid the cursor (mouselook, orbit, grab): lock the pointer, send mouse_delta,
 *    "kbd": a view has keyboard focus, "cursor": ECursorType, "scale": [x, y] the display scale,
 *    "mouse_rects": [[left, bottom, right, top]] scaled UI units, GL: where a view takes the mouse (the top control,
 *    then LLView::handleHover's walk; views the renderer draws itself left out). The renderer hit-tests these on its
 *    own frame: a point in none of them is the world's}
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "llimprocessing.h"
#include "llagent.h"
#include "cf_ui_bridge.h"
#include "cf_object_description.h"
#include "cf_preview_model.h"
#include "fspanellogin.h"
#include "llappviewer.h"
#include "llimview.h"
#include "fsfloaterim.h"
#include "llcachename.h"
#include "message.h"
#include "cf_notify_bridge.h"
#include "cf_ui_model.h"
#include "cf_view_mirror.h"
#include "cf_context_menu_model.h"
#include "cf_chat_model.h"
#include "fsfloaterimcontainer.h"
#include "fsfloatercontacts.h"
#include "fsfloaternearbychat.h"
#include "llnotificationmanager.h"
#include "llcontrol.h"
#include "fscommon.h"
#include "llagentdata.h"
#include "lllslconstants.h"
#include "llnotifications.h"
#include "llnotificationsutil.h"
#include "llslurl.h"
#include "llweb.h"
#include "llinventorymodelbackgroundfetch.h"

#include "cf_event_queue.h"
#include "cf_json.h"
#include "libcrystalfrost.h"

#include "llbutton.h"
#include "llflatlistview.h"
#include "llmenugl.h"
#include "llconsole.h"
#include "llfloater.h"
#include "llfloaterreg.h"
#include "llfocusmgr.h"
#include "llkeyboard.h"
#include "lllineeditor.h"
#include "llmultifloater.h"
#include "llrootview.h"
#include "llsdjson.h"
#include "llstyle.h"
#include "lltabcontainer.h"
#include "lltextbox.h"
#include "llviewborder.h"
#include "llwindowshade.h"
#include "llscrolllistctrl.h"
#include "lltrans.h"
#include "fsscrolllistctrl.h"
#include "lltextbase.h"
#include "lltexteditor.h"
#include "lltoolbarview.h"
#include "llui.h"
#include "lluictrl.h"
#include "llview.h"
#include "llviewercontrol.h"
#include "llcommandhandler.h"
#include "llstartup.h"
#include "llurldispatcher.h"
#include "llviewerwindow.h"
#include "llviewermenu.h"
#include "lltoolpie.h"
#include "llrootview.h"
#include "cf_ui.h"
#include "cf_ui_draw.h"
#include "cf_port_services.h"
#include "cf_profile_model.h"
#include "llfloaterpay.h"
#include "cf_group_model.h"
#include "cf_search_model.h"
#include "cf_world_map_model.h"
#include "rlvcommon.h"
#include "rlvhandler.h"

#include <boost/json.hpp>

#include <map>
#include <set>
#include <typeinfo>

namespace cf
{
    namespace ui
    {
        namespace bridge
        {
            namespace
            {
                const F32 SCAN_INTERVAL = 0.1f;     // full scan, seconds

                const char* const TOOLBAR_VIEW_ID = "toolbar_view";
                const char* const CONSOLE_ID = "console";

                size_t sPublishedDraw = 0;                  // hash of the last draw list and input state sent

                // libcrystalfrost: the screen rectangles (scaled UI units, GL: left, bottom, right, top) where a view
                // takes the mouse, by LLView::handleHover's own walk: a visible view under the point that is mouse
                // opaque, inside every ancestor (childrenHandleHover only reaches a child the point is inside). Views
                // the renderer draws itself (cf::mirror::rendererOwns: muted) are left out. The renderer hit-tests
                // these on its own frame, so whether a click is the UI's or the world's never waits on the library.
                void collectMouseRects(LLView* view, const LLRect& clip, LLSD& out)
                {
                    for (LLView* child : *view->getChildList())
                    {
                        if (!child || !child->getVisible() || cf::mirror::rendererOwns(child)
                            || cf::contextmenu::rendererDraws(child))
                        {
                            continue;
                        }
                        LLRect rect = child->calcScreenRect();
                        rect.intersectWith(clip);
                        if (rect.isEmpty())
                        {
                            continue;
                        }
                        if (child->getMouseOpaque())
                        {
                            LLSD r = LLSD::emptyArray();
                            r.append(rect.mLeft);
                            r.append(rect.mBottom);
                            r.append(rect.mRight);
                            r.append(rect.mTop);
                            out.append(r);
                            continue;
                        }
                        collectMouseRects(child, rect, out);
                    }
                }
                std::map<std::string, size_t> sPublished;   // view id -> hash of the last snapshot
                std::set<std::string> sDirty;               // views input touched since the last tick
                LLFrameTimer sScanTimer;
                bool sSnapshots = false;                    // {"op":"snapshots"}: test harnesses only

                // LLTextBase keeps its segments protected; a pointer to the member, taken in a derived class, reads
                // them without changing llui.
                struct TextSegments : public LLTextBase
                {
                    static auto member() { return &TextSegments::mSegments; }
                };

                // ---- {"op":"xui_dump"} (dev tool only) ---------------------------------------------------------------

                // LLTextBase's line layout (mLineInfoList, protected), read the same way.
                struct TextLines : public LLTextBase
                {
                    static auto member() { return &TextLines::mLineInfoList; }
                };

                // Widgets the library does not port (Firestorm's newview classes), registered for the dump only, so
                // its geometry has every view llui would build: the param blocks are Firestorm's (verbatim) and the
                // constructors keep the geometry code verbatim. Registered the first time a dump runs.

                // llnamelistctrl.h: LLNameListCtrl adds no geometry to its FSScrollListCtrl base.
                class LLNameListCtrl : public FSScrollListCtrl
                {
                public:
                    struct NameColumn : public LLInitParam::ChoiceBlock<NameColumn>
                    {
                        Alternative<S32>                column_index;
                        Alternative<std::string>        column_name;
                        NameColumn()
                        :   column_name("name_column"),
                            column_index("name_column_index", 0)
                        {}
                    };

                    struct Params : public LLInitParam::Block<Params, FSScrollListCtrl::Params>
                    {
                        Optional<NameColumn>    name_column;
                        Optional<bool>  allow_calling_card_drop;
                        Optional<bool>          short_names;
                        Params()
                        :   name_column(""),
                            allow_calling_card_drop("allow_calling_card_drop", false),
                            short_names("short_names", false)
                        {}
                    };

                protected:
                    LLNameListCtrl(const Params& p) : FSScrollListCtrl(p) {}
                    friend class LLUICtrlFactory;
                };

                // lltexturectrl.cpp: LLTextureCtrl's constructor (its children) and the part of draw() that changes
                // them. pick_type is a string here (the dumped XUI does not set it).
                class LLTextureCtrl : public LLUICtrl
                {
                public:
                    struct Params : public LLInitParam::Block<Params, LLUICtrl::Params>
                    {
                        Optional<LLUUID>        image_id;
                        Optional<LLUUID>        default_image_id;
                        Optional<std::string>   default_image_name;
                        Optional<std::string>   pick_type;
                        Optional<bool>          allow_no_texture;
                        Optional<bool>          can_apply_immediately;
                        Optional<bool>          no_commit_on_selection;
                        Optional<S32>           label_width;
                        Optional<LLUIColor>     border_color;
                        Optional<LLUIImage*>    fallback_image;
                        Optional<LLTextBox::Params> multiselect_text,
                                                    caption_text;
                        Optional<LLViewBorder::Params> border;
                        Optional<bool>          show_caption;
                        Optional<LLUIColor>     text_enabled_color;
                        Optional<LLUIColor>     text_disabled_color;

                        Params()
                        :   image_id("image"),
                            default_image_id("default_image_id"),
                            default_image_name("default_image_name"),
                            pick_type("pick_type"),
                            allow_no_texture("allow_no_texture", false),
                            can_apply_immediately("can_apply_immediately"),
                            no_commit_on_selection("no_commit_on_selection", false),
                            label_width("label_width", -1),
                            border_color("border_color"),
                            fallback_image("fallback_image"),
                            multiselect_text("multiselect_text"),
                            show_caption("show_caption", true),
                            text_enabled_color("text_enabled_color"),
                            text_disabled_color("text_disabled_color"),
                            caption_text("caption_text"),
                            border("border")
                        {}
                    };

                    void draw() override
                    {
                        mTentativeLabel->setVisible(getTentative());
                        LLUICtrl::draw();
                    }

                protected:
                    LLTextureCtrl(const Params& p) : LLUICtrl(p)
                    {
                        S32 caption_height = p.show_caption ? BTN_HEIGHT_SMALL : 0;

                        LLTextBox::Params params(p.caption_text);
                        params.name(p.label);
                        params.rect(LLRect( 0, BTN_HEIGHT_SMALL, p.label_width == -1 ? getRect().getWidth() : p.label_width, 0 ));
                        params.initial_value(p.label());
                        params.follows.flags(FOLLOWS_LEFT | FOLLOWS_RIGHT | FOLLOWS_BOTTOM);
                        LLTextBox* caption = LLUICtrlFactory::create<LLTextBox> (params);
                        addChild( caption );

                        S32 image_top = getRect().getHeight();
                        S32 image_bottom = caption_height;
                        S32 image_middle = (image_top + image_bottom) / 2;
                        S32 line_height = LLFontGL::getFontSansSerifSmall()->getLineHeight();

                        LLTextBox::Params tentative_label_p(p.multiselect_text);
                        tentative_label_p.name("Multiple");
                        tentative_label_p.rect(LLRect (0, image_middle + line_height / 2, getRect().getWidth(), image_middle - line_height / 2 ));
                        tentative_label_p.follows.flags(FOLLOWS_ALL);
                        mTentativeLabel = LLUICtrlFactory::create<LLTextBox> (tentative_label_p);

                        LLStyle::Params style_params;
                        style_params.color = LLColor4::white;

                        mTentativeLabel->setText(LLTrans::getString("multiple_textures"), style_params);
                        mTentativeLabel->setHAlign(LLFontGL::HCENTER);
                        addChild( mTentativeLabel );

                        LLRect border_rect = getLocalRect();
                        border_rect.mBottom += caption_height;
                        LLViewBorder::Params vbparams(p.border);
                        vbparams.name("border");
                        vbparams.rect(border_rect);
                        addChild(LLUICtrlFactory::create<LLViewBorder> (vbparams));
                    }
                    friend class LLUICtrlFactory;

                    LLTextBox* mTentativeLabel = nullptr;
                };

                // llpanelgroupnotices.cpp, verbatim (without the drop handling)
                class LLGroupDropTarget : public LLView
                {
                public:
                    struct Params : public LLInitParam::Block<Params, LLView::Params>
                    {
                        Optional<LLView*>   panel;
                        Optional<LLUUID>    group_id;
                        Params()
                        :   panel("panel"),
                            group_id("group_id")
                        {
                            changeDefault(mouse_opaque, false);
                            changeDefault(follows.flags, FOLLOWS_ALL);
                        }
                    };

                protected:
                    LLGroupDropTarget(const Params& p) : LLView(p) {}
                    friend class LLUICtrlFactory;
                };

                // llpanelobjectinventory.h: LLPanelObjectInventory's params. Its constructor makes no children (the
                // task inventory's folder view comes from postBuild's reset(), the task inventory port's).
                class LLPanelObjectInventory : public LLPanel
                {
                public:
                    struct Params : public LLInitParam::Block<Params, LLPanel::Params>
                    {
                        Optional<bool> show_root_folder;

                        Params()
                            : show_root_folder("show_root_folder", true)
                        {}
                    };

                protected:
                    LLPanelObjectInventory(const Params& p) : LLPanel(p) {}
                    friend class LLUICtrlFactory;
                };

                // llmediactrl.cpp: LLMediaCtrl's params and the part of its constructor that makes children (the
                // window shade); no media. Its own "border_visible" shadows LLPanel's synonym of "border", and
                // mBorder is never created, so it has no border.
                class LLMediaCtrl : public LLPanel
                {
                public:
                    struct Params : public LLInitParam::Block<Params, LLPanel::Params>
                    {
                        Optional<std::string>   start_url;

                        Optional<bool>          border_visible,
                                                hide_loading,
                                                decouple_texture_size,
                                                trusted_content,
                                                focus_on_click;

                        Optional<S32>           texture_width,
                                                texture_height;

                        Optional<LLUIColor>     caret_color;

                        Optional<std::string>   initial_mime_type;
                        Optional<std::string>   media_id;
                        Optional<std::string>   error_page_url;

                        Params()
                        :   start_url("start_url"),
                            border_visible("border_visible", true),
                            decouple_texture_size("decouple_texture_size", false),
                            texture_width("texture_width", 1024),
                            texture_height("texture_height", 1024),
                            caret_color("caret_color"),
                            initial_mime_type("initial_mime_type"),
                            error_page_url("error_page_url"),
                            media_id("media_id"),
                            trusted_content("trusted_content", false),
                            focus_on_click("focus_on_click", true)
                        {
                        }
                    };

                protected:
                    LLMediaCtrl(const Params& p) : LLPanel(p)
                    {
                        LLWindowShade::Params params;
                        params.name = "notification_shade";
                        params.rect = getLocalRect();
                        params.follows.flags = FOLLOWS_ALL;
                        params.modal = true;

                        mWindowShade = LLUICtrlFactory::create<LLWindowShade>(params);

                        addChild(mWindowShade);
                    }
                    friend class LLUICtrlFactory;

                    LLWindowShade* mWindowShade = nullptr;
                };

                // llpaneleditwearable.cpp: LLLabledBackButton, verbatim (the appearance floater's wearable editor
                // isn't ported; its "back_btn")
                class LLLabledBackButton : public LLButton
                {
                public:
                    struct Params : public LLInitParam::Block<Params, LLButton::Params>
                    {
                        Params() {}
                    };

                protected:
                    friend class LLUICtrlFactory;
                    LLLabledBackButton(const Params& params) : LLButton(params)
                    {
                        // override hack in LLButton's constructor to use paddings have been set in xml
                        setLeftHPad(params.pad_left);
                        setRightHPad(params.pad_right);
                    }
                };

                // llinventoryitemslist.h / llwearableitemslist.h: LLInventoryItemsList's and LLWearableItemsList's
                // params and what their constructors do to the view (the outfit item lists aren't ported: the
                // appearance floater's "wearable_items_list"s)
                class LLInventoryItemsList : public LLFlatListViewEx
                {
                public:
                    struct Params : public LLInitParam::Block<Params, LLFlatListViewEx::Params>
                    {
                        Params() {}
                    };

                protected:
                    friend class LLUICtrlFactory;
                    LLInventoryItemsList(const Params& p) : LLFlatListViewEx(p)
                    {
                        setCommitOnSelectionChange(true);
                        setNoFilteredItemsMsg(LLTrans::getString("InventoryNoMatchingItems"));
                    }
                };

                class LLWearableItemsList : public LLInventoryItemsList
                {
                public:
                    struct Params : public LLInitParam::Block<Params, LLInventoryItemsList::Params>
                    {
                        Optional<bool> standalone;
                        Optional<bool> worn_indication_enabled;
                        Optional<bool> show_item_widgets;
                        Optional<bool> show_create_new;
                        Optional<bool> show_complexity;

                        Params()
                        :   standalone("standalone", true),
                            worn_indication_enabled("worn_indication_enabled", true),
                            show_item_widgets("show_item_widgets", false),
                            show_create_new("show_create_new", true),
                            show_complexity("show_complexity", false)
                        {}
                    };

                protected:
                    friend class LLUICtrlFactory;
                    LLWearableItemsList(const Params& p) : LLInventoryItemsList(p)
                    {
                        setNoItemsCommentText(LLTrans::getString("LoadingData"));
                    }
                };

                // A stand-in is registered only while the library has no class for its tag (a second registration
                // is fatal), so a real port replaces it without touching this file.
                void registerXuiDumpStandIns()
                {
                    static LLDefaultChildRegistry::Register<LLNameListCtrl> name_list("name_list");
                    if (!LLDefaultChildRegistry::instance().exists("texture_picker"))
                    {
                        static LLDefaultChildRegistry::Register<LLTextureCtrl> texture_picker("texture_picker");
                    }
                    static LLDefaultChildRegistry::Register<LLGroupDropTarget> group_drop_target("group_drop_target");
                    if (!LLDefaultChildRegistry::instance().exists("panel_inventory_object"))
                    {
                        static LLDefaultChildRegistry::Register<LLPanelObjectInventory> panel_inventory_object(
                            "panel_inventory_object");
                    }
                    if (!LLDefaultChildRegistry::instance().exists("labeled_back_button"))
                    {
                        static LLDefaultChildRegistry::Register<LLLabledBackButton> labeled_back_button(
                            "labeled_back_button");
                    }
                    if (!LLDefaultChildRegistry::instance().exists("wearable_items_list"))
                    {
                        static LLDefaultChildRegistry::Register<LLWearableItemsList> wearable_items_list(
                            "wearable_items_list");
                    }
                    if (!LLDefaultChildRegistry::instance().exists("web_browser"))
                    {
                        static LLDefaultChildRegistry::Register<LLMediaCtrl> web_browser("web_browser");
                    }
                }

                LLSD rectSD(const LLRect& r);
                std::string widgetClass(const LLView* view);

                // One view of a dump: class, name, rect, from_xui, follows, visibility; a button's label and its pixel
                // width; a text widget's text, font, font line height and (once reflowed) its line rectangles; a
                // scroll list's row count. Children in creation order.
                LLSD xuiDumpView(LLView* v)
                {
                    LLSD n;
                    n["n"] = v->getName();
                    n["t"] = widgetClass(v);
                    n["r"] = rectSD(v->getRect());
                    n["x"] = v->getFromXUI();
                    n["f"] = (LLSD::Integer)v->getFollows();
                    n["v"] = v->getVisible();
                    // a button's label width in its font (the tab buttons' widths come from it)
                    if (LLButton* b = dynamic_cast<LLButton*>(v))
                    {
                        if (b->getFont())
                        {
                            n["lw"] = b->getFont()->getWidth(b->getCurrentLabel().getString());
                            n["l"] = b->getCurrentLabel().getString();
                            n["fn"] = LLFontGL::nameFromFont(b->getFont());
                        }
                    }
                    // a menu item's label width in its font (a menu bar's items: LLMenuItemBranchDownGL::getNominalWidth)
                    if (LLMenuItemGL* item = dynamic_cast<LLMenuItemGL*>(v))
                    {
                        if (item->getFont())
                        {
                            n["lw"] = item->getFont()->getWidth(item->getLabel());
                            n["l"] = item->getLabel();
                            n["fn"] = LLFontGL::nameFromFont(item->getFont());
                        }
                    }
                    if (LLTextBase* text = dynamic_cast<LLTextBase*>(v))
                    {
                        n["tx"] = text->getText();
                        if (const LLFontGL* font = text->getFont())
                        {
                            n["fn"] = LLFontGL::nameFromFont(font);
                            n["lh"] = font->getLineHeight();
                            n["lw"] = font->getWidth(text->getText());
                        }
                        const auto& lines = text->*TextLines::member();
                        if (!lines.empty())
                        {
                            LLSD ln = LLSD::emptyArray();
                            for (const auto& line : lines)
                            {
                                LLSD l = LLSD::emptyArray();
                                l.append(line.mRect.mLeft);
                                l.append(line.mRect.mTop);
                                l.append(line.mRect.mRight);
                                l.append(line.mRect.mBottom);
                                l.append(line.mDocIndexStart);
                                l.append(line.mDocIndexEnd);
                                ln.append(l);
                            }
                            n["ln"] = ln;
                        }
                    }
                    if (LLScrollListCtrl* list = dynamic_cast<LLScrollListCtrl*>(v))
                    {
                        n["rows"] = list->getItemCount();
                        n["rq"] = list->getRequiredRect().getHeight();
                    }
                    LLSD c = LLSD::emptyArray();
                    // creation order (LLView::addChild puts the newest first)
                    const LLView::child_list_t* list = v->getChildList();
                    for (auto it = list->rbegin(); it != list->rend(); ++it)
                    {
                        c.append(xuiDumpView(*it));
                    }
                    n["c"] = c;
                    return n;
                }

                void writeXuiDump(LLView* view, const std::string& out)
                {
                    LLSD root = view ? xuiDumpView(view) : LLSD();
                    if (view)
                    {
                        // the line heights of the UI fonts (LLFontGL::getLineHeight)
                        LLSD fonts;
                        // and the widths of the strings widgets measure in code (LLSliderCtrl's text width: "0",
                        // "." and "-"; LLSpinCtrl's)
                        LLSD widths;
                        for (const char* name : { "SansSerifSmall", "SansSerif", "SansSerifMedium", "SansSerifLarge",
                                                  "SansSerifBig", "SansSerifHuge", "SansSerifBold", "SansSerifSmallBold",
                                                  "Monospace", "EmojiSmall", "EmojiMedium", "EmojiLarge", "OCRA" })
                        {
                            if (LLFontGL* font = LLFontGL::getFontByName(name))
                            {
                                fonts[name] = font->getLineHeight();
                            }
                        }
                        // the UI faces by their XUI names (getFontByName doesn't know these spellings)
                        const std::pair<const char*, LLFontGL*> faces[] = {
                            { "SansSerifSmall", LLFontGL::getFontSansSerifSmall() },
                            { "SansSerifSmallBold", LLFontGL::getFontSansSerifSmallBold() },
                            { "SansSerif", LLFontGL::getFontSansSerif() },
                            { "SansSerifMedium", LLFontGL::getFontSansSerifMedium() },
                            { "SansSerifBig", LLFontGL::getFontSansSerifBig() },
                            { "SansSerifLarge", LLFontGL::getFont(LLFontDescriptor("SansSerif", "Large", 0)) },
                            { "SansSerifHuge", LLFontGL::getFontSansSerifHuge() },
                            { "SansSerifBold", LLFontGL::getFontSansSerifBold() },
                            { "Monospace", LLFontGL::getFontMonospace() },
                            { "OCRA", LLFontGL::getFontOCRA() },
                        };
                        for (const auto& [name, font] : faces)
                        {
                            if (!font)
                            {
                                continue;
                            }
                            for (const char* text : { "0", ".", "-", " " })
                            {
                                widths[name][text] = font->getWidth(std::string(text));
                            }
                        }
                        root["widths"] = widths;
                        if (LLFontGL* emoji = LLFontGL::getFontEmojiSmall())
                        {
                            fonts["EmojiSmall"] = emoji->getLineHeight();
                        }
                        root["fonts"] = fonts;
                    }
                    llofstream file(out.c_str());
                    file << to_json(root);
                    file.close();
                }

                // {"op":"xui_dump", "layout"/"resize"}: a floater shown in gFloaterView, drawn by the next frames,
                // dumped (and optionally resized as a user would first).
                struct XuiDumpJob
                {
                    LLHandle<LLFloater> floater;
                    std::string out;
                    S32 frames = 0;
                    S32 settle = 0;         // frames after the resize ("settle", default XUI_DUMP_FRAMES)
                    bool resize = false;
                    S32 width = 0, height = 0;
                };
                std::vector<XuiDumpJob> sXuiDumpJobs;
                const S32 XUI_DUMP_FRAMES = 6;

                void tickXuiDumps()
                {
                    for (auto it = sXuiDumpJobs.begin(); it != sXuiDumpJobs.end();)
                    {
                        LLFloater* floater = it->floater.get();
                        if (!floater)
                        {
                            it = sXuiDumpJobs.erase(it);
                            continue;
                        }
                        if (--it->frames > 0)
                        {
                            ++it;
                            continue;
                        }
                        if (it->resize)
                        {
                            // LLResizeHandle (the bottom right corner): the top left stays, setShape by the user
                            LLRect r = floater->getRect();
                            LLRect scaled(r.mLeft, r.mTop, r.mLeft + it->width, r.mTop - it->height);
                            floater->setShape(scaled, true);
                            it->resize = false;
                            it->frames = it->settle;
                            if (it->frames > 0)
                            {
                                ++it;
                                continue;
                            }
                        }
                        writeXuiDump(floater, it->out);
                        floater->closeFloater();
                        floater->die();
                        it = sXuiDumpJobs.erase(it);
                    }
                }

                std::string hexColor(const LLColor4& c)
                {
                    LLColor4U u(c);
                    return llformat("%02x%02x%02x%02x", u.mV[0], u.mV[1], u.mV[2], u.mV[3]);
                }

                std::string widgetClass(const LLView* view)
                {
                    std::string name = typeid(*view).name();
                    for (const char* prefix : { "class ", "struct " })
                    {
                        const size_t len = strlen(prefix);
                        if (name.compare(0, len, prefix) == 0)
                        {
                            name.erase(0, len);
                        }
                    }
                    return name;
                }

                // The children of a view with their path names (see the file comment).
                std::vector<std::pair<std::string, LLView*>> namedChildren(const LLView* view)
                {
                    std::vector<std::pair<std::string, LLView*>> result;
                    std::map<std::string, int> seen;
                    for (LLView* child : *view->getChildList())
                    {
                        std::string name = child->getName();
                        const int index = seen[name]++;
                        if (index > 0)
                        {
                            name += llformat("#%d", index);
                        }
                        result.emplace_back(name, child);
                    }
                    return result;
                }

                LLSD rectSD(const LLRect& r)
                {
                    LLSD sd = LLSD::emptyArray();
                    sd.append(r.mLeft);
                    sd.append(r.mBottom);
                    sd.append(r.getWidth());
                    sd.append(r.getHeight());
                    return sd;
                }

                LLSD textSegments(LLTextBase* text)
                {
                    LLSD segs = LLSD::emptyArray();
                    const auto& segments = text->*TextSegments::member();
                    for (const LLTextSegmentPtr& segment : segments)
                    {
                        const S32 length = segment->getEnd() - segment->getStart();
                        if (length <= 0)
                        {
                            continue;
                        }
                        LLSD seg;
                        seg["s"] = segment->getStart();
                        seg["l"] = length;
                        LLStyleConstSP style = segment->getStyle();
                        seg["c"] = hexColor(style ? style->getColor().get() : segment->getColor().get());
                        if (style && style->isLink())
                        {
                            seg["u"] = style->getLinkHREF();
                        }
                        segs.append(seg);
                    }
                    return segs;
                }

                LLSD snapshotNode(const std::string& name, LLView* view)
                {
                    LLSD node;
                    node["n"] = name;
                    node["t"] = widgetClass(view);
                    node["r"] = rectSD(view->getRect());
                    node["v"] = view->getVisible();
                    node["e"] = view->getEnabled();

                    if (LLTextBase* text = dynamic_cast<LLTextBase*>(view))
                    {
                        node["txt"] = text->getText();
                        if (dynamic_cast<LLTextEditor*>(view))
                        {
                            node["cur"] = text->getCursorPos();
                        }
                        if (text->getLength() > 0)
                        {
                            node["seg"] = textSegments(text);
                        }
                    }
                    else if (LLLineEditor* line = dynamic_cast<LLLineEditor*>(view))
                    {
                        node["txt"] = line->getText();
                        node["cur"] = line->getCursor();
                    }
                    else if (LLButton* button = dynamic_cast<LLButton*>(view))
                    {
                        node["txt"] = button->getCurrentLabel().getString();
                        node["on"] = button->getToggleState();
                    }
                    else if (LLUICtrl* ctrl = dynamic_cast<LLUICtrl*>(view))
                    {
                        node["val"] = ctrl->getValue();
                    }

                    if (view->getVisible() && !view->getChildList()->empty())
                    {
                        LLSD children = LLSD::emptyArray();
                        for (const auto& child : namedChildren(view))
                        {
                            children.append(snapshotNode(child.first, child.second));
                        }
                        node["c"] = children;
                    }
                    return node;
                }

                std::string floaterId(LLFloater* floater)
                {
                    std::string id = floater->getInstanceName();
                    if (id.empty())
                    {
                        id = floater->getName();
                    }
                    const LLSD& key = floater->getKey();
                    if (key.isDefined() && !key.asString().empty())
                    {
                        id += "|" + key.asString();
                    }
                    return id;
                }

                // The top-level views by id: the floaters directly in the floater view, then the toolbar view.
                std::vector<std::pair<std::string, LLView*>> topViews()
                {
                    std::vector<std::pair<std::string, LLView*>> views;
                    if (gFloaterView)
                    {
                        for (LLView* child : *gFloaterView->getChildList())
                        {
                            if (LLFloater* floater = dynamic_cast<LLFloater*>(child))
                            {
                                views.emplace_back(floaterId(floater), floater);
                            }
                        }
                    }
                    if (gToolBarView)
                    {
                        views.emplace_back(TOOLBAR_VIEW_ID, gToolBarView);
                    }
                    return views;
                }

                LLView* findView(const std::string& id)
                {
                    for (const auto& view : topViews())
                    {
                        if (view.first == id)
                        {
                            return view.second;
                        }
                    }
                    return nullptr;
                }

                LLView* findNode(const std::string& id, const std::string& path)
                {
                    LLView* view = findView(id);
                    size_t start = 0;
                    while (view && start < path.size())
                    {
                        size_t end = path.find('/', start);
                        if (end == std::string::npos)
                        {
                            end = path.size();
                        }
                        const std::string part = path.substr(start, end - start);
                        LLView* next = nullptr;
                        for (const auto& child : namedChildren(view))
                        {
                            if (child.first == part)
                            {
                                next = child.second;
                                break;
                            }
                        }
                        view = next;
                        start = end + 1;
                    }
                    return view;
                }

                LLSD snapshotView(const std::string& id, LLView* view)
                {
                    LLSD snap;
                    snap["id"] = id;
                    if (LLFloater* floater = dynamic_cast<LLFloater*>(view))
                    {
                        snap["kind"] = "floater";
                        snap["title"] = floater->getTitle();
                        snap["key"] = floater->getKey();
                        snap["minimized"] = floater->isMinimized();
                        LLMultiFloater* host = floater->getHost();
                        snap["host"] = host ? floaterId(host) : std::string();
                    }
                    else
                    {
                        snap["kind"] = TOOLBAR_VIEW_ID;
                    }
                    snap["root"] = snapshotNode(view->getName(), view);
                    return snap;
                }

                LLSD snapshotConsole()
                {
                    LLSD snap;
                    snap["id"] = CONSOLE_ID;
                    snap["kind"] = CONSOLE_ID;
                    // LLConsole::draw(): a paragraph shows while now - added < persist and fades out over its last
                    // FADE_DURATION (2 s, llconsole.cpp); "added" and "now" are the console's own timer.
                    snap["persist"] = gSavedSettings.getF32("ChatPersistTime");
                    snap["fade"] = 2.f;
                    snap["show"] = gSavedSettings.getBOOL("FSShowOnscreenConsole");
                    snap["font"] = gSavedSettings.getS32("ChatConsoleFontSize");
                    LLSD paragraphs = LLSD::emptyArray();
                    for (const LLConsole::Paragraph& paragraph : gConsole->mParagraphs)
                    {
                        LLSD p;
                        p["text"] = wstring_to_utf8str(paragraph.mParagraphText);
                        p["added"] = paragraph.mAddTime;
                        LLSD segs = LLSD::emptyArray();
                        for (const LLConsole::ParagraphColorSegment& segment : paragraph.mParagraphColorSegments)
                        {
                            LLSD s;
                            s["n"] = segment.mNumChars;
                            s["c"] = hexColor(segment.mColor);
                            segs.append(s);
                        }
                        p["segments"] = segs;
                        paragraphs.append(p);
                    }
                    snap["paragraphs"] = paragraphs;
                    return snap;
                }

                // Publishes a snapshot if it differs from the last one sent for that id. "now" (the console's clock) is
                // added after the comparison, so time passing alone doesn't republish.
                void publish(const std::string& id, LLSD snap, F32 now = -1.f)
                {
                    const size_t hash = std::hash<std::string>()(to_json(snap));
                    auto it = sPublished.find(id);
                    if (it != sPublished.end() && it->second == hash)
                    {
                        return;
                    }
                    sPublished[id] = hash;
                    if (now >= 0.f)
                    {
                        snap["now"] = now;
                    }
                    events().push(CF_EVENT_UI_VIEW, 0, id, to_json(snap));
                }

                void focusOn(LLView* view)
                {
                    if (LLUICtrl* ctrl = dynamic_cast<LLUICtrl*>(view))
                    {
                        if (!ctrl->hasFocus())
                        {
                            ctrl->setFocus(true);
                        }
                    }
                }

                // {"op":"im_test", "from": name, "text": text, "from_id": id}: test harnesses only. An incoming
                // person-to-person IM as LLIMProcessing::processNewMessage() hands it on (gIMMgr->addMessage): the
                // session, its IM window or toast, the chiclet. A made-up sender unless "from_id" is given.
                void testInstantMessage(const LLSD& in)
                {
                    if (!gIMMgr)
                    {
                        LL_WARNS("UIBridge") << "im_test: no IM manager (send init_world_ui first)" << LL_ENDL;
                        return;
                    }
                    LLUUID from_id = in["from_id"].asUUID();
                    if (from_id.isNull())
                    {
                        from_id.generate();
                    }
                    const std::string from = in.has("from") ? in["from"].asString() : std::string("Test Resident");
                    const std::string text = in.has("text") ? in["text"].asString() : std::string("Hello from im_test");
                    const LLUUID session_id = LLIMMgr::computeSessionID(IM_NOTHING_SPECIAL, from_id);
                    gIMMgr->addMessage(session_id, from_id, from, text, false, from, IM_NOTHING_SPECIAL);
                    LL_INFOS("UIBridge") << "im_test: session " << session_id << " has "
                                         << LLIMModel::getInstance()->getNumUnread(session_id) << " unread" << LL_ENDL;
                    if (in["show"].asBoolean() && !gCacheName && gMessageSystem)
                    {
                        // The legacy name cache exists from login on (llstartup.cpp initNameCache()); the chat
                        // history's colouring reads it (FSCommon::isLinden). Without a login, make an empty one.
                        gCacheName = new LLCacheName(gMessageSystem);
                    }
                    if (in["show"].asBoolean())
                    {
                        // as the IM toast's Respond and the chiclet do
                        FSFloaterIM* floater = FSFloaterIM::show(session_id);
                        LL_INFOS("UIBridge") << "im_test: IM window " << (floater ? "shown" : "not shown") << LL_ENDL;
                    }
                }

                // {"op":"setting", "name", "value"}: the renderer writes a setting (its window layout, CFWindowStates,
                // a toggle in its own windows). Only existing controls; the value is converted to the control's type.
                void setSetting(const LLSD& in)
                {
                    const std::string name = in["name"].asString();
                    LLControlVariable* control = gSavedSettings.getControl(name).get();
                    if (!control)
                    {
                        control = gSavedPerAccountSettings.getControl(name).get();
                    }
                    if (!control)
                    {
                        LL_WARNS("UIBridge") << "setting: no setting named '" << name << "'" << LL_ENDL;
                        return;
                    }
                    const LLSD& value = in["value"];
                    LLSD converted;
                    switch (control->type())
                    {
                    case TYPE_BOOLEAN:
                        converted = value.asBoolean();
                        break;
                    case TYPE_S32:
                        converted = value.asInteger();
                        break;
                    case TYPE_U32:
                        converted = (LLSD::Integer)(U32)value.asReal();
                        break;
                    case TYPE_F32:
                        converted = value.asReal();
                        break;
                    case TYPE_STRING:
                        // a JSON object or array (e.g. CFWindowStates) is stored as its JSON text
                        converted = (value.isMap() || value.isArray()) ? LLSD(to_json(value)) : LLSD(value.asString());
                        break;
                    case TYPE_VEC3:
                    case TYPE_VEC3D:
                    case TYPE_QUAT:
                    case TYPE_RECT:
                    case TYPE_COL4:
                    case TYPE_COL3:
                        if (!value.isArray())
                        {
                            LL_WARNS("UIBridge") << "setting: '" << name << "' takes an array" << LL_ENDL;
                            return;
                        }
                        converted = value;
                        break;
                    default:
                        converted = value;
                        break;
                    }
                    control->setValue(converted);
                }

                // {"op":"chat_test", "what": ...}: test harnesses only (see the file comment). Drives the chat model
                // through Firestorm's own entry points.
                void testChat(const LLSD& in)
                {
                    const std::string what = in["what"].asString();
                    if (what == "init")
                    {
                        // llstartup.cpp STATE_SEED_CAP_GRANTED: the container's tabs and the contacts (see
                        // client/cf_session.cpp), and the chat model's first messages
                        // The legacy name cache exists from login on (llstartup.cpp initNameCache()); the chat colours
                        // read it (FSCommon::isLinden). Without a login, make an empty one (as im_test does).
                        if (!gCacheName && gMessageSystem)
                        {
                            gCacheName = new LLCacheName(gMessageSystem);
                        }
                        // llstartup.cpp STATE_LOGIN_SHOW: the date and time formats (the chat timestamps)
                        LLStringOps::setupDatetimeInfo(false);
                        FSFloaterIMContainer::getInstance()->initTabs();
                        FSFloaterContacts::getInstance();
                        cf::chat::loginStarted();
                        return;
                    }
                    if (what == "nearby")
                    {
                        // process_chat_from_simulator() hands a line to LLNotificationManager::onChat()
                        LLChat chat(in.has("text") ? in["text"].asString() : std::string("Hello from chat_test"));
                        chat.mFromName = in.has("from") ? in["from"].asString() : std::string("Test Resident");
                        chat.mFromID = in.has("from_id") ? in["from_id"].asUUID() : LLUUID::generateNewID();
                        const std::string source = in["source"].asString();
                        chat.mSourceType = source == "object" ? CHAT_SOURCE_OBJECT
                                         : source == "system" ? CHAT_SOURCE_SYSTEM : CHAT_SOURCE_AGENT;
                        const std::string type = in["type"].asString();
                        chat.mChatType = type == "shout" ? CHAT_TYPE_SHOUT : type == "whisper" ? CHAT_TYPE_WHISPER
                                       : type == "owner" ? CHAT_TYPE_OWNER : type == "debug" ? CHAT_TYPE_DEBUG_MSG
                                       : CHAT_TYPE_NORMAL;
                        if (chat.mSourceType == CHAT_SOURCE_OBJECT)
                        {
                            chat.mOwnerID = in.has("owner_id") ? in["owner_id"].asUUID() : gAgentID;
                        }
                        if (FSCommon::is_irc_me_prefix(chat.mText))
                        {
                            chat.mChatStyle = CHAT_STYLE_IRC;
                        }
                        LLSD args;  // process_chat_from_simulator() passes none
                        LLNotificationsUI::LLNotificationManager::instance().onChat(chat, args);
                        return;
                    }
                    if (what == "system")
                    {
                        if (gIMMgr)
                        {
                            LLSD args;
                            args["NAME"] = in.has("name") ? in["name"].asString() : std::string("Test Resident");
                            gIMMgr->addSystemMessage(LLUUID::null, in.has("message") ? in["message"].asString()
                                                                                       : std::string("friend_online"), args);
                        }
                        return;
                    }
                    if (what == "typing")
                    {
                        if (gIMMgr)
                        {
                            if (in["typing"].asBoolean())
                            {
                                gIMMgr->processIMTypingStart(in["from_id"].asUUID(), IM_NOTHING_SPECIAL);
                            }
                            else
                            {
                                gIMMgr->processIMTypingStop(in["from_id"].asUUID(), IM_NOTHING_SPECIAL);
                            }
                        }
                        return;
                    }
                    LL_WARNS("UIBridge") << "chat_test: unknown '" << what << "'" << LL_ENDL;
                }

                // {"op":"notification_test", "what": ...}: test harnesses only. Adds the notification Firestorm's
                // handler would add for a script's llDialog ("dialog"), llTextBox ("textbox"), llLoadURL
                // ("load_url"), llRequestPermissions ("question"), or an alert ("alert": WebLaunchExternalTarget),
                // with made-up payloads (no simulator replies to the answers).
                void testNotification(const LLSD& in)
                {
                    const std::string what = in["what"].asString();
                    LLNotificationPtr added;
                    const LLUUID object_id = in.has("object_id") ? in["object_id"].asUUID() : LLUUID::generateNewID();
                    LLSD payload;
                    payload["sender"] = "127.0.0.1:13000";
                    payload["object_id"] = object_id;
                    payload["object_name"] = "Test Object";
                    payload["owner_id"] = LLUUID::null;
                    if (what == "dialog" || what == "textbox")
                    {
                        // process_script_dialog()
                        payload["chat_channel"] = in.has("channel") ? in["channel"].asInteger() : -1234;
                        payload["own_object"] = false;
                        LLNotificationForm form;
                        if (what == "textbox")
                        {
                            form.addElement("button", TEXTBOX_MAGIC_TOKEN);
                        }
                        else
                        {
                            const S32 count = in.has("buttons") ? in["buttons"].asInteger() : 12;
                            for (S32 i = 0; i < count; i++)
                            {
                                form.addElement("button", llformat("Button %d", i + 1));
                            }
                        }
                        LLSD args;
                        args["TITLE"] = "Test Object";
                        args["MESSAGE"] = in.has("message") ? in["message"].asString() : std::string("Choose an option:");
                        args["NAME"] = "Test Resident";
                        added = LLNotifications::instance().add(
                            LLNotification::Params("ScriptDialog").substitutions(args).payload(payload).form_elements(form.asLLSD()));
                    }
                    else if (what == "load_url")
                    {
                        // callback_load_url_name()
                        payload["url"] = "https://secondlife.com/";
                        payload["message"] = "Test page";
                        LLSD args;
                        args["URL"] = payload["url"].asString();
                        args["MESSAGE"] = payload["message"].asString();
                        args["OBJECTNAME"] = "Test Object";
                        args["NAME_SLURL"] = LLSLURL("agent", gAgentID.notNull() ? gAgentID : LLUUID::generateNewID(), "about").getSLURLString();
                        added = LLNotificationsUtil::add("LoadWebPage", args, payload);
                    }
                    else if (what == "question")
                    {
                        // process_script_question()
                        payload["task_id"] = object_id;
                        payload["item_id"] = LLUUID::generateNewID();
                        payload["questions"] = 0x10 | 0x4;  // trigger animations, take controls
                        payload["owner_name"] = "Test Resident";
                        LLSD args;
                        args["OBJECTNAME"] = "Test Object";
                        args["NAME"] = "Test Resident";
                        args["QUESTIONS"] = "\n    Animate your avatar\n    Take your controls";
                        added = LLNotificationsUtil::add("ScriptQuestion", args, payload);
                    }
                    else if (what == "alert")
                    {
                        LLWeb::loadURLExternal("https://secondlife.com/");
                    }
                    // "then": the renderer's answer, sent at once ({"action": ..., "name"/"text"/...}; the id is the
                    // new notification's)
                    if (added && in.has("then"))
                    {
                        LLSD answer = in["then"];
                        answer["id"] = added->getID();
                        cf::notify::respond(answer);
                    }
                }

                void apply(const LLSD& in)
                {
                    const std::string op = in["op"].asString();
                    const std::string id = in["view"].asString();
                    const std::string path = in["path"].asString();

                    if (op == "open" || op == "toggle")
                    {
                        const std::string name = in["floater"].asString();
                        if (cf::chat::isRendererWindow(name))
                        {
                            // the chat windows are the renderer's (port/cf_chat_model.h)
                            cf::chat::showWindow(name, in["key"], op == "toggle", true);
                            return;
                        }
                        if (op == "open")
                        {
                            LLFloaterReg::showInstance(name, in["key"], true);
                        }
                        else
                        {
                            LLFloaterReg::toggleInstance(name, in["key"]);
                        }
                        sScanTimer.setTimerExpirySec(0.f);  // publish at the next tick
                        return;
                    }
                    if (op == "slurl")
                    {
                        // A secondlife:// / hop:// / x-grid-location-info:// link from outside the viewer (the
                        // renderer owns the command line, the OS scheme registration and the single-instance hand-off).
                        const std::string url = in["url"].asString();
                        if (url.empty())
                        {
                            return;
                        }
                        if (in["launch"].asBoolean() && LLStartUp::getStartupState() < STATE_LOGIN_SHOW)
                        {
                            // llappviewer.cpp LLAppViewer::initConfiguration(): the command line's --url / bare SLURL
                            // is CmdLineLoginLocation; "<FS>The gridmanager doesn't know the grids yet, only prepare
                            // parsing the slurls" (FIRE-11586): the start SLURL text, made the start SLURL once the
                            // grids are fetched (port/cf_startup_login.cpp)
                            gSavedSettings.setString("CmdLineLoginLocation", url);
                            LLStartUp::setStartSLURLString(url);
                            return;
                        }
                        // llviewerwindow.cpp LLViewerWindow::handleDataCopy(): a URL another instance handed over
                        // (CF-DEVIATION: the renderer brings its window to the front itself)
                        ::LLMediaCtrl* web = NULL;    // libcrystalfrost: the global LLMediaCtrl (this file has its own widget stand-in of that name)
                        const bool trusted_browser = false;
                        // don't treat slapps coming from external browsers as "clicks" as this would bypass throttling
                        LLURLDispatcher::dispatch(url, LLCommandHandler::NAV_TYPE_EXTERNAL, web, trusted_browser);
                        return;
                    }
                    if (op == "login_panel")
                    {
                        // the renderer's login screen (port/fspanellogin.cpp)
                        FSPanelLogin::handleRendererOp(in);
                        return;
                    }
                    if (op == "notification")
                    {
                        // the renderer's notification window answered (port/cf_notify_bridge.h)
                        cf::notify::respond(in);
                        return;
                    }
                    if (op == "user_quit")
                    {
                        // llviewerwindow.cpp LLViewerWindow::handleCloseRequest(): the user closed the window
                        // (from_user: LLAppViewer::userQuit(), which confirms; else requestQuit()).
                        // CF-CUT(MISC): the close-request marker file
                        if (!LLApp::isExiting() && !LLApp::isStopped())
                        {
                            if (in.has("from_user") && !in["from_user"].asBoolean())
                            {
                                LLAppViewer::instance()->requestQuit();
                            }
                            else
                            {
                                LLAppViewer::instance()->userQuit();
                            }
                        }
                        return;
                    }
                    if (op == "notification_test")
                    {
                        testNotification(in);
                        return;
                    }
                    if (op == "model")
                    {
                        // a UI model window's action (port/cf_ui_model.h)
                        cf::uimodel::action(in);
                        return;
                    }
                    if (op == "setting")
                    {
                        setSetting(in);
                        return;
                    }
                    if (op == "ui_sound")
                    {
                        // a renderer-built widget's UI sound where llui's widget makes one (llui.cpp make_ui_sound():
                        // the PlayModeUISnd* choice, the sound's setting, MuteUI and the UI volume all apply)
                        const std::string name = in["name"].asString();
                        if (!name.empty())
                        {
                            make_ui_sound(name.c_str(), in["force"].asBoolean());
                        }
                        return;
                    }
                    if (op == "object_description")
                    {
                        // a renderer feature's request for an object's description (CF_EVENT_OBJECT_DESCRIPTION)
                        const uint64_t key = std::strtoull(in["key"].asString().c_str(), nullptr, 16);
                        cf::object_description::request(key);
                        return;
                    }
                    if (op == "ui_texture")
                    {
                        // a renderer window's image by texture id (profile pictures, snapshots): cf_port_services.h
                        cf::port_services::useUiTexture(in["id"].asUUID(), in["use"].asBoolean());
                        return;
                    }
                    if (op == "profile_test")
                    {
                        // test harnesses only: the profile model (port/cf_profile_model.h)
                        cf::profile::test(in);
                        return;
                    }
                    if (op == "group_test")
                    {
                        // test harnesses only: the group windows' models (port/cf_group_model.h)
                        cf::group::test(in);
                        return;
                    }
                    if (op == "search_test")
                    {
                        // test harnesses only: the search window's and the avatar picker's models
                        // (port/cf_search_model.h)
                        cf::search::test(in);
                        return;
                    }
                    if (op == "map_test")
                    {
                        // test harnesses only: the world map's model (port/cf_world_map_model.h)
                        cf::worldmap::test(in);
                        return;
                    }
                    if (op == "pay_test")
                    {
                        // test harnesses only: the pay model (port/llfloaterpay.h)
                        cf::pay::test(in);
                        return;
                    }
                    if (op == "preview_test")
                    {
                        // test harnesses only: the notecard and script windows' model, to the log
                        // (port/cf_preview_model.h)
                        cf::preview::test(in);
                        return;
                    }
                    if (op == "chat_test")
                    {
                        testChat(in);
                        return;
                    }
                    if (op == "im_test")
                    {
                        testInstantMessage(in);
                        return;
                    }
                    if (op == "teleport_test")
                    {
                        // test harnesses only (API 65): "fake_lure" pushes an inbound IM_LURE_USER through
                        // LLIMProcessing::processNewMessage as an offline IM would arrive, so the lure branch's forward
                        // to the client (cf_msg_poll, "source":"offline") can be checked without a session
                        const std::string what = in["what"].asString();
                        if (what == "fake_lure")
                        {
                            const std::string bucket = "1000|1000|128|128|25|0|1|0|M";
                            std::vector<U8> bin(bucket.begin(), bucket.end());
                            bin.push_back(0);
                            LLHost sender;
                            LLIMProcessing::processNewMessage(LLUUID("11111111-2222-3333-4444-555555555555"), false,
                                gAgent.getID(), IM_ONLINE, IM_LURE_USER,
                                LLUUID("66666666-7777-8888-9999-000000000000"), 0, "Test Resident",
                                "Join me", 1, LLUUID::null, LLVector3(128.f, 128.f, 25.f), bin.data(), (S32)bin.size(),
                                sender, LLSD());
                            LL_INFOS("UIBridge") << "teleport_test: fake IM_LURE_USER processed" << LL_ENDL;
                        }
                        return;
                    }
                    if (op == "rlv_enable")
                    {
                        RlvHandler::setEnabled(true);
                        LL_INFOS("UIBridge") << "RLVa enabled: " << RlvHandler::isEnabled() << ", "
                                             << RlvStrings::getVersionAbout() << LL_ENDL;
                        return;
                    }
                    if (op == "snapshots")
                    {
                        // test harnesses only: the view snapshots (the renderer reads the draw list, not these)
                        sSnapshots = in["enabled"].asBoolean();
                        sPublished.clear();
                        sDirty.clear();
                        sScanTimer.setTimerExpirySec(0.f);  // publish at the next tick
                        return;
                    }
                    if (op == "inventory_fetch")
                    {
                        // test harnesses only: llstartup.cpp's inventory fetch start, which a login runs (the
                        // inventory panels assert it has started)
                        LLInventoryModelBackgroundFetch::instance().start();
                        return;
                    }
                    if (op == "xui_dump")
                    {
                        // dev tool only: the construction layout of an XUI file (see the file comment)
                        registerXuiDumpStandIns();
                        const bool deferred = in["layout"].asBoolean() || in.has("resize");
                        LLPanel::Params pp;
                        pp.name = "xui_dump_parent";
                        pp.rect = LLRect(0, in.has("height") ? in["height"].asInteger() : 768,
                                         in.has("width") ? in["width"].asInteger() : 1024, 0);
                        pp.layout = "topleft";
                        LLPanel* parent = LLUICtrlFactory::create<LLPanel>(pp);
                        LLView* view = nullptr;
                        LLFloater* floater = nullptr;
                        const std::string xui_file = in["file"].asString();
                        if (gDirUtilp->getBaseFileName(xui_file).rfind("floater_", 0) == 0)
                        {
                            // a floater root is not in the default child registry: build it as LLFloaterReg does
                            floater = new LLFloater(LLSD());
                            // "panel_file": {"name", "file"}: the floater's empty panel of that name built from
                            // another file, as a floater class's factory map does (LLPreviewLSL's "script panel":
                            // LLScriptEdCore, setXMLFilename("panel_script_ed.xml"))
                            if (in.has("panel_file"))
                            {
                                struct FactoryAccess : public LLPanel
                                {
                                    static LLCallbackMap::map_t LLPanel::* map() { return &FactoryAccess::mFactoryMap; }
                                };
                                static std::string sPanelFile;
                                sPanelFile = in["panel_file"]["file"].asString();
                                (floater->*FactoryAccess::map())[in["panel_file"]["name"].asString()] =
                                    LLCallbackMap([](void*) -> void*
                                    {
                                        LLPanel::Params panel_params;
                                        LLPanel* panel = LLUICtrlFactory::create<LLPanel>(panel_params);
                                        panel->setXMLFilename(sPanelFile);
                                        return panel;
                                    }, nullptr);
                            }
                            floater->buildFromFile(xui_file);
                            view = floater;
                            // "insert": {"file", "tabs", "at"}: a panel built in code and inserted into one of the
                            // floater's tab containers, as a postBuild does (LLFloaterTools::postBuild: FSPanelFace's
                            // buildFromFile("panel_fs_tools_texture.xml"), addTabPanel at PANEL_FACE)
                            if (in.has("insert"))
                            {
                                const LLSD& ins = in["insert"];
                                if (LLTabContainer* tabs = floater->findChild<LLTabContainer>(ins["tabs"].asString()))
                                {
                                    LLPanel::Params panel_params;
                                    LLPanel* panel = LLUICtrlFactory::create<LLPanel>(panel_params);
                                    panel->buildFromFile(ins["file"].asString());
                                    LLTabContainer::TabPanelParams params;
                                    params.panel = panel;
                                    params.insert_at = (LLTabContainer::eInsertionPoint)ins["at"].asInteger();
                                    tabs->addTabPanel(params);
                                }
                            }
                        }
                        else
                        {
                            view = LLUICtrlFactory::getInstance()->createFromFile<LLView>(
                                xui_file, parent, LLDefaultChildRegistry::instance());
                        }
                        if (deferred && floater)
                        {
                            // "layout": shown in gFloaterView (LLFloater::initFloater put it there) and drawn by the
                            // next frames before the dump; "resize": [w, h] then resizes it as a user would, and
                            // the dump waits for more frames
                            floater->setVisible(true);
                            XuiDumpJob job;
                            job.floater = floater->getHandle();
                            job.out = in["out"].asString();
                            job.frames = XUI_DUMP_FRAMES;
                            if (in.has("resize"))
                            {
                                job.resize = true;
                                job.width = in["resize"][0].asInteger();
                                job.height = in["resize"][1].asInteger();
                                job.settle = in.has("settle") ? in["settle"].asInteger() : XUI_DUMP_FRAMES;
                            }
                            sXuiDumpJobs.push_back(job);
                            delete parent;
                            return;
                        }
                        writeXuiDump(view, in["out"].asString());
                        if (floater)
                        {
                            floater->die();
                        }
                        delete parent;
                        return;
                    }
                    if (op == "init_world_ui")
                    {
                        ui::initWorldUI();
                        // a login shows the normal controls (menu bar, status bar) at STATE_SEED_CAP_GRANTED
                        if (gViewerWindow)
                        {
                            gViewerWindow->setNormalControlsVisible(true);
                        }
                        sScanTimer.setTimerExpirySec(0.f);
                        return;
                    }
                    if (op == "window")
                    {
                        ui::setWindowSize(in["width"].asInteger(), in["height"].asInteger(),
                                          in.has("ui_scale") ? (F32)in["ui_scale"].asReal() : 0.f);
                        sScanTimer.setTimerExpirySec(0.f);
                        return;
                    }
                    if (op == "mouse" || op == "leave" || op == "wheel" || op == "keydown" || op == "keyup"
                        || op == "unichar" || op == "mouse_delta")
                    {
                        if (!gViewerWindow || !gViewerWindow->getRootView())
                        {
                            return;
                        }
                        // libcrystalfrost: only an event that reports the modifiers sets them ("leave" has none:
                        // LLKeyboardWin32 reads the OS keys, which a pointer leaving never clears)
                        const MASK mask = (MASK)in["mask"].asInteger();
                        if (in.has("mask"))
                        {
                            ui::setModifiers(mask);
                        }
                        LLWindow* window = ui::window();
                        if (op == "mouse_delta")
                        {
                            // libcrystalfrost: relative motion while the cursor is hidden (the renderer locks its
                            // pointer): from where the window's cursor is (Firestorm warps it to the centre), as
                            // the moves WM_MOUSEMOVE reports there. dy up (GL).
                            LLCoordWindow at;
                            window->getCursorPosition(&at);
                            LLCoordGL gl;
                            window->convertCoords(at, &gl);
                            const LLCoordGL pos(gl.mX + in["dx"].asInteger(), gl.mY + in["dy"].asInteger());
                            ui::setCursorPosition(pos.mX, pos.mY);
                            gViewerWindow->handleMouseMove(window, pos, mask);
                        }
                        else if (op == "mouse")
                        {
                            const LLCoordGL pos(in["x"].asInteger(), in["y"].asInteger());
                            ui::setCursorPosition(pos.mX, pos.mY);
                            const std::string event = in["event"].asString();
                            const std::string button = in["button"].asString();
                            if (event == "move")
                            {
                                gViewerWindow->handleMouseMove(window, pos, mask);
                            }
                            else if (event == "double")
                            {
                                gViewerWindow->handleDoubleClick(window, pos, mask);
                            }
                            else
                            {
                                const bool down = event == "down";
                                // The window reports the position with the click (LLWindowWin32: a move first)
                                gViewerWindow->handleMouseMove(window, pos, mask);
                                if (button == "right")
                                {
                                    down ? gViewerWindow->handleRightMouseDown(window, pos, mask)
                                         : gViewerWindow->handleRightMouseUp(window, pos, mask);
                                }
                                else if (button == "middle")
                                {
                                    down ? gViewerWindow->handleMiddleMouseDown(window, pos, mask)
                                         : gViewerWindow->handleMiddleMouseUp(window, pos, mask);
                                }
                                else
                                {
                                    down ? gViewerWindow->handleMouseDown(window, pos, mask)
                                         : gViewerWindow->handleMouseUp(window, pos, mask);
                                }
                            }
                        }
                        else if (op == "leave")
                        {
                            gViewerWindow->handleMouseLeave(window);
                        }
                        else if (op == "wheel")
                        {
                            if (in["h"].asBoolean())
                            {
                                gViewerWindow->handleScrollHWheel(window, in["clicks"].asInteger());
                            }
                            else
                            {
                                gViewerWindow->handleScrollWheel(window, in["clicks"].asInteger());
                            }
                        }
                        else if (op == "unichar")
                        {
                            gViewerWindow->handleUnicodeChar((llwchar)in["char"].asInteger(), mask);
                        }
                        else
                        {
                            KEY key;
                            if (LLKeyboard::keyFromString(in["key"].asString(), &key))
                            {
                                // LLKeyboardWin32::handleKeyDown() / handleKeyUp() -> the translated key
                                if (op == "keydown")
                                {
                                    gKeyboard->handleTranslatedKeyDown(key, mask);
                                }
                                else
                                {
                                    gKeyboard->handleTranslatedKeyUp(key, mask);
                                }
                            }
                            else
                            {
                                LL_WARNS("UIBridge") << "Unknown key " << in["key"].asString() << LL_ENDL;
                            }
                        }
                        return;
                    }

                    LLView* view = findNode(id, path);
                    if (!view)
                    {
                        LL_WARNS("UIBridge") << "No widget " << id << " / " << path << " for " << op << LL_ENDL;
                        return;
                    }
                    sDirty.insert(id);
                    LLUICtrl* ctrl = dynamic_cast<LLUICtrl*>(view);

                    if (op == "close")
                    {
                        if (LLFloater* floater = dynamic_cast<LLFloater*>(view))
                        {
                            floater->closeFloater();
                        }
                    }
                    else if (op == "click")
                    {
                        if (ctrl && ctrl->getEnabled())
                        {
                            ctrl->onCommit();
                        }
                    }
                    else if (op == "set")
                    {
                        if (ctrl)
                        {
                            ctrl->setValue(in["value"]);
                            if (in["commit"].asBoolean())
                            {
                                ctrl->onCommit();
                            }
                        }
                    }
                    else if (op == "text")
                    {
                        if (LLLineEditor* line = dynamic_cast<LLLineEditor*>(view))
                        {
                            line->setText(in["text"].asString());
                        }
                        else if (LLTextEditor* editor = dynamic_cast<LLTextEditor*>(view))
                        {
                            editor->setText(in["text"].asString());
                        }
                    }
                    else if (op == "char")
                    {
                        focusOn(view);
                        view->handleUnicodeChar((llwchar)in["char"].asInteger(), true);
                    }
                    else if (op == "key")
                    {
                        KEY key;
                        if (LLKeyboard::keyFromString(in["key"].asString(), &key))
                        {
                            focusOn(view);
                            view->handleKey(key, (MASK)in["mask"].asInteger(), true);
                        }
                        else
                        {
                            LL_WARNS("UIBridge") << "Unknown key " << in["key"].asString() << LL_ENDL;
                        }
                    }
                    else if (op == "focus")
                    {
                        focusOn(view);
                    }
                    else if (op == "tab")
                    {
                        if (LLTabContainer* tabs = dynamic_cast<LLTabContainer*>(view))
                        {
                            tabs->selectTabByName(in["tab"].asString());
                        }
                    }
                    else if (op == "rect")
                    {
                        const LLSD& r = in["rect"];
                        const S32 left = r[0].asInteger();
                        const S32 bottom = r[1].asInteger();
                        view->setShape(LLRect(left, bottom + r[3].asInteger(), left + r[2].asInteger(), bottom));
                    }
                    else
                    {
                        LL_WARNS("UIBridge") << "Unknown UI input op " << op << LL_ENDL;
                    }
                }
            }

            void input(const std::string& json)
            {
                boost::system::error_code ec;
                boost::json::value value = boost::json::parse(json, ec);
                if (ec || !value.is_object())
                {
                    LL_WARNS("UIBridge") << "Bad UI input: " << json << LL_ENDL;
                    return;
                }
                apply(LlsdFromJson(value));
            }

            void tick()
            {
                tickXuiDumps();

                // The login screen the renderer draws (port/fspanellogin.cpp).
                {
                    LLSD login_panel;
                    if (FSPanelLogin::takeState(login_panel))
                    {
                        events().push(CF_EVENT_LOGIN_PANEL, 0, std::string(), to_json(login_panel));
                    }
                }

                // The notification windows the renderer builds (port/cf_notify_bridge.h).
                {
                    std::vector<cf::notify::Outgoing> outgoing;
                    cf::notify::takeOutgoing(outgoing);
                    for (cf::notify::Outgoing& out : outgoing)
                    {
                        switch (out.kind)
                        {
                        case cf::notify::Kind::Show:
                            events().push(CF_EVENT_NOTIFICATION, 0, out.id, to_json(out.desc));
                            break;
                        case cf::notify::Kind::Close:
                            events().push(CF_EVENT_NOTIFICATION, 1, out.id);
                            break;
                        case cf::notify::Kind::OpenUrl:
                            events().push(CF_EVENT_OPEN_URL, out.code, out.id);
                            break;
                        case cf::notify::Kind::Flash:
                            events().push(CF_EVENT_FLASH_WINDOW, out.code, std::string());
                            break;
                        }
                    }
                }

                // The UI model windows the renderer builds (port/cf_ui_model.h): CF_EVENT_UI_MODEL, text = the
                // channel, json = the message
                {
                    std::vector<cf::uimodel::Outgoing> outgoing;
                    cf::uimodel::takeOutgoing(outgoing);
                    for (cf::uimodel::Outgoing& out : outgoing)
                    {
                        events().push(CF_EVENT_UI_MODEL, 0, out.channel, to_json(out.message));
                    }
                }

                if (!gFloaterView)
                {
                    return;
                }

                // The draw list and the input state, when either changed.
                if (gViewerWindow && gViewerWindow->getWindow())
                {
                    LLSD state;
                    state["hover"] = gViewerWindow->getHoverHandledByUI();
                    state["captor"] = gFocusMgr.getMouseCapture() != nullptr;
                    // LLToolPie's hover pick (the current tool's, when no view has the mouse)
                    const LLPickInfo& hover_pick = LLToolPie::getInstance()->getHoverPick();
                    state["hud"] = hover_pick.isValid() && hover_pick.mPickHUD;
                    // LLViewerWindow::hideCursor() (mouselook, the camera tool's orbit, a grab): the renderer
                    // locks its pointer and sends "mouse_delta" until it shows again
                    state["cursor_hidden"] = gViewerWindow->getCursorHidden();
                    state["kbd"] = gFocusMgr.childHasKeyboardFocus(gViewerWindow->getRootView());
                    state["cursor"] = (S32)gViewerWindow->getWindow()->getNextCursor();
                    {
                        LLSD rects = LLSD::emptyArray();
                        LLView* root = gViewerWindow->getRootView();
                        // LLViewerWindow::handlePerFrameHover asks the top control first (an open drop-down)
                        if (LLUICtrl* top = gFocusMgr.getTopCtrl(); top && top->getVisible() && !cf::mirror::rendererOwns(top))
                        {
                            const LLRect r = top->calcScreenRect();
                            LLSD a = LLSD::emptyArray();
                            a.append(r.mLeft);
                            a.append(r.mBottom);
                            a.append(r.mRight);
                            a.append(r.mTop);
                            rects.append(a);
                        }
                        if (root)
                        {
                            collectMouseRects(root, root->calcScreenRect(), rects);
                        }
                        state["mouse_rects"] = rects;
                    }
                    LLSD scale = LLSD::emptyArray();
                    scale.append(gViewerWindow->getDisplayScale().mV[VX]);
                    scale.append(gViewerWindow->getDisplayScale().mV[VY]);
                    state["scale"] = scale;
                    const std::string state_json = to_json(state);
                    const size_t hash = drawlist::frameHash() ^ (std::hash<std::string>()(state_json) * 31);
                    if (hash != sPublishedDraw)
                    {
                        sPublishedDraw = hash;
                        Event event;
                        event.type = CF_EVENT_UI_DRAW;
                        event.json = state_json;
                        event.data = drawlist::frameData();
                        events().push(std::move(event));
                        drawlist::markPublished();
                    }
                }
                if (!sSnapshots)
                {
                    sDirty.clear();
                    return;
                }
                const bool scan = sScanTimer.hasExpired();
                if (!scan && sDirty.empty())
                {
                    return;
                }

                std::set<std::string> present;
                for (const auto& view : topViews())
                {
                    present.insert(view.first);
                    if (scan || sDirty.count(view.first))
                    {
                        publish(view.first, snapshotView(view.first, view.second));
                    }
                }
                if (gConsole)
                {
                    present.insert(CONSOLE_ID);
                    if (scan)
                    {
                        publish(CONSOLE_ID, snapshotConsole(), gConsole->mTimer.getElapsedTimeF32());
                    }
                }
                sDirty.clear();

                if (scan)
                {
                    for (auto it = sPublished.begin(); it != sPublished.end();)
                    {
                        if (!present.count(it->first))
                        {
                            events().push(CF_EVENT_UI_VIEW_CLOSED, 0, it->first);
                            it = sPublished.erase(it);
                        }
                        else
                        {
                            ++it;
                        }
                    }
                    // LLFrameTimer::setTimerExpirySec() counts from the timer's start: reset it, or every later tick
                    // is past the expiry and scans (and snapshots every view) again.
                    sScanTimer.resetWithExpiry(SCAN_INTERVAL);
                }
            }

            void reset()
            {
                sPublishedDraw = 0;
                sPublished.clear();
                sDirty.clear();
                sScanTimer.setTimerExpirySec(0.f);
            }
        }
    }
}
