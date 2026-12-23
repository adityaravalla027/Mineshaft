#!/usr/bin/env python3
"""Prepare a pinned Luanti + VoxeLibre checkout for Mineshaft Android."""
from __future__ import annotations

import json
import subprocess
import sys
from pathlib import Path


def git_head(path: Path) -> str:
    result = subprocess.run(
        ["git", "-C", str(path), "rev-parse", "HEAD"],
        check=True,
        capture_output=True,
        text=True,
    )
    return result.stdout.strip()


def replace_once(text: str, old: str, new: str, name: str) -> str:
    count = text.count(old)
    if count != 1:
        raise RuntimeError(f"Expected one {name} anchor, found {count}")
    return text.replace(old, new, 1)


def main() -> int:
    root = Path(__file__).resolve().parents[1]
    lock = json.loads((root / "UPSTREAMS.lock.json").read_text(encoding="utf-8"))
    luanti = root / "vendor" / "luanti"
    game = root / "vendor" / "voxelibre"

    for label, folder, key in (("Luanti", luanti, "engine"), ("VoxeLibre", game, "game")):
        expected = lock[key]["commit"]
        actual = git_head(folder)
        if actual != expected:
            raise RuntimeError(f"{label} source mismatch: expected {expected}, found {actual}")

    required = [
        luanti / "CMakeLists.txt",
        luanti / "android" / "app" / "build.gradle",
        game / "game.conf",
        game / "LEGAL.md",
        game / "CREDITS.md",
    ]
    missing = [str(path) for path in required if not path.is_file()]
    if missing:
        raise RuntimeError("Incomplete upstream checkout: " + ", ".join(missing))

    gradle_file = luanti / "android" / "app" / "build.gradle"
    gradle = gradle_file.read_text(encoding="utf-8")
    if "// Mineshaft bundle: VoxeLibre" not in gradle:
        anchor = (
            '\t\tcopy {\n'
            '\t\t\tfrom "${localeFolder}" into "${assetsFolder}/locale"\n'
            '\t\t}'
        )
        patch_lines = [
            "        // Mineshaft bundle: VoxeLibre",
            "        copy {",
            '            from new File(new File(projRoot).parentFile, "voxelibre")',
            '            into new File(assetsFolder, "games/voxelibre")',
            '            exclude "**/.git/**", "**/.github/**"',
            "        }",
            '        def gameDir = new File(assetsFolder, "games/voxelibre")',
            '        def gameConf = new File(gameDir, "game.conf")',
            '        if (!gameConf.isFile()) throw new GradleException("VoxeLibre game.conf missing")',
            '        def gameLines = gameConf.readLines("UTF-8").collect { line ->',
            '            if (line.startsWith("title =")) return "title = Mineshaft (powered by VoxeLibre)"',
            '            if (line.startsWith("description =")) return "description = A Minecraft-inspired survival sandbox powered by VoxeLibre."',
            "            return line",
            "        }",
            '        gameConf.setText(gameLines.join("\\n") + "\\n", "UTF-8")',
            '        new File(gameDir, "MINESHAFT-OPEN-SOURCE-NOTICES.txt").setText(',
            '            "Mineshaft uses Luanti (LGPL-2.1-or-later) and VoxeLibre (GPL-3.0-or-later).\\n" +',
            '            "Luanti: https://github.com/luanti-org/luanti\\n" +',
            '            "VoxeLibre: https://github.com/VoxeLibre/VoxeLibre\\n" +',
            '            "Retain LICENSE, LEGAL, CREDITS and per-mod media notices.\\n",',
            '            "UTF-8"',
            "        )",
        ]
        patch = "\n" + "\n".join(patch_lines)
        gradle = replace_once(gradle, anchor, anchor + patch, "Android asset-copy")
        gradle_file.write_text(gradle, encoding="utf-8")

    strings_file = luanti / "android/app/src/main/res/values/strings.xml"
    strings = strings_file.read_text(encoding="utf-8")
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
        if old in strings:
            strings = strings.replace(old, new, 1)
        elif new not in strings:
            raise RuntimeError(f"Could not update Android string: {old}")
    strings_file.write_text(strings, encoding="utf-8")

    version_file = luanti / "android/build.gradle"
    version = version_file.read_text(encoding="utf-8")
    old = 'project.ext.set("versionBuild", 0)'
    new = 'project.ext.set("versionBuild", 1)'
    if old in version:
        version_file.write_text(replace_once(version, old, new, "versionBuild"), encoding="utf-8")
    elif new not in version:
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
