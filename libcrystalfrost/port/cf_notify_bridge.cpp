/*
 * libcrystalfrost - the notification bridge (see cf_notify_bridge.h).
 *
 * Description of a window (CF_EVENT_NOTIFICATION, code 0, json), built from the LLNotification as Firestorm's
 * panels read it:
 *   "id"           the notification id
 *   "kind"         "script" (a script floater: LLScriptFloater), "toast" (a toast in the notification channel) or
 *                  "alert" (an alert dialog, LLToastAlertPanel in the alert channel; centred)
 *   "modal"        alerts: an alertmodal (the rest of the UI waits for it)
 *   "name", "type" the notification's template name and type ("notify", "offer", ...)
 *   "object_type"  script floaters: "dialog", "load_url", "give_inventory" (LLScriptFloaterManager::getObjectType)
 *   "textbox"      true: an llTextBox (LLScriptFloater::isScriptTextbox): a text field with submit and ignore
 *   "script_dialog" true: an llDialog (ScriptDialog/ScriptDialogGroup): its buttons are the script's, rows of 3
 *   "title"        script floaters: LLScriptFloaterManager::getObjectName(); toasts: the template's label
 *   "message"      [{"t": text, "u": url (absent: plain text)}]: the message with Firestorm's URL labels
 *                  (LLUrlRegistry: names, <nolink>, SLURLs); republished when a name resolves
 *   "footer"       same shape, the template's footer (when it has one)
 *   "caution"      priority high or critical (LLToastNotifyPanel's caution style)
 *   "trusted"      the content is trusted (false for LoadWebPage; links from it are not trusted)
 *   "buttons"      [{"name", "text", "index", "default", "enabled", "small"}] in the form's order. "small": an
 *                  llDialog's Ignore (-1) / Block (-2) buttons, which sit apart at the bottom. A Block button
 *                  Firestorm hides (FSRemoveScriptBlockButton, or the dialog's object is the user's own) is left
 *                  out. A form without buttons gets the default OK button ("name": ""); an alert without buttons
 *                  gets the implicit close button ("name": "close").
 *   "checkbox"     {"text"}: the form's check box (LLCheckBoxToastPanel::setCheckBoxes), unchecked
 *   "field"        alerts: {"name", "value", "password", "max_chars", "allow_emoji"}: the form's line editor; its text
 *                  goes with the button answer ("text")
 *   "object_id", "owner_id", "chat_channel"  from the payload, when present
 *   "can_fade"     toasts: fades after its lifetime (LLToast::Params::can_fade)
 *   "force_show"   toasts: shown even in Do Not Disturb
 *   "persist"      the notification persists across sessions
 *   "im"           IM toasts ("IMToast", LLIMHandler): {"from", "from_id", "session_id", "session_type", "time"};
 *                  the title is the sender. Its Respond button opens the IM window (the notification's functor).
 * CF_EVENT_NOTIFICATION code 1 (text = id): the window goes away.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "cf_notify_bridge.h"

#include <map>

#include "llchannelmanager.h"
#include "lllslconstants.h"
#include "llnotifications.h"
#include "llscreenchannel.h"
#include "llscriptfloater.h"
#include "lltoast.h"
#include "lltrans.h"
#include "llurlaction.h"
#include "llurlregistry.h"
#include "llviewercontrol.h"
#include "llweb.h"

using namespace LLNotificationsUI;

namespace cf
{
    namespace notify
    {
        namespace
        {
            enum class WindowKind { Script, Toast, Alert };

            struct Window
            {
                WindowKind                      kind = WindowKind::Script;
                LLHandle<LLScreenChannelBase>   channel;            // toasts: the channel holding the toast
                bool                            canFade = true;
                bool                            forceShow = false;
                bool                            modal = false;      // alerts: an alertmodal
                bool                            dirty = false;      // a name in the message resolved: republish
            };

            std::map<LLUUID, Window> sWindows;
            std::vector<Outgoing> sOutgoing;

            void onLabelChanged(const LLUUID& id)
            {
                auto it = sWindows.find(id);
                if (it != sWindows.end())
                {
                    it->second.dirty = true;
                }
            }

            // LLTextBase::appendTextImpl's URL pass: the text before each URL, then its label (and the query part)
            LLSD segments(const std::string& source, const LLUUID& id, bool trusted)
            {
                LLSD out = LLSD::emptyArray();
                std::string text = source;
                LLUrlMatch match;
                while (!text.empty() && LLUrlRegistry::instance().findUrl(text, match,
                                                                          boost::bind(&onLabelChanged, id), trusted))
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

            const char* objectTypeName(LLScriptFloaterManager::EObjectType type)
            {
                switch (type)
                {
                case LLScriptFloaterManager::OBJ_SCRIPT:            return "dialog";
                case LLScriptFloaterManager::OBJ_LOAD_URL:          return "load_url";
                case LLScriptFloaterManager::OBJ_GIVE_INVENTORY:    return "give_inventory";
                default:                                            return "";
                }
            }

            // LLCheckBoxToastPanel::setCheckBoxes(): which check box the form has, if any (its if/else chains as
            // Firestorm has them)
            std::string checkBoxText(const LLNotificationPtr& notification)
            {
                std::string text;
                LLNotificationFormPtr form = notification->getForm();
                if (form->getIgnoreType() == LLNotificationForm::IGNORE_CHECKBOX_ONLY)
                {
                    std::string ignore_message = form->getIgnoreMessage();
                    if (ignore_message.empty())
                    {
                        ignore_message = LLNotifications::instance().getGlobalString("alwayschoose");
                    }
                    text = ignore_message;
                }
                else if (form->getIgnoreType() == LLNotificationForm::IGNORE_WITH_DEFAULT_RESPONSE)
                {
                    text = LLNotifications::instance().getGlobalString("skipnexttime");
                }
                if (form->getIgnoreType() == LLNotificationForm::IGNORE_WITH_DEFAULT_RESPONSE_SESSION_ONLY)
                {
                    text = LLNotifications::instance().getGlobalString("skipnexttimesessiononly");
                }
                else if (form->getIgnoreType() == LLNotificationForm::IGNORE_WITH_LAST_RESPONSE)
                {
                    text = LLNotifications::instance().getGlobalString("alwayschoose");
                }
                return text;
            }

            LLSD describe(const LLNotificationPtr& notification, const Window& window)
            {
                const LLUUID& id = notification->getID();
                const std::string name = notification->getName();
                const LLSD& payload = notification->getPayload();
                const bool is_script = window.kind == WindowKind::Script;
                const bool is_alert = window.kind == WindowKind::Alert;
                const bool is_tip = notification->getType() == "notifytip";
                // LLToastNotifyPanel::init()
                const bool is_script_dialog = (name == "ScriptDialog" || name == "ScriptDialogGroup");
                const bool is_content_trusted = (name != "LoadWebPage");
                const bool textbox = is_script && LLScriptFloater::isScriptTextbox(notification);

                LLSD d;
                d["id"] = id.asString();
                d["kind"] = is_script ? "script" : (is_alert ? "alert" : "toast");
                // An IM toast (LLIMHandler: "IMToast"): LLToastIMPanel shows the sender as its header, then the text
                if (name == "IMToast")
                {
                    const LLSD& subst = notification->getSubstitutions();
                    LLSD im;
                    im["from"] = subst["FROM"];
                    im["from_id"] = subst["FROM_ID"];
                    im["session_id"] = subst["SESSION_ID"];
                    im["session_type"] = subst["SESSION_TYPE"];
                    im["time"] = subst["TIME"];
                    d["im"] = im;
                }
                d["modal"] = window.modal;
                d["name"] = name;
                d["type"] = notification->getType();
                d["trusted"] = is_content_trusted;
                d["caution"] = notification->getPriority() >= NOTIFICATION_PRIORITY_HIGH;
                if (is_script)
                {
                    d["object_type"] = objectTypeName(LLScriptFloaterManager::getObjectType(id));
                    d["title"] = LLScriptFloaterManager::getObjectName(id);
                }
                else if (name == "IMToast")
                {
                    d["title"] = notification->getSubstitutions()["FROM"];   // LLToastIMPanel's header: the sender
                }
                else
                {
                    d["title"] = notification->getLabel();
                }
                d["textbox"] = textbox;
                d["script_dialog"] = is_script_dialog;
                d["message"] = segments(notification->getMessage(), id, is_content_trusted);
                const std::string footer = notification->getFooter();
                if (!footer.empty())
                {
                    d["footer"] = segments(footer, id, is_content_trusted);
                }

                // the buttons LLToastNotifyPanel::init() creates, with updateButtonsLayout()'s Block rule
                LLSD buttons = LLSD::emptyArray();
                if (is_alert)
                {
                    // LLToastAlertPanel's constructor: every button, the line editor, the implicit close button
                    LLSD form_sd = notification->getForm()->asLLSD();
                    for (LLSD::array_const_iterator it = form_sd.beginArray(); it != form_sd.endArray(); ++it)
                    {
                        std::string type = (*it)["type"].asString();
                        if (type == "button")
                        {
                            LLSD button;
                            button["name"] = (*it)["name"].asString();
                            button["text"] = (*it)["text"].asString();
                            button["index"] = (*it)["index"].asInteger();
                            button["default"] = (*it)["default"].asBoolean();
                            button["enabled"] = true;
                            button["small"] = false;
                            buttons.append(button);
                        }
                        else if (type == "text" || type == "password")
                        {
                            LLSD field;
                            field["name"] = (*it)["name"].asString();
                            field["value"] = (*it)["value"].asString();
                            field["password"] = type == "password";
                            field["max_chars"] = (*it)["max_length_chars"].asInteger();
                            field["allow_emoji"] = (*it)["allow_emoji"].asBoolean();
                            d["field"] = field;
                        }
                    }
                    if (buttons.size() == 0)
                    {
                        LLSD button;
                        button["name"] = "close";
                        button["text"] = LLNotifications::instance().getGlobalString("implicitclosebutton");
                        button["index"] = 0;
                        button["default"] = true;
                        button["enabled"] = true;
                        button["small"] = false;
                        buttons.append(button);
                    }
                }
                else if (!is_tip && !textbox)
                {
                    LLNotificationFormPtr form(notification->getForm());
                    const S32 num_options = form->getNumElements();
                    for (S32 i = 0; i < num_options; i++)
                    {
                        LLSD form_element = form->getElement(i);
                        if (form_element["type"].asString() != "button")
                        {
                            // not a button.
                            continue;
                        }
                        if (form_element["name"].asString() == TEXTBOX_MAGIC_TOKEN)
                        {
                            // a textbox pretending to be a button.
                            continue;
                        }
                        const S32 index = form_element["index"].asInteger();
                        // <FS:Ansariel> FIRE-3948: Option to remove the mute button; FIRE-17158: Remove "block" button
                        // for script dialog of own objects
                        if (is_script_dialog && index == -2 &&
                            (gSavedSettings.getBOOL("FSRemoveScriptBlockButton") ||
                             (payload.has("own_object") && payload["own_object"].asBoolean())))
                        {
                            continue;
                        }
                        LLSD button;
                        button["name"] = form_element["name"].asString();
                        button["text"] = form_element["text"].asString();
                        button["index"] = index;
                        button["default"] = form_element["default"].asBoolean();
                        button["enabled"] = !form_element.has("enabled") || form_element["enabled"].asBoolean();
                        button["small"] = is_script_dialog && (index == -1 || index == -2);
                        buttons.append(button);
                    }
                    if (buttons.size() == 0)
                    {
                        // addDefaultButton()
                        LLSD button;
                        button["name"] = "";
                        button["text"] = LLTrans::getString("ok");
                        button["index"] = 0;
                        button["default"] = true;
                        button["enabled"] = true;
                        button["small"] = false;
                        buttons.append(button);
                    }
                }
                d["buttons"] = buttons;

                const std::string check = is_tip ? std::string() : checkBoxText(notification);
                if (!check.empty())
                {
                    d["checkbox"] = LLSD().with("text", check);
                }

                if (payload.has("object_id"))
                {
                    d["object_id"] = payload["object_id"].asUUID().asString();
                }
                if (payload.has("owner_id"))
                {
                    d["owner_id"] = payload["owner_id"].asUUID().asString();
                }
                if (payload.has("chat_channel"))
                {
                    d["chat_channel"] = payload["chat_channel"].asInteger();
                }
                d["can_fade"] = window.kind == WindowKind::Toast && window.canFade;
                d["force_show"] = window.forceShow;
                d["persist"] = notification->isPersistent();
                return d;
            }

            void publish(const LLUUID& id, const Window& window)
            {
                LLNotificationPtr notification = LLNotifications::instance().find(id);
                if (!notification)
                {
                    return;
                }
                Outgoing out;
                out.kind = Kind::Show;
                out.id = id.asString();
                out.desc = describe(notification, window);
                sOutgoing.push_back(std::move(out));
            }

            void close(const LLUUID& id)
            {
                if (sWindows.erase(id) == 0)
                {
                    return;
                }
                Outgoing out;
                out.kind = Kind::Close;
                out.id = id.asString();
                sOutgoing.push_back(std::move(out));
            }

            LLScreenChannel* toastChannel(const Window& window)
            {
                return dynamic_cast<LLScreenChannel*>(window.channel.get());
            }
        }

        void showScriptFloater(const LLUUID& notification_id)
        {
            Window& window = sWindows[notification_id];
            window.kind = WindowKind::Script;
            window.dirty = false;
            publish(notification_id, window);
        }

        void closeScriptFloater(const LLUUID& notification_id)
        {
            auto it = sWindows.find(notification_id);
            if (it != sWindows.end() && it->second.kind == WindowKind::Script)
            {
                close(notification_id);
            }
        }

        void showToast(const LLHandle<LLScreenChannelBase>& channel, const LLToast& toast)
        {
            Window& window = sWindows[toast.getNotificationID()];
            LLScreenChannelBase* base = const_cast<LLHandle<LLScreenChannelBase>&>(channel).get();
            window.kind = base && base->getChannelID() == ALERT_CHANNEL_UUID ? WindowKind::Alert : WindowKind::Toast;
            window.modal = toast.isModal();
            window.channel = channel;
            window.canFade = const_cast<LLToast&>(toast).getCanFade();
            window.forceShow = toast.getForceShow();
            window.dirty = false;
            publish(toast.getNotificationID(), window);
        }

        void removeToast(const LLUUID& notification_id)
        {
            auto it = sWindows.find(notification_id);
            if (it != sWindows.end() && it->second.kind != WindowKind::Script)
            {
                close(notification_id);
            }
        }

        void openUrl(const std::string& url, bool internal)
        {
            Outgoing out;
            out.kind = Kind::OpenUrl;
            out.id = url;
            out.code = internal ? 1 : 0;
            sOutgoing.push_back(std::move(out));
        }

        void flashWindow(F32 seconds)
        {
            Outgoing out;
            out.kind = Kind::Flash;
            out.code = (S32)(seconds * 1000.f);
            sOutgoing.push_back(std::move(out));
        }

        void respond(const LLSD& op)
        {
            const LLUUID id = op["id"].asUUID();
            const std::string action = op["action"].asString();
            auto it = sWindows.find(id);
            if (it == sWindows.end())
            {
                return;     // already gone (answered elsewhere, replaced, or a late click)
            }
            const Window window = it->second;
            LLNotificationPtr notification = LLNotifications::instance().find(id);

            if (action == "close" || action == "faded")
            {
                if (window.kind == WindowKind::Script)
                {
                    // LLScriptFloater::onClose(false)
                    LLScriptFloater::onClose(id);
                    close(id);  // in case the notification was already gone
                }
                else if (LLScreenChannel* channel = toastChannel(window))
                {
                    channel->onToastClosed(id);
                }
                else
                {
                    close(id);
                }
                return;
            }
            if (!notification)
            {
                close(id);
                return;
            }
            if (action == "button" && window.kind == WindowKind::Alert)
            {
                // LLToastAlertPanel::onButtonPressed()
                const std::string button_name = op["name"].asString();
                LLSD response = notification->getResponseTemplate();
                LLSD form_sd = notification->getForm()->asLLSD();
                S32 option_index = 0;
                S32 pressed = -1;
                for (LLSD::array_const_iterator it = form_sd.beginArray(); it != form_sd.endArray(); ++it)
                {
                    std::string type = (*it)["type"].asString();
                    if (type == "button")
                    {
                        if ((*it)["name"].asString() == button_name)
                        {
                            pressed = option_index;
                        }
                        option_index++;
                    }
                    else if (type == "text" || type == "password")
                    {
                        response[(*it)["name"].asString()] = op["text"].asString();
                    }
                }
                if (notification->getForm()->getIgnoreType() != LLNotificationForm::IGNORE_NO)
                {
                    response["ignore"] = notification->isIgnored();
                }
                response[button_name] = true;

                // If we declared a URL and chose the URL option, go to the url
                if (pressed >= 0 && pressed == notification->getURLOption() && !notification->getURL().empty())
                {
                    if (notification->getURLOpenExternally())
                    {
                        LLWeb::loadURLExternal(notification->getURL());
                    }
                    else
                    {
                        LLWeb::loadURL(notification->getURL());
                    }
                }

                notification->respond(response); // new notification reponse
            }
            else if (action == "button")
            {
                // LLToastNotifyPanel::onClickButton(); the default OK button (no name) responds with the template
                const std::string button_name = op["name"].asString();
                LLSD response = notification->getResponseTemplate();
                if (!button_name.empty())
                {
                    response[button_name] = true;
                }
                // this might repost notification with new form data/enabled buttons
                notification->respond(response);
            }
            else if (action == "text")
            {
                // LLToastScriptTextbox::onClickSubmit()
                LLSD response = notification->getResponseTemplate();
                response[TEXTBOX_MAGIC_TOKEN] = op["text"].asString();
                if (response[TEXTBOX_MAGIC_TOKEN].asString().empty())
                {
                    // so we can distinguish between a successfully
                    // submitted blank textbox, and an ignored toast
                    response[TEXTBOX_MAGIC_TOKEN] = true;
                }
                notification->respond(response);
            }
            else if (action == "ignore")
            {
                // LLToastScriptTextbox::onClickIgnore()
                LLSD response = notification->getResponseTemplate();
                notification->respond(response);
            }
            else if (action == "check")
            {
                // LLCheckBoxToastPanel::onCommitCheckbox()
                bool check = op["value"].asBoolean();
                if (notification->getForm()->getIgnoreType() == LLNotificationForm::IGNORE_SHOW_AGAIN)
                {
                    // question was "show again" so invert value to get "ignore"
                    check = !check;
                }
                notification->setIgnored(check);
            }
            else if (action == "link")
            {
                // LLTextBase's link click (LLUrlAction::clickAction with the text's trust)
                LLUrlAction::clickAction(op["url"].asString(), notification->getName() != "LoadWebPage");
            }
        }

        void takeOutgoing(std::vector<Outgoing>& out)
        {
            for (auto& window : sWindows)
            {
                if (window.second.dirty)
                {
                    window.second.dirty = false;
                    publish(window.first, window.second);
                }
            }
            if (sOutgoing.empty())
            {
                return;
            }
            out.insert(out.end(), std::make_move_iterator(sOutgoing.begin()), std::make_move_iterator(sOutgoing.end()));
            sOutgoing.clear();
        }

        void reset()
        {
            std::vector<LLUUID> ids;
            for (auto& window : sWindows)
            {
                ids.push_back(window.first);
            }
            // cancelling runs the handlers' onDelete (the script floater manager and the channels forget them)
            for (const LLUUID& id : ids)
            {
                LLNotificationPtr notification = LLNotifications::instance().find(id);
                if (notification && !notification->isCancelled())
                {
                    LLNotifications::instance().cancel(notification);
                }
            }
            for (const LLUUID& id : ids)
            {
                close(id);
            }
        }
    }
}
