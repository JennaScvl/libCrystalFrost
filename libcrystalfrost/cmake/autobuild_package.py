#!/usr/bin/env python3
"""Look up a prebuilt package in Firestorm's autobuild.xml.

Usage: autobuild_package.py <autobuild.xml> <package> <platform>
Prints "url;hash;hash_algorithm" for the platform (falling back to "common").
Exits non-zero with a message if the package or platform is missing.
"""
import sys
import xml.etree.ElementTree as ET


def llsd(node):
    if node.tag == "map":
        children = list(node)
        return {children[i].text or "": llsd(children[i + 1])
                for i in range(0, len(children), 2)}
    if node.tag == "array":
        return [llsd(child) for child in node]
    return node.text or ""


def main():
    path, name, platform = sys.argv[1:4]
    root = llsd(ET.parse(path).getroot()[0])
    package = root.get("installables", {}).get(name)
    if package is None:
        sys.exit(f"autobuild package '{name}' not found in {path}")
    platforms = package.get("platforms", {})
    entry = platforms.get(platform) or platforms.get("common")
    if not entry or "archive" not in entry:
        sys.exit(f"autobuild package '{name}' has no '{platform}' or 'common' archive")
    archive = entry["archive"]
    print(f"{archive['url']};{archive.get('hash', '')};{archive.get('hash_algorithm', 'md5')}")


if __name__ == "__main__":
    main()
