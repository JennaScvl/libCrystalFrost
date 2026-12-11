/*
 * libcrystalfrost - drops on the renderer's hand-made windows that give inventory: an IM conversation and a profile
 * (port/cf_dnd_model.h targets):
 *   {kind: "view", channel: "im", session}  the conversation's IM floater (FSFloaterIM::handleDragAndDrop: gives to
 *                                            the other participant of a one-to-one IM, invites with calling cards
 *                                            to a group or ad-hoc chat, adds a dragged person); without one, a
 *                                            one-to-one session's give as that floater makes it
 *   {kind: "view", channel: "avatar", agent} a resident's profile (LLPanelProfileSecondLife::handleDragAndDrop: gives
 *                                            to the resident; not to oneself)
 *
 * Everything here runs on the library's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#include "llviewerprecompiledheaders.h"

#include "cf_dnd_model.h"

#include "fsfloaterim.h"
#include "llagent.h"
#include "llimview.h"
#include "lltooldraganddrop.h"
#include "llview.h"

namespace cf
{
namespace dnd
{
namespace
{
    // The give a drop on an IM floater or a profile makes: LLToolDragAndDrop::handleGiveDragAndDrop to the resident
    // (and the session), as FSFloaterIM::handleDragAndDrop (IM_NOTHING_SPECIAL) and
    // LLPanelProfileSecondLife::handleDragAndDrop call it.
    class GiveView : public LLView
    {
    public:
        GiveView() : LLView(LLView::Params()) {}

        LLUUID mAgent;
        LLUUID mSession;
        FSFloaterIM* mFloater = nullptr;   // the session's IM floater: its own drop handling

        bool handleDragAndDrop(S32 x, S32 y, MASK mask, bool drop, EDragAndDropType cargo_type, void* cargo_data,
                               EAcceptance* accept, std::string& tooltip_msg) override
        {
            if (mFloater)
            {
                return mFloater->handleDragAndDrop(x, y, mask, drop, cargo_type, cargo_data, accept, tooltip_msg);
            }
            if (mAgent.isNull() || mAgent == gAgentID)
            {
                // llpanelprofile.cpp: no point sharing with one's own profile
                *accept = ACCEPT_NO;
                return true;
            }
            LLToolDragAndDrop::handleGiveDragAndDrop(mAgent, mSession, drop, cargo_type, cargo_data, accept);
            return true;
        }
    };

    GiveView& giveView()
    {
        static GiveView* sView = new GiveView();
        return *sView;
    }

    struct Register
    {
        Register()
        {
            registerResolver("im", [](const LLSD& target) -> LLView*
            {
                const LLUUID session = target["session"].asUUID();
                if (session.isNull())
                {
                    return nullptr;
                }
                GiveView& view = giveView();
                view.mSession = session;
                view.mAgent.setNull();
                view.mFloater = FSFloaterIM::findInstance(session);
                if (!view.mFloater)
                {
                    LLIMModel::LLIMSession* s = LLIMModel::getInstance()->findIMSession(session);
                    if (!s || !s->isP2PSessionType())
                    {
                        return nullptr;
                    }
                    view.mAgent = s->mOtherParticipantID;
                }
                return &view;
            });
            registerResolver("avatar", [](const LLSD& target) -> LLView*
            {
                GiveView& view = giveView();
                view.mAgent = target["agent"].asUUID();
                view.mSession.setNull();
                view.mFloater = nullptr;
                return view.mAgent.notNull() ? &view : nullptr;
            });
        }
    };
}

void initGiveTargets()
{
    static Register sRegister;
}
}
}
