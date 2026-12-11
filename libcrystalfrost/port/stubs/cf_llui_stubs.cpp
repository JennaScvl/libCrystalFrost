/*
 * libcrystalfrost - llwindow and hunspell stand-ins for llui.
 *
 * llui is compiled unmodified (CMakeLists.txt, cf_llui) with llrender's and
 * llwindow's headers, but libcrystalfrost has no OpenGL and no OS window: Unity
 * draws the UI from the UI draw list and feeds input back through the UI
 * bridge. llrender's 2D drawing (llrender2dutils.cpp), fonts (llfontgl,
 * llfontfreetype, llfontregistry, llfontvertexbuffer) are compiled verbatim
 * or ported (port/llfontgl.cpp); the GL entry points they reach record the
 * draw list (client/cf_ui_draw.cpp). Defined here:
 *
 *  - The shader objects and UI GL scale llrender2dutils.cpp refers to.
 *  - LLWindow: the base class members LLWindowHeadless (compiled unmodified)
 *    needs, verbatim from llwindow.cpp, and the window coordinate conversion.
 *  - LLSpellChecker: disabled (no dictionaries) until hunspell is built.
 *    CF-PORT-NEXT(SPELLCHECK).
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "linden_common.h"

#include <map>

#include "llavatarname.h"
#include "llcoord.h"
#include "llfontgl.h"
#include "llfontfreetype.h"
#include "llfontregistry.h"
#include "llfontvertexbuffer.h"
#include "llgl.h"
#include "llglheaders.h"
#include "llglslshader.h"
#include "llrender.h"
#include "llrender2dutils.h"
#include "llspellcheck.h"
#include "lluiimage.h"
#include "llvertexbuffer.h"
#include "llwindow.h"


//----------------------------------------------------------------------------
// llglslshader.cpp, llrender.cpp, llvertexbuffer.cpp globals llrender2dutils.cpp and the font buffers refer to
//----------------------------------------------------------------------------
LLGLSLShader    gUIProgram;                             // llglslshader.cpp
LLGLSLShader    gSolidColorProgram;
LLVector2 LLRender::sUIGLScaleFactor(1.f, 1.f);         // llrender.cpp
void LLVertexBufferData::draw() { }                     // CF-CUT(GL): replaying cached font vertex buffers (they are never collected)

//----------------------------------------------------------------------------
// LLWindow (llwindow.cpp): the base members, verbatim
//----------------------------------------------------------------------------
LLWindow::LLWindow(LLWindowCallbacks* callbacks, bool fullscreen, U32 flags)
    : mCallbacks(callbacks),
      mPostQuit(true),
      mFullscreen(fullscreen),
      mFullscreenWidth(0),
      mFullscreenHeight(0),
      mFullscreenRefresh(0),
      mSupportedResolutions(NULL),
      mNumSupportedResolutions(0),
      mCurrentCursor(UI_CURSOR_ARROW),
      mNextCursor(UI_CURSOR_ARROW),
      mCursorHidden(false),
      mBusyCount(0),
      mIsMouseClipping(false),
      mMinWindowWidth(0),
      mMinWindowHeight(0),
      mSwapMethod(SWAP_METHOD_UNDEFINED),
      mHideCursorPermanent(false),
      mFlags(flags),
      mHighSurrogate(0),
      mRefreshRate(0)
{
}

LLWindow::~LLWindow()
{
}

bool LLWindow::canDelete()
{
    return true;
}

bool LLWindow::isValid()
{
    return true;
}

bool LLWindow::copyTextToPrimary(const LLWString &src)
{
    return false; // fail
}

bool LLWindow::dialogColorPicker(F32 *r, F32 *g, F32 *b)
{
    return false;
}

bool LLWindow::isPrimaryTextAvailable()
{
    return false; // no
}

bool LLWindow::pasteTextFromPrimary(LLWString &dst)
{
    return false; // fail
}

ECursorType LLWindow::getCursor() const
{
    return mCurrentCursor;
}

S32 LLWindow::getBusyCount() const
{
    return mBusyCount;
}

void LLWindow::decBusyCount()
{
    if (mBusyCount > 0)
    {
        --mBusyCount;
    }
}

void LLWindow::incBusyCount()
{
    ++mBusyCount;
}

void LLWindow::processMiscNativeEvents()
{
    // do nothing unless subclassed
}

void LLWindow::resetBusyCount()
{
    mBusyCount = 0;
}

void LLWindow::setMinSize(U32 min_width, U32 min_height, bool enforce_immediately)
{
    mMinWindowWidth = min_width;
    mMinWindowHeight = min_height;

    if (enforce_immediately)
    {
        LLCoordScreen cur_size;
        if (!getMaximized() && getSize(&cur_size))
        {
            if (cur_size.mX < mMinWindowWidth || cur_size.mY < mMinWindowHeight)
            {
                setSizeImpl(LLCoordScreen(llmin(cur_size.mX, mMinWindowWidth), llmin(cur_size.mY, mMinWindowHeight)));
            }
        }
    }
}

void LLWindow::setTitle(const std::string& title)
{
    // the action happens in the platform specific impl
}

LLCoordCommon LL_COORD_TYPE_WINDOW::convertToCommon() const
{
    const LLCoordWindow& self = LLCoordWindow::getTypedCoords(*this);

    LLCoordGL out;
    LLWindow::instance_snapshot().begin()->convertCoords(self, &out);
    return out.convert();
}

void LL_COORD_TYPE_WINDOW::convertFromCommon(const LLCoordCommon& from)
{
    LLCoordWindow& self = LLCoordWindow::getTypedCoords(*this);

    LLCoordGL from_gl(from);
    LLWindow::instance_snapshot().begin()->convertCoords(from_gl, &self);
}

// llwindow.cpp LLWindow::getDynamicFallbackFontList() / findFallbackFontForChar(), the Windows branch, with
// LLWindowWin32's bodies (llwindowwin32.cpp), verbatim
// static
std::vector<std::string> LLWindow::getDynamicFallbackFontList()
{
    // Fonts previously in getFontListSans() have moved to fonts.xml.
    return std::vector<std::string>();
}

// static
LLFontFallbackMatch LLWindow::findFallbackFontForChar(llwchar wch)
{
    // Not implemented on Windows; would use DirectWrite (IDWriteFontFallback::MapCharacters).
    return LLFontFallbackMatch();
}

//----------------------------------------------------------------------------
// LLSpellChecker: disabled unless the library is configured with CF_HUNSPELL (CMakeLists.txt: then llui's own
// llspellcheck.cpp is built with Firestorm's hunspell prebuilt, and the dictionaries are copied beside the DLLs).
// CF-PORT-NEXT(SPELLCHECK): CF_HUNSPELL needs the libhunspell and dictionaries 3p packages (autobuild.xml).
//----------------------------------------------------------------------------
#if !CF_HUNSPELL
class Hunspell { };     // never created here; complete for mHunspell's destructor
LLSpellChecker::settings_change_signal_t LLSpellChecker::sSettingsChangeSignal;
LLSpellChecker::LLSpellChecker() { }
LLSpellChecker::~LLSpellChecker() { }
void LLSpellChecker::addToCustomDictionary(const std::string& word) { }
void LLSpellChecker::addToIgnoreList(const std::string& word) { }
bool LLSpellChecker::checkSpelling(const std::string& word) const { return true; }
S32 LLSpellChecker::getSuggestions(const std::string& word, std::vector<std::string>& suggestions) const { return 0; }
bool LLSpellChecker::getUseSpellCheck() { return false; }
boost::signals2::connection LLSpellChecker::setSettingsChangeCallback(const settings_change_signal_t::slot_type& cb)
{
    return sSettingsChangeSignal.connect(cb);
}
void LLSpellChecker::setUseSpellCheck(const std::string& dict_language) { }
void LLSpellChecker::setSecondaryDictionaries(dict_list_t dict_list) { }
bool LLSpellChecker::isActiveDictionary(const std::string& dict_language) const { return false; }
#endif // !CF_HUNSPELL

