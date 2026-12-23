#!/usr/bin/env python3
"""Fetch and verify the exact Luanti and VoxeLibre commits for Mineshaft."""
from __future__ import annotations
import json
import subprocess
import sys
from pathlib import Path

def git_output(args: list[str], cwd: Path) -> str:
    result = subprocess.run(args, cwd=cwd, check=True, capture_output=True, text=True)
    return result.stdout.strip()

def run(args: list[str], cwd: Path | None = None) -> None:
    print("+", " ".join(args), flush=True)
    subprocess.run(args, cwd=cwd, check=True)

def ensure_checkout(name: str, url: str, ref: str, commit: str, destination: Path) -> None:
    if destination.exists():
        if not (destination / ".git").exists():
            raise RuntimeError(f"Refusing to overwrite non-Git directory: {destination}")
        if git_output(["git", "status", "--porcelain"], destination):
            raise RuntimeError(f"Refusing to overwrite modified upstream checkout: {destination}")
        actual_remote = git_output(["git", "remote", "get-url", "origin"], destination)
        normalize = lambda value: value.removesuffix(".git").rstrip("/")
        if normalize(actual_remote) != normalize(url):
            raise RuntimeError(f"Unexpected origin for {name}: {actual_remote}")
    else:
        destination.parent.mkdir(parents=True, exist_ok=True)
        run(["git", "clone", "--object-format=sha1", "--filter=blob:none", "--branch", ref, url, str(destination)])

    object_format = git_output(["git", "rev-parse", "--show-object-format"], destination)
    if object_format != "sha1":
        raise RuntimeError(f"{name} must use upstream SHA-1 objects, found {object_format}")

    actual = git_output(["git", "rev-parse", "HEAD"], destination)
    if actual != commit:
        run(["git", "fetch", "--depth=1", "origin", commit], cwd=destination)
    # Always materialize the pinned tree. A filtered/no-checkout clone can have
    # the expected HEAD while its working directory still has no source files.
    run(["git", "checkout", "--detach", commit], cwd=destination)
    actual = git_output(["git", "rev-parse", "HEAD"], destination)
    if actual != commit:
        raise RuntimeError(f"{name} commit mismatch: expected {commit}, got {actual}")
    print(f"Verified {name}: {actual}", flush=True)

def main() -> int:
    root = Path(__file__).resolve().parents[1]
    lock = json.loads((root / "UPSTREAMS.lock.json").read_text(encoding="utf-8"))
    for key, directory in (("engine", "luanti"), ("game", "voxelibre")):
        entry = lock[key]
        ensure_checkout(
            entry["name"], entry["repository"],
            entry["tag"] if key == "engine" else entry["ref"],
            entry["commit"], root / "vendor" / directory,
        )
    return 0

if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except Exception as exc:
        print(f"bootstrap_upstreams.py: {exc}", file=sys.stderr)
        raise SystemExit(1)
