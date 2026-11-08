#!/usr/bin/env bash
# build_native.sh — 当前 Linux 主机原生构建（统一入口，implement.md P6.2）
# 参数解析 + 失败诊断。示例:
#   bash scripts/build_native.sh --release --with-gui --without-onnx
#   bash scripts/build_native.sh --release --with-gui --with-onnx
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"

BUILD_TYPE="Release"
WITH_GUI="ON"
WITH_ONNX="OFF"
WITH_HUNSPELL="ON"
WITH_TESTS="ON"
BUILD_DIR=""
JOBS="$(nproc 2>/dev/null || echo 2)"

usage() {
  cat <<'USAGE'
build_native.sh — proofreader 当前 Linux 主机原生构建（统一入口，implement.md P6.2）

选项:
  --release | --debug             构建类型（默认 release）
  --with-gui | --without-gui      是否构建 GUI（默认 with）
  --with-onnx | --without-onnx    是否启用 ONNX Runtime（默认 without；需 ORT 已安装，否则报错）
  --with-hunspell | --without-hunspell  是否启用 Hunspell 英文拼写（默认 with）
  --with-tests | --without-tests  是否构建 CTest 测试（默认 with）
  --build-dir <dir>               构建目录（默认 build/<config>）
  --jobs <n>                      并行任务数（默认 nproc）
  -h, --help                      显示帮助
USAGE
}

die() { echo "ERROR: $*" >&2; exit 1; }

while [ $# -gt 0 ]; do
  case "$1" in
    --release) BUILD_TYPE="Release"; shift ;;
    --debug)   BUILD_TYPE="Debug"; shift ;;
    --with-gui) WITH_GUI="ON"; shift ;;
    --without-gui) WITH_GUI="OFF"; shift ;;
    --with-onnx) WITH_ONNX="ON"; shift ;;
    --without-onnx) WITH_ONNX="OFF"; shift ;;
    --with-hunspell) WITH_HUNSPELL="ON"; shift ;;
    --without-hunspell) WITH_HUNSPELL="OFF"; shift ;;
    --with-tests) WITH_TESTS="ON"; shift ;;
    --without-tests) WITH_TESTS="OFF"; shift ;;
    --build-dir) BUILD_DIR="${2:-}"; shift 2 ;;
    --jobs) JOBS="${2:-}"; shift 2 ;;
    -h|--help) usage; exit 0 ;;
    *) usage; die "未知选项: $1" ;;
  esac
done

[ -n "$BUILD_DIR" ] || BUILD_DIR="$ROOT/build/$(echo "$BUILD_TYPE" | tr '[:upper:]' '[:lower:]')"
[ "$JOBS" -ge 1 ] 2>/dev/null || die "--jobs 需为正整数（收到: $JOBS）"

# --- 依赖诊断（离线环境须预装；缺失时给出准确包名，不自动联网） ---
command -v cmake >/dev/null 2>&1 || die "未找到 cmake。离线环境需预先安装 cmake（不自动联网）。"
if ! command -v qmake >/dev/null 2>&1 && [ ! -d "${CONDA_PREFIX:-}/lib/cmake/Qt5" ]; then
  die "未找到 Qt5（qmake 或 Qt5Config.cmake）。需预装 Qt5 开发包：apt libqt5core5a-dev libqt5xml5a-dev libqt5widgets5a-dev（或 conda qt=5.15）。"
fi
pkg-config --exists Qt5Core 2>/dev/null || echo "WARN: pkg-config 未解析到 Qt5Core（将回退 CMake 的 find_package；离线环境建议设置 PKG_CONFIG_PATH）。"

if [ "$WITH_ONNX" = "ON" ]; then
  if ! { pkg-config --exists onnxruntime 2>/dev/null || [ -d "${CONDA_PREFIX:-}/include/onnxruntime" ]; }; then
    die "--with-onnx 需要预先安装 ONNX Runtime（pkg-config 'onnxruntime' 或 conda onnxruntime）。当前基线为 --without-onnx；无 ORT 时推理本体 BLOCKED（见 docs/PACKAGING.md）。"
  fi
fi

echo "== build_native.sh =="
echo "type=$BUILD_TYPE gui=$WITH_GUI onnx=$WITH_ONNX hunspell=$WITH_HUNSPELL tests=$WITH_TESTS jobs=$JOBS"
echo "build-dir=$BUILD_DIR"

# conda 激活时把其前缀加入 CMAKE_PREFIX_PATH，便于 find_package 定位 Qt5/libzip 等。
CMAKE_ARGS=()
if [ -n "${CONDA_PREFIX:-}" ] && [ -d "${CONDA_PREFIX}/lib/cmake/Qt5" ]; then
  CMAKE_ARGS+=(-DCMAKE_PREFIX_PATH="${CONDA_PREFIX}")
  echo "CMAKE_PREFIX_PATH=${CONDA_PREFIX}"
fi

cmake -S "$ROOT" -B "$BUILD_DIR" \
  -DCMAKE_BUILD_TYPE="$BUILD_TYPE" \
  "${CMAKE_ARGS[@]}" \
  -DPROOF_BUILD_GUI="$WITH_GUI" \
  -DPROOF_WITH_ONNX="$WITH_ONNX" \
  -DPROOF_WITH_HUNSPELL="$WITH_HUNSPELL" \
  -DPROOF_BUILD_TESTS="$WITH_TESTS" \
  || die "CMake 配置失败。常见原因：缺 Qt5/libzip/hunspell 开发包；诊断见 docs/PACKAGING.md。"

cmake --build "$BUILD_DIR" --parallel "$JOBS" \
  || die "编译失败（见上方输出）。"

echo "== 构建完成: $BUILD_DIR =="
