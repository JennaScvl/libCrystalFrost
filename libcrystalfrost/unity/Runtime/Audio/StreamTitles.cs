// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
using System.Collections.Generic;
using CrystalFrost.Runtime.Teleport;

namespace CrystalFrost.Runtime.Audio
{
    internal static class StreamTitleText
    {
        public static string Build(JsonValue metadata)
        {
            string title = string.Empty;
            if (metadata.Has("ARTIST"))
            {
                title = metadata["ARTIST"].AsString() ?? string.Empty;
            }
            if (metadata.Has("TITLE"))
            {
                if (title.Length != 0)
                {
                    title += " - ";
                }
                title += metadata["TITLE"].AsString() ?? string.Empty;
            }
            return title;
        }
    }

    internal sealed class StreamTitleDisplay
    {
        public void initSingleton()
        {
            LLStreamingAudio_FMODSTUDIO impl = ParcelMusicService.gAudiop?.getStreamingAudioImpl();
            if (impl == null)
            {
                return;
            }
            impl.MetadataUpdate += checkMetadata;
            checkMetadata(impl.getCurrentMetadata());
        }

        private void checkMetadata(JsonValue metadata)
        {
            AudioSettings s = ParcelMusicService.gSavedSettings;
            uint ShowStreamMetadata = s.getU32("ShowStreamMetadata", 1);
            bool StreamMetadataAnnounceToChat = s.getBOOL("StreamMetadataAnnounceToChat", false);

            if (ShowStreamMetadata > 0 || StreamMetadataAnnounceToChat)
            {
                string title = StreamTitleText.Build(metadata);

                if (title.Length != 0)
                {
                    if (StreamMetadataAnnounceToChat)
                    {
                        sendStreamTitleToChat(title);
                    }

                    if (ShowStreamMetadata > 1)
                    {
                        ParcelMusicService.ReportToNearbyChat("StreamtitleNowPlaying", JsonValue.Object().Set("TITLE", title));
                    }
                    else if (ShowStreamMetadata == 1 && (metadata.Has("TITLE") || metadata.Has("ARTIST")))
                    {
                        JsonValue substitutions = metadata.Clone();
                        if (!substitutions.Has("TITLE"))
                        {
                            substitutions.Set("TITLE", "");
                        }
                        ParcelMusicService.AddNotification(substitutions.Has("ARTIST") ? "StreamMetadata" : "StreamMetadataNoArtist", substitutions);
                    }
                }
            }
        }

        private void sendStreamTitleToChat(string title)
        {
            int streamMetadataAnnounceChannel = ParcelMusicService.gSavedSettings.getS32("StreamMetadataAnnounceChannel");
            TeleportService.Op("script_channel", JsonValue.Object().Set("channel", streamMetadataAnnounceChannel).Set("text", title));
        }
    }

    internal sealed class FSStreamTitleManager
    {
        private string mCurrentStreamTitle = string.Empty;
        private readonly List<string> mStreamTitleHistory = new List<string>();

        public void initSingleton()
        {
            LLStreamingAudio_FMODSTUDIO impl = ParcelMusicService.gAudiop?.getStreamingAudioImpl();
            if (impl == null)
            {
                return;
            }
            impl.MetadataUpdate += processMetadataUpdate;
            processMetadataUpdate(impl.getCurrentMetadata());
        }

        private void processMetadataUpdate(JsonValue metadata)
        {
            string title = StreamTitleText.Build(metadata);

            if (title != mCurrentStreamTitle)
            {
                mCurrentStreamTitle = title;

                if (mCurrentStreamTitle.Length != 0
                    && (mStreamTitleHistory.Count == 0 || mStreamTitleHistory[mStreamTitleHistory.Count - 1] != mCurrentStreamTitle))
                {
                    mStreamTitleHistory.Add(mCurrentStreamTitle);

                    uint fsStreamtitleHistoryLength = ParcelMusicService.gSavedSettings.getU32("FSStreamtitleHistoryLength");
                    if (mStreamTitleHistory.Count > fsStreamtitleHistoryLength)
                    {
                        mStreamTitleHistory.RemoveAt(0);
                    }
                }

                Publish();
            }
        }

        public void clearHistory()
        {
            mStreamTitleHistory.Clear();
            if (mCurrentStreamTitle.Length != 0 && ParcelMusicService.gSavedSettings.getU32("FSStreamtitleHistoryLength") > 0)
            {
                mStreamTitleHistory.Add(mCurrentStreamTitle);
            }
            Publish();
        }

        private void Publish() => ParcelMusicState.PublishTitles(mCurrentStreamTitle, mStreamTitleHistory.ToArray());
    }
}
