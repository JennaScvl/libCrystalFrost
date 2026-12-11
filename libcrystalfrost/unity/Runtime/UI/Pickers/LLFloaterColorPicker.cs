// libcrystalfrost - Firestorm's colour picker logic (LLFloaterColorPicker, indra/newview/llfloatercolorpicker.cpp)
// for the renderer's own window: the HSL / RGB maths, the current and original colour, the text entries, the hue /
// saturation image and luminance slider regions and their mouse handling, the palette (ColorPaletteEntryNN) and its
// swatch drag, apply immediately / select / cancel, copy as. Firestorm's order and names are kept; only the drawing
// is gone (the renderer draws the regions from what this exposes). Runs on the caller's thread (Unity's main thread);
// nothing here waits on the library.
//
// Not here: the system colour picker (UseDefaultColorPicker), the context cone, the pipette (LLToolPipette picks a
// face in the library; the renderer shows its button unported).
//
// This library is derived from the Firestorm viewer and is licensed under
// the GNU Lesser General Public License, version 2.1.

using System;
using System.Collections.Generic;
using System.Globalization;
using System.Text;

namespace CrystalFrost.Runtime.UI.Pickers
{
    public sealed class LLFloaterColorPicker
    {
        /// <summary>LLColorSwatchCtrl::EColorPickOp.</summary>
        public enum EColorPickOp
        {
            COLOR_CHANGE,
            COLOR_SELECT,
            COLOR_CANCEL,
        }

        // ---- the regions (constructor: "*TODO: Specify this in XML"), llui coordinates of the floater (bottom left) --
        public const int mRGBViewerImageLeft = 140;
        public const int mRGBViewerImageTop = 436;
        public const int mRGBViewerImageWidth = 256;
        public const int mRGBViewerImageHeight = 256;
        public const int mLumRegionLeft = mRGBViewerImageLeft + mRGBViewerImageWidth + 16;
        public const int mLumRegionTop = mRGBViewerImageTop;
        public const int mLumRegionWidth = 16;
        public const int mLumRegionHeight = mRGBViewerImageHeight;
        public const int mLumMarkerSize = 6;
        public const int mSwatchRegionLeft = 12;
        public const int mSwatchRegionTop = 269;
        public const int mSwatchRegionWidth = 116;
        public const int mSwatchRegionHeight = 60;
        public const int numPaletteColumns = 16;
        public const int numPaletteRows = 4;
        public const int mPaletteRegionLeft = 11;
        public const int mPaletteRegionTop = 180 - 8;
        public const int mPaletteRegionWidth = mLumRegionLeft + mLumRegionWidth - 10;
        public const int mPaletteRegionHeight = 120;

        // ---- the palette (createUI: LLUIColorTable "ColorPaletteEntry01".."64", grey when missing) ------------------

        /// <summary>The colour table's palette entries (r, g, b, a), as the library's LLUIColorTable has them (the
        /// renderer fills this from the library). Shared by every picker, as LLUIColorTable is.</summary>
        public static readonly float[][] sPaletteTable = NewGreyPalette();

        /// <summary>A palette entry the user replaced (index 0.., r, g, b): the renderer saves it in the library's
        /// colour table (LLUIColorTable::setColor("ColorPaletteEntryNN")).</summary>
        public static Action<int, float, float, float> sPaletteEntrySaved;

        /// <summary>Bumped whenever <see cref="sPaletteTable"/> changes (pickers redraw their palette).</summary>
        public static int sPaletteVersion;

        private static float[][] NewGreyPalette()
        {
            var p = new float[numPaletteColumns * numPaletteRows][];
            for (int i = 0; i < p.Length; i++)
            {
                p[i] = new[] { 0.5f, 0.5f, 0.5f, 1f };  // LLColor4::grey
            }
            return p;
        }

        /// <summary>The library's palette arrived (or changed): entry i = (r, g, b, a).</summary>
        public static void setPaletteTable(IReadOnlyList<float[]> colors)
        {
            for (int i = 0; i < sPaletteTable.Length && i < colors.Count; i++)
            {
                float[] c = colors[i];
                if (c != null && c.Length >= 3)
                {
                    sPaletteTable[i] = new[] { c[0], c[1], c[2], c.Length > 3 ? c[3] : 1f };
                }
            }
            sPaletteVersion++;
        }

        /// <summary>The picker's palette (mPalette, copied from the colour table when the picker is built).</summary>
        public readonly List<float[]> mPalette = new List<float[]>();

        // ---- state -------------------------------------------------------------------------------------------------
        private float origR, origG, origB;
        private float curR, curG, curB;
        private float curH, curS, curL;
        private bool mMouseDownInLumRegion;
        private bool mMouseDownInHueRegion;
        private bool mMouseDownInSwatch;
        private int highlightEntry = -1;
        private bool mActive = true;
        private readonly bool mCanApplyImmediately;
        private bool mApplyImmediate;

        /// <summary>LLColorSwatchCtrl::onColorChanged(swatch, op): the owner reads getCurRgb / getOrigRgb.</summary>
        public Action<EColorPickOp> onColorChanged;
        /// <summary>closeFloater (Select / Cancel).</summary>
        public Action onCloseRequested;
        /// <summary>gSavedSettings.setBOOL("ApplyColorImmediately", ...).</summary>
        public Action<bool> saveApplyColorImmediately;
        /// <summary>The window's text fields changed (updateTextEntry): the renderer re-reads them.</summary>
        public int TextVersion { get; private set; }
        /// <summary>Anything drawn changed (colour, marker, highlight, palette).</summary>
        public int DrawVersion { get; private set; }

        /// <summary>LLFloaterColorPicker(swatch, show_apply_immediate) + postBuild; applyColorImmediately is
        /// gSavedSettings "ApplyColorImmediately".</summary>
        public LLFloaterColorPicker(bool show_apply_immediate, bool applyColorImmediately)
        {
            mCanApplyImmediately = show_apply_immediate;
            createUI();
            // postBuild: mApplyImmediateCheck->set(gSavedSettings.getBOOL("ApplyColorImmediately")), off when it can't
            mApplyImmediate = applyColorImmediately;
            if (!mCanApplyImmediately)
            {
                mApplyImmediate = false;
            }
        }

        private void createUI()
        {
            mPalette.Clear();
            foreach (float[] c in sPaletteTable)
            {
                mPalette.Add((float[])c.Clone());
            }
        }

        /// <summary>Re-reads the colour table's palette (the library's answer came after the picker was built).</summary>
        public void refreshPalette()
        {
            createUI();
            DrawVersion++;
        }

        public void initUI(float rValIn, float gValIn, float bValIn)
        {
            // under some circumstances, we get rogue values that can be calmed by clamping...
            rValIn = Clamp01(rValIn);
            gValIn = Clamp01(gValIn);
            bValIn = Clamp01(bValIn);

            // store initial value in case cancel or revert is selected
            setOrigRgb(rValIn, gValIn, bValIn);

            // starting point for current value to
            setCurRgb(rValIn, gValIn, bValIn);

            // unpdate text entry fields
            updateTextEntry();
        }

        // ---- maths -------------------------------------------------------------------------------------------------

        public static float hueToRgb(float val1In, float val2In, float valHUeIn)
        {
            if (valHUeIn < 0.0f) valHUeIn += 1.0f;
            if (valHUeIn > 1.0f) valHUeIn -= 1.0f;
            if ((6.0f * valHUeIn) < 1.0f) return (val1In + (val2In - val1In) * 6.0f * valHUeIn);
            if ((2.0f * valHUeIn) < 1.0f) return (val2In);
            if ((3.0f * valHUeIn) < 2.0f) return (val1In + (val2In - val1In) * ((2.0f / 3.0f) - valHUeIn) * 6.0f);
            return (val1In);
        }

        public static void hslToRgb(float hValIn, float sValIn, float lValIn, out float rValOut, out float gValOut, out float bValOut)
        {
            if (sValIn < 0.00001f)
            {
                rValOut = lValIn;
                gValOut = lValIn;
                bValOut = lValIn;
            }
            else
            {
                float interVal1;
                float interVal2;

                if (lValIn < 0.5f)
                    interVal2 = lValIn * (1.0f + sValIn);
                else
                    interVal2 = (lValIn + sValIn) - (sValIn * lValIn);

                interVal1 = 2.0f * lValIn - interVal2;

                rValOut = hueToRgb(interVal1, interVal2, hValIn + (1f / 3f));
                gValOut = hueToRgb(interVal1, interVal2, hValIn);
                bValOut = hueToRgb(interVal1, interVal2, hValIn - (1f / 3f));
            }
        }

        /// <summary>LLColor3::calcHSL (v3color.cpp).</summary>
        public static void calcHSL(float var_R, float var_G, float var_B, out float hue, out float saturation, out float luminance)
        {
            float var_Min = (var_R < (var_G < var_B ? var_G : var_B) ? var_R : (var_G < var_B ? var_G : var_B));
            float var_Max = (var_R > (var_G > var_B ? var_G : var_B) ? var_R : (var_G > var_B ? var_G : var_B));

            float del_Max = var_Max - var_Min;

            float L = (var_Max + var_Min) / 2.0f;
            float H = 0.0f;
            float S = 0.0f;

            if (del_Max == 0.0f)
            {
                H = 0.0f;
                S = 0.0f;
            }
            else
            {
                if (L < 0.5)
                    S = del_Max / (var_Max + var_Min);
                else
                    S = del_Max / (2.0f - var_Max - var_Min);

                float del_R = (((var_Max - var_R) / 6.0f) + (del_Max / 2.0f)) / del_Max;
                float del_G = (((var_Max - var_G) / 6.0f) + (del_Max / 2.0f)) / del_Max;
                float del_B = (((var_Max - var_B) / 6.0f) + (del_Max / 2.0f)) / del_Max;

                if (var_R >= var_Max)
                    H = del_B - del_G;
                else if (var_G >= var_Max)
                    H = (1.0f / 3.0f) + del_R - del_B;
                else if (var_B >= var_Max)
                    H = (2.0f / 3.0f) + del_G - del_R;

                if (H < 0.0f)
                    H += 1.0f;
                if (H > 1.0f)
                    H -= 1.0f;
            }

            hue = H;
            saturation = S;
            luminance = L;
        }

        /// <summary>getComplimentaryColor: white or black, to mark a palette entry (true: white).</summary>
        public static bool getComplimentaryColorIsWhite(float r, float g, float b)
        {
            // going to base calculation on luminance
            calcHSL(r, g, b, out _, out _, out float lVal);
            lVal *= 100f;

            // fairly simple heuristic for now...!
            return lVal < 0.5f;
        }

        // ---- accessors ---------------------------------------------------------------------------------------------

        public void setOrigRgb(float origRIn, float origGIn, float origBIn)
        {
            origR = origRIn;
            origG = origGIn;
            origB = origBIn;
        }

        public void getOrigRgb(out float origROut, out float origGOut, out float origBOut)
        {
            origROut = origR;
            origGOut = origG;
            origBOut = origB;
        }

        public float getOrigR() => origR;
        public float getOrigG() => origG;
        public float getOrigB() => origB;

        public void setCurRgb(float curRIn, float curGIn, float curBIn)
        {
            // save current RGB
            curR = curRIn;
            curG = curGIn;
            curB = curBIn;

            // update corresponding HSL values and
            calcHSL(curRIn, curGIn, curBIn, out curH, out curS, out curL);

            // color changed so update text fields
            updateTextEntry();
        }

        public void getCurRgb(out float curROut, out float curGOut, out float curBOut)
        {
            curROut = curR;
            curGOut = curG;
            curBOut = curB;
        }

        public void setCurHsl(float curHIn, float curSIn, float curLIn)
        {
            // save current HSL
            curH = curHIn;
            curS = curSIn;
            curL = curLIn;

            // update corresponding RGB values and
            hslToRgb(curH, curS, curL, out curR, out curG, out curB);
            DrawVersion++;
        }

        public void getCurHsl(out float curHOut, out float curSOut, out float curLOut)
        {
            curHOut = curH;
            curSOut = curS;
            curLOut = curL;
        }

        public float getCurR() => curR;
        public float getCurG() => curG;
        public float getCurB() => curB;
        public float getCurH() => curH;
        public float getCurS() => curS;
        public float getCurL() => curL;

        public bool isColorChanged() => (origR != curR) || (origG != curG) || (origB != curB);

        public bool getMouseDownInHueRegion() => mMouseDownInHueRegion;
        public bool getMouseDownInLumRegion() => mMouseDownInLumRegion;
        public bool getMouseDownInSwatch() => mMouseDownInSwatch;
        /// <summary>The palette entry the swatch is dragged over (-1: none).</summary>
        public int getHighlightEntry() => highlightEntry;

        public bool getActive() => mActive;
        public bool getCanApplyImmediately() => mCanApplyImmediately;
        /// <summary>The "apply_immediate" check box's value.</summary>
        public bool getApplyImmediate() => mApplyImmediate;
        /// <summary>draw(): mApplyImmediateCheck->setEnabled(mActive && mCanApplyImmediately).</summary>
        public bool isApplyImmediateEnabled() => mActive && mCanApplyImmediately;
        /// <summary>draw(): mSelectBtn->setEnabled(mActive).</summary>
        public bool isSelectEnabled() => mActive;

        public void setActive(bool active)
        {
            mActive = active;
            TextVersion++;
        }

        // ---- the text entries (updateTextEntry / onTextEntryChanged) ------------------------------------------------

        /// <summary>The value each text entry shows, by XUI name (updateTextEntry): rspin..lspin, rspin_lsl..bspin_lsl
        /// as numbers, hex_color as text.</summary>
        public readonly Dictionary<string, double> mSpinValues = new Dictionary<string, double>();
        public string mHexText = "";

        private void updateTextEntry()
        {
            // set values in spinners
            mSpinValues["rspin"] = getCurR() * 255.0f;
            mSpinValues["gspin"] = getCurG() * 255.0f;
            mSpinValues["bspin"] = getCurB() * 255.0f;
            mSpinValues["hspin"] = getCurH() * 360.0f;
            mSpinValues["sspin"] = getCurS() * 100.0f;
            mSpinValues["lspin"] = getCurL() * 100.0f;

            mHexText = rgbFloatToHex(curR, curG, curB);

            // <FS:Zi> Add float LSL color entry widgets
            mSpinValues["rspin_lsl"] = getCurR();
            mSpinValues["gspin_lsl"] = getCurG();
            mSpinValues["bspin_lsl"] = getCurB();
            // </FS:Zi>
            TextVersion++;
            DrawVersion++;
        }

        /// <summary>Convert input RGB (0..1.0) to a hex color string.</summary>
        public static string rgbFloatToHex(float r, float g, float b)
        {
            int ToUint8(float val) => (int)Math.Round(Math.Min(Math.Max(val * 255.0f, 0.0f), 255.0f), MidpointRounding.AwayFromZero);
            return ToUint8(r).ToString("X2", CultureInfo.InvariantCulture)
                   + ToUint8(g).ToString("X2", CultureInfo.InvariantCulture)
                   + ToUint8(b).ToString("X2", CultureInfo.InvariantCulture);
        }

        /// <summary>Boolean test if input string is a valid hex color string.</summary>
        public static bool isValidHexColor(ref string hex_color, out float hr, out float hg, out float hb)
        {
            hr = hg = hb = 0f;
            // Strip any whitespace and a leading # character if present
            hex_color = (hex_color ?? "").Trim();
            if (hex_color.Length > 0 && hex_color[0] == '#')
            {
                hex_color = hex_color.Substring(1);
            }

            // Make sure it's a real string and valid hex
            if (hex_color.Length == 0)
            {
                return false;
            }
            foreach (char c in hex_color)
            {
                if (!Uri.IsHexDigit(c))
                {
                    return false;
                }
            }

            // Convert the hex string to a decimal number (stream >> unsigned int: fails past 32 bits)
            if (!uint.TryParse(hex_color, NumberStyles.AllowHexSpecifier, CultureInfo.InvariantCulture, out uint dec_val))
            {
                return false;
            }

            hr = ((dec_val >> 16) & 0xff) / 255.0f;
            hg = ((dec_val >> 8) & 0xff) / 255.0f;
            hb = ((dec_val >> 0) & 0xff) / 255.0f;

            return dec_val <= 0xffffff;
        }

        /// <summary>onTextCommit -> onTextEntryChanged: a spinner (value) or the hex field (text) committed.</summary>
        public void onTextEntryChanged(string name, double value, string text)
        {
            // value in RGB boxes changed
            if ((name == "rspin") || (name == "gspin") || (name == "bspin"))
            {
                // get current RGB
                getCurRgb(out float rVal, out float gVal, out float bVal);

                // update component value with new value from text
                if (name == "rspin")
                {
                    rVal = (float)value / 255.0f;
                }
                else if (name == "gspin")
                {
                    gVal = (float)value / 255.0f;
                }
                else if (name == "bspin")
                {
                    bVal = (float)value / 255.0f;
                }

                // update current RGB (and implicitly HSL)
                selectCurRgb(rVal, gVal, bVal);

                updateTextEntry();
            }
            // <FS:Zi> Add float LSL color entry widgets
            else if ((name == "rspin_lsl") || (name == "gspin_lsl") || (name == "bspin_lsl"))
            {
                getCurRgb(out float rVal, out float gVal, out float bVal);

                if (name == "rspin_lsl")
                {
                    rVal = (float)value;
                }
                else if (name == "gspin_lsl")
                {
                    gVal = (float)value;
                }
                else if (name == "bspin_lsl")
                {
                    bVal = (float)value;
                }

                selectCurRgb(rVal, gVal, bVal);

                updateTextEntry();
            }
            // </FS:Zi>
            // value in HSL boxes changed
            else if ((name == "hspin") || (name == "sspin") || (name == "lspin"))
            {
                // get current HSL
                getCurHsl(out float hVal, out float sVal, out float lVal);

                // update component value with new value from text
                if (name == "hspin")
                    hVal = (float)value / 360.0f;
                else if (name == "sspin")
                    sVal = (float)value / 100.0f;
                else if (name == "lspin")
                    lVal = (float)value / 100.0f;

                // update current HSL (and implicitly RGB)
                selectCurHsl(hVal, sVal, lVal);

                updateTextEntry();
            }
            else if (name == "hex_color")
            {
                string hex = text ?? "";
                if (isValidHexColor(ref hex, out float rVal, out float gVal, out float bVal))
                {
                    // Valid hex color - update the picker with specified value
                    selectCurRgb(rVal, gVal, bVal);
                    updateTextEntry();
                }
                else
                {
                    // Invalid hex color provided - update the hex color field with current color
                    updateTextEntry();
                }
            }
        }

        // ---- select / cancel / apply now ----------------------------------------------------------------------------

        /// <summary>set current RGB and rise change event if needed.</summary>
        public void selectCurRgb(float curRIn, float curGIn, float curBIn)
        {
            setCurRgb(curRIn, curGIn, curBIn);
            if (mApplyImmediate)
            {
                onColorChanged?.Invoke(EColorPickOp.COLOR_CHANGE);
            }
        }

        /// <summary>set current HSL and rise change event if needed.</summary>
        public void selectCurHsl(float curHIn, float curSIn, float curLIn)
        {
            setCurHsl(curHIn, curSIn, curLIn);
            if (mApplyImmediate)
            {
                onColorChanged?.Invoke(EColorPickOp.COLOR_CHANGE);
            }
        }

        /// <summary>From the pipette (onColorSelect).</summary>
        public void onColorSelect(float r, float g, float b)
        {
            selectCurRgb(r, g, b);
        }

        /// <summary>onClickCancel: cancelSelection, then closeFloater.</summary>
        public void onClickCancel()
        {
            cancelSelection();
            onCloseRequested?.Invoke();
        }

        /// <summary>onClickSelect: apply to selection, then closeFloater.</summary>
        public void onClickSelect()
        {
            onColorChanged?.Invoke(EColorPickOp.COLOR_SELECT);
            onCloseRequested?.Invoke();
        }

        /// <summary>onImmediateCheck: the "Apply now" check box committed.</summary>
        public void onImmediateCheck(bool value)
        {
            mApplyImmediate = value;
            saveApplyColorImmediately?.Invoke(value);
            if (mApplyImmediate && isColorChanged())
            {
                onColorChanged?.Invoke(EColorPickOp.COLOR_CHANGE);
            }
            TextVersion++;
        }

        /// <summary>cancel current color selection, revert to original (the floater then closes).</summary>
        public void cancelSelection()
        {
            // restore the previous color selection
            setCurRgb(getOrigR(), getOrigG(), getOrigB());

            // update in world item with original color via current swatch
            onColorChanged?.Invoke(EColorPickOp.COLOR_CANCEL);
        }

        // ---- the mouse on the floater (handleMouseDown / handleHover / handleMouseUp) -------------------------------

        // LLRect(left, top, right, bottom).pointInRect
        private static bool pointInRect(int left, int top, int right, int bottom, int x, int y)
            => x < right && x >= left && y < top && y >= bottom;

        private bool updateRgbHslFromPoint(int xPosIn, int yPosIn)
        {
            if (xPosIn >= mRGBViewerImageLeft &&
                xPosIn <= mRGBViewerImageLeft + mRGBViewerImageWidth &&
                yPosIn <= mRGBViewerImageTop &&
                yPosIn >= mRGBViewerImageTop - mRGBViewerImageHeight)
            {
                // update HSL (and therefore RGB) based on new H & S and current L
                selectCurHsl(((float)xPosIn - mRGBViewerImageLeft) / mRGBViewerImageWidth,
                             ((float)yPosIn - ((float)mRGBViewerImageTop - mRGBViewerImageHeight)) / mRGBViewerImageHeight,
                             getCurL());

                // indicate a value changed
                return true;
            }
            else if (xPosIn >= mLumRegionLeft &&
                     xPosIn <= mLumRegionLeft + mLumRegionWidth &&
                     yPosIn <= mLumRegionTop &&
                     yPosIn >= mLumRegionTop - mLumRegionHeight)
            {
                // update HSL (and therefore RGB) based on current HS and new L
                selectCurHsl(getCurH(),
                             getCurS(),
                             ((float)yPosIn - ((float)mRGBViewerImageTop - mRGBViewerImageHeight)) / mRGBViewerImageHeight);

                // indicate a value changed
                return true;
            }

            return false;
        }

        /// <summary>Returns whether the floater took the press (a region); else it goes to the base floater.</summary>
        public bool handleMouseDown(int x, int y)
        {
            // rect containing RGB area
            if (pointInRect(mRGBViewerImageLeft, mRGBViewerImageTop, mRGBViewerImageLeft + mRGBViewerImageWidth,
                            mRGBViewerImageTop - mRGBViewerImageHeight, x, y))
            {
                // mouse button down
                mMouseDownInHueRegion = true;

                // update all values based on initial click
                updateRgbHslFromPoint(x, y);

                return true;
            }

            // rect containing RGB area
            if (pointInRect(mLumRegionLeft, mLumRegionTop, mLumRegionLeft + mLumRegionWidth + mLumMarkerSize,
                            mLumRegionTop - mLumRegionHeight, x, y))
            {
                // mouse button down
                mMouseDownInLumRegion = true;

                return true;
            }

            // rect containing swatch area
            mMouseDownInSwatch = false;
            if (pointInRect(mSwatchRegionLeft, mSwatchRegionTop, mSwatchRegionLeft + mSwatchRegionWidth,
                            mSwatchRegionTop - mSwatchRegionHeight, x, y))
            {
                mMouseDownInSwatch = true;

                // required - dont drag windows here.
                return true;
            }

            // rect containing palette area
            if (pointInRect(mPaletteRegionLeft, mPaletteRegionTop, mPaletteRegionLeft + mPaletteRegionWidth,
                            mPaletteRegionTop - mPaletteRegionHeight, x, y))
            {
                // calculate which palette index we selected
                int c = ((x - mPaletteRegionLeft) * numPaletteColumns) / mPaletteRegionWidth;
                int r = ((y - (mPaletteRegionTop - mPaletteRegionHeight)) * numPaletteRows) / mPaletteRegionHeight;

                int index = (numPaletteRows - r - 1) * numPaletteColumns + c;

                // (Firestorm tests index <= size; an index past the end reads nothing here)
                if (index >= 0 && index < mPalette.Count)
                {
                    float[] selected = mPalette[index];

                    selectCurRgb(selected[0], selected[1], selected[2]);

                    if (mApplyImmediate)
                    {
                        onColorChanged?.Invoke(EColorPickOp.COLOR_CHANGE);
                    }

                    updateTextEntry();
                }

                return true;
            }

            return false;
        }

        /// <summary>A move while the button is held (the renderer's window is frontmost while it has the drag).
        /// Returns true while the arrow-drag cursor shows (the swatch is dragged).</summary>
        public bool handleHover(int x, int y)
        {
            // mouse was pressed within region
            if (getMouseDownInHueRegion() || getMouseDownInLumRegion())
            {
                int clamped_x, clamped_y;
                if (getMouseDownInHueRegion())
                {
                    clamped_x = Clamp(x, mRGBViewerImageLeft, mRGBViewerImageLeft + mRGBViewerImageWidth);
                    clamped_y = Clamp(y, mRGBViewerImageTop - mRGBViewerImageHeight, mRGBViewerImageTop);
                }
                else
                {
                    clamped_x = Clamp(x, mLumRegionLeft, mLumRegionLeft + mLumRegionWidth);
                    clamped_y = Clamp(y, mLumRegionTop - mLumRegionHeight, mLumRegionTop);
                }

                // update the stored RGB/HSL values using the mouse position - returns true if RGB was updated
                if (updateRgbHslFromPoint(clamped_x, clamped_y))
                {
                    // update text entry fields
                    updateTextEntry();
                }
            }

            int oldHighlight = highlightEntry;
            highlightEntry = -1;

            if (mMouseDownInSwatch)
            {
                // if cursor if over a palette entry
                if (pointInRect(mPaletteRegionLeft, mPaletteRegionTop, mPaletteRegionLeft + mPaletteRegionWidth,
                                mPaletteRegionTop - mPaletteRegionHeight, x, y))
                {
                    // find row/column in palette
                    int xOffset = ((x - mPaletteRegionLeft) * numPaletteColumns) / mPaletteRegionWidth;
                    int yOffset = ((mPaletteRegionTop - y - 1) * numPaletteRows) / mPaletteRegionHeight;

                    // calculate the entry 0..n-1 to highlight and set variable to next draw() picks it up
                    highlightEntry = xOffset + yOffset * numPaletteColumns;
                }
            }
            if (highlightEntry != oldHighlight)
            {
                DrawVersion++;
            }
            return mMouseDownInSwatch;
        }

        /// <summary>reverts state once mouse button is released.</summary>
        public void handleMouseUp(int x, int y)
        {
            if (getMouseDownInHueRegion() || getMouseDownInLumRegion())
            {
                if (mApplyImmediate)
                {
                    onColorChanged?.Invoke(EColorPickOp.COLOR_CHANGE);
                }
            }

            // rect containing palette area
            if (pointInRect(mPaletteRegionLeft, mPaletteRegionTop, mPaletteRegionLeft + mPaletteRegionWidth,
                            mPaletteRegionTop - mPaletteRegionHeight, x, y))
            {
                if (mMouseDownInSwatch)
                {
                    int curEntry = 0;
                    for (int row = 0; row < numPaletteRows; ++row)
                    {
                        for (int column = 0; column < numPaletteColumns; ++column)
                        {
                            int left = mPaletteRegionLeft + (mPaletteRegionWidth * column) / numPaletteColumns;
                            int top = mPaletteRegionTop - (mPaletteRegionHeight * row) / numPaletteRows;
                            int right = (mPaletteRegionLeft + (mPaletteRegionWidth * (column + 1)) / numPaletteColumns);
                            int bottom = (mPaletteRegionTop - (mPaletteRegionHeight * (row + 1)) / numPaletteRows);

                            // rect is flipped vertically when testing here
                            if (pointInRect(left, top, right, bottom, x, y))
                            {
                                if (curEntry < mPalette.Count)
                                {
                                    mPalette[curEntry] = new[] { getCurR(), getCurG(), getCurB(), 1.0f };

                                    // save off color (LLUIColorTable::setColor("ColorPaletteEntryNN"))
                                    sPaletteTable[curEntry] = (float[])mPalette[curEntry].Clone();
                                    sPaletteVersion++;
                                    sPaletteEntrySaved?.Invoke(curEntry, getCurR(), getCurG(), getCurB());
                                }
                            }

                            ++curEntry;
                        }
                    }
                }
            }

            // mouse button not down anymore
            mMouseDownInHueRegion = false;
            mMouseDownInLumRegion = false;

            // mouse button not down in color swatch anymore
            mMouseDownInSwatch = false;
            highlightEntry = -1;
            DrawVersion++;
        }

        /// <summary>onMouseCaptureLost.</summary>
        public void onMouseCaptureLost()
        {
            mMouseDownInHueRegion = false;
            mMouseDownInLumRegion = false;
        }

        // ---- copy as (onCopyColor) -----------------------------------------------------------------------------------

        /// <summary>The text "Copy as..." puts on the clipboard for the combo's value (0: nothing).</summary>
        public string onCopyColor(int combo_val)
        {
            var to_copy = new StringBuilder();
            CultureInfo ci = CultureInfo.InvariantCulture;

            // LSL - e.g. <0.571, 0.929, 0.585>  (setprecision(3): three significant digits)
            if (combo_val == 1)
            {
                to_copy.Append('<');
                to_copy.Append(Precision3(getCurR() < 0.001 ? 0.0 : getCurR()));
                to_copy.Append(", ");
                to_copy.Append(Precision3(getCurG() < 0.001 ? 0.0 : getCurG()));
                to_copy.Append(", ");
                to_copy.Append(Precision3(getCurB() < 0.001 ? 0.0 : getCurB()));
                to_copy.Append('>');
            }
            // HEX e.g. #92ED95
            else if (combo_val == 2)
            {
                to_copy.Append('#');
                to_copy.Append(rgbFloatToHex(getCurR(), getCurG(), getCurB()));
            }
            // RGB e.g. (146, 237, 149)
            else if (combo_val == 3)
            {
                to_copy.Append('(');
                to_copy.Append(((int)(getCurR() * 255.0f + 0.5f)).ToString(ci));
                to_copy.Append(", ");
                to_copy.Append(((int)(getCurG() * 255.0f + 0.5f)).ToString(ci));
                to_copy.Append(", ");
                to_copy.Append(((int)(getCurB() * 255.0f + 0.5f)).ToString(ci));
                to_copy.Append(')');
            }
            // HSL e.g. (122°, 71%, 75%)
            else if (combo_val == 4)
            {
                to_copy.Append('(');
                to_copy.Append(((int)(getCurH() * 360.0f + 0.5f)).ToString(ci));
                to_copy.Append("°, ");
                to_copy.Append(((int)(getCurS() * 100.0f + 0.5f)).ToString(ci));
                to_copy.Append("%, ");
                to_copy.Append(((int)(getCurL() * 100.0f + 0.5f)).ToString(ci));
                to_copy.Append("%)");
            }
            // CMYK e.g. (38%, 0%, 37%, 7%)
            if (combo_val == 5)
            {
                float k = 1.0f - Math.Max(getCurR(), Math.Max(getCurG(), getCurB()));
                float c = (k == 1.0f) ? 0.0f : (1.0f - getCurR() - k) / (1.0f - k);
                float m = (k == 1.0f) ? 0.0f : (1.0f - getCurG() - k) / (1.0f - k);
                float y = (k == 1.0f) ? 0.0f : (1.0f - getCurB() - k) / (1.0f - k);
                to_copy.Append('(');
                to_copy.Append(((int)(c * 100.0f + 0.5f)).ToString(ci));
                to_copy.Append("%, ");
                to_copy.Append(((int)(m * 100.0f + 0.5f)).ToString(ci));
                to_copy.Append("%, ");
                to_copy.Append(((int)(y * 100.0f + 0.5f)).ToString(ci));
                to_copy.Append("%, ");
                to_copy.Append(((int)(k * 100.0f + 0.5f)).ToString(ci));
                to_copy.Append('%');
                to_copy.Append(')');
            }

            return to_copy.ToString();
        }

        // std::ostream << setprecision(3) of a double (the default float format: %.3g)
        private static string Precision3(double v)
        {
            string s = v.ToString("G3", CultureInfo.InvariantCulture);
            return s.Contains("E") ? v.ToString("0.###", CultureInfo.InvariantCulture) : s;
        }

        private static float Clamp01(float v) => v < 0f ? 0f : v > 1f ? 1f : v;
        private static int Clamp(int v, int min, int max) => v < min ? min : v > max ? max : v;
    }
}
