/**
 * libcrystalfrost: the viewer statistics Second Life asks every viewer built on its source to send.
 *
 * LL's Third-Party Viewer Policy 2.h: a viewer based on LL's source must not omit LL's viewer statistics packet
 * (the ViewerStats capability post, llviewerstats.cpp send_viewer_stats()). 2.c.i: it must not mask the machine's
 * identifiers either, so the login sends id0 (the hashed volume serial, LLAppViewerWin32::generateSerialNumber()).
 *
 * Runs on the library thread (the session's idle and quit); nothing here touches the host.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_VIEWER_STATS_H
#define CF_VIEWER_STATS_H

#include <string>

namespace cf::viewer_stats
{
    // llappviewerwin32.cpp LLAppViewerWin32::generateSerialNumber(): MD5 hex of the C: volume serial ("" if unknown)
    const std::string& serialNumber();
    // llappviewer.cpp idle(): send the stats now and then every SEND_STATS_PERIOD (300 s) while connected
    void idle();
    // llviewerstats.cpp send_viewer_stats(false) (Firestorm never sends preferences); llappviewer.cpp requestQuit()
    void send();
}

#endif // CF_VIEWER_STATS_H
