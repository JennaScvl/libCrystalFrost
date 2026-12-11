/*
 * libcrystalfrost - the chat model (see cf_chat_model.h for the protocol).
 *
 * This file is our own glue: the line objects, the renderer's window state, the "chat" / "contacts" channel
 * handlers that hand the renderer's actions to Firestorm's code in the seams (FSFloaterNearbyChat, FSFloaterIM,
 * FSFloaterIMContainer, FSFloaterContacts, FSNearbyChat), and the routing of Firestorm's floater names for those
 * windows. (The "avatar_picker" channel is the picker model's: port/cf_search_model.h.)
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "cf_chat_model.h"

#include <map>

#include "cf_ui_model.h"
#include "cf_profile_model.h"     // libcrystalfrost: the profile windows (routing)
#include "llfloaterpay.h"         // libcrystalfrost: the pay windows (routing)
#include "cf_group_model.h"       // libcrystalfrost: the group windows (routing)
#include "cf_search_model.h"      // libcrystalfrost: the search window and the avatar picker (routing)
#include "cf_world_map_model.h"   // libcrystalfrost: the world map (routing, its open-window requests)
#include "cf_toolbar_model.h"     // libcrystalfrost: the toybox (routing)
#include "cf_web_floaters.h"      // libcrystalfrost: web page floaters (routing)
#include "cf_streamtitle_model.h"
#include "fscommon.h"
#include "fsfloatercontacts.h"
#include "fsfloaterim.h"
#include "fsfloaterimcontainer.h"
#include "fsfloaternearbychat.h"
#include "fskeywords.h"
#include "fsnearbychathub.h"
#include "lggcontactsets.h"
#include "llagent.h"
#include "llappviewer.h"
#include "llavataractions.h"
#include "llavatarnamecache.h"
#include "llcallingcard.h"
#include "llemojidictionary.h"
#include "llfloaterreg.h"
#include "llfloateravatarpicker.h"
#include "llfloateremojipicker.h"
#include "llgroupactions.h"
#include "llimview.h"
#include "lllogchat.h"
#include "llmutelist.h"
#include "llsdutil.h"
#include "llslurl.h"
#include "llstartup.h"
#include "lltrans.h"
#include "lluicolortable.h"
#include "lluictrlfactory.h"
#include "llurlaction.h"
#include "llurlregistry.h"
#include "llviewerchat.h"
#include "llviewercontrol.h"
#include "llviewermenu.h"
#include "llxmlnode.h"
#include "rlvactions.h"
#include "rlvhandler.h"

namespace cf
{
    namespace chat
    {
        const std::string CHANNEL = "chat";
        const std::string CONTACTS_CHANNEL = "contacts";
        const std::string TARGET_CONVERSATIONS = "conversations";
        const std::string TARGET_CONTACTS = "contacts";
        const std::string TARGET_NEARBY = "nearby";
        const std::string TARGET_CHATBAR = "chatbar";

        namespace
        {
            // The skin colours the chat look reads (FSChatHistory, LLViewerChat::getChatColor, LGGContactSets'
            // colorize, LLConsole, FSFloaterIMContainer's voice indicator)
            const char* const kChatColorNames[] = {
                "AgentChatColor", "AgentIMColor", "ObjectChatColor", "ObjectIMColor", "SystemChatColor",
                "UserChatColor", "DirectChatColor", "llOwnerSayChatColor", "ScriptErrorColor", "ChatNameColor",
                "ChatNameObjectColor", "ChatTimestampColor", "ChatHistoryMessageFromLog",
                "ChatHistoryMessageFromServerLog", "ConsoleBackground", "MutedChatColor", "FriendsChatColor",
                "LindenChatColor", "FirestormChatColor", "HTMLLinkColor", "White", "LtGray",
                "ChatHistoryBgColor", "ChatHistoryTextColor", "ChatToastAgentNameColor", "ChatToastSystemNameColor",
                "ChatHeaderDisplayNameColor", "ChatSeparatorColor", "EmphasisColor", "VoiceConnectedColor",
                "VoiceErrorColor", "VoiceNotConnectedColor", "IMSystemMessageColor", "ChatModeratorBgColor",
            };

            struct TargetState
            {
                bool visible = false;
                bool focused = false;
                bool minimized = false;
            };
            std::map<std::string, TargetState> sTargets;
            bool sChatbarFocused = false;
            bool sChatbarEmpty = true;

            // Lines whose URL labels may still resolve (a name lookup): republished as "line_update"
            struct PendingLine
            {
                LLUUID session;
                S32 id = 0;
                std::string text;
                bool trusted = true;
                bool dirty = false;
            };
            std::map<std::string, PendingLine> sPendingLines;   // key: session|id
            std::vector<std::string> sPendingOrder;
            const size_t MAX_PENDING_LINES = 500;

            size_t sColorsHash = 0;
            LLFrameTimer sColorsTimer;

            std::map<std::string, std::string> sFloaterStrings;

            std::string hexColor(const LLColor4& color)
            {
                LLColor4U c(color);
                return llformat("#%02X%02X%02X%02X", c.mV[0], c.mV[1], c.mV[2], c.mV[3]);
            }

            const char* sourceName(EChatSourceType type)
            {
                switch (type)
                {
                case CHAT_SOURCE_SYSTEM:    return "system";
                case CHAT_SOURCE_AGENT:     return "agent";
                case CHAT_SOURCE_OBJECT:    return "object";
                case CHAT_SOURCE_TELEPORT:  return "teleport";
                case CHAT_SOURCE_UNKNOWN:   return "unknown";
                case CHAT_SOURCE_REGION:    return "region";
                default:                    return "unknown";
                }
            }

            const char* typeName(EChatType type)
            {
                switch (type)
                {
                case CHAT_TYPE_WHISPER:     return "whisper";
                case CHAT_TYPE_NORMAL:      return "normal";
                case CHAT_TYPE_SHOUT:       return "shout";
                case CHAT_TYPE_OOC:         return "ooc";
                case CHAT_TYPE_START:       return "start";
                case CHAT_TYPE_STOP:        return "stop";
                case CHAT_TYPE_DEBUG_MSG:   return "debug";
                case CHAT_TYPE_REGION:      return "region";
                case CHAT_TYPE_OWNER:       return "owner";
                case CHAT_TYPE_DIRECT:      return "direct";
                case CHAT_TYPE_IM:          return "im";
                case CHAT_TYPE_IM_GROUP:    return "im_group";
                case CHAT_TYPE_RADAR:       return "radar";
                default:                    return "normal";
                }
            }

            const char* styleName(EChatStyle style)
            {
                switch (style)
                {
                case CHAT_STYLE_IRC:            return "irc";
                case CHAT_STYLE_HISTORY:        return "history";
                case CHAT_STYLE_TELEPORT_SEP:   return "teleport_separator";
                case CHAT_STYLE_MODERATOR:      return "moderator";
                case CHAT_STYLE_SERVER_HISTORY: return "server_history";
                default:                        return "normal";
                }
            }

            EChatType chatTypeOf(const std::string& name)
            {
                if (name == "shout")    return CHAT_TYPE_SHOUT;
                if (name == "whisper")  return CHAT_TYPE_WHISPER;
                if (name == "ooc")      return CHAT_TYPE_OOC;
                return CHAT_TYPE_NORMAL;
            }

            std::string pendingKey(const LLUUID& session, S32 id)
            {
                return session.asString() + "|" + std::to_string(id);
            }

            void onLabelChanged(const std::string& key)
            {
                auto it = sPendingLines.find(key);
                if (it != sPendingLines.end())
                {
                    it->second.dirty = true;
                }
            }

            // LLTextBase::appendTextImpl's URL pass (as port/cf_notify_bridge.cpp): the text before each URL, then
            // its label (and the query part); a label resolving later marks the line for a "line_update"
            LLSD segments(const std::string& source, const std::string& key, bool trusted)
            {
                LLSD out = LLSD::emptyArray();
                std::string text = source;
                LLUrlMatch match;
                while (!text.empty() && LLUrlRegistry::instance().findUrl(text, match,
                                                                          boost::bind(&onLabelChanged, key), trusted))
                {
                    const size_t start = match.getStart();
                    const size_t end = match.getEnd() + 1;
                    if (start > 0)
                    {
                        out.append(LLSD().with("t", text.substr(0, start)));
                    }
                    const LLStyle::Params style = match.getStyle();
                    const bool is_link = !(style.is_link.isProvided() && !style.is_link());
                    LLSD seg;
                    seg["t"] = match.getLabel() + match.getQuery();
                    if (is_link && !match.getUrl().empty())
                    {
                        seg["u"] = match.getUrl();
                    }
                    out.append(seg);
                    text = end < text.size() ? text.substr(end) : std::string();
                }
                if (!text.empty())
                {
                    out.append(LLSD().with("t", text));
                }
                return out;
            }

            void flushLineUpdates()
            {
                for (auto& [key, pending] : sPendingLines)
                {
                    if (!pending.dirty)
                    {
                        continue;
                    }
                    pending.dirty = false;
                    LLSD message;
                    message["kind"] = "line_update";
                    message["session"] = sessionKey(pending.session);
                    message["id"] = pending.id;
                    message["segments"] = segments(pending.text, key, pending.trusted);
                    uimodel::publish(CHANNEL, message);
                }
            }

            // ---- the renderer's actions ----

            void setVisible(const std::string& target, bool visible, const LLSD& in)
            {
                TargetState& state = sTargets[target];
                const bool was_visible = state.visible;
                const bool was_minimized = state.minimized;
                state.visible = visible;
                if (in.has("minimized"))
                {
                    state.minimized = in["minimized"].asBoolean();
                }

                if (target == TARGET_CONVERSATIONS)
                {
                    FSFloaterIMContainer* container = FSFloaterIMContainer::getInstance();
                    if (visible != was_visible)
                    {
                        container->setVisible(visible);
                        // LLFloater::openFloater() / closeFloater(): storeVisibilityControl()
                        storeVisibility("fs_im_container", visible);
                    }
                    if (state.minimized != was_minimized)
                    {
                        container->setMinimized(state.minimized);
                    }
                    return;
                }
                if (visible == was_visible)
                {
                    return;
                }
                if (visible)
                {
                    // LLMultiFloater::selectFloater -> FSFloaterIMContainer::tabOpen()
                    FSFloaterIMContainer::getInstance()->tabOpen(target, true);
                }
                if (target == TARGET_NEARBY)
                {
                    FSFloaterNearbyChat::getInstance()->setVisible(visible);
                    storeVisibility("fs_nearby_chat", visible);     // hosted: stores false
                }
                else if (target == TARGET_CONTACTS)
                {
                    storeVisibility("imcontacts", visible);         // hosted: stores false
                }
                else
                {
                    if (FSFloaterIM* floater = FSFloaterIM::findInstance(LLUUID(target)))
                    {
                        floater->setVisible(visible);
                    }
                }
            }

            void setFocus(const std::string& target, bool focused)
            {
                if (target == TARGET_CHATBAR)
                {
                    const bool was = sChatbarFocused;
                    sChatbarFocused = focused;
                    // FSNearbyChatControl::onFocusLost(): stop the typing animation
                    if (was && !focused)
                    {
                        gAgent.stopTyping();
                    }
                    return;
                }
                TargetState& state = sTargets[target];
                if (state.focused == focused)
                {
                    return;
                }
                state.focused = focused;
                if (target == TARGET_NEARBY)
                {
                    focused ? FSFloaterNearbyChat::getInstance()->onFocusReceived()
                            : FSFloaterNearbyChat::getInstance()->onFocusLost();
                }
                else if (target != TARGET_CONVERSATIONS && target != TARGET_CONTACTS)
                {
                    if (FSFloaterIM* floater = FSFloaterIM::findInstance(LLUUID(target)))
                    {
                        focused ? floater->onFocusReceived() : floater->onFocusLost();
                    }
                }
            }

            void emojiSearch(const LLSD& in)
            {
                LLSD message;
                message["kind"] = "emoji_results";
                message["request"] = in["request"];
                message["text"] = in["text"];
                LLSD results = LLSD::emptyArray();
                if (LLEmojiDictionary::instanceExists())
                {
                    std::vector<LLEmojiSearchResult> found;
                    LLEmojiDictionary::instance().findByShortCode(found, in["text"].asString());
                    for (const LLEmojiSearchResult& result : found)
                    {
                        LLSD r;
                        r["emoji"] = wstring_to_utf8str(LLWString(1, result.Character));
                        r["shortcode"] = result.String;
                        r["name"] = LLEmojiDictionary::instance().getNameFromEmoji(result.Character);
                        r["begin"] = (S32)result.Begin;
                        r["end"] = (S32)result.End;
                        results.append(r);
                    }
                }
                message["results"] = results;
                LLSD recent = LLSD::emptyArray();
                for (llwchar emoji : LLFloaterEmojiPicker::getRecentlyUsed())
                {
                    recent.append(wstring_to_utf8str(LLWString(1, emoji)));
                }
                message["recent"] = recent;
                LLSD frequent = LLSD::emptyArray();
                for (const auto& [emoji, count] : LLFloaterEmojiPicker::getFrequentlyUsed())
                {
                    frequent.append(wstring_to_utf8str(LLWString(1, emoji)));
                }
                message["frequent"] = frequent;
                uimodel::publish(CHANNEL, message);
            }

            void mentionQuery(const LLSD& in)
            {
                // LLChatMentionHelper / LLFloaterChatMentionPicker: the session's participants (FSChatParticipants),
                // RLVa @shownames hides them (FSFloaterNearbyChat::setChatMentionPickerEnabled)
                const LLUUID session_id = in["session"].asUUID();
                uuid_vec_t ids;
                if (!RlvActions::isRlvEnabled() || RlvActions::canShowName(RlvActions::SNC_DEFAULT))
                {
                    if (session_id.isNull())
                    {
                        ids = FSFloaterNearbyChat::getInstance()->getSessionParticipants();
                    }
                    else if (FSFloaterIM* floater = FSFloaterIM::findInstance(session_id))
                    {
                        ids = floater->getSessionParticipants();
                    }
                }
                std::string filter = in["text"].asString();
                LLStringUtil::toLower(filter);
                LLSD list = LLSD::emptyArray();
                for (const LLUUID& id : ids)
                {
                    LLAvatarName av_name;
                    if (!LLAvatarNameCache::get(id, &av_name))
                    {
                        continue;
                    }
                    std::string display = av_name.getDisplayName();
                    std::string user = av_name.getUserName();
                    std::string ld = display;
                    std::string lu = user;
                    LLStringUtil::toLower(ld);
                    LLStringUtil::toLower(lu);
                    if (!filter.empty() && ld.find(filter) == std::string::npos && lu.find(filter) == std::string::npos)
                    {
                        continue;
                    }
                    LLSD c;
                    c["id"] = id;
                    c["name"] = display;
                    c["username"] = user;
                    c["slurl"] = LLSLURL("agent", id, "mention").getSLURLString();
                    list.append(c);
                }
                LLSD message;
                message["kind"] = "mention_candidates";
                message["request"] = in["request"];
                message["session"] = in["session"];
                message["list"] = list;
                uimodel::publish(CHANNEL, message);
            }

            // The right-click name menu (FSChatHistory's name context menu / fscontactsfriendsmenu.cpp's actions)
            void nameAction(const LLSD& in)
            {
                const std::string what = in["what"].asString();
                const LLUUID id = in["id"].asUUID();
                const bool is_object = in["object"].asBoolean();
                if (what == "query")
                {
                    LLSD message;
                    message["kind"] = "name_state";
                    message["request"] = in["request"];
                    message["id"] = id;
                    if (!is_object)
                    {
                        message["is_friend"] = LLAvatarActions::isFriend(id);
                        message["online"] = LLAvatarTracker::instance().isBuddyOnline(id);
                        message["blocked"] = LLAvatarActions::isBlocked(id);
                        message["can_block"] = LLAvatarActions::canBlock(id);
                        message["can_offer_tp"] = LLAvatarActions::canOfferTeleport(id);
                        message["can_request_tp"] = LLAvatarActions::canRequestTeleport(id);
                        message["can_zoom"] = LLAvatarActions::canZoomIn(id);
                        message["can_map"] = is_agent_mappable(id) && !gRlvHandler.hasBehaviour(RLV_BHVR_SHOWWORLDMAP);
                        message["can_pay"] = RlvActions::canPayAvatar(id);
                        message["can_im"] = id != gAgentID && RlvActions::canStartIM(id);
                        message["has_transcript"] = LLLogChat::isTranscriptExist(id);
                        message["in_set"] = LGGContactSets::getInstance()->isFriendInAnySet(id);
                        message["self"] = id == gAgentID;
                    }
                    else
                    {
                        message["blocked"] = LLMuteList::getInstance()->isMuted(id);
                    }
                    uimodel::publish(CHANNEL, message);
                    return;
                }
                if (what == "profile")              LLAvatarActions::showProfile(id);
                else if (what == "im")              LLAvatarActions::startIM(id);
                else if (what == "add_friend")      LLAvatarActions::requestFriendshipDialog(id);
                else if (what == "remove_friend")   LLAvatarActions::removeFriendDialog(id);
                else if (what == "offer_tp")        LLAvatarActions::offerTeleport(id);
                else if (what == "request_tp")      LLAvatarActions::teleportRequest(id);
                else if (what == "pay")             LLAvatarActions::pay(id);
                else if (what == "block" || what == "unblock")
                {
                    if (LLAvatarActions::isBlocked(id) == (what == "unblock"))
                    {
                        LLAvatarActions::toggleBlock(id);
                    }
                }
                else if (what == "zoom")            LLAvatarActions::zoomIn(id);
                else if (what == "map")             LLAvatarActions::showOnMap(id);
                else if (what == "history")         LLAvatarActions::viewChatHistory(id);
                else if (what == "add_to_set")      LLAvatarActions::addToContactSet(id);
                else if (what == "invite_group")    LLAvatarActions::inviteToGroup(id);   // the group picker, then the invite
                else if (what == "copy_name")
                {
                    // FSContactsFriendsMenu::copyNameToClipboard()
                    LLAvatarName av_name;
                    LLAvatarNameCache::get(id, &av_name);
                    LLUrlAction::copyURLToClipboard(is_object ? in["name"].asString() : av_name.getAccountName());
                }
                else if (what == "copy_slurl")
                {
                    // FSContactsFriendsMenu::copySLURLToClipboard()
                    LLUrlAction::copyURLToClipboard(LLSLURL(is_object ? "objectim" : "agent", id, "about").getSLURLString());
                }
                else if (what == "copy_key")
                {
                    LLUrlAction::copyURLToClipboard(id.asString());
                }
                else if (what == "block_object")
                {
                    // the object name link's "Block" (LLMute::OBJECT)
                    LLMuteList::getInstance()->add(LLMute(id, in["name"].asString(), LLMute::OBJECT));
                }
                else
                {
                    // CF-PORT-NEXT(UI): "report", "inspect_object" (their floaters)
                    LL_WARNS("ChatModel") << "Name action '" << what << "' is not ported" << LL_ENDL;
                }
            }

            void chatAction(const LLSD& in)
            {
                const std::string action = in["action"].asString();
                const LLUUID session_id = in["session"].asUUID();

                if (action == "send")
                {
                    const std::string text = in["text"].asString();
                    const EChatType type = chatTypeOf(in["type"].asString());
                    if (session_id.isNull())
                    {
                        if (in["source"].asString() == "window")
                        {
                            // the nearby tab's own input (FSFloaterNearbyChat::sendChat, with its channel spinner)
                            FSFloaterNearbyChat::getInstance()->sendChat(text, type, in["channel"].asInteger());
                        }
                        else
                        {
                            // the bottom chat bar (FSNearbyChatControl -> FSNearbyChat::sendChat)
                            sChatbarEmpty = true;
                            FSNearbyChat::instance().sendFromRendererChatBar(text, type);
                        }
                    }
                    else if (FSFloaterIM* floater = FSFloaterIM::findInstance(session_id))
                    {
                        floater->sendMsgFromInputEditor(type, text);
                    }
                    return;
                }
                if (action == "keystroke")
                {
                    const std::string text = in["text"].asString();
                    if (session_id.isNull())
                    {
                        if (in["source"].asString() == "window")
                        {
                            FSFloaterNearbyChat::getInstance()->onChatBoxKeystroke(in);
                        }
                        else
                        {
                            sChatbarEmpty = text.empty();
                            // FSNearbyChatControl::onKeystroke(): FSNearbyChat::handleChatBarKeystroke(this)
                            FSNearbyChat::handleRendererKeystroke(in, 0);
                        }
                    }
                    else if (FSFloaterIM* floater = FSFloaterIM::findInstance(session_id))
                    {
                        floater->onInputEditorKeystroke(text);
                    }
                    return;
                }
                if (action == "visible")
                {
                    setVisible(in["target"].asString(), in["visible"].asBoolean(), in);
                    return;
                }
                if (action == "focus")
                {
                    setFocus(in["target"].asString(), in["focused"].asBoolean());
                    return;
                }
                if (action == "chatbar")
                {
                    if (in["escape"].asBoolean())
                    {
                        // FSNearbyChatControl::handleKeyHere(KEY_ESCAPE): autohide(false); gAgent.stopTyping();
                        FSNearbyChat::instance().autohideRendererChatBar(false);
                        gAgent.stopTyping();
                    }
                    else if (in.has("visible"))
                    {
                        // the bar's toolbar button (MainChatbarVisible's listener shows / hides it)
                        gSavedSettings.setBOOL("MainChatbarVisible", in["visible"].asBoolean());
                    }
                    return;
                }
                if (action == "close_session")
                {
                    if (FSFloaterIM* floater = FSFloaterIM::findInstance(session_id))
                    {
                        if (in["snooze"].asBoolean())
                        {
                            floater->onSnooze();
                        }
                        else
                        {
                            floater->onClickCloseBtn();
                        }
                    }
                    return;
                }
                if (action == "start_im")
                {
                    if (in.has("group"))
                    {
                        LLGroupActions::startIM(in["group"].asUUID());
                    }
                    else
                    {
                        LLAvatarActions::startIM(in["id"].asUUID());
                    }
                    return;
                }
                if (action == "load_history")
                {
                    if (session_id.isNull())
                    {
                        FSFloaterNearbyChat::getInstance()->reloadMessages(true);
                    }
                    else if (FSFloaterIM* floater = FSFloaterIM::findInstance(session_id))
                    {
                        floater->reloadMessages(true);
                    }
                    return;
                }
                if (action == "clear")
                {
                    if (session_id.isNull())
                    {
                        FSFloaterNearbyChat::getInstance()->clearChatHistory();
                    }
                    else
                    {
                        publishClear(session_id);
                    }
                    return;
                }
                if (action == "im_control")
                {
                    if (FSFloaterIM* floater = FSFloaterIM::findInstance(session_id))
                    {
                        floater->doToSelected(in["what"]);
                    }
                    return;
                }
                if (action == "emoji_search")
                {
                    emojiSearch(in);
                    return;
                }
                if (action == "emoji_used")
                {
                    FSCommon::updateUsedEmojis(utf8str_to_wstring(in["text"].asString()));
                    return;
                }
                if (action == "mention_query")
                {
                    mentionQuery(in);
                    return;
                }
                if (action == "name")
                {
                    nameAction(in);
                    return;
                }
                if (action == "colors")
                {
                    publishColors(true);
                    return;
                }
                if (action == "link")
                {
                    // a link in a chat line (its segment's url) was clicked: as LLTextBase's link click does,
                    // LLUrlAction::clickAction (SLURLs to their handlers, web pages through LLWeb)
                    const std::string url = in["url"].asString();
                    if (!url.empty())
                    {
                        LLUrlAction::clickAction(url, true);
                    }
                    return;
                }
                if (action == "refresh")
                {
                    FSFloaterIMContainer::getInstance()->publishTabOrder();
                    for (const auto& [id, floater] : FSFloaterIM::instances())
                    {
                        floater->publishSession();
                        floater->publishParticipants(true);
                    }
                    publishColors(true);
                    return;
                }
                LL_WARNS("ChatModel") << "Unknown chat action '" << action << "'" << LL_ENDL;
            }

            void flush()
            {
                flushLineUpdates();
                FSFloaterIM::flushDestroyed();
                if (sColorsTimer.getElapsedTimeF32() > 1.f)
                {
                    sColorsTimer.reset();
                    publishColors(false);
                }
            }
        }

        std::string targetOf(const LLUUID& session_id)
        {
            return session_id.isNull() ? TARGET_NEARBY : session_id.asString();
        }

        std::string sessionKey(const LLUUID& session_id)
        {
            return session_id.isNull() ? std::string() : session_id.asString();
        }

        bool isVisible(const std::string& target)
        {
            auto it = sTargets.find(target);
            if (it == sTargets.end() || !it->second.visible)
            {
                return false;
            }
            if (target != TARGET_CONVERSATIONS)
            {
                // a tab is shown only while its window is shown and not minimized (FSFloaterIM::getVisible())
                auto window = sTargets.find(TARGET_CONVERSATIONS);
                if (window != sTargets.end() && window->second.minimized)
                {
                    return false;
                }
            }
            return true;
        }

        bool hasFocus(const std::string& target)
        {
            auto it = sTargets.find(target);
            return it != sTargets.end() && it->second.focused;
        }

        bool isMinimized(const std::string& target)
        {
            auto it = sTargets.find(target);
            return it != sTargets.end() && it->second.minimized;
        }

        bool chatbarHasFocus()
        {
            return sChatbarFocused;
        }

        bool chatbarIsEmpty()
        {
            return sChatbarEmpty;
        }

        LLSD lineFromChat(const LLChat& chat, S32 id, const LLSD& args)
        {
            const bool is_local = args.has("is_local") ? args["is_local"].asBoolean() : true;
            LLSD line;
            line["id"] = id;
            line["from"] = chat.mFromName;
            line["from_id"] = chat.mFromID;
            if (chat.mOwnerID.notNull())
            {
                line["owner_id"] = chat.mOwnerID;
            }
            line["source"] = sourceName(chat.mSourceType);
            line["type"] = typeName(chat.mChatType);
            line["style"] = styleName(chat.mChatStyle);
            line["text"] = chat.mText;
            const bool from_log = chat.mChatStyle == CHAT_STYLE_HISTORY || chat.mChatStyle == CHAT_STYLE_SERVER_HISTORY;
            line["from_log"] = from_log;
            line["time"] = from_log ? 0 : (S32)time_corrected();
            line["time_str"] = chat.mTimeStr;
            // FSChatHistory::appendMessage(): LLViewerChat::getChatColor() with the history's is_local
            F32 alpha = 1.f;
            LLUIColor color = LLUIColorTable::instance().getColor("White");
            LLViewerChat::getChatColor(chat, color, alpha, LLSD().with("is_local", is_local));
            LLColor4 c = color.get();
            c.mV[VALPHA] *= alpha;
            line["color"] = hexColor(c);
            line["keyword"] = FSKeywords::getInstance()->chatContainsKeyword(chat, is_local);
            line["mention"] = LLUrlRegistry::getInstance()->containsAgentMention(chat.mText);
            line["muted"] = chat.mMuted;
            line["rlv_names_filtered"] = chat.mRlvNamesFiltered;
            line["audible"] = (S32)chat.mAudible;
            line["from_me"] = chat.mFromID.notNull() && chat.mFromID == gAgentID;
            if (!chat.mFromNameGroup.empty())
            {
                line["from_group"] = chat.mFromNameGroup;
            }
            if (!chat.mURL.empty())
            {
                line["url"] = chat.mURL;
            }
            else if (chat.mSourceType == CHAT_SOURCE_OBJECT && chat.mFromID.notNull())
            {
                // FSChatHistory: the objectim SLapp for the object's name
                line["url"] = LLViewerChat::getSenderSLURL(chat, args);
            }
            if (chat.mNotifId.notNull())
            {
                line["notification"] = chat.mNotifId;
            }
            if (!chat.mPosAgent.isExactlyZero())
            {
                LLSD pos = LLSD::emptyArray();
                pos.append(chat.mPosAgent.mV[VX]);
                pos.append(chat.mPosAgent.mV[VY]);
                pos.append(chat.mPosAgent.mV[VZ]);
                line["pos"] = pos;
            }
            if (args.has("is_announcement"))
            {
                line["announcement"] = args["is_announcement"];
            }
            return line;
        }

        void publishLine(const LLUUID& session_id, const LLSD& in_line, const std::string& text, bool trusted)
        {
            LLSD line = in_line;
            const S32 id = line["id"].asInteger();
            const std::string key = pendingKey(session_id, id);
            line["segments"] = segments(text, key, trusted);
            PendingLine& pending = sPendingLines[key];
            pending.session = session_id;
            pending.id = id;
            pending.text = text;
            pending.trusted = trusted;
            pending.dirty = false;
            sPendingOrder.push_back(key);
            while (sPendingOrder.size() > MAX_PENDING_LINES)
            {
                sPendingLines.erase(sPendingOrder.front());
                sPendingOrder.erase(sPendingOrder.begin());
            }

            LLSD message;
            message["kind"] = "line";
            message["session"] = sessionKey(session_id);
            message["line"] = line;
            uimodel::publish(CHANNEL, message);
        }

        void publishHistory(const LLUUID& session_id, const LLSD& lines)
        {
            LLSD out = LLSD::emptyArray();
            for (LLSD::array_const_iterator it = lines.beginArray(); it != lines.endArray(); ++it)
            {
                LLSD line = *it;
                if (!line.has("segments"))
                {
                    line["segments"] = segments(line["text"].asString(), pendingKey(session_id, line["id"].asInteger()), true);
                }
                out.append(line);
            }
            LLSD message;
            message["kind"] = "history";
            message["session"] = sessionKey(session_id);
            message["lines"] = out;
            uimodel::publish(CHANNEL, message);
        }

        void publishClear(const LLUUID& session_id)
        {
            LLSD message;
            message["kind"] = "clear";
            message["session"] = sessionKey(session_id);
            uimodel::publish(CHANNEL, message);
        }

        void publishSessionRemoved(const LLUUID& session_id)
        {
            sTargets.erase(targetOf(session_id));
            LLSD message;
            message["kind"] = "session_removed";
            message["session"] = sessionKey(session_id);
            uimodel::publish(CHANNEL, message);
        }

        void publishTyping(const LLUUID& session_id, const LLUUID& from_id, bool typing)
        {
            LLSD message;
            message["kind"] = "typing";
            message["session"] = sessionKey(session_id);
            message["from_id"] = from_id;
            LLAvatarName av_name;
            if (from_id.notNull() && LLAvatarNameCache::get(from_id, &av_name))
            {
                message["name"] = av_name.getCompleteName();
            }
            message["typing"] = typing;
            uimodel::publish(CHANNEL, message);
        }

        void requestOpen(const std::string& target, bool toggle, bool focus, const LLSD& extra)
        {
            LLSD message = extra.isMap() ? extra : LLSD::emptyMap();
            message["kind"] = "open";
            message["target"] = target;
            message["toggle"] = toggle;
            message["focus"] = focus;
            uimodel::publish(CHANNEL, message);
        }

        void requestClose(const std::string& target)
        {
            LLSD message;
            message["kind"] = "close";
            message["target"] = target;
            uimodel::publish(CHANNEL, message);
        }

        void flash(const std::string& target, bool on, bool alt)
        {
            LLSD message;
            message["kind"] = "flash";
            message["target"] = target;
            message["on"] = on;
            message["alt"] = alt;
            uimodel::publish(CHANNEL, message);
        }

        void requestFocus(const std::string& target)
        {
            LLSD message;
            message["kind"] = "focus";
            message["target"] = target;
            uimodel::publish(CHANNEL, message);
        }

        void onscreen(const std::string& mode, const LLUUID& session_id, const LLSD& line)
        {
            LLSD message;
            message["kind"] = "onscreen";
            message["mode"] = mode;
            message["session"] = sessionKey(session_id);
            LLSD out = line;
            if (!out.has("segments") && out.has("text"))
            {
                out["segments"] = segments(out["text"].asString(), std::string(), true);
            }
            message["line"] = out;
            uimodel::publish(CHANNEL, message);
        }

        void chatbar(bool visible, bool focus, const char* prefill)
        {
            LLSD message;
            message["kind"] = "chatbar";
            message["visible"] = visible;
            message["focus"] = focus;
            if (prefill)
            {
                message["prefill"] = std::string(prefill);
            }
            uimodel::publish(CHANNEL, message);
        }

        void publishColors(bool force)
        {
            LLSD colors = LLSD::emptyMap();
            for (const char* name : kChatColorNames)
            {
                colors[name] = hexColor(LLUIColorTable::instance().getColor(name, LLColor4::white).get());
            }
            const size_t hash = std::hash<std::string>()(ll_pretty_print_sd(colors));
            if (!force && hash == sColorsHash)
            {
                return;
            }
            sColorsHash = hash;
            LLSD message;
            message["kind"] = "colors";
            message["colors"] = colors;
            uimodel::publish(CHANNEL, message);
        }

        std::string colorString(const LLColor4& color)
        {
            return hexColor(color);
        }

        void requestWindow(const std::string& channel, const LLSD& message)
        {
            if (channel == cf::worldmap::CHANNEL)
            {
                // the world map's requests (show_avatar, show_location, track_location): its model answers them
                // (port/cf_world_map_model.h)
                cf::worldmap::request(message);
                return;
            }
            uimodel::publish(channel, message);
        }

        std::string floaterString(const std::string& xml_file, const std::string& name)
        {
            const std::string key = xml_file + "|" + name;
            auto found = sFloaterStrings.find(key);
            if (found != sFloaterStrings.end())
            {
                return found->second;
            }
            std::string value;
            LLXMLNodePtr root;
            if (LLUICtrlFactory::getLayeredXMLNode(xml_file, root) && root.notNull())
            {
                for (LLXMLNodePtr child = root->getFirstChild(); child.notNull(); child = child->getNextSibling())
                {
                    const std::string tag = child->getName() ? child->getName()->mString : std::string();
                    if (tag != "string" && tag.find(".string") == std::string::npos)
                    {
                        continue;
                    }
                    std::string child_name;
                    if (child->getAttributeString("name", child_name) && child_name == name)
                    {
                        if (!child->getAttributeString("value", value))
                        {
                            value = child->getTextContents();
                        }
                        break;
                    }
                }
            }
            sFloaterStrings[key] = value;
            return value;
        }

        // ---- floater name routing ----

        bool isRendererWindow(const std::string& floater_name)
        {
            return floater_name == "fs_im_container" || floater_name == "fs_nearby_chat" ||
                   floater_name == "imcontacts" || floater_name == "fs_impanel" ||
                   // libcrystalfrost: the profile and pay windows (port/cf_profile_model.h)
                   cf::profile::isRendererWindow(floater_name) || cf::pay::isRendererWindow(floater_name) ||
                   // libcrystalfrost: the group windows (port/cf_group_model.h)
                   cf::group::isRendererWindow(floater_name) ||
                   // libcrystalfrost: the search window and the avatar picker (port/cf_search_model.h)
                   cf::search::isRendererWindow(floater_name) ||
                   // libcrystalfrost: the world map (port/cf_world_map_model.h)
                   cf::worldmap::isRendererWindow(floater_name) ||
                   // libcrystalfrost: the toybox (port/cf_toolbar_model.h)
                   cf::toolbars::isRendererWindow(floater_name) ||
                   // libcrystalfrost: the stream title floater (port/cf_streamtitle_model.h)
                   cf::streamtitle::isRendererWindow(floater_name) ||
                   // libcrystalfrost: the appearance floater (Unity's AppearanceWindow over the C# panel port)
                   floater_name == "appearance";
        }

        void showWindow(const std::string& floater_name, const LLSD& key, bool toggle, bool focus)
        {
            if (cf::profile::isRendererWindow(floater_name))
            {
                // LLFloaterReg::showInstance / toggleInstance("profile", {"id"})
                if (toggle && cf::profile::windowVisible(floater_name, key))
                {
                    cf::profile::hideWindow(floater_name, key);
                }
                else
                {
                    cf::profile::showWindow(floater_name, key);
                }
                return;
            }
            if (cf::group::isRendererWindow(floater_name))
            {
                // "fs_group" ({group_id}), "fs_group_titles", "group_picker" (it opens only with a callback)
                cf::group::showWindow(floater_name, key, toggle);
                return;
            }
            if (cf::search::isRendererWindow(floater_name))
            {
                // "search" / "legacy_search" (FSFloaterSearch), "avatar_picker" (opens only through
                // LLFloaterAvatarPicker::show)
                cf::search::showWindow(floater_name, key, toggle);
                return;
            }
            if (cf::worldmap::isRendererWindow(floater_name))
            {
                // "world_map" (LLFloaterWorldMap; the key "center" centres it on the tracked target)
                cf::worldmap::showWindow(key, toggle);
                return;
            }
            if (cf::webfloaters::isRendererWindow(floater_name))
            {
                // "destinations" (LLFloaterDestinations: a web page in a window; port/cf_web_floaters.h)
                cf::webfloaters::showWindow(floater_name, key, toggle);
                return;
            }
            if (cf::toolbars::isRendererWindow(floater_name))
            {
                // "toybox" (LLFloaterToybox; the "Toolbar buttons..." menu items: Floater.Show)
                cf::toolbars::showWindow(floater_name);
                return;
            }
            if (cf::streamtitle::isRendererWindow(floater_name))
            {
                // "fs_streamtitle" (FSFloaterStreamTitle; the menu's Floater.Toggle)
                cf::streamtitle::showWindow(toggle, focus);
                return;
            }
            if (floater_name == "appearance")
            {
                // CF-CUT(APPEARANCE-UI): floater_my_appearance is Unity's window over the C# port of its panels
                // (unity/Runtime/AppearanceUI); Unity owns its open state: toggle / open (with the key's "type")
                LLSD message = LLSD().with("kind", toggle ? "toggle" : "open");
                if (key.has("type"))
                {
                    message["type"] = key["type"];
                }
                requestWindow("appearance", message);
                return;
            }
            if (cf::pay::isRendererWindow(floater_name))
            {
                // "pay_resident" / "pay_object" open only through LLFloaterPayUtil (they need a target); a toggle closes
                if (toggle)
                {
                    cf::pay::hideWindow(floater_name, key);
                }
                return;
            }
            if (floater_name == "fs_im_container")
            {
                // LLFloaterReg::showInstance("fs_im_container") -> FSFloaterIMContainer::onOpen() (initTabs)
                FSFloaterIMContainer::getInstance()->onOpen(key);
                requestOpen(TARGET_CONVERSATIONS, toggle, focus);
            }
            else if (floater_name == "fs_nearby_chat")
            {
                requestOpen(TARGET_NEARBY, toggle, focus);
            }
            else if (floater_name == "imcontacts")
            {
                if (toggle)
                {
                    requestOpen(TARGET_CONTACTS, true, focus);
                }
                else
                {
                    FSFloaterContacts::getInstance()->onOpen(key);
                }
            }
            else if (floater_name == "fs_impanel")
            {
                if (toggle)
                {
                    FSFloaterIM::toggle(key.asUUID());
                }
                else
                {
                    FSFloaterIM::show(key.asUUID());
                }
            }
        }

        void hideWindow(const std::string& floater_name, const LLSD& key)
        {
            if (floater_name == "fs_im_container")      requestClose(TARGET_CONVERSATIONS);
            else if (floater_name == "fs_nearby_chat")  requestClose(TARGET_NEARBY);
            else if (floater_name == "imcontacts")      requestClose(TARGET_CONTACTS);
            else if (floater_name == "fs_impanel")      requestClose(targetOf(key.asUUID()));
            else if (cf::profile::isRendererWindow(floater_name))   cf::profile::hideWindow(floater_name, key);
            else if (cf::pay::isRendererWindow(floater_name))       cf::pay::hideWindow(floater_name, key);
            else if (cf::group::isRendererWindow(floater_name))     cf::group::hideWindow(floater_name, key);
            else if (cf::search::isRendererWindow(floater_name))    cf::search::hideWindow(floater_name, key);
            else if (cf::worldmap::isRendererWindow(floater_name))  cf::worldmap::hideWindow();
            else if (cf::streamtitle::isRendererWindow(floater_name)) cf::streamtitle::hideWindow();
            else if (floater_name == "appearance")       requestWindow("appearance", LLSD().with("kind", "close"));
        }

        bool windowVisible(const std::string& floater_name, const LLSD& key)
        {
            if (floater_name == "fs_im_container")      return isVisible(TARGET_CONVERSATIONS);
            if (floater_name == "fs_nearby_chat")       return isVisible(TARGET_NEARBY);
            if (floater_name == "imcontacts")           return isVisible(TARGET_CONTACTS);
            if (floater_name == "fs_impanel")           return isVisible(targetOf(key.asUUID()));
            if (cf::profile::isRendererWindow(floater_name))    return cf::profile::windowVisible(floater_name, key);
            if (cf::pay::isRendererWindow(floater_name))        return cf::pay::windowVisible(floater_name, key);
            if (cf::group::isRendererWindow(floater_name))      return cf::group::windowVisible(floater_name, key);
            if (cf::search::isRendererWindow(floater_name))     return cf::search::windowVisible(floater_name, key);
            if (cf::worldmap::isRendererWindow(floater_name))   return cf::worldmap::windowVisible();
            if (cf::streamtitle::isRendererWindow(floater_name)) return cf::streamtitle::windowVisible();
            return false;
        }

        // ---- the renderer's windows' saved visibility ----

        namespace
        {
            // The renderer's windows whose XUI has save_visibility="true" (floater_fs_im_container.xml,
            // floater_fs_nearby_chat.xml, floater_fs_contacts.xml, floater_world_map.xml)
            const char* const SAVE_VISIBILITY_WINDOWS[] = { "fs_im_container", "fs_nearby_chat", "imcontacts", "world_map" };

            // LLFloater::sQuitting for the renderer's windows: set as the session ends (Firestorm's quit closes its
            // floaters with app_quitting, which sets sQuitting first), cleared when the next login starts (the library
            // outlives sessions; Firestorm's next run starts with it false)
            bool sSessionEnding = false;

            bool savesVisibility(const std::string& floater_name)
            {
                for (const char* name : SAVE_VISIBILITY_WINDOWS)
                {
                    if (floater_name == name)
                    {
                        return true;
                    }
                }
                return false;
            }

            // LLFloater::isHosted() for the renderer's windows: the nearby chat and contacts tabs are always in the
            // conversations window (CF-CUT(UI): their tear-off)
            bool isHosted(const std::string& floater_name)
            {
                return floater_name == "fs_nearby_chat" || floater_name == "imcontacts";
            }
        }

        void storeVisibility(const std::string& floater_name, bool visible)
        {
            if (!savesVisibility(floater_name))
            {
                return;
            }
            // LLFloater::storeVisibilityControl(): if (!sQuitting && ...). libcrystalfrost: also not outside a
            // session (Firestorm's floaters only open and close in-world; its process ends with the logout)
            if (sSessionEnding || LLFloater::isQuitRequested() || LLAppViewer::instance()->quitRequested()
                || LLStartUp::getStartupState() < STATE_STARTED)
            {
                return;
            }
            // LLFloater::initFromParams(): the control is declared when the floater is built (registerControlVariables
            // declares it for LLFloaterReg's floaters); the renderer's are not built here
            LLControlGroup* group = LLFloater::getControlGroup();
            const std::string control = LLFloaterReg::getVisibilityControlName(floater_name);
            if (!group->controlExists(control))
            {
                LLFloaterReg::declareVisibilityControl(floater_name);
            }
            // <FS:Zi> Make sure that hosted floaters always save "not visible", so they won't
            //         pull up their host on restart
            group->setBOOL(control, isHosted(floater_name) ? false : visible);
            // </FS:Zi>
        }

        void showInitialVisibleWindows()
        {
            // LLFloaterReg::showInitialVisibleInstances(): showInstance(name, LLSD()) for each saved visible floater
            LLControlGroup* group = LLFloater::getControlGroup();
            for (const char* name : SAVE_VISIBILITY_WINDOWS)
            {
                const std::string control = LLFloaterReg::getVisibilityControlName(name);
                if (group->controlExists(control) && group->getBOOL(control))
                {
                    showWindow(name, LLSD(), false, false);
                }
            }
        }

        // ---- life cycle ----

        void init()
        {
            static bool sDone = false;
            if (sDone)
            {
                return;
            }
            sDone = true;
            uimodel::registerHandler(CHANNEL, &chatAction);
            uimodel::registerHandler(CONTACTS_CHANNEL, [](const LLSD& in)
            {
                FSFloaterContacts::getInstance()->onAction(in);
            });
            // the avatar picker's channel "avatar_picker" is the picker model's (port/llfloateravatarpicker.cpp)
            uimodel::registerFlush(&flush);
        }

        void loginStarted()
        {
            sSessionEnding = false;     // a new session: the windows' visibility is stored again
            publishColors(true);
            FSFloaterContacts::getInstance()->publishGroups();
            FSFloaterContacts::getInstance()->publishSets();
        }

        void logout()
        {
            // LLFloater::closeFloater(app_quitting): sQuitting first, so the windows that close with the session (the
            // world map's logout, the renderer's reports after this) keep the visibility the user left them in
            sSessionEnding = true;

            // Firestorm's quit: FSFloaterIMContainer::onClose(true) (saves the open IMs; the per-account settings
            // are saved after this in cf_session.cpp teardown), then the sessions end with the process. The library
            // outlives the session: the sessions are removed locally (no leave messages: the circuit is closing).
            if (LLIMMgr::instanceExists())
            {
                FSFloaterIMContainer::getInstance()->saveOpenIMs();
                LLIMMgr::getInstance()->removeAllSessions();
                FSFloaterIMContainer::getInstance()->reset();
            }
            FSFloaterIM::destroyAll();
            FSFloaterNearbyChat::getInstance()->reset();
            FSFloaterContacts::getInstance()->reset();
            LLFloaterEmojiPicker::resetState();
            sTargets.clear();
            sChatbarFocused = false;
            sChatbarEmpty = true;
            sPendingLines.clear();
            sPendingOrder.clear();

            uimodel::reset();
            LLSD message;
            message["kind"] = "reset";
            uimodel::publish(CHANNEL, message);
            uimodel::publish(CONTACTS_CHANNEL, message);
        }

        void shutdown()
        {
            FSFloaterIM::destroyAll();
            FSFloaterContacts::destroyInstance();
        }

        // LLFloaterAvatarPicker::show(): now the picker model's (port/llfloateravatarpicker.h); kept for callers of this
        // entry point. Returns the picker's request number (the "request" of its channel's messages).
        S32 showAvatarPicker(const std::function<void(const uuid_vec_t&, const std::vector<LLAvatarName>&)>& callback, bool allow_multiple,
                             bool close_on_select, bool skip_agent, const std::string& name)
        {
            LLFloaterAvatarPicker* picker = LLFloaterAvatarPicker::show(callback, allow_multiple, close_on_select, skip_agent, name);
            return picker ? picker->getRequest() : 0;
        }
    }
}
