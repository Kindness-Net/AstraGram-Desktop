"""管理上游同步的 record 记录目录与 6 类分类报告渲染。"""
from __future__ import annotations

from dataclasses import dataclass, field
import datetime
from pathlib import Path
import re

from upstream_classify import (
    CATEGORIES,
    format_categories,
    format_signals,
)

ACTIVE_KINDS: tuple[tuple[str, str], ...] = (
    ("merge", "需要合并"),
    ("added", "官方新增"),
    ("deleted", "官方删除"),
    ("take", "直接采用"),
)

FOCUS_KINDS: tuple[tuple[str, str], ...] = (
    ("merge", "需要合并"),
    ("added", "官方新增"),
    ("deleted", "官方删除"),
)


@dataclass
class Entry:
    path: str
    note: str = ""
    blocks: int = 0
    categories: tuple[str, ...] = ()
    signals: tuple[tuple[str, tuple[str, ...]], ...] = ()

    @property
    def silent_review(self) -> bool:
        return self.blocks == 0 and bool(self.signals)


@dataclass
class Report:
    name: str
    base: str
    head: str
    commits: list[str] = field(default_factory=list)
    take: list[Entry] = field(default_factory=list)
    merge: list[Entry] = field(default_factory=list)
    added: list[Entry] = field(default_factory=list)
    deleted: list[Entry] = field(default_factory=list)
    synced: list[Entry] = field(default_factory=list)
    skipped: list[Entry] = field(default_factory=list)
    conflicts: list[str] = field(default_factory=list)
    numstat: dict[str, str] = field(default_factory=dict)
    how: list[str] = field(default_factory=list)
    finished: bool = False

    @property
    def files(self) -> int:
        return sum(
            len(items)
            for items in (
                self.take,
                self.merge,
                self.added,
                self.deleted,
                self.synced,
                self.skipped,
            )
        )

    @property
    def manual(self) -> int:
        return sum(1 for entry in self.merge if entry.blocks != 0)

    @property
    def silent_reviews(self) -> int:
        return sum(1 for entry in self.merge if entry.silent_review)

    def entries_by_kind(self, kind: str) -> list[Entry]:
        return getattr(self, kind)


def resolve_record(
    record_dir: Path,
    target_version: str,
    record_name: str | None = None,
    stage: int | None = None,
) -> tuple[str, Path, Path]:
    """按 AGENTS record 规范定位或生成本次上游同步的记录文件与附件目录。"""
    if record_name:
        cleaned = record_name.removesuffix(".md").strip()
        if not cleaned or "/" in cleaned or "\\" in cleaned or cleaned in (".", ".."):
            raise SystemExit(f"Invalid record name: {record_name}")
        return cleaned, record_dir / f"{cleaned}.md", record_dir / cleaned

    if stage is not None and stage < 1:
        raise SystemExit(f"Stage number must be >= 1, got {stage}.")

    title = f"{target_version} 版本上游同步适配"
    pattern = re.compile(rf"^(\d{{8}})-{re.escape(title)}-([1-9][0-9]*)$")
    found: list[tuple[str, int]] = []
    if record_dir.exists():
        for item in record_dir.iterdir():
            stem = item.stem if item.suffix == ".md" else item.name
            match = pattern.match(stem)
            if match:
                found.append((match.group(1), int(match.group(2))))

    if found:
        latest_date = max(date for date, _ in found)
        max_stage = max(num for date, num in found if date == latest_date)
        chosen_date = latest_date
        chosen_stage = stage if stage is not None else max_stage
    else:
        chosen_date = datetime.date.today().strftime("%Y%m%d")
        chosen_stage = stage if stage is not None else 1

    name = f"{chosen_date}-{title}-{chosen_stage}"
    return name, record_dir / f"{name}.md", record_dir / name


def _merge_sort_key(entry: Entry) -> tuple[int, int, int, str]:
    return (
        -(entry.blocks != 0),
        -entry.blocks,
        -int(entry.silent_review),
        entry.path,
    )


def _format_entry(entry: Entry, numstat: dict[str, str], merging: bool) -> str:
    parts = [f"`{entry.path}`", numstat.get(entry.path, "")]
    if entry.categories:
        parts.append(format_categories(entry.categories))

    details: list[str] = []
    if merging:
        if entry.blocks > 0:
            details.append(f"冲突 {entry.blocks} 块")
        elif entry.blocks == 0:
            details.append("可自动合并")
        if entry.silent_review:
            details.append(f"零冲突复核（{format_signals(entry.signals)}）")
        elif entry.signals and entry.blocks != 0:
            details.append(f"高危信号（{format_signals(entry.signals)}）")
    elif entry.signals:
        details.append(f"特征（{format_signals(entry.signals)}）")

    if entry.note:
        details.append(entry.note)

    head = " ".join(filter(None, parts))
    return head + (f"：{'；'.join(details)}" if details else "")


def _category_stats(
    reports: list[Report],
) -> dict[str, dict[str, int]]:
    stats = {
        cat.key: {"total": 0, "merge": 0, "silent": 0, "conflict": 0}
        for cat in CATEGORIES
    }
    for item in reports:
        for kind, _ in ACTIVE_KINDS:
            for entry in item.entries_by_kind(kind):
                for key in entry.categories:
                    bucket = stats[key]
                    bucket["total"] += 1
                    if kind == "merge":
                        bucket["merge"] += 1
                        if entry.blocks != 0:
                            bucket["conflict"] += 1
                        elif entry.silent_review:
                            bucket["silent"] += 1
    return stats


def render_repo_report(report: Report) -> str:
    lines = [
        f"# {report.name}\n",
        f"基线 `{report.base[:10]}` → 目标 `{report.head[:10]}`，"
        f"官方新增 {len(report.commits)} 个提交，改动 {report.files} 个文件。\n",
    ]
    if report.how:
        lines += ["## 处理方式\n", *report.how, ""]
    if not report.finished:
        lines += [
            "| 类别 | 数量 |",
            "|---|---|",
            (
                f"| 需要合并（本地改过） | {len(report.merge)}"
                f"（冲突或人工 {report.manual}，零冲突复核 {report.silent_reviews}） |"
            ),
            f"| 直接采用（本地没改过） | {len(report.take)} |",
            f"| 官方新增 | {len(report.added)} |",
            f"| 官方删除 | {len(report.deleted)} |",
            f"| 已与目标一致 | {len(report.synced)} |",
            f"| 按 skip 跳过 | {len(report.skipped)} |",
        ]

        stats = _category_stats([report])
        lines += [
            "\n## 6 类变动分布\n",
            "（单个文件命中多个类别时分别计入。）\n",
            "| 分类 | 涉及文件 | 需要合并 | 冲突或人工 | 零冲突复核 |",
            "|---|---|---|---|---|",
        ]
        for cat in CATEGORIES:
            row = stats[cat.key]
            lines.append(
                f"| {cat.name} | {row['total']} | {row['merge']} | "
                f"{row['conflict']} | {row['silent']} |"
            )

        merge = sorted(report.merge, key=_merge_sort_key)
        sections = (
            ("需要合并", [_format_entry(entry, report.numstat, True) for entry in merge]),
            ("直接采用", [_format_entry(entry, report.numstat, False) for entry in report.take]),
            ("官方新增", [_format_entry(entry, report.numstat, False) for entry in report.added]),
            ("官方删除", [_format_entry(entry, report.numstat, False) for entry in report.deleted]),
            ("按 skip 跳过", [_format_entry(entry, report.numstat, False) for entry in report.skipped]),
            ("已与目标一致", [_format_entry(entry, report.numstat, False) for entry in report.synced]),
        )
        for title, items in sections:
            if items:
                lines.append(f"\n## {title}（{len(items)}）\n")
                lines += [f"- {item}" for item in items]
    lines.append(f"\n## 官方提交（{len(report.commits)}）\n")
    lines += [f"- {commit}" for commit in report.commits]
    return "\n".join(lines) + "\n"


def _collect_by_category(
    rows: list[tuple[Report, str, str]],
    kinds: tuple[tuple[str, str], ...],
) -> dict[str, list[tuple[str, str, Report, Entry]]]:
    grouped: dict[str, list[tuple[str, str, Report, Entry]]] = {
        cat.key: [] for cat in CATEGORIES
    }
    for report, _, _ in rows:
        if report.finished:
            continue
        for kind, kind_label in kinds:
            entries = (
                sorted(report.merge, key=_merge_sort_key)
                if kind == "merge"
                else report.entries_by_kind(kind)
            )
            for entry in entries:
                for key in entry.categories:
                    grouped[key].append((kind, kind_label, report, entry))
    return grouped


def render_categories_index(
    base_version: str,
    head_version: str,
    rows: list[tuple[Report, str, str]],
) -> str:
    """按 6 类全量列举所有变动文件（合并、新增、删除、直接采用）。"""
    reports = [item for item, _, _ in rows if not item.finished]
    stats = _category_stats(reports)
    grouped = _collect_by_category(rows, ACTIVE_KINDS)

    lines = [
        f"# 6 类变动全量清单：{base_version} → {head_version}\n",
        "按 6 个业务与技术维度全量列举所有待同步变动（不含已与目标一致与 skip 跳过项）；"
        "单个文件涉及多个维度时会同时出现在对应类别下。\n",
        "| 分类 | 涵盖范围 | 涉及文件 | 需要合并 | 冲突或人工 | 零冲突复核 |",
        "|---|---|---|---|---|---|",
    ]
    for cat in CATEGORIES:
        row = stats[cat.key]
        lines.append(
            f"| {cat.name} | {cat.summary} | {row['total']} | {row['merge']} | "
            f"{row['conflict']} | {row['silent']} |"
        )

    for cat in CATEGORIES:
        items = grouped[cat.key]
        lines.append(f"\n## {cat.name}（{len(items)}）\n")
        lines.append(f"> {cat.summary}\n")
        if not items:
            lines.append("- 无")
            continue
        for kind, kind_label, report, entry in items:
            formatted = _format_entry(entry, report.numstat, kind == "merge")
            lines.append(f"- [{kind_label}] {report.name}：{formatted}")

    return "\n".join(lines) + "\n"


def render_overview(
    *,
    base_version: str,
    head_version: str,
    record_name: str,
    head_sha: str,
    dirty: bool,
    rows: list[tuple[Report, str, str]],
    flagged: list[str],
    deferred: dict[str, str],
    changes: list[str],
    local_only: list[str],
    unchanged: list[str],
    anchors: list[str],
) -> str:
    regenerate = (
        f'python .codex/skills/upstream-sync/scripts/upstream.py report '
        f'--base {base_version} --to {head_version} --record "{record_name}"'
    )
    lines = [
        f"# 官方同步报告：{base_version} → {head_version}\n",
        f"生成于 {datetime.date.today().isoformat()}，归属记录 `build/record/{record_name}.md`，"
        f"按本地已提交的 HEAD `{head_sha}` 计算，工作区未提交的改动不计入。"
        f"重新生成：`{regenerate}`。\n",
    ]
    if dirty:
        lines.append("> 生成时工作区有未提交的改动，它们没有反映在报告里。\n")

    lines += [
        "| 仓库 | 状态 | 新提交 | 改动文件 | 已同步 | 需要合并 | 冲突或人工 | 零冲突复核 | 详情 |",
        "|---|---|---|---|---|---|---|---|---|",
    ]
    for item, link, state in rows:
        lines.append(
            f"| {item.name} | {state} | {len(item.commits)} | {item.files} | "
            f"{len(item.synced)} | {len(item.merge)} | {item.manual} | "
            f"{item.silent_reviews} | [{link}]({link}) |"
        )

    high_risk_items: list[str] = []
    for report, _, _ in rows:
        if report.finished:
            continue
        for entry in sorted(report.merge, key=_merge_sort_key):
            if entry.blocks == 0 and not entry.silent_review:
                continue
            formatted = _format_entry(entry, report.numstat, True)
            high_risk_items.append(f"- {report.name}：{formatted}")

    lines.append(f"\n## 高危必查清单（{len(high_risk_items)}）\n")
    lines.append(
        "列出所有本地改过且存在冲突、需要人工处理，或**三方合并零冲突但命中动画/视觉/布局高危特征**的文件。"
        "零冲突不代表无回归，合并后必须核对共享状态、父子层级、坐标系、绘制合成模式与事件拦截。\n"
    )
    if high_risk_items:
        lines += high_risk_items
    else:
        lines.append("- 无")

    active_reports = [item for item, _, _ in rows if not item.finished]
    stats = _category_stats(active_reports)
    lines += [
        "\n## 6 类变动汇总\n",
        "完整 6 类全量清单（含直接采用项）见 [categories.md](categories.md)。"
        "单个文件命中多个类别时分别计入。\n",
        "| 分类 | 涵盖范围 | 涉及文件 | 需要合并 | 冲突或人工 | 零冲突复核 |",
        "|---|---|---|---|---|---|",
    ]
    for cat in CATEGORIES:
        row = stats[cat.key]
        lines.append(
            f"| {cat.name} | {cat.summary} | {row['total']} | {row['merge']} | "
            f"{row['conflict']} | {row['silent']} |"
        )

    focus_grouped = _collect_by_category(rows, FOCUS_KINDS)
    lines.append("\n## 按 6 类列举重点变动（合并 / 新增 / 删除）\n")
    for cat in CATEGORIES:
        items = focus_grouped[cat.key]
        lines.append(f"### {cat.name}（{len(items)}）\n")
        if not items:
            lines.append("- 无\n")
            continue
        for kind, kind_label, report, entry in items:
            formatted = _format_entry(entry, report.numstat, kind == "merge")
            lines.append(f"- [{kind_label}] {report.name}：{formatted}")
        lines.append("")

    if flagged:
        lines += ["## 需要留意\n", *flagged]
    if deferred:
        lines += [
            "\n## 暂缓事项\n",
            "以下是此前登记的暂缓项，补上后从 `upstream.json` 的 `deferred` 删除：\n",
        ]
        lines += [f"- `{path}`：{reason}" for path, reason in deferred.items()]
    if changes:
        lines += ["\n## 子模块增删与地址变化\n", *changes]
    if local_only:
        lines.append(f"\n本地独有的子模块（官方没有，不参与同步）：{'、'.join(local_only)}")
    if unchanged:
        lines.append(f"\n未变化的子模块：{'、'.join(unchanged)}")

    lines.append("\n## 构建补丁锚点\n")
    if anchors:
        lines.append(
            "以下文件里 `scripts/build_support/cmake_patch.py` 依赖的官方原文已经变化，需要更新补丁："
        )
        lines += [f"- `{path}`" for path in anchors]
    else:
        lines.append("`scripts/build_support/cmake_patch.py` 依赖的官方原文在新版本里都还在。")

    lines += [
        "\n## 接下来\n",
        "1. 优先核对高危必查清单与 6 类重点变动，与用户确认合并范围；每个仓库的合并命令写在各自报告开头。",
        "2. 同步过程中持续更新记录文件 `build/record/"
        f"{record_name}.md`，分批提交后可重跑上方命令刷新报告进度。",
        "3. 子模块指针或依赖配方有变化时先运行 `python scripts/prebuild.py`，再编译验证；"
        "涉及动画、视觉或交互变动时核对运行行为。",
        f"4. 暂时不跟进的改动写进 `upstream.json` 的 `deferred`，然后登记："
        f"`python .codex/skills/upstream-sync/scripts/upstream.py done {head_version}`。",
        f"5. 如需发版，再用 version-bump 把本应用版本改为 {head_version}。",
    ]
    return "\n".join(lines) + "\n"


def ensure_record_file(
    *,
    record_file: Path,
    record_name: str,
    base_version: str,
    head_version: str,
    branch: str,
    head_sha: str,
    dirty: bool,
    rows: list[tuple[Report, str, str]],
) -> bool:
    """记录文件不存在时生成 AGENTS 规范骨架；已存在时不覆盖。"""
    if record_file.exists():
        return False

    active_reports = [item for item, _, _ in rows if not item.finished]
    stats = _category_stats(active_reports)
    now = datetime.datetime.now().strftime("%Y-%m-%d %H:%M")
    dirty_text = "工作区存在未提交改动（未计入本报告）" if dirty else "无"

    lines = [
        f"# {record_name}\n",
        f"- 任务目标：将上游 Telegram Desktop 从 `{base_version}` 同步适配到 `{head_version}`",
        f"- 本阶段目标：完成 `{base_version} → {head_version}` 改动分析、6 类风险核对与代码适配",
        "- 状态：进行中",
        f"- 更新时间：{now}",
        f"- 分支与提交：`{branch}` @ `{head_sha}`",
        f"- 未提交改动：{dirty_text}",
        f"- 下一步：阅读 `{record_name}/README.md` 与 `{record_name}/categories.md`，确认高危必查清单与合并范围\n",
        "## 报告附件\n",
        f"- 总览与高危必查清单：[`{record_name}/README.md`]({record_name}/README.md)",
        f"- 6 类全量变动清单：[`{record_name}/categories.md`]({record_name}/categories.md)\n",
        "## 6 类变动概览\n",
        "| 分类 | 涉及文件 | 需要合并 | 冲突或人工 | 零冲突复核 |",
        "|---|---|---|---|---|",
    ]
    for cat in CATEGORIES:
        row = stats[cat.key]
        lines.append(
            f"| {cat.name} | {row['total']} | {row['merge']} | "
            f"{row['conflict']} | {row['silent']} |"
        )

    lines += [
        "\n## 验收项\n",
        "- [ ] 动画与过渡核对（未执行）：复核动画、过渡、父子层级与坐标联动",
        "- [ ] 控件与组件核对（未执行）：复核本地替换与定制控件行为",
        "- [ ] 视觉与渲染核对（未执行）：复核材质、磨砂、壁纸合成、主题与样式",
        "- [ ] 布局与交互核对（未执行）：复核几何计算、滚动锚点、命中与事件处理",
        "- [ ] 功能与数据核对（未执行）：复核核心业务、隐私特性、协议与配置迁移",
        "- [ ] 构建、平台与安全核对（未执行）：复核依赖配方、补丁锚点、子模块指针与更新校验",
        "- [ ] 编译与行为验证（未执行）：受影响目标编译通过，必要项完成调试验证",
        f"- [ ] 登记上游基线（未执行）：执行 `upstream.py done {head_version}` 并核对 `.github/upstream.json`",
    ]

    record_file.parent.mkdir(parents=True, exist_ok=True)
    record_file.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
    return True
