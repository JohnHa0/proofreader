#!/usr/bin/env bash
# package_native.sh — 生成当前架构安装包（CPack .deb + .tar.gz）+ SHA256SUMS（implement.md P6.2/P6.3）
# 用法:
#   bash scripts/package_native.sh                 # 用已存在的 build/release
#   bash scripts/package_native.sh --build-dir <d> # 指定构建目录
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"

BUILD_DIR="$ROOT/build/release"
VERSION="$(grep -oP 'project\(proofreader VERSION \K[0-9.]+' "$ROOT/CMakeLists.txt" | head -1 || echo 0.1.0)"
DIST="$ROOT/dist"

usage() { echo "用法: bash scripts/package_native.sh [--build-dir <dir>] [--version <v>] [--dist <dir>]"; }
die() { echo "ERROR: $*" >&2; exit 1; }

while [ $# -gt 0 ]; do
  case "$1" in
    --build-dir) BUILD_DIR="${2:-}"; shift 2 ;;
    --version) VERSION="${2:-}"; shift 2 ;;
    --dist) DIST="${2:-}"; shift 2 ;;
    -h|--help) usage; exit 0 ;;
    *) usage; die "未知选项: $1" ;;
  esac
done

[ -f "$BUILD_DIR/CPackConfig.cmake" ] || {
  echo "INFO: 未发现 $BUILD_DIR/CPackConfig.cmake，先执行构建…"
  bash "$SCRIPT_DIR/build_native.sh" --release --build-dir "$BUILD_DIR"
}

command -v cpack >/dev/null 2>&1 || die "未找到 cpack（随 cmake 提供）。"
command -v dpkg-deb >/dev/null 2>&1 || echo "WARN: 未找到 dpkg-deb，.deb 生成可能失败（.tar.gz 仍可产出）。"

mkdir -p "$DIST"
echo "== package_native.sh =="
echo "version=$VERSION build-dir=$BUILD_DIR dist=$DIST"

# 生成 TGZ（便携包）+ DEB
( cd "$ROOT" && cpack --config "$BUILD_DIR/CPackConfig.cmake" -G "TGZ;DEB" --verbose -B "$DIST" ) \
  || die "cpack 失败（见上方输出）。"

# SHA256SUMS（仅针对本次产物）
( cd "$DIST" && sha256sum proofreader_"$VERSION"_*.tar.gz proofreader_"$VERSION"_*.deb > SHA256SUMS )

echo
echo "== 产物（$DIST）=="
ls -lh "$DIST"/proofreader_"$VERSION"_* 2>/dev/null || true
echo
echo "== SHA256SUMS =="
cat "$DIST/SHA256SUMS"
echo
echo "包体积（目标：规则版 <150MB，见 docs/PACKAGING.md 门禁）："
for p in "$DIST"/proofreader_"$VERSION"_*.tar.gz "$DIST"/proofreader_"$VERSION"_*.deb; do
  [ -e "$p" ] && du -h "$p"
done
