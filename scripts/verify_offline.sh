#!/usr/bin/env bash
# verify_offline.sh — 离线安装/构建验证（implement.md P6.3 / P7 全离线门禁）
# 只读校验：`file` 架构正确、`ldd` 无 "not found"、CLI 可离线运行、规则/词典资源齐全、
# 写回只产新副本（不覆盖原件）。全程不联网。
# 用法:
#   bash scripts/verify_offline.sh                     # 校验 build/release
#   bash scripts/verify_offline.sh --build-dir <d>
#   bash scripts/verify_offline.sh --extract <pkg.tar.gz>   # 校验已解包的便携包
set -u

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
BUILD_DIR="$ROOT/build/release"
TARGET_BIN_DIR=""

usage() { echo "用法: bash scripts/verify_offline.sh [--build-dir <d>] [--extract <tar.gz>]"; }
die() { echo "ERROR: $*" >&2; exit 1; }

while [ $# -gt 0 ]; do
  case "$1" in
    --build-dir) BUILD_DIR="${2:-}"; shift 2 ;;
    --extract)
      EXTRACT_DIR="$(mktemp -d)"; shift 2
      tar -xzf "${2:-}" -C "$EXTRACT_DIR" || die "解压失败: $2"
      BUILD_DIR="$EXTRACT_DIR"; EXTRACTED=1
      ;;
    -h|--help) usage; exit 0 ;;
    *) usage; die "未知选项: $1" ;;
  esac
done

CLI="$BUILD_DIR/proofreader-cli"
[ -x "$CLI" ] || { CLI="$BUILD_DIR/usr/local/bin/proofreader-cli"; }
[ -x "$CLI" ] || die "未找到 proofreader-cli（build-dir=$BUILD_DIR）"

PASS=0; FAIL=0
ok(){ echo "  [PASS] $*"; PASS=$((PASS+1)); }
no(){ echo "  [FAIL] $*"; FAIL=$((FAIL+1)); }

echo "== verify_offline.sh =="
echo "cli=$CLI"

# 1) 架构正确
echo "[1] file 架构"
arch_line="$(file "$CLI" 2>/dev/null)"
echo "$arch_line"
uname_m="$(uname -m)"
case "$uname_m" in
  x86_64|amd64)  want_arch="x86-64" ;;
  aarch64|arm64) want_arch="ARM aarch64" ;;
  *) want_arch="" ;;
esac
if [ -n "$want_arch" ] && echo "$arch_line" | grep -q "$want_arch"; then
  ok "ELF 架构与主机一致 ($want_arch)"
else
  no "ELF 架构与主机不一致（期望 $want_arch）"
fi

# 2) ldd 无 not found
echo "[2] ldd 无缺失运行库"
if ldd "$CLI" 2>&1 | grep -qiE 'not found'; then
  no "ldd 报告缺失运行库"
  ldd "$CLI" 2>&1 | grep -iE 'not found'
else
  ok "ldd 无 'not found'"
fi

# 3) CLI 可离线运行（--version，不联网）
echo "[3] CLI 离线运行"
if ver_out="$("$CLI" --version 2>&1)"; then
  echo "  $(echo "$ver_out" | head -1)"
  ok "proofreader-cli --version 可运行"
else
  no "proofreader-cli --version 运行失败"
fi

# 4) 规则 / 词典资源齐全
echo "[4] 资源完整性"
rules_found=0; terms_found=0
for r in "$BUILD_DIR/builtin_rules.json" "$BUILD_DIR"/usr/local/share/proofreader/rules/builtin_rules.json; do
  [ -f "$r" ] && { rules_found=1; break; }
done
for t in "$BUILD_DIR/terminology.json" "$BUILD_DIR"/usr/local/share/proofreader/dictionaries/terminology.json; do
  [ -f "$t" ] && { terms_found=1; break; }
done
[ "$rules_found" = 1 ] && ok "内置规则包存在" || no "内置规则包缺失"
[ "$terms_found" = 1 ] && ok "专名词典存在" || no "专名词典缺失"

# 5) 写回只产新副本（不覆盖原件）——用临时 DOCX 若 fixture 存在
echo "[5] 副本写回不覆盖原件（如 fixture 可用）"
FIX="$ROOT/tests/fixtures"
if [ -f "$FIX/copy_target.docx" ]; then
  TMP="$(mktemp -d)"
  src="$TMP/in.docx"; cp "$FIX/copy_target.docx" "$src"
  before="$(sha256sum "$src" | awk '{print $1}')"
  if "$CLI" apply "$src" --output "$TMP/out.docx" >/dev/null 2>&1; then
    after="$(sha256sum "$src" | awk '{print $1}')"
    if [ "$before" = "$after" ] && [ -f "$TMP/out.docx" ]; then
      ok "apply 仅产新副本，源 SHA256 不变"
    else
      no "apply 后源文件被修改或无输出副本"
    fi
  else
    no "apply 运行失败"
  fi
  rm -rf "$TMP"
else
  echo "  [SKIP] 未找到 tests/fixtures/copy_target.docx"
fi

echo
echo "== 汇总: PASS=$PASS FAIL=$FAIL =="
if [ "$FAIL" -ne 0 ]; then
  echo "RESULT: FAIL"; exit 1
fi
echo "RESULT: OK（离线验证通过）"
exit 0
