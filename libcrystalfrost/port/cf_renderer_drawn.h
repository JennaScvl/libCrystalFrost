/*
 * libcrystalfrost - a real llui floater the renderer draws: it draws muted and takes no mouse from llui while the
 * renderer owns it (its draw-time logic still runs).
 *
 * In the class:      CF_RENDERER_DRAWN_DECLS
 * In its .cpp:       CF_RENDERER_DRAWN_DEFS(LLFloaterPreference, LLFloater, cf::prefs_ui::rendererOwns())
 * and in its draw(): CF_RENDERER_DRAWN_MUTE(cf::prefs_ui::rendererOwns()); before the base class's draw.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_RENDERER_DRAWN_H
#define CF_RENDERER_DRAWN_H

#include "../client/cf_ui_draw.h"   // cf::ui::drawlist::Mute

#include <optional>

#define CF_RENDERER_DRAWN_DECLS \
    bool handleHover(S32 x, S32 y, MASK mask) override; \
    bool handleMouseDown(S32 x, S32 y, MASK mask) override; \
    bool handleMouseUp(S32 x, S32 y, MASK mask) override; \
    bool handleRightMouseDown(S32 x, S32 y, MASK mask) override; \
    bool handleRightMouseUp(S32 x, S32 y, MASK mask) override; \
    bool handleMiddleMouseDown(S32 x, S32 y, MASK mask) override; \
    bool handleMiddleMouseUp(S32 x, S32 y, MASK mask) override; \
    bool handleDoubleClick(S32 x, S32 y, MASK mask) override; \
    bool handleScrollWheel(S32 x, S32 y, S32 clicks) override; \
    bool handleToolTip(S32 x, S32 y, MASK mask) override;

#define CF_RENDERER_DRAWN_DEFS(Class, Base, owned) \
    bool Class::handleHover(S32 x, S32 y, MASK mask) { return !(owned) && Base::handleHover(x, y, mask); } \
    bool Class::handleMouseDown(S32 x, S32 y, MASK mask) { return !(owned) && Base::handleMouseDown(x, y, mask); } \
    bool Class::handleMouseUp(S32 x, S32 y, MASK mask) { return !(owned) && Base::handleMouseUp(x, y, mask); } \
    bool Class::handleRightMouseDown(S32 x, S32 y, MASK mask) { return !(owned) && Base::handleRightMouseDown(x, y, mask); } \
    bool Class::handleRightMouseUp(S32 x, S32 y, MASK mask) { return !(owned) && Base::handleRightMouseUp(x, y, mask); } \
    bool Class::handleMiddleMouseDown(S32 x, S32 y, MASK mask) { return !(owned) && Base::handleMiddleMouseDown(x, y, mask); } \
    bool Class::handleMiddleMouseUp(S32 x, S32 y, MASK mask) { return !(owned) && Base::handleMiddleMouseUp(x, y, mask); } \
    bool Class::handleDoubleClick(S32 x, S32 y, MASK mask) { return !(owned) && Base::handleDoubleClick(x, y, mask); } \
    bool Class::handleScrollWheel(S32 x, S32 y, S32 clicks) { return !(owned) && Base::handleScrollWheel(x, y, clicks); } \
    bool Class::handleToolTip(S32 x, S32 y, MASK mask) { return !(owned) && Base::handleToolTip(x, y, mask); }

#define CF_RENDERER_DRAWN_MUTE(owned) \
    std::optional<cf::ui::drawlist::Mute> cf_renderer_drawn_mute; \
    if (owned) \
    { \
        cf_renderer_drawn_mute.emplace(); \
    }

#endif // CF_RENDERER_DRAWN_H
