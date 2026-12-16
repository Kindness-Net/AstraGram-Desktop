"""将上游改动按 6 类维度归类，并基于 diff 嗅探高危静默回归信号。"""
from __future__ import annotations

from dataclasses import dataclass
import re


@dataclass(frozen=True)
class Category:
    key: str
    name: str
    summary: str
    high_risk: bool = False


CATEGORIES: tuple[Category, ...] = (
    Category(
        "animation",
        "动画与过渡",
        "帧动画、淡入淡出、滑动/展开收缩、快照过渡、骨架屏与动画父子层级",
        high_risk=True,
    ),
    Category(
        "widget",
        "控件与组件",
        "独立 UI 控件、顶栏/底栏/弹窗/菜单/列表项与设置卡片",
    ),
    Category(
        "visual",
        "视觉与渲染",
        "窗口材质、磨砂、壁纸与主题、绘制合成模式、.style、图标与字体渲染",
        high_risk=True,
    ),
    Category(
        "layout",
        "布局与交互",
        "几何与坐标计算、滚动锚点、鼠标/触摸命中、拖拽、焦点与快捷键",
        high_risk=True,
    ),
    Category(
        "feature",
        "功能与数据",
        "业务逻辑、隐私/隐身/留档、协议 api.tl、配置序列化、数据模型与缓存",
    ),
    Category(
        "build",
        "构建、平台与安全",
        "CMake 与依赖配方、子模块补丁、更新验签、启动沙箱与各平台原生适配",
    ),
)

CATEGORY_MAP: dict[str, Category] = {item.key: item for item in CATEGORIES}
CATEGORY_ORDER: dict[str, int] = {
    item.key: index for index, item in enumerate(CATEGORIES)
}

_PATH_RULES: tuple[tuple[str, tuple[re.Pattern[str], ...]], ...] = (
    (
        "animation",
        (
            re.compile(r"(^|/)ui/effects/"),
            re.compile(r"(animation|skeleton|transition|slide|fade)", re.IGNORECASE),
            re.compile(r"dialogs_rows_shift"),
            re.compile(r"window_slide_animation"),
        ),
    ),
    (
        "visual",
        (
            re.compile(r"\.style$"),
            re.compile(r"(^|/)Resources/icons/"),
            re.compile(r"(^|/)window/themes/"),
            re.compile(
                r"(frosted|wallpaper|theme|color_picker|color_editor|font_selector|"
                r"choose_font_box|chat_style|chat_reaction_background|"
                r"_(paint|opengl|rhi|raster)\.)",
                re.IGNORECASE,
            ),
        ),
    ),
    (
        "layout",
        (
            re.compile(
                r"(tgw_scroll_lists|tgw_touch_lists|flexible_scroll|shortcuts|"
                r"drag|layout|keyboard|scroll|focus)",
                re.IGNORECASE,
            ),
        ),
    ),
    (
        "widget",
        (
            re.compile(
                r"(^|/)Telegram/SourceFiles/(ui/(controls|widgets|boxes|chat)/|"
                r"boxes/|menu/|settings/|info/|dialogs/|history/view/|chat_helpers/|"
                r"extras/ui/|editor/|overview/|profile/|intro/)"
            ),
            re.compile(r"(^|/)Telegram/lib_ui/"),
        ),
    ),
    (
        "feature",
        (
            re.compile(
                r"(^|/)Telegram/SourceFiles/(api/|data/|mtproto/|storage/|tde2e/|"
                r"export/|passport/|payments/|calls/|inline_bots/|iv/|poll/|"
                r"statistics/|wallet/|webauthn/|main/|media/|support/|"
                r"core/(core_settings|application|deep_links|local_url_handlers|file_utilities|mime_type)|"
                r"history/history(\.|_item|_widget|_inner)|"
                r"extras/(features|data|utils)/)"
            ),
            re.compile(r"(^|/)Telegram/(lib_tl|lib_storage|lib_base|Resources/langs)/"),
        ),
    ),
    (
        "build",
        (
            re.compile(r"(^|/)CMakeLists\.txt$"),
            re.compile(r"\.(cmake|sh|py|rc)$"),
            re.compile(r"(^|/)Dockerfile$"),
            re.compile(
                r"(^|/)(cmake/|scripts/|Telegram/(cmake|build|ThirdParty|codegen|"
                r"Resources/(winrc|update))/"
                r"|Telegram/SourceFiles/(platform/|_other/|extras/debug/|"
                r"core/(update_|launcher|sandbox|external_control)))"
            ),
        ),
    ),
)

# 仅高危类信号会触发“零冲突仍需复核”；关键词保持精确，避免普通代码刷屏。
_DIFF_SIGNALS: tuple[tuple[str, tuple[tuple[str, re.Pattern[str]], ...]], ...] = (
    (
        "animation",
        (
            ("Ui::Animations", re.compile(r"\bUi::Animations::")),
            ("SlideAnimation", re.compile(r"\bSlideAnimation\b")),
            ("CrossFade", re.compile(r"\b\w*CrossFade\w*\b")),
            ("SlideCanvas", re.compile(r"\b\w*SlideCanvas\w*\b")),
            ("startChatsFilter", re.compile(r"\bstartChatsFilter\w*\b")),
            ("QPropertyAnimation", re.compile(r"\bQPropertyAnimation\b")),
            ("FadeWrap/SlideWrap", re.compile(r"\b(FadeWrap|SlideWrap)\b")),
            ("LoadingSkeleton", re.compile(r"\b\w*LoadingSkeleton\w*\b")),
            ("Transition", re.compile(r"\b\w*Transition\w*\b")),
            ("anim::", re.compile(r"\banim::")),
            ("Thanos/Fireworks", re.compile(r"\b(Thanos|Fireworks)\w*\b")),
            ("grabWidget/grab", re.compile(r"\b(grabWidget|Ui::GrabWidget)\b")),
        ),
    ),
    (
        "visual",
        (
            ("CompositionMode", re.compile(r"\b(set)?CompositionMode\w*\b")),
            ("paintEvent", re.compile(r"\bpaintEvent\b")),
            ("WindowMaterial", re.compile(r"\bWindowMaterial\b")),
            ("Mica/Acrylic", re.compile(r"\b(Mica|Acrylic|Backdrop)\b")),
            ("frosted", re.compile(r"\bfrosted\w*\b", re.IGNORECASE)),
            ("wallpaper", re.compile(r"\bwallpaper\w*\b", re.IGNORECASE)),
            ("setOpacity", re.compile(r"\bsetOpacity\b")),
            ("QPainter", re.compile(r"\bQPainter\b")),
        ),
    ),
    (
        "layout",
        (
            ("updateControlsGeometry", re.compile(r"\bupdateControlsGeometry\b")),
            ("setParent", re.compile(r"\bsetParent\s*\(")),
            ("setGeometry", re.compile(r"\bsetGeometry\s*\(")),
            ("mapTo/mapFrom", re.compile(r"\bmap(To|From)(Parent|Global)?\s*\(")),
            ("leaveEvent", re.compile(r"\bleaveEvent\b")),
            ("mouseEvent", re.compile(r"\bmouse(Press|Move|Release)Event\b")),
            ("resizeEvent", re.compile(r"\bresizeEvent\b")),
            ("scrollTop/scrollTo", re.compile(r"\bscroll(Top|To)\b")),
            ("hitTest", re.compile(r"\bhitTest\b")),
        ),
    ),
    (
        "widget",
        (
            ("RpWidget", re.compile(r"\bUi::RpWidget\b")),
            ("PopupMenu", re.compile(r"\bPopupMenu\b")),
            ("BoxContent", re.compile(r"\bBoxContent\b")),
            ("SectionWidget", re.compile(r"\bSectionWidget\b")),
        ),
    ),
    (
        "build",
        (
            ("CMake", re.compile(r"\b(CMAKE_|target_sources|find_package)\b")),
            ("UpdateVerify", re.compile(r"\b(Ed25519|VerifySignature|cDebugProfile)\b")),
        ),
    ),
)

_DIFF_HEADER = re.compile(r"^diff --git a/(.+?) b/(.+)$")
_HUNK_HEADER = re.compile(r"^@@ [^@]+ @@(.*)$")


@dataclass(frozen=True)
class Classification:
    categories: tuple[str, ...]
    signals: tuple[tuple[str, tuple[str, ...]], ...]

    @property
    def high_risk_signals(self) -> tuple[tuple[str, tuple[str, ...]], ...]:
        return tuple(
            (key, hits)
            for key, hits in self.signals
            if CATEGORY_MAP[key].high_risk
        )


def split_diff_by_file(raw_diff: str) -> dict[str, str]:
    """按文件切分 git diff，保留 hunk 上下文与增删行供特征嗅探。"""
    chunks: dict[str, list[str]] = {}
    current: list[str] | None = None
    for line in raw_diff.splitlines():
        header = _DIFF_HEADER.match(line)
        if header:
            path = header.group(2)
            current = chunks.setdefault(path, [])
            continue
        if current is None:
            continue
        hunk = _HUNK_HEADER.match(line)
        if hunk:
            context = hunk.group(1).strip()
            if context:
                current.append(context)
            continue
        if line.startswith(("+++ ", "--- ")):
            continue
        if line.startswith(("+", "-")):
            current.append(line[1:])
    return {path: "\n".join(lines) for path, lines in chunks.items()}


def classify_change(full_path: str, diff_text: str) -> Classification:
    """结合路径规则与 diff 内容特征输出 6 类标签与高危信号。"""
    matched: set[str] = set()
    for key, patterns in _PATH_RULES:
        if any(pattern.search(full_path) for pattern in patterns):
            matched.add(key)

    signals: list[tuple[str, tuple[str, ...]]] = []
    if diff_text:
        for key, rules in _DIFF_SIGNALS:
            hits = tuple(label for label, pattern in rules if pattern.search(diff_text))
            if hits:
                matched.add(key)
                signals.append((key, hits))

    if not matched:
        matched.add("feature")

    ordered = tuple(sorted(matched, key=lambda key: CATEGORY_ORDER[key]))
    return Classification(categories=ordered, signals=tuple(signals))


def format_categories(categories: tuple[str, ...]) -> str:
    return "[" + " / ".join(CATEGORY_MAP[key].name for key in categories) + "]"


def format_signals(signals: tuple[tuple[str, tuple[str, ...]], ...]) -> str:
    parts = [
        f"{CATEGORY_MAP[key].name}: {', '.join(hits[:4])}"
        for key, hits in signals
    ]
    return "；".join(parts)
