/*
 * libcrystalfrost - the inventory floaters (LLFloaterSidePanelContainer "inventory" and "secondary_inventory",
 * floater_my_inventory.xml) as renderer-built Frost Glass windows.
 *
 * Firestorm's inventory stays the logic: the floaters are built by llui with Firestorm's own classes
 * (LLSidepanelInventory, LLPanelMainInventory and its FSInventoryCustomTabs, the inventory panels and their folder
 * views, the bridges), opened and closed by Firestorm's own code (the toolbar's Inventory button, Ctrl+I, "New
 * Inventory Window", the menus). Once the renderer owns them ("own") they draw muted and take no mouse; their
 * draw-time logic still runs. The renderer builds floater_my_inventory.xml with the compartment's llui layout, draws
 * it in Firestorm's faces (1:1), draws the folder views' rows from "panels" and sends the user's input back.
 *
 * CHANNEL "inventory", library -> renderer (every message carries "id", the floater: its instance name and key):
 *   "open"   {id, title}  a floater became visible (the renderer shows its window)
 *   "close"  {id}         it was hidden or closed
 *   "state"  {id, ...}    only what changed since the last one
 *     title    the floater's title
 *     widgets  {<xui name>: {...}}  port/cf_view_mirror.h (the inventory panels' own views are not in it)
 *     panels   {<inventory panel's name>: ROWS}  the shown inventory panels' folder views (port/cf_folder_rows.h);
 *              only the panels in the visible chain, and only when their rows changed
 *     tabs     [{name, label, visible, button_visible, inventory}]  the "inventory filter tabs" container's tabs
 *              in order: Firestorm's own and the custom tabs FSInventoryCustomTabs adds in code (the renderer adds
 *              the panels its XUI build lacks; inventory: an LLInventoryPanel)
 *     added_panels  [{name, parent, left, bottom, width, height, visible}]  inventory panels Firestorm creates in code
 *              outside the tabs (the Received Items list, "inventory_inbox", LLPanelMarketplaceInbox::setupInventoryPanel):
 *              the parent's XUI name and the panel's rect in it (the renderer creates them)
 *     unported {<xui name>: what}  sent with the first state: widgets whose targets are not ported (draw red)
 *   "event"  {id, event, ...}  something Firestorm's code did that makes it pick a filter tab: neutral data, the renderer
 *            applies its own rule (it owns which tab shows) and then sends "active_panel" if its tab changed:
 *     "new_item"            a new item is being created in the All Items panel (the main inventory's "+" menu)
 *     "show_item" {item}    an item is shown in the All Items panel ("Show Original", leaving single folder view)
 *     "filter_reset"        the inventory filter was reset (reset_inventory_filter)
 *     "auto_open" {item}    a new item is shown in the main panel (LLInventoryPanel::openInventoryPanelAndSetSelection)
 *     "custom_tab_added" {panel}  the user added a custom tab (FSInventoryCustomTabs: the "+" tab, Clone)
 *     "custom_tab_shown" {panel}  a hidden custom tab was shown again (the hidden tabs' menu)
 *     "custom_tab_removed" {panel}  a custom tab was closed or hidden
 *     "custom_tabs_cleared" {panels: [name]}  the custom tabs were all removed (reloaded from the setting)
 *   "popup" / "popup_items" / "popup_close"  the folder views' right-click menus and the menu buttons' menus (gear,
 *            View: LLMenuButton) (port/cf_popup_mirror.h)
 *
 * Renderer -> library ({"op":"model","channel":"inventory","action":..., "id"}):
 *   "own"        {owns: bool}  (no id) the renderer draws the inventory floaters from now on
 *   "close"      {id}  the window's close button: LLFloater::closeFloater
 *   "rect"       {id, left, bottom, width, height}  where the renderer's window is, in llui's coordinates (UI pixels,
 *                origin bottom left): the floater takes that rect, so llui's own popups (the context menu, tooltips)
 *                open where the user sees the window
 *   "inv_mouse"  {id, panel, event, x, y, mask}  the pointer on an inventory panel's folder view
 *                (port/cf_folder_rows.h MOUSE)
 *   "popup_click" / "popup_close"  port/cf_popup_mirror.h (no id)
 *   "active_panel" {id, panel}  the filter tab the renderer shows (its panel's name): the panel the user works in,
 *                which Firestorm's actions read (sort, search type, filters, New Folder, doToSelected...). Runs the
 *                tab container's commit (LLPanelMainInventory::onFilterSelected) as Firestorm's tab click did. Sent when
 *                the renderer's tab changes and when its window opens; the renderer never selects the "+" or hidden
 *                tabs' tab
 *   "add_custom_tab" {id}  the "+" tab's button: FSInventoryCustomTabs::onAddClicked
 *   "show_hidden_tabs" {id}  the hidden tabs' tab button: FSInventoryCustomTabs::onShowHiddenClicked (its menu is a
 *                popup, port/cf_popup_mirror.h)
 *   "button" / "mouse" / "commit" / "edit"  port/cf_view_mirror.h, by XUI name
 *
 * Drop targets (port/cf_dnd_model.h): {kind: "view", channel: "inventory", id, panel, x, y}  the panel's folder view;
 * {..., id, name, x, y}  another view of the floater by its published name.
 *
 * Everything here runs on the library's thread.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#ifndef CF_INVENTORY_MODEL_H
#define CF_INVENTORY_MODEL_H

#include "llsd.h"

#include <string>

class LLFloater;
class LLView;

namespace cf
{
    namespace inventory
    {
        // client/cf_ui.cpp: registers the channel.
        void init();

        // Whether the renderer draws this floater (an inventory floater, while the renderer owns them): it then
        // draws muted and takes no mouse.
        bool rendererOwns(const LLFloater* floater);

        // CF-DEVIATION: the renderer owns which filter tab shows. Firestorm's code that picks a tab calls this with a
        // view of the inventory floater: publishes "event" {id, event, ...fields} (above) if the renderer draws it.
        void noteEvent(LLView* view, const std::string& event, const LLSD& fields = LLSD());
    }
}

#endif // CF_INVENTORY_MODEL_H
