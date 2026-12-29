<p align="center">
  <img src="https://raw.githubusercontent.com/itsPLK/ps5-payload-manager/main/assets/icon0.png" width="128" />
</p>
<h1 align="center">PS5 Payload Manager — PC & Offline SSD Edition</h1>

<p align="center">
  Run <a href="https://github.com/itsPLK/ps5-payload-manager">itsPLK/ps5-payload-manager</a> natively on <strong>Windows, macOS, or Linux</strong> to manage payloads directly on an external SSD, paired with a companion <strong>PS5 USB ELF</strong> (<code>pldmgr-usb.elf</code>) that runs everything straight off the SSD on an offline PS5.
</p>

<p align="center">
  <img src="https://raw.githubusercontent.com/itsPLK/ps5-payload-manager/main/pldmgr_screenshot.png" width="600" />
</p>

## Why This Exists
The original [PS5 Payload Manager](https://github.com/itsPLK/ps5-payload-manager) is designed to run on a networked PS5 and download/manage payloads into internal storage (`/data/pldmgr`).

If you keep your PS5 **completely offline**, you normally can't browse repositories, download payload updates, or cache repository icons from the console itself. This project solves that without forking or rewriting the app:

1. **Manage on your PC (`pldmgr-pc`):** Run the exact same Payload Manager web dashboard on Windows, macOS, or Linux and point it at your external SSD (e.g., `E:\pldmgr` or `/Volumes/PS5SSD/pldmgr`). Download payloads, update them, cache icons, and configure your Autoload sequence, Favorites, Custom Repositories, and Settings directly onto the SSD.
2. **Run directly off the SSD on your offline PS5 (`pldmgr-usb.elf`):** Unplug the SSD from your PC, plug it into your PS5, and launch the companion `pldmgr-usb.elf`. It automatically locates your `pldmgr/` folder across `/mnt/usb0`–`/mnt/usb7` and reads all managed payloads, metadata, icons, `autoload.txt`, `favorites.txt`, and `pldmgr_config.txt` directly from the SSD—**no copying to internal `/data/pldmgr` required**.

## Features
- **100% Upstream Parity:** Built directly from an unmodified [`itsPLK/ps5-payload-manager`](https://github.com/itsPLK/ps5-payload-manager) Git submodule—every UI improvement, translation, repository feature, and bug fix comes straight from upstream.
- **Cross-Platform PC App:** Native builds for **Windows**, **macOS**, and **Linux** (with the PS5-only *Active Processes* tab hidden on PC).
- **Zero-Copy Offline PS5 Workflow:** Companion `pldmgr-usb.elf` automatically detects your `pldmgr/` SSD across `/mnt/usb0`–`/mnt/usb7` instead of using internal `/data/pldmgr`.
- **Automatic Version Sync & In-App Updates:** GitHub Actions checks daily for new [`itsPLK/ps5-payload-manager`](https://github.com/itsPLK/ps5-payload-manager/releases) releases, updates the submodule, and publishes matching `vX.Y.Z` releases for all 4 binaries (with `checksums.txt`). Clicking **Update** on Payload Manager in `pldmgr-pc` automatically updates both `pldmgr-pc` and `pldmgr-usb.elf` on your SSD—including any existing copy in the SSD's `ps5_autoloader/` (or `ps5_autoloader_<TITLE_ID>/`) folder, so your autoloader launches the new version directly.

## Quick Start

### 1. Manage Payloads on Your PC (Targeting Your SSD)
Download the latest `pldmgr-pc` binary for your OS from the [Releases](../../releases) page (or build from source below). You can either place it at the root of your external SSD and run it directly (it defaults to `./pldmgr`), or pass `--data-dir` to point at the `pldmgr` folder on your SSD:

```powershell
# Windows (replace E: with your SSD drive letter)
.\pldmgr-pc-windows-x64.exe --data-dir E:\pldmgr
```
```bash
# macOS
./pldmgr-pc-macos --data-dir /Volumes/PS5SSD/pldmgr

# Linux
./pldmgr-pc-linux-x64 --data-dir /mnt/ps5ssd/pldmgr
```

Your browser will automatically open `http://127.0.0.1:8084`. Use the dashboard to:
- Browse and install/update payloads from the official repository or custom repositories.
- Configure your **Autoload** sequence, **Favorites**, and **Settings** (all saved directly to the SSD for the PS5).

### 2. Run on Your Offline PS5 (`pldmgr-usb.elf`)
Download `pldmgr-usb.elf` from the [Releases](../../releases) page and use it with your preferred autoloader—just like upstream's `pldmgr.elf`:

[Y2JB](https://github.com/itsPLK/ps5-y2jb-autoloader) | [BD-JB](https://github.com/itsPLK/ps5-bdjb-autoloader) | [Lua](https://github.com/itsPLK/ps5-lua-autoloader)

1. Place `pldmgr-usb.elf` into your autoloader's `autoload` directory and list `pldmgr-usb.elf` in your `autoload.txt` (or send it manually to port `9021`).
2. Plug your external SSD into any USB port on your PS5.
3. Launch Payload Manager—it automatically scans `/mnt/usb0`–`/mnt/usb7` to find your `pldmgr/` folder and loads everything directly from the SSD.

## How Upstream Updates Stay Conflict-Free
`upstream/` is an **unmodified Git submodule** pointing to [itsPLK/ps5-payload-manager](https://github.com/itsPLK/ps5-payload-manager):
- **Zero edits** are ever made inside `upstream/`.
- `host/include/pldmgr.h` shadows `upstream/include/pldmgr.h` via `#include_next` to override only the storage path macros (`PLDMGR_DATA_DIR_STR`), automatically inheriting `MENU_VERSION` and all routes/constants.
- `host/main_pc.c` and `host/ps5_stubs.c` replace only the PS5-only `.c` files at link time for the PC build.
- `ps5/build_usb_elf.sh` compiles upstream's C sources using upstream's `Dockerfile.sdk` together with `ps5/usb_storage.c` for automatic `/mnt/usb0`–`/mnt/usb7` detection.

To sync manually to the latest upstream release:
```bash
python3 tools/sync_upstream.py --commit
```

## Building from Source

Clone with submodules:
```bash
git clone --recursive https://github.com/fsmirne/ps5-payload-manager-pc.git
cd ps5-payload-manager-pc
```

### Windows (WinLibs MinGW-w64 or MSYS2 UCRT64)
Requires CMake, Ninja, GCC (MinGW-w64), Python 3, and Node.js. If `libmicrohttpd` and `libcurl` are not already installed via MSYS2, CMake automatically fetches and builds them (using Windows Schannel for TLS).
```powershell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

### macOS
```bash
brew install cmake ninja pkg-config libmicrohttpd curl node python3
export PKG_CONFIG_PATH="$(brew --prefix curl)/lib/pkgconfig:$(brew --prefix libmicrohttpd)/lib/pkgconfig"
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

### Linux (Debian/Ubuntu)
```bash
sudo apt-get install cmake ninja-build pkg-config libmicrohttpd-dev libcurl4-openssl-dev nodejs npm python3
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

### Companion PS5 USB ELF (requires Docker)
```bash
bash ps5/build_usb_elf.sh
# Output: dist/pldmgr-usb.elf
```

## Upstream Documentation & Community
For full details on Payload Manager features, see the upstream repository:
- **Upstream Project:** [itsPLK/ps5-payload-manager](https://github.com/itsPLK/ps5-payload-manager)
- **Custom Repositories Guide:** [CUSTOM_REPOSITORIES.md](https://github.com/itsPLK/ps5-payload-manager/blob/main/CUSTOM_REPOSITORIES.md)
- **Translations:** [TRANSLATIONS.md](https://github.com/itsPLK/ps5-payload-manager/blob/main/TRANSLATIONS.md)
- **Donations (Support the Original Author):** [DONATE.md](https://github.com/itsPLK/ps5-payload-manager/blob/main/DONATE.md)

## Credits
- **[itsPLK](https://github.com/itsPLK)** — creator and maintainer of [PS5 Payload Manager](https://github.com/itsPLK/ps5-payload-manager) and the official `ps5-payloads-mirror` repository.
- **[John Törnblom](https://github.com/john-tornblom)** — for the [PS5 Payload SDK](https://github.com/ps5-payload-dev/sdk).
- **[All upstream contributors](https://github.com/itsPLK/ps5-payload-manager/graphs/contributors)** and the PS5 homebrew community.
