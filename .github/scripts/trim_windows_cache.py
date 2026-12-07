#!/usr/bin/env python3
"""裁掉 Windows 依赖构建中间文件与冗余源码树，保留 Qt 安装对象、字体头文件与阶段标记。"""

from __future__ import annotations

import sys

sys.dont_write_bytecode = True

import os

os.environ["PYTHONDONTWRITEBYTECODE"] = "1"

import argparse
from pathlib import Path
import shutil
import stat
import subprocess
import tempfile

_INTERMEDIATE_SUFFIXES = {".obj", ".pdb", ".pch", ".ilk", ".tlog", ".idb"}
_QT_FONT_SUBPATHS = (
    Path("qtbase/src/3rdparty/freetype/include"),
    Path("qtbase/src/3rdparty/harfbuzz-ng/src"),
)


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


def _qt_font_headers_present(qt_src: Path) -> bool:
    return (
        (qt_src / "qtbase/src/3rdparty/freetype/include/ft2build.h").is_file()
        and (qt_src / "qtbase/src/3rdparty/harfbuzz-ng/src/hb.h").is_file()
    )


def _trim_qt_source_tree(qt_src: Path) -> bool:
    """只保留 emoji_font.cpp 依赖的 freetype/harfbuzz 头文件，移除其余数 GB Qt 源码与构建目录。"""
    with tempfile.TemporaryDirectory(prefix="qt-font-headers-") as tmp:
        stash = Path(tmp)
        preserved = []
        for rel in _QT_FONT_SUBPATHS:
            src = qt_src / rel
            if src.is_dir():
                dst = stash / rel
                dst.parent.mkdir(parents=True, exist_ok=True)
                shutil.copytree(src, dst)
                preserved.append(rel)
        if not _rmtree(qt_src):
            return False
        for rel in preserved:
            dst = qt_src / rel
            dst.parent.mkdir(parents=True, exist_ok=True)
            shutil.copytree(stash / rel, dst)
    return True


def _restore_qt_font_headers(arch_dir: Path, qt_version: str) -> None:
    """若已裁剪的 Qt-<ver> 缺少 freetype/harfbuzz 源码头文件，从对应 qtbase tag 稀疏补齐。"""
    qt_src = arch_dir / f"qt_{qt_version}"
    if _qt_font_headers_present(qt_src):
        return
    with tempfile.TemporaryDirectory(prefix="qt-font-fetch-") as tmp:
        clone_dir = Path(tmp) / "qtbase"
        subprocess.run(
            [
                "git", "clone",
                "--filter=blob:none",
                "--no-checkout",
                "--depth", "1",
                "--branch", f"v{qt_version}",
                "https://github.com/qt/qtbase.git",
                str(clone_dir),
            ],
            check=True,
        )
        subprocess.run(
            [
                "git", "-C", str(clone_dir), "sparse-checkout", "set",
                "src/3rdparty/freetype/include",
                "src/3rdparty/harfbuzz-ng/src",
            ],
            check=True,
        )
        subprocess.run(["git", "-C", str(clone_dir), "checkout"], check=True)
        for rel in _QT_FONT_SUBPATHS:
            src_rel = rel.relative_to("qtbase")
            src = clone_dir / src_rel
            dst = qt_src / rel
            if dst.exists():
                _rmtree(dst)
            dst.parent.mkdir(parents=True, exist_ok=True)
            shutil.copytree(src, dst)


def prune_redundant_trees(roots: list[Path], *, restore_qt_headers: bool = True) -> list[Path]:
    """清理运行期与增量缓存键均不依赖的 .git、Qt 源码树、Rust target 与包缓存。"""
    removed: list[Path] = []
    for root in roots:
        if not root.is_dir():
            raise FileNotFoundError(f"Cache root not found: {root}")
        # 删除全部 .git 目录，单 Qt 即含大量历史对象。
        for git_dir in sorted(root.rglob(".git")):
            if git_dir.is_dir() and _rmtree(git_dir):
                removed.append(git_dir)
        # Qt 安装产物位于同级 Qt-<版本>，qt_<版本> 仅保留 emoji_font.cpp 所需的字体头文件。
        for arch_dir in root.iterdir():
            if not arch_dir.is_dir():
                continue
            for entry in list(arch_dir.iterdir()):
                if entry.is_dir() and entry.name.startswith("qt_"):
                    installed = arch_dir / ("Qt-" + entry.name.removeprefix("qt_"))
                    if installed.is_dir() and _trim_qt_source_tree(entry):
                        removed.append(entry)
            if restore_qt_headers:
                for entry in list(arch_dir.iterdir()):
                    if entry.is_dir() and entry.name.startswith("Qt-"):
                        _restore_qt_font_headers(arch_dir, entry.name.removeprefix("Qt-"))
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
