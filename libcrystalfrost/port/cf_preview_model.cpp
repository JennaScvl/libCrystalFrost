/*
 * libcrystalfrost - the notecard and script windows' model: the channel "preview" (port/cf_preview_model.h).
 *
 * Everything here runs on the library's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "cf_preview_model.h"

#include "cf_dnd_model.h"
#include "cf_ui_model.h"
#include "cf_view_mirror.h"

#include "llchat.h"
#include "llfloater.h"
#include "llfloatergotoline.h"
#include "llfloaterreg.h"
#include "llfloaterscriptdebug.h"
#include "llfloatersearchreplace.h"
#include "llfocusmgr.h"
#include "llframetimer.h"
#include "llkeyboard.h"
#include "llkeywords.h"
#include "llmenugl.h"
#include "llmultifloater.h"
#include "llpreview.h"
#include "llpreviewnotecard.h"
#include "llpreviewscript.h"
#include "llscripteditor.h"
#include "llscrollcontainer.h"
#include "llsdserialize.h"
#include "llspellcheck.h"
#include "llsyntaxid.h"
#include "lltrans.h"
#include "fslslpreproc.h"
#include "llcompilequeue.h"
#include "llhelp.h"
#include "llui.h"
#include "lluicolortable.h"
#include "llviewercontrol.h"
#include "llviewertexteditor.h"

#include <functional>
#include <list>
#include <memory>
#include <set>
#include <sstream>
#include <vector>

namespace cf
{
namespace preview
{
namespace
{
    const char* CHANNEL = "preview";

    constexpr F32 kInterval = 0.1f;

    bool sOwns = false;

    struct TextAccess : public LLTextBase
    {
        static S32 LLTextBase::* selectionStart() { return &TextAccess::mSelectionStart; }
        static S32 LLTextBase::* selectionEnd() { return &TextAccess::mSelectionEnd; }
        static LLWString LLTextBase::* highlightWord() { return &TextAccess::mHighlightWord; }
        static bool LLTextBase::* highlightCaseInsensitive() { return &TextAccess::mHighlightCaseInsensitive; }
        using segments_t = segment_set_t;
        static segments_t LLTextBase::* segments() { return &TextAccess::mSegments; }
    };

    struct NotecardAccess : public LLPreviewNotecard
    {
        using handler_t = bool (LLPreviewNotecard::*)(const LLSD&, const LLSD&);
        static handler_t saveChangesDialog() { return &NotecardAccess::handleSaveChangesDialog; }
    };

    const char* const kColors[] = {
        "SyntaxLslComment", "SyntaxLslCompoundConstant", "SyntaxLslConstant", "SyntaxLslControlFlow",
        "SyntaxLslControlLabel", "SyntaxLslDataType", "SyntaxLslDeprecated", "SyntaxLslEvent",
        "SyntaxLslFloatConstant", "SyntaxLslFunction", "SyntaxLslGodMode", "SyntaxLslIntegerConstant",
        "SyntaxLslPreprocessor", "SyntaxLslSection", "SyntaxLslStringConstant", "SyntaxLslStringLiteral",
        "ScriptBackground", "ScriptBgReadOnlyColor", "ScriptCursorColor", "ScriptErrorColor", "ScriptSelectedColor",
        "ScriptText",
        "TextBgFocusColor", "TextBgReadOnlyColor", "TextBgWriteableColor", "TextCursorColor", "TextDefaultColor",
        "TextEmbeddedItemColor", "TextEmbeddedItemReadOnlyColor", "TextFgColor", "TextFgReadOnlyColor",
        "TextFgTentativeColor", "TextBgHighlightColor",
    };

    struct Unported
    {
        const char* name;
        const char* why;
    };
    const std::vector<Unported> kUnportedNotecard = {
    };
    const std::vector<Unported> kUnportedScript = {
        { "view_profile", "Not ported yet: the experience profile (LLFloaterExperienceProfile)" },
    };
    const std::vector<Unported> kUnportedScriptColors = {
        { "SetPreprocInclude", "Not ported yet: the folder picker (LLDirPickerThread)" },
    };

    struct ToolKind
    {
        const char* kind;
        const char* xui;
    };
    const ToolKind kToolKinds[] = {
        { "search_replace", "floater_search_replace.xml" },
        { "goto_line", "floater_goto_line.xml" },
        { "script_colors", "floater_script_ed_prefs.xml" },
        { "script_debug_output", "floater_script_debug_panel.xml" },    // LLFloaterScriptDebugOutput
        { "script_recover", "floater_script_recover.xml" },             // LLFloaterScriptRecover
    };

    const char* toolXui(const std::string& kind)
    {
        for (const ToolKind& t : kToolKinds)
        {
            if (kind == t.kind)
            {
                return t.xui;
            }
        }
        return "";
    }

    std::string hexOf(const LLColor4& c)
    {
        LLColor4U u(c);
        return llformat("#%02X%02X%02X%02X", u.mV[0], u.mV[1], u.mV[2], u.mV[3]);
    }

    std::string notation(const LLSD& sd)
    {
        std::ostringstream text;
        LLSDSerialize::toNotation(sd, text);
        return text.str();
    }

    void publishKind(const char* kind, LLSD message)
    {
        message["kind"] = kind;
        cf::uimodel::publish(CHANNEL, message);
    }


    struct Editor
    {
        std::string         name;
        LLHandle<LLView>    view;
        bool                started = false;
        LLWString           known;
        S32                 rev = 0;
        S32                 cursor = -1;
        S32                 selStart = -1;
        S32                 selEnd = -1;
        bool                pristineKnown = false;
        LLWString           pristine;
        std::string         stateSig;
        std::string         keywordsSig;
        std::string         embeddedSig;

        LLTextEditor* get() const { return dynamic_cast<LLTextEditor*>(view.get()); }
    };


    struct Window
    {
        std::string             id;
        std::string             kind;
        bool                    tool = false;
        std::string             targetSig;
        std::string             stylesSig;
        LLHandle<LLFloater>     floater;
        cf::mirror::ViewMirror  mirror;
        bool                    visible = false;
        bool                    published = false;
        std::string             title;
        std::string             host;
        std::string             menuSig;
        std::list<Editor>       editors;
        LLFrameTimer            since;
        bool                    urgent = true;

        LLFloater* get() const { return floater.get(); }

        Editor* editor(const std::string& name)
        {
            for (Editor& e : editors)
            {
                if (e.name == name)
                {
                    return &e;
                }
            }
            return nullptr;
        }
    };

    std::list<Window> sWindows;

    std::map<LLHandle<LLFloater>, std::string> sHostIds;
    int sNextHost = 1;
    std::string sHostsSig;

    std::set<std::string> sSyntaxSent;


    std::string keyString(const LLSD& key)
    {
        if (key.isMap())
        {
            if (!key.has("taskid") && !key.has("itemid"))
            {
                return std::string();
            }
            return key["taskid"].asString() + "/" + key["itemid"].asString();
        }
        return key.asString();
    }

    LLScriptEdCore* coreOf(LLFloater* floater)
    {
        LLScriptEdContainer* container = dynamic_cast<LLScriptEdContainer*>(floater);
        return container ? container->getScriptEdCore() : nullptr;
    }

    bool isOpen(LLFloater* floater)
    {
        if (!floater)
        {
            return false;
        }
        if (LLMultiFloater* host = floater->getHost())
        {
            return host->getVisible();
        }
        return floater->getVisible();
    }

    std::string hostIdOf(LLMultiFloater* host)
    {
        if (!host)
        {
            return std::string();
        }
        LLHandle<LLFloater> handle = host->getHandle();
        auto it = sHostIds.find(handle);
        if (it == sHostIds.end())
        {
            it = sHostIds.emplace(handle, "multi:" + std::to_string(sNextHost++)).first;
        }
        return it->second;
    }

    LLMultiFloater* hostById(const std::string& id)
    {
        for (const auto& [handle, host_id] : sHostIds)
        {
            if (host_id == id)
            {
                return dynamic_cast<LLMultiFloater*>(handle.get());
            }
        }
        return nullptr;
    }

    Window* windowById(const std::string& id)
    {
        for (Window& w : sWindows)
        {
            if (w.id == id)
            {
                return &w;
            }
        }
        return nullptr;
    }

    void bindEditors(Window& w, LLFloater* floater)
    {
        w.editors.clear();
        auto add = [&w](LLTextEditor* editor)
        {
            if (editor)
            {
                Editor e;
                e.name = editor->getName();
                e.view = editor->getHandle();
                w.editors.push_back(e);
            }
        };
        if (LLPreviewNotecard* notecard = dynamic_cast<LLPreviewNotecard*>(floater))
        {
            add(notecard->findChild<LLViewerTextEditor>("Notecard Editor"));
        }
        else if (LLScriptEdCore* core = coreOf(floater))
        {
            add(core->getEditor());
            add(core->findChild<LLScriptEditor>("Post Editor"));
        }
        else if (w.kind == "script_colors")
        {
            add(floater->findChild<LLScriptEditor>("Script Preview"));
        }
    }

    bool isEditorOf(const Window& w, const LLView* view)
    {
        for (const Editor& e : w.editors)
        {
            if (e.view.get() == view)
            {
                return true;
            }
        }
        return false;
    }


    void readCursor(LLTextEditor* editor, S32& cursor, S32& sel_start, S32& sel_end)
    {
        cursor = editor->getCursorPos();
        sel_start = editor->*TextAccess::selectionStart();
        sel_end = editor->*TextAccess::selectionEnd();
    }

    void applyText(Window& w, Editor& e, const LLWString& target)
    {
        LLTextEditor* editor = e.get();
        if (!editor)
        {
            return;
        }
        if (editor->getReadOnly() || !editor->getEnabled())
        {
            LL_WARNS("CFDIAG") << "[CFDIAG] applyText refused editor=" << e.name << " readOnly=" << editor->getReadOnly()
                               << " enabled=" << editor->getEnabled() << LL_ENDL;
            e.started = false;
            return;
        }
        const LLWString current = editor->getWText();
        if (current != target)
        {
            if (LLScriptEdCore* core = coreOf(w.get()))
            {
                core->enableSave(true);
            }
            bool done = false;
            if (e.pristineKnown && target == e.pristine && !editor->isPristine())
            {
                done = editor->tryToRevertToPristineState() && editor->getWText() == target;
            }
            if (!done)
            {
                const LLWString& now = editor->getWText();
                size_t prefix = 0;
                const size_t max_prefix = llmin(now.size(), target.size());
                while (prefix < max_prefix && now[prefix] == target[prefix])
                {
                    ++prefix;
                }
                size_t suffix = 0;
                const size_t max_suffix = llmin(now.size(), target.size()) - prefix;
                while (suffix < max_suffix && now[now.size() - 1 - suffix] == target[target.size() - 1 - suffix])
                {
                    ++suffix;
                }
                const S32 start = (S32)prefix;
                const S32 end = (S32)(now.size() - suffix);
                LLWString middle = target.substr(prefix, target.size() - suffix - prefix);
                editor->deselect();
                if (end > start)
                {
                    editor->selectByCursorPosition(start, end);
                }
                else
                {
                    editor->setCursorPos(start);
                }
                editor->insertText(middle);
            }
            if (LLPreviewNotecard* notecard = dynamic_cast<LLPreviewNotecard*>(w.get()))
            {
                notecard->cfTextChanged();
            }
        }
        e.known = target;
        e.started = true;
        readCursor(editor, e.cursor, e.selStart, e.selEnd);
        if (LLScriptEdCore* core = coreOf(w.get()))
        {
            LL_INFOS("CFDIAG") << "[CFDIAG] applyText editor=" << e.name << " changed=" << (current != target)
                               << " pristine=" << editor->isPristine() << " hasChanged=" << core->hasChanged() << LL_ENDL;
        }
    }

    void publishText(Window& w, Editor& e, LLTextEditor* editor)
    {
        e.known = editor->getWText();
        e.started = true;
        ++e.rev;
        LLSD m = LLSD::emptyMap();
        m["id"] = w.id;
        m["editor"] = e.name;
        m["text"] = wstring_to_utf8str(e.known);
        m["rev"] = e.rev;
        m["cursor"] = editor->getCursorPos();
        publishKind("text", m);
    }


    LLSD colorsNow()
    {
        LLSD colors = LLSD::emptyMap();
        LLUIColorTable& table = LLUIColorTable::instance();
        for (const char* name : kColors)
        {
            if (table.isDefault(name) || table.colorExists(name))
            {
                colors[name] = hexOf(table.getColor(name).get());
            }
        }
        return colors;
    }

    std::string syntaxSid(bool luau, const LLSD& syntax)
    {
        const std::string text = notation(syntax);
        return llformat("%s-%zx-%zu", luau ? "luau" : "lsl", std::hash<std::string>()(text), text.size());
    }

    LLSD legacyTokens(LLScriptEditor* editor, const LLSD& syntax, bool luau)
    {
        LLSD legacy = LLSD::emptyArray();
        LLKeywords plain;
        plain.initialize(syntax, luau);
        plain.processTokens();
        std::set<LLWString> known;
        for (auto it = plain.begin(); it != plain.end(); ++it)
        {
            known.insert(it->second->getToken());
        }
        for (auto it = editor->keywordsBegin(); it != editor->keywordsEnd(); ++it)
        {
            const LLKeywordToken* token = it->second;
            if (!token || known.count(token->getToken()))
            {
                continue;
            }
            LLSD entry = LLSD::emptyMap();
            entry["token"] = wstring_to_utf8str(token->getToken());
            entry["type"] = (S32)token->getType();
            entry["color"] = hexOf(token->getColor().get());
            entry["tooltip"] = wstring_to_utf8str(token->getToolTip());
            legacy.append(entry);
        }
        return legacy;
    }

    void flushKeywords(Window& w, Editor& e, LLScriptEditor* editor)
    {
        const bool luau = editor->getIsLuauLanguage();
        LLSD colors = colorsNow();
        const std::string sig = std::to_string(editor->getKeywordsGeneration()) + (luau ? "|luau|" : "|lsl|")
                                + LLSyntaxDefCache::getInstance()->getSyntaxID().asString() + notation(colors);
        if (sig == e.keywordsSig)
        {
            return;
        }
        e.keywordsSig = sig;
        const LLSD syntax = luau ? LLSyntaxDefCache::getInstance()->getLuaKeywords()
                                 : LLSyntaxDefCache::getInstance()->getLSLKeywords();
        const std::string sid = syntaxSid(luau, syntax);
        if (!sSyntaxSent.count(sid))
        {
            sSyntaxSent.insert(sid);
            LLSD m = LLSD::emptyMap();
            m["sid"] = sid;
            m["syntax"] = syntax;
            publishKind("syntax", m);
        }
        LLSD m = LLSD::emptyMap();
        m["id"] = w.id;
        m["editor"] = e.name;
        m["syntax"] = sid;
        m["luau"] = luau;
        m["legacy"] = luau ? LLSD::emptyArray() : legacyTokens(editor, syntax, luau);
        m["colors"] = colors;
        publishKind("keywords", m);
    }


    LLSD editorState(Window& w, LLTextEditor* editor)
    {
        LLSD s = LLSD::emptyMap();
        LLScriptEditor* script = dynamic_cast<LLScriptEditor*>(editor);
        const bool luau = script && script->getIsLuauLanguage();
        s["enabled"] = editor->getEnabled();
        s["read_only"] = editor->getReadOnly();
        s["luau"] = luau;
        s["line_base"] = luau ? 1 : 0;
        s["line_numbers"] = script != nullptr;
        s["word_wrap"] = editor->getWordWrap();
        s["max_length"] = editor->getMaxTextLength();
        s["pristine"] = editor->isPristine();
        s["spell"] = editor->getSpellCheck();
        s["embedded_allowed"] = editor->allowsEmbeddedItems();
        LLSD highlight = LLSD::emptyMap();
        highlight["word"] = wstring_to_utf8str(editor->*TextAccess::highlightWord());
        highlight["case_insensitive"] = editor->*TextAccess::highlightCaseInsensitive();
        s["highlight"] = highlight;
        LLSD font = LLSD::emptyMap();
        if (script)
        {
            font["name"] = gSavedSettings.getString("FSScriptingFontName");
            font["size"] = gSavedSettings.getString("FSScriptingFontSize");
        }
        else
        {
            font["name"] = gSavedSettings.getString("FSNotecardFontName");
            font["size"] = gSavedSettings.getString("FSNotecardFontSize");
        }
        s["font"] = font;
        return s;
    }


    struct ItemAccess : public LLMenuItemGL
    {
        static KEY LLMenuItemGL::* acceleratorKey() { return &ItemAccess::mAcceleratorKey; }
        static MASK LLMenuItemGL::* acceleratorMask() { return &ItemAccess::mAcceleratorMask; }
    };

    LLMenuBarGL* menuBarOf(LLFloater* floater)
    {
        LLScriptEdCore* core = coreOf(floater);
        return core ? core->findChild<LLMenuBarGL>("script_menu") : nullptr;
    }

    LLMenuGL* menuNamed(LLMenuBarGL* bar, const std::string& name)
    {
        for (LLMenuItemGL* item : *bar->getItems())
        {
            LLMenuItemBranchGL* branch = dynamic_cast<LLMenuItemBranchGL*>(item);
            if (branch && branch->getBranch() && (branch->getName() == name || branch->getBranch()->getName() == name))
            {
                return branch->getBranch();
            }
        }
        return nullptr;
    }

    LLSD menuOf(LLMenuBarGL* bar)
    {
        LLSD menus = LLSD::emptyArray();
        for (LLMenuItemGL* bar_item : *bar->getItems())
        {
            LLMenuItemBranchGL* branch = dynamic_cast<LLMenuItemBranchGL*>(bar_item);
            LLMenuGL* menu = branch ? branch->getBranch() : nullptr;
            if (!menu)
            {
                continue;
            }
            menu->buildDrawLabels();
            LLSD m = LLSD::emptyMap();
            m["menu"] = menu->getName();
            m["label"] = branch->getLabel();
            LLSD items = LLSD::emptyArray();
            for (LLMenuItemGL* item : *menu->getItems())
            {
                LLSD i = LLSD::emptyMap();
                i["name"] = item->getName();
                i["kind"] = dynamic_cast<LLMenuItemSeparatorGL*>(item) ? "separator" : "call";
                i["label"] = item->getLabel();
                KEY key = item->*ItemAccess::acceleratorKey();
                MASK mask = item->*ItemAccess::acceleratorMask();
                i["accel"] = key != KEY_NONE ? LLKeyboard::stringFromAccelerator(mask, key) : std::string();
                i["enabled"] = item->getEnabled();
                i["visible"] = item->getVisible();
                items.append(i);
            }
            m["items"] = items;
            menus.append(m);
        }
        return menus;
    }

    LLSD unportedOf(Window& w)
    {
        LLSD out = LLSD::emptyMap();
        const std::vector<Unported>* list = nullptr;
        if (w.kind == "notecard")               list = &kUnportedNotecard;
        else if (w.kind == "script_colors")     list = &kUnportedScriptColors;
        else if (!w.tool)                       list = &kUnportedScript;
        if (list)
        {
            for (const Unported& u : *list)
            {
                out[u.name] = u.why;
            }
        }
        return out;
    }


    bool editorIdOf(const LLView* view, std::string& id, std::string& editor)
    {
        for (Window& w : sWindows)
        {
            for (const Editor& e : w.editors)
            {
                if (view && e.view.get() == view)
                {
                    id = w.id;
                    editor = e.name;
                    return true;
                }
            }
        }
        return false;
    }

    LLSD stylesOf(LLTextBase* text)
    {
        LLSD runs = LLSD::emptyArray();
        const bool read_only = text->getReadOnly();
        LLSD last;
        for (const LLTextSegmentPtr& segment : text->*TextAccess::segments())
        {
            if (!segment || segment->getEnd() <= segment->getStart())
            {
                continue;
            }
            LLStyleConstSP style = segment->getStyle();
            const std::string color = style ? hexOf((read_only ? style->getReadOnlyColor() : style->getColor()).get())
                                            : std::string();
            const std::string link = style && style->isLink() ? style->getLinkHREF() : std::string();
            if (last.isArray() && last[1].asInteger() == segment->getStart() && last[2].asString() == color
                && last[3].asString() == link)
            {
                last[1] = segment->getEnd();
                continue;
            }
            if (last.isArray())
            {
                runs.append(last);
            }
            last = LLSD::emptyArray();
            last.append(segment->getStart());
            last.append(segment->getEnd());
            last.append(color);
            last.append(link);
        }
        if (last.isArray())
        {
            runs.append(last);
        }
        return runs;
    }

    void flushToolExtras(Window& w, LLFloater* floater, LLSD& state)
    {
        if (LLFloaterSearchReplace* search = dynamic_cast<LLFloaterSearchReplace*>(floater))
        {
            LLSD target = LLSD::emptyMap();
            std::string id, editor;
            if (editorIdOf(search->getEditor(), id, editor))
            {
                target["id"] = id;
                target["editor"] = editor;
            }
            const std::string sig = notation(target);
            if (sig != w.targetSig)
            {
                w.targetSig = sig;
                state["target"] = target;
            }
        }
        else if (w.kind == "script_debug_output")
        {
            if (LLTextBase* history = floater->findChild<LLTextBase>("Chat History Editor"))
            {
                LLSD styles = LLSD::emptyMap();
                styles["Chat History Editor"] = stylesOf(history);
                const std::string sig = notation(styles);
                if (sig != w.stylesSig)
                {
                    w.stylesSig = sig;
                    state["styles"] = styles;
                }
            }
        }
    }


    LLTabContainer* tabsOf(LLMultiFloater* host)
    {
        for (LLView* child : *host->getChildList())
        {
            if (LLTabContainer* tabs = dynamic_cast<LLTabContainer*>(child))
            {
                return tabs;
            }
        }
        return nullptr;
    }

    void flushHosts()
    {
        LLSD hosts = LLSD::emptyMap();
        for (Window& w : sWindows)
        {
            LLFloater* floater = w.get();
            LLMultiFloater* host = floater ? floater->getHost() : nullptr;
            if (!host || !isOpen(floater))
            {
                continue;
            }
            const std::string host_id = hostIdOf(host);
            if (hosts.has(host_id))
            {
                continue;
            }
            LLSD h = LLSD::emptyMap();
            h["title"] = host->getCurrentTitle();
            const bool debug = dynamic_cast<LLFloaterScriptDebug*>(host) != nullptr;
            h["kind"] = debug ? "script_debug" : "preview";
            h["xui"] = debug ? "floater_script_debug.xml" : "";
            LLSD tabs = LLSD::emptyArray();
            if (LLTabContainer* container = tabsOf(host))
            {
                for (S32 i = 0; i < container->getTabCount(); ++i)
                {
                    LLPanel* panel = container->getPanelByIndex(i);
                    for (Window& other : sWindows)
                    {
                        if (other.get() == panel)
                        {
                            tabs.append(other.id);
                        }
                    }
                }
            }
            h["tabs"] = tabs;
            hosts[host_id] = h;
        }
        for (auto it = sHostIds.begin(); it != sHostIds.end();)
        {
            it = it->first.get() ? std::next(it) : sHostIds.erase(it);
        }
        const std::string sig = notation(hosts);
        if (sig != sHostsSig)
        {
            sHostsSig = sig;
            LLSD m = LLSD::emptyMap();
            m["hosts"] = hosts;
            publishKind("hosts", m);
        }
    }


    bool isKnown(LLFloater* floater)
    {
        for (Window& w : sWindows)
        {
            if (w.get() == floater)
            {
                return true;
            }
        }
        return false;
    }

    void addWindow(LLFloater* floater, const std::string& kind, bool tool, const std::string& id)
    {
        sWindows.emplace_back();
        Window& w = sWindows.back();
        w.kind = kind;
        w.tool = tool;
        w.id = id;
        w.floater = floater->getHandle();
        w.mirror.setUniqueNames(true);
        Window* wp = &w;
        w.mirror.setSkip([wp](LLView* view)
        {
            return isEditorOf(*wp, view) || dynamic_cast<LLMenuBarGL*>(view) != nullptr;
        });
        w.mirror.setRoot(floater);
        bindEditors(w, floater);
    }

    void discover()
    {
        std::set<LLFloater*> seen;
        for (const char* name : { "preview_notecard", "preview_script", "preview_scriptedit" })
        {
            for (LLFloater* floater : LLFloaterReg::getFloaterList(name))
            {
                if (!floater || seen.count(floater))
                {
                    continue;
                }
                seen.insert(floater);
                if (isKnown(floater))
                {
                    continue;
                }
                std::string kind;
                if (dynamic_cast<LLPreviewNotecard*>(floater))      kind = "notecard";
                else if (dynamic_cast<LLLiveLSLEditor*>(floater))   kind = "live_script";
                else if (dynamic_cast<LLPreviewLSL*>(floater))      kind = "script";
                else continue;
                addWindow(floater, kind, false, floater->getInstanceName() + ":" + keyString(floater->getKey()));
            }
        }
        for (const char* name : { "search_replace", "script_colors", "script_debug_output", "script_recover" })
        {
            for (LLFloater* floater : LLFloaterReg::getFloaterList(name))
            {
                if (floater && !isKnown(floater))
                {
                    addWindow(floater, name, true, floater->getInstanceName() + ":" + keyString(floater->getKey()));
                }
            }
        }
        if (LLFloaterGotoLine* goto_line = LLFloaterGotoLine::getInstance())
        {
            if (!isKnown(goto_line))
            {
                addWindow(goto_line, "goto_line", true, "goto_line:");
            }
        }
    }

    void publishToolOpen(Window& w, LLFloater* floater)
    {
        LLSD m = LLSD::emptyMap();
        m["id"] = w.id;
        m["type"] = w.kind;
        m["xui"] = toolXui(w.kind);
        m["host"] = hostIdOf(floater->getHost());
        LLSD editors = LLSD::emptyArray();
        for (const Editor& e : w.editors)
        {
            editors.append(e.name);
        }
        m["editors"] = editors;
        publishKind("tool_open", m);
    }

    void publishOpen(Window& w, LLFloater* floater)
    {
        if (w.tool)
        {
            publishToolOpen(w, floater);
            return;
        }
        LLSD m = LLSD::emptyMap();
        m["id"] = w.id;
        m["type"] = w.kind;
        LLSD panel = LLSD::emptyMap();
        if (w.kind == "notecard")
        {
            m["xui"] = "floater_preview_notecard.xml";
        }
        else
        {
            m["xui"] = w.kind == "script" ? "floater_script_preview.xml" : "floater_live_lsleditor.xml";
            if (LLScriptEdCore* core = coreOf(floater))
            {
                panel[w.kind == "script" ? "script panel" : "script ed panel"] = core->getXMLFilename();
            }
        }
        m["panel"] = panel;
        const LLSD& key = floater->getKey();
        m["item_id"] = key.isMap() ? key["itemid"].asUUID() : key.asUUID();
        m["object_id"] = key.isMap() ? key["taskid"].asUUID() : LLUUID::null;
        m["host"] = hostIdOf(floater->getHost());
        m["cursor_format"] = LLTrans::getString("CursorPos");
        LLSD editors = LLSD::emptyArray();
        for (const Editor& e : w.editors)
        {
            editors.append(e.name);
        }
        m["editors"] = editors;
        publishKind("open", m);
    }

    void flushEditors(Window& w, LLSD& state_editors, bool due)
    {
        for (Editor& e : w.editors)
        {
            LLTextEditor* editor = e.get();
            if (!editor)
            {
                continue;
            }
            if (editor->isPristine() && (!e.pristineKnown || editor->getWText() != e.pristine))
            {
                e.pristine = editor->getWText();
                e.pristineKnown = true;
                LLSD m = LLSD::emptyMap();
                m["id"] = w.id;
                m["editor"] = e.name;
                m["text"] = wstring_to_utf8str(e.pristine);
                publishKind("pristine", m);
            }
            bool text_changed = false;
            if (!e.started || editor->getWText() != e.known)
            {
                publishText(w, e, editor);
                text_changed = true;
            }
            S32 cursor, sel_start, sel_end;
            readCursor(editor, cursor, sel_start, sel_end);
            if (!text_changed && e.cursor >= 0 && (cursor != e.cursor || sel_start != e.selStart || sel_end != e.selEnd))
            {
                S32 line = 0, col = 0;
                editor->getCurrentLineAndColumn(&line, &col, false);
                LLSD m = LLSD::emptyMap();
                m["id"] = w.id;
                m["editor"] = e.name;
                m["pos"] = cursor;
                m["line"] = line;
                m["col"] = col;
                m["sel_start"] = llmin(sel_start, sel_end);
                m["sel_end"] = llmax(sel_start, sel_end);
                publishKind("goto", m);
            }
            e.cursor = cursor;
            e.selStart = sel_start;
            e.selEnd = sel_end;
            if (!due)
            {
                continue;
            }
            if (LLScriptEditor* script = dynamic_cast<LLScriptEditor*>(editor))
            {
                flushKeywords(w, e, script);
            }
            if (LLViewerTextEditor* viewer = dynamic_cast<LLViewerTextEditor*>(editor))
            {
                LLSD items = viewer->cfEmbeddedItems();
                const std::string sig = notation(items);
                if (sig != e.embeddedSig)
                {
                    e.embeddedSig = sig;
                    LLSD m = LLSD::emptyMap();
                    m["id"] = w.id;
                    m["editor"] = e.name;
                    m["items"] = items;
                    publishKind("embedded", m);
                }
            }
            LLSD s = editorState(w, editor);
            const std::string sig = notation(s);
            if (sig != e.stateSig)
            {
                e.stateSig = sig;
                state_editors[e.name] = s;
            }
        }
    }

    void forgetPublished(Window& w)
    {
        w.published = false;
        w.title.clear();
        w.menuSig.clear();
        w.targetSig.clear();
        w.stylesSig.clear();
        w.mirror.invalidate();
        for (Editor& e : w.editors)
        {
            e.started = false;
            e.cursor = -1;
            e.stateSig.clear();
            e.keywordsSig.clear();
            e.embeddedSig.clear();
        }
    }

    void flushOne(Window& w)
    {
        LLFloater* floater = w.get();
        const bool open = isOpen(floater);
        if (!open)
        {
            if (w.visible)
            {
                w.visible = false;
                LLSD m = LLSD::emptyMap();
                m["id"] = w.id;
                publishKind(w.tool ? "tool_close" : "close", m);
            }
            return;
        }
        if (!w.visible)
        {
            w.visible = true;
            forgetPublished(w);
            publishOpen(w, floater);
        }

        LLView* focus = dynamic_cast<LLView*>(gFocusMgr.getKeyboardFocus());
        if (focus && (focus == floater || focus->hasAncestor(floater)))
        {
            gFocusMgr.setKeyboardFocus(nullptr);
        }

        LLSD state = LLSD::emptyMap();
        LLSD editors = LLSD::emptyMap();
        const bool widgets_due = !w.published || w.urgent || w.since.getElapsedTimeF32() >= kInterval;
        flushEditors(w, editors, widgets_due);
        if (editors.size() > 0)
        {
            state["editors"] = editors;
        }
        LLSD lists;
        if (widgets_due)
        {
            w.since.reset();
            w.urgent = false;
            const std::string title = floater->getCurrentTitle();
            if (!w.published || title != w.title)
            {
                w.title = title;
                state["title"] = title;
            }
            if (!w.published)
            {
                state["unported"] = unportedOf(w);
            }
            const std::string host = hostIdOf(floater->getHost());
            if (!w.published || host != w.host)
            {
                w.host = host;
                state["host"] = host;
            }
            LLSD widgets = w.mirror.changedWidgets();
            if (widgets.size() > 0)
            {
                state["widgets"] = widgets;
            }
            lists = w.mirror.changedLists();
            LLSD headers = LLSD::emptyMap();
            for (const auto& [name, entry] : llsd::inMap(lists))
            {
                if (entry.has("header"))
                {
                    headers[name] = entry["header"];
                }
            }
            if (headers.size() > 0)
            {
                state["lists"] = headers;
            }
            if (w.tool)
            {
                flushToolExtras(w, floater, state);
            }
            if (LLMenuBarGL* bar = menuBarOf(floater))
            {
                LLSD menu = menuOf(bar);
                const std::string sig = notation(menu);
                if (sig != w.menuSig)
                {
                    w.menuSig = sig;
                    state["menu"] = menu;
                }
            }
        }
        if (state.size() > 0)
        {
            state["id"] = w.id;
            publishKind("state", state);
        }
        if (lists.isMap())
        {
            for (const auto& [name, entry] : llsd::inMap(lists))
            {
                if (entry.has("rows"))
                {
                    LLSD rows = LLSD::emptyMap();
                    rows["id"] = w.id;
                    rows["list"] = name;
                    rows["rows"] = entry["rows"];
                    rows["selected"] = entry["selected"];
                    publishKind("list", rows);
                }
            }
        }
        w.published = true;
    }

    void flush()
    {
        if (!sOwns)
        {
            return;
        }
        discover();
        for (auto it = sWindows.begin(); it != sWindows.end();)
        {
            if (!it->get())
            {
                if (it->visible)
                {
                    LLSD m = LLSD::emptyMap();
                    m["id"] = it->id;
                    publishKind(it->tool ? "tool_close" : "close", m);
                }
                it = sWindows.erase(it);
                continue;
            }
            flushOne(*it);
            ++it;
        }
        flushHosts();
    }


    void onMenuClick(Window& w, const LLSD& in)
    {
        LLMenuBarGL* bar = menuBarOf(w.get());
        LLMenuGL* menu = bar ? menuNamed(bar, in["menu"].asString()) : nullptr;
        if (!menu)
        {
            return;
        }
        for (LLMenuItemGL* item : *menu->getItems())
        {
            if (item->getName() != in["item"].asString())
            {
                continue;
            }
            if (dynamic_cast<LLMenuItemBranchGL*>(item) || dynamic_cast<LLMenuItemSeparatorGL*>(item))
            {
                return;
            }
            item->buildDrawLabel();
            if (!item->getVisible() || !item->getEnabled())
            {
                return;
            }
            LLMenuHolderGL::setActivatedItem(item);
            item->onCommit();
            make_ui_sound("UISndClickRelease");
            return;
        }
    }

    LLSD misspelled(const LLWString& wstrText, S32 offset)
    {
        LLSD ranges = LLSD::emptyArray();
        if (!LLSpellChecker::getUseSpellCheck())
        {
            return ranges;
        }
        U32 seg_end = static_cast<U32>(wstrText.length());
        // Find the start of the first word
        U32 word_start = 0, word_end = -1;
        U32 text_length = static_cast<U32>(wstrText.length());
        while ( (word_start < text_length) && (!LLStringOps::isAlpha(wstrText[word_start])) )
        {
            word_start++;
        }

        // Iterate over all words in the text block and check them one by one
        while (word_start < seg_end)
        {
            // Find the end of the current word (special case handling for "'" when it's used as a contraction)
            word_end = word_start + 1;
            while ( (word_end < seg_end) &&
                    ((LLWStringUtil::isPartOfWord(wstrText[word_end])) ||
                        ((L'\'' == wstrText[word_end]) && (word_end + 1 < seg_end) &&
                        (LLStringOps::isAlnum(wstrText[word_end - 1])) && (LLStringOps::isAlnum(wstrText[word_end + 1])))) )
            {
                word_end++;
            }
            if (word_end > seg_end)
            {
                break;
            }

            if (word_start < text_length && word_end <= text_length && word_end > word_start)
            {
                std::string word = wstring_to_utf8str(wstrText.substr(word_start, word_end - word_start));

                // Don't process words shorter than 3 characters
                if ( (word.length() >= 3) && (!LLSpellChecker::instance().checkSpelling(word)) )
                {
                    LLSD range = LLSD::emptyArray();
                    range.append((S32)word_start + offset);
                    range.append((S32)word_end + offset);
                    ranges.append(range);
                }
            }

            // Find the start of the next word
            word_start = word_end + 1;
            while ( (word_start < seg_end) && (!LLWStringUtil::isPartOfWord(wstrText[word_start])) )
            {
                word_start++;
            }
        }
        return ranges;
    }

    void publishSpellChanged()
    {
        LLSD m = LLSD::emptyMap();
        m["enabled"] = LLSpellChecker::getUseSpellCheck();
        publishKind("spell_changed", m);
    }

    void onAction(const LLSD& in)
    {
        const std::string action = in["action"].asString();
        if (action == "own")
        {
            sOwns = in["owns"].asBoolean();
            for (Window& w : sWindows)
            {
                w.visible = false;
                forgetPublished(w);
            }
            sHostsSig.clear();
            sSyntaxSent.clear();
            return;
        }
        if (!sOwns)
        {
            return;
        }
        if (action == "spell_suggest")
        {
            std::vector<std::string> suggestions;
            LLSpellChecker::instance().getSuggestions(in["word"].asString(), suggestions);
            LLSD list = LLSD::emptyArray();
            for (const std::string& s : suggestions)
            {
                list.append(s);
            }
            LLSD m = LLSD::emptyMap();
            m["req"] = in["req"];
            m["word"] = in["word"];
            m["suggestions"] = list;
            publishKind("spell_suggestions", m);
            return;
        }
        if (action == "spell_add")
        {
            LLSpellChecker::instance().addToCustomDictionary(in["word"].asString());
            publishSpellChanged();
            return;
        }
        if (action == "spell_ignore")
        {
            LLSpellChecker::instance().addToIgnoreList(in["word"].asString());
            publishSpellChanged();
            return;
        }
        if (action == "load_preview" || action == "host_close")
        {
            LLMultiFloater* host = hostById(in["host"].asString());
            if (!host)
            {
                return;
            }
            if (action == "host_close")
            {
                LLFloater::onClickClose(host);
                return;
            }
            Window* w = windowById(in["id"].asString());
            if (w && w->get())
            {
                host->selectFloater(w->get());
                w->urgent = true;
            }
            return;
        }

        Window* w = windowById(in["id"].asString());
        LLFloater* floater = w ? w->get() : nullptr;
        if (!floater)
        {
            return;
        }
        w->urgent = true;
        if (in.has("current_editor"))
        {
            if (LLScriptEdCore* core = coreOf(floater))
            {
                core->setCurrentEditorFromRenderer(in["current_editor"].asString() == "preprocessed");
            }
        }
        if (action == "close")
        {
            LLFloater::onClickClose(floater);
        }
        else if (action == "save_changes")
        {
            const S32 option = in["option"].asInteger();
            LLSD form = LLSD::emptyArray();
            for (S32 i = 0; i < 3; ++i)
            {
                LLSD button = LLSD::emptyMap();
                button["type"] = "button";
                button["name"] = llformat("option%d", i);
                button["index"] = i;
                form.append(button);
            }
            LLSD notification = LLSD::emptyMap();
            notification["form"] = form;
            LLSD response = LLSD::emptyMap();
            response[llformat("option%d", option)] = true;
            if (LLScriptEdCore* core = coreOf(floater))
            {
                core->handleSaveChangesDialog(notification, response);
            }
            else if (LLPreviewNotecard* notecard = dynamic_cast<LLPreviewNotecard*>(floater))
            {
                (notecard->*NotecardAccess::saveChangesDialog())(notification, response);
            }
            else if (option != 2)
            {
                floater->closeFloater();
            }
        }
        else if (action == "tear_off")
        {
            if (floater->getHost())
            {
                LLFloater::onClickTearOff(floater);
            }
        }
        else if (action == "text")
        {
            if (Editor* e = w->editor(in["editor"].asString()))
            {
                applyText(*w, *e, utf8str_to_wstring(in["text"].asString()));
            }
        }
        else if (action == "caret")
        {
            Editor* e = w->editor(in["editor"].asString());
            LLTextEditor* editor = e ? e->get() : nullptr;
            if (!editor)
            {
                return;
            }
            const S32 length = editor->getLength();
            const S32 pos = llclamp((S32)in["pos"].asInteger(), 0, length);
            editor->deselect();
            if (in.has("sel_start") && in.has("sel_end") && in["sel_start"].asInteger() != in["sel_end"].asInteger())
            {
                const S32 start = llclamp((S32)in["sel_start"].asInteger(), 0, length);
                const S32 end = llclamp((S32)in["sel_end"].asInteger(), 0, length);
                if (pos == start)
                {
                    editor->selectByCursorPosition(end, start);
                }
                else
                {
                    editor->selectByCursorPosition(start, end);
                }
            }
            else
            {
                editor->setCursorPos(pos);
            }
            readCursor(editor, e->cursor, e->selStart, e->selEnd);
        }
        else if (action == "menu_click")
        {
            onMenuClick(*w, in);
        }
        else if (action == "embedded_open" || action == "embedded_copy" || action == "embedded_drag")
        {
            Editor* e = w->editor(in["editor"].asString());
            LLViewerTextEditor* editor = e ? dynamic_cast<LLViewerTextEditor*>(e->get()) : nullptr;
            if (!editor)
            {
                return;
            }
            const S32 pos = in["pos"].asInteger();
            if (action == "embedded_open")
            {
                editor->cfOpenEmbeddedItemAtPos(pos, in["menu"].asBoolean());
            }
            else if (action == "embedded_copy")
            {
                editor->cfCopyEmbeddedItemAtPos(pos);
            }
            else
            {
                editor->cfBeginDragAtPos(pos);
            }
        }
        else if (action == "editor_shown")
        {
        }
        else if (action == "spell_check")
        {
            LLSD m = LLSD::emptyMap();
            m["id"] = w->id;
            m["editor"] = in["editor"];
            m["req"] = in["req"];
            m["start"] = in["start"];
            m["ranges"] = misspelled(utf8str_to_wstring(in["text"].asString()), in["start"].asInteger());
            publishKind("spell", m);
        }
        else if (!w->mirror.handleAction(in))
        {
            LL_WARNS("UIModel") << CHANNEL << ": unknown action " << action << LL_ENDL;
        }
    }

    LLView* resolveDrop(const LLSD& target, S32& x, S32& y)
    {
        Window* w = sOwns ? windowById(target["id"].asString()) : nullptr;
        LLFloater* floater = w ? w->get() : nullptr;
        if (!floater || !isOpen(floater))
        {
            return nullptr;
        }
        const std::string name = target["name"].asString();
        if (Editor* e = w->editor(name))
        {
            LLTextEditor* editor = e->get();
            if (editor && target.has("pos"))
            {
                const S32 pos = llclamp((S32)target["pos"].asInteger(), 0, editor->getLength());
                if (LLScrollContainer* scroller = editor->getScrollContainer())
                {
                    scroller->scrollToShowRect(editor->getDocRectFromDocIndex(pos));
                }
                LLRect rect = editor->getLocalRectFromDocIndex(pos);
                x = rect.mLeft;
                y = (rect.mTop + rect.mBottom) / 2;
            }
            return editor;
        }
        return w->mirror.find(name);
    }
}

void init()
{
    static bool sDone = false;
    if (sDone)
    {
        return;
    }
    sDone = true;
    cf::uimodel::registerHandler(CHANNEL, &onAction);
    cf::uimodel::registerFlush(&flush);
    cf::dnd::registerPointResolver(CHANNEL, &resolveDrop);
    LLSpellChecker::setSettingsChangeCallback([]()
    {
        if (sOwns)
        {
            publishSpellChanged();
        }
    });
}

bool rendererOwns()
{
    return sOwns;
}

void logout()
{
    sWindows.clear();
    sHostIds.clear();
    sHostsSig.clear();
    sSyntaxSent.clear();
    if (sOwns)
    {
        publishKind("reset", LLSD::emptyMap());
    }
}

void test(const LLSD& in)
{
    const std::string what = in["what"].asString();
    if (what == "show")
    {
        LLFloaterReg::showInstance(in["name"].asString(), in["key"], false);
        return;
    }
    if (what == "goto_line")
    {
        LLScriptEdCore* core = nullptr;
        for (Window& w : sWindows)
        {
            if ((core = coreOf(w.get())) != nullptr)
            {
                break;
            }
        }
        LLFloaterGotoLine::show(core);
        return;
    }
    if (what == "script_debug_line")
    {
        LLChat chat(in["text"].asString());
        chat.mFromName = in["from"].asString();
        chat.mFromID = in["from_id"].asUUID();
        chat.mSourceType = CHAT_SOURCE_OBJECT;
        chat.mChatType = in["owner"].asBoolean() ? CHAT_TYPE_OWNER : CHAT_TYPE_DEBUG_MSG;
        LLFloaterScriptDebug::addScriptLine(chat);
        LLFloaterScriptDebug::show(LLUUID::null);
        return;
    }
    if (what == "preprocess")
    {
        LLPointer<LLInventoryItem> item = new LLInventoryItem();
        item->rename(in.has("name") ? in["name"].asString() : std::string("cftest script"));
        LLScriptQueueData* data = new LLScriptQueueData(LLUUID::null, LLUUID::null, LLUUID::null, item);
        FSLSLPreprocessor* proc = new FSLSLPreprocessor();
        proc->preprocess_script(LLUUID::null, data, LLAssetType::AT_LSL_TEXT, in["text"].asString());
        return;
    }
    if (what == "help")
    {
        LLUI::getInstance()->mHelpImpl->showTopic(in["topic"].asString());
        return;
    }
    if (what == "compile_failed")
    {
        Window* w = windowById(in["id"].asString());
        if (LLPreviewLSL* script = w ? dynamic_cast<LLPreviewLSL*>(w->get()) : nullptr)
        {
            script->callbackLSLCompileFailed(in["errors"]);
        }
        else if (LLLiveLSLEditor* live = w ? dynamic_cast<LLLiveLSLEditor*>(w->get()) : nullptr)
        {
            live->callbackLSLCompileFailed(in["errors"]);
        }
        return;
    }
    for (Window& w : sWindows)
    {
        LLSD out = LLSD::emptyMap();
        out["id"] = w.id;
        out["kind"] = w.kind;
        out["visible"] = w.visible;
        out["floater"] = w.get() != nullptr;
        for (Editor& e : w.editors)
        {
            LLTextEditor* editor = e.get();
            LLSD es = LLSD::emptyMap();
            es["rev"] = e.rev;
            es["chars"] = editor ? editor->getLength() : -1;
            es["pristine"] = editor ? editor->isPristine() : false;
            es["can_undo"] = editor ? editor->canUndo() : false;
            es["cursor"] = editor ? editor->getCursorPos() : -1;
            out["editors"][e.name] = es;
        }
        if (LLScriptEdCore* core = coreOf(w.get()))
        {
            out["has_changed"] = core->hasChanged();
        }
        LL_INFOS("PreviewTest") << notation(out) << LL_ENDL;
    }
}
}
}
