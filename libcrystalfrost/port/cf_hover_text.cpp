/*
 * libcrystalfrost - llSetText hover text for the renderer (see cf_hover_text.h). The RLVa filter and the placement are
 * Firestorm's (llhudtext.cpp LLHUDText::setString, llviewerobject.cpp LLViewerObject::updateText); the registry is not.
 *
 * Licensed under the GNU Lesser General Public License, version 2.1 (the library's licence).
 */
#include "llviewerprecompiledheaders.h"

#include "cf_hover_text.h"

#include <unordered_map>

#include "llviewerobject.h"
#include "llvoavatar.h"
#include "rlvactions.h"
#include "rlvcommon.h"

namespace cf::hover_text
{
    namespace
    {
        struct Entry
        {
            Text        text;
            std::string objectText;   // LLHUDText::mObjText: the unfiltered text (RLVa keeps it)
        };

        std::unordered_map<LLViewerObject*, Entry> sTexts;
        U32 sNextId = 1;

        // Only blank characters: white space and U+2800 (BRAILLE PATTERN BLANK, UTF-8 E2 A0 80).
        bool isBlank(const std::string& text)
        {
            for (size_t i = 0; i < text.size();)
            {
                const unsigned char c = (unsigned char)text[i];
                if (c == ' ' || c == '\t' || c == '\n' || c == '\r')
                {
                    ++i;
                }
                else if (c == 0xE2 && i + 2 < text.size() && (unsigned char)text[i + 1] == 0xA0
                         && (unsigned char)text[i + 2] == 0x80)
                {
                    i += 3;
                }
                else
                {
                    return false;
                }
            }
            return true;
        }

        // llhudtext.cpp LLHUDText::setString(text_utf8) [RLVa:KB] - Checked: RLVa-2.0.3
        void setString(Entry& entry, const std::string& text_utf8)
        {
            LLViewerObject* source = entry.text.object.get();
            // libcrystalfrost (CF-DEVIATION): text that shows nothing (alpha 0, or only blank characters) goes to the
            // renderer as it is: filtering it hides nothing, and renderer features read it (Crystal Frost water prims)
            if (entry.text.color.mV[VALPHA] < 0.5f / 255.f || isBlank(text_utf8))
            {
                entry.text.shown = text_utf8;
                return;
            }
            if (RlvActions::isRlvEnabled())
            {
                std::string text(text_utf8);
                if (RlvActions::canShowHoverText(source))
                {
                    if (!RlvActions::canShowLocation())
                        RlvUtil::filterLocation(text);

                    bool fCanShowNearby = RlvActions::canShowNearbyAgents();
                    if ( (!RlvActions::canShowName(RlvActions::SNC_DEFAULT)) || (!fCanShowNearby) )
                        RlvUtil::filterNames(text, true, !fCanShowNearby);
                }
                else
                {
                    text = "";
                }
                entry.text.shown = text;
            }
            else
            {
                entry.text.shown = text_utf8;
            }
        }
    }

    void onHoverText(LLViewerObject* object)
    {
        if (!object)
        {
            return;
        }
        if (object->mHudText.empty())
        {
            sTexts.erase(object);   // mText->markDead(); mText = NULL;
            return;
        }
        auto it = sTexts.find(object);
        if (it == sTexts.end())
        {
            // initHudText()
            Entry& entry = sTexts[object];
            entry.text.id = sNextId++;
            entry.text.object = object;
            it = sTexts.find(object);
        }
        Entry& entry = it->second;
        // mText->setColor(LLColor4(coloru)); mText->setString(temp_string); mText->setObjectText(temp_string);
        entry.text.color = object->mHudTextColor;
        entry.objectText = object->mHudText;
        setString(entry, entry.objectText);
    }

    void onObjectDead(LLViewerObject* object)
    {
        sTexts.erase(object);
    }

    // llhudtext.cpp LLHUDText::refreshAllObjectText(eObjFilter)
    void refreshAll(bool hud_only)
    {
        for (auto& [object, entry] : sTexts)
        {
            if ((!entry.objectText.empty()) && (LL_PCODE_VOLUME == object->getPCode()) &&
                ((!hud_only) || (object->isHUDAttachment())))
            {
                setString(entry, entry.objectText);
            }
        }
    }

    void collect(std::vector<const Text*>& out)
    {
        out.clear();
        for (const auto& [object, entry] : sTexts)
        {
            if (!object->isDead())
            {
                out.push_back(&entry.text);
            }
        }
    }

    // llviewerobject.cpp LLViewerObject::updateText()
    void placement(const Text& text, LLVector3& position, bool& hidden)
    {
        LLViewerObject* object = text.object.get();
        hidden = false;
        LLVOAvatar* avatar = object->getAvatar();
        if (avatar)
        {
            hidden = avatar->isInMuteList();
        }

        LLVector3 up_offset(0,0,0);
        up_offset.mV[2] = object->getScale().mV[VZ]*0.6f;

        if (object->mDrawable.notNull())
        {
            position = object->getRenderPosition() + up_offset;
        }
        else
        {
            position = object->getPositionAgent() + up_offset;
        }
    }

    void reset()
    {
        sTexts.clear();
    }
}
