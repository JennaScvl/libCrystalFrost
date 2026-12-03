// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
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

        public static volatile bool WindowActive = true;

        public static string CurrentTitle => sTitles.Current;

        public static string[] TitleHistory => sTitles.History;

        public static int Version => Volatile.Read(ref sVersion);

        public static bool IsPlaying => sStream.Playing;

        public static string StreamUrl => sStream.Url;

        public static void ClearHistory() => ParcelMusicService.Post(() => ParcelMusicService.StreamTitles?.clearHistory());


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
