#!/usr/bin/env bash
# resolve_version.sh — 自动计算安装包与软件版本号（符合语义化版本及 Debian dpkg 版本排序规范）
# 优先级：
#   1. --override <ver> 或环境变量 PROOF_VERSION_OVERRIDE（自动剥离前导 v）
#   2. Git Tag 触发（GITHUB_REF_TYPE=tag 或当前 HEAD 精确命中 vX.Y.Z 标签） → 正式版 X.Y.Z
#   3. 日常分支/手动构建 → <CMakeLists基础版本>+git<YYYYMMDD>.<run>.g<short_sha>
#      （采用 '+' 连接，使 dpkg --compare-versions 满足：0.8.0 < 0.8.0+git... < 0.8.1，支持正式版平滑升级）
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"

OVERRIDE="${PROOF_VERSION_OVERRIDE:-}"
FORMAT="plain"

while [ $# -gt 0 ]; do
  case "$1" in
    --override) OVERRIDE="${2:-}"; shift 2 ;;
    --github-output) FORMAT="github"; shift ;;
    --env) FORMAT="env"; shift ;;
    -h|--help)
      echo "用法: bash scripts/resolve_version.sh [--override <ver>] [--github-output | --env]"
      exit 0
      ;;
    *)
      echo "未知参数: $1" >&2
      exit 2
      ;;
  esac
done

BASE_VER="$(sed -n 's/^project(proofreader VERSION \([0-9][0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt" | head -n 1)"
[ -n "$BASE_VER" ] || BASE_VER="0.8.0"

IS_RELEASE="false"
RESOLVED_VER=""

sanitize_ver() {
  local raw="$1"
  raw="${raw#v}"
  raw="${raw#V}"
  # Debian 版本号仅允许字母、数字及 . + ~ - :
  printf '%s' "$raw" | tr -cd 'A-Za-z0-9.+~-'
}

if [ -n "$OVERRIDE" ]; then
  RESOLVED_VER="$(sanitize_ver "$OVERRIDE")"
  if [[ "$RESOLVED_VER" =~ ^[0-9]+\.[0-9]+\.[0-9]+([.-][A-Za-z0-9.]+)?$ ]]; then
    IS_RELEASE="true"
  fi
elif [ "${GITHUB_REF_TYPE:-}" = "tag" ] && [[ "${GITHUB_REF_NAME:-}" =~ ^[vV]?[0-9]+\.[0-9]+\.[0-9]+ ]]; then
  RESOLVED_VER="$(sanitize_ver "${GITHUB_REF_NAME}")"
  IS_RELEASE="true"
else
  EXACT_TAG="$(git -C "$ROOT" describe --tags --exact-match 2>/dev/null || true)"
  if [[ "$EXACT_TAG" =~ ^[vV][0-9]+\.[0-9]+\.[0-9]+ ]]; then
    RESOLVED_VER="$(sanitize_ver "$EXACT_TAG")"
    IS_RELEASE="true"
  else
    DATE_UTC="$(date -u +%Y%m%d)"
    SHORT_SHA="$(git -C "$ROOT" rev-parse --short=7 HEAD 2>/dev/null || echo local)"
    RUN_NO="${GITHUB_RUN_NUMBER:-0}"
    if [ "$RUN_NO" != "0" ] && [ -n "$RUN_NO" ]; then
      RESOLVED_VER="${BASE_VER}+git${DATE_UTC}.${RUN_NO}.g${SHORT_SHA}"
    else
      RESOLVED_VER="${BASE_VER}+git${DATE_UTC}.g${SHORT_SHA}"
    fi
  fi
fi

case "$FORMAT" in
  github)
    echo "version=${RESOLVED_VER}"
    echo "base_version=${BASE_VER}"
    echo "is_release=${IS_RELEASE}"
    ;;
  env)
    echo "PROOF_RESOLVED_VERSION=${RESOLVED_VER}"
    echo "PROOF_BASE_VERSION=${BASE_VER}"
    echo "PROOF_IS_RELEASE=${IS_RELEASE}"
    ;;
  *)
    echo "${RESOLVED_VER}"
    ;;
esac
