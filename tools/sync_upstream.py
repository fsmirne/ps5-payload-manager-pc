#!/usr/bin/env python3
"""Sync the upstream/ submodule to the latest itsPLK/ps5-payload-manager release
(or origin/main) and keep versions in lockstep.
"""
import argparse
import re
import subprocess
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[1]
UPSTREAM = REPO_ROOT / "upstream"


def run(cmd, cwd=REPO_ROOT, capture=False):
    if capture:
        return subprocess.check_output(cmd, cwd=cwd, text=True).strip()
    print(f"+ {' '.join(cmd)}", flush=True)
    subprocess.run(cmd, cwd=cwd, check=True)
    return ""


def read_menu_version() -> str:
    text = (UPSTREAM / "include" / "pldmgr.h").read_text(encoding="utf-8")
    m = re.search(r'#define\s+MENU_VERSION\s+"([^"]+)"', text)
    return m.group(1) if m else "unknown"


def latest_semver_tag() -> str:
    tags = run(["git", "tag", "-l", "v*", "--sort=-v:refname"], cwd=UPSTREAM, capture=True).splitlines()
    for t in tags:
        if re.fullmatch(r"v\d+\.\d+\.\d+", t.strip()):
            return t.strip()
    sys.exit("No stable vX.Y.Z tags found in upstream/.")


def main():
    parser = argparse.ArgumentParser()
    group = parser.add_mutually_exclusive_group()
    group.add_argument("--latest-release", action="store_true", default=True,
                       help="Sync to latest stable vX.Y.Z tag (default)")
    group.add_argument("--main", action="store_true",
                       help="Sync to latest commit on upstream origin/main")
    group.add_argument("--ref", help="Sync to a specific upstream tag or commit")
    parser.add_argument("--commit", action="store_true",
                        help="Commit the updated submodule pointer automatically")
    args = parser.parse_args()

    old_ver = read_menu_version()
    old_sha = run(["git", "rev-parse", "--short", "HEAD"], cwd=UPSTREAM, capture=True)

    run(["git", "fetch", "--tags", "origin"], cwd=UPSTREAM)

    if args.ref:
        target = args.ref
    elif args.main:
        target = "origin/main"
    else:
        target = latest_semver_tag()

    run(["git", "checkout", target], cwd=UPSTREAM)

    new_ver = read_menu_version()
    new_sha = run(["git", "rev-parse", "--short", "HEAD"], cwd=UPSTREAM, capture=True)

    print(f"Upstream: v{old_ver} ({old_sha}) -> v{new_ver} ({new_sha}) [{target}]")

    if old_sha == new_sha:
        print("Already up to date.")
        return

    if args.commit:
        run(["git", "add", "upstream"])
        run(["git", "commit", "-m", f"chore: sync upstream to v{new_ver} ({target})"])
        print(f"Committed submodule bump to v{new_ver}.")
        if re.fullmatch(r"v\d+\.\d+\.\d+", target):
            print(f"To tag a matching release: git tag {target} && git push origin main {target}")


if __name__ == "__main__":
    main()
