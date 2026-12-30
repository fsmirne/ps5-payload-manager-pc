#!/usr/bin/env python3
"""Build upstream frontend (if needed) and generate embedded C asset headers.

All generated files are written into --out-dir so the upstream/ submodule
working tree stays clean (frontend/dist is gitignored by upstream).
"""
import argparse
import datetime
import os
import re
import shutil
import subprocess
import sys
import urllib.request
from pathlib import Path


def run(cmd, cwd=None):
    print(f"+ {' '.join(str(c) for c in cmd)}", flush=True)
    subprocess.run(cmd, cwd=cwd, check=True)


def get_upstream_version(upstream_dir: Path) -> str:
    header = (upstream_dir / "include" / "pldmgr.h").read_text(encoding="utf-8")
    m = re.search(r'#define\s+MENU_VERSION\s+"([^"]+)"', header)
    return m.group(1) if m else "0.0.0"


def get_git_commit(repo_dir: Path) -> str:
    try:
        out = subprocess.check_output(
            ["git", "rev-parse", "--short", "HEAD"],
            cwd=repo_dir,
            stderr=subprocess.DEVNULL,
            text=True,
        ).strip()
        return out or "unknown"
    except Exception:
        return "unknown"


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--upstream", required=True, type=Path)
    parser.add_argument("--out-dir", required=True, type=Path)
    parser.add_argument("--rebuild-frontend", action="store_true")
    parser.add_argument("--variant", default="PC", help="Label added to HTML title (e.g. PC or USB)")
    args = parser.parse_args()

    upstream = args.upstream.resolve()
    out_dir = args.out_dir.resolve()
    out_dir.mkdir(parents=True, exist_ok=True)

    frontend_dir = upstream / "frontend"
    dist_dir = frontend_dir / "dist"
    index_html = dist_dir / "index.html"

    if args.rebuild_frontend or not index_html.exists():
        npm = shutil.which("npm.cmd" if os.name == "nt" else "npm") or shutil.which("npm")
        if not npm:
            sys.exit("Error: npm not found on PATH. Install Node.js to build the frontend.")
        if not (frontend_dir / "node_modules").exists():
            run([npm, "ci"], cwd=frontend_dir)
        run([npm, "run", "build"], cwd=frontend_dir)

    version = get_upstream_version(upstream)
    commit = get_git_commit(upstream)
    build_date = datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%d %H:%M:%S UTC")
    title = f"Payload Manager v{version} ({args.variant}, {commit}, built {build_date})"

    # Copy and substitute placeholders into out_dir so upstream/ stays untouched
    staged_index = out_dir / "index.html"
    index_text = index_html.read_text(encoding="utf-8").replace("[[TITLE_PLACEHOLDER]]", title)
    if args.variant == "PC":
        # PC-only UI tweaks (zero edits to upstream/; PS5 USB ELF stays untouched):
        # 1. Hide PS5-only Active Processes nav tab (desktop + mobile, language-independent).
        # 2. Hide PS5-only USB Storage section in Get Payloads (filters /mnt/usb; redundant on PC).
        # 3. Disable launching payloads on Dashboard cards in normal mode while keeping
        #    Favorite Edit mode (lucide-star) and Manage/Delete mode (lucide-trash-2) clickable.
        # Use rfind() because the singlefile JS bundle contains literal "</head>" strings inside JS.
        pc_style = (
            "<style>"
            "nav > div:has(svg.lucide-cpu) { display: none !important; } "
            "#usb-storage { display: none !important; } "
            ".glass-card.rounded-ps-xl:not(:has(svg.lucide-star)):not(:has(svg.lucide-trash-2)) > button.w-full.flex-1.pl-4.pr-3 { pointer-events: none; cursor: default; } "
            ".glass-card.rounded-ps-xl:not(:has(svg.lucide-star)):not(:has(svg.lucide-trash-2)):has(> button.w-full.flex-1.pl-4.pr-3):hover { border-color: rgba(255, 255, 255, 0.05) !important; background-color: transparent !important; }"
            "</style>\n"
        )
        pos = index_text.rfind("</head>")
        if pos != -1:
            index_text = index_text[:pos] + pc_style + index_text[pos:]
    elif args.variant == "USB":
        # PS5 USB Offline SSD UI tweaks (zero edits to upstream/; PC build stays untouched):
        # 1. Show a Cached Library (Offline SSD Mode) banner in Get Payloads and hide Refresh.
        # 2. Replace Install/Update buttons in Payload Detail with an offline "Install/Update via PC" notice.
        overlay_path = Path(__file__).resolve().parent.parent / "ps5" / "usb_offline_overlay.html"
        usb_overlay = overlay_path.read_text(encoding="utf-8")
        pos = index_text.rfind("</head>")
        if pos != -1:
            index_text = index_text[:pos] + usb_overlay + "\n" + index_text[pos:]
    staged_index.write_text(index_text, encoding="utf-8")

    staged_manifest = out_dir / "cache.appcache"
    manifest_src = dist_dir / "cache.appcache"
    if manifest_src.exists():
        staged_manifest.write_text(
            manifest_src.read_text(encoding="utf-8").replace("[[BUILD_DATE]]", build_date),
            encoding="utf-8",
        )
    else:
        staged_manifest.write_text("CACHE MANIFEST\n", encoding="utf-8")

    # Download CA bundle once into out_dir (matching upstream/Makefile)
    cacert_path = out_dir / "cacert.pem"
    if not cacert_path.exists():
        print("+ Downloading CA bundle from https://curl.se/ca/cacert.pem", flush=True)
        urllib.request.urlretrieve("https://curl.se/ca/cacert.pem", cacert_path)

    gen_assets = upstream / "tools" / "gen_assets.py"
    assets = [
        (staged_index, out_dir / "assets_index_html.h", "index_html"),
        (staged_manifest, out_dir / "assets_cache_appcache.h", "cache_appcache"),
        (dist_dir / "favicon.svg", out_dir / "assets_favicon_svg.h", "favicon_svg"),
        (dist_dir / "icon.png", out_dir / "assets_icon_png.h", "icon_png"),
        (cacert_path, out_dir / "assets_cacert_pem.h", "cacert_pem"),
    ]

    for src, dst, name in assets:
        if not dst.exists() or src.stat().st_mtime > dst.stat().st_mtime:
            run([sys.executable, str(gen_assets), str(src), str(dst), name])

    print(f"Generated all embedded asset headers in {out_dir}")


if __name__ == "__main__":
    main()
