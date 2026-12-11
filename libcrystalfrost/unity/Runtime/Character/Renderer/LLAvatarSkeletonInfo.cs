// Part of libcrystalfrost (LGPL 2.1). Translated from Firestorm's indra/llappearance/llavatarappearance.cpp:
// LLAvatarSkeletonInfo::parseXml and LLAvatarBoneInfo::parseXml (avatar_skeleton.xml), for LLCharacter.buildSkeleton.
// CF-DEVIATION: System.Xml stands in for LLXmlTree; vectors are read as LLVector3::parseVector3 does (three floats,
// whitespace separated, invariant culture).

using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Xml;

namespace CrystalFrost.Runtime.Character.Renderer
{
    /// <summary>llavatarappearance.h LLAvatarSkeletonInfo: the parsed skeleton definition.</summary>
    public sealed class LLAvatarSkeletonInfo
    {
        public int mNumBones;
        public int mNumCollisionVolumes;
        public readonly List<LLAvatarBoneInfo> mBoneInfoList = new List<LLAvatarBoneInfo>();

        public int getNumBones() => mNumBones;
        public int getNumCollisionVolumes() => mNumCollisionVolumes;

        /// <summary>Parses avatar_skeleton.xml (its raw bytes); null (with a warning) when it is malformed.</summary>
        public static LLAvatarSkeletonInfo parseFile(byte[] xml_bytes)
        {
            var doc = new XmlDocument();
            try
            {
                using (var stream = new MemoryStream(xml_bytes, false))
                {
                    doc.Load(stream);
                }
            }
            catch (XmlException e)
            {
                LLCharacterLog.warn("Can't parse skeleton file: " + e.Message);
                return null;
            }
            XmlElement root = doc.DocumentElement;
            if (root == null || root.Name != "linden_skeleton")
            {
                LLCharacterLog.warn("Invalid avatar skeleton file header");
                return null;
            }
            var info = new LLAvatarSkeletonInfo();
            if (!info.parseXml(root))
            {
                LLCharacterLog.warn("Error parsing skeleton XML");
                return null;
            }
            return info;
        }

        /// <summary>LLAvatarSkeletonInfo::parseXml(node).</summary>
        public bool parseXml(XmlElement node)
        {
            if (!getAttributeS32(node, "num_bones", out mNumBones))
            {
                LLCharacterLog.warn("Couldn't find number of bones.");
                return false;
            }

            getAttributeS32(node, "num_collision_volumes", out mNumCollisionVolumes);

            foreach (XmlNode child in node.ChildNodes)
            {
                if (!(child is XmlElement element))
                {
                    continue; // LLXmlTree keeps elements only
                }
                var info = new LLAvatarBoneInfo();
                if (!parseBoneXml(info, element))
                {
                    LLCharacterLog.warn("Error parsing bone in skeleton file");
                    return false;
                }
                mBoneInfoList.Add(info);
            }
            return true;
        }

        /// <summary>LLAvatarBoneInfo::parseXml(node). CF-CUT(MISC): the "group" attribute (the mesh importer's).</summary>
        public static bool parseBoneXml(LLAvatarBoneInfo info, XmlElement node)
        {
            if (node.Name == "bone")
            {
                info.mIsJoint = true;
                if (!node.HasAttribute("name"))
                {
                    LLCharacterLog.warn("Bone without name");
                    return false;
                }
                info.mName = node.GetAttribute("name");
                info.mAliases = node.HasAttribute("aliases") ? node.GetAttribute("aliases") : ""; // Aliases are not required.
            }
            else if (node.Name == "collision_volume")
            {
                info.mIsJoint = false;
                info.mName = node.HasAttribute("name") ? node.GetAttribute("name") : "Collision Volume";
            }
            else
            {
                LLCharacterLog.warn("Invalid node " + node.Name);
                return false;
            }

            if (!getAttributeVector3(node, "pos", out info.mPos))
            {
                LLCharacterLog.warn("Bone without position");
                return false;
            }

            if (!getAttributeVector3(node, "rot", out info.mRot))
            {
                LLCharacterLog.warn("Bone without rotation");
                return false;
            }

            if (!getAttributeVector3(node, "scale", out info.mScale))
            {
                LLCharacterLog.warn("Bone without scale");
                return false;
            }

            if (!getAttributeVector3(node, "end", out info.mEnd))
            {
                LLCharacterLog.warn("Bone without end " + info.mName);
                info.mEnd = new LLVector3(0.0f, 0.0f, 0.0f);
            }

            if (node.HasAttribute("support"))
            {
                info.mSupport = node.GetAttribute("support");
            }
            else
            {
                LLCharacterLog.warn("Bone without support " + info.mName);
                info.mSupport = "base";
            }

            if (info.mIsJoint)
            {
                if (!getAttributeVector3(node, "pivot", out info.mPivot))
                {
                    LLCharacterLog.warn("Bone without pivot");
                    return false;
                }
            }

            // parse children
            foreach (XmlNode child in node.ChildNodes)
            {
                if (!(child is XmlElement element))
                {
                    continue;
                }
                var child_info = new LLAvatarBoneInfo();
                if (!parseBoneXml(child_info, element))
                {
                    return false;
                }
                info.mChildren.Add(child_info);
            }
            return true;
        }

        /// <summary>
        /// Joint numbers by name as LLCharacter.buildSkeleton assigns them (setupBone's pre-order walk: bones 0.., then
        /// collision volumes mNumBones..), plus the bones' aliases (makeJointAliases). For mapping a renderer's own joint
        /// list onto the character's.
        /// </summary>
        public Dictionary<string, int> buildJointNumbers()
        {
            var numbers = new Dictionary<string, int>();
            int joint_num = 0;
            int volume_num = 0;
            foreach (LLAvatarBoneInfo info in mBoneInfoList)
            {
                number(info, numbers, ref joint_num, ref volume_num);
            }
            foreach (LLAvatarBoneInfo info in mBoneInfoList)
            {
                alias(info, numbers);
            }
            return numbers;
        }

        private void number(LLAvatarBoneInfo info, Dictionary<string, int> numbers, ref int joint_num, ref int volume_num)
        {
            if (info.mIsJoint)
            {
                numbers[info.mName] = joint_num++;
            }
            else
            {
                numbers[info.mName] = mNumBones + volume_num++;
            }
            foreach (LLAvatarBoneInfo child in info.mChildren)
            {
                number(child, numbers, ref joint_num, ref volume_num);
            }
        }

        private static void alias(LLAvatarBoneInfo info, Dictionary<string, int> numbers)
        {
            if (!info.mIsJoint)
            {
                return;
            }
            if (numbers.TryGetValue(info.mName, out int num))
            {
                foreach (string a in info.mAliases.Split(' ', StringSplitOptions.RemoveEmptyEntries))
                {
                    if (!numbers.ContainsKey(a))
                    {
                        numbers[a] = num;
                    }
                }
            }
            foreach (LLAvatarBoneInfo child in info.mChildren)
            {
                alias(child, numbers);
            }
        }

        private static bool getAttributeS32(XmlElement node, string name, out int value)
        {
            value = 0;
            return node.HasAttribute(name) &&
                   int.TryParse(node.GetAttribute(name).Trim(), NumberStyles.Integer, CultureInfo.InvariantCulture, out value);
        }

        // LLXmlTreeNode::getFastAttributeVector3 -> LLVector3::parseVector3 (sscanf "%f %f %f")
        private static bool getAttributeVector3(XmlElement node, string name, out LLVector3 value)
        {
            value = LLVector3.zero;
            if (!node.HasAttribute(name))
            {
                return false;
            }
            string[] parts = node.GetAttribute(name).Split(new[] { ' ', '\t', '\n', '\r' }, StringSplitOptions.RemoveEmptyEntries);
            if (parts.Length < 3)
            {
                return false;
            }
            if (!float.TryParse(parts[0], NumberStyles.Float, CultureInfo.InvariantCulture, out float x) ||
                !float.TryParse(parts[1], NumberStyles.Float, CultureInfo.InvariantCulture, out float y) ||
                !float.TryParse(parts[2], NumberStyles.Float, CultureInfo.InvariantCulture, out float z))
            {
                return false;
            }
            value = new LLVector3(x, y, z);
            return true;
        }
    }
}
