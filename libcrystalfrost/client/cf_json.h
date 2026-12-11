/*
 * libcrystalfrost - LLSD -> JSON text for events.
 *
 * Unlike llcommon's LlsdToJson (which treats binary as a fatal error),
 * this encodes binary as base64 so any event body can be forwarded.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#pragma once

#include <string>

#include "llsd.h"

namespace cf
{
    std::string to_json(const LLSD& value);
}
