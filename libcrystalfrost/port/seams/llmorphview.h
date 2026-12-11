/**
 * libcrystalfrost seam standing in for newview/llmorphview.h.

CF-CUT(UI): the appearance editor's morph view is not ported; gMorphView
stays null, as Firestorm's is until the editor opens.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef LL_LLMORPHVIEW_H
#define LL_LLMORPHVIEW_H

class LLMorphView
{
public:
    void setVisible(bool visible) { }
    bool getVisible() const { return false; }
    void setCameraDrivenByKeys(bool b) { }
};

extern LLMorphView *gMorphView;

#endif // LL_LLMORPHVIEW_H
