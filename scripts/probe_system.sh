#!/usr/bin/env bash
# probe_system.sh — 环境探测（只读，无 sudo、无清理、无上传）
set -u
ARCH_RAW="$(uname -m)"
case "$ARCH_RAW" in
  aarch64|arm64) ARCH="arm64" ;;
  x86_64|amd64)  ARCH="x86_64" ;;
  *)             ARCH="$ARCH_RAW" ;;
esac
OUT_DIR="$(cd "$(dirname "$0")/.." && pwd)/docs"
mkdir -p "$OUT_DIR"
OUT="$OUT_DIR/system-profile-$ARCH.txt"
{
  echo "== probe_system.sh @ $(date -u +%Y-%m-%dT%H:%M:%SZ) =="
  echo "[uname -m]"; uname -m
  echo "[uname -r]"; uname -r
  echo "[os-release]"; cat /etc/os-release 2>/dev/null
  echo "[lscpu]"; lscpu 2>/dev/null
  echo "[cpu-features]"; awk '/^Features|^flags/{print;exit}' /proc/cpuinfo 2>/dev/null
  echo "[glibc]"; ldd --version 2>/dev/null | head -1
  getconf GNU_LIBC_VERSION 2>/dev/null || true
  echo "[gcc]"; gcc --version 2>/dev/null | head -1
  echo "[g++]"; g++ --version 2>/dev/null | head -1
  echo "[cmake]"; cmake --version 2>/dev/null | head -1
  echo "[qmake]"; qmake -v 2>/dev/null || echo "(qmake not found)"
  echo "[qt-pkgconfig]"; pkg-config --modversion Qt5Core Qt5Widgets 2>/dev/null || echo "(Qt5 pkg-config not found)"
  echo "[dpkg-arch]"; dpkg --print-architecture 2>/dev/null || echo "(dpkg not available)"
  echo "[mem]"; free -h 2>/dev/null
  echo "[arch-mapping] raw=$ARCH_RAW normalized=$ARCH"
} > "$OUT"
echo "written: $OUT"
