/**
 * libcrystalfrost - Firestorm's floaters that are a web page in a window, shown by the renderer as its own browser
 * windows (Unity-native, in the window's XUI size and title):
 *   "destinations"  LLFloaterDestinations (llfloaterdestinations.cpp): the destination guide
 *
 * The floater's logic that picks the page is here, verbatim; the page is the renderer's built-in browser. Messages on
 * the "web" channel (port/cf_ui_model.h):
 *   {kind:"floater", name, xui, url, toggle}   open (or, toggle, close if open) the named web floater on url
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#pragma once
#include <string>
#include "llsd.h"

namespace cf
{
namespace webfloaters
{
    bool isRendererWindow(const std::string& floater_name);
    void showWindow(const std::string& floater_name, const LLSD& key, bool toggle);
}
}
