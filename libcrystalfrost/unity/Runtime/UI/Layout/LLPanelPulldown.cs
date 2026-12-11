/*
 * Crystal Frost runtime - LLPanelPulldown's auto-close (indra/newview/llpanelpulldown.cpp), on the renderer's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
namespace CrystalFrost.Runtime.UI.Layout
{
    /// <summary>
    /// A status bar pulldown's visibility and fade, as LLPanelPulldown keeps them: shown with its hover timer
    /// running, the timer stops while the pointer is over it and restarts when it leaves, the panel fades out from 2 s
    /// to 3 s and then hides; losing the top (a press elsewhere) hides it at once. Time is the caller's clock (s).
    /// </summary>
    public sealed class LLPanelPulldown
    {
        private const float AUTO_CLOSE_FADE_TIME_START_SEC = 2.0f;
        private const float AUTO_CLOSE_FADE_TIME_END_SEC = 3.0f;

        private bool _timerStarted;
        private float _timerStart;

        public bool Visible { get; private set; }

        /// <summary>LLView::setVisible -> onVisibilityChange: showing starts the hover timer, hiding stops it.</summary>
        public void SetVisible(bool visible, float now)
        {
            if (visible == Visible)
            {
                return;
            }
            Visible = visible;
            if (visible)
            {
                StartTimer(now);    // timer will be stopped when mouse hovers over panel
            }
            else
            {
                _timerStarted = false;
            }
        }

        /// <summary>onMouseEnter: the timer stops.</summary>
        public void OnMouseEnter() => _timerStarted = false;

        /// <summary>onMouseLeave: the timer starts.</summary>
        public void OnMouseLeave(float now) => StartTimer(now);

        /// <summary>onTopLost: hidden.</summary>
        public void OnTopLost() => SetVisible(false, 0f);

        /// <summary>draw(): the panel's alpha this frame; at 0 the panel hides (setVisible(false)).</summary>
        public float Draw(float now)
        {
            if (!Visible)
            {
                return 0f;
            }
            float alpha = _timerStarted
                ? ClampRescale(now - _timerStart, AUTO_CLOSE_FADE_TIME_START_SEC, AUTO_CLOSE_FADE_TIME_END_SEC, 1f, 0f)
                : 1f;
            if (alpha == 0f)
            {
                SetVisible(false, now);
            }
            return alpha;
        }

        private void StartTimer(float now)
        {
            _timerStarted = true;
            _timerStart = now;
        }

        // llmath.h clamp_rescale
        private static float ClampRescale(float x, float x1, float x2, float y1, float y2)
        {
            if (y1 < y2)
            {
                return Clamp(Rescale(x, x1, x2, y1, y2), y1, y2);
            }
            return Clamp(Rescale(x, x1, x2, y1, y2), y2, y1);
        }

        private static float Rescale(float x, float x1, float x2, float y1, float y2)
            => y1 + (x - x1) * (y2 - y1) / (x2 - x1);

        private static float Clamp(float a, float min, float max) => a < min ? min : a > max ? max : a;
    }
}
