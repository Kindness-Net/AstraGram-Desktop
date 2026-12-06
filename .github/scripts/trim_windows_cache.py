#!/usr/bin/env python3
"""裁掉 Windows 依赖构建中间文件与冗余源码树，保留 Qt 安装对象与阶段标记。"""

from __future__ import annotations

import sys

sys.dont_write_bytecode = True

import os

os.environ["PYTHONDONTWRITEBYTECODE"] = "1"

import argparse
from pathlib import Path
import shutil
import stat

_INTERMEDIATE_SUFFIXES = {".obj", ".pdb", ".pch", ".ilk", ".tlog", ".idb"}


def is_qt_installed_object(path: Path) -> bool:
    parts = path.parts
    for index, part in enumerate(parts):
        if part.startswith("Qt-"):
            relative = parts[index + 1 : -1]
            return any(item.startswith("objects-") for item in relative)
    return False


def _remove_readonly(func, path, _exc_info) -> None:
    os.chmod(path, stat.S_IWRITE | stat.S_IREAD)
    func(path)


def _rmtree(path: Path) -> bool:
    if not path.exists():
        return False
    shutil.rmtree(path, onerror=_remove_readonly)
    return True


def prune_redundant_trees(roots: list[Path]) -> list[Path]:
    """清理运行期与增量缓存键均不依赖的 .git、Qt 源码树、Rust target 与包缓存。"""
    removed: list[Path] = []
    for root in roots:
        if not root.is_dir():
            raise FileNotFoundError(f"Cache root not found: {root}")
        # 删除全部 .git 目录，单 Qt5 即含百万级历史对象。
        for git_dir in sorted(root.rglob(".git")):
            if git_dir.is_dir() and _rmtree(git_dir):
                removed.append(git_dir)
        # Qt 安装产物位于同级 Qt-<版本>，源与构建目录 qt_<版本> 可安全移除。
        for arch_dir in root.iterdir():
            if not arch_dir.is_dir():
                continue
            for entry in list(arch_dir.iterdir()):
                if entry.is_dir() and entry.name.startswith("qt_"):
                    installed = arch_dir / ("Qt-" + entry.name.removeprefix("qt_"))
                    if installed.is_dir() and _rmtree(entry):
                        removed.append(entry)
            rust_target = arch_dir / "tdesktop_rust" / "target"
            if rust_target.is_dir() and _rmtree(rust_target):
                removed.append(rust_target)
        pacman_cache = root / "msys64" / "var" / "cache" / "pacman" / "pkg"
        if pacman_cache.is_dir() and _rmtree(pacman_cache):
            removed.append(pacman_cache)
    return removed


def trim_intermediate_files(roots: list[Path]) -> list[Path]:
    """删除可重建中间文件，并按 objects-* 目录保留 Qt CMake 引用的安装对象。"""
    removed: list[Path] = []
    for root in roots:
        if not root.is_dir():
            raise FileNotFoundError(f"Cache root not found: {root}")
        for path in root.rglob("*"):
            if not path.is_file() or path.suffix.lower() not in _INTERMEDIATE_SUFFIXES:
                continue
            if is_qt_installed_object(path):
                continue
            path.unlink()
            removed.append(path)
    return removed


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("roots", nargs="+", type=Path)
    args = parser.parse_args()
    pruned_dirs = prune_redundant_trees(args.roots)
    removed = trim_intermediate_files(args.roots)
    print(f"Pruned {len(pruned_dirs)} redundant directories and removed {len(removed)} intermediate files.")


if __name__ == "__main__":
    main()
