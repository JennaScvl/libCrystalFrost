/*
 * libcrystalfrost - the notecard and script windows: Firestorm's preview floaters as renderer-built Frost Glass windows.
 *
 * Firestorm's floaters stay the logic. They are real llui floaters built from their XUI by their own (ported) classes,
 * opened and closed by Firestorm's own code (the inventory's Open and double click, LLMultiPreview for several selected
 * items, the build floater's Content tab, inventory offers, the notecards' embedded notecards):
 *   preview_notecard    LLPreviewNotecard (port/llpreviewnotecard.cpp, floater_preview_notecard.xml): its editor is an
 *                       LLViewerTextEditor ("Notecard Editor", port/llviewertexteditor.cpp) with embedded items
 *   preview_script      LLPreviewLSL (port/llpreviewscript.cpp, floater_script_preview.xml): a script in the inventory
 *   preview_scriptedit  LLLiveLSLEditor (floater_live_lsleditor.xml): a script in an object (running, reset,
 *                       compile target, experiences)
 * The script floaters' "script panel" / "script ed panel" is an LLScriptEdCore built from panel_script_ed.xml (or
 * panel_script_ed_preproc.xml while _NACL_LSLPreprocessor is on); its editor is an LLScriptEditor ("Script Editor", and
 * the preprocessor's read-only "Post Editor").
 * Once the renderer owns them ("own"), the floaters (and their LLMultiPreview hosts) draw muted, take no mouse and keep
 * no keyboard focus in llui; their draw-time logic still runs (port/cf_renderer_drawn.h).
 *
 * THE TEXT. The renderer owns the editors' text while the user types: its own editor widget has the caret, the
 * selection, undo / redo and the highlighting. It sends the whole text ("text") debounced while typing, and always
 * right before any action that reads it (a button, a menu item, a commit, closing). The library applies it to the real
 * editor through llui's own edit path (the changed range replaced as typed text: LLTextEditor::insertText over the
 * selection, so Firestorm's undo stack, isPristine, hasChanged and "Revert All Changes" behave as in Firestorm; a text
 * equal to the last saved one reverts to pristine through tryToRevertToPristineState, as llui's undo would). The
 * library publishes an editor's text only when the LIBRARY changed it (loaded, reverted, loaded from a file, a
 * function inserted, a search's replace, a save's reload), never the renderer's own text back.
 *
 * POSITIONS are character indexes in the text as llui holds it: Unicode code points (LLWString). The renderer's UTF-16
 * strings count a code point above U+FFFF as two units: embedded items (U+100000..U+10FFFF) and most emoji. Lines and
 * columns are llui's (0-based, no word wrap). Firestorm shows LSL lines and columns as they are and Luau's plus one
 * (LLScriptEdCore::draw, LLScriptEditor::drawLineNumbers): "line_base" says which.
 *
 * Every message and action names its window by "id" (stable for the floater's life): "<instance name>:<key>", the
 * key being the item id, or "<object id>/<item id>" for an object's item (LLFloaterReg keys them so).
 *
 * CHANNEL "preview", library -> renderer:
 *   "open"   {id, type: "notecard" | "script" | "live_script", xui (the floater's file), panel: {<panel name>: <file>}
 *            (the script panel LLScriptEdCore built into the floater's empty panel of that name), item_id, object_id
 *            (null for the inventory), host ("" or the LLMultiPreview hosting it, see "hosts"), cursor_format
 *            (LLTrans "CursorPos": "Line [LINE], Column [COLUMN]", the script panel's "line_col"), editors: [names]}
 *            the floater became visible (or its host did). A "state" follows in the same frame.
 *   "close"  {id}  the floater was closed (or hidden): destroy the window.
 *   "state"  {id, ...}  (only what changed since the last one)
 *     title      the floater's title
 *     widgets    {<xui name>: {...}}  port/cf_view_mirror.h, with UNIQUE NAMES; the editors and the script panel's
 *                menu bar are not among them (below). "line_col" shows llui's cursor only while llui's editor has
 *                the keyboard focus (never, once owned): the renderer writes its own caret's with cursor_format
 *     lists      {<list name>: header}  port/cf_view_mirror.h SCROLL LISTS (the script panel's "lsl errors": the
 *                compile errors, with "comment" the compile result while it has no rows)
 *     unported   {<xui name>: "Not ported yet: ..."}  with the first state: widgets and menu items whose targets are
 *                not ported (draw them red): the external editor, the script editor preferences, go to line, the
 *                keyword help, the experience profile...
 *     editors    {<editor name>: {enabled, read_only, luau (LLScriptEditor::getIsLuauLanguage), line_base (0 LSL, 1
 *                Luau), line_numbers (show_line_numbers), word_wrap, max_length (bytes, 0: none), pristine
 *                (isPristine), spell (LLTextBase::getSpellCheck: draw misspellings), embedded_allowed, font: {name,
 *                size} (FSScriptingFontName / FSScriptingFontSize for scripts, FSNotecardFontName / FSNotecardFontSize
 *                for notecards: LLFontDescriptor names)}}
 *     menu       [{menu, label, items: [{name, kind: "call" | "separator", label, accel, enabled, visible}]}]  the
 *                script panel's menu bar (panel_script_ed.xml "script_menu"), its menus and items in order. label is
 *                LLMenuItemGL::getLabel(), without the shortcut; accel is the shortcut as llui draws it
 *                (LLKeyboard::stringFromAccelerator, "" none). Sent whole whenever any of it changed. Its enable
 *                callbacks are evaluated as llui evaluates an open menu (buildDrawLabel)
 *   "list"   {id, list, rows, selected}  a scroll list's rows (port/cf_view_mirror.h SCROLL LISTS)
 *   "text"   {id, editor, text, rev, cursor}  the library changed the editor's text (rev counts these per editor):
 *            replace the renderer's text with it. cursor is llui's cursor after the change: put the caret there when
 *            the change answers the user's action (a function inserted, a replace), else keep it where possible
 *   "pristine" {id, editor, text}  the editor's pristine text (llui's isPristine: as loaded or last saved), whenever
 *            it changes. The renderer compares its own text with it when its close button is pressed: unchanged, the
 *            window closes at once ("close"); changed, the renderer asks Save / Don't Save / Cancel itself
 *            ("save_changes")
 *   "goto"   {id, editor, pos, line, col, sel_start, sel_end}  the library moved the editor's cursor or selection
 *            (a click on a compile error: LLScriptEdCore::onErrorList; the first error after a failed compile; a
 *            search): place the renderer's caret at pos (and select sel_start..sel_end when they differ) and show it
 *            (the renderer brings the tab holding that editor forward: a preprocessed script's errors are in
 *            "Post Editor", the "Preprocessed" tab's)
 *   "keywords" {id, editor, syntax (a "syntax" message's sid), luau, legacy [{token, type, color, tooltip}],
 *            colors {<colour name>: "#RRGGBBAA"}}  what the editor highlights with (LLScriptEditor::initKeywords /
 *            loadKeywords): LLKeywords::initialize(syntax, luau), then processTokens(), then the legacy tokens added
 *            with addToken(TT_WORD, ...) (the preprocessor's and OpenSim's script libraries: LLScriptEditor::
 *            loadKeywords(filename, ...)). colors are the LLUIColorTable colours LLKeywords and the editor draw with
 *            (Syntax*, Script*, the text editor's). Sent with the first state and again when the syntax, the
 *            language, the keywords or a colour changed (the script editor colour preferences)
 *   "syntax" {sid, syntax}  a keyword table (LLSyntaxDefCache's LSL or Luau definitions LLSD, as LLKeywords gets
 *            it), sent once per sid before the first "keywords" naming it; keep it until "reset". syntax is null until
 *            definitions arrive (the region's ScriptDefinitions / LSLSyntax capability, or the default files
 *            app_settings/keywords_lsl_default.xml / keywords_lua_default.xml: CMakeLists.txt CF_LSL_DEFINITIONS)
 *   "embedded" {id, editor, items: {"<code point>": {item_id, name, desc, type, inv_type, flags, icon (the image
 *            llui draws: Inv_Notecard...), saved}}}  the notecard's embedded items: draw the code point as the icon and
 *            the name (underlined; TextEmbeddedItemColor, TextEmbeddedItemReadOnlyColor read-only). Sent when it changed
 *   "hosts"  {hosts: {<host>: {title, tabs: [id]}}}  the LLMultiPreview floaters hosting previews as tabs (the
 *            inventory's Open on several items), when any changed. Which tab shows is the renderer's (no "current")
 *   "spell"  {id, editor, req, start, ranges: [[start, end]]}  reply to "spell_check": the misspelled words
 *   "spell_suggestions" {req, word, suggestions: [string]}  reply to "spell_suggest"
 *   "spell_changed" {enabled}  the spell checker's settings or dictionaries changed (SpellCheck,
 *            SpellCheckDictionary, a word added or ignored): check the visible text again
 *   "reset"  {}  logout: close every window, forget the syntax tables
 *
 * Renderer -> library ({"op":"model","channel":"preview","action":...}):
 *   "own"    {owns: bool}  the renderer draws these floaters from now on; every open one is published anew
 *   "close"  {id}  the window's close button: LLFloater::onClickClose (asks to save unsaved changes first:
 *            LLPreviewNotecard::canClose, LLScriptEdCore::canClose)
 *   "save_changes" {id, option}  the renderer's own SaveChanges / SaveScriptChanges prompt was answered (0 Save, 1
 *            Don't Save): Firestorm's handleSaveChangesDialog with that option (save then close / close unsaved)
 *   "text"   {id, editor, text}  the renderer's whole text of the editor (see THE TEXT)
 *   "caret"  {id, editor, pos, sel_start?, sel_end?}  the renderer's caret (and selection), before an action that
 *            uses llui's cursor (inserting a function from "Insert...", a search)
 *   "button" / "mouse" / "commit" / "edit" / "select" / "double_click" / "check" / "sort"
 *            port/cf_view_mirror.h, by XUI name ("lsl errors" select: the error's line, "goto" follows). The script
 *            panel's tabs ("Tabset": "Script" / "Preprocessed") are the renderer's: their "tabs_visible" says which
 *            exist (no "Preprocessed" for Luau), and no tab click is sent
 *   "editor_shown" {id, current_editor}  the renderer switched the script panel's tab: only sets the editor below
 *            (the menu's and Insert...'s enabling follow it)
 *   current_editor  "script" | "preprocessed", on a script window's "button", "menu_click" and "editor_shown": the editor the
 *            renderer's shown tab holds. LLScriptEdCore::mCurrentEditor is set to it before the action runs (what
 *            Undo..., Search / Replace, Go to line, Insert... and Revert act on)
 *   "menu_click" {id, menu, item}  a menu bar item was chosen: the item's onCommit as llui runs it (ignored when
 *            disabled or hidden, as llui would). Edit's pure editing items (Undo, Redo, Cut, Copy, Paste, Select All,
 *            Deselect) act on llui's editor: the renderer runs them on its own editor instead
 *   "embedded_open" {id, editor, pos, menu: bool}  a click on the embedded item at pos (LLViewerTextEditor's click:
 *            opens it when the notecard is saved, else asks to save first); menu: its context menu's "Open"
 *   "embedded_copy" {id, editor, pos}  its context menu's "Copy to Inventory" (asks first: ConfirmItemCopy)
 *   "embedded_drag" {id, editor, pos}  a drag of the item at pos passed the threshold: the drag tool's drag begins
 *            (SOURCE_NOTECARD); the drag goes on as port/cf_dnd_model.h's
 *   "spell_check" {id, editor, req, start, text}  check the words of text (the editor's text from position start,
 *            e.g. the visible lines) as LLTextBase::drawText does; replied by "spell"
 *   "spell_suggest" {req, word}  LLSpellChecker::getSuggestions; replied by "spell_suggestions"
 *   "spell_add" {word}  LLSpellChecker::addToCustomDictionary ("Add to Dictionary")
 *   "spell_ignore" {word}  LLSpellChecker::addToIgnoreList ("Ignore")
 *   "load_preview" {host, id}  the renderer shows that host's preview: LLMultiFloater::selectFloater, whose
 *            LLMultiPreview::tabOpen loads the asset if unloaded (and the texture's setUpdateDimensions, the search
 *            floater's retarget)
 *   "tear_off" {id}  tear the preview off its host: LLFloater::onClickTearOff
 *   "host_close" {host}  the host's close button: LLFloater::onClickClose (its previews ask about unsaved changes)
 *
 * Drop targets (port/cf_dnd_model.h): {kind: "view", channel: "preview", id, name, x, y, pos?}: the widget of that
 * published name, or an editor's name with pos: the character position the pointer is at in the renderer's text
 * (inventory dropped into a notecard: LLViewerTextEditor::handleDragAndDrop inserts it there).
 *
 * THE TOOL WINDOWS (added 2026-11-28; everything above is unchanged). The script editors' own floaters, real llui
 * floaters run by their ported classes and published like the previews (same "state", "list", "text", "goto",
 * "keywords" messages and the same widget actions, by "id"), but opened with "tool_open" instead of "open":
 *   type                 class (port/)                           xui                               id
 *   search_replace       LLFloaterSearchReplace                  floater_search_replace.xml        "search_replace:"
 *   goto_line            LLFloaterGotoLine (llfloatergotoline)   floater_goto_line.xml             "goto_line:"
 *   script_colors        LLFloaterScriptEdPrefs                  floater_script_ed_prefs.xml       "script_colors:"
 *   script_debug_output  LLFloaterScriptDebugOutput              floater_script_debug_panel.xml    "script_debug_output:<object id>"
 *   script_recover       LLFloaterScriptRecover                  floater_script_recover.xml        "script_recover:"
 * Firestorm opens them: the script panel's "Search / Replace..." and Ctrl+F (notecards too), "Go to line...",
 * the "prefs_btn" / "ScriptPrefs" buttons, LLFloaterIMNearbyChatHandler for every script error (DEBUG_CHANNEL) and,
 * with FSllOwnerSayToScriptDebugWindow, llOwnerSay (LLFloaterScriptDebug::addScriptLine; the menu's "Script Warnings
 * / Errors" and the status bar's script icon show it), and after a login with left over script backups
 * (LLScriptRecoverQueue::recoverIfNeeded).
 *   "tool_open"  {id, type (the kind below), xui, host ("" or the host it is a tab of: the script debug outputs are tabs of
 *            LLFloaterScriptDebug, see "hosts"), editors: [names]}  the tool floater became visible. A "state" follows.
 *            editors: the LLScriptEditors the model publishes itself (script_colors: "Script Preview", the sample
 *            script its colours show on: "text" and "keywords" as a preview's editor, read-only)
 *   "tool_close" {id}  it was closed or hidden: destroy the window
 *   "state" of a tool window has, beyond the widgets and lists:
 *     target     search_replace: {id, editor} the preview editor it searches ({} none). Before sending its
 *                "button" (search_btn, replace_btn, replace_all_btn) or the search_text "commit", send that editor's
 *                "text" and "caret" to its preview window: the search moves the editor's cursor ("goto" for that
 *                window) and a replace changes its text ("text")
 *     styles     script_debug_output: {"Chat History Editor": [[start, end, "#RRGGBBAA", link]]}  the history's
 *                colours (LLTextBase's segments: timestamps, object names, ScriptErrorColor, llOwnerSayChatColor) and
 *                links (link: "" or the URL), positions as in its widget "text"
 *   unported   script_colors: {"SetPreprocInclude": "..."} (the folder picker)
 * A preview's "editors" state also has (appended): highlight {word, case_insensitive}  the search's highlighted
 * word (LLTextBase::setHighlightWord; "" none): draw every match of it highlighted.
 * "hosts" entries also have (appended): kind ("preview": LLMultiPreview, built in code; "script_debug":
 * LLFloaterScriptDebug) and xui ("" or "floater_script_debug.xml"). A host's tabs may be tool window ids.
 * goto_line: its "goto_line" editor's "commit" or "goto_btn" moves the script editor's cursor (a "goto" for the
 * script's window), as LLFloaterGotoLine does.
 * script_colors: a colour swatch's "commit" {name, value: [r, g, b, a]} sets the colour (ScriptPref.applyUIColor):
 * every script editor's "keywords" are sent again with the new colours. Its check boxes are settings.
 *
 * WHAT ELSE IS PORTED NOW (no new messages): the LSL preprocessor (port/fslslpreproc.cpp: the "Preprocessed" tab's
 * "Post Editor" text and the compile go through it while _NACL_LSLPreprocessor is on), the external editor
 * (port/llexternaleditor.cpp: the "Edit" buttons run ExternalEditor / LL_SCRIPT_EDITOR, LLLiveLSLFile reloads the
 * file into the editor: a "text"), the WebSocket server outside editors connect to (port/llscripteditorws.cpp,
 * ExternalWebsocketSync*), "Help..." (LLViewerHelp: the topic opens in the renderer's web window, CF_EVENT_OPEN_URL)
 * and "Keyword Help..." (CF-DEVIATION(SCRIPT-HELP): the keyword at the caret opens in the web window; send "caret"
 * first). Quitting asks unsaved previews first (LLAppViewer::requestQuit / idleShutdown: the SaveChanges
 * notification; "Cancel" aborts the quit).
 *
 * Not ported yet (CF-PORT-NEXT), drawn red: the experience profile ("view_profile"), the preprocessor's include
 * folder picker, the keyword help floater itself (LLMediaCtrl), the material editor and the texture / sound /
 * animation / gesture previews an embedded item would open, the script error icon over objects (LLHUDIcon), the
 * compile / reset queues the WebSocket server's recompile-all and reset requests use. Spell checking needs the
 * hunspell build (CMakeLists.txt CF_HUNSPELL); without it every word is spelled right.
 *
 * Everything here runs on the library's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_PREVIEW_MODEL_H
#define CF_PREVIEW_MODEL_H

#include "llsd.h"

namespace cf
{
    namespace preview
    {
        // client/cf_ui.cpp: registers the channel.
        void init();

        // Whether the renderer draws the preview floaters (they then draw muted and take no mouse).
        bool rendererOwns();

        // Logout (client/cf_ui.cpp): "reset".
        void logout();

        // Test harnesses ({"op":"preview_test"}, client/cf_ui_bridge.cpp): the model's whole state, to the log;
        // {"what":"compile_failed", "id", "errors": [string]}: a script window's compile failed with these errors.
        // {"what":"show", "name", "key"?}: LLFloaterReg::showInstance; {"what":"goto_line"}: LLFloaterGotoLine::show;
        // {"what":"script_debug_line", "from", "text", "owner"?}: LLFloaterScriptDebug::addScriptLine;
        // {"what":"preprocess", "text"}: FSLSLPreprocessor on the text (logged); {"what":"help", "topic"}: LLUI's help.
        void test(const LLSD& in);
    }
}

#endif // CF_PREVIEW_MODEL_H
