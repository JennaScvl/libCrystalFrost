// Part of libcrystalfrost.
// This library is derived from the Firestorm viewer and is licensed under the GNU Lesser General Public License,
// version 2.1 (see LICENSE in the package root).
using System;
using System.Collections.Generic;
using CrystalFrost.Runtime.Appearance;
using CrystalFrost.Runtime.Outfits;
using CrystalFrost.Runtime.Teleport;

namespace CrystalFrost.Runtime.AppearanceUI
{
    /// <summary>
    /// What the ported appearance panels need from the window that draws them (Unity, main thread). Everything returns
    /// at once; nothing here waits on the library. Unity owns the window, its tabs and its accordions: the panels ask
    /// the host to show a tab (Firestorm's selectTabByName in the panel's own logic) and read back what is shown.
    /// </summary>
    public interface IAppearanceHost
    {
        /// <summary>LLTabContainer::selectTabByName on a tab container of the window.</summary>
        void selectTab(string container, string panel);
        /// <summary>LLTabContainer::getCurrentPanel()->getName() (null: none).</summary>
        string currentTab(string container);
        /// <summary>LLAccordionCtrlTab::changeOpenClose / setDisplayChildren on a tab of the window.</summary>
        void setTabExpanded(string accordionTab, bool expanded);
        bool isTabExpanded(string accordionTab);
        /// <summary>A Firestorm notification (notifications.xml template, args); response(option, text): the pressed
        /// button's index (-1: closed) and the form's text field.</summary>
        void notify(string name, JsonValue args, Action<int, string> response);
        /// <summary>gAgentAvatarp->mBodySize.mV[VZ] (metres; 0 while unknown).</summary>
        float avatarBodySizeZ();
    }

    /// <summary>
    /// The colour and texture pickers the swatches and texture controls open (LLColorSwatchCtrl::showPicker,
    /// LLTextureCtrl::showPicker). Unity implements it with its own picker windows; the panels never wait on it: the
    /// commit / cancel callbacks run later, on the main thread.
    /// </summary>
    public interface IAppearancePickers
    {
        /// <summary>LLFloaterColorPicker for a swatch: rgba 0..1; live: LLColorSwatchCtrl's onColorChanged commits
        /// while the user drags; select: the final colour; cancel: the original is restored by the panel.</summary>
        void openColor(string owner, float[] rgba, Action<float[]> live, Action<float[]> select, Action cancel);
        /// <summary>LLFloaterTexturePicker for a texture control (the image, its default, no-texture allowed).</summary>
        void openTexture(string owner, LLUUID image, LLUUID defaultImage, bool allowNoTexture, Action<LLUUID> live,
            Action<LLUUID> select, Action cancel);
        /// <summary>closeFloaterColorPicker / closeDependentFloater for that owner.</summary>
        void close(string owner);
    }

    /// <summary>
    /// The "appearance" floater (LLFloaterSidePanelContainer floater_my_appearance.xml, main panel
    /// LLSidepanelAppearance) as Unity's window has it: the open requests from every entry point
    /// (LLFloaterSidePanelContainer::showPanel("appearance", key), LLSidepanelAppearance::editWearable, the outfit
    /// code's ShowEditOutfit / EditWearable / ShowDefaultSubpart) land here, on the main thread; the window samples
    /// <see cref="ShowSerial"/> and opens itself. The panels live as long as the session.
    /// </summary>
    public static class AppearanceFloater
    {
        private static LLSidepanelAppearance sPanel;
        private static bool sHooked;

        /// <summary>Bumped by every show request; the window raises itself when it changes.</summary>
        public static int ShowSerial { get; private set; }

        /// <summary>The floater's main panel (built on first use).</summary>
        public static LLSidepanelAppearance Panel
        {
            get
            {
                if (sPanel == null)
                {
                    sPanel = new LLSidepanelAppearance();
                    Hook();
                }
                return sPanel;
            }
        }

        public static bool Exists => sPanel != null;

        /// <summary>The window's host and pickers (set by Unity before the window is shown).</summary>
        public static IAppearanceHost Host { get; set; }
        public static IAppearancePickers Pickers { get; set; }

        /// <summary>Raised when a show request arrives (the window opens / comes to the front).</summary>
        public static event Action ShowRequested;

        private static void Hook()
        {
            if (sHooked)
            {
                return;
            }
            sHooked = true;
            // LLSidepanelAppearance::editWearable: LLFloaterSidePanelContainer::showPanel("appearance", LLSD());
            // panel->showWearableEditPanel(wearable, disable_camera_switch)
            OutfitService.EditWearable += (wearable, disable_camera_switch) =>
            {
                showPanel(null);
                Panel.showWearableEditPanel(wearable, disable_camera_switch);
            };
            // LLAgentWearables / LLAppearanceMgr: LLFloaterSidePanelContainer::showPanel("appearance", LLSD().with("type", "edit_outfit"))
            OutfitService.ShowEditOutfit += () => showPanel("edit_outfit");
            // LLAppearanceMgr::updateAppearanceFromCOF's wearable edit: panel->showDefaultSubpart()
            OutfitService.ShowDefaultSubpart += () => sPanel?.showDefaultSubpart();
        }

        /// <summary>
        /// LLFloaterSidePanelContainer::showPanel("appearance", key): LLFloaterReg::showInstance then the main panel's
        /// onOpen(key). type: null, "my_outfits", "now_wearing", "edit_outfit" or "edit_shape".
        /// </summary>
        public static void showPanel(string type)
        {
            ShowSerial++;
            ShowRequested?.Invoke();
            JsonValue key = JsonValue.Object();
            if (!string.IsNullOrEmpty(type))
            {
                key.Set("type", type);
            }
            Panel.onOpen(key);
        }

        /// <summary>LLFloaterSidePanelContainer::closeFloater for "appearance" (Firestorm's FS addition): the wearable
        /// editor's changes are kept (saveChanges) by hiding it, and the outfits panel shows next time.</summary>
        public static void onClose()
        {
            sPanel?.onFloaterClosed();
        }

        /// <summary>Logout / disconnect: the panels go (Firestorm destroys the floater with the session).</summary>
        public static void Reset()
        {
            sPanel?.dispose();
            sPanel = null;
        }

        // ---- strings (LLTrans) ---------------------------------------------------------------------------------------

        /// <summary>LLTrans::getString (strings.xml), the key itself when missing.</summary>
        public static string Trans(string key) => TeleportStrings.Trans(key);

        /// <summary>LLStringUtil::format with [KEY] args.</summary>
        public static string Format(string text, params string[] kv)
        {
            JsonValue args = JsonValue.Object();
            for (int i = 0; i + 1 < kv.Length; i += 2)
            {
                args.Set(kv[i], kv[i + 1]);
            }
            return TeleportStrings.Format(text, args);
        }

        internal static JsonValue Args(params string[] kv)
        {
            JsonValue args = JsonValue.Object();
            for (int i = 0; i + 1 < kv.Length; i += 2)
            {
                args.Set(kv[i], kv[i + 1]);
            }
            return args;
        }

        /// <summary>The outfit code's notifications (OutfitService.Notify) in the window's notification windows: the
        /// user answers them (no auto-yes).</summary>
        public static void ShowOutfitNotification(OutfitNotification n)
        {
            IAppearanceHost host = Host;
            if (host == null)
            {
                return;
            }
            JsonValue args = JsonValue.Object();
            if (n.Args != null)
            {
                foreach (KeyValuePair<string, string> kv in n.Args)
                {
                    args.Set(kv.Key, kv.Value);
                }
            }
            host.notify(n.Name, args, (option, text) =>
            {
                if (n.WantsResponse)
                {
                    n.Respond(option);
                }
            });
        }
    }
}
