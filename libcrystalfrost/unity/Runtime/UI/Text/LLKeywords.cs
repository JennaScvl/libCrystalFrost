// Part of libcrystalfrost; licensed under the GNU Lesser General Public License, version 2.1.
// Port of llui's llkeywords.{h,cpp} (LLKeywordToken, LLKeywords): the script editor's keyword table, built from the
// syntax LLSD (LLSyntaxDefCache's keywords_lsl_*.xml / keywords_lua_*.xml) and the colour table, and the syntax
// colouring tokenizer (collectSegmentOps / findSegments). The renderer's code editor runs it on Unity's main thread.
//
// CF-DEVIATION(script-editor): llui works on LLWString (UTF-32); this works on .NET strings (UTF-16). A character
// outside the BMP (a surrogate pair) is two non-word, non-space units here, which tokenizes the same way (llui's
// iswalnum / iswspace are false for it too). iswalnum / iswspace are char.IsLetterOrDigit / char.IsWhiteSpace.
//
// CF-DEVIATION(script-editor): besides the verbatim whole-text collectSegmentOps, tokenizeLine tokenizes one line from
// the state the previous line left (an open multi-line token: block comment, string, Lua long bracket), so an editor
// re-tokenizes only from an edited line until the states converge. It follows collectSegmentOps' rules exactly and
// yields the runs findSegments' insertSegments makes (a token split at each '\n', empty pieces dropped).

using System;
using System.Collections.Generic;
using System.Globalization;
using System.Text;
using System.Xml;
using CrystalFrost.Runtime.Manip;

namespace CrystalFrost.Runtime.UI.Text
{
    /// <summary>
    /// A minimal LLUIColorTable (lluicolortable.h): named colours. <see cref="getColor"/> returns a live reference
    /// (LLUIColor), so a colour changed in the table reaches every token holding it (FIRE-34900), as in llui.
    /// </summary>
    public sealed class LLUIColorTable
    {
        private readonly Dictionary<string, LLColor4> _colors = new Dictionary<string, LLColor4>(StringComparer.Ordinal);

        /// <summary>Bumped by every change: <see cref="LLUIColor"/> re-reads its value when it moved.</summary>
        public int Version { get; private set; }

        /// <summary>LLColor4::magenta: getColor's default for a name the table doesn't have.</summary>
        public static readonly LLColor4 Magenta = new LLColor4(1f, 0f, 1f, 1f);

        public void setColor(string name, LLColor4 color)
        {
            _colors[name] = color;
            Version++;
        }

        /// <summary>Sets many colours at once (the library's colour message: name -> RGBA 0..1).</summary>
        public void setColors(IEnumerable<KeyValuePair<string, LLColor4>> colors)
        {
            foreach (KeyValuePair<string, LLColor4> kv in colors)
            {
                _colors[kv.Key] = kv.Value;
            }
            Version++;
        }

        public bool isColor(string name) => _colors.ContainsKey(name);

        /// <summary>LLUIColorTable::getColor(name, default_color = LLColor4::magenta).</summary>
        public LLUIColor getColor(string name) => new LLUIColor(this, name, Magenta);

        public LLUIColor getColor(string name, LLColor4 defaultColor) => new LLUIColor(this, name, defaultColor);

        internal LLColor4 Lookup(string name, LLColor4 fallback) => _colors.TryGetValue(name, out LLColor4 c) ? c : fallback;
    }

    /// <summary>lluicolor.h LLUIColor: a colour that follows its colour table entry, or a fixed colour.</summary>
    public sealed class LLUIColor
    {
        private readonly LLUIColorTable _table;
        private readonly string _name;
        private readonly LLColor4 _fallback;
        private LLColor4 _value;
        private int _version = int.MinValue;

        public LLUIColor(LLColor4 color)
        {
            _value = color;
            _fallback = color;
        }

        internal LLUIColor(LLUIColorTable table, string name, LLColor4 fallback)
        {
            _table = table;
            _name = name;
            _fallback = fallback;
            _value = fallback;
        }

        /// <summary>The colour table's name of the colour (null: a fixed colour).</summary>
        public string Name => _name;

        public LLColor4 get()
        {
            if (_table != null && _version != _table.Version)
            {
                _version = _table.Version;
                _value = _table.Lookup(_name, _fallback);
            }
            return _value;
        }
    }

    /// <summary>llkeywords.h LLKeywordToken.</summary>
    public sealed class LLKeywordToken
    {
        /// <summary>
        /// Types of tokens/delimters being parsed. All are terminated if an EOF is encountered.
        /// - TT_WORD are keywords in the normal sense, i.e. constants, events, etc.
        /// - TT_LINE are for entire lines (currently only flow control labels use this).
        /// - TT_ONE_SIDED_DELIMITER are for open-ended delimiters which are terminated by EOL.
        /// - TT_TWO_SIDED_DELIMITER are for delimiters that end with a different delimiter than they open with.
        /// - TT_DOUBLE_QUOTATION_MARKS are for delimiting areas using the same delimiter to open and close.
        /// - TT_LONG_BRACKET are for Lua tokens that use brackets with counted equals signs.
        /// </summary>
        public enum ETokenType
        {
            TT_UNKNOWN,
            TT_WORD,
            TT_LINE,
            TT_TWO_SIDED_DELIMITER,
            TT_ONE_SIDED_DELIMITER,
            TT_DOUBLE_QUOTATION_MARKS,
            TT_LONG_BRACKET,                    // Lua long brackets: --[=*[ or [=*[
            // Following constants are more specific versions of the preceding ones
            TT_CONSTANT,                        // WORD
            TT_CONTROL,                         // WORD
            TT_EVENT,                           // WORD
            TT_FUNCTION,                        // WORD
            TT_LABEL,                           // LINE
            TT_SECTION,                         // WORD
            TT_TYPE                             // WORD
        }

        private readonly ETokenType mType;
        private readonly string mToken;
        private readonly LLUIColor mColor;
        private readonly string mToolTip;
        private readonly string mDelimiter;

        public LLKeywordToken(ETokenType type, LLUIColor color, string token, string tool_tip, string delimiter)
        {
            mType = type;
            mToken = token ?? "";
            mColor = color;
            mToolTip = tool_tip ?? "";
            mDelimiter = delimiter ?? "";     // right delimiter
        }

        public int getLengthHead() => mToken.Length;
        public int getLengthTail() => mDelimiter.Length;

        /// <summary>isHead: the token starts at s[pos] (memcmp over the token; never past <paramref name="end"/>).</summary>
        public bool isHead(string s, int pos, int end)
        {
            int n = mToken.Length;
            return pos + n <= end && string.CompareOrdinal(s, pos, mToken, 0, n) == 0;
        }

        /// <summary>isTail: the right delimiter starts at s[pos].</summary>
        public bool isTail(string s, int pos, int end)
        {
            int n = mDelimiter.Length;
            return pos + n <= end && string.CompareOrdinal(s, pos, mDelimiter, 0, n) == 0;
        }

        public string getToken() => mToken;
        public LLUIColor getColor() => mColor;
        public ETokenType getType() => mType;
        public string getToolTip() => mToolTip;
        public string getDelimiter() => mDelimiter;
    }

    /// <summary>A coloured run: [Start, Start + Length) of the text (or of the line, for tokenizeLine), its token.</summary>
    public struct LLKeywordSegment
    {
        public int Start;
        public int Length;
        public LLKeywordToken Token;

        public LLKeywordSegment(int start, int length, LLKeywordToken token)
        {
            Start = start;
            Length = length;
            Token = token;
        }

        public LLKeywordToken.ETokenType Type => Token.getType();
        public LLColor4 Color => Token.getColor().get();
        public int End => Start + Length;
    }

    /// <summary>
    /// What a line leaves open for the next: a multi-line token (two-sided delimiter, quoted string, Lua long bracket
    /// with its level), or nothing. Equal states mean the following lines tokenize the same.
    /// </summary>
    public struct LLKeywordLineState : IEquatable<LLKeywordLineState>
    {
        public LLKeywordToken Open;
        public int Level;

        public static readonly LLKeywordLineState None = default;

        public bool IsOpen => Open != null;

        public bool Equals(LLKeywordLineState other) => ReferenceEquals(Open, other.Open) && Level == other.Level;
        public override bool Equals(object obj) => obj is LLKeywordLineState s && Equals(s);
        public override int GetHashCode() => (Open != null ? Open.GetHashCode() : 0) * 31 + Level;
        public static bool operator ==(LLKeywordLineState a, LLKeywordLineState b) => a.Equals(b);
        public static bool operator !=(LLKeywordLineState a, LLKeywordLineState b) => !a.Equals(b);
    }

    /// <summary>llkeywords.h LLKeywords.</summary>
    public sealed class LLKeywords
    {
        public struct SegmentOp
        {
            public enum EOpType
            {
                OP_LINE_BREAK,
                OP_TOKEN
            }

            public EOpType type;
            public int start;
            public int end;
            public LLKeywordToken token;

            public SegmentOp(EOpType type, int start, int end, LLKeywordToken token)
            {
                this.type = type;
                this.start = start;
                this.end = end;
                this.token = token;
            }
        }

        private readonly LLUIColorTable mColors;
        private bool mLoaded;
        private object mSyntax;
        private bool mLuauLanguage;

        // mWordTokenMap: std::map<WStringMapIndex, LLKeywordToken*>. The ordinal-sorted map keeps std::map's iteration
        // order (keywordsBegin/End); the hash index looks words up in place in the text, without a substring
        // (WStringMapIndex's purpose).
        private readonly SortedDictionary<string, LLKeywordToken> mWordTokenMap = new SortedDictionary<string, LLKeywordToken>(StringComparer.Ordinal);
        private readonly Dictionary<int, List<LLKeywordToken>> mWordIndex = new Dictionary<int, List<LLKeywordToken>>();

        // std::deque with push_front: the latest added is first
        private readonly LinkedList<LLKeywordToken> mLineTokenList = new LinkedList<LLKeywordToken>();
        private readonly LinkedList<LLKeywordToken> mDelimiterTokenList = new LinkedList<LLKeywordToken>();
        private readonly Dictionary<char, List<LLKeywordToken>> mLineTokenByFirstChar = new Dictionary<char, List<LLKeywordToken>>();
        private readonly Dictionary<char, List<LLKeywordToken>> mDelimiterTokenByFirstChar = new Dictionary<char, List<LLKeywordToken>>();

        private readonly Dictionary<string, string> mAttributes = new Dictionary<string, string>(StringComparer.Ordinal);

        /// <summary>Counts every change of the token set (an editor re-tokenizes everything when it moves).</summary>
        public int Generation { get; private set; }

        public LLKeywords(LLUIColorTable colors)
        {
            mColors = colors ?? new LLUIColorTable();
        }

        public LLUIColorTable Colors => mColors;
        public bool LuauLanguage => mLuauLanguage;

        public void clearLoaded() { mLoaded = false; }
        public bool isLoaded() => mLoaded;

        /// <summary>Not llui: forgets every token (llui makes a new LLKeywords instead).</summary>
        public void clearTokens()
        {
            mWordTokenMap.Clear();
            mWordIndex.Clear();
            mLineTokenList.Clear();
            mDelimiterTokenList.Clear();
            mLineTokenByFirstChar.Clear();
            mDelimiterTokenByFirstChar.Clear();
            Generation++;
        }

        // Add the token as described
        public void addToken(LLKeywordToken.ETokenType type, string key_in, LLUIColor color, string tool_tip_in = "", string delimiter_in = "")
        {
            string tip_text = tool_tip_in ?? "";
            tip_text = tip_text.Replace("\\n", "\n");
            tip_text = tip_text.Replace("\t", " ");
            if (tip_text.Length == 0)
            {
                tip_text = "[no info]";
            }
            string tool_tip = tip_text;

            string key = key_in ?? "";
            string delimiter = delimiter_in ?? "";
            switch (type)
            {
                case LLKeywordToken.ETokenType.TT_CONSTANT:
                case LLKeywordToken.ETokenType.TT_CONTROL:
                case LLKeywordToken.ETokenType.TT_EVENT:
                case LLKeywordToken.ETokenType.TT_FUNCTION:
                case LLKeywordToken.ETokenType.TT_LABEL:
                case LLKeywordToken.ETokenType.TT_SECTION:
                case LLKeywordToken.ETokenType.TT_TYPE:
                case LLKeywordToken.ETokenType.TT_WORD:
                {
                    var token = new LLKeywordToken(type, color, key, tool_tip, "");
                    if (mWordTokenMap.TryGetValue(key, out LLKeywordToken old))
                    {
                        RemoveWordIndex(old);
                    }
                    mWordTokenMap[key] = token;
                    AddWordIndex(token);
                    break;
                }

                case LLKeywordToken.ETokenType.TT_LINE:
                {
                    var token = new LLKeywordToken(type, color, key, tool_tip, "");
                    mLineTokenList.AddFirst(token);
                    if (key.Length > 0)
                    {
                        PushFront(mLineTokenByFirstChar, key[0], token);
                    }
                    break;
                }

                case LLKeywordToken.ETokenType.TT_TWO_SIDED_DELIMITER:
                case LLKeywordToken.ETokenType.TT_DOUBLE_QUOTATION_MARKS:
                case LLKeywordToken.ETokenType.TT_ONE_SIDED_DELIMITER:
                case LLKeywordToken.ETokenType.TT_LONG_BRACKET:
                {
                    var token = new LLKeywordToken(type, color, key, tool_tip, delimiter);
                    mDelimiterTokenList.AddFirst(token);
                    if (key.Length > 0)
                    {
                        PushFront(mDelimiterTokenByFirstChar, key[0], token);
                    }
                    break;
                }

                default:
                    // llassert(0);
                    break;
            }
            Generation++;
        }

        private static void PushFront(Dictionary<char, List<LLKeywordToken>> map, char c, LLKeywordToken token)
        {
            if (!map.TryGetValue(c, out List<LLKeywordToken> list))
            {
                list = new List<LLKeywordToken>();
                map[c] = list;
            }
            list.Insert(0, token);
        }

        private static int Hash(string s, int start, int length)
        {
            unchecked
            {
                int h = (int)2166136261;
                for (int i = 0; i < length; i++)
                {
                    h = (h ^ s[start + i]) * 16777619;
                }
                return h;
            }
        }

        private void AddWordIndex(LLKeywordToken token)
        {
            string k = token.getToken();
            int h = Hash(k, 0, k.Length);
            if (!mWordIndex.TryGetValue(h, out List<LLKeywordToken> list))
            {
                list = new List<LLKeywordToken>(1);
                mWordIndex[h] = list;
            }
            list.Add(token);
        }

        private void RemoveWordIndex(LLKeywordToken token)
        {
            string k = token.getToken();
            if (mWordIndex.TryGetValue(Hash(k, 0, k.Length), out List<LLKeywordToken> list))
            {
                list.Remove(token);
            }
        }

        /// <summary>mWordTokenMap.find(WStringMapIndex(start, length)): the word token spelled by text[start..start+length).</summary>
        public LLKeywordToken findWord(string text, int start, int length)
        {
            if (length <= 0 || !mWordIndex.TryGetValue(Hash(text, start, length), out List<LLKeywordToken> list))
            {
                return null;
            }
            for (int i = 0; i < list.Count; i++)
            {
                string k = list[i].getToken();
                if (k.Length == length && string.CompareOrdinal(text, start, k, 0, length) == 0)
                {
                    return list[i];
                }
            }
            return null;
        }

        public LLKeywordToken findWord(string word) => word == null ? null : findWord(word, 0, word.Length);

        /// <summary>keywordsBegin() .. keywordsEnd(): the word tokens in std::map order (ordinal by name).</summary>
        public IEnumerable<KeyValuePair<string, LLKeywordToken>> words => mWordTokenMap;

        public int wordCount => mWordTokenMap.Count;

        private static string getArguments(object arguments)
        {
            var argString = new StringBuilder();

            if (arguments is List<object> array)
            {
                int argsCount = array.Count;
                foreach (object a in array)
                {
                    if (a is SortedDictionary<string, object> args)
                    {
                        foreach (KeyValuePair<string, object> argsIt in args)
                        {
                            argString.Append(AsString(Get(argsIt.Value, "type"))).Append(' ').Append(argsIt.Key);
                            if (argsCount-- > 1)
                            {
                                argString.Append(", ");
                            }
                        }
                    }
                    // else: LL_WARNS "Argument array contains a non-map element!"
                }
            }
            // else if (!arguments.isUndefined()): LL_WARNS "Not an array! Invalid arguments LLSD passed to function."
            return argString.ToString();
        }

        private string getAttribute(string key) => mAttributes.TryGetValue(key, out string v) ? v : "";

        public LLUIColor getColorGroup(string key_in)
        {
            string color_group = "ScriptText";
            if (key_in == "functions")
            {
                color_group = "SyntaxLslFunction";
            }
            else if (key_in == "controls")
            {
                color_group = "SyntaxLslControlFlow";
            }
            else if (key_in == "events")
            {
                color_group = "SyntaxLslEvent";
            }
            else if (key_in == "types")
            {
                color_group = "SyntaxLslDataType";
            }
            else if (key_in == "misc-flow-label")
            {
                color_group = "SyntaxLslControlFlow";
            }
            else if (key_in == "deprecated")
            {
                color_group = "SyntaxLslDeprecated";
            }
            else if (key_in == "god-mode")
            {
                color_group = "SyntaxLslGodMode";
            }
            // <FS:Ansariel> Split constant types up
            else if (key_in == "constants-integer")
            {
                color_group = "SyntaxLslIntegerConstant";
            }
            else if (key_in == "constants-float")
            {
                color_group = "SyntaxLslFloatConstant";
            }
            else if (key_in == "constants-string"
                     || key_in == "constants-key")
            {
                color_group = "SyntaxLslStringConstant";
            }
            else if (key_in == "constants-rotation"
                     || key_in == "constants-vector")
            {
                color_group = "SyntaxLslCompoundConstant";
            }
            // </FS:Ansariel>
            else if (key_in == "constants"
                     || string.CompareOrdinal(key_in, 0, "constants-", 0, 10) == 0)
            {
                color_group = "SyntaxLslConstant";
            }
            // else: LL_WARNS "Color key '...' not recognized."

            return mColors.getColor(color_group);
        }

        /// <summary>
        /// LLKeywords::initialize(LLSD SyntaxXML, bool luau_language). The LLSD as the tree <see cref="LLSDJson.Parse"/>
        /// makes (maps: SortedDictionary&lt;string, object&gt; in std::map order; arrays: List&lt;object&gt;; scalars:
        /// string / bool / <see cref="LLSDJson.Number"/> / null).
        /// </summary>
        public void initialize(object SyntaxXML, bool luau_language = false)
        {
            mSyntax = SyntaxXML;
            mLuauLanguage = luau_language;
            mLoaded = true;
        }

        /// <summary>Not llui: initialize from the syntax LLSD as JSON text (see <see cref="LLSDJson"/>).</summary>
        public void initializeFromJson(string syntaxJson, bool luau_language = false)
        {
            initialize(LLSDJson.Parse(syntaxJson), luau_language);
        }

        public void processTokens()
        {
            if (!mLoaded)
            {
                return;
            }

            // Add 'standard' stuff: Quotes, Comments, Strings, Labels, etc. before processing the LLSD
            string delimiter = "";
            addToken(LLKeywordToken.ETokenType.TT_DOUBLE_QUOTATION_MARKS, "\"", mColors.getColor("SyntaxLslStringLiteral"), "String literal", "\"");

            if (mLuauLanguage)
            {
                addToken(LLKeywordToken.ETokenType.TT_DOUBLE_QUOTATION_MARKS, "\'", mColors.getColor("SyntaxLslStringLiteral"), "String literal", "\'");
                // TODO: Might be nice to add a special case for this so we can still highlight expressions in `{}`s
                addToken(LLKeywordToken.ETokenType.TT_DOUBLE_QUOTATION_MARKS, "`", mColors.getColor("SyntaxLslStringLiteral"), "String literal", "`");
                // Add Lua-style comments
                addToken(LLKeywordToken.ETokenType.TT_ONE_SIDED_DELIMITER, "--", mColors.getColor("SyntaxLslComment"), "Comment (Lua-style single-line)\nNon-functional commentary or disabled code", delimiter);
                // Add Lua multi-line comments (long brackets)
                addToken(LLKeywordToken.ETokenType.TT_LONG_BRACKET, "--[", mColors.getColor("SyntaxLslComment"), "Comment (Lua-style multi-line)\nNon-functional commentary or disabled code", delimiter);
                // Add Lua multi-line strings (long brackets)
                addToken(LLKeywordToken.ETokenType.TT_LONG_BRACKET, "[", mColors.getColor("SyntaxLslStringLiteral"), "String literal (Lua-style multi-line)", delimiter);
            }
            else
            {
                addToken(LLKeywordToken.ETokenType.TT_LABEL, "@", getColorGroup("misc-flow-label"), "Label\nTarget for jump statement", delimiter);
                // Add LSL-style comments
                addToken(LLKeywordToken.ETokenType.TT_ONE_SIDED_DELIMITER, "//", mColors.getColor("SyntaxLslComment"), "Comment (single-line)\nNon-functional commentary or disabled code", delimiter);
                addToken(LLKeywordToken.ETokenType.TT_TWO_SIDED_DELIMITER, "/*", mColors.getColor("SyntaxLslComment"), "Comment (multi-line)\nNon-functional commentary or disabled code", "*/");
            }

            if (mSyntax is SortedDictionary<string, object> syntax)
            {
                foreach (KeyValuePair<string, object> itr in syntax)
                {
                    if (itr.Key == "llsd-lsl-syntax-version")
                    {
                        // Skip over version key.
                    }
                    else
                    {
                        if (itr.Value is SortedDictionary<string, object>)
                        {
                            processTokensGroup(itr.Value, itr.Key);
                        }
                        // else: LL_WARNS "Map for <key> entries is missing! Ignoring."
                    }
                }
            }

            // LL_INFOS "Finished processing tokens."
        }

        private void processTokensGroup(object tokens, string group)
        {
            LLUIColor color = null;
            LLUIColor color_group;
            LLUIColor color_deprecated = getColorGroup("deprecated");
            LLUIColor color_god_mode = getColorGroup("god-mode");

            LLKeywordToken.ETokenType token_type = LLKeywordToken.ETokenType.TT_UNKNOWN;
            // If a new token type is added here, it must also be added to the 'addToken' method
            if (group == "constants")
            {
                token_type = LLKeywordToken.ETokenType.TT_CONSTANT;
            }
            else if (group == "controls")
            {
                token_type = LLKeywordToken.ETokenType.TT_CONTROL;
            }
            else if (group == "events")
            {
                token_type = LLKeywordToken.ETokenType.TT_EVENT;
            }
            else if (group == "functions")
            {
                token_type = LLKeywordToken.ETokenType.TT_FUNCTION;
            }
            else if (group == "label")
            {
                token_type = LLKeywordToken.ETokenType.TT_LABEL;
            }
            else if (group == "types")
            {
                token_type = LLKeywordToken.ETokenType.TT_TYPE;
            }

            color_group = getColorGroup(group);

            if (tokens is SortedDictionary<string, object> map)
            {
                foreach (KeyValuePair<string, object> outer_itr in map)
                {
                    if (outer_itr.Value is SortedDictionary<string, object> inner)
                    {
                        mAttributes.Clear();
                        object arguments = null;
                        foreach (KeyValuePair<string, object> inner_itr in inner)
                        {
                            if (inner_itr.Key == "arguments")
                            {
                                if (inner_itr.Value is List<object>)
                                {
                                    arguments = inner_itr.Value;
                                }
                            }
                            else if (!(inner_itr.Value is SortedDictionary<string, object>) && !(inner_itr.Value is List<object>))
                            {
                                mAttributes[inner_itr.Key] = AsString(inner_itr.Value);
                            }
                            // else: LL_WARNS "Not a valid attribute: ..."
                        }

                        string tooltip = "";
                        switch (token_type)
                        {
                            case LLKeywordToken.ETokenType.TT_CONSTANT:
                                if (getAttribute("type").Length > 0)
                                {
                                    color_group = getColorGroup(group + "-" + getAttribute("type"));
                                }
                                else
                                {
                                    color_group = getColorGroup(group);
                                }
                                tooltip = "Type: " + getAttribute("type") + ", Value: " + getAttribute("value");
                                break;
                            case LLKeywordToken.ETokenType.TT_EVENT:
                                tooltip = outer_itr.Key + "(" + getArguments(arguments) + ")";
                                break;
                            case LLKeywordToken.ETokenType.TT_FUNCTION:
                                tooltip = getAttribute("return") + " " + outer_itr.Key + "(" + getArguments(arguments) + ");";
                                // <FS:TJ> Fix crash in OpenSim when editing scripts
                                if (getAttribute("energy").Length == 0 || StoD(getAttribute("energy")) >= 0)
                                {
                                    tooltip += "\nEnergy: ";
                                    tooltip += getAttribute("energy").Length == 0 ? "0.0" : getAttribute("energy");
                                }
                                if (getAttribute("sleep").Length > 0)
                                {
                                    tooltip += ", Sleep: " + getAttribute("sleep");
                                }
                                break;
                            default:
                                break;
                        }

                        if (getAttribute("tooltip").Length > 0)
                        {
                            if (tooltip.Length > 0)
                            {
                                tooltip += "\n";
                            }
                            tooltip += getAttribute("tooltip");
                        }

                        color = getAttribute("deprecated") == "true" ? color_deprecated : color_group;

                        if (getAttribute("god-mode") == "true")
                        {
                            color = color_god_mode;
                        }

                        addToken(token_type, outer_itr.Key, color, tooltip);
                    }
                }
            }
            else if (tokens is List<object> list)  // Currently nothing should need this, but it's here for completeness
            {
                for (int count = 0; count < list.Count; ++count)
                {
                    addToken(token_type, AsString(list[count]), color, "");
                }
            }
            // else: LL_WARNS "Invalid map/array passed"
        }

        // std::stod: the leading number; throws (here: 0, which keeps the energy line) when there is none
        private static double StoD(string s)
        {
            int i = 0;
            while (i < s.Length && char.IsWhiteSpace(s[i])) i++;
            int start = i;
            while (i < s.Length && ("+-.eE".IndexOf(s[i]) >= 0 || char.IsDigit(s[i]))) i++;
            double.TryParse(s.Substring(start, i - start), NumberStyles.Float, CultureInfo.InvariantCulture, out double v);
            return v;
        }

        private static object Get(object map, string key)
            => map is SortedDictionary<string, object> m && m.TryGetValue(key, out object v) ? v : null;

        /// <summary>LLSD::asString for a scalar of the JSON tree.</summary>
        internal static string AsString(object v)
        {
            switch (v)
            {
                case null: return "";
                case string s: return s;
                case bool b: return b ? "true" : "";     // ImplBoolean::asString: false is ""
                case LLSDJson.Number n: return n.AsString();
                case double d: return LLSDJson.FormatReal(d);
                default: return "";
            }
        }

        private const int AVERAGE_SEGMENT_LENGTH = 8;

        private static bool IsAlnum(char c) => char.IsLetterOrDigit(c);
        private static bool IsSpace(char c) => char.IsWhiteSpace(c);

        /// <summary>
        /// LLKeywords::collectSegmentOps, verbatim: walks the whole text and lists line breaks and coloured spans.
        /// The renderer's editor uses <see cref="tokenizeLine"/>; this is the reference it is checked against.
        /// </summary>
        public void collectSegmentOps(List<SegmentOp> ops, string wtext, bool disable_syntax_highlighting)
        {
            ops.Clear();

            if (string.IsNullOrEmpty(wtext))
            {
                return;
            }
            // Heuristic to reduce reallocation churn on large scripts.
            if (ops.Capacity < wtext.Length / AVERAGE_SEGMENT_LENGTH)
            {
                ops.Capacity = wtext.Length / AVERAGE_SEGMENT_LENGTH;
            }

            int len = wtext.Length;
            int cur = 0;
            // *cur: the character, '\0' past the end (the C string's terminator)
            char At(int p) => p < len ? wtext[p] : '\0';

            while (At(cur) != '\0')
            {
                if (At(cur) == '\n' || cur == 0)
                {
                    if (At(cur) == '\n')
                    {
                        ops.Add(new SegmentOp(SegmentOp.EOpType.OP_LINE_BREAK, cur, 0, null));
                        cur++;
                        if (At(cur) == '\0' || At(cur) == '\n')
                        {
                            continue;
                        }
                    }

                    // Skip white space
                    while (At(cur) != '\0' && IsSpace(At(cur)) && (At(cur) != '\n'))
                    {
                        cur++;
                    }
                    if (At(cur) == '\0' || At(cur) == '\n')
                    {
                        continue;
                    }

                    // cur is now at the first non-whitespace character of a new line

                    // Line start tokens
                    {
                        bool line_done = false;
                        if (mLineTokenByFirstChar.TryGetValue(At(cur), out List<LLKeywordToken> line_tokens))
                        {
                            foreach (LLKeywordToken cur_token in line_tokens)
                            {
                                if (cur_token.isHead(wtext, cur, len))
                                {
                                    int seg_start = cur;
                                    while (At(cur) != '\0' && At(cur) != '\n')
                                    {
                                        // skip the rest of the line
                                        cur++;
                                    }
                                    int seg_end = cur;

                                    ops.Add(new SegmentOp(SegmentOp.EOpType.OP_TOKEN, seg_start, seg_end, cur_token));
                                    line_done = true; // to break out of second loop.
                                    break;
                                }
                            }
                        }

                        if (line_done)
                        {
                            continue;
                        }
                    }
                }

                // Skip white space
                while (At(cur) != '\0' && IsSpace(At(cur)) && (At(cur) != '\n'))
                {
                    cur++;
                }

                // Check if syntax highlighting is disabled
                if (disable_syntax_highlighting)
                {
                    while (At(cur) != '\0' && At(cur) != '\n')
                    {
                        ++cur;
                    }
                    continue; // skip processing any further syntax highlighting
                }

                while (At(cur) != '\0' && At(cur) != '\n')
                {
                    // Check against delimiters
                    {
                        int seg_start = 0;
                        LLKeywordToken cur_delimiter = null;
                        if (mDelimiterTokenByFirstChar.TryGetValue(At(cur), out List<LLKeywordToken> delimiters))
                        {
                            foreach (LLKeywordToken delimiter in delimiters)
                            {
                                if (delimiter.isHead(wtext, cur, len))
                                {
                                    cur_delimiter = delimiter;
                                    break;
                                }
                            }
                        }

                        if (cur_delimiter != null)
                        {
                            int between_delimiters = 0;
                            int seg_end = 0;

                            seg_start = cur;

                            LLKeywordToken.ETokenType type = cur_delimiter.getType();

                            // Handle Lua long brackets specially - need to verify full pattern
                            if (type == LLKeywordToken.ETokenType.TT_LONG_BRACKET)
                            {
                                int p = cur + cur_delimiter.getLengthHead();  // after --[ or [

                                // Count equals signs
                                int level = 0;
                                while (At(p) == '=')
                                {
                                    level++;
                                    p++;
                                }

                                // Must have second [
                                if (At(p) == '[')
                                {
                                    p++;  // skip the second [

                                    // Build the closing pattern: ] + level equals + ]
                                    // Search for it in the remaining text
                                    while (At(p) != '\0')
                                    {
                                        if (At(p) == ']')
                                        {
                                            // Check if this is our closing bracket
                                            int close_check = p + 1;
                                            int close_equals = 0;
                                            while (At(close_check) == '=')
                                            {
                                                close_equals++;
                                                close_check++;
                                            }
                                            if (close_equals == level && At(close_check) == ']')
                                            {
                                                // Found the matching close
                                                seg_end = close_check + 1;
                                                cur = close_check + 1;
                                                ops.Add(new SegmentOp(SegmentOp.EOpType.OP_TOKEN, seg_start, seg_end, cur_delimiter));
                                                break;
                                            }
                                        }
                                        p++;
                                    }

                                    if (At(p) == '\0')
                                    {
                                        // No closing found, highlight to end of file
                                        seg_end = len;
                                        cur = seg_end;
                                        ops.Add(new SegmentOp(SegmentOp.EOpType.OP_TOKEN, seg_start, seg_end, cur_delimiter));
                                    }
                                    continue;
                                }
                                else
                                {
                                    // Not a valid long bracket (e.g., --[abc), skip this delimiter
                                    cur_delimiter = null;
                                }
                            }

                            if (cur_delimiter == null)
                            {
                                // Long bracket validation failed, continue to next character
                                cur++;
                                continue;
                            }

                            cur += cur_delimiter.getLengthHead();

                            if (type == LLKeywordToken.ETokenType.TT_TWO_SIDED_DELIMITER || type == LLKeywordToken.ETokenType.TT_DOUBLE_QUOTATION_MARKS)
                            {
                                while (At(cur) != '\0' && !cur_delimiter.isTail(wtext, cur, len))
                                {
                                    // Check for an escape sequence.
                                    if (type == LLKeywordToken.ETokenType.TT_DOUBLE_QUOTATION_MARKS && At(cur) == '\\')
                                    {
                                        // Count the number of backslashes.
                                        int num_backslashes = 0;
                                        while (At(cur) == '\\')
                                        {
                                            num_backslashes++;
                                            between_delimiters++;
                                            cur++;
                                        }
                                        // If the next character is the end delimiter?
                                        if (cur_delimiter.isTail(wtext, cur, len))
                                        {
                                            // If there was an odd number of backslashes, then this delimiter
                                            // does not end the sequence.
                                            if (num_backslashes % 2 == 1)
                                            {
                                                between_delimiters++;
                                                cur++;
                                            }
                                            else
                                            {
                                                // This is an end delimiter.
                                                break;
                                            }
                                        }
                                    }
                                    else
                                    {
                                        between_delimiters++;
                                        cur++;
                                    }
                                }

                                if (At(cur) != '\0')
                                {
                                    cur += cur_delimiter.getLengthTail();
                                    seg_end = seg_start + between_delimiters + cur_delimiter.getLengthHead() + cur_delimiter.getLengthTail();
                                }
                                else
                                {
                                    // eof
                                    seg_end = seg_start + between_delimiters + cur_delimiter.getLengthHead();
                                }
                            }
                            else
                            {
                                // llassert( cur_delimiter->getType() == LLKeywordToken::TT_ONE_SIDED_DELIMITER );
                                // Left side is the delimiter.  Right side is eol or eof.
                                while (At(cur) != '\0' && ('\n' != At(cur)))
                                {
                                    between_delimiters++;
                                    cur++;
                                }
                                seg_end = seg_start + between_delimiters + cur_delimiter.getLengthHead();
                            }

                            ops.Add(new SegmentOp(SegmentOp.EOpType.OP_TOKEN, seg_start, seg_end, cur_delimiter));
                            // Note: we don't increment cur, since the end of one delimited seg may be immediately
                            // followed by the start of another one.
                            continue;
                        }
                    }

                    // check against words
                    char prev = cur > 0 ? wtext[cur - 1] : '\0';
                    // NaCl - LSL Preprocessor
                    if (!IsAlnum(prev) && prev != '_' && prev != '.' && prev != '#')
                    {
                        int word_start = cur;
                        int namespace_dots = 0;
                        int last_dot = -1;

                        // Find the full extent of the word, potentially including namespace dots
                        // NaCl - LSL Preprocessor
                        while (At(cur) != '\0' && (IsAlnum(At(cur)) || At(cur) == '_' || At(cur) == '#' || (mLuauLanguage && At(cur) == '.' && IsAlnum(At(cur + 1)))))
                        {
                            if (mLuauLanguage && At(cur) == '.')
                            {
                                namespace_dots++;
                                last_dot = cur;
                            }
                            cur++;
                        }

                        int seg_len = cur - word_start;
                        if (seg_len > 0)
                        {
                            AddWordOps(ops, wtext, word_start, cur, namespace_dots, last_dot);
                            continue; // Continue to next token regardless of match
                        }
                    }

                    if (At(cur) != '\0' && At(cur) != '\n')
                    {
                        cur++;
                    }
                }
            }
        }

        // collectSegmentOps' word matching (whole token, else Lua's namespace prefix and function part)
        private void AddWordOps(List<SegmentOp> ops, string wtext, int word_start, int cur, int namespace_dots, int last_dot)
        {
            int seg_len = cur - word_start;
            int seg_start = word_start;
            int seg_end = seg_start + seg_len;

            // First try to match the whole token (including dots for Lua namespaces)
            LLKeywordToken match = findWord(wtext, word_start, seg_len);

            if (match != null)
            {
                // Found a match for the complete token (including any namespace)
                ops.Add(new SegmentOp(SegmentOp.EOpType.OP_TOKEN, seg_start, seg_end, match));
            }
            else if (namespace_dots > 0 && mLuauLanguage)
            {
                // If using Lua and we have namespace dots but didn't match the whole token,
                // check if we have a match for just the namespace prefix (e.g., "ll")
                if (last_dot > word_start)
                {
                    // Get the namespace prefix (part before the first dot)
                    int prefix_len = last_dot - word_start;
                    match = findWord(wtext, word_start, prefix_len);

                    if (match != null)
                    {
                        // Found a match for the namespace prefix, highlight just that part
                        ops.Add(new SegmentOp(SegmentOp.EOpType.OP_TOKEN, seg_start, seg_start + prefix_len, match));

                        // Now try to match the function part (after the dot)
                        int func_part = last_dot + 1;
                        int func_len = cur - func_part;

                        if (func_len > 0)
                        {
                            // Look for complete function matches
                            match = findWord(wtext, func_part, func_len);

                            if (match != null)
                            {
                                // Found a match for the function part.
                                // Start must be after the dot (seg_start + prefix_len + 1),
                                // not at seg_start, to avoid overlapping with the prefix segment.
                                ops.Add(new SegmentOp(SegmentOp.EOpType.OP_TOKEN, seg_start + prefix_len + 1, seg_end, match));
                            }
                        }
                    }
                }
            }
        }

        /// <summary>
        /// LLKeywords::findSegments without the editor: the coloured runs of the whole text, each token split at its
        /// line breaks as insertSegments splits it (empty pieces dropped). The gaps are the editor's default colour.
        /// </summary>
        public void findSegments(List<LLKeywordSegment> seg_list, string wtext, bool disable_syntax_highlighting)
        {
            seg_list.Clear();
            if (string.IsNullOrEmpty(wtext))
            {
                return;
            }
            var ops = new List<SegmentOp>();
            collectSegmentOps(ops, wtext, disable_syntax_highlighting);
            foreach (SegmentOp op in ops)
            {
                if (op.type != SegmentOp.EOpType.OP_TOKEN)
                {
                    continue;
                }
                // insertSegments: a piece per line, the line breaks themselves uncoloured
                int seg_start = op.start;
                int pos = wtext.IndexOf('\n', seg_start);
                while (pos != -1 && pos < op.end)
                {
                    if (pos != seg_start)
                    {
                        seg_list.Add(new LLKeywordSegment(seg_start, pos - seg_start, op.token));
                    }
                    seg_start = pos + 1;
                    pos = wtext.IndexOf('\n', seg_start);
                }
                if (op.end > seg_start)
                {
                    seg_list.Add(new LLKeywordSegment(seg_start, op.end - seg_start, op.token));
                }
            }
        }

        /// <summary>
        /// Not llui (CF-DEVIATION, see the file header): tokenizes one line, text[start..end) without its '\n', from the
        /// state the previous line left (<see cref="LLKeywordLineState.None"/> for the first line), appending its runs
        /// (positions in <paramref name="text"/>) to <paramref name="runs"/>. Returns the state for the next line. Same
        /// rules as <see cref="collectSegmentOps"/>; for the whole text line by line the runs equal findSegments'.
        /// </summary>
        public LLKeywordLineState tokenizeLine(string text, int start, int end, LLKeywordLineState state,
                                               bool disable_syntax_highlighting, List<LLKeywordSegment> runs)
        {
            int cur = start;
            char At(int p) => p < end ? text[p] : '\0';     // '\0' at the line's end (its '\n' or the text's end)

            if (state.Open != null)
            {
                // inside a multi-line token since an earlier line: look for its end on this line
                LLKeywordToken open = state.Open;
                int close = open.getType() == LLKeywordToken.ETokenType.TT_LONG_BRACKET
                    ? FindLongBracketClose(text, cur, end, state.Level)
                    : FindTail(text, cur, end, open);
                if (close < 0)
                {
                    if (end > start)
                    {
                        runs.Add(new LLKeywordSegment(start, end - start, open));
                    }
                    return state;
                }
                if (close > start)
                {
                    runs.Add(new LLKeywordSegment(start, close - start, open));
                }
                cur = close;
                state = LLKeywordLineState.None;
                // collectSegmentOps carries on in its inner loop: no line start tokens on this line
            }
            else
            {
                // Skip white space
                while (At(cur) != '\0' && IsSpace(At(cur)))
                {
                    cur++;
                }
                if (At(cur) == '\0')
                {
                    return LLKeywordLineState.None;
                }

                // Line start tokens
                if (mLineTokenByFirstChar.TryGetValue(At(cur), out List<LLKeywordToken> line_tokens))
                {
                    foreach (LLKeywordToken cur_token in line_tokens)
                    {
                        if (cur_token.isHead(text, cur, end))
                        {
                            runs.Add(new LLKeywordSegment(cur, end - cur, cur_token));
                            return LLKeywordLineState.None;
                        }
                    }
                }

                // Check if syntax highlighting is disabled
                if (disable_syntax_highlighting)
                {
                    return LLKeywordLineState.None;
                }
            }

            while (At(cur) != '\0')
            {
                // Check against delimiters
                LLKeywordToken cur_delimiter = null;
                if (mDelimiterTokenByFirstChar.TryGetValue(At(cur), out List<LLKeywordToken> delimiters))
                {
                    foreach (LLKeywordToken delimiter in delimiters)
                    {
                        if (delimiter.isHead(text, cur, end))
                        {
                            cur_delimiter = delimiter;
                            break;
                        }
                    }
                }

                if (cur_delimiter != null)
                {
                    int seg_start = cur;
                    LLKeywordToken.ETokenType type = cur_delimiter.getType();

                    if (type == LLKeywordToken.ETokenType.TT_LONG_BRACKET)
                    {
                        int p = cur + cur_delimiter.getLengthHead();
                        int level = 0;
                        while (At(p) == '=')
                        {
                            level++;
                            p++;
                        }
                        if (At(p) == '[')
                        {
                            p++;
                            int close = FindLongBracketClose(text, p, end, level);
                            if (close < 0)
                            {
                                // No closing on this line: open until a later line closes it (or to the end of file)
                                runs.Add(new LLKeywordSegment(seg_start, end - seg_start, cur_delimiter));
                                return new LLKeywordLineState { Open = cur_delimiter, Level = level };
                            }
                            runs.Add(new LLKeywordSegment(seg_start, close - seg_start, cur_delimiter));
                            cur = close;
                            continue;
                        }
                        // Not a valid long bracket (e.g., --[abc), skip this delimiter: next character
                        cur++;
                        continue;
                    }

                    cur += cur_delimiter.getLengthHead();

                    if (type == LLKeywordToken.ETokenType.TT_TWO_SIDED_DELIMITER || type == LLKeywordToken.ETokenType.TT_DOUBLE_QUOTATION_MARKS)
                    {
                        int close = FindTail(text, cur, end, cur_delimiter);
                        if (close < 0)
                        {
                            runs.Add(new LLKeywordSegment(seg_start, end - seg_start, cur_delimiter));
                            return new LLKeywordLineState { Open = cur_delimiter, Level = 0 };
                        }
                        runs.Add(new LLKeywordSegment(seg_start, close - seg_start, cur_delimiter));
                        cur = close;
                    }
                    else
                    {
                        // Left side is the delimiter.  Right side is eol or eof.
                        runs.Add(new LLKeywordSegment(seg_start, end - seg_start, cur_delimiter));
                        return LLKeywordLineState.None;
                    }
                    continue;
                }

                // check against words
                char prev = cur > start ? text[cur - 1] : '\0';
                if (!IsAlnum(prev) && prev != '_' && prev != '.' && prev != '#')
                {
                    int word_start = cur;
                    int namespace_dots = 0;
                    int last_dot = -1;
                    while (At(cur) != '\0' && (IsAlnum(At(cur)) || At(cur) == '_' || At(cur) == '#' || (mLuauLanguage && At(cur) == '.' && IsAlnum(At(cur + 1)))))
                    {
                        if (mLuauLanguage && At(cur) == '.')
                        {
                            namespace_dots++;
                            last_dot = cur;
                        }
                        cur++;
                    }
                    if (cur > word_start)
                    {
                        AddWordRuns(runs, text, word_start, cur, namespace_dots, last_dot);
                        continue;
                    }
                }

                cur++;
            }
            return LLKeywordLineState.None;
        }

        private void AddWordRuns(List<LLKeywordSegment> runs, string text, int word_start, int cur, int namespace_dots, int last_dot)
        {
            int seg_len = cur - word_start;
            LLKeywordToken match = findWord(text, word_start, seg_len);
            if (match != null)
            {
                runs.Add(new LLKeywordSegment(word_start, seg_len, match));
            }
            else if (namespace_dots > 0 && mLuauLanguage && last_dot > word_start)
            {
                int prefix_len = last_dot - word_start;
                match = findWord(text, word_start, prefix_len);
                if (match != null)
                {
                    runs.Add(new LLKeywordSegment(word_start, prefix_len, match));
                    int func_part = last_dot + 1;
                    int func_len = cur - func_part;
                    if (func_len > 0)
                    {
                        match = findWord(text, func_part, func_len);
                        if (match != null)
                        {
                            runs.Add(new LLKeywordSegment(func_part, func_len, match));
                        }
                    }
                }
            }
        }

        // collectSegmentOps' two-sided / quoted scan from pos: the index just past the right delimiter, or -1 (not on
        // this line). Escapes (an odd run of backslashes before the delimiter) only for TT_DOUBLE_QUOTATION_MARKS.
        private static int FindTail(string text, int cur, int end, LLKeywordToken token)
        {
            bool quotes = token.getType() == LLKeywordToken.ETokenType.TT_DOUBLE_QUOTATION_MARKS;
            while (cur < end && !token.isTail(text, cur, end))
            {
                if (quotes && text[cur] == '\\')
                {
                    int num_backslashes = 0;
                    while (cur < end && text[cur] == '\\')
                    {
                        num_backslashes++;
                        cur++;
                    }
                    if (token.isTail(text, cur, end))
                    {
                        if (num_backslashes % 2 == 1)
                        {
                            cur++;
                        }
                        else
                        {
                            break;
                        }
                    }
                }
                else
                {
                    cur++;
                }
            }
            if (cur < end)
            {
                return cur + token.getLengthTail();
            }
            return -1;
        }

        // the long bracket's close "]" + level x "=" + "]" from p: the index just past it, or -1
        private static int FindLongBracketClose(string text, int p, int end, int level)
        {
            while (p < end)
            {
                if (text[p] == ']')
                {
                    int close_check = p + 1;
                    int close_equals = 0;
                    while (close_check < end && text[close_check] == '=')
                    {
                        close_equals++;
                        close_check++;
                    }
                    if (close_equals == level && close_check < end && text[close_check] == ']')
                    {
                        return close_check + 1;
                    }
                }
                p++;
            }
            return -1;
        }

        /// <summary>
        /// LLNormalTextSegment::handleToolTip's keyword part: the tool tip of the token whose run covers
        /// <paramref name="index"/> (null: none). <paramref name="isFunction"/>: llui shows a function's tip pastable.
        /// </summary>
        public static string toolTipAt(List<LLKeywordSegment> runs, int index, out bool isFunction)
        {
            isFunction = false;
            if (runs == null)
            {
                return null;
            }
            for (int i = 0; i < runs.Count; i++)
            {
                LLKeywordSegment r = runs[i];
                if (index >= r.Start && index < r.End)
                {
                    string tip = r.Token.getToolTip();
                    if (string.IsNullOrEmpty(tip))
                    {
                        return null;
                    }
                    isFunction = r.Token.getType() == LLKeywordToken.ETokenType.TT_FUNCTION;
                    return tip;
                }
            }
            return null;
        }

        // <FS:Ansariel> Re-add support for Cinder's legacy file format
        /// <summary>
        /// LLKeywords::loadFromLegacyFile. CF-DEVIATION(script-editor): takes the file's XML text (llui reads the
        /// layered skin file itself; the library sends its content).
        /// </summary>
        public bool loadFromLegacyFile(string xmlText)
        {
            mLoaded = false;

            ///////////////////////////////////////////
            // Parse the script library xml

            var doc = new XmlDocument();
            try
            {
                doc.LoadXml(xmlText ?? "");
            }
            catch (XmlException)
            {
                return false;
            }
            XmlElement xml_root = doc.DocumentElement;
            if (xml_root == null || xml_root.Name != "script_library")
            {
                return false;
            }
            foreach (XmlNode pNode in xml_root.ChildNodes)
            {
                if (!(pNode is XmlElement pElem) || pElem.Name != "keywords")
                {
                    continue;
                }
                foreach (XmlNode pStringNodeRaw in pElem.ChildNodes)
                {
                    if (!(pStringNodeRaw is XmlElement pStringNode))
                    {
                        continue;
                    }
                    string tool_tip;
                    // <FS:Trish> FIRE-34900: Keep the color table reference so color preference changes apply live
                    LLUIColor cur_color = mColors.getColor("ScriptText");
                    LLKeywordToken.ETokenType cur_type = LLKeywordToken.ETokenType.TT_WORD;
                    if (!pStringNode.HasAttribute("name"))
                        continue;
                    string keyword = pStringNode.GetAttribute("name");
                    switch (pStringNode.Name)
                    {
                        case "integer_constant": cur_type = LLKeywordToken.ETokenType.TT_WORD; cur_color = mColors.getColor("SyntaxLslIntegerConstant"); break;
                        case "event": cur_type = LLKeywordToken.ETokenType.TT_WORD; cur_color = mColors.getColor("SyntaxLslEvent"); break;
                        case "section": cur_type = LLKeywordToken.ETokenType.TT_WORD; cur_color = mColors.getColor("SyntaxLslSection"); break;
                        case "data_type": cur_type = LLKeywordToken.ETokenType.TT_WORD; cur_color = mColors.getColor("SyntaxLslDataType"); break;
                        case "string_constant": cur_type = LLKeywordToken.ETokenType.TT_WORD; cur_color = mColors.getColor("SyntaxLslStringConstant"); break;
                        case "float_constant": cur_type = LLKeywordToken.ETokenType.TT_WORD; cur_color = mColors.getColor("SyntaxLslFloatConstant"); break;
                        case "compound_constant": cur_type = LLKeywordToken.ETokenType.TT_WORD; cur_color = mColors.getColor("SyntaxLslCompoundConstant"); break;
                        case "flow_control_keyword": cur_type = LLKeywordToken.ETokenType.TT_WORD; cur_color = mColors.getColor("SyntaxLslControlFlow"); break;
                        case "flow_control_label": cur_type = LLKeywordToken.ETokenType.TT_LINE; cur_color = mColors.getColor("SyntaxLslControlFlow"); break;
                        case "comment": cur_type = LLKeywordToken.ETokenType.TT_ONE_SIDED_DELIMITER; cur_color = mColors.getColor("SyntaxLslComment"); break;
                        case "block_comment": cur_type = LLKeywordToken.ETokenType.TT_TWO_SIDED_DELIMITER; cur_color = mColors.getColor("SyntaxLslComment"); break;
                        case "string_literal": cur_type = LLKeywordToken.ETokenType.TT_DOUBLE_QUOTATION_MARKS; cur_color = mColors.getColor("SyntaxLslStringLiteral"); break;
                        case "preprocessor": cur_type = LLKeywordToken.ETokenType.TT_ONE_SIDED_DELIMITER; cur_color = mColors.getColor("SyntaxLslPreprocessor"); break;
                    }
                    tool_tip = pStringNode.HasAttribute("desc") ? pStringNode.GetAttribute("desc") : "No Description available";

                    string delimiter = "";
                    if (cur_type == LLKeywordToken.ETokenType.TT_DOUBLE_QUOTATION_MARKS)
                    {
                        // Closing delimiter is identical to the opening one.
                        delimiter = keyword;
                    }
                    else if (cur_type == LLKeywordToken.ETokenType.TT_TWO_SIDED_DELIMITER)
                    {
                        string token_buffer = keyword.Trim();
                        string[] word_tokens = token_buffer.Split(new[] { ' ' }, StringSplitOptions.RemoveEmptyEntries);
                        if (token_buffer.Length > 0 && word_tokens.Length > 0)
                        {
                            // first word is the keyword or a left delimiter
                            keyword = word_tokens[0].Trim();

                            // second word may be a right delimiter
                            for (int w = 1; delimiter.Length == 0 && w < word_tokens.Length; w++)
                            {
                                delimiter = word_tokens[w].Trim();
                            }
                        }
                    }

                    if (tool_tip.Length > 0)
                    {
                        // Replace ; with \n for multi-line tool tips.
                        tool_tip = tool_tip.Replace(';', '\n');
                        addToken(cur_type, keyword, cur_color, tool_tip, delimiter);
                    }
                    else
                    {
                        addToken(cur_type, keyword, cur_color, "", delimiter);
                    }
                }
            }

            mLoaded = true;
            return mLoaded;
        }
        // </FS:Ansariel>
    }
}
