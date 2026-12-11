/**
 * @file fschathistory.cpp
 * @brief LLTextEditor base class
 *
 * $LicenseInfo:firstyear=2001&license=viewerlgpl$
 * Second Life Viewer Source Code
 * Copyright (C) 2010, Linden Research, Inc.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation;
 * version 2.1 of the License only.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General PublicatarActions::pay(getAvat
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 *
 * Linden Research, Inc., 945 Battery Street, San Francisco, CA  94111  USA
 * $/LicenseInfo$
 */

// Original file: LLChatHistory.cpp

#include "llviewerprecompiledheaders.h"

#include "fschathistory.h"
#include "llmutelist.h"            // libcrystalfrost: upstream reaches these through the cut headers
#include "llviewerobject.h"
#include "llviewerobjectlist.h"

#include "llavatarnamecache.h"
#include "llinstantmessage.h"

// CF-CUT(UI): #include "llimview.h" (the chat history header, see CF-PORT-NEXT(CHAT-HEADERS))
#include "llcommandhandler.h"
#include "llpanel.h"
#include "lluictrlfactory.h"
#include "llscrollcontainer.h"
#include "llagent.h"
#include "llagentdata.h"
// CF-CUT(UI): #include "llavataractions.h" (the chat history header, see CF-PORT-NEXT(CHAT-HEADERS))
// CF-CUT(UI): #include "llavatariconctrl.h" (the chat history header, see CF-PORT-NEXT(CHAT-HEADERS))
#include "llcallingcard.h" //for LLAvatarTracker
// CF-CUT(UI): #include "llgroupactions.h" // <FS:PP> Ban from all groups (the chat history header, see CF-PORT-NEXT(CHAT-HEADERS))
// CF-CUT(UI): #include "llgroupmgr.h" (the chat history header, see CF-PORT-NEXT(CHAT-HEADERS))
// CF-CUT(UI): #include "llspeakers.h" //for LLIMSpeakerMgr (the chat history header, see CF-PORT-NEXT(CHAT-HEADERS))
#include "lltrans.h"
#include "llfloaterreg.h"
// CF-CUT(UI): #include "llfloaterreporter.h" (the chat history header, see CF-PORT-NEXT(CHAT-HEADERS))
#include "llslurl.h"
#include "lllayoutstack.h"
#include "llnotifications.h"
#include "llnotificationsutil.h"
// CF-CUT(UI): #include "lltoastnotifypanel.h" (the chat history header, see CF-PORT-NEXT(CHAT-HEADERS))
#include "llviewerregion.h"
#include "llworld.h"
#include "llstring.h"
#include "llurlaction.h"
#include "llviewercontrol.h"
#include "llviewermenu.h"

#if LL_SDL2
#include "llwindow.h"
#include "llweb.h"                 // libcrystalfrost: LLWeb::escapeURL (LLObjectIMHandler)
#endif

#include "fscommon.h"
#include "llchatentry.h"
#include "llfocusmgr.h"
#include "llkeyboard.h"
// CF-CUT(UI): #include "llpanelblockedlist.h" (the chat history header, see CF-PORT-NEXT(CHAT-HEADERS))
#include "rlvactions.h"
#include "rlvhandler.h"

static LLDefaultChildRegistry::Register<FSChatHistory> r("fs_chat_history");

const static std::string NEW_LINE(rawstr_to_utf8("\n"));

const static std::string SLURL_APP_AGENT = "secondlife:///app/agent/";
const static std::string SLURL_ABOUT = "/about";

// support for secondlife:///app/objectim/{UUID}/ SLapps
class LLObjectIMHandler : public LLCommandHandler
{
public:
    // requests will be throttled from a non-trusted browser
    LLObjectIMHandler() : LLCommandHandler("objectim", UNTRUSTED_THROTTLE) {}

    bool handle(const LLSD& params, const LLSD& query_map, const std::string& grid, LLMediaCtrl* web)
    {
        if (params.size() < 1)
        {
            return false;
        }

        LLUUID object_id;
        if (!object_id.set(params[0], false))
        {
            return false;
        }

        LLSD payload;
        payload["object_id"] = object_id;
        payload["owner_id"] = query_map["owner"];
// [RLVa:KB] - Checked: 2010-11-02 (RLVa-1.2.2a) | Modified: RLVa-1.2.2a
        if (query_map.has("rlv_shownames"))
            payload["rlv_shownames"] = query_map["rlv_shownames"];
// [/RLVa:KB]
        payload["name"] = query_map["name"];
        payload["slurl"] = LLWeb::escapeURL(query_map["slurl"]);
        payload["group_owned"] = query_map["groupowned"];
        // libcrystalfrost: CF-PORT-NEXT(INSPECTORS): "inspect_remote_object" is not registered, so this shows nothing yet
        LLFloaterReg::showInstance("inspect_remote_object", payload);
        return true;
    }
};
LLObjectIMHandler gObjectIMHandler;

// CF-PORT-NEXT(CHAT-HEADERS): class FSChatHistoryHeader (the v2-style message header panel, panel_chat_header.xml, with
//             its avatar/object/group context menus). Only used with PlainTextChatHistory off; Firestorm's default
//             is plain text. Needs the avatar and group actions, the IM model and the speaker managers.

FSChatHistory::FSChatHistory(const FSChatHistory::Params& p)
:   LLTextEditor(p),    // <FS:Zi> FIRE-8600: TAB out of chat history
    mMessageHeaderFilename(p.message_header),
    mMessageSeparatorFilename(p.message_separator),
    mLeftTextPad(p.left_text_pad),
    mRightTextPad(p.right_text_pad),
    mLeftWidgetPad(p.left_widget_pad),
    mRightWidgetPad(p.right_widget_pad),
    mTopSeparatorPad(p.top_separator_pad),
    mBottomSeparatorPad(p.bottom_separator_pad),
    mTopHeaderPad(p.top_header_pad),
    mBottomHeaderPad(p.bottom_header_pad),
    mChatInputLine(NULL),   // <FS_Zi> FIRE-8602: Typing in chat history focuses chat input line
    mIsLastMessageFromLog(false),
    mScrollToBottom(false),
    mUnreadChatSources(0)
{
    mLineSpacingPixels = llclamp(gSavedSettings.getS32("FSFontChatLineSpacingPixels"), 0, 36);
    mTextVAlign = LLFontGL::VAlign::VCENTER;
    mUseColor = true;

    setIsObjectBlockedCallback(boost::bind(&LLMuteList::isMuted, LLMuteList::getInstance(), _1, _2, 0));
    setIsObjectReachableCallback([](const LLUUID& obj_id)
        {
            LLViewerObject* object = gObjectList.findObject(obj_id);
            return object && object->isReachable();
        });
}

LLSD FSChatHistory::getValue() const
{
    return LLSD(getText());
}

FSChatHistory::~FSChatHistory()
{
    this->clear();
}

void FSChatHistory::updateChatInputLine()
{
    if(!mChatInputLine)
    {
        // get our focus root
        LLUICtrl* focusRoot=findRootMostFocusRoot();
        if(focusRoot)
        {
            // focus on the next item that is a text input control
            focusRoot->focusNextItem(true);
            // remember the control's pointer if it really is a LLLineEditor
            mChatInputLine = dynamic_cast<LLChatEntry*>(gFocusMgr.getKeyboardFocus());
        }
    }
}

#if LL_SDL2
void FSChatHistory::setFocus(bool b)
{
    LLTextEditor::setFocus(b);

    // IME - Don't do anything here if IME is disabled
    if (!gSavedSettings.getBOOL("SDL2IMEEnabled"))
    {
        return;
    }

    // IME - International input compositing, i.e. for Japanese / Chinese text input
    updateChatInputLine();

    if (b && mChatInputLine)
    {
        // Make sure the IME is in the right place, on top of the input line
        LLRect screen_pos = mChatInputLine->calcScreenRect();
        LLCoordGL ime_pos(screen_pos.mLeft, screen_pos.mBottom + gSavedSettings.getS32("SDL2IMEChatHistoryVerticalOffset"));

        // shift by a few pixels so the IME doesn't pop to the left side when the input
        // field is very close to the left edge
        ime_pos.mX = (S32) (ime_pos.mX * LLUI::getScaleFactor().mV[VX]) + 5;
        ime_pos.mY = (S32) (ime_pos.mY * LLUI::getScaleFactor().mV[VY]);

        getWindow()->setLanguageTextInput(ime_pos);
    }

    // this floater is not an LLPreeditor but we are only interested in the pointer anyway
    // so hopefully we will get away with this
    getWindow()->allowLanguageTextInput((LLPreeditor*) this, true);
}
#endif

void FSChatHistory::initFromParams(const FSChatHistory::Params& p)
{
    // initialize the LLTextEditor base class first ... -Zi
    LLTextEditor::initFromParams(p);
    /// then set up these properties, because otherwise they would get lost when we
    /// do this in the constructor only -Zi
    setEnabled(false);
    setReadOnly(true);
    setShowContextMenu(true);
}

// virtual
void FSChatHistory::insertMentionAtCursor(const std::string& str)
{
    updateChatInputLine();
    if (mChatInputLine)
    {
        mChatInputLine->insertMentionAtCursor(str);
        mChatInputLine->setFocus(true);
    }
}

LLView* FSChatHistory::getSeparator()
{
    LLPanel* separator = LLUICtrlFactory::getInstance()->createFromFile<LLPanel>(mMessageSeparatorFilename, NULL, LLPanel::child_registry_t::instance());
    return separator;
}

LLView* FSChatHistory::getHeader(const LLChat& chat,const LLStyle::Params& style_params, const LLSD& args)
{
    // CF-PORT-NEXT(CHAT-HEADERS): FSChatHistoryHeader::createInstance(mMessageHeaderFilename), setup(chat, style_params, args)
    //             and setInsertMentionCallback(); appendMessage() warns and skips the message without a header.
    return NULL;
}

void FSChatHistory::clear()
{
    mLastFromName.clear();
    // workaround: Setting the text to an empty line before clear() gets rid of
    // the scrollbar, if present, which otherwise would get stuck until the next
    // line was appended. -Zi
    setText(std::string(" \n"));    // <FS:Zi> FIRE-8600: TAB out of chat history
    mLastFromID = LLUUID::null;
}

enum e_moderation_options
{
    NORMAL = 0,
    BOLD = 1,
    ITALIC = 2,
    BOLD_ITALIC = 3,
    UNDERLINE = 4,
    BOLD_UNDERLINE = 5,
    ITALIC_UNDERLINE = 6,
    BOLD_ITALIC_UNDERLINE = 7
};

std::string applyModeratorStyle(U32 moderator_style)
{
    std::string style;
    switch (moderator_style)
    {
        case BOLD:
            style = "BOLD";
            break;
        case ITALIC:
            style = "ITALIC";
            break;
        case BOLD_ITALIC:
            style = "BOLDITALIC";
            break;
        case UNDERLINE:
            style = "UNDERLINE";
            break;
        case BOLD_UNDERLINE:
            style = "BOLDUNDERLINE";
            break;
        case ITALIC_UNDERLINE:
            style = "ITALICUNDERLINE";
            break;
        case BOLD_ITALIC_UNDERLINE:
            style = "BOLDITALICUNDERLINE";
            break;
        case NORMAL:
        default:
            style = "NORMAL";
            break;
    }
    return style;
}

static LLTrace::BlockTimerStatHandle FTM_APPEND_MESSAGE("Append Chat Message");

void FSChatHistory::appendMessage(const LLChat& chat, const LLSD &args, const LLStyle::Params& input_append_params)
{
    LL_RECORD_BLOCK_TIME(FTM_APPEND_MESSAGE);
    // Ansa: FIRE-12754: Hack around a weird issue where the doc size magically increases by 1px
    //       during draw if the doc exceeds the visible space and the scrollbar is getting visible.
    mScrollToBottom = (mScroller->isAtBottom() || mScroller->getScrollbar(LLScrollContainer::VERTICAL)->getDocPosMax() <= 1);

    bool use_plain_text_chat_history = args["use_plain_text_chat_history"].asBoolean();
    bool square_brackets = false; // square brackets necessary for a system messages
    bool is_p2p = args.has("is_p2p") && args["is_p2p"].asBoolean();
    bool is_conversation_log = args.has("conversation_log") && args["conversation_log"].asBoolean();    // <FS:CR> Don't dim chat in conversation log
    bool is_local = args.has("is_local") && args["is_local"].asBoolean();

    bool from_me = chat.mFromID == gAgent.getID();
    setPlainText(use_plain_text_chat_history);

    if (!scrolledToEnd() && !from_me && !chat.mFromName.empty())
    {
        mUnreadChatSources++;
        if (!mUnreadMessagesUpdateSignal.empty())
        {
            mUnreadMessagesUpdateSignal(mUnreadChatSources);
        }
    }

    F32 alpha = 1.f;
    LLUIColor txt_color = LLUIColorTable::instance().getColor("White");
    LLUIColor name_color = LLUIColorTable::instance().getColor("ChatNameColor");
    LLViewerChat::getChatColor(chat, txt_color, alpha, LLSD().with("is_local", is_local));
    LLFontGL* fontp = LLViewerChat::getChatFont();
    std::string font_name = LLFontGL::nameFromFont(fontp);
    std::string font_size = LLFontGL::sizeFromFont(fontp);

    LLStyle::Params body_message_params;
    body_message_params.color(txt_color);
    body_message_params.readonly_color(txt_color);
    body_message_params.alpha(alpha);
    body_message_params.font.name(font_name);
    body_message_params.font.size(font_size);
    body_message_params.font.style(input_append_params.font.style);

    LLStyle::Params name_params(body_message_params);
    name_params.color(name_color);
    name_params.readonly_color(name_color);
    std::string name_font_style_postfix = use_plain_text_chat_history ? "UNDERLINE" : "";
    name_params.font.style = name_font_style_postfix; // This will be used when hovering the name (LLTextBase::appendAndHighlightTextImpl() will filter it out)
    std::string delimiter_style = "NORMAL";

    // FS:LO FIRE-2899 - Faded text for IMs in nearby chat
    F32 FSIMChatHistoryFade = gSavedSettings.getF32("FSIMChatHistoryFade");

    if (FSIMChatHistoryFade > 1.0f)
    {
        FSIMChatHistoryFade = 1.0f;
        gSavedSettings.setF32("FSIMChatHistoryFade",FSIMChatHistoryFade);
    }
    // FS:LO FIRE-2899 - Faded text for IMs in nearby chat

    //IRC styled /me messages.
    bool irc_me = FSCommon::is_irc_me_prefix(chat.mText);

    // Delimiter after a name in header copy/past and in plain text mode
    std::string delimiter = ": ";
    std::string shout = LLTrans::getString("shout");
    std::string whisper = LLTrans::getString("whisper");
    if (chat.mChatType == CHAT_TYPE_SHOUT ||
        chat.mChatType == CHAT_TYPE_WHISPER ||
        // FS:TS FIRE-6049: No : in radar chat header
        chat.mChatType == CHAT_TYPE_RADAR ||
        // FS:TS FIRE-6049: No : in radar chat header
        chat.mText.compare(0, shout.length(), shout) == 0 ||
        chat.mText.compare(0, whisper.length(), whisper) == 0)
    {
        delimiter = " ";
    }

    // Don't add any delimiter after name in irc styled messages
    if (irc_me || chat.mChatStyle == CHAT_STYLE_IRC)
    {
        delimiter = LLStringUtil::null;

        // italics for emotes -Zi
        if (gSavedSettings.getBOOL("EmotesUseItalic"))
        {
            body_message_params.font.style = "ITALIC";
            name_params.font.style = "ITALIC" + name_font_style_postfix;
        }
    }

    if (chat.mChatType == CHAT_TYPE_WHISPER && gSavedSettings.getBOOL("FSEmphasizeShoutWhisper"))
    {
        body_message_params.font.style = "ITALIC";
        name_params.font.style = "ITALIC" + name_font_style_postfix;
        delimiter_style = "ITALIC";
    }
    else if(chat.mChatType == CHAT_TYPE_SHOUT && gSavedSettings.getBOOL("FSEmphasizeShoutWhisper"))
    {
        body_message_params.font.style = "BOLD";
        name_params.font.style = "BOLD" + name_font_style_postfix;
        delimiter_style = "BOLD";
    }

    bool message_from_log = (chat.mChatStyle == CHAT_STYLE_HISTORY || chat.mChatStyle == CHAT_STYLE_SERVER_HISTORY);
    bool teleport_separator = chat.mSourceType == CHAT_SOURCE_TELEPORT;
    // We graying out chat history by graying out messages that contains full date in a time string
    if (message_from_log && !is_conversation_log)
    {
        if (chat.mChatStyle == CHAT_STYLE_HISTORY)
        {
            txt_color = LLUIColorTable::instance().getColor("ChatHistoryMessageFromLog");
        }
        else if (chat.mChatStyle == CHAT_STYLE_SERVER_HISTORY)
        {
            txt_color = LLUIColorTable::instance().getColor("ChatHistoryMessageFromServerLog");
        }
        body_message_params.color(txt_color);
        body_message_params.readonly_color(txt_color);
        name_params.color(txt_color);
        name_params.readonly_color(txt_color);
    }

    //<FS:HG> FS-1734 seperate name and text styles for moderator
    bool moderator_style_active = false;
    U32 moderator_name_style_value = gSavedSettings.getU32("FSModNameStyle");
    U32 moderator_body_style_value = gSavedSettings.getU32("FSModTextStyle");
    std::string moderator_name_style = applyModeratorStyle(moderator_name_style_value);
    std::string moderator_body_style = applyModeratorStyle(moderator_body_style_value);
    std::string moderator_timestamp_style = moderator_name_style;

    if (chat.mChatStyle == CHAT_STYLE_MODERATOR)
    {
        moderator_style_active = true;

        delimiter_style = moderator_name_style;
        if (moderator_name_style_value < UNDERLINE)
        {
            // Need to add "UNDERLINE" here because we want to underline the name on hover
            moderator_name_style += name_font_style_postfix;
        }
        else
        {
            // Always contains underline - don't show it on hover only
            name_params.can_underline_on_hover = false;
        }
        name_params.font.style(moderator_name_style);
        body_message_params.font.style(moderator_body_style);

        if ( irc_me && gSavedSettings.getBOOL("EmotesUseItalic") )
        {
            if ( (ITALIC & moderator_name_style_value) != ITALIC )//HG: if ITALIC isn't one of the styles... add it
            {
                moderator_name_style += "ITALIC";
                moderator_timestamp_style += "ITALIC";
                name_params.font.style(moderator_name_style);
            }
            if ( (ITALIC & moderator_body_style_value) != ITALIC )
            {
                moderator_body_style += "ITALIC";
                body_message_params.font.style(moderator_body_style);
            }
            body_message_params.font.style(moderator_body_style);
        }
    }
    //</FS:HG> FS-1734 seperate name and text styles for moderator

    bool prependNewLineState = getText().size() != 0;

    // compact mode: show a timestamp and name
    if (use_plain_text_chat_history)
    {
        square_brackets = (chat.mSourceType == CHAT_SOURCE_SYSTEM && chat.mChatType != CHAT_TYPE_RADAR && gSavedSettings.getBOOL("FSIMSystemMessageBrackets"));

        LLStyle::Params timestamp_style(body_message_params);

        // out of the timestamp
        if (args["show_time"].asBoolean() && !teleport_separator)
        {
            LLUIColor timestamp_color = LLUIColorTable::instance().getColor("ChatTimestampColor");
            timestamp_style.color(timestamp_color);
            timestamp_style.readonly_color(timestamp_color);
            LLFontDescriptor fdesc(body_message_params.font.name(), body_message_params.font.size(), moderator_style_active ? LLFontGL::getStyleFromString(moderator_timestamp_style) : LLFontGL::getStyleFromString(body_message_params.font.style()), true);
            timestamp_style.font(LLFontGL::getFont(fdesc));

            if (message_from_log && !is_conversation_log)
            {
                timestamp_style.color.alpha = FSIMChatHistoryFade;
                timestamp_style.readonly_color.alpha = FSIMChatHistoryFade;
            }

            appendText("[" + chat.mTimeStr + "] ", prependNewLineState, timestamp_style);
            prependNewLineState = false;
        }

        // out the opening square bracket (if need)
        if (square_brackets)
        {
            appendText("[", prependNewLineState, body_message_params);
            prependNewLineState = false;
        }

        // names showing
        if ( (!is_p2p || args["show_names_for_p2p_conv"].asBoolean()) &&
            utf8str_trim(chat.mFromName).size() != 0)
        {
            // Don't hotlink any messages from the system (e.g. "Second Life:"), so just add those in plain text.
            if ( chat.mSourceType == CHAT_SOURCE_OBJECT && chat.mFromID.notNull())
            {
// [RLVa:KB] - Checked: 2010-04-22 (RLVa-1.2.0f) | Added: RLVa-1.2.0f
                // NOTE-RLVa: we don't need to do any @shownames or @showloc filtering here because we'll already have an existing URL
                std::string url = chat.mURL;
                RLV_ASSERT( (url.empty()) || (std::string::npos != url.find("objectim")) );
                if ( (url.empty()) || (std::string::npos == url.find("objectim")) )
                {
// [/RLVa:KB]
                    // for object IMs, create a secondlife:///app/objectim SLapp
                    /*std::string*/ url = LLViewerChat::getSenderSLURL(chat, args);
// [RLVa:KB] - Checked: 2010-04-22 (RLVa-1.2.0f) | Added: RLVa-1.2.0f
                }
// [/RLVa:KB]

                // set the link for the object name to be the objectim SLapp
                // (don't let object names with hyperlinks override our objectim Url)
                LLStyle::Params link_params(body_message_params);
                link_params.color.control = "ChatNameObjectColor";
                LLUIColor link_color = LLUIColorTable::instance().getColor("ChatNameObjectColor");
                link_params.color = link_color;
                link_params.readonly_color = link_color;
                if (message_from_log && !is_conversation_log)
                {
                    link_params.color.alpha = FSIMChatHistoryFade;
                    link_params.readonly_color.alpha = FSIMChatHistoryFade;
                }
                link_params.is_link = true;
                link_params.link_href = url;

                appendText(chat.mFromName + delimiter, prependNewLineState, link_params);   // <FS:Zi> FIRE-8600: TAB out of chat history
                prependNewLineState = false;
            }
//          else if (chat.mFromName != SYSTEM_FROM && chat.mFromID.notNull() && !message_from_log && chat.mSourceType != CHAT_SOURCE_REGION)
// [RLVa:KB] - Checked: 2010-04-22 (RLVa-1.2.0f) | Added: RLVa-1.2.0f
            else if (chat.mFromName != SYSTEM_FROM && chat.mFromID.notNull() && !message_from_log && chat.mSourceType != CHAT_SOURCE_REGION && !chat.mRlvNamesFiltered)
// [/RLVa:KB]
            {
                name_params.color = name_color;
                name_params.readonly_color = name_color;
                if (chat.mChatType == CHAT_TYPE_IM || chat.mChatType == CHAT_TYPE_IM_GROUP)
                {
                    name_params.color.alpha = FSIMChatHistoryFade;
                    name_params.readonly_color.alpha = FSIMChatHistoryFade;
                    appendText(LLTrans::getString("IMPrefix") + " ", prependNewLineState, name_params);
                    prependNewLineState = false;

                    if (!chat.mFromNameGroup.empty())
                    {
                        appendText(chat.mFromNameGroup, prependNewLineState, name_params);
                        prependNewLineState = false;
                    }
                }

                name_params.use_default_link_style = false;
                name_params.link_href = LLSLURL(from_me ? "agentself" : "agent", chat.mFromID, "inspect").getSLURLString();

                // Add link to avatar's inspector and delimiter to message.
                appendText(std::string(name_params.link_href), prependNewLineState, name_params);

                prependNewLineState = false;

                if (delimiter.length() > 0 && delimiter[0] == ':')
                {
                    LLStyle::Params delimiter_params(body_message_params);
                    delimiter_params.font.style = delimiter_style;

                    appendText(":", prependNewLineState, delimiter_params);
                    prependNewLineState = false;

                    appendText(delimiter.substr(1, std::string::npos), prependNewLineState, body_message_params);
                }
                else
                {
                    appendText(delimiter, prependNewLineState, body_message_params);
                }
                prependNewLineState = false;
            }
            else if (teleport_separator)
            {
                std::string tp_text = LLTrans::getString("teleport_preamble_compact_chat");
                appendText(tp_text + " <nolink>" + chat.mFromName + "</nolink>",
                    prependNewLineState, body_message_params);
                prependNewLineState = false;
            }
            else
            {
                appendText("<nolink>" + chat.mFromName + "</nolink>" + delimiter,
                        prependNewLineState, body_message_params);
                prependNewLineState = false;
            }
        }
    }
    else // showing timestamp and name in the expanded mode
    {
        prependNewLineState = false;
        LLView* view = NULL;
        LLInlineViewSegment::Params p;
        p.force_newline = true;
        p.left_pad = mLeftWidgetPad;
        p.right_pad = mRightWidgetPad;

        LLDate new_message_time = LLDate::now();
        bool needs_header_text = false;

        if (!teleport_separator
            && mLastFromName == chat.mFromName
            && mLastFromID == chat.mFromID
            && mLastMessageTime.notNull()
            && (new_message_time.secondsSinceEpoch() - mLastMessageTime.secondsSinceEpoch()) < 60.0
            && mIsLastMessageFromLog == message_from_log)  //distinguish between current and previous chat session's histories
        {
            view = getSeparator();
            p.top_pad = mTopSeparatorPad;
            p.bottom_pad = mBottomSeparatorPad;
            if (!view)
            {
                // Might be wiser to make this LL_ERRS, getSeparator() should work in case of correct instalation.
                LL_WARNS() << "Failed to create separator from " << mMessageSeparatorFilename << ": can't append to history" << LL_ENDL;
                return;
            }
        }
        else
        {
            needs_header_text = true;
            view = getHeader(chat, name_params, args);
            if (getLength() == 0)
                p.top_pad = 0;
            else
                p.top_pad = mTopHeaderPad;
            if (teleport_separator)
            {
                p.bottom_pad = mBottomSeparatorPad;
            }
            else
            {
                p.bottom_pad = mBottomHeaderPad;
            }
            if (!view)
            {
                LL_WARNS() << "Failed to create header from " << mMessageHeaderFilename << ": can't append to history" << LL_ENDL;
                return;
            }
        }
        p.view = view;

        //Prepare the rect for the view
        LLRect target_rect = getDocumentView()->getRect();  // <FS:Zi> FIRE-8600: TAB out of chat history
        // squeeze down the widget by subtracting padding off left and right
        target_rect.mLeft += mLeftWidgetPad + getHPad();    // <FS:Zi> FIRE-8600: TAB out of chat history
        target_rect.mRight -= mRightWidgetPad;
        view->reshape(target_rect.getWidth(), view->getRect().getHeight());
        view->setOrigin(target_rect.mLeft, view->getRect().mBottom);

        std::string widget_associated_text = "\n";
        if (needs_header_text)
        {
            widget_associated_text += "[" + chat.mTimeStr + "] ";
            if (utf8str_trim(chat.mFromName).size() != 0 && chat.mFromName != SYSTEM_FROM)
            {
                widget_associated_text += chat.mFromName + delimiter;
            }
        }

        appendWidget(p, widget_associated_text, false); // <FS:Zi> FIRE-8600: TAB out of chat history

        mLastFromName = chat.mFromName;
        mLastFromID = chat.mFromID;
        mLastMessageTime = new_message_time;
        mIsLastMessageFromLog = message_from_log;
    }

    // body of the message processing

    // notify processing
    if (chat.mNotifId.notNull())
    {
    // CF-PORT-NEXT(TOASTS): inline notification panels (LLIMToastNotifyPanel) for IM sessions; nearby chat has no notification id
//        LLNotificationPtr notification = LLNotificationsUtil::find(chat.mNotifId);
//        if (notification != NULL)
//        {
//            bool create_toast = true;
//            if (notification->getName() == "OfferFriendship")
//            {
//                // We don't want multiple friendship offers to appear, this code checks if there are previous offers
//                // by iterating though all panels.
//                // Note: it might be better to simply add a "pending offer" flag somewhere
//                for (auto& ti : LLToastNotifyPanel::instance_snapshot())
//                {
//                    LLIMToastNotifyPanel * imtoastp = dynamic_cast<LLIMToastNotifyPanel *>(&ti);
//                    const std::string& notification_name = ti.getNotificationName();
//                    if (notification_name == "OfferFriendship"
//                        && ti.isControlPanelEnabled()
//                        && imtoastp)
//                    {
//                        create_toast = false;
//                        break;
//                    }
//                }
//            }
//
//            if (create_toast)
//            {
//                LLIMToastNotifyPanel* notify_box = new LLIMToastNotifyPanel(
//                        notification, chat.mSessionID, LLRect::null, true, this);
//
//                //Prepare the rect for the view
//                LLRect target_rect = getDocumentView()->getRect();
//                // squeeze down the widget by subtracting padding off left and right
//                target_rect.mLeft += mLeftWidgetPad + getHPad();
//                target_rect.mRight -= mRightWidgetPad;
//                notify_box->reshape(target_rect.getWidth(), notify_box->getRect().getHeight());
//                notify_box->setOrigin(target_rect.mLeft, notify_box->getRect().mBottom);
//
//                LLInlineViewSegment::Params params;
//                params.view = notify_box;
//                params.left_pad = mLeftWidgetPad;
//                params.right_pad = mRightWidgetPad;
//                appendWidget(params, "\n", false);
//            }
//        }
    }

    // usual messages showing
    else if (!teleport_separator)
    {
        std::string message = irc_me ? chat.mText.substr(3) : chat.mText;

        //MESSAGE TEXT PROCESSING
        //*HACK getting rid of redundant sender names in system notifications sent using sender name (see EXT-5010)
        if (use_plain_text_chat_history && !from_me && chat.mFromID.notNull())
        {
            std::string slurl_about = SLURL_APP_AGENT + chat.mFromID.asString() + SLURL_ABOUT;
            if (message.length() > slurl_about.length() &&
                message.compare(0, slurl_about.length(), slurl_about) == 0)
            {
                message = message.substr(slurl_about.length(), message.length()-1);
            }
        }

        if (irc_me && !use_plain_text_chat_history)
        {
            if (chat.mSourceType == CHAT_SOURCE_AGENT)
            {
                static LLCachedControl<bool> useDisplayNames(gSavedSettings, "UseDisplayNames");
                static LLCachedControl<bool> nameTagShowUsernames(gSavedSettings, "NameTagShowUsernames");

                std::string name_format = (useDisplayNames && nameTagShowUsernames) ? "completename" : "displayname";
                if (is_local && gRlvHandler.hasBehaviour(RLV_BHVR_SHOWNAMES))
                {
                    name_format = "rlvanonym";
                }
                message = LLSLURL("agent", chat.mFromID, name_format).getSLURLString() + message;
            }
            else
            {
                message = chat.mFromName + message;
            }
        }

        if(chat.mSourceType != CHAT_SOURCE_OBJECT && (chat.mChatType == CHAT_TYPE_IM || chat.mChatType == CHAT_TYPE_IM_GROUP)) // FS::LO Fix for FIRE-6334; Fade IM Text into background of chat history default setting should not be 0.5; made object IM text not fade into the background as per phoenix behavior.
        {
            body_message_params.color.alpha = FSIMChatHistoryFade;
            body_message_params.readonly_color.alpha = FSIMChatHistoryFade;
            body_message_params.selected_color.alpha = FSIMChatHistoryFade;
        }
        // FS:LO FIRE-2899 - Faded text for IMs in nearby chat

        if (square_brackets)
        {
            message += "]";
        }

        bool is_trusted = isContentTrusted();
        setContentTrusted(chat.mFromID.isNull() && is_p2p); // <FS:Ansariel> Set trusted content temporarily for system messages
        setNearbyChatContent(is_local); // <FS:PP> Use the nearby-chat labeled-link setting for local/object chat
        setPlainText((use_plain_text_chat_history && is_p2p) ? chat.mFromID.notNull() : use_plain_text_chat_history);
        appendText(message, prependNewLineState, body_message_params);  // <FS:Zi> FIRE-8600: TAB out of chat history
        setContentTrusted(is_trusted);
        setNearbyChatContent(false); // <FS:PP> Use the nearby-chat labeled-link setting for local/object chat
        setPlainText(use_plain_text_chat_history);
        // Uncomment this if we never need to append to the end of a message. [FS:CR]
        //prependNewLineState = false;
    }

    blockUndo();    // <FS:Zi> FIRE-8600: TAB out of chat history

    // automatically scroll to end when receiving chat from myself
    if (from_me)
    {
        setCursorAndScrollToEnd();  // <FS:Zi> FIRE-8600: TAB out of chat history
    }
}

// <FS_Zi> FIRE-8602: Typing in chat history focuses chat input line
bool FSChatHistory::handleUnicodeCharHere(llwchar uni_char)
{
    // do not change focus when the CTRL key is used to make copy/select all etc. possible
    if(gKeyboard->currentMask(false) & MASK_CONTROL)
    {
        // instead, let the base class handle things
        return LLTextEditor::handleUnicodeCharHere(uni_char);
    }

    // we might not know which is our chat input line yet
    updateChatInputLine();

    // do we know our chat input line now?
    if(mChatInputLine)
    {
        // we do, so focus on it
        mChatInputLine->setFocus(true);
        // and let it handle the keystroke
        return mChatInputLine->handleUnicodeCharHere(uni_char);
    }

    // we don't know what to do, so let our base class handle the keystroke
    return LLTextEditor::handleUnicodeCharHere(uni_char);
}

void FSChatHistory::draw()
{
    LLTextEditor::draw();
    // Ansa: FIRE-12754: Hack around a weird issue where the doc size magically increases by 1px
    //       during draw if the doc exceeds the visible space and the scrollbar is getting visible.
    if (mScrollToBottom)
    {
        mScroller->goToBottom();
        mScrollToBottom = false;
    }

    if (scrolledToEnd() && mUnreadChatSources != 0)
    {
        mUnreadChatSources = 0;
        if (!mUnreadMessagesUpdateSignal.empty())
        {
            mUnreadMessagesUpdateSignal(mUnreadChatSources);
        }
    }
}
// </FS:Zi>
