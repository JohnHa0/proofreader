#!/usr/bin/env bash
# bench.sh — 规则版校审基准：测量 proofreader-cli check 的墙钟时间与峰值内存。
#
# 用法:
#   scripts/bench.sh <docx文件> [选项]
#   scripts/bench.sh --generate <汉字数> [选项]     # 生成合成 docx 后测量
#
# 选项:
#   --build-dir <dir>     构建目录（默认 build/release）
#   --mode <mode>         校审模式（默认 rules）
#   --rules <path>        规则包路径（可选）
#   --terminology <path>  专名词典路径（可选）
#   --iterations <n>      重复次数（默认 3，取墙钟最佳轮）
#   --generate <chars>    生成 N 个汉字的合成 docx 再测量
#   --output-json <path>  将最佳结果写成 JSON（供 BENCHMARK.md 引用）
#   -h, --help            显示帮助
#
# 输出: 每轮 wall_time_s / peak_rss_mb / issue_count，最终取最佳轮。
# 离线：不请求网络。只读 check，绝不修改源文档。
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="$ROOT/build/release"
MODE="rules"
RULES=""
TERMINOLOGY=""
ITERATIONS=3
DOC=""
GEN_CHARS=""
OUT_JSON=""

usage() { sed -n '2,20p' "$0"; exit 0; }

while [[ $# -gt 0 ]]; do
  case "$1" in
    --build-dir)    BUILD_DIR="$2"; shift 2 ;;
    --mode)         MODE="$2"; shift 2 ;;
    --rules)        RULES="$2"; shift 2 ;;
    --terminology)  TERMINOLOGY="$2"; shift 2 ;;
    --iterations)   ITERATIONS="$2"; shift 2 ;;
    --generate)     GEN_CHARS="$2"; shift 2 ;;
    --output-json)  OUT_JSON="$2"; shift 2 ;;
    -h|--help)      usage ;;
    -*)             echo "错误: 未知选项 $1" >&2; exit 2 ;;
    *)              DOC="$1"; shift ;;
  esac
done

[[ "$ITERATIONS" =~ ^[1-9][0-9]*$ ]] && (( ITERATIONS <= 1000 )) || { echo "错误: --iterations 需要 1..1000" >&2; exit 2; }
if [[ -n "$GEN_CHARS" ]]; then
  [[ "$GEN_CHARS" =~ ^[1-9][0-9]*$ ]] || { echo "错误: --generate 需要正整数" >&2; exit 2; }
fi
CLI="$BUILD_DIR/proofreader-cli"
if [[ ! -x "$CLI" ]]; then
  echo "错误: 找不到可执行文件 $CLI" >&2
  echo "提示: 先运行 scripts/build_native.sh 或 cmake --build build/release" >&2
  exit 1
fi

# --- 可选：生成合成 docx ---
TMPDIR_BENCH=""
cleanup() { if [[ -n "$TMPDIR_BENCH" ]]; then rm -rf "$TMPDIR_BENCH"; fi; }
trap cleanup EXIT
if [[ -n "$GEN_CHARS" ]]; then
  TMPDIR_BENCH="$(mktemp -d)"
  DOC="$(python3 - "$TMPDIR_BENCH" "$GEN_CHARS" << 'PYEOF'
import sys, zipfile, os
outdir, n = sys.argv[1], int(sys.argv[2])
seed = "这是一段用于性能基准测试的中文公文文本。"
body = seed * ((n + len(seed) - 1) // len(seed))
body = body[:n]
ct = '<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types"><Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/><Default Extension="xml" ContentType="application/xml"/><Override PartName="/word/document.xml" ContentType="application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml"/></Types>'
rels = '<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships"><Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument" Target="word/document.xml"/></Relationships>'
doc = '<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n<w:document xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main"><w:body><w:p><w:r><w:t xml:space="preserve">' + body + '</w:t></w:r></w:p></w:body></w:document>'
path = os.path.join(outdir, "bench_doc.docx")
with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
    z.writestr("[Content_Types].xml", ct)
    z.writestr("_rels/.rels", rels)
    z.writestr("word/document.xml", doc)
print(path)
PYEOF
)"
fi

if [[ -z "$DOC" ]]; then
  echo "错误: 未指定 docx 文件（或 --generate N）" >&2
  exit 2
fi
if [[ ! -f "$DOC" ]]; then
  echo "错误: 文件不存在 $DOC" >&2
  exit 1
fi
if ! command -v /usr/bin/time &>/dev/null; then
  echo "错误: 需要 /usr/bin/time（GNU time）来测量内存" >&2
  exit 1
fi

CMD=("$CLI" check "$DOC" --mode "$MODE" --format json)
[[ -n "$RULES" ]] && CMD+=(--rules "$RULES")
[[ -n "$TERMINOLOGY" ]] && CMD+=(--terminology "$TERMINOLOGY")

echo "=== proofreader-cli bench ==="
echo "文档:   $DOC"
echo "模式:   $MODE"
echo "轮次:   $ITERATIONS"
echo "CLI:    $CLI"
echo ""

BEST_TIME=""; BEST_RSS=0; BEST_ISSUES=""; BEST_WALL=0

for i in $(seq 1 "$ITERATIONS"); do
  # /usr/bin/time -f: %e=墙钟秒(浮点) %M=峰值RSS(kB)；stdout 保留给 JSON
  MEAS_FILE="$(mktemp)"
  if ! JSON_OUT="$(/usr/bin/time -f "%e %M" -o "$MEAS_FILE" "${CMD[@]}")"; then
    rm -f "$MEAS_FILE"
    echo "错误: 校审失败，本轮不计入性能结果" >&2
    exit 1
  fi
  read -r WALL RSS_KB < "$MEAS_FILE"
  rm -f "$MEAS_FILE"
  [[ -z "${WALL:-}" ]] && WALL=0
  [[ -z "${RSS_KB:-}" ]] && RSS_KB=0
  RSS_MB=$(( RSS_KB / 1024 ))
  ISSUES="$(echo "$JSON_OUT" | python3 -c "import sys,json;print(len(json.load(sys.stdin).get('issues',[])))" 2>/dev/null || echo '?')"

  printf "  轮 %d: wall=%.3fs  peak_rss=%dMB  issues=%s\n" "$i" "$WALL" "$RSS_MB" "$ISSUES"

  if [[ -z "$BEST_TIME" ]] || awk "BEGIN{exit !($WALL < $BEST_TIME)}"; then
    BEST_TIME="$WALL"; BEST_RSS="$RSS_MB"; BEST_ISSUES="$ISSUES"; BEST_WALL="$WALL"
  fi
done

echo ""
echo "=== 最佳结果 (of $ITERATIONS runs) ==="
printf "  wall_time_s:  %s\n" "$BEST_WALL"
printf "  peak_rss_mb:  %d\n" "$BEST_RSS"
printf "  issue_count:  %s\n" "$BEST_ISSUES"

if [[ -n "$OUT_JSON" ]]; then
  python3 - "$OUT_JSON" "$BEST_WALL" "$BEST_RSS" "$BEST_ISSUES" "$DOC" "$MODE" "$ITERATIONS" > "$OUT_JSON" << 'PYEOF'
import sys, json, datetime, platform
out, wall, rss, issues, doc, mode, iters = sys.argv[1:8]
print(json.dumps({
    "wall_time_s": round(float(wall), 3),
    "peak_rss_mb": int(rss),
    "issue_count": int(issues) if str(issues).isdigit() else issues,
    "document": doc,
    "mode": mode,
    "iterations": int(iters),
    "platform_arch": platform.machine(),
    "generated_at": datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
    "note": "x86_64 本机实测；ARM64 (飞腾 D2000) 无设备，标 BLOCKED",
}, ensure_ascii=False, indent=2))
PYEOF
  echo "  结果已写入: $OUT_JSON"
fi
echo ""
echo "NOTE: x86_64 本机实测。ARM64 (飞腾 D2000) 无设备，标 BLOCKED。"
