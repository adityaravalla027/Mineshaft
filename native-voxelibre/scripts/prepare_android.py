#!/usr/bin/env python3
"""Prepare a pinned Luanti + VoxeLibre checkout for a Mineshaft Android build."""
from __future__ import annotations
import json
import subprocess
import sys
from pathlib import Path

def git_head(path: Path) -> str:
    result = subprocess.run(
        ["git", "-C", str(path), "rev-parse", "HEAD"],
        check=True, capture_output=True, text=True,
    )
    return result.stdout.strip()

def replace_once(text: str, old: str, new: str, description: str) -> str:
    count = text.count(old)
    if count != 1:
        raise RuntimeError(f"Expected one {description} anchor, found {count}")
    return text.replace(old, new, 1)

def main() -> int:
    root = Path(__file__).resolve().parents[1]
    lock = json.loads((root / "UPSTREAMS.lock.json").read_text(encoding="utf-8"))
    luanti = root / "vendor" / "luanti"
    voxelibre = root / "vendor" / "voxelibre"

    for name, path, key in (("Luanti", luanti, "engine"), ("VoxeLibre", voxelibre, "game")):
        expected = lock[key]["commit"]
        actual = git_head(path)
        if actual != expected:
            raise RuntimeError(f"{name} checkout mismatch: expected {expected}, found {actual}")

    required = (
        luanti / "CMakeLists.txt",
        luanti / "android" / "app" / "build.gradle",
        voxelibre / "game.conf",
        voxelibre / "LEGAL.md",
        voxelibre / "CREDITS.md",
    )
    missing = [str(path) for path in required if not path.is_file()]
    if missing:
        raise RuntimeError("Incomplete upstream checkout: " + ", ".join(missing))

    gradle_app = luanti / "android" / "app" / "build.gradle"
    gradle_text = gradle_app.read_text(encoding="utf-8")
    if "// Mineshaft bundle: VoxeLibre" not in gradle_text:
        anchor = (
            '\t\tcopy {\n'
            '\t\t\tfrom "${localeFolder}" into "${assetsFolder}/locale"\n'
            '\t\t}'
        )
        injected = '\n\\t\\t// Mineshaft bundle: VoxeLibre\n\\t\\tcopy {\n\\t\\t\\tfrom "\\${projRoot}/../voxelibre"\n\\t\\t\\tinto "\\${assetsFolder}/games/voxelibre"n\\t\\t\\texclude "**/.git/**", "**/.github/**"\n\\t\\t}\n\\t\\tdef mineshaftGameDir = new File(assetsFolder, "games/voxelibre")\n\\t\\tdef mineshaftGameConf = new File(mineshaftGameDir, "game.conf")\n\\t\\tif (!mineshaftGameConf.isFile()) {\n\\t\\t\\tthrow new GradleException("VoxeLibre game.conf missing from Mineshaft bundle")\n\\t\\t}\n\\t\\tdef mineshaftConfText = mineshaftGameConf.getText("UTF-8")\n\\t\\tmineshaftConfText = mineshaftConfText.replaceFirst(/(?m)^title\\s*=.*$/, \'title = Mineshaft (powered by VoxeLibre)\')\n\\t\\tmineshaftConfText = mineshaftConfText.replaceFirst(/(?m)^description\\s*=.*$/, \'description = A Minecraft-inspired survival sandbox, powered by VoxeLibre.\')\n\\t\\tmineshaftGameConf.setText(mineshaftConfText, "UTF-8")\n\\t\\tnew File(mineshaftGameDir, "MINESHAFT-OPEN-SOURCE-NOTICES.txt").setText(\n\\t\\t\\t"Mineshaft uses the Luanti engine (LGPL-2.1-or-later) and VoxeLibre (GPL-3.0-or-later).\\n" +\n\\t\\t\\t"Luanti source: https://github.com/luanti-org/luanti\\n" +\n\\t\\t\\t"VoxeLibre source: https://github.com/VoxeLibre/VoxeLibre\\n" +\n\\t\\t\\t"Retain upstream LICENSE.txt, LEGAL.md, CREDITS.md and per-mod media notices.\\n",\n\\t\\t\\t"UTF-8"\n\\t\\t)\n'
        injected = injected.replace(r"\t", "\t").replace(r"\${", "${")
        gradle_text = replace_once(
            gradle_text, anchor, anchor + "\n" + injected,
            "Android locale asset-copy",
        )
        gradle_app.write_text(gradle_text, encoding="utf-8")

    strings_file = luanti / "android/app/src/main/res/values/strings.xml"
    strings_text = strings_file.read_text(encoding="utf-8")
    replacements = {
        '<string name="label">Luanti</string>': '<string name="label">Mineshaft</string>',
        '<string name="notification_channel_description">Notifications from Luanti</string>':
            '<string name="notification_channel_description">Notifications from Mineshaft</string>',
        '<string name="unzip_notification_title">Loading Luanti</string>':
            '<string name="unzip_notification_title">Loading Mineshaft</string>',
        '<string name="game_notification_title">Luanti is running</string>':
            '<string name="game_notification_title">Mineshaft is running</string>',
    }
    for old, new in replacements.items():
        if old in strings_text:
            strings_text = strings_text.replace(old, new, 1)
        elif new not in strings_text:
            raise RuntimeError(f"Could not update Android label string: {old}")
    strings_file.write_text(strings_text, encoding="utf-8")

    version_file = luanti / "android/build.gradle"
    version_text = version_file.read_text(encoding="utf-8")
    old_version = 'project.ext.set("versionBuild", 0)'
    new_version = 'project.ext.set("versionBuild", 1)'
    if old_version in version_text:
        version_text = replace_once(version_text, old_version, new_version, "versionBuild")
        version_file.write_text(version_text, encoding="utf-8")
    elif new_version not in version_text:
        raise RuntimeError("Unexpected Luanti versionBuild; refusing to patch")

    print("Prepared Mineshaft Android packaging.")
    print(f"Luanti: {lock['engine']['commit']}")
    print(f"VoxeLibre: {lock['game']['commit']}")
    return 0

if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except Exception as exc:
        print(f"prepare_android.py: {exc}", file=sys.stderr)
        raise SystemExit(1)
