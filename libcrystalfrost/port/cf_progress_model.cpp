/*
 * libcrystalfrost - the progress screen's model (port/cf_progress_model.h): LLViewerWindow's progress calls and the
 * state logic of LLProgressView / LLProgressViewMini (llprogressview.cpp, Firestorm), whose drawing is the renderer's.
 *
 * Everything here runs on the library's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "cf_progress_model.h"

#include "cf_ui_model.h"
#include "llagent.h"
#include "llappviewer.h"
#include "llsdserialize.h"
#include "llstartup.h"
#include "llviewerdisplay.h"
#include "llviewerwindow.h"

#include <sstream>

namespace cf
{
namespace progress
{
const std::string CHANNEL = "progress";
const F32 FADE_TO_WORLD_TIME = 1.0f;    // llprogressview.cpp

namespace
{
    // LLProgressView
    struct View
    {
        bool         visible = false;
        LLFrameTimer fadeFromLoginTimer;    // <FS:Zi> Fade teleport screens
        LLFrameTimer fadeToWorldTimer;
        std::string  text;
        F32          percent = 0.f;
        std::string  message;
        bool         cancelVisible = false;
        bool         cancelEnabled = false;
        std::string  cancelLabel;

        View()
        {
            fadeFromLoginTimer.stop();
            fadeToWorldTimer.stop();
        }

        // LLProgressView::setVisible
        void setVisible(bool show)
        {
            if (!show && fadeFromLoginTimer.getStarted())
            {
                fadeFromLoginTimer.stop();
            }
            if (visible && !show)
            {
                visible = false;
            }
            else if (show && (!visible || fadeToWorldTimer.getStarted()))
            {
                fadeToWorldTimer.stop();
                visible = true;
            }
        }

        // LLProgressView::fade
        void fade(bool in)
        {
            if (in)
            {
                fadeFromLoginTimer.start();
                fadeToWorldTimer.stop();
                setVisible(true);
            }
            else
            {
                fadeFromLoginTimer.stop();
                fadeToWorldTimer.start();
                // set visibility will be done in the draw() method after fade
            }
        }

        // LLProgressView::draw's end of the fade to the world: the panel hides
        void update()
        {
            if (fadeToWorldTimer.getStarted() && fadeToWorldTimer.getElapsedTimeF32() > FADE_TO_WORLD_TIME)
            {
                fadeToWorldTimer.stop();
                setVisible(false);
                gProgressViewVisible = false;
            }
        }

        // LLProgressView::setCancelButtonVisible
        void setCancelButtonVisible(bool b, const std::string& label)
        {
            cancelVisible = b;
            cancelEnabled = b;
            cancelLabel = label;
        }
    };

    // LLProgressViewMini
    struct Mini
    {
        bool        visible = false;
        std::string text;
        F32         percent = 0.f;
        bool        cancelVisible = false;
        bool        cancelEnabled = false;
        std::string cancelLabel;

        void setPercent(F32 p)
        {
            percent = p;
            // hide ourselves when 100% is reached. This is necessary because the login code
            // expects the fullscreen panel to hide itself when login is completed
            if (p == 100.0f)
            {
                visible = false;
            }
        }
    };

    std::string sLast;

    std::string fadeName(const View& v)
    {
        if (v.fadeFromLoginTimer.getStarted())
        {
            return "in";
        }
        if (v.fadeToWorldTimer.getStarted())
        {
            return "out";
        }
        return "";
    }
}

static View sView;
static Mini sMini;

namespace
{
    LLSD state()
    {
        LLSD m = LLSD::emptyMap();
        m["kind"] = "state";
        LLSD v = LLSD::emptyMap();
        v["visible"] = sView.visible;
        v["fade"] = fadeName(sView);
        v["text"] = sView.text;
        v["percent"] = sView.percent;
        v["message"] = sView.message;
        v["title"] = LLAppViewer::instance() ? LLAppViewer::instance()->getSecondLifeTitle() : std::string();
        v["cancel_visible"] = sView.cancelVisible;
        v["cancel_enabled"] = sView.cancelEnabled;
        v["cancel_label"] = sView.cancelLabel;
        m["view"] = v;
        LLSD mini = LLSD::emptyMap();
        mini["visible"] = sMini.visible;
        mini["text"] = sMini.text;
        mini["percent"] = sMini.percent;
        mini["cancel_visible"] = sMini.cancelVisible;
        mini["cancel_enabled"] = sMini.cancelEnabled;
        mini["cancel_label"] = sMini.cancelLabel;
        m["mini"] = mini;
        return m;
    }

    void flush()
    {
        sView.update();
        LLSD m = state();
        std::ostringstream out;
        LLSDSerialize::toNotation(m, out);
        if (out.str() == sLast)
        {
            return;
        }
        sLast = out.str();
        cf::uimodel::publish(CHANNEL, m);
    }

    // LLProgressView::onCancelButtonClicked / LLProgressViewMini::onCancelButtonClicked
    void onCancel(bool mini)
    {
        // Quitting viewer here should happen only when "Quit" button is pressed while starting up.
        // Check for startup state is used here instead of teleport state to avoid quitting when
        // cancel is pressed while teleporting inside region (EXT-4911)
        if (LLStartUp::getStartupState() < STATE_STARTED)
        {
            // CF-CUT(UI): LLAppViewer::instance()->requestQuit() (the renderer owns login and quitting)
            LL_INFOS() << "User requesting quit during login (the renderer owns quitting)" << LL_ENDL;
            return;
        }
        gAgent.teleportCancel();
        if (mini)
        {
            sMini.cancelEnabled = false;
            sMini.visible = false;
        }
        else
        {
            sView.cancelEnabled = false;
            sView.setVisible(false);
        }
        gProgressViewVisible = sView.visible;
    }

    void onAction(const LLSD& in)
    {
        const std::string action = in["action"].asString();
        if (action == "cancel")
        {
            onCancel(in["mini"].asBoolean());
        }
        else if (action == "own")
        {
            sLast.clear();
        }
    }
}

void init()
{
    static bool sDone = false;
    if (sDone)
    {
        return;
    }
    sDone = true;
    cf::uimodel::registerHandler(CHANNEL, &onAction);
    cf::uimodel::registerFlush(&flush);
}

void setViewVisible(bool show)
{
    sView.setVisible(show);
    gProgressViewVisible = sView.visible;
}

void reset()
{
    sView = View();
    sMini = Mini();
    sLast.clear();
}
}
}

// ---- llviewerwindow.cpp's progress calls (Firestorm's, with <FS:Zi> Fade teleport screens) ----

void LLViewerWindow::setShowProgress(const bool show, bool fullscreen)
{
    if (show)
    {
        if (!fullscreen)
        {
            cf::progress::sMini.visible = true;
        }
        // CF-CUT(UI): quitRequested()'s mProgressView->setVisible(true) (quitting is the renderer's)
        if (fullscreen)
        {
            cf::progress::sView.fade(true);
        }
    }
    else
    {
        if (cf::progress::sView.visible)
        {
            cf::progress::sView.fade(false);
        }
        cf::progress::sMini.visible = false;
    }
    // libcrystalfrost: gProgressViewVisible stands for getProgressView()->getVisible() (llviewerdisplay.h)
    gProgressViewVisible = cf::progress::sView.visible;
}

bool LLViewerWindow::getShowProgress() const
{
    return cf::progress::sView.visible;
}

void LLViewerWindow::setProgressString(const std::string& string)
{
    cf::progress::sView.text = string;
    cf::progress::sMini.text = string;
}

void LLViewerWindow::setProgressPercent(const F32 percent)
{
    cf::progress::sView.percent = percent;
    cf::progress::sMini.setPercent(percent);
}

void LLViewerWindow::setProgressMessage(const std::string& msg)
{
    cf::progress::sView.message = msg;
}

void LLViewerWindow::setProgressCancelButtonVisible(bool b, const std::string& label)
{
    cf::progress::sView.setCancelButtonVisible(b, label);
    cf::progress::sMini.cancelVisible = b;
    cf::progress::sMini.cancelEnabled = b;
    cf::progress::sMini.cancelLabel = label;
}
