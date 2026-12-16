<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset=".github/assets/hero-zh-dark.webp">
    <source media="(prefers-color-scheme: light)" srcset=".github/assets/hero-zh-light.webp">
    <img src=".github/assets/hero-zh-light.webp" width="100%" alt="AstraGram — 原生系统玻璃质感、独立封面播放器与桌面端加密对话">
  </picture>
</p>

<p align="center">
  <a href="https://github.com/Kindness-Net/AstraGram-Desktop/releases/latest"><img alt="最新版本" src="https://img.shields.io/github/v/release/Kindness-Net/AstraGram-Desktop?style=flat&amp;label=Release&amp;logo=github&amp;logoColor=white&amp;labelColor=0F172A&amp;color=246BCE"></a>
  <a href="https://github.com/Kindness-Net/AstraGram-Desktop/releases"><img alt="累计下载量" src="https://img.shields.io/github/downloads/Kindness-Net/AstraGram-Desktop/total?style=flat&amp;label=Downloads&amp;labelColor=0F172A&amp;color=0284C7"></a>
  <a href="#star-history"><img alt="GitHub 星标与增长趋势" src="https://img.shields.io/github/stars/Kindness-Net/AstraGram-Desktop?style=flat&amp;label=Stars&amp;labelColor=0F172A&amp;color=3B82F6"></a>
  <a href="https://github.com/Kindness-Net/AstraGram-Desktop/forks"><img alt="GitHub 复刻数" src="https://img.shields.io/github/forks/Kindness-Net/AstraGram-Desktop?style=flat&amp;label=Forks&amp;labelColor=0F172A&amp;color=4F46E5"></a>
  <a href="LICENSE"><img alt="GNU GPL v3 或更新版本" src="https://img.shields.io/badge/License-GPL--3.0%2B-334155?style=flat&amp;labelColor=0F172A"></a>
</p>

<p align="center">
  <strong><a href="#下载">↓ 下载安装包</a></strong> ·
  <a href="#核心亮点">核心亮点</a> ·
  <a href="#实机预览">实机预览</a> ·
  <a href="#从源码构建">从源码构建</a> ·
  <a href=".github/CHANGELOG.md">更新日志</a> ·
  <a href="README.md">English</a>
</p>

<br>

> **AstraGram** 是基于 [Telegram Desktop](https://github.com/telegramdesktop/tdesktop) 与 [AyuGram](https://github.com/AyuGram/AyuGramDesktop) 打造的第三方跨平台桌面客户端。融合 Windows 11、macOS 和部分 Linux 桌面上的云母与亚克力窗口背景、独立封面播放器、桌面端加密对话与像素级界面调校，呈现更清透、顺手的日常通讯体验。

<br>

## 核心亮点

<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset=".github/assets/bento-zh-dark.webp">
    <source media="(prefers-color-scheme: light)" srcset=".github/assets/bento-zh-light.webp">
    <img src=".github/assets/bento-zh-light.webp" width="100%" alt="AstraGram 核心特性：原生玻璃材质、独立封面播放器、桌面端加密对话与防录屏、消息截图与中英文排版">
  </picture>
</p>

<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset=".github/assets/motion-zh-dark.gif">
    <source media="(prefers-color-scheme: light)" srcset=".github/assets/motion-zh-light.gif">
    <img src=".github/assets/motion-zh-light.gif" width="100%" alt="拖动头像圆角、气泡圆角与窗口材质，在聊天界面上实时预览变化">
  </picture>
</p>

## 实机预览

下方为 Windows 11 实机运行效果（启用 **Acrylic** 毛玻璃材质、MingCute 图标与底部胶囊输入栏）：

<p align="center">
  <img src=".github/assets/preview-acrylic.webp" width="100%" alt="Windows 11 上的 Acrylic 聊天窗口，含分组栏、会话列表、聊天区和联系人资料">
</p>

<details>
<summary><strong>查看更多实机截图</strong> — Mica 云母材质 &amp; 双栏 AstraGram 设置页</summary>

<br>

**Mica 云母材质** — 更柔和克制的背景透色，适合长时间专注阅读。

<img src=".github/assets/preview-mica.webp" width="100%" alt="同一聊天窗口使用 Windows 11 Mica 材质的效果">

**双栏设置页** — 左侧分类导航、右侧实时检索选项与 JSON 配置导入导出。

<img src=".github/assets/preview-settings.webp" width="100%" alt="左侧为设置分类，右侧为 AstraGram 设置和配置迁移入口">

</details>

## 功能一览

打开 **设置 → AstraGram 设置** 即可按关键词检索选项；绝大多数改动即时生效，需要重启时会自动提示。

| 维度 | 核心能力 |
| --- | --- |
| **外观与材质** | Windows 11、macOS 和部分 Linux 桌面上的云母与亚克力材质、MingCute 图标、头像/气泡圆角与尾巴控制、纯白/纯黑与 `.tdesktop-theme` 主题网格 |
| **会话与效率** | 本机智能分组规则、右键免打开预览、多条消息一键「消息截图」、话题快速切换、侧边菜单与代理拖拽排序、JSON 配置迁移 |
| **隐私与安全** | 桌面端原生 **Secret Chats**（密钥核验、阅后即焚、32 MB 加密附件）、Windows / macOS 系统级直播防录屏、Ed25519 V2 签名更新校验 |
| **独立媒体** | 可任意缩放的大封面独立播放器与悬浮迷你胶囊、聊天窗口内直接看图与滚轮缩放、视频封面查看、右键清理已下载文件 |
| **排版与表情** | 收发/编辑自动补齐中英文间距（自动跳过链接与代码块）、Zalgo 过滤、多引擎翻译、SHA-256 校验按需下载 Apple / JoyPixels / One UI 表情包 |

<details>
<summary><strong>展开全部细节与自定义选项</strong></summary>

<br>

**外观与主题**
- Windows 11 和 macOS 均可选择云母或亚克力。在 Mac 上，窗口处于前台时，两种材质都会模糊窗口后方的内容。关闭材质后自动恢复原有聊天壁纸。
- Linux 只显示当前桌面支持的材质。云母从 KDE Plasma 或 GNOME 的本地桌面壁纸取色，亚克力使用 Wayland 合成器或 X11 下 KWin 提供的背景模糊。
- 在主题网格中预览、应用或移除本地 `.tdesktop-theme` 文件，内置纯白与纯黑主题；全界面采用 MingCute 图标、圆形文件预览与紧凑列表。
- 精细调节头像与气泡圆角，切换气泡尾巴和阴影；宽消息倍率最高 4×，贴纸缩放支持 0.5×–1.6×。
- 自定义应用名、侧边栏图标（PNG / JPG / WebP / GIF）和等宽代码字体，可隐藏任务栏与托盘未读角标。
- 开启平滑滚动、新消息渐显、跳转高亮（四角描边 / 弹跳标记）及卡片或堆叠样式通知。

**聊天与效率**
- 右键免打开预览会话；在本机按名称、用户名、手机号或最后一条消息将会话自动归入或排除出分组。
- 连续选中多条消息，通过「消息截图」切换主题并直接复制或保存；论坛中可用话题面板快速跳转。
- 拖拽重排侧边菜单与代理列表；隐藏未读角标、全部聊天、动态、相似频道与低频按钮，将次要入口收纳进「更多」。
- 支持快速转发、复读或无引用复读、通过用户 ID 提及对方、附件菜单录制语音/视频消息以及发送前二次确认。
- 显示精确到秒的时间、消息 ID、会话 ID 与数据中心编号；支持自定义已编辑标记，按类别导出 JSON 配置并在导入前预览变更报告。

**隐私与安全**
- 在桌面端会话列表中直接使用加密对话，支持密钥图像核验、阅后即焚计时器以及最大 32 MB 加密附件。
- Windows 和 macOS 支持按账号在侧边菜单或托盘开启直播模式，向系统请求将主窗口与子窗口排除在屏幕采集之外。
- 自动更新采用 Ed25519 V2 签名清单，安装前自动校验下载包完整性。

**媒体与排版**
- 独立播放器可在大封面窗口与悬浮迷你胶囊之间自由切换，封面、控件与播放队列随窗口尺寸自适应。
- 在聊天主窗口内查看图片与视频，支持滚轮缩放、查看视频封面及右键删除本地缓存文件。
- 中日韩文字与拉丁字母/数字之间自动补空格（自动跳过 `@提及`、网址、邮箱和代码块），支持过滤堆叠组合字符。
- 在 Telegram、Google、Yandex 与系统翻译之间自由切换；按需下载并校验 Apple、JoyPixels、Samsung One UI 或本地彩色表情字体。

</details>

## 下载

前往 **[最新发布页](https://github.com/Kindness-Net/AstraGram-Desktop/releases/latest)**，展开 **Assets** 按系统与处理器架构选择压缩包，解压即可运行，无需安装。

| 系统 | x64（Intel / AMD） | ARM64（Apple Silicon / ARM） |
| --- | --- | --- |
| **Windows** | `win-x64.zip` | `win-arm64.zip` |
| **macOS** | `macos-x64.zip` | `macos-arm64.zip` |
| **Linux** | `linux-x64.zip` | `linux-arm64.zip` |

## 从源码构建

AstraGram 使用 **C++20** 与 **Qt 6** 构建。展开下方对应平台查看环境要求与完整命令。

<details>
<summary><strong>Windows</strong> — Visual Studio 2026 (MSVC v145) · Python · <code>prebuild.py</code> / <code>build.py</code></summary>

<br>

**环境要求**
- **Visual Studio 2026**（社区版即可），勾选「使用 C++ 的桌面开发」工作负载，包含 **v145** 工具集（`MSVC 14.52.37025` 或更新版本）、ATL/MFC 头文件与 CMake。
- **Windows 10 SDK** `10.0.26100.0` 或更新版本。
- [Python](https://www.python.org/downloads/) 3.10+ 与 [Git](https://git-scm.com/download/win)，以及约 60 GB 可用磁盘空间（依赖缓存约占 10 GB）。

```bash
git clone --recursive https://github.com/Kindness-Net/AstraGram-Desktop
cd AstraGram-Desktop

# 首次编译第三方依赖（缓存保存在 build/tmp）
python scripts/prebuild.py
python scripts/prebuild.py --list    # 查看完整依赖阶段列表

# 构建应用
python scripts/build.py              # Release 正式版（默认）
python scripts/build.py --dev        # Debug 调试版
python scripts/build.py --dev --pdb  # Debug 完整符号版（切换此项会全量重编）
python scripts/build.py --jobs 8     # 调整并发数（默认 12，范围 1–128）
```

产物输出至 `build/AstraGram-v<版本>-win-<架构>-{release|dev}/`。附加 `--pack` 可打包为 `build/AstraGram-v<版本>-win-<架构>.zip`；`--clean-pack` 会先清理 `tdata` 与日志再打包。

- 仅在依赖配方或工具链变化时重新运行 `prebuild.py`，日常开发只需运行 `build.py`。
- 默认使用公开测试 API 凭据，可通过 `--api-id` / `--api-hash` 传入自定义凭据。
- `cmake` 子模块配置时会由 `scripts/build_support/cmake_patch.py` 应用定制补丁，Git 显示修改属预期行为。

</details>

<details>
<summary><strong>Linux（Docker）</strong> — Rocky Linux 8 容器 · Qt 6.12.0</summary>

<br>

参考构建使用与 CI 一致的 Rocky Linux 8 容器环境，不依赖宿主机发行版。需要 [Docker Engine](https://docs.docker.com/engine/install/) 20+、[Poetry](https://python-poetry.org/docs/#installation)、Python 3.8+ 及约 60 GB 可用空间（镜像约占 20 GB）。

```bash
git clone --recursive https://github.com/Kindness-Net/AstraGram-Desktop
cd AstraGram-Desktop/Telegram/build/docker/centos_env

# 生成正式版 Dockerfile（空值表示不启用 DEBUG 与 LTO）
poetry install
DEBUG= LTO= poetry run gen_dockerfile > Dockerfile

# 首次构建依赖镜像（约需 1～2 小时）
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

产物保存在 `out/Release/AstraGram`，增量编译重复执行上述 `docker run` 命令即可。

</details>

<details>
<summary><strong>macOS</strong> — Xcode 14+ · Homebrew · 原生 Qt 6.12.0</summary>

<br>

依赖在本机原生编译（Qt 6.12.0 Release），输出至源码同级 `Libraries/`。需要 Xcode 14+、[Homebrew](https://brew.sh)、Python 3 及约 40 GB 可用空间。

```bash
brew install automake libtool meson nasm ninja pkg-config
sudo xcode-select -s /Applications/Xcode.app/Contents/Developer

git clone --recursive https://github.com/Kindness-Net/AstraGram-Desktop
cd AstraGram-Desktop

# 首次编译依赖（去掉 silent 可查看完整日志）
./Telegram/build/prepare/mac.sh silent

cd Telegram
./configure.sh \
  -D CMAKE_CONFIGURATION_TYPES=Release \
  -D TDESKTOP_API_ID=2040 \
  -D TDESKTOP_API_HASH=b18441a1ff607e10a989891a5462e627 \
  -D CMAKE_XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED=NO
cmake --build ../out --config Release --parallel
```

应用包输出至 `out/Release/AstraGram.app`。仅当子模块指针或 `Telegram/build/version` 变化时才需重新编译依赖。

</details>

<details>
<summary><strong>开发规范、本机 IPC 调试与仓库结构</strong></summary>

<br>

AstraGram 为人类开发者与 AI 编程助手提供完整的命令行修改与视觉验证闭环：

- **统一工程规范**：见 [`AGENTS.md`](AGENTS.md)（`CLAUDE.md` 直接引用），集中维护目录边界、线程约定、构建入口与验证规则。
- **同步技能包**：`.codex/skills/`（主源）与 `.claude/skills/`（镜像）提供 `app-debug`、`code-style`、`upstream-sync`、`translation`、`version-bump`、`commit`、`pull-request`、`git-push`、`issue-reply` 与 `privacy-review`。
- **本机 IPC 调试与离线模拟**：仅在 `_DEBUG` 构建中编译（正式版完全不包含，不监听任何 TCP 端口），通过按用户隔离的本机 IPC 接收 UTF-8 JSON 行请求并校验对端 PID 与 UID。

```bash
python scripts/build.py --dev
python .codex/skills/app-debug/scripts/cli.py app.start --no-focus --offline --profile simulation + simulation.enter
python .codex/skills/app-debug/scripts/cli.py settings.set avatarCorners 8 + screenshot.take
python .codex/skills/app-debug/scripts/cli.py app.stop
```

```text
scripts/                   依赖预编译、产品构建、V2 签名与工程检查脚本
Telegram/
  SourceFiles/extras/      AstraGram 定制代码 — features/、ui/、data/、debug/、utils/
  SourceFiles/…            上游 Telegram Desktop 源码
  lib_ui, lib_tl, codegen  定制子模块（其余 lib_* 通常作为只读依赖）
.github/
  assets/                  README 视觉资产、动图与实机截图
  upstream.json            官方稳定版基线与同步跳过规则
  CHANGELOG.md             当前版本更新说明
  workflows/               多平台构建、签名与发布流程
AGENTS.md                  统一项目规范（CLAUDE.md 直接引用）
.codex/, .claude/          同步维护的 AI 编程助手技能包
```

</details>

## Star History

<p align="center">
  <a href="https://www.star-history.com/?repos=Kindness-Net%2FAstraGram-Desktop&amp;type=date&amp;legend=top-left">
    <picture>
      <source media="(prefers-color-scheme: dark)" srcset="https://api.star-history.com/chart?repos=Kindness-Net/AstraGram-Desktop&amp;type=date&amp;theme=dark&amp;legend=top-left">
      <source media="(prefers-color-scheme: light)" srcset="https://api.star-history.com/chart?repos=Kindness-Net/AstraGram-Desktop&amp;type=date&amp;theme=light&amp;legend=top-left">
      <img alt="AstraGram Desktop 的 GitHub 星标增长趋势" src="https://api.star-history.com/chart?repos=Kindness-Net/AstraGram-Desktop&amp;type=date&amp;theme=light&amp;legend=top-left" width="100%">
    </picture>
  </a>
</p>

## 致谢与许可证

- **[re-zero001/AyuGramDesktop](https://github.com/re-zero001/AyuGramDesktop)** — 本仓库的直接上游，为后续开发奠定基础。
- **[AyuGram](https://github.com/AyuGram/AyuGramDesktop)** — AyuGram 分支系列及其定制工作。
- **[Telegram Desktop](https://github.com/telegramdesktop/tdesktop)** — 官方跨平台桌面客户端基石。
- **[LINUX DO](https://linux.do/)** — 感谢社区一直以来的交流、反馈与支持。

本项目基于 **[GNU GPL v3](https://www.gnu.org/licenses/gpl-3.0.html)** 或更新版本开源，完整条款见 [`LICENSE`](LICENSE)，第三方声明见 [`LEGAL`](LEGAL)。

---

<div align="center">

### 支持 AstraGram

如果 AstraGram 让你的桌面通讯体验更顺手，欢迎点一颗 **Star**，让更多人发现它。<br>
也欢迎通过爱发电支持项目持续维护与模型开发开销；捐赠完全自愿，绝不影响任何功能。

<br>

<a href="https://github.com/KiritoXDone">
  <img src="https://avatars.githubusercontent.com/u/58523182?v=4&amp;s=192" width="76" height="76" alt="KiritoXDone">
</a>

**[KiritoXDone](https://github.com/KiritoXDone)**

<br>

[![通过爱发电支持](https://img.shields.io/badge/%E9%80%9A%E8%BF%87%E7%88%B1%E5%8F%91%E7%94%B5%E6%94%AF%E6%8C%81-Afdian-7C3AED?style=for-the-badge)](https://afdian.com/a/KiritoXD)
&nbsp;
[![关注 Telegram 频道](https://img.shields.io/badge/Telegram-%E5%85%AC%E5%91%8A%E9%A2%91%E9%81%93-246BCE?style=for-the-badge&logo=telegram&logoColor=white)](https://t.me/MaterialDesign3)

</div>
