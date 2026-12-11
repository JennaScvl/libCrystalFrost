/*
 * libcrystalfrost - the chat model: Firestorm's chat, IM and contacts logic, published for the renderer's own windows.
 *
 * Firestorm's llui chat windows (FSFloaterNearbyChat, FSFloaterIM, FSFloaterIMContainer, FSFloaterContacts, the
 * bottom chat bar FSNearbyChatControl and the on-screen console LLConsole) are not built. Their classes are seams
 * (port/fsfloaternearbychat.*, port/fsfloaterim.*, port/fsfloaterimcontainer.*, port/fsfloatercontacts.*) that keep
 * every piece of Firestorm logic that is not drawing - what is logged, archived, counted, sent, flashed, typed,
 * shown on screen and when - and publish the result on the UI model channel (port/cf_ui_model.h) instead of
 * drawing it. The renderer builds the windows: one Conversations window (a Contacts tab first, then Nearby Chat,
 * then a tab per IM / group / conference session), the bottom chat bar and the on-screen chat (V1 console lines or
 * toasts). The renderer does the FORMATTING itself (timestamps, names, colours, /me italics, brackets, fonts),
 * honouring Firestorm's settings, which it claims through cf_settings_claim (list at the end); the library sends
 * the raw structured fields. The one colour decision the library makes is the line colour (LLViewerChat::
 * getChatColor: source/type colour, contact sets, keyword alerts, the beyond-say-range diminish).
 *
 * Everything here runs on the library's thread.
 *
 * ================================================================================================================
 * TRANSPORT
 *   library -> renderer: CF_EVENT_UI_MODEL, text = the channel name, json = the message (always has "kind").
 *   renderer -> library: cf_ui_input {"op":"model", "channel": <name>, "action": <action>, ...fields}.
 *   Ids are UUID strings. "session" is "" for nearby chat, else the IM session id. Colours are "#RRGGBBAA".
 *   Times: "time" is unix seconds (UTC); "time_str" is the timestamp string Firestorm built for the line (nearby:
 *   the clock per Use24HourClock / FSSecondsinChatTimestamps when FSShowTimestampsNearbyChat is on, IM: the log
 *   time string; history lines: the log's date/time) - the renderer may show it or format "time" itself.
 *
 * ================================================================================================================
 * CHANNEL "chat", library -> renderer
 *
 * A line object (used by "line", "history", "onscreen"):
 *   id              int     monotonic per session (IM: LLIMModel's message index; nearby: a counter from 0)
 *   from            string  LLChat::mFromName as Firestorm resolved it (may be "" or SYSTEM_FROM "Second Life")
 *   from_id         uuid    the sender (agent or object; null for system lines)
 *   owner_id        uuid    objects: the owner
 *   source          string  "system" | "agent" | "object" | "unknown" | "region" | "teleport" (LLChat::mSourceType)
 *   type            string  LLChat::mChatType: "normal" | "whisper" | "shout" | "ooc" | "start" | "stop" | "debug" |
 *                           "region" | "owner" | "direct" (llRegionSayTo) | "im" | "im_group" (IM copies in nearby
 *                           chat, FSShowIMInChatHistory) | "radar". IM session lines are "normal" (as Firestorm
 *                           passes them).
 *   style           string  "normal" | "irc" | "history" (from the local log) | "server_history" (group chat
 *                           replay from the server) | "moderator" (a group moderator's line, FSHighlightGroupMods) |
 *                           "teleport_separator"
 *   text            string  the raw text as Firestorm stores it: "/me ..." emotes keep their "/me" (FSCommon::
 *                           is_irc_me_prefix); RLVa filtering already applied
 *   segments        array   [{"t": text, "u": url (absent: plain)}]: the text with Firestorm's URL labels
 *                           (LLUrlRegistry: agent/group names, SLURLs, <nolink>); a later "line_update" replaces
 *                           them when a name label resolves
 *   time, time_str          see TRANSPORT
 *   color           string  "#RRGGBBAA": LLViewerChat::getChatColor() with its alpha (the line's text colour)
 *   keyword         bool    FSKeywords matched (Firestorm's keyword alert); the colour already reflects
 *                           FSKeywordChangeColor
 *   mention         bool    the text mentions the agent (LLUrlRegistry::containsAgentMention)
 *   muted           bool    LLChat::mMuted (only on lines Firestorm keeps for the muted history,
 *                           FSShowMutedChatHistory: show them only in that view)
 *   rlv_names_filtered bool RLVa replaced names (don't link the sender)
 *   from_group      string  IM copies in nearby chat (FSShowIMInChatHistory): the "[Group] " prefix
 *                           (LLChat::mFromNameGroup), else absent
 *   url             string  objects: the objectim SLURL (LLChat::mURL / LLViewerChat::getSenderSLURL)
 *   notification    uuid    IM: an offer notification embedded in the session (its window is the notification
 *                           bridge's; the line marks where it arrived)
 *   from_log        bool    style is history/server_history (dim it with FSIMChatHistoryFade etc.)
 *   from_me         bool    from_id is the agent
 *   pos             [x,y,z] nearby: where it was said (agent region coordinates), when known
 *   audible         int     LLChat::mAudible: 1 fully, 0 barely, -1 not
 *   announcement    bool    IM lines Firestorm marked as announcements (when present)
 *   name            string  "onscreen" console only: the sender name as FSConsoleUtils resolved it per the
 *                           display-name settings (FSCommon::getAvatarNameByDisplaySettings); group IMs carry
 *                           "group" (the group name cut to FSShowGroupNameLength) separately
 *   console_text    string  "onscreen" console only: the line exactly as Firestorm composed it for LLConsole
 *                           ("IM: [group] name: text", "name text" for system lines, the money tracker's text)
 *                           - the renderer may show it as is or format from the fields
 *   toast_text      string  "onscreen" toast only: the toast's message (IRC-style lines: name + text)
 *   font_size, show_icon_tooltip, sender_slurl   "onscreen" toast only, as the nearby chat toast gets them
 *
 * Messages ("kind"):
 *   "line"           {session, line}  a new line in a session (also for lines not shown in a window yet: the
 *                                     renderer keeps the tab content; nearby lines with muted=true belong only to
 *                                     the muted-history view)
 *   "line_update"    {session, id, segments}  a name label in that line resolved
 *   "history"        {session, lines:[...]}   replace the session's content (log history, server history,
 *                                     a reload after a style change or "load_history")
 *   "clear"          {session}        clear the session's view (the "clrchat" command)
 *   "session"        {session, info}  an IM session was added or changed (unread counts, name, typing, buttons):
 *       info: type "p2p"|"group"|"adhoc"|"none" (LLIMSession::mSessionType), dialog (EInstantMessage),
 *             session_name (LLIMSession::mName), name (the tab title as FSFloaterIM sets it: p2p names per
 *             FSIMTabNameFormat; "> " + typing text while the other side types with FSTypingChevronPrefix),
 *             other_id, group_id (group sessions), unread (mNumUnread), participant_unread
 *             (mParticipantUnreadMessageCount), offline_msgs (mHasOfflineMessage), initialized
 *             (mSessionInitialized), text_possible (mTextIMPossible), input_enabled (false: text impossible or
 *             muted by a moderator), input_label (the editor's help text: "To <name>", "Text chat muted",
 *             "Unavailable..."), text_muted (a moderator muted my text), is_friend, online (p2p friends),
 *             can_offer_tp, can_request_tp, can_add_friend (p2p buttons), can_call, call_started (the call /
 *             end call buttons), can_snooze (group sessions), can_invite (the add participant button),
 *             is_support_group, is_testing_group (FSData), sysinfo_button (SysinfoButtonInIM, p2p), typing (the
 *             other side is typing, p2p), typing_text (IM_typing_start_string with the name), voice_state
 *             "none"|"connected"|"not_connected"|"error" (FSShowConversationVoiceStateIndicator)
 *       Nearby chat has no "session" message: it always exists (target "nearby", session "").
 *   "session_removed" {session}
 *   "tab_order"      {order:[targets]}  the tabs in Firestorm's order: "contacts", "nearby", then the sessions
 *                     (FSAutoOrderIMTabs / FSAutoOrderIMTabsPriorities / FSAutoOrderIMTabsAtTop decide where a new
 *                     session goes); republished when a session comes or goes
 *   "typing"         {session, from_id, name, typing}  the other side of a p2p IM started/stopped typing
 *                                     (FSFloaterIM::processIMTyping; also reflected in the session's "typing").
 *                                     Nearby avatars' typing (CHAT_TYPE_START/STOP) stays with the speaker manager
 *                                     and the avatars' typing animation (CF-PORT-NEXT: a nearby "typing" message)
 *   "participants"   {session, list:[{id, name, moderator, typing, text_muted, voice_muted, status, has_spoken,
 *                                     type}]}  full replace (the session's LLIMSpeakerMgr list; at most once a
 *                                     second; status = LLSpeaker::ESpeakerStatus 0 speaking .. 5 muted, type =
 *                                     LLSpeaker::ESpeakerType 0 agent 1 object 2 external)
 *   "open"           {target, toggle, focus}  Firestorm asked to show (toggle=false) or toggle a window/tab:
 *                     target "conversations" (the window, the toolbar "chat" button: fs_im_container),
 *                     "contacts" (imcontacts; optional "reason": "friends"|"groups"|"contact_sets", why it opened; Unity picks the page),
 *                     "nearby" (fs_nearby_chat), or a session id (FSFloaterIM::show/toggle: IM toast,
 *                     startIM, chiclets, FSOpenIMContainerOnOfflineMessage, restored IMs)
 *   "close"          {target}         Firestorm closed it (session ended, Ctrl+W)
 *   "flash"          {target, on, alt}  flash a tab (alt: the message mentions the agent) or the toolbar chat
 *                                     button (target "conversations": FSFloaterIMContainer's flashing sessions)
 *   "onscreen"       {mode "console"|"toast", session, line}  a line Firestorm would put on screen (nearby chat
 *                     and IMs per FSUseNearbyChatConsole, FSLogImToChatConsole, FSLogGroupImToChatConsole,
 *                     FSShowOnscreenConsole, UseChatBubbles + FSBubblesHideConsoleAndToasts, Do Not Disturb, as
 *                     upstream decides). Console: hide lines whose session is visible in a window (LLConsole
 *                     session support); fade per ChatPersistTime. Toast: NearbyToastLifeTime /
 *                     NearbyToastFadingTime; Firestorm doesn't toast while the nearby tab is visible.
 *   "chatbar"        {visible, focus, prefill}  MainChatbarVisible / FSNearbyChat::showDefaultChatBar /
 *                     start_chat ("Enter" or a letter key) / start_gesture (prefill "/"); prefill only applies
 *                     to an empty bar
 *   "focus"          {target}         give keyboard focus to that tab's input (letter keys with
 *                                     FSLetterKeysFocusNearbyChatBar etc.)
 *   "unfocus"        {target}         take keyboard focus away from that tab's input (FSFloaterNearbyChat::stopChat:
 *                                     CloseChatOnReturn + FSUnfocusChatHistoryOnReturn)
 *   "onscreen_clear" {mode: "toast"}  remove the nearby chat toasts (the nearby tab became visible)
 *   "emoji_results"  {request, text, results:[{emoji, shortcode, name, begin, end}], recent:[emoji...],
 *                     frequent:[emoji...]}  (begin/end: the match within the shortcode; recent / frequent: the
 *                     emoji picker's per-account used lists, LLFloaterEmojiPicker)
 *   "prediction"     {request, session, text, selection:[start,end], cursor}  the reply to "keystroke" when
 *                     Firestorm would change the text (gesture autocomplete FSChatbarGestureAutoCompleteEnable,
 *                     /whisper /shout triggers, name prediction FSChatbarNamePrediction): replace the editor's
 *                     text and select [start,end) (character offsets)
 *   "gesture_rows"   {request, session, rows:[{trigger, label, name}], total}  ChatAutocompleteGestures
 *                     helper list (empty rows: hide it); picking one: send "keystroke" with the trigger + " "
 *   "mention_candidates" {request, session, list:[{id, name, username, slurl}]}  reply to "mention_query" (slurl:
 *                     what the mention sends as, secondlife:///app/agent/<id>/mention)
 *   "colors"         {colors:{Name:"#RRGGBBAA", ...}}  the skin colour table entries the chat look uses
 *                     (AgentChatColor, ChatNameColor, ...; see kChatColorNames in cf_chat_model.cpp); at start and
 *                     whenever one changes (the Colors preferences)
 *   "name_state"     {request, id, ...flags}  reply to "name" {what:"query"} (see below)
 *   "reset"          {}               logout: every session is gone, clear all chat windows
 *
 * ================================================================================================================
 * CHANNEL "chat", renderer -> library ({"op":"model","channel":"chat","action":...})
 *   "send"          {session, text, type: "say"|"shout"|"whisper"|"ooc", source?: "chatbar"|"window", channel?}
 *                    The text is the editor's converted text: mention pills as their SLURLs
 *                    (secondlife:///app/agent/<id>/mention, LLTextEditor::getConvertedText). Nearby (session ""):
 *                    "source" "chatbar" (default: the bottom bar, FSNearbyChatControl -> FSNearbyChat::sendChat, then
 *                    its autohide: may answer "chatbar" {focus:false} / hide) or "window" (the nearby tab's own
 *                    input, FSFloaterNearbyChat::sendChat). nearby: FSNearbyChat::
 *                    sendChat (gestures, OOC, /<channel>, /me, MU poses, /whisper /shout triggers, RLVa,
 *                    PlayChatAnim) - "channel" (the chat bar's channel spinner, FSShowChatChannel) is used when
 *                    the text has no "/<n>"; IM: FSFloaterIM's send (OOC, "/<n>" redirected to nearby, MU poses,
 *                    support group prefix, /sysinfo, RLVa @sendim, queued until the session starts).
 *                    "type" honours the renderer's key handling: Enter say, Ctrl+Enter shout (FSUseCtrlShout),
 *                    Shift+Enter whisper (FSUseShiftWhisper), Alt+Enter OOC (FSUseAltOOC), or the type combo
 *                    (FSShowChatType). Linefeeds: Shift+Ctrl+Enter inserts '\n' (or U+00B6 with
 *                    FSUseSingleLineChatEntry; the library converts it back).
 *   "keystroke"     {session, text, cursor, key?, mask?, request?, channel?, source?}  the editor's text changed
 *                    ("source" as in "send"; the bar's emptiness feeds FSNearbyChat::defaultChatBarIsIdle()): nearby
 *                    typing animation (FSTypeDuringEmote, AllowMUpose rules), outgoing IM typing (p2p, 4 s
 *                    keep-alive, 5 s timeout); replies "prediction"/"gesture_rows" when Firestorm would.
 *                    "key": the LLKeyboard name of the key that made the change ("" for a typed character; a
 *                    special key such as BACKSPACE suppresses completion as in Firestorm); "mask" 1 ctrl 2 alt 4 shift.
 *   "visible"       {target, visible}  a tab's content is (not) on screen (window open, not minimized, tab
 *                    selected, or torn off and shown); target "conversations" = the window itself, with
 *                    "minimized". Drives unread resets, IM toasts suppression, console session hiding is the
 *                    renderer's.
 *   "focus"         {target, focused}  keyboard focus entered/left that tab's input (target "chatbar": the
 *                    bottom bar). Unread reset, LLIMModel active session, "UISnd...IMSession" mode 3 sounds,
 *                    stop typing on focus loss.
 *   "chatbar"       {visible}         the user hid/showed the bottom bar (MainChatbarVisible)
 *                   {escape: true}    Escape in the bar (FSNearbyChatControl: autohide, stop typing); the
 *                                     renderer passes the key on to the world as Firestorm does
 *   "close_session" {session, snooze?}  the tab's close button: FSFloaterIM::onClickCloseBtn (leave call
 *                    confirmation, then gIMMgr->leaveSession); snooze=true: group snooze (FSEnablePerGroupSnoozeDuration
 *                    asks the duration)
 *   "start_im"      {id}              LLAvatarActions::startIM; {group: id} LLGroupActions::startIM
 *   "load_history"  {session}         reload the session from the log (FSFloaterIM::reloadMessages(true) /
 *                                     nearby reloadMessages(true)); replies "history"
 *   "clear"         {session}         clear the session's lines (nearby: the archive too)
 *   "im_control"    {session, what}   FSFloaterIM::doToSelected: "show_profile", "add_friend", "offer_tp",
 *                    "request_tp", "pay", "share", "history", "call", "end_call", "volume", "group_info",
 *                    "add_participant" (opens the avatar picker), "sysinfo" (the support sysinfo button)
 *   "emoji_search"  {request, text}   LLEmojiDictionary::findByShortCode -> "emoji_results"; text is the
 *                                     shortcode as typed, with its leading ':' (":smi"), as LLEmojiHelper passes it
 *   "emoji_used"    {text}            the sent text's emojis count as used (FSCommon::updateUsedEmojis); sending
 *                                     through "send" already does this
 *   "mention_query" {request, session, text}  people for "@" mentions (FSChatParticipants: nearby = avatars
 *                                     in say range, IM = the session's participants) -> "mention_candidates"
 *   "name"          {what, id, name?, object?: bool, request?}  the right-click name menu:
 *                    "profile", "im", "add_friend", "remove_friend", "offer_tp", "request_tp", "pay", "block",
 *                    "unblock" (LLAvatarActions::toggleBlock), "zoom", "map", "copy_name", "copy_slurl",
 *                    "copy_key", "add_to_set", "history" (viewChatHistory), "invite_group" (LLAvatarActions::inviteToGroup:
 *                    the group picker, then the group invite window: port/cf_group_model.h),
 *                    "report" (CF-PORT-NEXT); objects ("object": true): "block_object", "inspect_object"
 *                    (CF-PORT-NEXT), "copy_key", "copy_slurl";
 *                    "query" -> "name_state" {request, id, is_friend, online, blocked, can_block, can_offer_tp,
 *                    can_request_tp, can_zoom, can_map, can_pay, can_im, has_transcript, in_set}
 *   "link"          {url}             a link segment was clicked: LLUrlAction::clickAction (SLURL handlers, web
 *                                     pages through LLWeb) - name links may go to "name" instead
 *   "colors"        {}                republish "colors"
 *   "refresh"       {}                republish every session and the window states
 *
 * ================================================================================================================
 * CHANNEL "contacts", library -> renderer
 *   "friends"        {list:[friend...], count}  full list (after login, on display-name setting changes)
 *       friend: {id, name (the full-name column per FSFriendListFullNameFormat / UseDisplayNames), display,
 *                user (username for display), online, online_sip, rights_given:{online, map, modify},
 *                rights_received:{online, map, modify}, color (contact-set colour, "" for none), sets:[names],
 *                pseudonym, serial (LLRelationship change serial), pending (a rights change is waiting for
 *                the server)}
 *   "friend"         {friend}         one friend changed (online, rights, name)
 *   "friend_removed" {id}
 *   "groups"         {active, max_groups (gMaxAgentGroups, 0 = no limit), count_text (FSCommon::
 *                     populateGroupCount), can_create, list:[{id, name, favorite, insignia, contribution,
 *                     accept_notices, list_in_profile, can_chat (GP_SESSION_JOIN), can_invite (GP_MEMBER_INVITE),
 *                     can_eject, powers (hex string)}]}  (gAgent.mGroups; LLGroupList::refresh's data, sorted
 *                     favourites first then by name as FSFavoriteGroups does)
 *   "sets"           {sets:[{name, color, notify, members:[ids], sort_online}], pseudonyms:[{id, name}],
 *                     default_color}  (LGGContactSets)
 *   "buttons"        {selection:[ids], profile, im, offer_tp, map, pay, remove}  reply to "selection": the
 *                     friends tab's button states (FSFloaterContacts::refreshUI / refreshRightsChangeList)
 *   "add_to_set"     {ids:[...]}       LLAvatarActions::addToContactSet: ask which set (fs_add_contact), answer with
 *                                     "set" {what:"add_member", set, ids}
 *   "reset"          {}                logout
 * CHANNEL "contacts", renderer -> library
 *   "rights"         {id, online, map, modify}   the user ticked a rights box (FSFloaterContacts::
 *                     applyRightsToFriends: online off clears map, map on sets online, a modify change asks
 *                     GrantModifyRights / RevokeModifyRights in a notification window)
 *   "friend"         {what: "im"|"profile"|"offer_tp"|"pay"|"remove"|"add"|"map", ids:[...]}  the friends
 *                     tab buttons ("add" opens the avatar picker: channel "avatar_picker")
 *   "selection"      {ids:[...]}       the selected friends -> "buttons"
 *   "group"          {what: "activate"|"im"|"info"|"leave"|"create"|"search"|"titles"|"invite"|"favorite",
 *                     id}              the groups tab buttons (FSFloaterContacts::onGroup...ButtonClicked)
 *   "set"            {what, ...}       contact sets: "add" (asks AddNewContactSet), "remove" {set} (asks
 *                     RemoveContactSet), "rename" {set, name}, "color" {set, color "#RRGGBBAA"}, "notify" {set,
 *                     on}, "add_member" {set, ids}, "remove_member" {set, ids} (asks RemoveContactFromSet),
 *                     "pseudonym" {ids} (asks SetAvatarPseudonym), "clear_pseudonym" {ids},
 *                     "remove_display_name" {ids}
 *   "refresh"        {}                republish friends, groups, sets
 *
 * ================================================================================================================
 * OPEN-WINDOW REQUESTS (windows other work will build; the library only asks)
 *   channel "profile"        {"kind":"open", id, self, focus}        LLAvatarActions::showProfile: now the profile
 *                                                                     model's window (port/cf_profile_model.h)
 *   channel "pay"            {"kind":"open", key, id, name, object: bool, group, ...}  LLAvatarActions::pay
 *                                                                     (after DoNotDisturbModePay) and the pie "Pay":
 *                                                                     LLFloaterPay's model (port/cf_profile_model.h)
 *   channel "map"            {"kind":"show_avatar", id, name}         LLAvatarActions::showOnMap
 *                            {"kind":"show_location", pos:[x,y,z]}    trackLocation + show "world_map" (the profile's
 *                                                                     picks and classifieds "Map")
 *                            {"kind":"track_location", pos:[x,y,z]}   trackLocation only (their "Teleport")
 *                            now answered by the world map's model itself (requestWindow hands them to
 *                            cf::worldmap::request; nothing reaches the renderer): port/cf_world_map_model.h
 *   channel "group"          {"kind":"open", id, tab?: "notices"}     LLGroupActions::show; {"kind":"titles"}
 *                                                                     (fs_group_titles); {"kind":"invite", id,
 *                                                                     ids:[agents]} (LLFloaterGroupInvite): now the
 *                                                                     group windows' models (port/cf_group_model.h)
 *   channel "group_create"   {"kind":"open"}                          LLGroupActions::createGroup (the same)
 *   channel "search"         {"kind":"open", category: "groups", legacy}  LLGroupActions::search (legacy: the
 *                                                                     legacy search, !FSUseFSLegacySearch): now the
 *                                                                     search window's model (port/cf_search_model.h)
 *   channel "avatar_picker"  {"kind":"open", request, allow_multiple, close_on_select, skip_agent, name}
 *        renderer answers {"op":"model","channel":"avatar_picker","action":"picked","request","ids":[...]} (or
 *        "action":"cancel"); the library runs the picker's select callback (LLFloaterAvatarPicker::show): now the
 *        avatar picker's model (port/cf_search_model.h), which keeps these messages
 *   channel "conversation_log" {"kind":"open", session?: id, file: name}  the built-in history viewer
 *                                     (FSUseBuiltInHistory; preview_conversation): CF-PORT-NEXT
 *   channel "file"           {"kind":"open", path}                    open a file with the system (the chat log
 *                                                                     when FSUseBuiltInHistory is off)
 *
 * ================================================================================================================
 * SETTINGS the renderer claims (cf_settings_claim) and honours
 *   Look: PlainTextChatHistory, ChatFontSize, FSFontChatLineSpacingPixels, FSShowTimestampsNearbyChat,
 *     FSShowTimestampsIM, FSShowTimestampsTranscripts, Use24HourClock, FSSecondsinChatTimestamps,
 *     EmotesUseItalic, FSEmphasizeShoutWhisper, FSIMSystemMessageBrackets, FSIMChatHistoryFade,
 *     IMShowNamesForP2PConv, FSModNameStyle, FSModTextStyle, FSHighlightGroupMods, UseDisplayNames,
 *     NameTagShowUsernames, FSNameTagShowLegacyUsernames, FSColorIMsDistinctly, FSShowMutedChatHistory,
 *     FSNotifyUnreadChatMessages, FSNotifyUnreadIMMessages, FSIMTabNameFormat, FSTypingChevronPrefix,
 *     FSChatWindow, FSIMOpacity, FSImActiveOpacityOverride, ChatHistoryTornOff, ContactsTornOff,
 *     FSAutoOrderIMTabs, FSAutoOrderIMTabsPriorities, FSAutoOrderIMTabsAtTop, FSShowConversationVoiceStateIndicator,
 *     FSUsePrettyEmojiButton, FSPrettyEmojiButtonCode, FSUseBWEmojis, FSUseEmojiBW, SysinfoButtonInIM,
 *     FSShowChatType, FSShowChatChannel, FSNearbyChatbar, FSUseSingleLineChatEntry, CFWindowStates
 *     per-account: FSKeywordColor, FSKeywordChangeColor (applied in "color" already), LogShowHistory
 *   Console/toasts: FSUseNearbyChatConsole, FSShowOnscreenConsole, ChatPersistTime, ChatConsoleFontSize,
 *     ConsoleBufferSize, ConsoleBackgroundOpacity, FSConsoleClassicDrawMode,
 *     NearbyToastLifeTime, NearbyToastFadingTime, ChatBubbleOpacity, UseChatBubbles, FSBubblesHideConsoleAndToasts
 *   Input: FSUseCtrlShout, FSUseShiftWhisper, FSUseAltOOC, FSOOCPrefix, FSOOCPostfix (the library applies them),
 *     CloseChatOnReturn, FSCloseChatOnReturnInMouselook, FSCloseChatOnReturnOnlyBar, FSUnfocusChatHistoryOnReturn,
 *     MainChatbarVisible, AutohideChatBar, ArrowKeysAlwaysMove (send arrow keys to the library when the bar is
 *     empty), LetterKeysAffectsMovementNotFocusChatBar, FSLetterKeysFocusNearbyChatBar, FSChatbarNamePrediction,
 *     ChatAutocompleteGestures, FSChatbarGestureAutoCompleteEnable, AutoReplace (CF-PORT-NEXT: the library's
 *     LLAutoReplace is not applied to renderer text yet), FSTypeDuringEmote, AllowMUpose, PlayChatAnim
 *   Contacts: FSFriendListFullNameFormat, FSFriendListSortOrder, FSFriendListColumnShowUserName,
 *     FSFriendListColumnShowDisplayName, FSFriendListColumnShowFullName, FSFriendListColumnShowPermissions,
 *     FSContactSetsColorizeFriends, FSContactListShowSearch
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_CHAT_MODEL_H
#define CF_CHAT_MODEL_H

#include <functional>
#include <string>
#include <vector>

#include "llchat.h"
#include "llsd.h"
#include "lluuid.h"
#include "v4color.h"

class LLAvatarName;

namespace cf
{
    namespace chat
    {
        // The channels
        extern const std::string CHANNEL;           // "chat"
        extern const std::string CONTACTS_CHANNEL;  // "contacts"

        // Targets
        extern const std::string TARGET_CONVERSATIONS;  // "conversations": the window (fs_im_container)
        extern const std::string TARGET_CONTACTS;       // "contacts" (imcontacts)
        extern const std::string TARGET_NEARBY;         // "nearby" (fs_nearby_chat)
        extern const std::string TARGET_CHATBAR;        // "chatbar" (the bottom chat bar)
        std::string targetOf(const LLUUID& session_id);   // "nearby" for null, else the session id string
        std::string sessionKey(const LLUUID& session_id); // "" for null, else the session id string

        // ---- state the renderer reports ----
        bool isVisible(const std::string& target);     // "visible": the tab's content is on screen
        bool hasFocus(const std::string& target);      // "focus": its input has keyboard focus
        bool isMinimized(const std::string& target);   // "conversations" only: minimized
        bool chatbarHasFocus();                         // the bottom bar has keyboard focus
        bool chatbarIsEmpty();                          // ... and its text is empty (FSNearbyChat::defaultChatBarIsIdle)

        // ---- publishing (library -> renderer) ----
        // A line object from an LLChat (see the header comment); args: the args Firestorm passed with it
        // ("is_local" etc.)
        LLSD lineFromChat(const LLChat& chat, S32 id, const LLSD& args = LLSD());
        void publishLine(const LLUUID& session_id, const LLSD& line, const std::string& text, bool trusted = true);
        void publishHistory(const LLUUID& session_id, const LLSD& lines);
        void publishClear(const LLUUID& session_id);
        void publishSessionRemoved(const LLUUID& session_id);
        void publishTyping(const LLUUID& session_id, const LLUUID& from_id, bool typing);
        void requestOpen(const std::string& target, bool toggle, bool focus, const LLSD& extra = LLSD());
        void requestClose(const std::string& target);
        void flash(const std::string& target, bool on, bool alt = false);
        void requestFocus(const std::string& target);
        // An on-screen line (FSConsoleUtils / the nearby chat toast). mode "console" | "toast".
        void onscreen(const std::string& mode, const LLUUID& session_id, const LLSD& line);
        void chatbar(bool visible, bool focus, const char* prefill);
        void publishColors(bool force);
        std::string colorString(const LLColor4& color);   // "#RRGGBBAA"

        // Windows other work builds: an open request on their channel ("profile", "pay", "map", "group", ...)
        void requestWindow(const std::string& channel, const LLSD& message);
        // LLFloaterAvatarPicker::show() (port/llfloateravatarpicker.h): an "open" on channel "avatar_picker"; returns
        // the picker's request number
        S32 showAvatarPicker(const std::function<void(const uuid_vec_t&, const std::vector<LLAvatarName>&)>& callback,
                             bool allow_multiple, bool close_on_select, bool skip_agent, const std::string& name);

        // A <string> of a floater's XUI file (LLFloater::getString() for floaters that are not built)
        std::string floaterString(const std::string& xml_file, const std::string& name);

        // ---- routing of Firestorm's floater names to the renderer ----
        // fs_im_container, fs_nearby_chat, imcontacts, fs_impanel: the windows the renderer builds
        bool isRendererWindow(const std::string& floater_name);
        // LLFloaterReg::showInstance / toggleInstance / hideInstance / instanceVisible for those names
        void showWindow(const std::string& floater_name, const LLSD& key, bool toggle, bool focus);
        void hideWindow(const std::string& floater_name, const LLSD& key);
        bool windowVisible(const std::string& floater_name, const LLSD& key);

        // ---- the renderer's windows' saved visibility (Firestorm's floater_vis_<name>) ----
        // LLFloater::storeVisibilityControl() for the renderer's windows whose XUI has save_visibility="true"
        // (fs_im_container, fs_nearby_chat, imcontacts, world_map): the per-account floater_vis_<name>. Hosted floaters
        // (the nearby chat and contacts tabs; their tear-off is CF-CUT) always store false (<FS:Zi>). Not stored while
        // quitting (LLFloater::sQuitting) or outside a session (the library outlives sessions: the renderer's windows
        // closing after a logout are not the user's choice).
        void storeVisibility(const std::string& floater_name, bool visible);
        // LLFloaterReg::showInitialVisibleInstances() for the renderer's windows (they are not in LLFloaterReg's build
        // map): every one whose floater_vis_<name> is true is shown, at the same point in the startup sequence
        void showInitialVisibleWindows();

        // ---- life cycle ----
        void init();        // registers the channel handlers (once)
        void loginStarted(); // the per-login models (llstartup.cpp STATE_SEED_CAP_GRANTED, see cf_session.cpp)
        void logout();      // every session goes away; "reset" to the renderer
        void shutdown();    // library shutdown: the seams that observe singletons go first
    }
}

#endif // CF_CHAT_MODEL_H
