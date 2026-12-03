/**
 * libcrystalfrost seam standing in for newview/llversioninfo.h.
 *
 * Firestorm's version is compiled in; the library's is the one its host passes
 * (cf_config: channel and version), set at initialization.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLVERSIONINFO_H
#define LL_LLVERSIONINFO_H

#include "llsingleton.h"
#include "stdtypes.h"
#include "llstring.h"

#include <string>

class LLVersionInfo : public LLSingleton<LLVersionInfo>
{
    LLSINGLETON_EMPTY_CTOR(LLVersionInfo);
public:
    void set(const std::string& channel, S32 major, S32 minor, S32 patch, U64 build)
    {
        mChannel = channel; mMajor = major; mMinor = minor; mPatch = patch; mBuild = build;
    }

    std::string getVersion() const { return llformat("%d.%d.%d.%llu", mMajor, mMinor, mPatch, (unsigned long long)mBuild); }
    S32 getMajor() const { return mMajor; }
    S32 getMinor() const { return mMinor; }
    S32 getPatch() const { return mPatch; }
    U64 getBuild() const { return mBuild; }
    std::string getChannel() const { return mChannel; }
    std::string getBuildVersion() const { return llformat("%llu", (unsigned long long)mBuild); }
    std::string getShortVersion() const { return llformat("%d.%d.%d", mMajor, mMinor, mPatch); }

    using FSViewerMaturity =
    enum class FSViewerMaturityEnum
    {
        UNOFFICIAL_VIEWER=0,
        ALPHA_VIEWER,
        MANUAL_VIEWER,
        BETA_VIEWER,
        NIGHTLY_VIEWER,
        RELEASE_VIEWER,
        STREAMING_VIEWER,
    };
    FSViewerMaturity getFSViewerMaturity() const;
// </FS:Beq>

    std::string getReleaseNotes() const { return mReleaseNotes; }

private:
    std::string mReleaseNotes;
    std::string mChannel;
    S32 mMajor = 0, mMinor = 0, mPatch = 0;
    U64 mBuild = 0;
};

#endif
