#!/usr/bin/env python3
"""
xui_check.py - checks the C# layout runtime against llui for one XUI file, in one command.

Part of libcrystalfrost (LGPL 2.1). It:
  1. runs cftest (initialization only, no login) with the dev op {"op":"xui_dump"} to make llui's dumps of the file:
     construct.json (as built), and for floaters also layout.json (after the first frames), large.json (resized by
     the user to --resize W H) and min.json (resized to the floater's minimum size);
  2. runs layoutcheck (tools/xui_layout/layoutcheck), which builds the same file with the C# runtime and compares
     every view's name, class, rect, visibility and follows.

The file must already be generated (FILES in xui_layout_gen.py, then `python xui_layout_gen.py`), and cftest must
be built from the current library (cmake --build build-libcrystalfrost --config RelWithDebInfo --target cftest).

Usage:
  python xui_check.py floater_fs_group.xml
  python xui_check.py floater_fs_group.xml --resize 700 800 --keep
  python xui_check.py panel_toolbar_view.xml --no-class
Options:
  --resize W H   the "large" size for floaters (default: 1.5 x the floater's size)
  --no-class     compare rects only (for panels whose Firestorm class adds children in postBuild that the
                 renderer replaces, e.g. the toolbar view)
  --keep         keep the dump folder and print its path
  --max N        print at most N differences per dump (default 60)
  --insert FILE TABS AT
                 floaters: build the panel FILE and add it to the tab container TABS at insert_at AT, as a postBuild
                 does (e.g. floater_tools.xml --insert panel_fs_tools_texture.xml "Object Info Tabs" 3: LLFloaterTools)
  --panel NAME FILE
                 floaters: the empty panel NAME is built from FILE, as a floater class's factory map does
                 (e.g. floater_script_preview.xml --panel "script panel" panel_script_ed.xml: LLPreviewLSL)
Exit code 0 when every dump matches.
"""

import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import xui_layout_gen as gen  # noqa: E402

REPO_ROOT = os.path.normpath(os.path.join(gen.REPO))
FSTEST = os.path.join(REPO_ROOT, "build-libcrystalfrost", "RelWithDebInfo", "cftest.exe")
LAYOUTCHECK = os.path.join(HERE, "layoutcheck", "layoutcheck.csproj")


def dump(file, out, extra, workdir):
    """One cftest run per dump (building some files twice in one run disturbs the later dumps)."""
    ops = [{"op": "init_world_ui"}, dict({"op": "xui_dump", "file": file, "out": out.replace("\\", "/")}, **extra)]
    inp = os.path.join(workdir, "in_" + os.path.basename(out) + ".txt")
    with open(inp, "w", encoding="utf-8") as f:
        for op in ops:
            f.write(json.dumps(op) + "\n")
    env = dict(os.environ, CF_INIT_ONLY="1", CF_UI_DUMP=workdir, CF_UI_INPUT=inp)
    log = os.path.join(workdir, os.path.basename(out) + ".log")
    with open(log, "w", encoding="utf-8", errors="replace") as f:
        subprocess.run([FSTEST], cwd=os.path.dirname(FSTEST), env=env, stdout=f, stderr=subprocess.STDOUT, timeout=600)
    if not os.path.isfile(out):
        print("cftest wrote no %s (see %s)" % (os.path.basename(out), log))


def main():
    ap = argparse.ArgumentParser(description="Check the C# layout of an XUI file against llui.")
    ap.add_argument("file")
    ap.add_argument("--resize", nargs=2, type=int)
    ap.add_argument("--no-class", action="store_true")
    ap.add_argument("--keep", action="store_true")
    ap.add_argument("--max", type=int, default=60)
    ap.add_argument("--insert", nargs=3, metavar=("FILE", "TABS", "AT"))
    ap.add_argument("--panel", nargs=2, metavar=("NAME", "FILE"))
    args = ap.parse_args()

    if not os.path.isfile(FSTEST):
        sys.exit("cftest is not built: " + FSTEST)
    root = gen.Skin("firestorm", "en").load(args.file)
    if root is None:
        sys.exit("no such XUI file: " + args.file)
    floater = root.tag in ("floater", "multi_floater")

    workdir = tempfile.mkdtemp(prefix="xui_check_")
    try:
        insert = {}
        check = ["--file", args.file, "--dumps", workdir, "--max", str(args.max)]
        if args.insert:
            insert = {"insert": {"file": args.insert[0], "tabs": args.insert[1], "at": int(args.insert[2])}}
            check += ["--insert"] + args.insert
        if args.panel:
            insert["panel_file"] = {"name": args.panel[0], "file": args.panel[1]}
            check += ["--panel"] + args.panel
        dump(args.file, os.path.join(workdir, "construct.json"), dict({"width": 1024, "height": 768}, **insert), workdir)
        if floater:
            w, h = int(root.get("width", "0")), int(root.get("height", "0"))
            min_w = int(root.get("min_width", str(w)))
            min_h = int(root.get("min_height", str(h)))
            large = args.resize or [w * 3 // 2, h * 3 // 2]
            dump(args.file, os.path.join(workdir, "layout.json"), dict({"layout": True}, **insert), workdir)
            dump(args.file, os.path.join(workdir, "large.json"), dict({"resize": large}, **insert), workdir)
            dump(args.file, os.path.join(workdir, "min.json"), dict({"resize": [min_w, min_h]}, **insert), workdir)
            check += ["--resize", str(large[0]), str(large[1]), "--min", str(min_w), str(min_h)]
        if args.no_class:
            check.append("--no-class")
        res = subprocess.run(["dotnet", "run", "--project", LAYOUTCHECK, "--"] + check)
        if args.keep:
            print("dumps kept in " + workdir)
        return res.returncode
    finally:
        if not args.keep:
            shutil.rmtree(workdir, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main())
