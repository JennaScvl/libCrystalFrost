/*
 * libcrystalfrost - an llui folder view (LLFolderView: the inventory panels, an object's contents) published as rows for
 * the renderer, and the renderer's pointer handed to it as llui would.
 *
 * The renderer builds the folder view's panel itself (the compartment's LLInventoryPanel: scroller and LLFolderView)
 * and draws the rows from this; the rows stay the library's (filtering, sorting, opening, selection, renaming, drags).
 *
 * ROWS: {rows, width, height, status, metrics}
 *   rows     [{id, label, suffix, icon (the image's name), overlay (the link overlay image's name, "" for none),
 *             folder, open, selected, top, height, indent, label_x, style (LLFontGL style bits: bold 1, italic 2,
 *             underline 4), color ("#RRGGBBAA"), suffix_color, highlight [start, length] (the filter's match in the
 *             label, or absent)}]
 *            the folder view's visible rows in display order: top and height in the folder view's llui coordinates
 *            (origin bottom left), indent and label_x in the row's (LLFolderViewItem::getIndentation, getLabelXPos)
 *   width, height  the folder view's size (LLFolderView::arrange)
 *   status   {visible, text}  the status text the folder view shows without rows ("Searching...", "No matches")
 *   metrics  {arrow_size, icon_width, icon_pad, text_pad, item_top_pad}  folder_view_item.xml's (as created)
 *   drop     the id of the row a drag is over (LLFolderViewFolder's drag-and-drop highlight), "" for none
 *   scroll_to  the selected row's id when the selection moved since the last publish (scrollToShowSelection)
 *
 * MOUSE: {event, x, y, mask}  event "down" | "up" | "double" | "hover" | "right_down" | "right_up", x and y in the
 * folder view's llui coordinates. Goes to the view that has the mouse captured when it is inside the folder view (a
 * row that took the press: LLFolderViewItem's drag start lives there), else to the folder view. While the drag tool
 * holds the mouse (a drag started from a row) hover goes nowhere: the renderer sends the drag's pointer to
 * port/cf_dnd_model.h; an "up" then cancels a drag the renderer had not seen start yet.
 *
 * Everything here runs on the library's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_FOLDER_ROWS_H
#define CF_FOLDER_ROWS_H

#include "llsd.h"

#include <string>

class LLFolderView;
class LLView;

namespace cf
{
    namespace folder_rows
    {
        // The rows of the folder view; status_box is the folder view's status text (LLFolderView's child named after
        // the panel), or null. selected gets the first selected row's id.
        LLSD rowsOf(LLFolderView* root, LLView* status_box, std::string& selected);

        // One pointer event (MOUSE above).
        void mouse(LLFolderView* root, const LLSD& in);

        // Publishes a folder view's rows only when they changed (and scroll_to when the selection moved).
        class Publisher
        {
        public:
            // The rows when they changed since the last call, else undefined.
            LLSD changed(LLFolderView* root, LLView* status_box);
            void reset() { mLast.clear(); mSelected.clear(); }
        private:
            std::string mLast;
            std::string mSelected;
        };
    }
}

#endif // CF_FOLDER_ROWS_H
