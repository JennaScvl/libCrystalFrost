// libcrystalfrost - the "save changes?" alerts Firestorm's preview floaters raise from canClose()
// (indra/newview/skins/default/xui/en/notifications.xml: SaveChanges, SaveScriptChanges (FIRE-32374), template
// yesnocancelbuttons), so the renderer can ask at once, the moment the close button is pressed, without waiting for
// the library. The answer goes back to Firestorm's own handleSaveChangesDialog by option index.
//
// This library is derived from the Firestorm viewer and is licensed under
// the GNU Lesser General Public License, version 2.1.

namespace CrystalFrost.Runtime.UI.Notifications
{
    public static class LLSaveChangesPrompt
    {
        public readonly struct Button
        {
            public readonly string Name;
            public readonly string Text;
            public readonly int Index;
            public readonly bool IsDefault;

            public Button(string name, string text, int index, bool isDefault)
            {
                Name = name;
                Text = text;
                Index = index;
                IsDefault = isDefault;
            }
        }

        public const int OptionSave = 0;
        public const int OptionDontSave = 1;
        public const int OptionCancel = 2;

        /// <summary>yesnocancelbuttons with SaveChanges' texts: yestext "Save", notext "Don't Save", canceltext "Cancel".</summary>
        public static readonly Button[] Buttons =
        {
            new Button("Yes", "Save", OptionSave, true),
            new Button("No", "Don't Save", OptionDontSave, false),
            new Button("Cancel_yesnocancelbuttons", "Cancel", OptionCancel, false),
        };

        /// <summary>The notification's name: LLScriptEdCore::canClose raises SaveScriptChanges, LLPreviewNotecard SaveChanges.</summary>
        public static string NotificationName(bool script) => script ? "SaveScriptChanges" : "SaveChanges";

        /// <summary>
        /// The message. SaveScriptChanges' [NAME] is the floater's title, and for an in-object script the object's name
        /// in brackets after it (LLScriptEdCore::canClose).
        /// </summary>
        public static string Message(bool script, string name) => script ? "Save changes to " + (name ?? "") + "?" : "Save Changes?";

        /// <summary>The option index of a button's name (LLNotification::getSelectedOption), Cancel when unknown.</summary>
        public static int OptionOf(string buttonName)
        {
            foreach (Button b in Buttons)
            {
                if (b.Name == buttonName)
                {
                    return b.Index;
                }
            }
            return OptionCancel;
        }
    }
}
