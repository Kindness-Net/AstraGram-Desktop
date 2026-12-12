<p align="center">
  <img src=".github/assets/desktop-en.webp" width="100%" alt="AstraGram, a third-party Telegram desktop client with a floating music player">
</p>

<p align="center">
  <a href="https://github.com/Kindness-Net/AstraGram-Desktop/releases/latest"><img alt="Latest release" src="https://img.shields.io/github/v/release/Kindness-Net/AstraGram-Desktop?style=flat&amp;label=Release&amp;logo=github&amp;labelColor=162C4B&amp;color=226ACF"></a>
  <a href="https://github.com/Kindness-Net/AstraGram-Desktop/releases"><img alt="Total release downloads" src="https://img.shields.io/github/downloads/Kindness-Net/AstraGram-Desktop/total?style=flat&amp;label=Downloads&amp;labelColor=162C4B&amp;color=08799C"></a>
  <a href="LICENSE"><img alt="GNU GPL v3 or later" src="https://img.shields.io/badge/License-GPL--3.0%2B-6553B1?style=flat&amp;labelColor=162C4B"></a>
  <a href="#star-history"><img alt="GitHub stars and star history" src="https://img.shields.io/github/stars/Kindness-Net/AstraGram-Desktop?style=flat&amp;label=Stars&amp;labelColor=162C4B&amp;color=885517"></a>
  <a href="https://github.com/Kindness-Net/AstraGram-Desktop/forks"><img alt="GitHub forks" src="https://img.shields.io/github/forks/Kindness-Net/AstraGram-Desktop?style=flat&amp;label=Forks&amp;labelColor=162C4B&amp;color=276552"></a>
</p>

<p align="center">
  <strong><a href="https://github.com/Kindness-Net/AstraGram-Desktop/releases/latest">↓ Download</a></strong> ·
  <a href="#interface-preview">Preview</a> ·
  <a href="#astragram-features">Features</a> ·
  <a href="README.zh-CN.md">中文</a>
</p>

**AstraGram** is an unofficial client based on [Telegram Desktop](https://github.com/telegramdesktop/tdesktop) and [AyuGram](https://github.com/AyuGram/AyuGramDesktop). Use Mica or Acrylic on Windows 11 and Liquid Glass on macOS. Organize chats with local folder rules and open Secret Chats on your desktop.

<p align="center">
  <picture>
    <source media="(max-width: 640px)" srcset=".github/assets/corners-narrow-en.gif">
    <img src=".github/assets/corners-en.gif" width="100%" alt="Dragging the corner radius slider changes five avatars from circles to squares and rounded squares">
  </picture>
</p>

<p align="center">
  <picture>
    <source media="(max-width: 640px)" srcset=".github/assets/tour-narrow-en.webp">
    <img src=".github/assets/tour-wide-en.webp" width="100%" alt="Switch from album art to a floating mini player, or use Message Shot to save selected text and photos together.">
  </picture>
</p>

## Download

In **[Releases](https://github.com/Kindness-Net/AstraGram-Desktop/releases/latest)**, expand **Assets** and match the end of the ZIP filename to your platform below. Extract the archive and run AstraGram.

| Platform | x64 | ARM64 |
| --- | --- | --- |
| Windows | `win-x64.zip` | `win-arm64.zip` |
| macOS | `macos-x64.zip` | `macos-arm64.zip` |
| Linux | `linux-x64.zip` | `linux-arm64.zip` |

Choose **x64** for Intel or AMD and **ARM64** for Apple silicon.

[Changelog](.github/CHANGELOG.md) · [Build from source](#building-from-source) · [Telegram channel](https://t.me/MaterialDesign3)

## Interface Preview

The illustrations above use sample chats. Expand either section for screenshots from Windows 11.

<details>
<summary><strong>Chat window</strong> · Acrylic and Mica</summary>

**Acrylic** lets desktop colors show through the chat list and conversation. The compose bar groups attachments, text input, and the send button.

<img alt="Windows 11 Acrylic window with folders, chat list, messages, and contact details" src=".github/assets/preview-acrylic.webp" width="100%">

**Mica** gives the same conversation a more subdued backdrop.

<img alt="The same conversation with the Windows 11 Mica backdrop" src=".github/assets/preview-mica.webp" width="100%">

</details>

<details>
<summary><strong>Two-column settings</strong> · Search, import, and export</summary>

<img alt="Settings categories on the left and AstraGram preferences and transfer options on the right" src=".github/assets/preview-settings.webp" width="100%">

</details>

## AstraGram Features

Open **Settings → AstraGram Preferences** and search for an option. Most changes take effect immediately. AstraGram prompts you when a restart is needed.

<details>
<summary><strong>Appearance</strong> · Window materials, avatars, bubbles, and themes</summary>

- Choose Mica or Acrylic on Windows 11 and Liquid Glass on macOS. Turning off the material restores your saved wallpaper.
- Preview, apply, or remove local `.tdesktop-theme` files in the theme grid. Simple White and Simple Black are built in. The interface uses MingCute icons, circular file previews, and compact file lists.
- Adjust avatar and bubble corners, toggle bubble tails and shadows, widen messages up to 4×, and resize stickers from 0.5× to 1.6×.
- Set the app name, sidebar logo, and monospace font. Use a PNG, JPG, WebP, or GIF logo and hide unread badges in the taskbar or tray.
- Enable smooth scrolling and message fade-ins. Choose corner outlines or a bouncing marker when jumping to a message, and display notifications as cards or stacks.

</details>

<details>
<summary><strong>Chats</strong> · Previews, local folder rules, and Message Shot</summary>

- Right-click to preview a chat. Include or exclude chats from folders using on-device rules for names, usernames, phone numbers, and the latest message.
- Select a range of messages, choose a theme in Message Shot, then copy or save the image. Use the topic switcher to jump between forum discussions.
- Drag to reorder the side drawer or proxy list. Hide folder counters, All Chats, stories, similar channels, and unused buttons. Move less frequent actions under More.
- Forward quickly, repeat with or without a quote, and mention someone by user ID. Record voice and video messages from the attachment menu and enable send confirmations.
- Show seconds, message IDs, peer IDs, and data center numbers. Customize edited markers, export selected settings to JSON, and review changes before importing.

</details>

<details>
<summary><strong>Privacy</strong> · Desktop Secret Chats and Streamer Mode</summary>

- Open Secret Chats from the chat list, compare encryption keys, set self-destruct timers, and send encrypted attachments up to 32 MB.
- On Windows and macOS, turn on Streamer Mode per account from the drawer or tray. It asks the operating system to exclude the main window and child windows from screen capture.
- The updater checks the Ed25519 V2 signed manifest and verifies the downloaded package before installation.

</details>

<details>
<summary><strong>Media</strong> · Standalone player and in-window viewer</summary>

- Switch to a floating mini player or resize the expanded window from any edge or corner. Cover art, playback controls, and the playlist adapt to the window size.
- View photos and videos inside the chat window, zoom with the scroll wheel, inspect video covers, and delete downloaded files from the context menu.

</details>

<details>
<summary><strong>Text</strong> · CJK spacing, translation, and emoji</summary>

- Automatically space Chinese, Japanese, or Korean text next to Latin letters and digits on send, edit, or receipt. The formatter skips `@mentions`, links, email addresses, and code blocks. A separate filter removes stacked combining marks.
- Choose Telegram, Google, Yandex, or the operating system’s translation service.
- Download Apple, JoyPixels, or Samsung One UI emoji on demand with SHA-256 verification, or import a local color emoji font.

</details>

<a name="-building-from-source"></a>

## Building from Source

AstraGram uses C++20 and Qt. Expand your platform for prerequisites and build commands.

<details>
<summary><strong>Windows</strong> — Visual Studio 2026 (MSVC v145) · Python · <code>prebuild.py</code> / <code>build.py</code></summary>

<br>

**Prerequisites**

- **Visual Studio 2026** (Community is fine) with **Desktop development with C++**, including the **v145** toolset (`MSVC 14.52.37025` or later), ATL/MFC headers, and CMake.
- **Windows 10 SDK** `10.0.26100.0` or later.
- [Python](https://www.python.org/downloads/) 3.10+ and [Git](https://git-scm.com/download/win).
- ~60 GB free disk space (~10 GB for cached dependencies, the rest for build intermediates and output).

```bash
git clone --recursive https://github.com/Kindness-Net/AstraGram-Desktop
cd AstraGram-Desktop

# One-time: build the third-party dependency stack (cached under build/tmp)
python scripts/prebuild.py
python scripts/prebuild.py --list    # inspect all dependency stages first

# Build the application
python scripts/build.py              # Release (default)
python scripts/build.py --dev        # Debug
python scripts/build.py --dev --pdb  # Debug with full PDB (toggling recompiles everything)
python scripts/build.py --jobs 8     # adjust parallelism (default: 12, range: 1–128)
```

Output lands in `build/AstraGram-v<version>-win-<arch>-{release|dev}/`. Add `--pack` to produce `build/AstraGram-v<version>-win-<arch>.zip`, or `--clean-pack` to clear runtime leftovers (`tdata`, logs) before packing.

- `prebuild.py` only rebuilds stages whose recipes or toolchain inputs change; day-to-day edits only need `build.py`.
- Public test API credentials are used by default; pass `--api-id` / `--api-hash` to supply your own.
- The `cmake` submodule is upstream `desktop-app/cmake_helpers`; local patches are applied at configure time by `scripts/build_support/cmake_patch.py`, so Git showing modified content in that submodule is expected.

</details>

<details>
<summary><strong>Linux (Docker)</strong> — Rocky Linux 8 container · Qt 6.12.0</summary>

<br>

The reference Linux build runs inside the same Rocky Linux 8 container used by CI, independent of your host distribution.

**Prerequisites**: [Docker Engine](https://docs.docker.com/engine/install/) 20+, [Poetry](https://python-poetry.org/docs/#installation), Python 3.8+, and ~60 GB free disk space (~20 GB for the dependency image).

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

Dependencies are built natively (Qt 6.12.0, Release) into `Libraries/` alongside the checkout.

**Prerequisites**: Xcode 14+, [Homebrew](https://brew.sh), Python 3 (from `xcode-select --install`), and ~40 GB free disk space.

```bash
brew install automake libtool meson nasm ninja pkg-config
sudo xcode-select -s /Applications/Xcode.app/Contents/Developer

git clone --recursive https://github.com/Kindness-Net/AstraGram-Desktop
cd AstraGram-Desktop

# One-time: build dependencies (omit 'silent' for verbose output)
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
<summary><strong>Project conventions, debug commands, and offline simulation</strong></summary>

AstraGram is engineered so both humans and coding assistants can move from a code edit to a visually verified build without leaving the terminal.

- **Single Specification**: Start with [`AGENTS.md`](AGENTS.md) (`CLAUDE.md` imports it directly) for module boundaries, threading rules, build entrypoints, and verification rules.
- **Synced Skill Packages**: `.codex/skills/` (primary) and `.claude/skills/` (verified mirror) package repeatable agent workflows — `app-debug`, `code-style`, `upstream-sync`, `translation`, `version-bump`, `commit`, `pull-request`, `git-push`, `issue-reply`, and `privacy-review`.
- **Local-IPC Debug Server & Offline Simulation**: Compiled strictly under `_DEBUG` (absent from Release builds; opens zero TCP ports). Communicates over per-user local IPC — Windows named pipe, Linux abstract Unix socket, or macOS private Unix socket — with LF-delimited UTF-8 JSON and OS peer-PID/UID verification.

```bash
python scripts/build.py --dev
python .codex/skills/app-debug/scripts/cli.py app.start --no-focus --offline --profile simulation + simulation.enter
python .codex/skills/app-debug/scripts/cli.py settings.set avatarCorners 8 + screenshot.take
python .codex/skills/app-debug/scripts/cli.py app.stop
```

</details>

<details>
<summary><strong>Repository Layout</strong></summary>

```text
scripts/                   prebuild.py, build.py, V2 update signing & checks
Telegram/
  SourceFiles/extras/      AstraGram additions — features/, ui/, data/, debug/, utils/
  SourceFiles/…            upstream Telegram Desktop source
  lib_ui, lib_tl, codegen  forked submodules (other lib_* modules are upstream read-only)
.github/
  assets/                  README illustrations and screenshots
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
      <img alt="GitHub stars over time for AstraGram Desktop" src="https://api.star-history.com/chart?repos=Kindness-Net/AstraGram-Desktop&amp;type=date&amp;theme=light&amp;legend=top-left" width="100%">
    </picture>
  </a>
</p>

## Acknowledgements

- **[re-zero001/AyuGramDesktop](https://github.com/re-zero001/AyuGramDesktop)** — the direct upstream foundation of this repository.
- **[AyuGram](https://github.com/AyuGram/AyuGramDesktop)** — the AyuGram lineage and customization work.
- **[Telegram Desktop](https://github.com/telegramdesktop/tdesktop)** — the official cross-platform client powering the family.
- **[LINUX DO](https://linux.do/)** — the community for ongoing support, feedback, and discussion.

## License

Licensed under [GNU GPL v3](https://www.gnu.org/licenses/gpl-3.0.html) or later. See [`LICENSE`](LICENSE) for the full text and [`LEGAL`](LEGAL) for third-party notices.

---

<div align="center">

### Support AstraGram

If AstraGram upgrades your desktop experience, consider leaving a **Star** — it helps more people discover the project.<br>
You can also support ongoing development and AI token costs via Afdian. Donations are always optional and never gate features.

<br>

<a href="https://github.com/KiritoXDone">
  <img src="https://avatars.githubusercontent.com/u/58523182?v=4&amp;s=192" width="84" height="84" alt="KiritoXDone">
</a>

**[KiritoXDone](https://github.com/KiritoXDone)**

[![Support on Afdian](https://img.shields.io/badge/Support%20on-Afdian-946CE6?style=for-the-badge)](https://afdian.com/a/KiritoXD)
[![Join Telegram Channel](https://img.shields.io/badge/Telegram-Channel-246BCE?style=for-the-badge&logo=telegram&logoColor=white)](https://t.me/MaterialDesign3)

</div>
