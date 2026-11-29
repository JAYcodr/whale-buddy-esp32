#!/usr/bin/env python3
"""把设计稿参考图（design-preview/ref/*.png）和模拟器出图（tools/sim/out/*.png）逐像素比对。

用途：视觉重设计期间，确认固件渲染和 HTML 稿在几何上没漂。
不是硬门槛——4bpp 位图字体和浏览器字形笔形必然有差，所以看的是「差异落在哪」：
差异集中成一块 = 有东西错位/漏画；差异均匀撒在字上 = 正常字重差。

用法：
  python3 tools/sim/ref_diff.py                 # 比对全部有对应关系的图
  python3 tools/sim/ref_diff.py tokens-normal   # 只比一对
  python3 tools/sim/ref_diff.py tokens-normal page_tokens out/ --tol 40

约定：
  - 参考图必须是 368x448、1:1、无设备边框（design-preview/ref 就是按这个裁的）。
  - 模拟器出图同样是 368x448 RGB565 转 RGB888。
  - 差异图写到 --out 目录（默认 tools/sim/out/diff/），左参考 / 中出图 / 右差异红标。
"""

import argparse
import sys
from pathlib import Path

try:
    from PIL import Image
except ImportError:
    sys.exit("需要 pillow：pip3 install pillow")

ROOT = Path(__file__).resolve().parents[2]
REF_DIR = ROOT / "design-preview" / "ref"
SIM_DIR = ROOT / "tools" / "sim" / "out"

# 参考图 → 模拟器 case 名。价值在于「同一个状态」：改设计时先看这张表对不对。
REF2SIM = {
    "home-standby": "page_claude_home_standby",
    "home-active": "page_claude_home",
    "home-wait": "page_claude_approval",
    "tokens-normal": "page_claude_tokens",
    "tokens-selected": "page_claude_tokens_selected",
    "tokens-intro": "page_claude_tokens_intro",
    "page-quota": "page_claude_quota",
    "page-rank": "page_claude_rank",
    "page-detail": "page_claude_detail",
    "page-chat": "page_claude_chat",
}

# 不参与比对的矩形（x, y, w, h）：时钟显示的是抓图那一刻的真实时间，电池百分比
# 在稿子里写死 92%——这两处是「内容」不是「几何」，留着只会天天报假阳性。
# 电池图标本体（x 330 起）不在忽略区里，照样要过。
IGNORE_RECTS = [
    (0, 0, 120, 46),     # 时钟 22:17
    (262, 18, 68, 28),   # 92% 百分比文字
]

# 逐张参考图额外的忽略区。主屏舞台里固件放的是真 nva 精灵（和稿子的定格 PNG 不是同一张图），
# 艺术差异会把整页差异率顶到 15%+，掩盖坐标漂移；所以只比舞台以外的排版，
# 地平线（y=296）留在比对范围内。
REF_IGNORE = {
    "home-standby": [(0, 76, 368, 220)],
    "home-active": [(0, 76, 368, 220)],
}

# 差异热点用行/列直方图定位，便于一眼看出是整体偏移还是局部漏画。
HOTSPOTS = 3


def load_flat(path, size):
    im = Image.open(path).convert("RGB")
    if im.size != size:
        raise SystemExit(f"{path}: 尺寸 {im.size}，期望 {size}")
    return im


def diff_pair(ref_path, sim_path, size, tol, extra_ignore=None):
    ref = load_flat(ref_path, size)
    sim = load_flat(sim_path, size)
    rp, sp = ref.load(), sim.load()
    mask = Image.new("RGB", size, (0, 0, 0))
    mp = mask.load()
    diffs = 0
    row_hits = [0] * size[1]
    col_hits = [0] * size[0]
    ignore_all = list(IGNORE_RECTS) + list(extra_ignore or [])
    def ignored(x, y):
        for ix, iy, iw, ih in ignore_all:
            if ix <= x < ix + iw and iy <= y < iy + ih:
                return True
        return False

    for y in range(size[1]):
        for x in range(size[0]):
            if ignored(x, y):
                continue
            r, g, b = rp[x, y]
            r2, g2, b2 = sp[x, y]
            d = max(abs(r - r2), abs(g - g2), abs(b - b2))
            if d > tol:
                diffs += 1
                row_hits[y] += 1
                col_hits[x] += 1
                mp[x, y] = (255, 64, 64)
    ratio = diffs / float(size[0] * size[1])
    return ref, sim, mask, ratio, row_hits, col_hits


def top_bands(hits, limit):
    """把命中最多的连续区间标出来（合并相邻命中行）。"""
    bands = []
    run_start = None
    for i, v in enumerate(hits + [0]):
        if v > 0 and run_start is None:
            run_start = i
        elif v == 0 and run_start is not None:
            bands.append((run_start, i - 1, sum(hits[run_start:i])))
            run_start = None
    bands.sort(key=lambda t: t[2], reverse=True)
    return bands[:limit]


def side_by_side(ref, sim, mask, size):
    out = Image.new("RGB", (size[0] * 3 + 8, size[1]), (24, 24, 24))
    out.paste(ref, (0, 0))
    out.paste(sim, (size[0] + 4, 0))
    out.paste(mask, (size[0] * 2 + 8, 0))
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("name", nargs="?", help="参考图名（不带 .png）；省略=全部")
    ap.add_argument("sim", nargs="?", help="模拟器出图（省略时按 REF2SIM 查）")
    ap.add_argument("--tol", type=int, default=32, help="单通道差多少算不同，默认 32")
    ap.add_argument("--out", default=str(SIM_DIR / "diff"), help="差异图输出目录")
    ap.add_argument("--no-image", action="store_true", help="只打表不落图")
    args = ap.parse_args()

    out_dir = Path(args.out)
    size = (368, 448)

    if args.name:
        # 第二个位置参数既可以是 case 名，也可以直接给一张出图路径（方便比 P2 之后的临时产物）
        sim_arg = args.sim
        if sim_arg and (Path(sim_arg).exists() or "/" in sim_arg):
            sim_arg = str(Path(sim_arg).resolve())
        pairs = [(args.name, sim_arg or REF2SIM.get(args.name))]
        if not pairs[0][1]:
            sys.exit(f"{args.name} 没有默认对应 case，请显式给 sim 出图名")
    else:
        missing = [r for r in REF2SIM if not (REF_DIR / f"{r}.png").exists()]
        pairs = [(r, s) for r, s in REF2SIM.items() if (REF_DIR / f"{r}.png").exists()]
        if missing:
            print(f"跳过（缺参考图）：{', '.join(missing)}")

    skipped = []
    for ref_name, sim_name in pairs:
        ref_path = REF_DIR / f"{ref_name}.png"
        sim_path = Path(sim_name) if "/" in sim_name else SIM_DIR / f"{sim_name}.png"
        if not sim_path.exists():
            skipped.append(f"{ref_name}<-{sim_name}")
            continue
        ref, sim, mask, ratio, rows, cols = diff_pair(ref_path, sim_path, size, args.tol,
                                                     REF_IGNORE.get(ref_name))
        rows_b = top_bands(rows, HOTSPOTS)
        cols_b = top_bands(cols, HOTSPOTS)
        flag = "OK  " if ratio < 0.05 else ("WARN" if ratio < 0.15 else "BAD ")
        print(f"{flag} {ref_name:22s} <- {sim_name:22s} 差异 {ratio * 100:5.2f}%")
        print("     行热点 " + ", ".join(f"y{a}-{b}({c})" for a, b, c in rows_b))
        print("     列热点 " + ", ".join(f"x{a}-{b}({c})" for a, b, c in cols_b))
        if not args.no_image:
            out_dir.mkdir(parents=True, exist_ok=True)
            side_by_side(ref, sim, mask, size).save(out_dir / f"diff-{ref_name}.png")

    if skipped:
        print(f"\n没有对应出图，跳过 {len(skipped)} 对：{', '.join(skipped)}")
        print("先跑 bash tools/sim/run.sh 生成 tools/sim/out/*.png")
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
