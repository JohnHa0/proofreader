#!/usr/bin/env bash
# scan_deps.sh — 运行库扫描工具（implement.md P6.3：tar.gz 含运行库扫描工具）
# 只读诊断：对包内二进制做 `file`/`ldd`，报告架构、缺失库、glibc/Qt 版本。
# 退出码：0=无缺失库；1=存在 "not found"（运行前必须修复）；2=参数/用法错误。
set -u

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/.." && pwd)"

# 收集待扫描二进制
BINS=()
for cand in "$HERE/proofreader-cli" "$HERE/proofreader-gui"; do
  [ -x "$cand" ] && BINS+=("$cand")
done
if [ ${#BINS[@]} -eq 0 ]; then
  echo "ERROR: 未找到 proofreader-cli / proofreader-gui（$HERE）" >&2
  exit 2
fi

echo "== scan_deps.sh @ $(date -u +%Y-%m-%dT%H:%M:%SZ) =="
echo "[glibc]"; ldd --version 2>/dev/null | head -1 || echo "(ldd unavailable)"
echo "[uname -m]"; uname -m
echo "[Qt]"; qmake -query QT_VERSION 2>/dev/null || echo "(qmake not found; 运行时若缺 libQt5Core 会报 not found)"
echo

MISSING=0
for b in "${BINS[@]}"; do
  echo "----- $b -----"
  file "$b" 2>/dev/null
  # ldd 输出中 "not found" 表示缺少运行库
  ldd_out="$(ldd "$b" 2>&1)"
  echo "$ldd_out" | grep -iE 'not found' && MISSING=1
  if ! echo "$ldd_out" | grep -qiE 'not found'; then
    echo "  [ok] 无缺失运行库"
  fi
  # 架构一致性提示
  echo "$ldd_out" >/dev/null
  echo
done

if [ "$MISSING" -ne 0 ]; then
  echo "RESULT: FAIL — 存在 'not found' 运行库，见上方。安装缺失包或改用便携包随附库后重试。"
  exit 1
fi
echo "RESULT: OK — 所有二进制运行库齐全。"
exit 0
