#!/usr/bin/env python3
"""Verify the native APK contains Luanti, the full VoxeLibre game and notices."""
from __future__ import annotations

import io
import json
import struct
import sys
import zipfile
from pathlib import Path


def verify(apk_path: Path, abi: str, root: Path) -> None:
    expected_lib = f"lib/{abi}/libluanti.so"
    lock = json.loads((root / "UPSTREAMS.lock.json").read_text(encoding="utf-8"))
    expected_game_version = lock["game"]["upstream_game_version"]

    with zipfile.ZipFile(apk_path) as apk:
        bad_entry = apk.testzip()
        if bad_entry:
            raise RuntimeError(f"Corrupt APK entry: {bad_entry}")
        names = set(apk.namelist())
        if expected_lib not in names:
            raise RuntimeError(f"Missing native engine library: {expected_lib}")
        if "assets/assets.zip" not in names:
            raise RuntimeError("Missing Android first-run assets archive")
        if "res/mipmap/ic_launcher.png" not in names:
            raise RuntimeError("Missing Mineshaft launcher icon")

        icon = apk.read("res/mipmap/ic_launcher.png")
        if icon[:8] != b"\x89PNG\r\n\x1a\n" or len(icon) < 24:
            raise RuntimeError("Launcher icon is not a valid PNG")
        width, height = struct.unpack(">II", icon[16:24])
        if (width, height) != (256, 256):
            raise RuntimeError(f"Expected 256x256 launcher icon, found {width}x{height}")

        with zipfile.ZipFile(io.BytesIO(apk.read("assets/assets.zip"))) as assets:
            bad_entry = assets.testzip()
            if bad_entry:
                raise RuntimeError(f"Corrupt first-run asset: {bad_entry}")
            asset_names = set(assets.namelist())
            required = [
                "lgpl-2.1.txt",
                "games/voxelibre/game.conf",
                "games/voxelibre/LICENSE.txt",
                "games/voxelibre/LEGAL.md",
                "games/voxelibre/CREDITS.md",
                "games/voxelibre/MINESHAFT-OPEN-SOURCE-NOTICES.txt",
                "games/voxelibre/mods/CORE/mcl_worlds/init.lua",
                "games/voxelibre/mods/ENTITIES/mobs_mc/init.lua",
                "games/voxelibre/mods/ITEMS/REDSTONE/mcl_comparators/init.lua",
            ]
            missing = [path for path in required if path not in asset_names]
            if missing:
                raise RuntimeError("Incomplete VoxeLibre bundle: " + ", ".join(missing))

            game_conf = assets.read("games/voxelibre/game.conf").decode("utf-8")
            if "title = Mineshaft (powered by VoxeLibre)" not in game_conf:
                raise RuntimeError("Bundled game display title was not branded for Mineshaft")
            if f"version={expected_game_version}" not in game_conf:
                raise RuntimeError("Bundled VoxeLibre version does not match UPSTREAMS.lock.json")

            mod_init_count = sum(
                path.startswith("games/voxelibre/mods/") and path.endswith("/init.lua")
                for path in asset_names
            )
            if mod_init_count < 150:
                raise RuntimeError(f"VoxeLibre mod bundle is incomplete: only {mod_init_count} init.lua files")

    print(
        f"Verified {apk_path.name}: ABI={abi}, game={expected_game_version}, "
        f"VoxeLibre mod entrypoints={mod_init_count}, launcher=256x256"
    )


def main() -> int:
    if len(sys.argv) != 3:
        print("Usage: verify_apk.py APK_PATH ABI", file=sys.stderr)
        return 2
    apk_path = Path(sys.argv[1])
    abi = sys.argv[2]
    if abi not in {"arm64-v8a", "x86_64"}:
        raise ValueError(f"Unsupported ABI: {abi}")
    root = Path(__file__).resolve().parents[1]
    verify(apk_path, abi, root)
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except Exception as exc:
        print(f"verify_apk.py: {exc}", file=sys.stderr)
        raise SystemExit(1)
