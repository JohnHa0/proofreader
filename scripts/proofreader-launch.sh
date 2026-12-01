#!/usr/bin/env bash
# proofreader-launch.sh — 便携包启动脚本（implement.md P6.3）
# 定位便携包内资源、按需设置 Qt 平台插件/环境变量，然后启动 CLI（默认）或 GUI。
# 用法:
#   ./proofreader-launch.sh                 # 等价 proofreader-cli --version
#   ./proofreader-launch.sh check <file> --mode rules
#   ./proofreader-launch.sh gui             # 启动 GUI（需显示环境）
#   ./proofreader-launch.sh apply <src.docx> --output <out.docx>
set -u

# 定位脚本所在 bin 目录及其上级（= 便携包根或安装前缀）
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/.." && pwd)"

# 可选运行库前缀：显式指定优先，其次使用已激活的 conda 环境。
# 不改系统库；系统依赖齐全时无需设置。
RUNTIME_PREFIX="${PROOF_RUNTIME_PREFIX:-${CONDA_PREFIX:-}}"
if [ -n "$RUNTIME_PREFIX" ]; then
  if [ ! -d "$RUNTIME_PREFIX/lib" ]; then
    echo "ERROR: 运行库目录不存在：$RUNTIME_PREFIX/lib" >&2
    exit 1
  fi
  export LD_LIBRARY_PATH="$RUNTIME_PREFIX/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
  if [ -d "$RUNTIME_PREFIX/plugins/platforms" ]; then
    export QT_QPA_PLATFORM_PLUGIN_PATH="$RUNTIME_PREFIX/plugins/platforms"
  fi
fi

# The model edition ships its matching ORT library separately from system Qt.
if [ -d "$ROOT/lib/proofreader" ]; then
  export LD_LIBRARY_PATH="$ROOT/lib/proofreader${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
fi

# 资源目录（规则包 / 专名词典）：优先包内 share/proofreader，其次随二进制
RES_DATA="$ROOT/share/proofreader"
if [ -f "$RES_DATA/rules/builtin_rules.json" ]; then
  export PROOF_RULES_PATH="${PROOF_RULES_PATH:-$RES_DATA/rules/builtin_rules.json}"
  export PROOF_TERMINOLOGY_PATH="${PROOF_TERMINOLOGY_PATH:-$RES_DATA/dictionaries/terminology.json}"
fi

# 无显示环境时回退 offscreen（离屏冒烟用）
if [ -z "${QT_QPA_PLATFORM:-}" ] && [ ! -e "/dev/fb0" ] && [ -z "${DISPLAY:-}" ]; then
  export QT_QPA_PLATFORM="${QT_QPA_PLATFORM:-offscreen}"
fi

CLI="$HERE/proofreader-cli"
GUI="$HERE/proofreader-gui"
[ -x "$CLI" ] || { echo "ERROR: 未找到 $CLI" >&2; exit 1; }

case "${1:-}" in
  gui)
    shift
    [ -x "$GUI" ] || { echo "ERROR: 本包未包含 GUI（--without-gui 构建）" >&2; exit 1; }
    exec "$GUI" "$@"
    ;;
  "")
    exec "$CLI" --version
    ;;
  *)
    exec "$CLI" "$@"
    ;;
esac
