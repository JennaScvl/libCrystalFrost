/*
 * libcrystalfrost - voice for the renderer (see cf_voice.h and "Voice" in libcrystalfrost.h).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "cf_voice.h"

#include <algorithm>
#include <cstring>
#include <set>
#include <vector>

#include "cf_event_queue.h"
#include "cf_json.h"
#include "cf_latest.h"

#include "llagent.h"
#include "llagentcamera.h"
#include "llavatarnamecache.h"
#include "llmutelist.h"
#include "llviewercontrol.h"
#include "llvoicechannel.h"
#include "llvoiceclient.h"

namespace
{
    struct Published
    {
        cf_voice_state state{};
        std::vector<cf_voice_participant> participants;
    };

    // The network thread writes (idle()), getState() reads (Unity's main thread) through a wait-free triple buffer:
    // the reader never waits on the network thread.
    cf::LatestValue<Published> sPublished;
    U32 sSerial = 0;

    // What was last published / sent, to send only changes (network thread).
    cf_voice_state sLastState{};
    std::vector<cf_voice_participant> sLastParticipants;
    std::set<LLUUID> sLastParticipantIds;
    std::string sLastDevices;
    bool sPublishedOnce = false;

    S32 sLastStatus = -1;
    bool sMicMutedByRenderer = false;

    void push_uuid_event(S32 type, S32 code, const LLUUID& id)
    {
        cf::events().push(type, code, id.asString());
    }

    // LLVoiceChannel::getCurrentVoiceChannel() as cf_voice_channel_kind
    S32 channel_kind()
    {
        LLVoiceChannel* channel = LLVoiceChannel::getCurrentVoiceChannel();
        if (!channel)
        {
            return CF_VOICE_CHANNEL_NONE;
        }
        if (dynamic_cast<LLVoiceChannelProximal*>(channel))
        {
            return CF_VOICE_CHANNEL_SPATIAL;
        }
        if (dynamic_cast<LLVoiceChannelP2P*>(channel))
        {
            return CF_VOICE_CHANNEL_P2P;
        }
        if (dynamic_cast<LLVoiceChannelGroup*>(channel))
        {
            return gAgent.isInGroup(channel->getSessionID()) ? CF_VOICE_CHANNEL_GROUP : CF_VOICE_CHANNEL_ADHOC;
        }
        return CF_VOICE_CHANNEL_NONE;
    }

    class StatusObserver : public LLVoiceClientStatusObserver
    {
    public:
        void onChange(EStatusType status, const LLSD& channelInfo, bool proximal) override
        {
            (void)channelInfo;
            sLastStatus = (S32)status;
            cf_voice_status data{};
            data.status = (int32_t)status;
            data.channel = channel_kind();
            data.proximal = proximal ? 1 : 0;
            cf::Event event;
            event.type = CF_EVENT_VOICE_STATUS;
            event.code = (int32_t)status;
            event.text = LLVoiceClientStatusObserver::status2string(status);
            event.data.resize(sizeof(data));
            std::memcpy(event.data.data(), &data, sizeof(data));
            cf::events().push(std::move(event));
        }
    };
    StatusObserver sObserver;
    bool sObserving = false;

    LLUUID to_uuid(const uint8_t bytes[16])
    {
        LLUUID id;
        std::memcpy(id.mData, bytes, sizeof(id.mData));
        return id;
    }

    // llvoavatar.cpp LLVOAvatar::idleUpdate() / idleUpdateVoiceVisualizer(): whether the avatar's voice visualizer
    // shows (the mouselook test for the agent is the renderer's, whose camera that is; it is applied here too for
    // Firestorm's own camera).
    bool show_indicator(const LLUUID& id)
    {
        LLVoiceClient* voice = LLVoiceClient::getInstance();
        static LLCachedControl<bool> visualizers_in_calls(gSavedSettings, "ShowVoiceVisualizersInCalls", false);
        bool voice_enabled = (visualizers_in_calls || voice->inProximalChannel()) && voice->getVoiceEnabled(id);

        bool render_visualizer = voice_enabled;

        // Don't render the user's own voice visualizer when in mouselook, or when opening the mic is disabled.
        if (id == gAgentID)
        {
            static LLCachedControl<bool> voice_disable_mic(gSavedSettings, "VoiceDisableMic");
            static LLCachedControl<bool> fsShowMyOwnVoiceVisualizer(gSavedSettings, "FSShowMyOwnVoiceVisualizer"); // <FS:PP> FIRE-21210: Don't show my voice visualizer
            if (gAgentCamera.cameraMouselook() || voice_disable_mic || !fsShowMyOwnVoiceVisualizer)
            {
                render_visualizer = false;
            }
        }

        // <FS:Ansariel> FIRE-1916: Hide voice dots over avatars
        static LLCachedControl<bool> voiceVisualizerEnabled(gSavedSettings, "VoiceVisualizerEnabled");
        if (!voiceVisualizerEnabled)
        {
            render_visualizer = false;
        }
        // </FS:Ansariel>
        return render_visualizer;
    }

    void send_devices(LLVoiceClient* voice)
    {
        LLSD devices = LLSD::emptyMap();
        auto list = [](const LLVoiceDeviceList& in)
        {
            LLSD out = LLSD::emptyArray();
            for (const LLVoiceDevice& device : in)
            {
                LLSD entry = LLSD::emptyMap();
                entry["name"] = device.display_name;
                entry["id"] = device.full_name;
                out.append(entry);
            }
            return out;
        };
        devices["capture"] = list(voice->getCaptureDevices());
        devices["render"] = list(voice->getRenderDevices());
        devices["capture_current"] = gSavedSettings.getString("VoiceInputAudioDevice");
        devices["render_current"] = gSavedSettings.getString("VoiceOutputAudioDevice");
        std::string json = cf::to_json(devices);
        if (json != sLastDevices)
        {
            sLastDevices = json;
            cf::events().push(CF_EVENT_VOICE_DEVICES, 0, std::string(), json);
        }
    }

    bool same(const cf_voice_state& a, const cf_voice_state& b)
    {
        return std::memcmp(&a, &b, sizeof(a)) == 0;
    }

    bool same(const std::vector<cf_voice_participant>& a, const std::vector<cf_voice_participant>& b)
    {
        return a.size() == b.size()
            && (a.empty() || std::memcmp(a.data(), b.data(), a.size() * sizeof(cf_voice_participant)) == 0);
    }
}

bool cf::voice::validOp(int32_t op)
{
    return op >= CF_VOICE_CMD_ENABLE && op <= CF_VOICE_CMD_REFRESH_DEVICES;
}

bool cf::voice::micMutedByRenderer()
{
    return sMicMutedByRenderer;
}

void cf::voice::apply(const Command& command)
{
    const bool on = command.value != 0.f;
    switch (command.op)
    {
    case CF_VOICE_CMD_ENABLE:
        // Preferences "Enable voice" (handleVoiceClientPrefsChanged -> LLVoiceClient::updateSettings())
        gSavedSettings.setBOOL("EnableVoiceChat", on);
        return;
    case CF_VOICE_CMD_OPEN_MIC:
        gSavedSettings.setBOOL("PTTCurrentlyEnabled", !on);
        return;
    case CF_VOICE_CMD_MIC_GAIN:
        gSavedSettings.setF32("AudioLevelMic", llclamp(command.value, 0.f, 2.f));
        return;
    case CF_VOICE_CMD_SPEAKER_VOLUME:
        gSavedSettings.setF32("AudioLevelVoice", llclamp(command.value, 0.f, 1.f));
        return;
    case CF_VOICE_CMD_CAPTURE_DEVICE:
        // llpanelvoicedevicesettings.cpp onCommitInputDevice() / apply()
        if (LLVoiceClient::instanceExists())
        {
            LLVoiceClient::getInstance()->setCaptureDevice(command.text);
        }
        gSavedSettings.setString("VoiceInputAudioDevice", command.text);
        return;
    case CF_VOICE_CMD_RENDER_DEVICE:
        // llpanelvoicedevicesettings.cpp onCommitOutputDevice() / apply()
        if (LLVoiceClient::instanceExists())
        {
            LLVoiceClient::getInstance()->setRenderDevice(command.text);
        }
        gSavedSettings.setString("VoiceOutputAudioDevice", command.text);
        return;
    case CF_VOICE_CMD_USER_MUTE:
    {
        // llavataractions.cpp / llpanelpeoplemenus.cpp toggleMuteVoice(): the avatar on / off the mute list for voice
        const LLUUID id = to_uuid(command.id);
        if (id.isNull() || id == gAgentID)
        {
            return;
        }
        LLMuteList* mute_list = LLMuteList::getInstance();
        const bool is_muted = mute_list->isMuted(id, LLMute::flagVoiceChat);
        LLAvatarName av_name;
        std::string name;
        if (LLAvatarNameCache::get(id, &av_name))
        {
            name = av_name.getUserName();
        }
        LLMute mute(id, name, LLMute::AGENT);
        if (on && !is_muted)
        {
            mute_list->add(mute, LLMute::flagVoiceChat);
        }
        else if (!on && is_muted)
        {
            mute_list->remove(mute, LLMute::flagVoiceChat);
        }
        return;
    }
    default:
        break;
    }

    if (!LLVoiceClient::instanceExists())
    {
        return;
    }
    LLVoiceClient* voice = LLVoiceClient::getInstance();
    switch (command.op)
    {
    case CF_VOICE_CMD_PTT:
        // llviewerinput.cpp voice_follow_key / toggle_voice: only while the agent may speak
        if (on && !LLAgent::isActionAllowed("speak"))
        {
            return;
        }
        voice->inputUserControlState(on);
        break;
    case CF_VOICE_CMD_PTT_TOGGLE:
        // llviewerinput.cpp toggle_voice
        if (!LLAgent::isActionAllowed("speak") && !voice->getUserPTTState())
        {
            return;
        }
        voice->toggleUserPTTState();
        break;
    case CF_VOICE_CMD_MUTE_MIC:
        sMicMutedByRenderer = on;
        voice->setMuteMic(on);
        break;
    case CF_VOICE_CMD_USER_VOLUME:
    {
        const LLUUID id = to_uuid(command.id);
        if (id.notNull())
        {
            voice->setUserVolume(id, llclamp(command.value, 0.f, 1.f));
        }
        break;
    }
    case CF_VOICE_CMD_TUNING:
        // llpanelvoicedevicesettings.cpp refresh() / cleanup()
        if (on)
        {
            voice->refreshDeviceLists();
            voice->tuningStart();
        }
        else
        {
            voice->tuningStop();
        }
        break;
    case CF_VOICE_CMD_REFRESH_DEVICES:
        voice->refreshDeviceLists(false);
        break;
    default:
        break;
    }
}

void cf::voice::shutdown()
{
    if (sObserving && LLVoiceClient::instanceExists())
    {
        LLVoiceClient::removeObserver(&sObserver);
    }
    sObserving = false;
}

void cf::voice::idle()
{
    cf_voice_state state{};
    state.status = sLastStatus;
    std::vector<cf_voice_participant> participants;
    std::set<LLUUID> ids;

    static LLCachedControl<F32> mic_gain(gSavedSettings, "AudioLevelMic");
    static LLCachedControl<F32> speaker_volume(gSavedSettings, "AudioLevelVoice");
    state.mic_gain = mic_gain;
    state.speaker_volume = speaker_volume;

    if (LLVoiceClient::instanceExists())
    {
        LLVoiceClient* voice = LLVoiceClient::getInstance();
        if (!sObserving)
        {
            LLVoiceClient::addObserver(&sObserver);
            sObserving = true;
        }

        static LLCachedControl<bool> ptt_enabled(gSavedSettings, "PTTCurrentlyEnabled");
        static LLCachedControl<bool> ptt_toggle(gSavedSettings, "PushToTalkToggle");
        static LLCachedControl<bool> voice_disable_mic(gSavedSettings, "VoiceDisableMic");
        static LLCachedControl<bool> with_dot(gSavedSettings, "FSShowVoiceVisualizerWithDot");

        const bool working = voice->isVoiceWorking();
        const bool ptt_on = voice->getUserPTTState();
        uint32_t flags = 0;
        flags |= voice->voiceEnabled() ? CF_VOICE_ENABLED : 0;
        flags |= working ? CF_VOICE_CONNECTED : 0;
        flags |= voice->inProximalChannel() ? CF_VOICE_IN_SPATIAL : 0;
        flags |= ptt_enabled ? CF_VOICE_PTT_MODE : 0;
        flags |= ptt_toggle ? CF_VOICE_PTT_TOGGLE : 0;
        flags |= ptt_on ? CF_VOICE_PTT_ON : 0;
        // LLVoiceClient::updateMicMuteLogic()
        const bool mic_open = (!ptt_enabled || ptt_on) && !sMicMutedByRenderer && !voice_disable_mic;
        flags |= (working && mic_open) ? CF_VOICE_MIC_OPEN : 0;
        flags |= voice->getIsSpeaking(gAgentID) ? CF_VOICE_SPEAKING : 0;
        const bool tuning = voice->inTuningMode();
        flags |= tuning ? CF_VOICE_TUNING : 0;
        flags |= LLAgent::isActionAllowed("speak") ? CF_VOICE_CAN_SPEAK : 0;
        state.flags = flags;
        state.channel = channel_kind();
        state.power = llclamp(voice->getCurrentPower(gAgentID), 0.f, 1.f);
        state.tuning_level = tuning ? llclamp(voice->tuningGetEnergy() / LLVoiceClient::OVERDRIVEN_POWER_LEVEL, 0.f, 1.f)
                                    : 0.f;

        voice->getParticipantList(ids);
        participants.reserve(ids.size());
        for (const LLUUID& id : ids)
        {
            cf_voice_participant p{};
            std::memcpy(p.avatar_id, id.mData, sizeof(p.avatar_id));
            uint32_t pflags = 0;
            pflags |= voice->getIsSpeaking(id) ? CF_VOICE_PARTICIPANT_SPEAKING : 0;
            pflags |= voice->getOnMuteList(id) ? CF_VOICE_PARTICIPANT_MUTED : 0;
            pflags |= voice->getIsModeratorMuted(id) ? CF_VOICE_PARTICIPANT_MODERATOR_MUTED : 0;
            pflags |= id == gAgentID ? CF_VOICE_PARTICIPANT_SELF : 0;
            pflags |= show_indicator(id) ? CF_VOICE_PARTICIPANT_SHOW_INDICATOR : 0;
            pflags |= with_dot ? CF_VOICE_PARTICIPANT_SHOW_DOT : 0;
            p.flags = pflags;
            p.power = llclamp(voice->getCurrentPower(id), 0.f, 1.f);
            p.volume = voice->getUserVolume(id);
            participants.push_back(p);
        }

        send_devices(voice);
    }
    state.count = (int32_t)participants.size();

    // CF_EVENT_VOICE_PARTICIPANT: who left, then who joined
    for (const LLUUID& id : sLastParticipantIds)
    {
        if (!ids.count(id))
        {
            push_uuid_event(CF_EVENT_VOICE_PARTICIPANT, 0, id);
        }
    }
    for (const LLUUID& id : ids)
    {
        if (!sLastParticipantIds.count(id))
        {
            push_uuid_event(CF_EVENT_VOICE_PARTICIPANT, 1, id);
        }
    }
    sLastParticipantIds = std::move(ids);

    // The snapshot, when anything in it changed
    if (sPublishedOnce && same(state, sLastState) && same(participants, sLastParticipants))
    {
        return;
    }
    sPublishedOnce = true;
    sLastState = state;
    sLastParticipants = participants;

    Published& slot = sPublished.back();
    slot.state = state;
    slot.state.serial = ++sSerial == 0 ? ++sSerial : sSerial;
    slot.participants = std::move(participants);
    sPublished.publish();
}

int32_t cf::voice::getState(cf_voice_state* out, cf_voice_participant* participants, int32_t capacity,
                            uint32_t have_serial)
{
    if (!out)
    {
        return 0;
    }
    // The reader's slot is its own until the next acquire(), which only this function makes.
    const Published* fresh = sPublished.acquire();
    const Published& reader = fresh ? *fresh : *sPublished.current();
    if (reader.state.serial == 0 || reader.state.serial == have_serial)
    {
        return 0;
    }
    *out = reader.state;
    if (participants && capacity > 0)
    {
        const size_t n = std::min((size_t)capacity, reader.participants.size());
        if (n)
        {
            std::memcpy(participants, reader.participants.data(), n * sizeof(cf_voice_participant));
        }
    }
    return 1;
}
