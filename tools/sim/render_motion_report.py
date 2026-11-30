#!/usr/bin/env python3
"""将 motion_probe 输出的 JSONL 轨迹与关键帧 PNG 渲染为两类 Agent 友好可视化产物：

1. contact_sheet.png —— 电影胶片拼图：按时间排列关键帧，每格带时间戳、变动像素、
   脏矩形占比、估算推屏耗时与动画状态标签；一眼能看清曲线是否卡顿、残影是否清干净。
2. motion_map.png    —— 洋葱皮运动热力图：在暗化底图上用早(蓝)→中(青/黄)→晚(珊瑚红)
   叠加每一帧变化像素，绘制所有 damage 虚线框与变化质心轨迹折线。
3. report.md         —— 汇总表，给出每个场景的帧数、带宽估算与通过状态。
"""

import argparse
import json
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

W, H = 368, 448


def time_color(ratio: float) -> tuple[int, int, int]:
    """0.0 (蓝) -> 0.5 (青/黄) -> 1.0 (珊瑚红) 渐变，用于区分运动先后顺序。"""
    r = max(0.0, min(1.0, ratio))
    if r < 0.35:
        t = r / 0.35
        return (int(48 + 32 * t), int(120 + 115 * t), int(245 - 15 * t))
    if r < 0.70:
        t = (r - 0.35) / 0.35
        return (int(80 + 170 * t), int(235 - 35 * t), int(230 - 150 * t))
    t = (r - 0.70) / 0.30
    return (int(250 - 5 * t), int(200 - 115 * t), int(80 - 20 * t))


def load_font(size: int = 13):
    candidates = [
        "/System/Library/Fonts/Menlo.ttc",
        "/System/Library/Fonts/SFNSMono.ttf",
        "/System/Library/Fonts/Helvetica.ttc",
    ]
    for p in candidates:
        if Path(p).exists():
            try:
                return ImageFont.truetype(p, size)
            except Exception:
                pass
    return ImageFont.load_default()


def draw_dashed_rect(draw: ImageDraw.ImageDraw, rect: list[int], color: tuple[int, int, int]):
    x, y, w, h = rect
    if w <= 0 or h <= 0:
        return
    x1, y1 = x + w - 1, y + h - 1
    step = 6
    for cx in range(x, x1, step * 2):
        draw.line([(cx, y), (min(cx + step, x1), y)], fill=color, width=1)
        draw.line([(cx, y1), (min(cx + step, x1), y1)], fill=color, width=1)
    for cy in range(y, y1, step * 2):
        draw.line([(x, cy), (x, min(cy + step, y1))], fill=color, width=1)
        draw.line([(x1, cy), (x1, min(cy + step, y1))], fill=color, width=1)


def build_contact_sheet(scen_dir: Path, meta: dict, trace: list[dict], out_path: Path):
    frames_dir = scen_dir / "frames"
    keyframes = [row for row in trace if row.get("png") and (frames_dir / row["png"]).exists()]
    if not keyframes:
        return

    # 最多取 8 格（2x4），视觉密度与可读性最平衡。
    if len(keyframes) > 8:
        idxs = [round(i * (len(keyframes) - 1) / 7) for i in range(8)]
        keyframes = [keyframes[i] for i in dict.fromkeys(idxs)]

    scale = 0.55
    tw, th = int(W * scale), int(H * scale)
    cols = min(4, len(keyframes))
    rows = (len(keyframes) + cols - 1) // cols
    pad = 12
    header_h = 46
    cell_hdr = 34
    footer_h = 30

    canvas_w = pad + cols * (tw + pad)
    canvas_h = header_h + rows * (th + cell_hdr + pad) + footer_h
    sheet = Image.new("RGB", (canvas_w, canvas_h), (20, 22, 26))
    draw = ImageDraw.Draw(sheet)
    font_title = load_font(16)
    font_sm = load_font(11)

    badge_col = (72, 199, 142) if meta.get("ok") else (240, 82, 82)
    status = "PASS" if meta.get("ok") else "FAIL"
    draw.rectangle([pad, 10, pad + 54, 34], fill=badge_col)
    draw.text((pad + 9, 14), status, fill=(14, 16, 20), font=font_sm)
    draw.text(
        (pad + 64, 12),
        f"{meta['name']}  |  frames={meta['frames']}  active={meta['active_frames']}  "
        f"maxPush={meta['max_push_ms']:.1f}ms  leak={meta['outside_px']}",
        fill=(236, 238, 242),
        font=font_title,
    )

    for idx, row in enumerate(keyframes):
        r, c = divmod(idx, cols)
        ox = pad + c * (tw + pad)
        oy = header_h + r * (th + cell_hdr + pad)

        draw.rectangle([ox - 1, oy - 1, ox + tw + 1, oy + cell_hdr + th + 1], outline=(58, 64, 74))
        draw.rectangle([ox, oy, ox + tw, oy + cell_hdr], fill=(30, 34, 42))

        t_ms = row["t_ms"]
        chg = row["changed_px"]
        chg_str = f"{chg / 1000.0:.1f}k" if chg >= 1000 else f"{chg}px"
        push_ms = row["est_push_ms"]
        dmg_pct = (row["dmg_px"] * 100.0) / float(W * H)
        tag = "ANIM" if row["anim"] else "IDLE"
        tag_col = (102, 204, 255) if row["anim"] else (156, 163, 175)

        draw.text((ox + 6, oy + 3), f"t=+{t_ms}ms", fill=(245, 245, 245), font=font_sm)
        draw.text((ox + tw - 36, oy + 3), tag, fill=tag_col, font=font_sm)
        draw.text(
            (ox + 6, oy + 18),
            f"{chg_str} | {dmg_pct:.0f}% ~{push_ms:.1f}ms",
            fill=(190, 198, 210),
            font=font_sm,
        )

        im = Image.open(frames_dir / row["png"]).convert("RGB")
        # 在缩略图上轻描本帧非全屏脏矩形，便于核对刷新区大小。
        if row["dmg"] and not (len(row["dmg"]) == 1 and row["dmg"][0] == [0, 0, W, H]):
            im_draw = ImageDraw.Draw(im)
            for rect in row["dmg"]:
                draw_dashed_rect(im_draw, rect, (80, 220, 255))
        im_small = im.resize((tw, th), Image.Resampling.BILINEAR)
        sheet.paste(im_small, (ox, oy + cell_hdr))

    draw.text(
        (pad, canvas_h - 22),
        "Cyan dashed box = reported damage rect  |  est_push_ms calibrated @ 2.7 MB/s QSPI",
        fill=(140, 148, 160),
        font=font_sm,
    )
    sheet.save(out_path)


def build_motion_map(scen_dir: Path, meta: dict, trace: list[dict], out_path: Path):
    frames_dir = scen_dir / "frames"
    base_path = frames_dir / "base.png"
    keyframes = [row for row in trace if row.get("png") and (frames_dir / row["png"]).exists()]
    if not base_path.exists() or not keyframes:
        return

    base = Image.open(base_path).convert("RGB")
    # 压暗底图，让运动热力层和轨迹清晰凸显。
    bp = base.load()
    heat = Image.new("RGB", (W, H))
    hp = heat.load()
    for y in range(H):
        for x in range(W):
            r, g, b = bp[x, y]
            hp[x, y] = (int(r * 0.38), int(g * 0.38), int(b * 0.38))

    prev_im = base
    n = max(1, len(keyframes) - 1)
    for idx, row in enumerate(keyframes):
        cur_im = Image.open(frames_dir / row["png"]).convert("RGB")
        pp, cp = prev_im.load(), cur_im.load()
        col = time_color(idx / float(n))
        for y in range(H):
            for x in range(W):
                if pp[x, y] != cp[x, y]:
                    hr, hg, hb = hp[x, y]
                    # 后期帧叠加强度更高，清晰呈现运动终点方向。
                    alpha = 0.55 + 0.30 * (idx / float(n))
                    hp[x, y] = (
                        int(hr * (1 - alpha) + col[0] * alpha),
                        int(hg * (1 - alpha) + col[1] * alpha),
                        int(hb * (1 - alpha) + col[2] * alpha),
                    )
        prev_im = cur_im

    # 左侧是热力图 + damage 框 + 质心轨迹；右侧留出指标卡片与图例。
    panel_w = 240
    out = Image.new("RGB", (W + panel_w, H), (20, 22, 26))
    out.paste(heat, (0, 0))
    draw = ImageDraw.Draw(out)
    font_title = load_font(14)
    font_sm = load_font(11)

    # 叠画非全屏的脏矩形轮廓：唯一框较多时（如连续跑动 36 帧），只画总包络 + 抽样关键框防遮挡轨迹。
    unique_rects = []
    seen_rects = set()
    for row in trace:
        for rect in row["dmg"]:
            if rect == [0, 0, W, H]:
                continue
            key = tuple(rect)
            if key not in seen_rects:
                seen_rects.add(key)
                unique_rects.append(rect)
    if len(unique_rects) <= 12:
        for rect in unique_rects:
            draw_dashed_rect(draw, rect, (255, 225, 110))
    else:
        ux0 = min(r[0] for r in unique_rects)
        uy0 = min(r[1] for r in unique_rects)
        ux1 = max(r[0] + r[2] for r in unique_rects)
        uy1 = max(r[1] + r[3] for r in unique_rects)
        draw.rectangle([ux0, uy0, ux1 - 1, uy1 - 1], outline=(255, 205, 80), width=1)
        for idx in (0, len(unique_rects) // 2, len(unique_rects) - 1):
            draw_dashed_rect(draw, unique_rects[idx], (90, 220, 255))

    # 绘制变化像素质心轨迹
    pts = []
    for row in trace:
        cx, cy = row["centroid"]
        if cx >= 0 and cy >= 0 and row["changed_px"] > 0:
            pts.append((cx, cy, row["t_ms"]))
    if len(pts) >= 2:
        draw.line([(p[0], p[1]) for p in pts], fill=(255, 255, 255), width=2)
    for idx, (cx, cy, _) in enumerate(pts):
        col = time_color(idx / float(max(1, len(pts) - 1)))
        r = 4 if (idx == 0 or idx == len(pts) - 1) else 2
        draw.ellipse([cx - r, cy - r, cx + r, cy + r], fill=col, outline=(255, 255, 255))

    # 右侧数据面板
    px = W + 14
    draw.text((px, 14), meta["name"], fill=(242, 244, 248), font=font_title)
    draw.text((px, 36), f"Status : {'PASS' if meta['ok'] else 'FAIL'}",
              fill=(72, 199, 142) if meta["ok"] else (240, 82, 82), font=font_sm)
    draw.text((px, 56), f"Frames : {meta['frames']} (active {meta['active_frames']})",
              fill=(210, 215, 224), font=font_sm)
    draw.text((px, 74), f"MaxPush: {meta['max_push_ms']:.1f} ms",
              fill=(210, 215, 224), font=font_sm)
    draw.text((px, 92), f"LeakPx : {meta['outside_px']}",
              fill=(72, 199, 142) if meta["outside_px"] == 0 else (240, 82, 82), font=font_sm)
    draw.text((px, 110), f"DmgRects: {len(seen_rects)} unique",
              fill=(255, 225, 110), font=font_sm)

    # 时间色带图例
    draw.text((px, 148), "Time Gradient (early -> late)", fill=(170, 178, 190), font=font_sm)
    bar_w = panel_w - 28
    for i in range(bar_w):
        col = time_color(i / float(max(1, bar_w - 1)))
        draw.line([(px + i, 168), (px + i, 182)], fill=col)

    # 简易每帧 changed_px 柱状示波器
    draw.text((px, 206), "Changed px per frame", fill=(170, 178, 190), font=font_sm)
    chart_x, chart_y, chart_w, chart_h = px, 226, panel_w - 28, 74
    draw.rectangle([chart_x, chart_y, chart_x + chart_w, chart_y + chart_h],
                   fill=(28, 32, 38), outline=(56, 62, 74))
    max_chg = max((r["changed_px"] for r in trace), default=1) or 1
    step_w = max(1, chart_w // max(1, len(trace)))
    for i, row in enumerate(trace):
        bh = int(round((row["changed_px"] / float(max_chg)) * (chart_h - 6)))
        bx = chart_x + 2 + i * step_w
        if bx >= chart_x + chart_w - 2:
            break
        col = time_color(i / float(max(1, len(trace) - 1)))
        draw.rectangle([bx, chart_y + chart_h - 2 - bh, bx + max(1, step_w - 1), chart_y + chart_h - 2],
                       fill=col)
    draw.text((px, chart_y + chart_h + 6), f"Peak: {max_chg} px/frame",
              fill=(150, 158, 170), font=font_sm)

    # 简易估算推屏耗时曲线（绿线=16.6ms 60fps预算，黄线=33.3ms 30fps预算）
    draw.text((px, 330), "Est QSPI push ms (green=16.6)", fill=(170, 178, 190), font=font_sm)
    py_y, py_h = 350, 74
    draw.rectangle([chart_x, py_y, chart_x + chart_w, py_y + py_h],
                   fill=(28, 32, 38), outline=(56, 62, 74))
    max_ms = max(40.0, max((r["est_push_ms"] for r in trace), default=1.0))
    y16 = py_y + py_h - 2 - int(round((16.6 / max_ms) * (py_h - 6)))
    draw.line([(chart_x + 1, y16), (chart_x + chart_w - 1, y16)], fill=(60, 170, 110))
    for i, row in enumerate(trace):
        bh = int(round((row["est_push_ms"] / max_ms) * (py_h - 6)))
        bx = chart_x + 2 + i * step_w
        if bx >= chart_x + chart_w - 2:
            break
        col = (240, 110, 90) if row["est_push_ms"] > 33.3 else (102, 204, 255)
        draw.rectangle([bx, py_y + py_h - 2 - bh, bx + max(1, step_w - 1), py_y + py_h - 2],
                       fill=col)

    out.save(out_path)


def main() -> int:
    ap = argparse.ArgumentParser(description="Render filmstrip & onion-skin heatmaps from motion_probe output.")
    ap.add_argument("out_dir", nargs="?", default="tools/sim/out/motion")
    args = ap.parse_args()

    out_dir = Path(args.out_dir)
    summary_path = out_dir / "summary.json"
    if not summary_path.exists():
        raise SystemExit(f"missing {summary_path}; run motion_probe first")

    summary = json.loads(summary_path.read_text(encoding="utf-8"))
    lines = [
        "# Motion Probe Report",
        "",
        "| Scenario | Status | Frames (Active) | Max Est Push | Leak Px | Settled | Visuals |",
        "|---|---|---:|---:|---:|---|---|",
    ]

    for meta in summary:
        scen_dir = out_dir / meta["name"]
        trace_path = scen_dir / "trace.jsonl"
        trace = [json.loads(line) for line in trace_path.read_text(encoding="utf-8").splitlines() if line.strip()]
        cs_path = scen_dir / "contact_sheet.png"
        mm_path = scen_dir / "motion_map.png"
        build_contact_sheet(scen_dir, meta, trace, cs_path)
        build_motion_map(scen_dir, meta, trace, mm_path)
        vis = []
        if cs_path.exists():
            vis.append(f"[sheet]({meta['name']}/contact_sheet.png)")
        if mm_path.exists():
            vis.append(f"[map]({meta['name']}/motion_map.png)")
        lines.append(
            f"| `{meta['name']}` | {'PASS' if meta['ok'] else 'FAIL'} | "
            f"{meta['frames']} ({meta['active_frames']}) | {meta['max_push_ms']:.1f} ms | "
            f"{meta['outside_px']} | {'yes' if meta['settled'] else 'no'} | {' · '.join(vis)} |"
        )

    report_path = out_dir / "report.md"
    report_path.write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"wrote {report_path} ({len(summary)} scenarios)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
