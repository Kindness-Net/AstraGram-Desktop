<p align="center">
  <img src=".github/assets/desktop-zh.webp" width="100%" alt="AstraGram 第三方 Telegram 桌面客户端，内含悬浮音乐播放器">
</p>

<p align="center">
  <a href="https://github.com/Kindness-Net/AstraGram-Desktop/releases/latest"><img alt="最新版本" src="https://img.shields.io/github/v/release/Kindness-Net/AstraGram-Desktop?style=flat&amp;label=Release&amp;logo=github&amp;labelColor=162C4B&amp;color=226ACF"></a>
  <a href="https://github.com/Kindness-Net/AstraGram-Desktop/releases"><img alt="累计下载量" src="https://img.shields.io/github/downloads/Kindness-Net/AstraGram-Desktop/total?style=flat&amp;label=Downloads&amp;labelColor=162C4B&amp;color=08799C"></a>
  <a href="LICENSE"><img alt="GNU GPL v3 或更新版本" src="https://img.shields.io/badge/License-GPL--3.0%2B-6553B1?style=flat&amp;labelColor=162C4B"></a>
  <a href="#star-history"><img alt="GitHub 星标数，查看增长趋势" src="https://img.shields.io/github/stars/Kindness-Net/AstraGram-Desktop?style=flat&amp;label=Stars&amp;labelColor=162C4B&amp;color=885517"></a>
  <a href="https://github.com/Kindness-Net/AstraGram-Desktop/forks"><img alt="GitHub 复刻数" src="https://img.shields.io/github/forks/Kindness-Net/AstraGram-Desktop?style=flat&amp;label=Forks&amp;labelColor=162C4B&amp;color=276552"></a>
</p>

<p align="center">
  <strong><a href="https://github.com/Kindness-Net/AstraGram-Desktop/releases/latest">↓ 下载</a></strong> ·
  <a href="#实机预览">实机截图</a> ·
  <a href="#客户端特色">功能</a> ·
  <a href="README.md">English</a>
</p>

**AstraGram** 是基于 [Telegram Desktop](https://github.com/telegramdesktop/tdesktop) 和 [AyuGram](https://github.com/AyuGram/AyuGramDesktop) 开发的第三方桌面客户端。支持 Windows 11 的 Mica 和 Acrylic、macOS 的 Liquid Glass，以及本地分组规则和桌面加密对话。

<p align="center">
  <picture>
    <source media="(max-width: 640px)" srcset=".github/assets/corners-narrow-zh.gif">
    <img src=".github/assets/corners-zh.gif" width="100%" alt="拖动头像圆角滑块，五个头像在圆形、方形和圆角方形之间变化">
  </picture>
</p>

<p align="center">
  <picture>
    <source media="(max-width: 640px)" srcset=".github/assets/tour-narrow-zh.webp">
    <img src=".github/assets/tour-wide-zh.webp" width="100%" alt="音乐播放器可以缩成悬浮窗。用消息截图把选中的文字和照片保存成一张图。">
  </picture>
</p>

## 下载

在 **[最新发布页](https://github.com/Kindness-Net/AstraGram-Desktop/releases/latest)** 的 **Assets** 里按文件名后缀选择压缩包。解压后直接运行，无需安装。

| 系统 | x64 | ARM64 |
| --- | --- | --- |
| Windows | `win-x64.zip` | `win-arm64.zip` |
| macOS | `macos-x64.zip` | `macos-arm64.zip` |
| Linux | `linux-x64.zip` | `linux-arm64.zip` |

Intel 和 AMD 处理器选 **x64**，Apple 芯片选 **ARM64**。

[更新日志](.github/CHANGELOG.md) · [从源码构建](#从源码构建) · [Telegram 频道](https://t.me/MaterialDesign3)

## 实机预览

上方插图使用示例对话。展开可查看 Windows 11 上的实际界面。

<details>
<summary><strong>聊天窗口</strong> · Acrylic 毛玻璃与 Mica 云母材质</summary>

**Acrylic** 让桌面色彩透过会话列表和聊天区域。输入框、附件和发送按钮集中在底部。

<img alt="Windows 11 上的 Acrylic 聊天窗口，含分组栏、会话列表、聊天区和联系人资料" src=".github/assets/preview-acrylic.webp" width="100%">

**Mica** 的背景更柔和，适合阅读较长的消息。

<img alt="同一聊天窗口使用 Mica 材质的效果" src=".github/assets/preview-mica.webp" width="100%">

</details>

<details>
<summary><strong>双栏设置</strong> · 搜索选项、导入和导出配置</summary>

<img alt="左侧为设置分类，右侧为 AstraGram 设置和配置迁移入口" src=".github/assets/preview-settings.webp" width="100%">

</details>

## 客户端特色

打开 **设置 → AstraGram 设置**，搜索想调整的选项。大多数设置即时生效，需要重启时会有提示。

<details>
<summary><strong>外观</strong> · 窗口材质、头像、气泡与主题</summary>

- 在 Windows 11 上选择 Mica 或 Acrylic，在 macOS 上使用 Liquid Glass。关闭系统材质后恢复原聊天壁纸。
- 在主题网格中预览、应用或移除本地 `.tdesktop-theme` 文件，也可选择纯白和纯黑主题。界面采用 MingCute 图标、圆形文件预览和紧凑列表。
- 调整头像和气泡圆角，切换气泡尾巴和阴影。宽消息倍率最高为 4 倍，贴纸缩放范围为 0.5 至 1.6 倍。
- 自定义应用名、侧边栏图标和代码字体，隐藏任务栏或托盘未读角标。侧边栏支持 PNG、JPG、WebP 和 GIF 图标。
- 开启平滑滚动和新消息渐显。跳转消息时可用四角描边或弹跳标记，通知可选卡片或堆叠样式。

</details>

<details>
<summary><strong>聊天</strong> · 会话预览、本地分组与消息截图</summary>

- 右键预览会话。在本机按名称、用户名、手机号或最后一条消息将会话加入或排除出分组。
- 连续选中多条消息，用「消息截图」选择主题并复制或保存。论坛中可通过话题面板切换讨论。
- 拖动调整侧边菜单和代理顺序。可隐藏分组未读数、全部聊天、动态、相似频道和不常用的按钮，将次要操作收进「更多」。
- 快速转发、复读或无引用复读，通过用户 ID 提及对方。从附件菜单录制语音和视频消息，按需开启发送确认。
- 显示精确到秒的时间、消息 ID、会话 ID 和数据中心编号。可自定义已编辑标记，按类别导出 JSON 设置，导入前查看变更报告。

</details>

<details>
<summary><strong>隐私</strong> · 桌面加密对话与直播模式</summary>

- 在会话列表使用加密对话，核对密钥、设置阅后即焚计时器，并发送最大 32 MB 的加密附件。
- Windows 和 macOS 支持按账号在侧边菜单或托盘开启直播模式，向系统请求将主窗口和子窗口排除在屏幕采集之外。
- 自动更新使用 Ed25519 V2 签名清单，安装前校验下载的更新包。

</details>

<details>
<summary><strong>媒体</strong> · 独立播放器与窗口内看图</summary>

- 将播放器缩成悬浮迷你窗，或从任意边角拖动展开窗口。大封面、播放控件和播放列表随窗口大小调整。
- 在聊天主窗口内查看图片和视频，使用滚轮缩放。可单独查看视频封面，从右键菜单删除已下载的本地文件。

</details>

<details>
<summary><strong>文字</strong> · 中英文间距、翻译与表情包</summary>

- 发送、编辑或接收消息时，在中日韩文字与拉丁字母或数字之间自动补空格，跳过 `@提及`、网址、邮箱和代码块。可过滤堆叠的组合字符。
- 在 Telegram、Google、Yandex 和系统翻译之间切换。
- 按需下载 Apple、JoyPixels 或 Samsung One UI 表情包，下载后校验 SHA-256，也可导入本地彩色表情字体。

</details>

## 从源码构建

AstraGram 使用 C++20 和 Qt。展开对应平台可查看环境要求和构建命令。

<details>
<summary><strong>Windows</strong> — Visual Studio 2026 (MSVC v145) · Python · <code>prebuild.py</code> / <code>build.py</code></summary>

<br>

**环境要求**

- **Visual Studio 2026**（社区版即可），勾选「使用 C++ 的桌面开发」工作负载，包含 **v145** 工具集（`MSVC 14.52.37025` 或更新版本）、ATL/MFC 头文件与 CMake。
- **Windows 10 SDK** `10.0.26100.0` 或更新版本。
- [Python](https://www.python.org/downloads/) 3.10+ 与 [Git](https://git-scm.com/download/win)。
- 约 60 GB 可用磁盘空间（依赖缓存约占 10 GB，其余用于编译中间文件与产物）。

```bash
git clone --recursive https://github.com/Kindness-Net/AstraGram-Desktop
cd AstraGram-Desktop

# 首次编译第三方依赖（缓存保存在 build/tmp）
python scripts/prebuild.py
python scripts/prebuild.py --list    # 可先查看完整依赖阶段列表

# 构建应用
python scripts/build.py              # Release 正式版（默认）
python scripts/build.py --dev        # Debug 调试版
python scripts/build.py --dev --pdb  # Debug 完整符号版（切换此项会全量重编）
python scripts/build.py --jobs 8     # 调整并发数（默认 12，范围 1–128）
```

产物保存在 `build/AstraGram-v<版本>-win-<架构>-{release|dev}/`。附加 `--pack` 可打包为 `build/AstraGram-v<版本>-win-<架构>.zip`；`--clean-pack` 会先清理目录中的运行数据（如 `tdata` 和日志）再打包。

- 仅在依赖配方或工具链变化时重新运行 `prebuild.py`，日常改代码只需运行 `build.py`。
- 默认使用公开测试 API 凭据，可通过 `--api-id` / `--api-hash` 指定自己的凭据。
- `cmake` 为上游 `desktop-app/cmake_helpers` 子模块，配置时由 `scripts/build_support/cmake_patch.py` 应用定制补丁，Git 提示该子模块存在已修改内容属于预期现象。

</details>

<details>
<summary><strong>Linux（Docker）</strong> — Rocky Linux 8 容器 · Qt 6.12.0</summary>

<br>

参考构建使用与 CI 一致的 Rocky Linux 8 容器环境，不依赖宿主机发行版。

**环境要求**：[Docker Engine](https://docs.docker.com/engine/install/) 20+、[Poetry](https://python-poetry.org/docs/#installation)、Python 3.8+ 及约 60 GB 可用空间（依赖镜像约占 20 GB）。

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

可执行文件保存在挂载目录的 `out/Release/AstraGram`。后续增量编译重复执行上述 `docker run` 命令即可。

</details>

<details>
<summary><strong>macOS</strong> — Xcode 14+ · Homebrew · 原生 Qt 6.12.0</summary>

<br>

依赖在本机编译（Qt 6.12.0，Release 配置），保存在源码目录同级的 `Libraries/` 中。

**环境要求**：Xcode 14+、[Homebrew](https://brew.sh)、Python 3（由 `xcode-select --install` 提供）及约 40 GB 可用空间。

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

应用包输出至 `out/Release/AstraGram.app`。仅当子模块指针或 `Telegram/build/version` 变化时需要重新编译依赖。

</details>

<details>
<summary><strong>开发规范、调试命令与离线模拟</strong></summary>

AstraGram 为人类开发者与 AI 编程助手准备了完整的命令行修改与视觉验证闭环：

- **单一工程规范**：先阅读 [`AGENTS.md`](AGENTS.md)（`CLAUDE.md` 直接引用该文件），集中维护目录边界、线程约定、构建入口与验证规则。
- **同步技能包**：`.codex/skills/`（主源）与 `.claude/skills/`（镜像）提供 `app-debug`、`code-style`、`upstream-sync`、`translation`、`version-bump`、`commit`、`pull-request`、`git-push`、`issue-reply` 与 `privacy-review` 等工作流。
- **本机 IPC 调试服务与离线模拟模式**：仅在 `_DEBUG` 构建中编译（正式版完全不包含，且不监听任何 TCP 端口）。服务端通过按用户隔离的本机 IPC（Windows 命名管道 / Linux 抽象 Unix 套接字 / macOS 私有目录 Unix 套接字）接收 UTF-8 JSON 行请求，并校验系统对端 PID 与用户身份。

```bash
python scripts/build.py --dev
python .codex/skills/app-debug/scripts/cli.py app.start --no-focus --offline --profile simulation + simulation.enter
python .codex/skills/app-debug/scripts/cli.py settings.set avatarCorners 8 + screenshot.take
python .codex/skills/app-debug/scripts/cli.py app.stop
```

</details>

<details>
<summary><strong>仓库结构</strong></summary>

```text
scripts/                   依赖预编译、产品构建、V2 签名与工程检查脚本
Telegram/
  SourceFiles/extras/      AstraGram 定制代码 — features/、ui/、data/、debug/、utils/
  SourceFiles/…            上游 Telegram Desktop 源码
  lib_ui, lib_tl, codegen  定制子模块（其余 lib_* 通常作为只读依赖）
.github/
  assets/                  README 插图、动图与实机截图
  upstream.json            已适配的官方稳定版基线与同步跳过规则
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
      <img alt="AstraGram Desktop 的 GitHub 星标增长趋势" src="https://api.star-history.com/chart?repos=Kindness-Net/AstraGram-Desktop&amp;type=date&amp;theme=light&amp;legend=top-left" width="100%">
    </picture>
  </a>
</p>

## 致谢

- **[re-zero001/AyuGramDesktop](https://github.com/re-zero001/AyuGramDesktop)**：本仓库的直接上游，为后续开发奠定基础。
- **[AyuGram](https://github.com/AyuGram/AyuGramDesktop)**：AyuGram 系列分支及其定制工作。
- **[Telegram Desktop](https://github.com/telegramdesktop/tdesktop)**：整个分支家族共同基于的官方桌面客户端。
- **[LINUX DO](https://linux.do/)**：感谢社区一直以来的交流、反馈与支持。

## 许可证

采用 [GNU GPL v3](https://www.gnu.org/licenses/gpl-3.0.html) 或更新版本开源。完整条款见 [`LICENSE`](LICENSE)，第三方声明见 [`LEGAL`](LEGAL)。

---

<div align="center">

### 支持项目

如果 AstraGram 让你的桌面体验更顺手，欢迎点一颗 **Star**，帮助更多人发现它。<br>
也欢迎通过爱发电支持项目持续开发与日常模型调用费用；捐赠完全自愿，绝不影响任何功能使用。

<br>

<a href="https://github.com/KiritoXDone">
  <img src="https://avatars.githubusercontent.com/u/58523182?v=4&amp;s=192" width="84" height="84" alt="KiritoXDone">
</a>

**[KiritoXDone](https://github.com/KiritoXDone)**

[![通过爱发电支持](https://img.shields.io/badge/%E9%80%9A%E8%BF%87%E7%88%B1%E5%8F%91%E7%94%B5%E6%94%AF%E6%8C%81-Afdian-946CE6?style=for-the-badge)](https://afdian.com/a/KiritoXD)
[![关注 Telegram 频道](https://img.shields.io/badge/Telegram-%E5%85%AC%E5%91%8A%E9%A2%91%E9%A2%93-246BCE?style=for-the-badge&logo=telegram&logoColor=white)](https://t.me/MaterialDesign3)

</div>
