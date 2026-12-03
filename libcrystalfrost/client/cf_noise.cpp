/*
 * libcrystalfrost - compiles newview/noise.cpp unmodified.
 *
 * noise.cpp includes the viewer's giant precompiled header. Pre-defining
 * that header's include guard skips it; noise.cpp only needs
 * linden_common.h, noise.h and llrand.h.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "linden_common.h"

#define LL_LLVIEWERPRECOMPILEDHEADERS_H
#include "noise.cpp"
