#!/usr/bin/env python3
"""Prepare the pinned Luanti + VoxeLibre checkout for Mineshaft Android."""
from __future__ import annotations

import json
import re
import shutil
import struct
import subprocess
import sys
from pathlib import Path

ANDROID_APP_ID = "io.github.adityaravalla027.mineshaft"
JAVA_NAMESPACE = "net.minetest.minetest"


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


def replace_idempotent(text: str, old: str, new: str, name: str) -> str:
    old_count = text.count(old)
    new_count = text.count(new)
    if old_count == 1 and new_count == 0:
        return text.replace(old, new, 1)
    if old_count == 0 and new_count == 1:
        return text
    raise RuntimeError(
        f"Expected one old or one new {name} anchor; found old={old_count}, new={new_count}"
    )


def patch_file(path: Path, replacements: list[tuple[str, str, str]]) -> None:
    content = path.read_text(encoding="utf-8")
    for old, new, label in replacements:
        content = replace_idempotent(content, old, new, label)
    path.write_text(content, encoding="utf-8")


def verify_icon(path: Path) -> None:
    data = path.read_bytes()
    if len(data) < 24 or data[:8] != b"\x89PNG\r\n\x1a\n":
        raise RuntimeError(f"Launcher icon is not a valid PNG: {path}")
    width, height = struct.unpack(">II", data[16:24])
    if (width, height) != (256, 256):
        raise RuntimeError(f"Launcher icon must be 256x256, found {width}x{height}")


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

    icon_source = root / "assets" / "mineshaft-launcher.png"
    verify_icon(icon_source)

    required = [
        luanti / "CMakeLists.txt",
        luanti / "android" / "app" / "build.gradle",
        luanti / "android" / "app" / "src" / "main" / "AndroidManifest.xml",
        luanti / "android" / "app" / "src" / "main" / "java" / "net" / "minetest" / "minetest" / "GameActivity.java",
        luanti / "android" / "app" / "src" / "main" / "java" / "net" / "minetest" / "minetest" / "MainActivity.java",
        luanti / "android" / "app" / "src" / "main" / "java" / "net" / "minetest" / "minetest" / "UnzipService.java",
        luanti / "android" / "app" / "src" / "main" / "java" / "net" / "minetest" / "minetest" / "Utils.java",
        game / "game.conf",
        game / "LEGAL.md",
        game / "CREDITS.md",
    ]
    missing = [str(path) for path in required if not path.is_file()]
    if missing:
        raise RuntimeError("Incomplete upstream checkout: " + ", ".join(missing))

    gradle_file = luanti / "android" / "app" / "build.gradle"
    gradle = gradle_file.read_text(encoding="utf-8")
    gradle = replace_idempotent(
        gradle,
        "applicationId 'net.minetest.minetest'",
        f"applicationId '{ANDROID_APP_ID}'",
        "Android applicationId",
    )
    if f"namespace '{JAVA_NAMESPACE}'" not in gradle:
        raise RuntimeError("Unexpected Luanti Java namespace; refusing to change JNI package layout")

    if "// Mineshaft bundle: VoxeLibre" not in gradle:
        anchor_pattern = re.compile(
            r'\t\tcopy \{\n'
            r'\t\t\tfrom "\$\{localeFolder\}" into "\$\{assetsFolder\}/locale"\n'
            r'\t\t\}'
        )
        anchors = list(anchor_pattern.finditer(gradle))
        if len(anchors) != 1:
            raise RuntimeError(f"Expected one Android asset-copy anchor, found {len(anchors)}")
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
        insertion = "\n" + "\n".join(patch_lines)
        anchor_end = anchors[0].end()
        gradle = gradle[:anchor_end] + insertion + gradle[anchor_end:]
    gradle_file.write_text(gradle, encoding="utf-8")

    manifest_file = luanti / "android/app/src/main/AndroidManifest.xml"
    patch_file(
        manifest_file,
        [
            (
                'android:authorities="net.minetest.minetest.fileprovider"',
                f'android:authorities="{ANDROID_APP_ID}.fileprovider"',
                "FileProvider authority",
            ),
            (
                'android:authorities="net.minetest.minetest.documents"',
                f'android:authorities="{ANDROID_APP_ID}.documents"',
                "DocumentsProvider authority",
            ),
        ],
    )

    game_activity = luanti / "android/app/src/main/java/net/minetest/minetest/GameActivity.java"
    patch_file(
        game_activity,
        [
            (
                '"net.minetest.minetest.fileprovider"',
                f'"{ANDROID_APP_ID}.fileprovider"',
                "GameActivity FileProvider authority",
            ),
        ],
    )

    main_activity = luanti / "android/app/src/main/java/net/minetest/minetest/MainActivity.java"
    patch_file(
        main_activity,
        [
            (
                'public static final String NOTIFICATION_CHANNEL_ID = "Minetest channel";',
                'public static final String NOTIFICATION_CHANNEL_ID = "Mineshaft channel";',
                "notification channel ID",
            ),
            (
                'private static final String SETTINGS = "MinetestSettings";',
                'private static final String SETTINGS = "MineshaftSettings";',
                "Android preferences namespace",
            ),
        ],
    )

    unzip_service = luanti / "android/app/src/main/java/net/minetest/minetest/UnzipService.java"
    patch_file(
        unzip_service,
        [
            (
                '"net.minetest.minetest.UPDATE"',
                f'"{ANDROID_APP_ID}.UPDATE"',
                "UnzipService update action",
            ),
            (
                '"net.minetest.minetest.PROGRESS"',
                f'"{ANDROID_APP_ID}.PROGRESS"',
                "UnzipService progress action",
            ),
            (
                '"net.minetest.minetest.PROGRESS_MESSAGE"',
                f'"{ANDROID_APP_ID}.PROGRESS_MESSAGE"',
                "UnzipService progress-message action",
            ),
            (
                '"net.minetest.minetest.FAILURE"',
                f'"{ANDROID_APP_ID}.FAILURE"',
                "UnzipService failure action",
            ),
            (
                'super("net.minetest.minetest.UnzipService");',
                f'super("{ANDROID_APP_ID}.UnzipService");',
                "UnzipService thread name",
            ),
        ],
    )

    utils_file = luanti / "android/app/src/main/java/net/minetest/minetest/Utils.java"
    patch_file(
        utils_file,
        [
            (
                'return createDirs(extDir, "Minetest");',
                'return createDirs(extDir, "Mineshaft");',
                "Android user-data folder",
            ),
        ],
    )

    strings_file = luanti / "android/app/src/main/res/values/strings.xml"
    patch_file(
        strings_file,
        [
            ('<string name="label">Luanti</string>', '<string name="label">Mineshaft</string>', "launcher label"),
            (
                '<string name="notification_channel_name">General notification</string>',
                '<string name="notification_channel_name">Mineshaft notifications</string>',
                "notification channel label",
            ),
            (
                '<string name="notification_channel_description">Notifications from Luanti</string>',
                '<string name="notification_channel_description">Notifications from Mineshaft</string>',
                "notification channel description",
            ),
            (
                '<string name="unzip_notification_title">Loading Luanti</string>',
                '<string name="unzip_notification_title">Loading Mineshaft</string>',
                "asset extraction notification",
            ),
            (
                '<string name="game_notification_title">Luanti is running</string>',
                '<string name="game_notification_title">Mineshaft is running</string>',
                "game notification",
            ),
        ],
    )

    icon_target = luanti / "android/app/src/main/res/mipmap/ic_launcher.png"
    icon_target.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(icon_source, icon_target)
    verify_icon(icon_target)

    version_file = luanti / "android/build.gradle"
    version = version_file.read_text(encoding="utf-8")
    version = replace_idempotent(
        version,
        'project.ext.set("versionBuild", 0)',
        'project.ext.set("versionBuild", 1)',
        "Android build version",
    )
    version_file.write_text(version, encoding="utf-8")

    print("Prepared Mineshaft Android packaging.")
    print(f"Android application ID: {ANDROID_APP_ID}")
    print(f"Java namespace retained for upstream JNI: {JAVA_NAMESPACE}")
    print(f"Luanti: {lock['engine']['commit']}")
    print(f"VoxeLibre: {lock['game']['commit']}")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except Exception as exc:
        print(f"prepare_android.py: {exc}", file=sys.stderr)
        raise SystemExit(1)
