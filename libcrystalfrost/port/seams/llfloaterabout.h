/*
 * libcrystalfrost - seam for Firestorm's llfloaterabout.h: llfloaterabout.cpp's class LLFloaterAbout (the About
 * floater, "sl_about", floater_about.xml), moved into the header so the renderer's model (port/cf_about_model.cpp)
 * can reach it. The class is ported in port/llfloaterabout.cpp.
 *
 * The renderer draws it (port/cf_about_model.h): it draws muted and takes no mouse from llui while the renderer owns
 * it. CF-CUT(MISC): the update check (Firestorm disables its button too) and the LLFloaterAbout event API listener.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLFLOATERABOUT_H
#define LL_LLFLOATERABOUT_H

#include "llfloater.h"
#include "cf_renderer_drawn.h"

class LLFloaterAbout
    : public LLFloater
{
    friend class LLFloaterReg;
private:
    LLFloaterAbout(const LLSD& key);
    virtual ~LLFloaterAbout();

public:
    bool postBuild() override;
    void draw() override;               // libcrystalfrost: CF_RENDERER_DRAWN_MUTE
    CF_RENDERER_DRAWN_DECLS

    /// Obtain the data used to fill out the contents string. This is
    /// separated so that we can programmatically access the same info.
    static LLSD getInfo();
    void onClickCopyToClipboard();

// <FS:Ansariel> Release notes link not updating
//private:
    void setSupportText(const std::string& server_release_notes_url);

    static void startFetchServerReleaseNotes();
    static void fetchServerReleaseNotesCoro(const std::string cap_url);
    static void handleServerReleaseNotes(LLSD results);

    // libcrystalfrost: llappviewer.cpp LLAppViewer::getViewerInfo() / getViewerInfoString(), which the seam's
    // LLAppViewer doesn't have
    static LLSD getViewerInfo();
    static std::string getViewerInfoString(bool default_string = false);
    // libcrystalfrost: the renderer's graphics device ({vendor, name, memory_mb, api}), which Firestorm reads from GL
    static void setRendererInfo(const LLSD& info);
};

#endif // LL_LLFLOATERABOUT_H
