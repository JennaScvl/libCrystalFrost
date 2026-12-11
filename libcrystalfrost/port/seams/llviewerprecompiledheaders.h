/**
 * libcrystalfrost seam standing in for newview/llviewerprecompiledheaders.h.
 *
 * Firestorm's viewer PCH pulls in the llcommon/llmath/llmessage headers the
 * newview sources rely on without including them, plus llrender/llui. This
 * seam keeps the same library includes so ported newview files compile
 * unmodified, and drops the GL (llgl.h, llrender.h) and UI (llui) parts:
 * libcrystalfrost has no GL and no UI.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLVIEWERPRECOMPILEDHEADERS_H
#define LL_LLVIEWERPRECOMPILEDHEADERS_H

#include "linden_common.h"
#include "llwin32headers.h"

#include <algorithm>
#include <deque>
#include <functional>
#include <list>
#include <map>
#include <queue>
#include <set>
#include <vector>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

// llcommon
#include "apply.h"
#include "function_types.h"
#include "indra_constants.h"
#include "llinitparam.h"
#include "llapp.h"
#include "llcriticaldamp.h"
#include "lldefs.h"
#include "lldepthstack.h"
#include "llerror.h"
#include "llfasttimer.h"
#include "llframetimer.h"
#include "llinstancetracker.h"
#include "llpointer.h"
#include "llprocessor.h"
#include "llrand.h"
#include "llrefcount.h"
#include "llsafehandle.h"
#include "llsd.h"
#include "llsingleton.h"
#include "llstl.h"
#include "llstrider.h"
#include "llstring.h"
#include "llsys.h"
#include "lltimer.h"
#include "lluuid.h"
#include "stdtypes.h"
#include "u64.h"

// llmath
#include "llmath.h"
#include "llbbox.h"
#include "llbboxlocal.h"
#include "llcamera.h"
#include "llcoord.h"
#include "llcoordframe.h"
#include "llcrc.h"
#include "llplane.h"
#include "llquantize.h"
#include "llrect.h"
#include "m3math.h"
#include "m4math.h"
#include "llquaternion.h"
#include "v2math.h"
#include "v3color.h"
#include "v3dmath.h"
#include "v3math.h"
#include "v4color.h"
#include "v4coloru.h"
#include "v4math.h"
#include "xform.h"
#include "llvector4a.h"
#include "llmatrix4a.h"
#include "lloctree.h"
#include "llvolume.h"

// llfilesystem
#include "lldir.h"

// llmessage
#include "llassetstorage.h"
#include "llavatarnamecache.h"
#include "llcachename.h"
#include "llcorehttputil.h"

// CF-CUT(GL): #include "llgl.h", #include "llrender.h" (llrender)
// llcharacter
#include "llcharacter.h"
#include "llnotifications.h"
#include "llpanel.h"
#include "llfloater.h"
// llxml: llui's headers bring llcontrol.h (LLControlGroup, LLCachedControl) into Firestorm's PCH.
#include "llcontrol.h"

#include <boost/signals2.hpp>
#include <boost/json.hpp>

#include "glm/glm.hpp"
#include "glm/gtc/type_ptr.hpp"
#include "glm/ext/quaternion_float.hpp"
#include "glm/gtx/quaternion.hpp"
#include "glm/gtx/matrix_decompose.hpp"

// Firestorm additions
#include "llavatarname.h"
#include "llformat.h"
#include "lluictrl.h"
#include "llview.h"
#include <boost/array.hpp>
#include <boost/bind.hpp>
#include <boost/filesystem.hpp>
#include <boost/foreach.hpp>
#include <boost/lexical_cast.hpp>
#include <boost/regex.hpp>
#include <boost/tokenizer.hpp>
#include <boost/algorithm/string.hpp>
#include <boost/algorithm/string_regex.hpp>
#include <boost/algorithm/string/replace.hpp>
#include <boost/function/function1.hpp>
#include <ranges>

#endif
