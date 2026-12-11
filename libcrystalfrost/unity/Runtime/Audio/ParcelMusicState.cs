// libcrystalfrost - the parcel music state Unity reads (main thread, lock-free): FSStreamTitleManager's current title
// and history, whether the stream is AUDIO_PLAYING and its URL, plus the two inputs Unity gives (window focus for
// MuteWhenMinimized, the stream title history's Clear button). The parcel music thread publishes by swapping
// immutable references; nothing here ever locks or waits.
// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
// version 2.1.
using System;
using System.Threading;

namespace CrystalFrost.Runtime.Audio
{
    public static class ParcelMusicState
    {
        private sealed class Titles
        {
            public readonly string Current;
            public readonly string[] History;
            public Titles(string current, string[] history) { Current = current; History = history; }
        }

        private sealed class Stream
        {
            public readonly bool Playing;
            public readonly string Url;
            public Stream(bool playing, string url) { Playing = playing; Url = url; }
        }

        private static volatile Titles sTitles = new Titles(string.Empty, Array.Empty<string>());
        private static volatile Stream sStream = new Stream(false, string.Empty);
        private static int sVersion;

        /// <summary>
        /// Unity sets this from the main thread on focus change (audio_update_volume's !gViewerWindow->getActive()
        /// for MuteWhenMinimized). Default true.
        /// </summary>
        public static volatile bool WindowActive = true;

        /// <summary>FSStreamTitleManager: the current "ARTIST - TITLE" text ("" when none).</summary>
        public static string CurrentTitle => sTitles.Current;

        /// <summary>FSStreamTitleManager's history, oldest first (an immutable copy; do not modify).</summary>
        public static string[] TitleHistory => sTitles.History;

        /// <summary>Increments every time CurrentTitle or TitleHistory changes.</summary>
        public static int Version => Volatile.Read(ref sVersion);

        /// <summary>isInternetStreamPlaying() == AUDIO_PLAYING.</summary>
        public static bool IsPlaying => sStream.Playing;

        /// <summary>getInternetStreamURL().</summary>
        public static string StreamUrl => sStream.Url;

        /// <summary>FSStreamTitleManager::clearHistory (the history floater's Clear button). Never blocks.</summary>
        public static void ClearHistory() => ParcelMusicService.Post(() => ParcelMusicService.StreamTitles?.clearHistory());

        // ---- parcel music thread ----

        internal static void PublishTitles(string current, string[] history)
        {
            sTitles = new Titles(current ?? string.Empty, history ?? Array.Empty<string>());
            Interlocked.Increment(ref sVersion);
        }

        internal static void PublishStream(bool playing, string url)
        {
            Stream s = sStream;
            url = url ?? string.Empty;
            if (s.Playing == playing && s.Url == url) return;
            sStream = new Stream(playing, url);
        }
    }
}
