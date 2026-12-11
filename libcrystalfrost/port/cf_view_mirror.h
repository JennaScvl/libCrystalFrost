/*
 * libcrystalfrost - a real llui panel published to the renderer by its widgets' XUI names.
 *
 * Some of Firestorm's panels stay real llui panels in the library, built from their XUI and run by their own
 * (ported) classes: the status bar (LLStatusBar), the navigation bar, the status bar's pulldowns. The renderer builds
 * the same XUI itself (the generated layout data and the compartment's llui layout port) and draws it; a ViewMirror
 * publishes the panel's widgets' state in the common model format (port/cf_group_model.h "WIDGETS AND LISTS",
 * Unity's XuiModelBinder), and hands the renderer's input to the real widgets as llui would deliver it.
 *
 * STATE: "state" {widgets: {<xui name>: {...}}} with only the widgets that changed since the last publish. Each
 * widget: visible, enabled, tooltip, and by class
 *   LLButton         label (the current label), toggled, image (the image llui draws for its state: selected or
 *                    unselected, the disabled ones when disabled)
 *   LLTextBase       text (with setDisplayText: what llui displays, URL labels resolved), color ("#RRGGBBAA": the
 *                    colour llui draws it with)
 *   LLLineEditor     text, rev (bumped when the library changed the text; the renderer's typing is not echoed back)
 *   LLIconCtrl       image (its image's name)
 *   LLCheckBoxCtrl   value
 *   LLComboBox       items [{label, value}], index
 *   LLSliderCtrl     value (its LLSlider's value; "commit" {name, value} sets it as the user's drag does), text,
 *                    rev (its value read-out as llui formats it: the "slider editor" or "slider text" child)
 *   LLSlider         value
 *   LLSpinCtrl       value, min, max, increment, text (its editor's text as llui formats it)
 *   LLRadioGroup     index (the selected radio item; -1: none)
 *   LLColorSwatchCtrl color [r, g, b, a] (0..1), valid (false: several colours, drawn as such)
 *   LLTextureCtrl    image_id (the asset id, "default" when none)
 *   LLTabContainer   tabs_enabled {panel name: bool} (enableTabButton), tabs_visible {panel name: bool}
 *                    (setTabVisibility). No current tab: Unity owns which tab every window shows.
 *   LLLayoutPanel    collapsed (LLLayoutStack::collapsePanel), target_dim (the size it shows at)
 *   any LLUICtrl     tentative (only when true: several selected objects differ), highlighted (only when true: a
 *                    search's match, ll::ui::SearchableControl::getHighlighted)
 * Compound widgets' own children (a combo box's button, a search editor's buttons, a slider's label and bar, a
 * spinner's editor and arrows, a radio group's items, a swatch's or texture picker's caption...) are not published.
 *
 * UNIQUE NAMES (setUniqueNames(true); the pulldowns): a panel whose XUI gives several widgets the same name (the
 * volume pulldown's seven "mute_audio" buttons) publishes them as "<name>", "<name>#2", "<name>#3"... numbered in the
 * order llui created them (XUI order, depth first: the reverse of llui's child lists); the renderer names its views of
 * the XUI the same way. Actions name them so too.
 *
 * ACTIONS (the channel's handler passes them to handleAction):
 *   "button" {name}                 a click: the widget's mouse down then up at its centre (LLButton commits, a text
 *                                   box's clicked callback runs, a control's mouse down / up signals fire)
 *   "mouse"  {name, event}          one mouse event at the widget's centre: "down", "up", "right_down", "right_up",
 *                                   "double", "enter", "leave" (LLUICtrl::onMouseEnter / onMouseLeave: the status
 *                                   bar's pulldowns open on hover)
 *   "commit" {name, value | index | text}  a check box / combo box / radio group (index) / spinner / colour swatch
 *                                   ([r, g, b, a]) / editor committed: setValue, then onCommit
 *   "edit"   {name, text}           an editor's text changed by the user (LLLineEditor's keystroke): setText, then
 *                                   the keystroke callback's commit; an editable LLTextEditor: setText (it commits,
 *                                   and so sets its setting, when the renderer sends "commit" {name, text})
 *
 * SCROLL LISTS (changedLists(); the real LLScrollListCtrls among the published widgets, port/cf_group_model.h's
 * "WIDGETS AND LISTS" format): header {visible, enabled, comment (the list's comment text while it is empty),
 * sort (the sort column), ascending}, rows [{id: the row's index in llui's order, cols {<column name>: text},
 * enabled?, icon? (the first icon cell's image), check? {value, enabled} (the first check box cell)}], selected [ids].
 * Their input replays llui's own mouse on the row (scrolled into view first), so selection, commits, check cells and
 * double clicks run as llui runs them:
 *   "select"       {list, ids, column?} a click on the first id's row (in that column, else its first text column),
 *                                       ctrl-clicks on the others
 *   "double_click" {list, row}          a click then a double click on the row
 *   "check"        {list, row, value}   a click on the row's check box cell (LLScrollListCtrl::handleClick), if its
 *                                       value differs
 *   "sort"         {list, column, ascending}  LLScrollListCtrl::onClickColumn (twice if the direction is not reached)
 *
 * Everything here runs on the library's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_VIEW_MIRROR_H
#define CF_VIEW_MIRROR_H

#include "llhandle.h"
#include "llsd.h"

#include <functional>
#include <map>
#include <string>

class LLView;

namespace cf
{
    namespace mirror
    {
        class ViewMirror
        {
        public:
            void setRoot(LLView* root);
            LLView* root() const;

            // Everything is published again at the next snapshot.
            void invalidate();

            // The widgets whose state changed since the last snapshot ({name: state}); empty when none.
            LLSD changedWidgets();

            // The scroll lists whose header, rows or selection changed since the last call (see SCROLL LISTS):
            // {<name>: {header?, rows?, selected}}; rows and selected are sent together.
            LLSD changedLists();

            // A renderer action on one of the root's widgets; false when it is not one of the above.
            bool handleAction(const LLSD& in);

            // The root's descendant of that XUI name (the first one, depth first).
            LLView* find(const std::string& name) const;

            // Duplicate XUI names are numbered (see UNIQUE NAMES above). Off by default.
            void setUniqueNames(bool unique);

            // Text widgets publish what llui displays (parsed URLs replaced by their labels: a SLURL's resolved name)
            // instead of their text. Off by default.
            void setDisplayText(bool display) { mDisplayText = display; invalidate(); }

            // Subtrees the mirror leaves out (another model publishes them, e.g. the status bar's pulldowns).
            void setSkip(std::function<bool(LLView*)> skip);

            // The published widgets by name (as find() names them).
            std::map<std::string, LLView*> named() const;

            // An editor's text the renderer typed itself (an action other than "edit" set it): no rev bump for it.
            void noteEditorText(const std::string& name, const std::string& text) { mEditorText[name] = text; }

        private:
            bool                                mUniqueNames = false;
            bool                                mDisplayText = false;
            std::function<bool(LLView*)>        mSkip;
            LLHandle<LLView>                    mRoot;
            std::map<std::string, std::string>  mPublished;     // name -> its state as last published (notation)
            std::map<std::string, std::string>  mEditorText;    // editors: the text the renderer knows
            std::map<std::string, S32>          mEditorRev;
            std::map<std::string, std::string>  mListHeaders;   // list name -> header as last published (notation)
            std::map<std::string, std::string>  mListRows;      // list name -> rows + selection as last published
        };

        // A view between a holder and the views llui keeps running but the renderer draws: draws its children muted
        // (cf::ui::drawlist::Mute) and gives them no mouse while owned() is true. It is the holder's size and follows
        // it. Returns the new view (a child of holder).
        LLView* makeMutedParent(LLView* holder, const std::string& name, std::function<bool()> owned);

        // Whether the view is inside a muted parent (makeMutedParent) whose owner draws it now: llui popups of such
        // views (a combo box's drop-down list, port/llpopupview.cpp) draw muted too.
        bool rendererOwns(const LLView* view);
    }
}

#endif // CF_VIEW_MIRROR_H
