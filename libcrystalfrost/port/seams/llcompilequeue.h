/**
 * libcrystalfrost seam standing in for newview/llcompilequeue.h (the script queues: LLFloaterCompileQueue,
 * "Recompile Scripts in Selection").
 *
 * CF-PORT-NEXT(COMPILE-QUEUE): the compile queue is not ported. FSLSLPreprocessor's standalone mode (the queue's
 * preprocessing, port/fslslpreproc.cpp) needs LLScriptQueueData (verbatim below) and the queue's two callbacks, which
 * do nothing here: nothing constructs a standalone preprocessor until the queue is ported.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLCOMPILEQUEUE_H
#define LL_LLCOMPILEQUEUE_H

#include "llerror.h"
#include "llinventory.h"
#include "llpointer.h"
#include "lluuid.h"

#include <string>
#include <string_view>

// llcompilequeue.h, verbatim
struct LLScriptQueueData
{
    LLUUID mQueueID;
    LLUUID mTaskId;
    LLPointer<LLInventoryItem> mItem;
    LLUUID mExperienceId;
    std::string mExperiencename;

    LLScriptQueueData(const LLUUID& q_id, const LLUUID& task_id, const LLUUID& experience_id, LLInventoryItem* item) :
        mQueueID(q_id),
        mTaskId(task_id),
        mExperienceId(experience_id),
        mItem(new LLInventoryItem(item))
    { }

};

class LLFloaterCompileQueue
{
public:
    // CF-PORT-NEXT(COMPILE-QUEUE): llcompilequeue.cpp. Until then they log what the queue would get (the preview
    // model's "preprocess" test reads it).
    static void scriptPreprocComplete(LLScriptQueueData* data, LLAssetType::EType type, const std::string& script_text)
    {
        LL_INFOS("FSLSLPreprocessor") << "compile queue: preprocessed script: " << script_text << LL_ENDL;
    }
    static void scriptLogMessage(LLScriptQueueData* data, std::string_view message)
    {
        LL_INFOS("FSLSLPreprocessor") << "compile queue: " << message << LL_ENDL;
    }
};

#endif // LL_LLCOMPILEQUEUE_H
