#!/usr/bin/env python3
"""Verify release-critical native source files against a SHA-256 manifest."""
from __future__ import annotations

import argparse
import hashlib
import json
import sys
from pathlib import Path, PurePosixPath


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def safe_relative_path(value: str) -> Path:
    posix = PurePosixPath(value)
    if posix.is_absolute() or ".." in posix.parts or not posix.parts:
        raise ValueError(f"unsafe manifest path: {value!r}")
    return Path(*posix.parts)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("manifest", type=Path)
    parser.add_argument("--update", action="store_true", help="recompute all hashes using the current manifest file list")
    args = parser.parse_args()

    try:
        data = json.loads(args.manifest.read_text(encoding="utf-8"))
        if data.get("algorithm") != "SHA-256" or not isinstance(data.get("files"), list):
            raise ValueError("manifest must contain algorithm=SHA-256 and a files array")
        root = Path.cwd().resolve()
        entries: list[dict[str, object]] = []
        failures = 0
        for item in data["files"]:
            if not isinstance(item, dict) or not isinstance(item.get("path"), str):
                raise ValueError("each manifest file entry requires a string path")
            relative = safe_relative_path(item["path"])
            absolute = (root / relative).resolve()
            if root not in absolute.parents:
                raise ValueError(f"manifest path escapes project root: {relative}")
            if not absolute.is_file():
                print(f"MISSING {relative}")
                failures += 1
                continue
            actual = sha256(absolute)
            size = absolute.stat().st_size
            if args.update:
                entries.append({"path": relative.as_posix(), "bytes": size, "sha256": actual})
            else:
                expected = item.get("sha256")
                expected_bytes = item.get("bytes")
                ok = actual == expected and size == expected_bytes
                print(f"{'PASS' if ok else 'FAIL'} {relative} bytes={size} sha256={actual}")
                if not ok:
                    failures += 1
                entries.append({"path": relative.as_posix(), "bytes": size, "sha256": actual})

        if args.update:
            data["files"] = sorted(entries, key=lambda x: str(x["path"]))
            args.manifest.write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8")
            print(f"Updated {args.manifest} with {len(entries)} file hashes")
            return 0
        print(f"SHA-256 integrity: {len(entries) - failures}/{len(entries)} files verified")
        return 1 if failures else 0
    except (OSError, ValueError, json.JSONDecodeError) as error:
        print(f"integrity verification error: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
