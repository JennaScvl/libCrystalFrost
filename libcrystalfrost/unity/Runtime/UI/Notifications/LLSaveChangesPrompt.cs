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

        public static readonly Button[] Buttons =
        {
            new Button("Yes", "Save", OptionSave, true),
            new Button("No", "Don't Save", OptionDontSave, false),
            new Button("Cancel_yesnocancelbuttons", "Cancel", OptionCancel, false),
        };

        public static string NotificationName(bool script) => script ? "SaveScriptChanges" : "SaveChanges";

        public static string Message(bool script, string name) => script ? "Save changes to " + (name ?? "") + "?" : "Save Changes?";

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
