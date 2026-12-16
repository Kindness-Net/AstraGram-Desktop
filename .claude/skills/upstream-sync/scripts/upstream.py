#!/usr/bin/env python3
"""同步官方 Telegram Desktop 稳定版与测试版。

.github/upstream.json 只登记已适配的官方版本号；子模块基线取官方该版本记录的
子模块指针，本地定制一律用 git diff 计算。
"""
from __future__ import annotations

import os
import sys

sys.dont_write_bytecode = True
os.environ["PYTHONDONTWRITEBYTECODE"] = "1"

import argparse
import functools
import json
import re
import subprocess
import tempfile
from pathlib import Path

# 补丁锚点与仓库路径和构建脚本共用，放在 scripts/build_support。
sys.path.insert(0, str(Path(__file__).resolve().parents[4] / "scripts"))

from build_support.cmake_patch import patch_anchors  # noqa: E402
from build_support.paths import ROOT  # noqa: E402
from upstream_classify import classify_change, split_diff_by_file  # noqa: E402
from upstream_releases import Release, parse_releases, pick, select_target  # noqa: E402
from upstream_report import (  # noqa: E402
    Entry,
    Report,
    ensure_record_file,
    render_categories_index,
    render_overview,
    render_repo_report,
    resolve_record,
)

TRACKING = ROOT / ".github" / "upstream.json"
RECORD_DIR = ROOT / "build" / "record"
OFFICIAL_URL = "https://github.com/telegramdesktop/tdesktop.git"
# 官方标签与本仓库自己的发布标签同名，放进独立命名空间避免互相覆盖。
TAG_REFS = "refs/upstream-tags/"
# 本地文件不到官方一半且官方超过这个大小时，按“可能已拆分”提示。
_SPLIT_MIN_SIZE = 40_000


def run(args: list[str], cwd: Path) -> subprocess.CompletedProcess:
    # 子模块目录的所有者可能与当前用户不同，只对本次调用放行，不改全局配置。
    return subprocess.run(
        ["git", "-c", "safe.directory=*", *args], cwd=cwd, capture_output=True,
    )


def git(*args: str, cwd: Path = ROOT) -> str:
    done = run(list(args), cwd)
    if done.returncode != 0:
        error = done.stderr.decode("utf-8", errors="replace").strip()
        raise SystemExit(f"git {' '.join(args)} failed:\n{error}")
    return done.stdout.decode("utf-8", errors="replace")


def blob(cwd: Path, revision: str, path: str) -> bytes | None:
    done = run(["show", f"{revision}:{path}"], cwd)
    return done.stdout if done.returncode == 0 else None


def has_commit(cwd: Path, sha: str) -> bool:
    return run(["cat-file", "-e", f"{sha}^{{commit}}"], cwd).returncode == 0


def contains(cwd: Path, ancestor: str, commit: str) -> bool:
    return run(["merge-base", "--is-ancestor", ancestor, commit], cwd).returncode == 0


def tree(cwd: Path, revision: str) -> dict[str, tuple[str, int]]:
    """返回 {路径: (blob, 字节数)}，只含普通文件。"""
    result = {}
    for line in git("ls-tree", "-r", "-l", "--full-tree", revision, cwd=cwd).splitlines():
        meta, _, path = line.partition("\t")
        _, kind, sha, size = meta.split()
        if kind == "blob":
            result[path] = (sha, int(size))
    return result


def gitlink(path: str) -> str | None:
    fields = git("ls-tree", "HEAD", "--", path).split()
    return fields[2] if len(fields) > 2 and fields[1] == "commit" else None


def load() -> dict:
    return json.loads(TRACKING.read_text(encoding="utf-8"))


@functools.cache
def wildcard(key: str) -> re.Pattern[str]:
    tokens = {"**/": "(?:.*/)?", "**": ".*", "*": "[^/]*", "?": "[^/]"}
    parts = re.split(r"(\*\*/|\*\*|\*|\?)", key)
    return re.compile("".join(tokens.get(part, re.escape(part)) for part in parts))


# 键含 * 或 ? 时按通配匹配，* 限一层目录，** 跨任意层；其余键按路径前缀匹配。
def lookup(rules: dict[str, str], path: str) -> str | None:
    for key, text in rules.items():
        if "*" in key or "?" in key:
            if wildcard(key).fullmatch(path):
                return text
            continue
        prefix = key.rstrip("/")
        if path == prefix or path.startswith(prefix + "/"):
            return text
    return None


def svg_sibling(path: str) -> str | None:
    """png 图标 1x、2x、3x 共用的同名 svg 路径。"""
    if not path.endswith(".png"):
        return None
    return re.sub(r"(@[23]x)?\.png$", ".svg", path)


def fetch_releases() -> list[Release]:
    # 直接按官方地址拉取，不依赖远程名，避免把同名远程里的其它仓库当成官方。
    # 禁止递归抓取子模块，避免本机 fork 子模块去上游地址抓本地提交失败。
    print("Fetching upstream tags...")
    git(
        "fetch", "--no-tags", "--no-recurse-submodules", "--force",
        OFFICIAL_URL, f"+refs/tags/v*:{TAG_REFS}v*",
    )
    return releases()


def releases() -> list[Release]:
    """正式版与测试版一同参与比较，通道只用于报告展示。"""
    raw = git(
        "for-each-ref", TAG_REFS,
        "--format=%(refname:lstrip=2)\t%(if)%(*objectname)%(then)"
        "%(*objectname)\t%(*subject)\t%(*committerdate:short)%(else)"
        "%(objectname)\t%(subject)\t%(committerdate:short)%(end)",
    )
    return parse_releases(raw)


def submodules(revision: str) -> dict[str, tuple[str, str]]:
    """返回 {路径: (子模块提交, 地址)}，取自该提交的 .gitmodules 与子模块指针。"""
    config = git(
        "config", "--blob", f"{revision}:.gitmodules",
        "--get-regexp", r"^submodule\..*\.(path|url)$",
    )
    paths: dict[str, str] = {}
    urls: dict[str, str] = {}
    for line in config.splitlines():
        key, _, value = line.partition(" ")
        name, _, kind = key.removeprefix("submodule.").rpartition(".")
        (paths if kind == "path" else urls)[name] = value
    pins = {}
    for line in git("ls-tree", revision, "--", *paths.values()).splitlines():
        meta, _, path = line.partition("\t")
        _, kind, sha = meta.split()
        if kind == "commit":
            pins[path] = sha
    return {
        path: (pins[path], urls[name])
        for name, path in paths.items() if path in pins
    }


def rehearse(cwd: Path, path: str, base: str, ours: str, theirs: str) -> tuple[int, str]:
    """三方合并预演，返回 (冲突块数, 冲突片段)；二进制等无法合并时返回 -1。"""
    parts = [blob(cwd, revision, path) for revision in (ours, base, theirs)]
    names = []
    try:
        for part in parts:
            with tempfile.NamedTemporaryFile(delete=False) as file:
                file.write(part or b"")
            names.append(file.name)
        done = subprocess.run(
            ["git", "merge-file", "-p", "--diff3",
             "-L", "ours", "-L", "base", "-L", "theirs", *names],
            capture_output=True,
        )
    finally:
        for name in names:
            Path(name).unlink()
    if done.returncode < 0 or done.returncode > 127:
        return -1, ""
    blocks, keep, inside = 0, [], False
    for line in done.stdout.decode("utf-8", errors="replace").splitlines():
        if line.startswith("<<<<<<<"):
            inside = True
            blocks += 1
        if inside:
            keep.append(line)
        if line.startswith(">>>>>>>"):
            inside = False
    return blocks, "\n".join(keep)


def commits(cwd: Path, base: str, head: str) -> list[str]:
    return git("log", "--no-merges", "--format=%h %cs %s", f"{base}..{head}", cwd=cwd).splitlines()


def analyze(
        name: str,
        cwd: Path,
        prefix: str,
        base: str,
        head: str,
        ours: str,
        config: dict,
        exclude: set[str]) -> Report:
    """按本地状态与 6 类维度分类官方改动；exclude 里的路径由调用方单独处理。"""
    skip, notes = config.get("skip", {}), config.get("notes", {})
    deferred, replaced = config.get("deferred", {}), config.get("svgReplaced", {})
    report = Report(name, base, head, commits(cwd, base, head))
    for line in git("diff", "--numstat", "--no-renames", base, head, cwd=cwd).splitlines():
        added, removed, path = line.split("\t", 2)
        report.numstat[path] = f"+{added}/-{removed}"
    raw_diff = git("diff", "--no-renames", "-U0", base, head, cwd=cwd)
    diff_by_file = split_diff_by_file(raw_diff)
    old, new, mine = tree(cwd, base), tree(cwd, head), tree(cwd, ours)
    status = git("diff", "--name-status", "--no-renames", base, head, cwd=cwd)
    for line in status.splitlines():
        kind, path = line.split("\t", 1)
        if path in exclude:
            continue
        full = prefix + path
        reason = lookup(skip, full)
        if reason:
            report.skipped.append(Entry(path, reason))
            continue
        # 本地同名 svg 盖住 png，官方对 png 的新增和修改归入跳过；删除照常分类。
        reason = lookup(replaced, full) if kind != "D" else None
        if reason and svg_sibling(path) in mine:
            report.skipped.append(Entry(path, reason))
            continue
        postponed = lookup(deferred, full)
        remark = f"暂缓项：{postponed}" if postponed else (lookup(notes, full) or "")
        local, target, origin = mine.get(path), new.get(path), old.get(path)
        if kind == "D" and local is None:
            report.synced.append(Entry(path, "本地也已删除"))
            continue
        if kind != "D" and local and target and local[0] == target[0]:
            report.synced.append(Entry(path, "与目标一致"))
            continue

        classified = classify_change(full, diff_by_file.get(path, ""))
        cats = classified.categories
        signals = classified.high_risk_signals

        if kind == "D":
            changed = "本地改过" if local[0] != origin[0] else "本地未改"
            note = "；".join(filter(None, (changed, remark)))
            report.deleted.append(Entry(path, note, categories=cats, signals=signals))
        elif kind == "A" and local is None:
            report.added.append(Entry(path, remark, categories=cats, signals=signals))
        elif kind == "A":
            report.merge.append(
                Entry(path, "双方都新增了这个文件，需要人工处理", -1, cats, signals),
            )
        elif local is None:
            report.merge.append(
                Entry(path, "本地已删除，官方有修改，需要人工处理", -1, cats, signals),
            )
        elif local[0] == origin[0]:
            report.take.append(Entry(path, remark, categories=cats, signals=signals))
        else:
            blocks, preview = rehearse(cwd, path, base, ours, head)
            note = remark
            if origin[1] > _SPLIT_MIN_SIZE and local[1] * 2 < origin[1]:
                note = "本地文件不到官方一半，可能已按职责拆分，需要把官方改动手动分发到拆分后的文件"
                blocks = -1
            elif blocks < 0:
                note = "二进制文件，需要人工处理"
            report.merge.append(Entry(path, note, blocks, cats, signals))
            if preview:
                report.conflicts.append(
                    f"{'=' * 70}\n{path}（{blocks} 块）\n{'=' * 70}\n{preview}",
                )
    return report


def write(out: Path, name: str, text: str) -> None:
    (out / name).write_text(text, encoding="utf-8", newline="\n")


def save(out: Path, stem: str, report: Report, cwd: Path) -> None:
    # 清单与冲突文件总是写出，内容为空也覆盖，避免重新生成后残留旧结果。
    for kind, entries in (
            ("take", report.take), ("merge", report.merge),
            ("added", report.added), ("deleted", report.deleted)):
        write(out, f"{stem}-{kind}.txt", "".join(f"{entry.path}\n" for entry in entries))
    write(out, f"{stem}-conflicts.txt", "\n\n".join(report.conflicts) + "\n")
    write(out, f"{stem}.md", render_repo_report(report))
    diff = run(["diff", "--no-renames", report.base, report.head], cwd).stdout
    (out / f"{stem}.diff").write_bytes(diff)


def anchor_failures(head: str, cmake_pin: str | None) -> list[str]:
    failures = set()
    for path, original in patch_anchors():
        if path.startswith("cmake/"):
            content = blob(ROOT / "cmake", cmake_pin, path[6:]) if cmake_pin else None
        else:
            content = blob(ROOT, head, path)
        text = (content or b"").decode("utf-8", errors="replace").replace("\r\n", "\n")
        if original not in text:
            failures.add(path)
    return sorted(failures)


def fork_branch(cwd: Path) -> str:
    done = run(["symbolic-ref", "--short", "refs/remotes/origin/HEAD"], cwd)
    branch = done.stdout.decode().strip().removeprefix("origin/")
    return branch or "fork 的默认分支"


def current_branch() -> str:
    done = run(["symbolic-ref", "--short", "HEAD"], ROOT)
    branch = done.stdout.decode("utf-8", errors="replace").strip()
    return branch or "HEAD"


def check(args: argparse.Namespace) -> int:
    current = load()["tdesktop"]
    items = fetch_releases()
    adapted = pick(items, current)
    newer = [release for release in items if release.key > adapted.key]
    print(f"Adapted upstream release: {current} ({adapted.channel}, {adapted.date})")
    if not newer:
        print(f"No newer upstream release; baseline stays at {current}.")
        return 0
    listed = ", ".join(f"{release.version} ({release.date})" for release in newer)
    print(f"Upstream has {len(newer)} newer releases: {listed}")
    target = newer[-1]
    count = len(git("rev-list", f"{adapted.commit}..{target.commit}").splitlines())
    old, new = submodules(adapted.commit), submodules(target.commit)
    moved = sorted(path for path in old.keys() | new.keys() if old.get(path) != new.get(path))
    print(f"{current} -> {target.version}: {count} new upstream commits, "
          f"{len(moved)} changed submodules{(': ' + ', '.join(moved)) if moved else ''}")
    print("Generate a synchronization report: python .codex/skills/upstream-sync/scripts/upstream.py report")
    return 0


def report(args: argparse.Namespace) -> int:
    config = load()
    items = fetch_releases()
    base = pick(items, args.base or config["tdesktop"])
    head = select_target(items, args.to)
    if head.key <= base.key:
        print(f"Target {head.version} is not newer than baseline {base.version}; nothing to synchronize.")
        return 0
    dirty = bool(git("status", "--porcelain", "--untracked-files=no").strip())
    if dirty:
        print("Warning: the working tree has uncommitted changes; the report only uses committed HEAD.")

    record_name, record_file, out = resolve_record(
        RECORD_DIR, head.version, args.record, args.stage,
    )
    out.mkdir(parents=True, exist_ok=True)
    old, new = submodules(base.commit), submodules(head.commit)

    print(f"Analyzing tdesktop {base.version} -> {head.version}...")
    tdesktop = analyze(
        "tdesktop", ROOT, "", base.commit, head.commit, "HEAD", config,
        exclude=set(old) | set(new) | {".gitmodules"},
    )
    short = head.commit[:10]
    tdesktop.how = [
        "本仓库与官方没有共同的 git 历史，不能 `git merge`，按文件处理：",
        f"- 直接采用与官方新增：`git checkout {short} -- $(cat tdesktop-take.txt tdesktop-added.txt)`",
        f"- 需要合并：`git diff {base.commit[:10]} {short} -- $(cat tdesktop-merge.txt) | git apply -3`，"
        "冲突对照 `tdesktop-conflicts.txt` 解决；标注需要人工处理与零冲突复核的文件必须逐项核对。",
        "- 官方删除：逐个决定，跟随时 `git rm <路径>`。",
    ]
    save(out, "tdesktop", tdesktop, ROOT)
    rows = [(tdesktop, "tdesktop.md", "按文件合并")]

    unchanged, changes = [], []
    for path in sorted(old.keys() | new.keys()):
        before, after = old.get(path), new.get(path)
        if before == after:
            unchanged.append(path)
            continue
        if not before or not after:
            changes.append(
                f"- `{path}`："
                + (f"官方新增，指向 `{after[0][:10]}`（{after[1]}）" if after else "官方已删除"),
            )
            continue
        if before[1] != after[1]:
            changes.append(f"- `{path}`：官方地址从 {before[1]} 改为 {after[1]}")
        cwd, ours = ROOT / path, gitlink(path)
        if not (cwd / ".git").exists() or not ours:
            changes.append(f"- `{path}`：本地没有这个子模块的仓库，无法分析")
            continue
        print(f"Analyzing {path}...")
        missing = [sha for sha in (before[0], after[0]) if not has_commit(cwd, sha)]
        if missing:
            git("fetch", "--no-tags", after[1], *missing, cwd=cwd)
        finished = contains(cwd, after[0], ours)
        custom = not finished and ours != before[0]
        target = after[0][:10]
        git_sub = f"git -c safe.directory='*' -C {path}"
        fetch = f"`{git_sub} fetch {after[1]} {target}`"
        if finished:
            module = Report(path, before[0], after[0], commits(cwd, before[0], after[0]), finished=True)
            module.how = [f"本地指针 `{ours[:10]}` 已包含官方目标提交，不需要处理。"]
            state = "已包含目标"
        elif custom:
            module = analyze(path, cwd, path + "/", before[0], after[0], ours, config, exclude=set())
            state = "fork，需要合并"
            module.how = [
                f"本地 fork 指向 `{ours[:10]}`，与官方历史相通，在子模块里合并：",
                f"1. {fetch}，然后 `{git_sub} merge {target}`，冲突对照 `{path.replace('/', '-')}-conflicts.txt`。",
                f"2. 编译通过后推送到 fork 的 `{fork_branch(cwd)}` 分支，再在主仓库 `git add {path}`。",
            ]
        else:
            module = analyze(path, cwd, path + "/", before[0], after[0], before[0], config, exclude=set())
            state = "未定制，更新指针"
            module.how = [
                "本地没有定制，把子模块指针更新到目标提交即可：",
                f"{fetch}，然后 `{git_sub} checkout {target}`，再在主仓库 `git add {path}`。",
            ]
        stem = path.replace("/", "-")
        save(out, stem, module, cwd)
        rows.append((module, f"{stem}.md", state))

    local_only = sorted(set(submodules("HEAD")) - set(new))
    anchors = anchor_failures(head.commit, new.get("cmake", (None,))[0])
    flagged = []
    for item, _, _ in rows:
        for entry in item.merge + item.take + item.added + item.deleted:
            if entry.note and entry.note not in ("本地改过", "本地未改"):
                flagged.append(f"- {item.name}：`{entry.path}`：{entry.note}")

    head_sha = git("rev-parse", "--short", "HEAD").strip()
    overview = render_overview(
        base_version=base.version,
        head_version=head.version,
        record_name=record_name,
        head_sha=head_sha,
        dirty=dirty,
        rows=rows,
        flagged=flagged,
        deferred=config.get("deferred", {}),
        changes=changes,
        local_only=local_only,
        unchanged=unchanged,
        anchors=anchors,
    )
    write(out, "README.md", overview)
    write(out, "categories.md", render_categories_index(base.version, head.version, rows))

    created = ensure_record_file(
        record_file=record_file,
        record_name=record_name,
        base_version=base.version,
        head_version=head.version,
        branch=current_branch(),
        head_sha=head_sha,
        dirty=dirty,
        rows=rows,
    )
    rel_out = out.relative_to(ROOT).as_posix()
    rel_record = record_file.relative_to(ROOT).as_posix()
    print(f"Report saved to {rel_out}/README.md")
    print(f"6-category index saved to {rel_out}/categories.md")
    if created:
        print(f"Created stage record: {rel_record}")
    else:
        print(f"Kept existing stage record: {rel_record}")
    return 0


def lagging(target: Release) -> list[str]:
    """已提交的子模块指针必须等于或包含官方该版本的指针。"""
    problems = []
    for path, (sha, url) in sorted(submodules(target.commit).items()):
        ours, cwd = gitlink(path), ROOT / path
        if ours == sha:
            continue
        if not ours or not (cwd / ".git").exists():
            problems.append(f"{path}: local submodule is missing; cannot verify")
            continue
        if not has_commit(cwd, sha):
            git("fetch", "--no-tags", url, sha, cwd=cwd)
        if not contains(cwd, sha, ours):
            problems.append(f"{path}: committed revision {ours[:10]} does not contain upstream {sha[:10]}")
    return problems


def done(args: argparse.Namespace) -> int:
    config = load()
    items = fetch_releases()
    target = select_target(items, args.version)
    current = pick(items, config["tdesktop"])
    if target.key <= current.key:
        print(f"Upstream {current.version} is already recorded; {target.version} is not newer.")
        return 0 if target == current else 1
    problems = lagging(target)
    if problems:
        print(f"Cannot record {target.version}; these submodules are behind upstream:")
        print("\n".join(f"  {problem}" for problem in problems))
        return 1
    config["tdesktop"] = target.version
    TRACKING.write_text(
        json.dumps(config, ensure_ascii=False, indent=2) + "\n", encoding="utf-8", newline="\n")
    print(f"Recorded upstream {target.version} ({target.date}).")
    for path, reason in config.get("deferred", {}).items():
        print(f"  Still deferred: {path}: {reason}")
    print(f"Next, use version-bump to update the application version to {target.version}.")
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)

    command = sub.add_parser("check", help="查看官方是否有更新版本")
    command.set_defaults(run=check)

    command = sub.add_parser("report", help="在 build/record 中生成 6 类分类同步报告")
    command.add_argument("--to", help="目标版本，默认官方最新 tag，包含测试版")
    command.add_argument("--base", help="基线版本，默认 upstream.json 登记的版本")
    command.add_argument(
        "--record",
        help="显式指定记录名（不含 .md），如 '20261217-7.6.0 版本上游同步适配-1'",
    )
    command.add_argument(
        "--stage",
        type=int,
        help="指定阶段序号（>=1）；默认复用同目标版本的最新阶段，无记录时创建阶段 1",
    )
    command.set_defaults(run=report)

    command = sub.add_parser("done", help="适配完成后登记新的官方版本")
    command.add_argument("version", help="已适配的官方版本，如 7.3.0")
    command.set_defaults(run=done)

    args = parser.parse_args()
    return args.run(args)


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    sys.exit(main())
