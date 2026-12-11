/*
 * libcrystalfrost - seam for Firestorm's lltranslate.h (LLTranslate: chat translation services).
 *
 * Translation isn't ported (TranslateChat and TranslateIM are off by default): no service is
 * configured, so nothing is ever translated. CF-PORT-NEXT(TRANSLATE): port lltranslate.cpp.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLTRANSLATE_H
#define LL_LLTRANSLATE_H

#include <functional>
#include <string>
#include "llsingleton.h"

class LLTranslate : public LLSingleton<LLTranslate>
{
    LLSINGLETON_EMPTY_CTOR(LLTranslate);
public:
    // lltranslate.h, verbatim
    typedef enum e_service {
        SERVICE_AZURE,
        SERVICE_GOOGLE,
        SERVICE_DEEPL,
    } EService;

    typedef std::function<void(EService, bool, S32)> KeyVerificationResult_fn;
    typedef std::function<void(std::string, std::string)> TranslationSuccess_fn;
    typedef std::function<void(int, std::string)> TranslationFailure_fn;

    // CF-PORT-NEXT(TRANSLATE): no translation service, so the failure callback runs (as lltranslate.cpp does when
    // no service is configured).
    static void translateMessage(const std::string& from_lang, const std::string& to_lang, const std::string& mesg,
                                 TranslationSuccess_fn success, TranslationFailure_fn failure)
    {
        if (failure)
        {
            failure(0, "Translation is not available");
        }
    }
    static std::string getTranslateLanguage() { return std::string(); }
    static bool isTranslationConfigured() { return false; }
    static std::string removeNoTranslateTags(std::string mesg) { return mesg; }

    void logCharsSeen(size_t count) {}
    void logCharsSent(size_t count) {}
    void logSuccess(S32 count) {}
    void logFailure(S32 count) {}
};

#endif // LL_LLTRANSLATE_H
