#!/usr/bin/env bash
# package_native.sh — 生成当前架构极简安装包（CPack .deb + .tar.xz）+ 自动版本号 + SHA256SUMS
# 用法:
#   bash scripts/package_native.sh                                   # 自动版本号 + 构建并输出极简安装包
#   bash scripts/package_native.sh --variant lite --ubuntu ubuntu24.04
#   bash scripts/package_native.sh --build-dir build/pkg --version 0.8.1
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"

BUILD_DIR=""
VERSION=""
VARIANT="standard"
UBUNTU_TAG=""
DIST="$ROOT/dist"
GENERATORS="TXZ;DEB"
ENABLE_LTO="ON"

usage() {
  echo "用法: bash scripts/package_native.sh [--build-dir <dir>] [--version <v>] [--variant standard|lite] [--ubuntu <tag>] [--dist <dir>] [--generators <TXZ;DEB>]"
}
die() { echo "ERROR: $*" >&2; exit 1; }

while [ $# -gt 0 ]; do
  case "$1" in
    --build-dir) BUILD_DIR="${2:-}"; shift 2 ;;
    --version) VERSION="${2:-}"; shift 2 ;;
    --variant) VARIANT="${2:-}"; shift 2 ;;
    --ubuntu) UBUNTU_TAG="${2:-}"; shift 2 ;;
    --dist) DIST="${2:-}"; shift 2 ;;
    --generators) GENERATORS="${2:-}"; shift 2 ;;
    --no-lto) ENABLE_LTO="OFF"; shift ;;
    -h|--help) usage; exit 0 ;;
    *) usage; die "未知选项: $1" ;;
  esac
done

if [ -z "$VERSION" ]; then
  VERSION="$(bash "$SCRIPT_DIR/resolve_version.sh")"
fi

if [ -z "$BUILD_DIR" ]; then
  BUILD_DIR="$ROOT/build/pkg-${VARIANT}"
fi

WITH_ONNX="ON"
BUNDLE_ORT="ON"
if [ "$VARIANT" = "lite" ]; then
  WITH_ONNX="OFF"
  BUNDLE_ORT="OFF"
elif [ "$VARIANT" != "standard" ]; then
  die "--variant 仅支持 standard 或 lite（当前: $VARIANT）"
fi

command -v cmake >/dev/null 2>&1 || die "未找到 cmake。"
command -v cpack >/dev/null 2>&1 || die "未找到 cpack（随 cmake 提供）。"
command -v dpkg-deb >/dev/null 2>&1 || echo "WARN: 未找到 dpkg-deb，.deb 生成可能失败。"

echo "== package_native.sh =="
echo "version=$VERSION variant=$VARIANT ubuntu_tag=${UBUNTU_TAG:-none} build_dir=$BUILD_DIR dist=$DIST"

cmake -S "$ROOT" -B "$BUILD_DIR" \
  -DCMAKE_BUILD_TYPE=Release \
  -DPROOF_BUILD_TESTS=OFF \
  -DPROOF_WITH_ONNX="$WITH_ONNX" \
  -DPROOF_BUNDLE_ONNX_RUNTIME="$BUNDLE_ORT" \
  -DPROOF_PACKAGE_VARIANT="$VARIANT" \
  -DPROOF_VERSION_STRING="$VERSION" \
  -DPROOF_PACKAGE_VERSION="$VERSION" \
  -DPROOF_UBUNTU_TAG="$UBUNTU_TAG" \
  -DPROOF_SLIM_INSTALL=ON \
  -DPROOF_SIZE_OPTIMIZE=ON \
  -DPROOF_ENABLE_LTO="$ENABLE_LTO"

cmake --build "$BUILD_DIR" --parallel

mkdir -p "$DIST"
DIST_ABS="$(cd "$DIST" && pwd)"
( cd "$ROOT" && cpack --config "$BUILD_DIR/CPackConfig.cmake" -G "$GENERATORS" -B "$DIST_ABS" ) \
  || die "cpack 打包失败。"

# 清理 CPack 临时目录并生成 SHA256SUMS
rm -rf "$DIST_ABS/_CPack_Packages"
(
  cd "$DIST"
  shopt -s nullglob
  files=( *.deb *.tar.xz *.tar.gz )
  if [ "${#files[@]}" -gt 0 ]; then
    sha256sum "${files[@]}" > SHA256SUMS
  fi
)

echo
echo "== 产物清单（$DIST）=="
ls -lh "$DIST"/*.deb "$DIST"/*.tar.* 2>/dev/null || true
echo
if [ -f "$DIST/SHA256SUMS" ]; then
  echo "== SHA256SUMS =="
  cat "$DIST/SHA256SUMS"
fi
