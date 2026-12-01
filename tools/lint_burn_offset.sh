#!/bin/bash
# 防烧屏偏移巡检：只警告，不失败（当前多页还没跟上，红没有意义）。
set -uo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

for f in "$ROOT"/src/ui/page_*.cpp; do
  if ! grep -q "burnOffset" "$f"; then
    echo "⚠️  ${f#"$ROOT"/} 未跟随防烧屏偏移（docs/ARCHITECTURE.md §6.2-4：绘制与命中必须共用含 burnOffset 的矩形函数）"
  fi
done
exit 0
