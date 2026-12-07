#!/usr/bin/env bash
set -euo pipefail

libraries_dir=${1:-Libraries}
target_arch=${2:-}
test -d "$libraries_dir"
strip_tool=${STRIP:-strip}
lipo_tool=${LIPO:-lipo}
jobs=${JOBS:-$(sysctl -n hw.ncpu 2>/dev/null || nproc 2>/dev/null || echo 4)}

before=$(du -sk "$libraries_dir" | cut -f1)

# Rust 依赖会从缓存源码重新构建，空模块也必须保留。
sources=(
  '(' -path '*/tlottie/*' -o -path '*/wallet-engine/*' \
    -o -path '*/tinyasr/*' -o -path '*/tinylid/*' \
    -o -path '*/tmath/*' -o -path '*/tmarkdown/*' ')'
)
find "$libraries_dir" \
  '(' \
    '(' "${sources[@]}" \
      '(' -name '.git' -o -path '*/.git/*' -o -name 'target' -o -path '*/target/*' ')' \
    ')' \
    -o '(' \
      ! '(' \
        -name '*.a' \
        -o -name '*.h' \
        -o -name '*.hpp' \
        -o -name '*.inc' \
        -o -name '*.cmake' \
        -o -name '*.pc' \
        -o -path '*/include/*' \
        -o -path '*/objects-*' \
        -o -path '*/cache_keys/*' \
        -o -path '*/patches/*' \
        -o "${sources[@]}" \
        -o -path '*/src/wallet_engine/*' \
        -o -perm +111 \
      ')' \
      -type f \
    ')' \
    -o '(' -empty ! "${sources[@]}" ')' \
  ')' \
  -delete

# 单架构构建仓可选按目标架构瘦身 Fat 归档，并并行剥离调试信息。
export STRIP_TOOL="$strip_tool"
export LIPO_TOOL="$lipo_tool"
export TARGET_ARCH="$target_arch"
fail_log=$(mktemp)
trap 'rm -f "$fail_log"' EXIT
export FAIL_LOG="$fail_log"

find "$libraries_dir" -type f \( -name '*.a' -o -name '*.o' \) -print0 \
  | xargs -0 -P "$jobs" -n 16 bash -c '
    for file in "$@"; do
      if [ -n "$TARGET_ARCH" ]; then
        archs=$("$LIPO_TOOL" -archs "$file" 2>/dev/null || true)
        case " $archs " in
          *" $TARGET_ARCH "*)
            if [ "${archs#* }" != "$archs" ]; then
              tmp="${file}.thin.$$"
              if "$LIPO_TOOL" "$file" -thin "$TARGET_ARCH" -output "$tmp" 2>/dev/null; then
                mv -f "$tmp" "$file"
              else
                rm -f "$tmp"
              fi
            fi
            ;;
        esac
      fi
      if ! "$STRIP_TOOL" -S "$file" 2>/dev/null; then
        echo "::warning file=${file}::Skipping dependency file unsupported by strip"
        printf "1\n" >> "$FAIL_LOG"
      fi
    done
  ' _

strip_failures=$(wc -l < "$fail_log" | tr -d ' ')
echo "Skipped strip files: $strip_failures"

after=$(du -sk "$libraries_dir" | cut -f1)
echo "Libraries cache: $((before * 1024)) -> $((after * 1024)) bytes"
