/*
 * libcrystalfrost - in-world sounds for the renderer (see cf_audio.h and "Sounds" in libcrystalfrost.h).
 *
 * The back end of Firestorm's audio engine (LLAudioEngine_Unity, in place of llaudioengine_openal.cpp /
 * llaudioengine_fmodstudio.cpp), and the parts of llvieweraudio.cpp, llstartup.cpp and llappviewer.cpp that drive
 * the engine.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "cf_audio.h"

#include <cmath>
#include <cstddef>
#include <cstring>
#include <fstream>
#include <vector>

#include "libcrystalfrost.h"
#include "cf_event_queue.h"
#include "cf_mpsc.h"
#include "cf_voice.h"

#include "llagent.h"
#include "llagentcamera.h"
#include "llaudioengine.h"
#include "llvoiceclient.h"
#include "llaudiodecodemgr.h"
#include "lldeferredsounds.h"
#include "llframetimer.h"
#include "lllistener.h"
#include "llviewercamera.h"
#include "llviewercontrol.h"
#include "llviewerwindow.h"
#include "llvoavatarself.h"

namespace
{
    // Seconds: the frame time the engine runs on (LLFrameTimer, as its source ages are).
    F64 now()
    {
        return LLFrameTimer::getElapsedSeconds();
    }

    void copy3(float* out, const LLVector3& v)
    {
        out[0] = v.mV[VX];
        out[1] = v.mV[VY];
        out[2] = v.mV[VZ];
    }

    // The listener, as lllistener_openal.cpp keeps it (the roll-off and Doppler factors the back end applies).
    class LLListener_Unity : public LLListener
    {
    public:
        LLListener_Unity() { init(); }
        void setDopplerFactor(F32 factor) override { mDopplerFactor = factor; }
        F32  getDopplerFactor() override { return mDopplerFactor; }
        void setRolloffFactor(F32 factor) override { mRolloffFactor = factor; }
        F32  getRolloffFactor() override { return mRolloffFactor; }
        LLVector3 getVelocity() const { return mVelocity; }

    private:
        F32 mDopplerFactor = 1.f;
        F32 mRolloffFactor = 1.f;
    };

    // A decoded sound (LLAudioBufferOpenAL: alutCreateBufferFromFile(); here the PCM goes to the renderer).
    class LLAudioBufferUnity : public LLAudioBuffer
    {
    public:
        ~LLAudioBufferUnity() override { cleanup(); }

        bool loadWAV(const std::string& filename) override;
        U32 getLength() override { return mFrames * mChannels; }     // in (16-bit) samples, as OpenAL's

        U32 id() const { return mId; }
        F64 seconds() const { return mRate ? (F64)mFrames / (F64)mRate : 0.0; }

    private:
        void cleanup();

        U32 mId = 0;
        U32 mChannels = 0;
        U32 mRate = 0;
        U32 mFrames = 0;
    };

    // One of the engine's voices. The playback clock is the channel's own (see cf_audio.h).
    class LLAudioChannelUnity : public LLAudioChannel
    {
    public:
        ~LLAudioChannelUnity() override { cleanup(); }

        // What the renderer is told.
        bool playing() const { return mPlaying; }
        U32  serial() const { return mSerial; }
        F32  offset() const;
        LLAudioBufferUnity* buffer() const { return (LLAudioBufferUnity*)mCurrentBufferp; }
        bool isPlaying() override;      // public here: publish() asks it (a one-shot past its end stops)

    protected:
        void play() override;
        void playSynced(LLAudioChannel* channelp) override;
        void cleanup() override;
        bool updateBuffer() override;
        void update3DPosition() override {}     // read when publishing
        void updateLoop() override;

    private:
        F64  length() const;
        void start(F64 offset);

        bool mPlaying = false;
        bool mLooping = false;
        F64  mStartTime = 0.0;      // now() when the buffer's first sample played (or would have)
        S64  mLastCycle = 0;        // updateLoop(): how many times the buffer had played through
        U32  mSerial = 0;
    };

    U32 sNextBufferId = 1;
    U32 sNextSerial = 1;

    class LLAudioEngine_Unity : public LLAudioEngine
    {
    public:
        bool init(void* userdata, const std::string& app_title) override;
        std::string getDriverName(bool verbose) override { return "Unity"; }
        LLStreamingAudioInterface* createDefaultStreamingAudioImpl() const override { return nullptr; }
        void allocateListener() override
        {
            mListenerp = new LLListener_Unity();
        }
        void idle() override;
        void shutdown() override;

        // CF-PORT-NEXT(AUDIO): the wind noise (LLWindGen, kAUDIO_ENABLE_WIND)
        void updateWind(LLVector3 direction, F32 camera_height_above_water) override {}

        void publish(bool force);
        void stopAll();

    protected:
        LLAudioBuffer* createBuffer() override { return new LLAudioBufferUnity(); }
        LLAudioChannel* createChannel() override { return new LLAudioChannelUnity(); }
        bool initWind() override { return false; }
        void cleanupWind() override {}
        void setInternalGain(F32 gain) override {}     // published (mInternalGain)

    private:
        std::vector<uint8_t> mSent;     // the last CF_EVENT_SOUNDS, offsets zeroed
    };

    // ---- LLAudioBufferUnity -----------------------------------------------------------------------------------

    template <typename T>
    T read_le(const uint8_t* p)
    {
        T value{};
        std::memcpy(&value, p, sizeof(T));
        return value;   // little-endian host (Windows x64)
    }

    bool LLAudioBufferUnity::loadWAV(const std::string& filename)
    {
        cleanup();

        // The decode manager's .dsf files are RIFF WAVE, 16-bit PCM (llaudiodecodemgr.cpp). Read any 16-bit PCM WAVE.
        std::ifstream file(ll_convert_string_to_wide(filename), std::ios::binary);
        if (!file)
        {
            LL_DEBUGS("AudioEngine") << "LLAudioBufferUnity::loadWAV() Error loading " << filename << LL_ENDL;
            return false;
        }
        std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        if (bytes.size() < 12 || std::memcmp(bytes.data(), "RIFF", 4) || std::memcmp(bytes.data() + 8, "WAVE", 4))
        {
            LL_WARNS("AudioEngine") << "LLAudioBufferUnity::loadWAV() Not a WAVE file: " << filename << LL_ENDL;
            return false;
        }
        U32 channels = 0, rate = 0, bits = 0, format = 0;
        const uint8_t* pcm = nullptr;
        size_t pcm_size = 0;
        size_t pos = 12;
        while (pos + 8 <= bytes.size())
        {
            const uint8_t* chunk = bytes.data() + pos;
            size_t size = read_le<U32>(chunk + 4);
            size_t body = pos + 8;
            size = std::min(size, bytes.size() - body);
            if (!std::memcmp(chunk, "fmt ", 4) && size >= 16)
            {
                format = read_le<U16>(chunk + 8);
                channels = read_le<U16>(chunk + 10);
                rate = read_le<U32>(chunk + 12);
                bits = read_le<U16>(chunk + 22);
            }
            else if (!std::memcmp(chunk, "data", 4))
            {
                pcm = bytes.data() + body;
                pcm_size = size;
            }
            pos = body + size + (size & 1);
        }
        if (format != 1 || bits != 16 || channels < 1 || channels > 2 || !rate || !pcm)
        {
            LL_WARNS("AudioEngine") << "LLAudioBufferUnity::loadWAV() Unsupported WAVE (format " << format << ", "
                                    << bits << " bits, " << channels << " channels): " << filename << LL_ENDL;
            return false;
        }

        mId = sNextBufferId++;
        mChannels = channels;
        mRate = rate;
        mFrames = (U32)(pcm_size / (2 * channels));

        cf_sound_buffer header{};
        header.id = mId;
        header.channels = mChannels;
        header.sample_rate = mRate;
        header.frames = mFrames;
        cf::Event event;
        event.type = CF_EVENT_SOUND_BUFFER;
        if (mAudioDatap)
        {
            event.text = mAudioDatap->getID().asString();
        }
        const size_t samples_bytes = (size_t)mFrames * mChannels * 2;
        event.data.resize(sizeof(header) + samples_bytes);
        std::memcpy(event.data.data(), &header, sizeof(header));
        std::memcpy(event.data.data() + sizeof(header), pcm, samples_bytes);
        cf::events().push(std::move(event));
        return true;
    }

    void LLAudioBufferUnity::cleanup()
    {
        if (mId)
        {
            cf::Event event;
            event.type = CF_EVENT_SOUND_BUFFER_RELEASED;
            event.data.resize(sizeof(uint32_t));
            std::memcpy(event.data.data(), &mId, sizeof(uint32_t));
            cf::events().push(std::move(event));
            mId = 0;
        }
        mFrames = 0;
    }

    // ---- LLAudioChannelUnity ----------------------------------------------------------------------------------

    F64 LLAudioChannelUnity::length() const
    {
        return buffer() ? buffer()->seconds() : 0.0;
    }

    F32 LLAudioChannelUnity::offset() const
    {
        const F64 len = length();
        if (!mPlaying || len <= 0.0)
        {
            return 0.f;
        }
        F64 elapsed = llmax(now() - mStartTime, 0.0);
        if (mLooping)
        {
            elapsed = std::fmod(elapsed, len);
        }
        return (F32)llmin(elapsed, len);
    }

    void LLAudioChannelUnity::start(F64 offset)
    {
        mPlaying = true;
        mStartTime = now() - offset;
        mLastCycle = 0;
        mSerial = sNextSerial++;
    }

    // llaudioengine_openal.cpp LLAudioChannelOpenAL::play()
    void LLAudioChannelUnity::play()
    {
        if (!mCurrentBufferp)
        {
            return;
        }

        if (!isPlaying())
        {
            start(0.0);
            getSource()->setPlayedOnce(true);
        }
    }

    // llaudioengine_openal.cpp LLAudioChannelOpenAL::playSynced(): start (or seek) at the master's offset
    void LLAudioChannelUnity::playSynced(LLAudioChannel* channelp)
    {
        if (channelp && mCurrentBufferp)
        {
            LLAudioChannelUnity* masterchannelp = (LLAudioChannelUnity*)channelp;
            if (masterchannelp->mPlaying)
            {
                F64 master_offset = masterchannelp->offset();
                LL_INFOS() << "Syncing with master at " << master_offset << "sec" << LL_ENDL;
                const F64 len = length();
                start(len > 0.0 ? std::fmod(master_offset, len) : 0.0);
                getSource()->setPlayedOnce(true);
                return;
            }
        }
        play();
    }

    // llaudioengine_openal.cpp LLAudioChannelOpenAL::cleanup(): stop, no buffer
    void LLAudioChannelUnity::cleanup()
    {
        mPlaying = false;
        mCurrentBufferp = NULL;
    }

    // AL_SOURCE_STATE == AL_PLAYING: a loop plays until stopped, a one-shot until its buffer ends.
    bool LLAudioChannelUnity::isPlaying()
    {
        if (mPlaying && !mLooping && now() - mStartTime >= length())
        {
            mPlaying = false;
        }
        return mPlaying;
    }

    // llaudioengine_openal.cpp LLAudioChannelOpenAL::updateBuffer()
    bool LLAudioChannelUnity::updateBuffer()
    {
        if (!mCurrentSourcep)
        {
            // This channel isn't associated with any source, nothing
            // to be updated
            return false;
        }

        if (LLAudioChannel::updateBuffer())
        {
            // Base class update returned true, which means that we need to actually
            // set up the source for a different buffer (alSourcei(AL_BUFFER) on a stopped source).
            mPlaying = false;
            mLastCycle = 0;
        }

        if (mCurrentSourcep)
        {
            // AL_LOOPING: turning it off lets the current pass play out
            const bool loop = mCurrentSourcep->isLoop();
            if (loop != mLooping)
            {
                if (mPlaying && !loop)
                {
                    const F64 len = length();
                    if (len > 0.0)
                    {
                        mStartTime = now() - std::fmod(llmax(now() - mStartTime, 0.0), len);
                    }
                }
                mLooping = loop;
            }
        }

        return true;
    }

    // llaudioengine_openal.cpp LLAudioChannelOpenAL::updateLoop(): looped when the play position went backwards
    void LLAudioChannelUnity::updateLoop()
    {
        if (!mPlaying || !mLooping)
        {
            return;
        }
        const F64 len = length();
        if (len <= 0.0)
        {
            return;
        }
        const S64 cycle = (S64)(llmax(now() - mStartTime, 0.0) / len);
        if (cycle > mLastCycle)
        {
            mLoopedThisFrame = true;
        }
        mLastCycle = cycle;
    }

    // ---- LLAudioEngine_Unity ----------------------------------------------------------------------------------

    bool LLAudioEngine_Unity::init(void* userdata, const std::string& app_title)
    {
        LL_INFOS("AudioEngine") << "Initializing the Unity audio back end" << LL_ENDL;
        if (!LLAudioEngine::init(userdata, app_title))
        {
            return false;
        }
        // llaudioengine_openal.cpp init(): the decode manager's start-up (its work queues are the library's)
        LL_INFOS("AudioEngine") << "LLAudioEngine_Unity::init() Unity audio successfully initialized" << LL_ENDL;
        return true;
    }

    void LLAudioEngine_Unity::idle()
    {
        LLAudioEngine::idle();
        publish(false);
    }

    void LLAudioEngine_Unity::shutdown()
    {
        LLAudioEngine::shutdown();
        stopAll();
        delete mListenerp;
        mListenerp = NULL;
    }

    void LLAudioEngine_Unity::stopAll()
    {
        if (!mSent.empty())
        {
            cf_sounds header{};
            cf::Event event;
            event.type = CF_EVENT_SOUNDS;
            event.data.resize(sizeof(header));
            std::memcpy(event.data.data(), &header, sizeof(header));
            cf::events().push(std::move(event));
            mSent.clear();
        }
    }

    void LLAudioEngine_Unity::publish(bool force)
    {
        LLListener_Unity* listener = (LLListener_Unity*)mListenerp;
        if (!listener)
        {
            return;
        }

        // Global positions, as floats (setListener(), LLAudioSource::getPositionGlobal() rounded by setVec): to agent
        // space by the agent region's origin.
        const LLVector3d origin = gAgent.getRegion() ? gAgent.getPosGlobalFromAgent(LLVector3::zero) : LLVector3d::zero;
        auto to_agent = [&origin](const LLVector3d& global)
        {
            LLVector3 global_f;
            global_f.setVec(global);
            return LLVector3(LLVector3d(global_f) - origin);
        };

        cf_sounds header{};
        copy3(header.listener_position, to_agent(LLVector3d(listener->getPosition())));
        copy3(header.listener_velocity, listener->getVelocity());
        copy3(header.listener_at, listener->getAt());
        copy3(header.listener_up, listener->getUp());
        header.gain = mInternalGain;
        header.rolloff = listener->getRolloffFactor();
        header.doppler = listener->getDopplerFactor();
        static LLCachedControl<S32> ear_location(gSavedSettings, "MediaSoundsEarLocation", 0);
        header.flags = ear_location() == 0 ? CF_SOUNDS_LISTENER_CAMERA : 0;

        std::vector<cf_sound_voice> voices;
        for (S32 i = 0; i < LL_MAX_AUDIO_CHANNELS; ++i)
        {
            LLAudioChannelUnity* channelp = (LLAudioChannelUnity*)mChannels[i];
            if (!channelp || !channelp->isPlaying() || !channelp->buffer() || !channelp->getSource())
            {
                continue;
            }
            LLAudioSource* sourcep = channelp->getSource();
            cf_sound_voice voice{};
            voice.voice = (uint32_t)i;
            voice.buffer = channelp->buffer()->id();
            voice.serial = channelp->serial();
            voice.flags = (sourcep->isLoop() ? CF_SOUND_VOICE_LOOP : 0)
                        | (sourcep->isForcedPriority() ? CF_SOUND_VOICE_RELATIVE : 0);
            // llaudioengine_openal.cpp update3DPosition(): AL_GAIN = source gain x secondary gain
            voice.gain = sourcep->getGain() * channelp->getSecondaryGain();
            if (!sourcep->isForcedPriority())
            {
                copy3(voice.position, to_agent(sourcep->getPositionGlobal()));
                copy3(voice.velocity, sourcep->getVelocity());
            }
            voice.type = (uint32_t)sourcep->getType();
            voices.push_back(voice);
        }
        header.count = (int32_t)voices.size();

        cf::Event event;
        event.type = CF_EVENT_SOUNDS;
        event.data.resize(sizeof(header) + voices.size() * sizeof(cf_sound_voice));
        std::memcpy(event.data.data(), &header, sizeof(header));
        if (!voices.empty())
        {
            std::memcpy(event.data.data() + sizeof(header), voices.data(), voices.size() * sizeof(cf_sound_voice));
        }

        // Unchanged but for the time playing voices advanced by: not sent.
        std::vector<uint8_t> compare = event.data;
        for (size_t v = 0; v < voices.size(); ++v)
        {
            float zero = 0.f;
            std::memcpy(compare.data() + sizeof(header) + v * sizeof(cf_sound_voice) + offsetof(cf_sound_voice, offset),
                        &zero, sizeof(float));
        }
        if (!force && compare == mSent)
        {
            return;
        }
        mSent = std::move(compare);

        // Each playing voice's offset as of now.
        for (size_t v = 0; v < voices.size(); ++v)
        {
            LLAudioChannelUnity* channelp = (LLAudioChannelUnity*)mChannels[voices[v].voice];
            float offset = channelp->offset();
            std::memcpy(event.data.data() + sizeof(header) + v * sizeof(cf_sound_voice) + offsetof(cf_sound_voice, offset),
                        &offset, sizeof(float));
        }
        cf::events().push(std::move(event));
    }

    LLAudioEngine_Unity* engine()
    {
        return (LLAudioEngine_Unity*)gAudiop;
    }
}

namespace cf
{
    namespace audio
    {
        void create()
        {
            // llstartup.cpp STATE_FIRST: "Init audio, which may be needed for prefs dialog or audio cues in connection UI."
            if (false == gSavedSettings.getBOOL("NoAudio"))
            {
                delete gAudiop;
                gAudiop = NULL;

                gAudiop = (LLAudioEngine *) new LLAudioEngine_Unity();

                if (gAudiop)
                {
                    void* window_handle = NULL;
                    if (gAudiop->init(window_handle, "libcrystalfrost"))
                    {
                        // CF-CUT(AUDIO): streaming audio (createDefaultStreamingAudioImpl(), LLStreamingAudio_MediaPlugins):
                        //                not yet ported
                        // <FS:Ansariel> Output device selection: the renderer's (FSOutputDeviceUUID is not applied)

                        gAudiop->setMuted(true);
                    }
                    else
                    {
                        LL_WARNS("AppInit") << "Unable to initialize audio engine" << LL_ENDL;
                        delete gAudiop;
                        gAudiop = NULL;
                    }
                }
            }

            LL_INFOS("AppInit") << "Audio Engine Initialized." << LL_ENDL;
        }

        void destroy()
        {
            // llappviewer.cpp LLAppViewer::cleanup()
            if (gAudiop)
            {
                // CF-CUT(AUDIO): gAudiop->stopInternetStream() (no streaming audio)
                gAudiop->shutdown();

                delete gAudiop;
                gAudiop = NULL;
            }
        }

        void initAudio()
        {
            init_audio();
        }

        // ---- UI sounds: Firestorm decides, the renderer plays ----------------------------------------------------
        //
        // llui's audio callbacks (llappviewer.cpp ui_audio_callback / deferred_ui_audio_callback) triggered a UI
        // source in the engine. Here they tell the renderer instead (CF_EVENT_UI_SOUND), with the gain the engine
        // would have played it at; the renderer keeps the decoded sounds it asked for (cf_request_ui_sound).

        namespace
        {
            struct UiSoundRequest
            {
                LLUUID id;
                F64 started = 0.0;
                bool preloaded = false;
            };
            cf::MpscList<LLUUID> sUiSoundRequests;       // cf_request_ui_sound(), any thread
            std::vector<UiSoundRequest> sUiSoundPending; // library thread
            constexpr F64 UI_SOUND_TIMEOUT = 60.0;

            // llaudioengine.cpp LLAudioEngine::triggerSound() + the channel gains: source gain 1.0 x the UI secondary
            // gain (audio_update_volume: MuteUI ? 0 : AudioLevelUI) x the master gain (AudioLevelMaster; MuteAudio
            // mutes the engine)
            F32 uiGain()
            {
                if (!gAudiop || gAudiop->getMuted())
                {
                    return 0.f;
                }
                static LLCachedControl<bool> mute_ui(gSavedSettings, "MuteUI");
                static LLCachedControl<F32> al_ui(gSavedSettings, "AudioLevelUI");
                static LLCachedControl<F32> master_volume(gSavedSettings, "AudioLevelMaster");
                return llclamp((mute_ui() ? 0.f : (F32)al_ui()) * (F32)master_volume(), 0.f, 1.f);
            }

            void answerUiSound(const LLUUID& id, const std::vector<uint8_t>* bytes)
            {
                cf::Event event;
                event.type = CF_EVENT_UI_SOUND_DATA;
                event.text = id.asString();
                event.code = 1;
                if (bytes && bytes->size() >= 12 && !std::memcmp(bytes->data(), "RIFF", 4)
                    && !std::memcmp(bytes->data() + 8, "WAVE", 4))
                {
                    // the decode manager's .dsf: RIFF WAVE, 16-bit PCM (read as LLAudioBufferUnity::loadWAV does)
                    U32 channels = 0, rate = 0, bits = 0, format = 0;
                    const uint8_t* pcm = nullptr;
                    size_t pcm_size = 0, pos = 12;
                    while (pos + 8 <= bytes->size())
                    {
                        const uint8_t* chunk = bytes->data() + pos;
                        size_t size = read_le<U32>(chunk + 4);
                        const size_t body = pos + 8;
                        size = std::min(size, bytes->size() - body);
                        if (!std::memcmp(chunk, "fmt ", 4) && size >= 16)
                        {
                            format = read_le<U16>(chunk + 8);
                            channels = read_le<U16>(chunk + 10);
                            rate = read_le<U32>(chunk + 12);
                            bits = read_le<U16>(chunk + 22);
                        }
                        else if (!std::memcmp(chunk, "data", 4))
                        {
                            pcm = bytes->data() + body;
                            pcm_size = size;
                        }
                        pos = body + size + (size & 1);
                    }
                    if (format == 1 && bits == 16 && channels >= 1 && channels <= 2 && rate && pcm)
                    {
                        cf_sound_buffer header{};
                        header.id = 0;
                        header.channels = channels;
                        header.sample_rate = rate;
                        header.frames = (U32)(pcm_size / (2 * channels));
                        const size_t samples_bytes = (size_t)header.frames * channels * 2;
                        event.data.resize(sizeof(header) + samples_bytes);
                        std::memcpy(event.data.data(), &header, sizeof(header));
                        std::memcpy(event.data.data() + sizeof(header), pcm, samples_bytes);
                        event.code = 0;
                    }
                }
                if (event.code)
                {
                    LL_WARNS("AudioEngine") << "UI sound " << id << " could not be fetched or decoded" << LL_ENDL;
                }
                cf::events().push(std::move(event));
            }

            void tickUiSounds()
            {
                sUiSoundRequests.drain([](LLUUID& id)
                {
                    for (const UiSoundRequest& r : sUiSoundPending)
                    {
                        if (r.id == id) return;
                    }
                    UiSoundRequest r;
                    r.id = id;
                    r.started = LLFrameTimer::getTotalSeconds();
                    sUiSoundPending.push_back(r);
                });
                if (sUiSoundPending.empty())
                {
                    return;
                }
                const F64 now = LLFrameTimer::getTotalSeconds();
                for (size_t i = 0; i < sUiSoundPending.size();)
                {
                    UiSoundRequest& r = sUiSoundPending[i];
                    bool done = false;
                    if (!gAudiop)
                    {
                        answerUiSound(r.id, nullptr);
                        done = true;
                    }
                    else
                    {
                        if (!r.preloaded)
                        {
                            // llaudioengine.cpp preloadSound(): fetch the asset and queue its decode to the cache
                            gAudiop->preloadSound(r.id);
                            r.preloaded = true;
                        }
                        LLAudioData* datap = gAudiop->getAudioData(r.id);
                        if (datap && datap->hasDecodedData())
                        {
                            const std::string path =
                                gDirUtilp->getExpandedFilename(LL_PATH_FS_SOUND_CACHE, r.id.asString()) + ".dsf";
                            std::ifstream file(ll_convert_string_to_wide(path), std::ios::binary);
                            std::vector<uint8_t> bytes;
                            if (file)
                            {
                                bytes.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
                            }
                            answerUiSound(r.id, file ? &bytes : nullptr);
                            done = true;
                        }
                        else if ((datap && datap->hasDecodeFailed()) || now - r.started > UI_SOUND_TIMEOUT)
                        {
                            answerUiSound(r.id, nullptr);
                            done = true;
                        }
                    }
                    if (done)
                    {
                        sUiSoundPending.erase(sUiSoundPending.begin() + i);
                    }
                    else
                    {
                        ++i;
                    }
                }
            }
        }

        void uiSound(const LLUUID& id, bool deferred)
        {
            if (id.isNull())
            {
                return;
            }
            // llaudioengine.cpp triggerSound(): "NaCl - Do not load silent sounds."
            const F32 gain = uiGain();
            if (gain < FLT_EPSILON * 2)
            {
                return;
            }
            cf::Event event;
            event.type = CF_EVENT_UI_SOUND;
            event.code = 0;
            event.text = id.asString();
            event.json = llformat("{\"gain\":%.4f,\"deferred\":%s}", gain, deferred ? "true" : "false");
            cf::events().push(std::move(event));
        }

        void uiSoundPreload(const LLUUID& id)
        {
            if (id.isNull())
            {
                return;
            }
            cf::Event event;
            event.type = CF_EVENT_UI_SOUND;
            event.code = 2;
            event.text = id.asString();
            cf::events().push(std::move(event));
        }

        void requestUiSound(const char* uuid)
        {
            LLUUID id;
            if (uuid && LLUUID::parseUUID(uuid, &id) && id.notNull())
            {
                sUiSoundRequests.push(std::move(id));
            }
        }

        void idle()
        {
            // llappviewer.cpp LLAppViewer::idle(), "audio update"
            if (gAudiop)
            {
                audio_update_volume(false);
                audio_update_listener();
                audio_update_wind(false);

                // this line actually commits the changes we've made to source positions, etc.
                gAudiop->idle();
            }
            tickUiSounds();
        }

        void reset()
        {
            // The objects' sources went with their objects (LLViewerObject::markDead()); the triggered ones and the
            // preloads end with the session. gAudiop->idle() cleans up the done sources and the renderer is told.
            if (gAudiop)
            {
                gAudiop->setMuted(true);
                gAudiop->idle();
                engine()->stopAll();
            }
        }
    }
}

// ---- llvieweraudio.cpp ------------------------------------------------------------------------------------------

void init_audio()
{
    if (!gAudiop)
    {
        LL_WARNS() << "Failed to create an appropriate Audio Engine" << LL_ENDL;
        return;
    }
    LLVector3d lpos_global = gAgentCamera.getCameraPositionGlobal();
    LLVector3 lpos_global_f;

    lpos_global_f.setVec(lpos_global);

    gAudiop->setListener(lpos_global_f,
                          LLVector3::zero,  // LLViewerCamera::getInstance()->getVelocity(),    // !!! BUG need to replace this with smoothed velocity!
                          LLViewerCamera::getInstance()->getUpAxis(),
                          LLViewerCamera::getInstance()->getAtAxis());

// load up our initial set of sounds we'll want so they're in memory and ready to be played

    bool mute_audio = gSavedSettings.getBOOL("MuteAudio");

    // libcrystalfrost: the renderer plays the UI sounds, so it is the one that preloads them
    if (!mute_audio && false == gSavedSettings.getBOOL("NoPreload"))
    {
        cf::audio::uiSoundPreload(LLUUID(gSavedSettings.getString("UISndAlert")));
        cf::audio::uiSoundPreload(LLUUID(gSavedSettings.getString("UISndBadKeystroke")));
        //cf::audio::uiSoundPreload(LLUUID(gSavedSettings.getString("UISndChatFromObject")));
        cf::audio::uiSoundPreload(LLUUID(gSavedSettings.getString("UISndClick")));
        cf::audio::uiSoundPreload(LLUUID(gSavedSettings.getString("UISndClickRelease")));
        cf::audio::uiSoundPreload(LLUUID(gSavedSettings.getString("UISndHealthReductionF")));
        cf::audio::uiSoundPreload(LLUUID(gSavedSettings.getString("UISndHealthReductionM")));
        //cf::audio::uiSoundPreload(LLUUID(gSavedSettings.getString("UISndIncomingChat")));
        //cf::audio::uiSoundPreload(LLUUID(gSavedSettings.getString("UISndIncomingIM")));
        //cf::audio::uiSoundPreload(LLUUID(gSavedSettings.getString("UISndInvApplyToObject")));
        cf::audio::uiSoundPreload(LLUUID(gSavedSettings.getString("UISndInvalidOp")));
        //cf::audio::uiSoundPreload(LLUUID(gSavedSettings.getString("UISndInventoryCopyToInv")));
        cf::audio::uiSoundPreload(LLUUID(gSavedSettings.getString("UISndMoneyChangeDown")));
        cf::audio::uiSoundPreload(LLUUID(gSavedSettings.getString("UISndMoneyChangeUp")));
        //cf::audio::uiSoundPreload(LLUUID(gSavedSettings.getString("UISndObjectCopyToInv")));
        cf::audio::uiSoundPreload(LLUUID(gSavedSettings.getString("UISndObjectCreate")));
        cf::audio::uiSoundPreload(LLUUID(gSavedSettings.getString("UISndObjectDelete")));
        cf::audio::uiSoundPreload(LLUUID(gSavedSettings.getString("UISndObjectRezIn")));
        cf::audio::uiSoundPreload(LLUUID(gSavedSettings.getString("UISndObjectRezOut")));
        cf::audio::uiSoundPreload(LLUUID(gSavedSettings.getString("UISndSnapshot")));
        //cf::audio::uiSoundPreload(LLUUID(gSavedSettings.getString("UISndStartAutopilot")));
        //cf::audio::uiSoundPreload(LLUUID(gSavedSettings.getString("UISndStartFollowpilot")));
        cf::audio::uiSoundPreload(LLUUID(gSavedSettings.getString("UISndStartIM")));
        //cf::audio::uiSoundPreload(LLUUID(gSavedSettings.getString("UISndStopAutopilot")));
        cf::audio::uiSoundPreload(LLUUID(gSavedSettings.getString("UISndTeleportOut")));
        //cf::audio::uiSoundPreload(LLUUID(gSavedSettings.getString("UISndTextureApplyToObject")));
        //cf::audio::uiSoundPreload(LLUUID(gSavedSettings.getString("UISndTextureCopyToInv")));
        cf::audio::uiSoundPreload(LLUUID(gSavedSettings.getString("UISndTyping")));
        cf::audio::uiSoundPreload(LLUUID(gSavedSettings.getString("UISndWindowClose")));
        cf::audio::uiSoundPreload(LLUUID(gSavedSettings.getString("UISndWindowOpen")));
        cf::audio::uiSoundPreload(LLUUID(gSavedSettings.getString("UISndRestart")));
        cf::audio::uiSoundPreload(LLUUID(gSavedSettings.getString("UISndChatMention")));
        cf::audio::uiSoundPreload(LLUUID(gSavedSettings.getString("UISndRestartOpenSim"))); // <FS:Ansariel> Preload OpenSim restart sound
        cf::audio::uiSoundPreload(LLUUID(gSavedSettings.getString("UISndScriptFloaterOpen"))); // <FS:PP> Separate sound for opening script dialogs
        cf::audio::uiSoundPreload(LLUUID(gSavedSettings.getString("UISndScriptFloaterClose"))); // <FS:Zi> Separate sound for closing script dialogs
        // <FS:Zi> Pie menu
        cf::audio::uiSoundPreload(LLUUID(gSavedSettings.getString("UISndPieMenuAppear")));
        cf::audio::uiSoundPreload(LLUUID(gSavedSettings.getString("UISndPieMenuHide")));
        cf::audio::uiSoundPreload(LLUUID(gSavedSettings.getString("UISndPieMenuSliceHighlight0")));
        cf::audio::uiSoundPreload(LLUUID(gSavedSettings.getString("UISndPieMenuSliceHighlight1")));
        cf::audio::uiSoundPreload(LLUUID(gSavedSettings.getString("UISndPieMenuSliceHighlight2")));
        cf::audio::uiSoundPreload(LLUUID(gSavedSettings.getString("UISndPieMenuSliceHighlight3")));
        cf::audio::uiSoundPreload(LLUUID(gSavedSettings.getString("UISndPieMenuSliceHighlight4")));
        cf::audio::uiSoundPreload(LLUUID(gSavedSettings.getString("UISndPieMenuSliceHighlight5")));
        cf::audio::uiSoundPreload(LLUUID(gSavedSettings.getString("UISndPieMenuSliceHighlight6")));
        cf::audio::uiSoundPreload(LLUUID(gSavedSettings.getString("UISndPieMenuSliceHighlight7")));
        // </FS:Zi> Pie menu
    }

    audio_update_volume(true);
}

void audio_update_volume(bool force_update)
{
    static LLCachedControl<F32> master_volume(gSavedSettings, "AudioLevelMaster");
    static LLCachedControl<bool> mute_audio_setting(gSavedSettings, "MuteAudio");
    // CF-CUT(AUDIO): MuteWhenMinimized (!gViewerWindow->getActive()): the window is the renderer's
    bool mute_audio = mute_audio_setting();

    if (gAudiop)
    {
        // Sound Effects

        gAudiop->setMasterGain (master_volume());

        const F32 AUDIO_LEVEL_DOPPLER = 1.f;
        gAudiop->setDopplerFactor(AUDIO_LEVEL_DOPPLER);

        if(!LLViewerCamera::getInstance()->cameraUnderWater())
        {
            const F32 AUDIO_LEVEL_ROLLOFF = 1.f;
            gAudiop->setRolloffFactor(AUDIO_LEVEL_ROLLOFF);
        }
        else
        {
            const F32 AUDIO_LEVEL_UNDERWATER_ROLLOFF = 5.f;
            gAudiop->setRolloffFactor(AUDIO_LEVEL_UNDERWATER_ROLLOFF);
        }

        bool progress_view_visible = gViewerWindow->getShowProgress();
        gAudiop->setMuted(mute_audio || progress_view_visible);

        //Play any deferred sounds when unmuted
        if(!gAudiop->getMuted())
        {
            LLDeferredSounds::instance().playdeferredSounds();
        }

        if (force_update)
        {
            audio_update_wind(true);
        }

        static LLCachedControl<bool> mute_sounds(gSavedSettings, "MuteSounds");
        static LLCachedControl<bool> mute_ui(gSavedSettings, "MuteUI");
        static LLCachedControl<bool> mute_ambient(gSavedSettings, "MuteAmbient");
        static LLCachedControl<F32> al_sfx(gSavedSettings, "AudioLevelSFX");
        static LLCachedControl<F32> al_ui(gSavedSettings, "AudioLevelUI");
        static LLCachedControl<F32> al_ambient(gSavedSettings, "AudioLevelAmbient");
        // handle secondary gains
        gAudiop->setSecondaryGain(LLAudioEngine::AUDIO_TYPE_SFX,
                                  mute_sounds() ? 0.f : al_sfx());
        gAudiop->setSecondaryGain(LLAudioEngine::AUDIO_TYPE_UI,
                                  mute_ui() ? 0.f : al_ui());
        gAudiop->setSecondaryGain(LLAudioEngine::AUDIO_TYPE_AMBIENT,
                                  mute_ambient() ? 0.f : al_ambient());

        // CF-PORT-NEXT(AUDIO): Streaming Music (LLViewerAudio's fade, setInternetStreamGain)
    }

    // CF-PORT-NEXT(AUDIO): Streaming Media (LLViewerMedia::setVolume)
    // Voice, this is parametric singleton, it gets initialized when ready
    if (LLVoiceClient::instanceExists())
    {
        F32 mute_volume = mute_audio ? 0.0f : 1.0f;
        static LLCachedControl<bool> voice_mute(gSavedSettings, "MuteVoice");
        static LLCachedControl<F32> voice_volume_setting(gSavedSettings, "AudioLevelVoice");
        static LLCachedControl<F32> voice_mic_setting(gSavedSettings, "AudioLevelMic");
        F32 voice_volume = mute_volume * master_volume() * voice_volume_setting();
        LLVoiceClient *voice_inst = LLVoiceClient::getInstance();
        voice_inst->setVoiceVolume(voice_mute() ? 0.f : voice_volume);
        voice_inst->setMicGain(voice_mute() ? 0.f : voice_mic_setting());

        // CF-CUT(AUDIO): MuteWhenMinimized (!gViewerWindow->getActive()): the window is the renderer's, which mutes
        // the mic with CF_VOICE_CMD_MUTE_MIC (client/cf_voice.cpp)
        voice_inst->setMuteMic(cf::voice::micMutedByRenderer());
    }
}

void audio_update_listener()
{
    if (gAudiop)
    {
        // update listener position because agent has moved
        static LLCachedControl<S32> mEarLocation(gSavedSettings, "MediaSoundsEarLocation", 0);
        LLVector3d ear_position;
        switch(mEarLocation)
        {
        case 0:
        default:
            ear_position = gAgentCamera.getCameraPositionGlobal();
            break;

        case 1:
            ear_position = gAgent.getPositionGlobal();
            break;
        }
        LLVector3d lpos_global = ear_position;
        LLVector3 lpos_global_f;
        lpos_global_f.setVec(lpos_global);

        gAudiop->setListener(lpos_global_f,
                             // LLViewerCamera::getInstance()VelocitySmoothed,
                             // LLVector3::zero,
                             gAgent.getVelocity(),    // !!! *TODO: need to replace this with smoothed velocity!
                             LLViewerCamera::getInstance()->getUpAxis(),
                             LLViewerCamera::getInstance()->getAtAxis());
    }
}

void audio_update_wind(bool force_update)
{
    // CF-PORT-NEXT(AUDIO): the wind noise (kAUDIO_ENABLE_WIND: gRelativeWindVec, mMaxWindGain, updateWind())
}
