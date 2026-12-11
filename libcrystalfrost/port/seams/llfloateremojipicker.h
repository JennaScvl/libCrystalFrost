/*
 * libcrystalfrost - seam for Firestorm's llfloateremojipicker.h (LLFloaterEmojiPicker).
 *
 * The emoji picker floater is the renderer's (port/cf_chat_model.h: "emoji_search" / "emoji_results"). Its
 * recently / frequently used state is ported verbatim (port/seams/llfloateremojipicker.cpp: onEmojiUsed,
 * loadState, saveState, the per-account emoji_floater_state.xml). CF-PORT-NEXT(EMOJI): the floater itself.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LLFLOATEREMOJIPICKER_H
#define LLFLOATEREMOJIPICKER_H

#include "llstring.h"

#include <boost/signals2.hpp>
#include <list>

class LLFloaterEmojiPicker
{
public:
    // llfloateremojipicker.h, verbatim declarations
    using recent_emojis_updated_callback_t = boost::signals2::signal<void(const std::list<llwchar>& recent_emojis_list)>;

    static std::list<llwchar>& getRecentlyUsed();
    static void onEmojiUsed(llwchar emoji);
    static void loadState();
    static void saveState();
    static boost::signals2::connection setRecentEmojisUpdatedCallback(const recent_emojis_updated_callback_t::slot_type& cb)
    {
        return sRecentEmojisUpdatedCallback.connect(cb);
    }

    // libcrystalfrost: the frequently used list (the picker's "frequently used" category) and the logout reset (the
    // state file is per account; Firestorm's process ends with the account)
    static const std::list<std::pair<llwchar, U32>>& getFrequentlyUsed();
    static void resetState();

private:
    static recent_emojis_updated_callback_t sRecentEmojisUpdatedCallback;
};

#endif // LLFLOATEREMOJIPICKER_H
