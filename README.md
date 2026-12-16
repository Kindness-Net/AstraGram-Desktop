<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset=".github/assets/hero-en-dark.webp">
    <source media="(prefers-color-scheme: light)" srcset=".github/assets/hero-en-light.webp">
    <img src=".github/assets/hero-en-light.webp" width="100%" alt="AstraGram — Native system glass, standalone cover player, and desktop Secret Chats">
  </picture>
</p>

<p align="center">
  <a href="https://github.com/Kindness-Net/AstraGram-Desktop/releases/latest"><img alt="Latest release" src="https://img.shields.io/github/v/release/Kindness-Net/AstraGram-Desktop?style=flat&amp;label=Release&amp;logo=github&amp;logoColor=white&amp;labelColor=0F172A&amp;color=246BCE"></a>
  <a href="https://github.com/Kindness-Net/AstraGram-Desktop/releases"><img alt="Total release downloads" src="https://img.shields.io/github/downloads/Kindness-Net/AstraGram-Desktop/total?style=flat&amp;label=Downloads&amp;labelColor=0F172A&amp;color=0284C7"></a>
  <a href="#star-history"><img alt="GitHub stars and star history" src="https://img.shields.io/github/stars/Kindness-Net/AstraGram-Desktop?style=flat&amp;label=Stars&amp;labelColor=0F172A&amp;color=3B82F6"></a>
  <a href="https://github.com/Kindness-Net/AstraGram-Desktop/forks"><img alt="GitHub forks" src="https://img.shields.io/github/forks/Kindness-Net/AstraGram-Desktop?style=flat&amp;label=Forks&amp;labelColor=0F172A&amp;color=4F46E5"></a>
  <a href="LICENSE"><img alt="GNU GPL v3 or later" src="https://img.shields.io/badge/License-GPL--3.0%2B-334155?style=flat&amp;labelColor=0F172A"></a>
</p>

<p align="center">
  <strong><a href="#download">↓ Download</a></strong> ·
  <a href="#highlights">Highlights</a> ·
  <a href="#interface-preview">Preview</a> ·
  <a href="#building-from-source">Build</a> ·
  <a href=".github/CHANGELOG.md">Changelog</a> ·
  <a href="README.zh-CN.md">简体中文</a>
</p>

<br>

> **AstraGram** is an unofficial cross-platform desktop client built on [Telegram Desktop](https://github.com/telegramdesktop/tdesktop) and [AyuGram](https://github.com/AyuGram/AyuGramDesktop). It pairs Mica and Acrylic window backgrounds on Windows 11, macOS, and supported Linux desktops with a standalone cover player, desktop Secret Chats, and fine-grained interface craft.

<br>

## Highlights

<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset=".github/assets/bento-en-dark.webp">
    <source media="(prefers-color-scheme: light)" srcset=".github/assets/bento-en-light.webp">
    <img src=".github/assets/bento-en-light.webp" width="100%" alt="AstraGram highlights: native system glass, standalone cover player, Secret Chats and Streamer Mode, Message Shot and CJK auto-spacing">
  </picture>
</p>

<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset=".github/assets/motion-en-dark.gif">
    <source media="(prefers-color-scheme: light)" srcset=".github/assets/motion-en-light.gif">
    <img src=".github/assets/motion-en-light.gif" width="100%" alt="Live appearance preview showing avatar corners, bubble corners, and native window materials">
  </picture>
</p>

## Interface Preview

Running live on Windows 11 with **Acrylic** glass, unified MingCute iconography, and the floating compose capsule:

<p align="center">
  <img src=".github/assets/preview-acrylic.webp" width="100%" alt="Windows 11 Acrylic window with folders, chat list, messages, and contact details">
</p>

<details>
<summary><strong>More live screenshots</strong> — Mica backdrop &amp; Two-column AstraGram Preferences</summary>

<br>

**Mica backdrop** — softer ambient tinting suited for extended reading sessions.

<img src=".github/assets/preview-mica.webp" width="100%" alt="The same conversation with the Windows 11 Mica backdrop">

**Two-column preferences** — searchable AstraGram controls alongside JSON configuration export &amp; import.

<img src=".github/assets/preview-settings.webp" width="100%" alt="Settings categories on the left and AstraGram preferences and transfer options on the right">

</details>

## Feature Overview

Open **Settings → AstraGram Preferences** and search for any option. Most changes take effect immediately; AstraGram prompts automatically whenever a restart is required.

| Area | Capabilities |
| --- | --- |
| **Appearance & Glass** | Mica and Acrylic on Windows 11, macOS, and supported Linux desktops, MingCute icons, avatar &amp; bubble radius / tails, Pure White / Black &amp; `.tdesktop-theme` visual grid |
| **Chats & Workflow** | On-device folder rules, right-click chat preview, themed **Message Shot** cards, forum topic switcher, drag-reorderable drawer &amp; proxies, JSON transfer |
| **Privacy & Security** | Native desktop **Secret Chats** (key fingerprint check, self-destruct timer, 32 MB encrypted files), OS-level Streamer Mode, Ed25519 V2 signed updates |
| **Standalone Media** | Free-resizing cover-art player &amp; floating mini pill, in-window media viewer with scroll-wheel zoom, video cover inspection, context-menu cache cleanup |
| **Text & Emoji** | Automatic CJK–Latin spacing (skipping links, mentions &amp; code), Zalgo filtering, multi-engine translation, SHA-256 verified Apple / JoyPixels / One UI emoji |

<details>
<summary><strong>Expand full feature breakdown</strong></summary>

<br>

**Appearance & Themes**
- Choose Mica or Acrylic on Windows 11 and macOS. On Mac, both blur what's behind the active window. Turn either effect off to restore your saved chat wallpaper.
- Linux shows each effect when available. Mica uses colors from a local desktop wallpaper on KDE Plasma or GNOME. Acrylic uses the compositor’s background blur on Wayland or KWin’s blur effect on X11.
- Preview, apply, or remove local `.tdesktop-theme` files in the visual theme grid, with built-in Simple White and Simple Black themes, MingCute icons, circular file previews, and compact lists.
- Fine-tune avatar and bubble corner radii, toggle bubble tails and shadows, widen messages up to 4×, and scale stickers from 0.5× to 1.6×.
- Customize app title, sidebar logo (PNG / JPG / WebP / GIF), and monospace font, or hide unread counters in the taskbar and tray.
- Enable smooth scrolling, message fade-ins, jump markers (corner outline or bounce), and card or stacked notifications.

**Chats & Productivity**
- Right-click to preview chats without opening them; route chats into or out of folders using local rules for names, usernames, phone numbers, and latest messages.
- Select a range of messages and export themed cards via Message Shot; jump between forum threads via the topic switcher.
- Drag to reorder the side drawer or proxy list; hide folder counters, All Chats, stories, similar channels, and infrequent buttons under More.
- Quick-forward, repeat with or without quotes, mention by user ID, record voice and video messages from the attach menu, and enable send confirmations.
- Show seconds, message IDs, peer IDs, and data center IDs; customize edited markers, export selected categories to JSON, and inspect a diff report before importing.

**Privacy & Security**
- Open Secret Chats directly from the desktop chat list, verify visual encryption keys, configure self-destruct timers, and send encrypted attachments up to 32 MB.
- Enable per-account Streamer Mode on Windows and macOS from the drawer or tray to request OS-level screen-capture exclusion for main and child windows.
- Automatic updates validate Ed25519 V2 signed manifests and verify packages before installation.

**Media & Typography**
- Morph the standalone player between a resizable cover-art window and a floating mini capsule while switching conversations.
- Inspect photos and videos inside the chat window with scroll-wheel zoom, inspect video covers, and delete downloaded local files from the context menu.
- Auto-space CJK text next to Latin letters and digits on send, edit, or receipt (skipping `@mentions`, URLs, emails, and code blocks), plus stacked combining-mark filtering.
- Switch between Telegram, Google, Yandex, and OS translation; download Apple, JoyPixels, or Samsung One UI emoji packs on demand with SHA-256 verification, or import local color emoji fonts.

</details>

## Download

Visit **[Releases](https://github.com/Kindness-Net/AstraGram-Desktop/releases/latest)**, expand **Assets**, and match the archive suffix to your platform and CPU architecture. Extract and run — no installer required.

| Platform | x64 (Intel / AMD) | ARM64 (Apple Silicon / ARM) |
| --- | --- | --- |
| **Windows** | `win-x64.zip` | `win-arm64.zip` |
| **macOS** | `macos-x64.zip` | `macos-arm64.zip` |
| **Linux** | `linux-x64.zip` | `linux-arm64.zip` |

<a name="-building-from-source"></a>

## Building from Source

AstraGram is built with **C++20** and **Qt 6**. Expand your platform below for prerequisites and commands.

<details>
<summary><strong>Windows</strong> — Visual Studio 2026 (MSVC v145) · Python · <code>prebuild.py</code> / <code>build.py</code></summary>

<br>

**Prerequisites**
- **Visual Studio 2026** (Community is fine) with **Desktop development with C++**, including the **v145** toolset (`MSVC 14.52.37025` or later), ATL/MFC headers, and CMake.
- **Windows 10 SDK** `10.0.26100.0` or later.
- [Python](https://www.python.org/downloads/) 3.10+, [Git](https://git-scm.com/download/win), and ~60 GB free disk space (~10 GB for cached dependencies).

```bash
git clone --recursive https://github.com/Kindness-Net/AstraGram-Desktop
cd AstraGram-Desktop

# One-time: build third-party dependencies (cached under build/tmp)
python scripts/prebuild.py
python scripts/prebuild.py --list    # inspect all dependency stages

# Build the application
python scripts/build.py              # Release (default)
python scripts/build.py --dev        # Debug
python scripts/build.py --dev --pdb  # Debug with full PDB (toggling recompiles everything)
python scripts/build.py --jobs 8     # adjust parallelism (default: 12, range: 1–128)
```

Output lands in `build/AstraGram-v<version>-win-<arch>-{release|dev}/`. Add `--pack` to create `build/AstraGram-v<version>-win-<arch>.zip`, or `--clean-pack` to clear `tdata` and logs beforehand.

- Re-run `prebuild.py` only when dependency recipes or toolchain inputs change; day-to-day edits only need `build.py`.
- Public test API credentials are used by default; pass `--api-id` / `--api-hash` to supply your own.
- Local configure-time patches are applied to the `cmake` submodule by `scripts/build_support/cmake_patch.py`, so Git showing modifications there is expected.

</details>

<details>
<summary><strong>Linux (Docker)</strong> — Rocky Linux 8 container · Qt 6.12.0</summary>

<br>

The reference Linux build uses the same Rocky Linux 8 container as CI. Requires [Docker Engine](https://docs.docker.com/engine/install/) 20+, [Poetry](https://python-poetry.org/docs/#installation), Python 3.8+, and ~60 GB free space (~20 GB for the dependency image).

```bash
git clone --recursive https://github.com/Kindness-Net/AstraGram-Desktop
cd AstraGram-Desktop/Telegram/build/docker/centos_env

# Generate a Release Dockerfile (empty DEBUG= and LTO= disable those flags)
poetry install
DEBUG= LTO= poetry run gen_dockerfile > Dockerfile

# Build the dependency image (first run takes ~1–2 hours)
docker build -t astragram:centos_env .

cd ../../../..

docker run --rm \
  -v "$PWD":/usr/src/tdesktop \
  -e CONFIG=Release \
  astragram:centos_env \
  /usr/src/tdesktop/Telegram/build/docker/centos_env/build.sh \
  -D CMAKE_CONFIGURATION_TYPES=Release \
  -D TDESKTOP_API_ID=2040 \
  -D TDESKTOP_API_HASH=b18441a1ff607e10a989891a5462e627
```

The binary lands in `out/Release/AstraGram`. Re-run the `docker run` command for incremental rebuilds.

</details>

<details>
<summary><strong>macOS</strong> — Xcode 14+ · Homebrew · Native Qt 6.12.0</summary>

<br>

Dependencies are built natively (Qt 6.12.0 Release) into `Libraries/` alongside the checkout. Requires Xcode 14+, [Homebrew](https://brew.sh), Python 3, and ~40 GB free disk space.

```bash
brew install automake libtool meson nasm ninja pkg-config
sudo xcode-select -s /Applications/Xcode.app/Contents/Developer

git clone --recursive https://github.com/Kindness-Net/AstraGram-Desktop
cd AstraGram-Desktop

# One-time: build dependencies (omit 'silent' for verbose logs)
./Telegram/build/prepare/mac.sh silent

cd Telegram
./configure.sh \
  -D CMAKE_CONFIGURATION_TYPES=Release \
  -D TDESKTOP_API_ID=2040 \
  -D TDESKTOP_API_HASH=b18441a1ff607e10a989891a5462e627 \
  -D CMAKE_XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED=NO
cmake --build ../out --config Release --parallel
```

The bundle lands in `out/Release/AstraGram.app`. Dependencies only need rebuilding when submodule pointers or `Telegram/build/version` change.

</details>

<details>
<summary><strong>Developer Workflow, Local-IPC Debug &amp; Repository Layout</strong></summary>

<br>

AstraGram is built for fast edit-to-visual-verification loops from the terminal:

- **Single Specification**: See [`AGENTS.md`](AGENTS.md) (imported by `CLAUDE.md`) for module boundaries, threading rules, build entrypoints, and verification rules.
- **Synced Skill Packages**: `.codex/skills/` (primary) and `.claude/skills/` (mirror) provide `app-debug`, `code-style`, `upstream-sync`, `translation`, `version-bump`, `commit`, `pull-request`, `git-push`, `issue-reply`, and `privacy-review`.
- **Local-IPC Debug Server & Offline Simulation**: Compiled strictly under `_DEBUG` (absent from Release builds; zero TCP ports), using per-user local IPC with LF-delimited UTF-8 JSON and OS peer-PID/UID verification.

```bash
python scripts/build.py --dev
python .codex/skills/app-debug/scripts/cli.py app.start --no-focus --offline --profile simulation + simulation.enter
python .codex/skills/app-debug/scripts/cli.py settings.set avatarCorners 8 + screenshot.take
python .codex/skills/app-debug/scripts/cli.py app.stop
```

```text
scripts/                   prebuild.py, build.py, V2 update signing & checks
Telegram/
  SourceFiles/extras/      AstraGram additions — features/, ui/, data/, debug/, utils/
  SourceFiles/…            upstream Telegram Desktop source
  lib_ui, lib_tl, codegen  forked submodules (other lib_* modules are upstream read-only)
.github/
  assets/                  README visual assets, GIFs & live screenshots
  upstream.json            adapted official baseline & sync rules
  CHANGELOG.md             release notes for the current version
  workflows/               multi-platform build, signing & release pipelines
AGENTS.md                  unified engineering specification (imported by CLAUDE.md)
.codex/, .claude/          synced skill packages for AI coding assistants
```

</details>

## Star History

<p align="center">
  <a href="https://www.star-history.com/?repos=Kindness-Net%2FAstraGram-Desktop&amp;type=date&amp;legend=top-left">
    <picture>
      <source media="(prefers-color-scheme: dark)" srcset="https://api.star-history.com/chart?repos=Kindness-Net/AstraGram-Desktop&amp;type=date&amp;theme=dark&amp;legend=top-left">
      <source media="(prefers-color-scheme: light)" srcset="https://api.star-history.com/chart?repos=Kindness-Net/AstraGram-Desktop&amp;type=date&amp;theme=light&amp;legend=top-left">
      <img alt="GitHub stars over time for AstraGram Desktop" src="https://api.star-history.com/chart?repos=Kindness-Net/AstraGram-Desktop&amp;type=date&amp;theme=light&amp;legend=top-left" width="100%">
    </picture>
  </a>
</p>

## Acknowledgements & License

- **[re-zero001/AyuGramDesktop](https://github.com/re-zero001/AyuGramDesktop)** — the direct upstream foundation of this repository.
- **[AyuGram](https://github.com/AyuGram/AyuGramDesktop)** — the AyuGram lineage and customization work.
- **[Telegram Desktop](https://github.com/telegramdesktop/tdesktop)** — the official cross-platform client powering the family.
- **[LINUX DO](https://linux.do/)** — the community for ongoing support, feedback, and discussion.

Licensed under **[GNU GPL v3](https://www.gnu.org/licenses/gpl-3.0.html)** or later. See [`LICENSE`](LICENSE) for full terms and [`LEGAL`](LEGAL) for third-party notices.

---

<div align="center">

### Support AstraGram

If AstraGram upgrades your desktop experience, consider leaving a **Star** — it helps more people discover the project.<br>
You can also support ongoing maintenance and AI token costs via Afdian. Donations are always optional and never gate features.

<br>

<a href="https://github.com/KiritoXDone">
  <img src="https://avatars.githubusercontent.com/u/58523182?v=4&amp;s=192" width="76" height="76" alt="KiritoXDone">
</a>

**[KiritoXDone](https://github.com/KiritoXDone)**

<br>

[![Support on Afdian](https://img.shields.io/badge/Support%20on-Afdian-7C3AED?style=for-the-badge)](https://afdian.com/a/KiritoXD)
&nbsp;
[![Join Telegram Channel](https://img.shields.io/badge/Telegram-Channel-246BCE?style=for-the-badge&logo=telegram&logoColor=white)](https://t.me/MaterialDesign3)

</div>
