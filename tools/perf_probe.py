#!/usr/bin/env python3
"""Nova Buddy 真机性能记录工具：把设备叫起来跑、把日志取回来、把矩阵读成人话。

固件侧把「一段窗口内每帧的间隔/单帧耗时/推帧分支」压成一行 JSON 落 TF 卡
（/perf/*.jsonl），本工具只做三件事：

  run      下发跑单（auto / quick / live），可选盯到跑完
  fetch    把卡上的日志取回来（串口流式，不拔卡）
  analyze  出 report.md + summary.csv（主题×页面矩阵、电源档对比、异常榜）

用法：
  # 插电全量一趟：约 9 分钟，跑完自动取数
  python3 tools/perf_probe.py run --mode auto --wait

  # 拔线电池那趟：先武装 20s，拔线；设备自己跑完写卡，插回来取数
  python3 tools/perf_probe.py run --mode auto --delay-ms 20000 --no-wait
  python3 tools/perf_probe.py fetch --latest

  # 手动记录：你随手划，设备每 2 秒落一行
  python3 tools/perf_probe.py run --mode live --cell-ms 2000
  python3 tools/perf_probe.py mark "翻到 chat 再划回去"
  python3 tools/perf_probe.py stop

  # 只分析已取回的日志
  python3 tools/perf_probe.py analyze tools/perf/out/<run>

  # 离线自检（接 check_all.sh）
  python3 tools/perf_probe.py analyze --self-test
"""

import argparse
import glob
import json
import os
import re
import sys
import termios
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT_ROOT = ROOT / "tools" / "perf" / "out"

THEME_NAMES = {0: "深海原版", 1: "深蓝潮汐", 2: "值班簿"}
PAGE_NAMES = {0: "HOME", 1: "QUOTA", 2: "RANK", 3: "DETAIL", 4: "SETTINGS", 5: "TOKENS", 6: "CHAT"}
SCENE_NAMES = {
    0: "idle", 1: "anim", 2: "gesture", 3: "pet", 4: "trans",
    5: "aod_in", 6: "aod", 7: "aod_out", 8: "approval",
}

# docs/ARCHITECTURE.md §4.3 的目标帧率表，报告里逐格对照用（不是实测值）
DOC_TARGETS = {
    ("home", "anim"): "baseFps：插电 60 / 电池 30（长续航 30|15）",
    ("tokens", "anim"): "min(baseFps, 30)",
    ("quota", "gesture"): "30",
    ("chat", "gesture"): "30",
    ("rank", "gesture"): "60（惯性期间）",
    ("settings", "gesture"): "60（拖拽）",
    ("detail", "idle"): "10（无动画，事件驱动）",
    ("aod", "aod"): "插电 4–5 / 电池 2–4",
    ("home", "approval"): "30（审批浮层）",
    ("home", "trans"): "60（200ms 全屏转场）",
}


# ── 串口 ─────────────────────────────────────────────────────────────

def find_port(explicit=None):
    if explicit:
        return explicit
    cands = sorted(glob.glob("/dev/cu.usbmodem*"))
    if not cands:
        raise SystemExit("没找到 /dev/cu.usbmodem*；接好 USB 或用 --port 指定")
    return cands[0]


def open_port(port):
    """裸开串口：不碰 DTR/RTS、清 HUPCL，避免把 ESP32 的 USB-JTAG 复位。"""
    fd = os.open(port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    attrs = termios.tcgetattr(fd)
    attrs[0] = 0
    attrs[1] = 0
    attrs[2] &= ~termios.HUPCL
    attrs[2] |= termios.CLOCAL
    attrs[4] = attrs[5] = termios.B115200
    termios.tcsetattr(fd, termios.TCSANOW, attrs)
    return fd


def drain(fd, seconds=0.2):
    end = time.time() + seconds
    buf = bytearray()
    while time.time() < end:
        try:
            d = os.read(fd, 65536)
        except BlockingIOError:
            time.sleep(0.01)
            continue
        except OSError:
            break
        if d:
            buf.extend(d)
        else:
            time.sleep(0.01)
    return bytes(buf)


def send(fd, obj):
    line = obj if isinstance(obj, (bytes, str)) else json.dumps(obj, ensure_ascii=False)
    if isinstance(line, str):
        line = line.encode()
    os.write(fd, line + b"\n")


def read_until(fd, marker: bytes, timeout=6.0):
    buf = bytearray()
    end = time.time() + timeout
    while time.time() < end:
        if marker in buf:
            break
        try:
            d = os.read(fd, 65536)
        except BlockingIOError:
            time.sleep(0.02)
            continue
        except OSError:
            break
        if d:
            buf.extend(d)
        else:
            time.sleep(0.02)
    return bytes(buf)


def read_json_line(fd, timeout=6.0):
    """读一行 JSON（跳过设备其它调试输出）。"""
    buf = bytearray()
    end = time.time() + timeout
    while time.time() < end:
        try:
            d = os.read(fd, 4096)
        except BlockingIOError:
            time.sleep(0.02)
            continue
        except OSError:
            break
        if d:
            buf.extend(d)
            while b"\n" in buf:
                line, _, rest = bytes(buf).partition(b"\n")
                buf = bytearray(rest)
                line = line.strip()
                if not line:
                    continue
                try:
                    return json.loads(line)
                except json.JSONDecodeError:
                    continue
        else:
            time.sleep(0.02)
    return None


def cmd_list(fd):
    drain(fd, 0.2)
    send(fd, {"cmd": "rec", "op": "list"})
    entries = []
    summary = None
    end = time.time() + 6.0
    buf = bytearray()
    while time.time() < end:
        try:
            d = os.read(fd, 4096)
        except BlockingIOError:
            time.sleep(0.02)
            continue
        except OSError:
            break
        if not d:
            time.sleep(0.02)
            continue
        buf.extend(d)
        while b"\n" in buf:
            line, _, rest = bytes(buf).partition(b"\n")
            buf = bytearray(rest)
            line = line.strip()
            if not line.startswith(b"{"):
                continue
            try:
                obj = json.loads(line)
            except json.JSONDecodeError:
                continue
            if "f" in obj:
                entries.append(obj)
            elif "recls" in obj:
                summary = obj["recls"]
                end = 0
                break
    return entries, summary


def cmd_dump(fd, name):
    drain(fd, 0.2)
    send(fd, {"cmd": "rec", "op": "dump", "file": name})
    head = read_until(fd, b"\n", 8.0)
    if b"RLOG_BEGIN" not in head:
        raise RuntimeError(f"dump {name} 没有等到 RLOG_BEGIN：{head[:120]!r}")
    begin = head.index(b"RLOG_BEGIN")
    m = re.search(rb'"bytes":(\d+)', head[begin:])
    total = int(m.group(1)) if m else 0
    data = bytes(head[head.index(b"\n", begin) + 1:])
    while len(data) < total:
        try:
            chunk = os.read(fd, 65536)
        except BlockingIOError:
            time.sleep(0.01)
            continue
        except OSError:
            break
        if chunk:
            data += chunk
        else:
            time.sleep(0.01)
    data = data[:total]
    read_until(fd, b"RLOG_END", 6.0)
    return data


# ── 子命令 ───────────────────────────────────────────────────────────

def do_run(args):
    fd = open_port(find_port(args.port))
    try:
        req = {"cmd": "rec", "op": "start", "mode": args.mode, "cellMs": args.cell_ms}
        if args.mode != "live":
            req["plan"] = args.plan
            req["delayMs"] = args.delay_ms
        send(fd, req)
        ack = read_json_line(fd)
        print("设备回应:", json.dumps(ack, ensure_ascii=False) if ack else "(无)")
        if not ack or not ack.get("rec", {}).get("ok"):
            return 1
        if args.no_wait or args.delay_ms > 0:
            print("已武装；拔线后设备会自己跑完并写卡。")
            return 0
        last = None
        while True:
            time.sleep(5)
            send(fd, {"cmd": "rec", "op": "status"})
            st = read_json_line(fd)
            if not st:
                continue
            rec = st.get("rec", {})
            pct = (100.0 * rec.get("done", 0) / rec["steps"]) if rec.get("steps") else 0.0
            line = (f"进度 {rec.get('done')}/{rec.get('steps')} ({pct:.0f}%) "
                    f"行数 {rec.get('rows')} 模式 {rec.get('phase')}")
            if line != last:
                print(line)
                last = line
            if rec.get("mode") == "off":
                print("跑完：", json.dumps(rec, ensure_ascii=False))
                break
        return 0
    finally:
        os.close(fd)


def do_stop(args):
    fd = open_port(find_port(args.port))
    try:
        send(fd, {"cmd": "rec", "op": "stop"})
        time.sleep(1.0)
        send(fd, {"cmd": "rec", "op": "status"})
        print(json.dumps(read_json_line(fd), ensure_ascii=False))
        return 0
    finally:
        os.close(fd)


def do_mark(args):
    fd = open_port(find_port(args.port))
    try:
        send(fd, {"cmd": "rec", "op": "mark", "note": args.note})
        time.sleep(0.3)
        return 0
    finally:
        os.close(fd)


def do_fetch(args):
    fd = open_port(find_port(args.port))
    try:
        entries, summary = cmd_list(fd)
        if not entries:
            print("卡上 /perf 没有日志。")
            return 1
        entries.sort(key=lambda e: e.get("f", ""))
        if args.latest:
            entries = entries[-1:]
        stamp = time.strftime("%Y%m%d-%H%M%S")
        outdir = OUT_ROOT / f"{stamp}-fetch"
        outdir.mkdir(parents=True, exist_ok=True)
        total = 0
        for e in entries:
            name = e["f"]
            data = cmd_dump(fd, name)
            dst = outdir / Path(name).name
            dst.write_bytes(data)
            total += len(data)
            print(f"取回 {dst.name}  {len(data)} 字节")
        print(f"共 {len(entries)} 个文件、{total} 字节 → {outdir}")
        return 0
    finally:
        os.close(fd)


# ── 分析 ─────────────────────────────────────────────────────────────

def load_rows(paths):
    rows, headers, marks = [], [], []
    for p in paths:
        if p.is_dir():
            files = sorted(p.glob("*.jsonl"))
        else:
            files = [p]
        for f in files:
            for line in f.read_bytes().split(b"\n"):
                line = line.strip()
                if not line.startswith(b"{"):
                    continue
                try:
                    obj = json.loads(line)
                except json.JSONDecodeError:
                    continue
                if "hd" in obj:
                    obj["hd"]["_file"] = f.name
                    headers.append(obj["hd"])
                elif "mark" in obj:
                    obj["mark"]["_file"] = f.name
                    marks.append(obj["mark"])
                elif "end" in obj:
                    continue
                else:
                    obj["_file"] = f.name
                    rows.append(obj)
    return rows, headers, marks


def row_target_fps(r):
    """转场格的目标帧率取批量帧的目标（横向滑动恒 60），否则取窗口众数。"""
    if row_scene(r) == "trans" and r.get("btf"):
        return r["btf"]
    return r.get("tf", 0)


def row_scene(r):
    """从 label 反解场景；label 形如 claude.quota.gesture / claude.pet.07。"""
    lbl = r.get("lbl", "")
    parts = lbl.split(".")
    if not parts:
        return "?"
    if parts[0] == "live":
        return "live"
    for token in reversed(parts):
        if token in SCENE_NAMES.values():
            return token
        if re.fullmatch(r"p[12]", token):
            continue
    return parts[-1] if parts else "?"


def row_page(r):
    return PAGE_NAMES.get(r.get("pg"), str(r.get("pg")))


def row_theme(r):
    name = THEME_NAMES.get(r.get("th"), str(r.get("th")))
    return name + ("·浅色" if r.get("lt") else "")


ANIM_SCENES = ("anim", "gesture", "pet", "trans")


def flags_of(r):
    out = []
    if r.get("tch"):
        out.append("被人碰过")
    if r.get("sg") or r.get("qg") or r.get("tg") or r.get("cg"):
        out.append("窗口内收到数据推送")
    f = r.get("f", 0)
    tf = row_target_fps(r)
    expect = tf * max(1, r.get("ms", 0)) / 1000.0
    if f == 0:
        out.append("零推帧")
    elif row_scene(r) == "trans":
        # 转场按批计入：用批量帧数/批量耗时算真实转场帧率
        bf, bus = r.get("bf", 0), r.get("bus", 0)
        if bf > 0 and bus > 0:
            trans_fps = bf / (bus / 1e6)
            if trans_fps < 60 * 0.85:
                out.append(f"转场帧率 {trans_fps:.0f}fps")
    elif row_scene(r) in ANIM_SCENES and expect > 4 and f < expect * 0.30:
        # 动都没怎么动：多半是场景没触发（例如该主题下这一页本来不滚动），
        # 别当成「掉帧」报，否则异常榜会被噪音淹掉。
        out.append("场景疑似没动起来")
    elif tf and (f < expect * 0.85 if r.get("ms") else r.get("fps", 0) < tf * 0.85):
        out.append("低于目标 15%")
    if f > 1 and r.get("ov", 0) / max(1, f - 1) > 0.10:
        out.append("超预算帧 >10%")
    return out


def fmt(v, nd=1):
    if isinstance(v, float):
        return f"{v:.{nd}f}"
    return str(v)


def disp_fps(r):
    """转场格报「转场期间帧率」（批量帧数/批量耗时），其余报窗口实测帧率。"""
    if row_scene(r) == "trans" and r.get("bus"):
        return r.get("bf", 0) / (r["bus"] / 1e6)
    return r.get("fps", 0)


def cell(v, fmt_str="{:.1f}"):
    return fmt_str.format(v) if v is not None else "—"


def pick(rs, usb):
    for r in rs:
        if bool(r.get("usb")) == usb:
            return r
    return None


def analyze(rows, headers, marks, outdir=None):
    if not rows:
        print("没有可分析的行。")
        return None

    files = sorted({h.get("_file", "?") for h in headers}) or ["(无 header)"]
    hd = headers[0] if headers else {}
    nusb = sum(1 for r in rows if r.get("usb"))
    nbat = len(rows) - nusb
    span = max(r.get("t", 0) for r in rows) / 1000.0

    report = ["# Nova Buddy 真机帧率报告", "",
              f"- 日志：{', '.join(files)}",
              f"- 固件 {hd.get('fw', '?')} · 跑单 {hd.get('plan', '?')} · 每格窗口 {hd.get('cellMs', '?')} ms",
              f"- 行数 {len(rows)}（插电 {nusb} / 电池 {nbat}）· 手动标记 {len(marks)} 条",
              ""]

    # ① 逐格对比
    groups = {}
    for r in rows:
        groups.setdefault(r.get("lbl", "?"), []).append(r)
    report += ["## 1. 插电 vs 电池：逐格对比", "",
               "| 标签 | 目标 | 插电 fps | 插电 单帧p95 | 插电 帧间隔p95 | 电池 fps | 电池 单帧p95 | 电池/插电 | 备注 |",
               "|---|---|---|---|---|---|---|---|---|"]
    order = []
    for lbl, rs in groups.items():
        ref = pick(rs, True) or pick(rs, False)
        order.append(((ref.get("th", 0), ref.get("lt", 0), ref.get("pg", 0), ref.get("t", 0)), lbl))
    order.sort()
    for _, lbl in order:
        rs = groups[lbl]
        u, b = pick(rs, True), pick(rs, False)
        ref = u or b
        tfu = row_target_fps(u) if u else None
        tfb = row_target_fps(b) if b else None
        tf_txt = str(tfu) if tfu == tfb or tfb is None or tfu is None else f"{tfu}/{tfb}"
        uf = disp_fps(u) if u else None
        bf = disp_fps(b) if b else None
        ratio = f"{bf / uf:.2f}" if (u and b and uf and uf > 1) else "—"
        notes = []
        fu = flags_of(u) if u else []
        fb = flags_of(b) if b else []
        if fu:
            notes.append("插电：" + "、".join(fu))
        if fb:
            notes.append("电池：" + "、".join(fb))
        report.append(
            f"| {lbl} | {tf_txt} | {cell(uf)} | {cell(u.get('u95', 0) / 1000 if u else None)} ms | "
            f"{cell(u.get('p95') if u and row_scene(u) != 'trans' else None)} ms | "
            f"{cell(bf)} | {cell(b.get('u95', 0) / 1000 if b else None)} ms | {ratio} | "
            f"{'；'.join(notes)} |")

    # ② 电源档
    report += ["", "## 2. 电源档 × 供电", "",
               "| 供电 | 电源档 | CPU MHz | 格数 | 平均 fps | 平均单帧 p95 |", "|---|---|---|---|---|---|"]
    pw = {}
    for r in rows:
        key = ("插电" if r.get("usb") else "电池", int(r.get("pwr", 0)), int(r.get("mhz", 0)))
        pw.setdefault(key, []).append(r)
    names = ["自适应", "长续航", "灵动"]
    for (src, pwr, mhz), rs in sorted(pw.items()):
        vals = [disp_fps(r) for r in rs if r.get("f", 0) > 0]
        pushes = [r.get("u95", 0) for r in rs if r.get("f", 0) > 0]
        report.append(f"| {src} | {names[pwr] if pwr < 3 else pwr} | {mhz} | {len(rs)} | "
                      f"{cell(sum(vals) / len(vals) if vals else None)} | "
                      f"{cell(sum(pushes) / len(pushes) / 1000 if pushes else None)} ms |")

    # ③ 专题
    def avg_fps(pred):
        vals = [disp_fps(r) for r in rows if pred(r) and r.get("f", 0) > 1]
        return sum(vals) / len(vals) if vals else None

    def avg_push(pred):
        vals = [r.get("u95", 0) / 1000 for r in rows if pred(r) and r.get("f", 0) > 1]
        return sum(vals) / len(vals) if vals else None

    report += ["", "## 3. 专题", "",
               "| 场景 | 供电 | 格数 | 平均 fps | 平均单帧 p95 |", "|---|---|---|---|---|"]
    for scene, name in (("trans", "转场（横向滑动）"), ("aod", "AOD 稳态"), ("aod_in", "AOD 进入"),
                        ("aod_out", "AOD 退出"), ("approval", "审批浮层"), ("pet", "宠物动作（24）")):
        for usb, src in ((True, "插电"), (False, "电池")):
            sel = [r for r in rows if row_scene(r) == scene and bool(r.get("usb")) == usb]
            if not sel:
                continue
            report.append(f"| {name} | {src} | {len(sel)} | "
                          f"{cell(avg_fps(lambda r, s=scene, u=usb: row_scene(r) == s and bool(r.get('usb')) == u))} | "
                          f"{cell(avg_push(lambda r, s=scene, u=usb: row_scene(r) == s and bool(r.get('usb')) == u))} ms |")
    pets = [r for r in rows if row_scene(r) == "pet"]
    if pets:
        worst = min(pets, key=lambda r: r.get("fps", 99))
        best = max(pets, key=lambda r: r.get("fps", 0))
        report.append(f"| 最慢宠物动作 | — | {worst.get('lbl')} | {disp_fps(worst):.1f} fps | "
                      f"{worst.get('u95', 0) / 1000:.1f} ms |")
        report.append(f"| 最快宠物动作 | — | {best.get('lbl')} | {disp_fps(best):.1f} fps | "
                      f"{best.get('u95', 0) / 1000:.1f} ms |")

    # ④ 异常榜
    bad = []
    for r in rows:
        f = flags_of(r)
        if "低于目标 15%" in f or "超预算帧 >10%" in f or "转场帧率" in "".join(f):
            bad.append((r, f))
    report += ["", "## 4. 异常榜", ""]
    if bad:
        report += ["| 标签 | 供电 | 目标 | 实测 fps | 帧间隔 p95/p99 | 单帧 p95 | 说明 |",
                   "|---|---|---|---|---|---|---|"]
        for r, f in sorted(bad, key=lambda x: disp_fps(x[0]))[:40]:
            report.append(f"| {r.get('lbl')} | {'插电' if r.get('usb') else '电池'} | {row_target_fps(r)} | "
                          f"{disp_fps(r):.1f} | {r.get('p95')}/{r.get('p99')} ms | "
                          f"{r.get('u95', 0) / 1000:.1f} ms | {'、'.join(f)} |")
    else:
        report.append("没有格子明显低于目标。")

    # ⑤ 可信度
    dirty = [r for r in rows if r.get("tch") or r.get("sg") or r.get("qg") or r.get("tg") or r.get("cg")]
    empty_anim = [r for r in rows if r.get("f", 0) == 0 and row_scene(r) in ("anim", "gesture", "pet")]
    report += ["", "## 5. 数据可信度", "",
               f"- 窗口内被真人触碰或收到宿主推送：{len(dirty)} / {len(rows)}",
               f"- 动画场景却零推帧：{len(empty_anim)}（多为该主题这一页本来没有动效）"]
    if marks:
        report += ["", "手动标记："] + [f"- t={m.get('t')}ms {m.get('note')}" for m in marks[:20]]

    # ⑥ 结论
    home_usb = groups.get("claude.home.anim") or groups.get("ocean.home.anim")
    if home_usb:
        u, b = pick(home_usb, True), pick(home_usb, False)
        if u and b:
            report += ["", "## 6. 一句话结论", "",
                       f"- 主屏宠物舞台：插电 {disp_fps(u):.0f}fps / 电池 {disp_fps(b):.0f}fps"
                       f"（单帧 {u.get('u95', 0) / 1000:.1f} / {b.get('u95', 0) / 1000:.1f} ms）"]
    tr = [disp_fps(r) for r in rows if row_scene(r) == "trans"]
    if tr:
        report.append(f"- 横向滑动转场实际约 {sum(tr) / len(tr):.0f}fps（目标 60）：全屏合成一帧就要 "
                      f"{sum(r.get('u95', 0) for r in rows if row_scene(r) == 'trans') / len(tr) / 1000:.0f}ms 量级")
    aod = [disp_fps(r) for r in rows if row_scene(r) == "aod" and r.get("f", 0) > 0]
    if aod:
        report.append(f"- AOD 稳态 {sum(aod) / len(aod):.1f}fps（目标 4–5）")
    report.append("")

    text = "\n".join(report) + "\n"
    if outdir:
        outdir = Path(outdir)
        outdir.mkdir(parents=True, exist_ok=True)
        (outdir / "report.md").write_text(text, encoding="utf-8")
        cols = ["_file", "i", "t", "ms", "lbl", "th", "lt", "pg", "tab", "pwr", "usb", "mhz",
                "aod", "lcd", "ap", "f", "tk", "tf", "fps", "tps", "p50", "p95", "p99", "mx",
                "ov", "bf", "bus", "btf", "u50", "u95", "umx", "ui", "dec", "bat", "mv",
                "sg", "qg", "tg", "cg", "tch", "nc", "nr", "ns"]
        csv = [",".join(cols)]
        for r in rows:
            csv.append(",".join(str(r.get(c, "")) for c in cols))
        (outdir / "summary.csv").write_text("\n".join(csv) + "\n", encoding="utf-8")
        print(f"报告已写入 {outdir / 'report.md'}（{len(rows)} 行）")
    return text


def run_self_test():
    """离线自检：合成一份日志，验证解析、场景归因、异常判据。"""
    checks = []

    def check(cond, msg):
        checks.append((bool(cond), msg))

    rows = [
        {"i": 0, "ms": 4000, "t": 1000, "lbl": "claude.home.anim", "th": 2, "lt": 0, "pg": 0, "pwr": 0,
         "usb": 1, "mhz": 240, "f": 240, "tk": 240, "tf": 60, "fps": 59.9, "tps": 60.0,
         "p50": 16, "p95": 17, "p99": 20, "mx": 22, "ov": 0, "u50": 10000, "u95": 11000,
         "umx": 12000, "ui": 52, "dec": 4},
        {"i": 1, "ms": 4000, "t": 5000, "lbl": "claude.quota.gesture", "th": 2, "lt": 0, "pg": 1, "pwr": 0,
         "usb": 1, "mhz": 240, "f": 100, "tk": 120, "tf": 30, "fps": 24.0, "tps": 29.0,
         "p50": 33, "p95": 60, "p99": 90, "mx": 120, "ov": 30, "u50": 8000, "u95": 14000,
         "umx": 20000, "ui": 70, "dec": 2, "qg": 1},
        {"i": 2, "ms": 4000, "t": 9000, "lbl": "claude.rank.idle", "th": 2, "lt": 0, "pg": 2, "pwr": 0,
         "usb": 0, "mhz": 80, "f": 0, "tk": 30, "tf": 10, "fps": 0.0, "tps": 9.8,
         "p50": 0, "p95": 0, "p99": 0, "mx": 0, "ov": 0},
        {"i": 3, "ms": 4000, "t": 13000, "lbl": "claude.pet.07", "th": 2, "lt": 0, "pg": 0, "pwr": 0,
         "usb": 1, "mhz": 240, "f": 0, "tk": 20, "tf": 10, "fps": 0.0, "tps": 9.9, "tch": 1},
    ]
    check(row_scene(rows[0]) == "anim", "label 归因 anim")
    check(row_scene(rows[1]) == "gesture", "label 归因 gesture")
    check(row_scene({"lbl": "claude.p1.tokens.anim"}) == "anim", "电源标签带 p1 也能归因")
    check(row_scene({"lbl": "claude_lt.set_snd.gesture"}) == "gesture", "浅色标签归因")
    flags = flags_of(rows[1])
    check("低于目标 15%" in flags, "识别低于目标")
    check("超预算帧 >10%" in flags, "识别超预算")
    check(flags_of(rows[3])[0] == "被人碰过", "识别真人干扰")
    check(flags_of(rows[0]) == [], "正常格子不误报")

    tmp = OUT_ROOT / "_self_test"
    text = analyze(rows, [{"fw": "test", "plan": "auto", "steps": 4, "_file": "x.jsonl"}],
                   [{"t": 500, "note": "标记"}], tmp)
    check(text and "claude.home.anim" in text, "报告包含行标签")
    check((tmp / "report.md").exists(), "写出 report.md")
    csv = (tmp / "summary.csv").read_text(encoding="utf-8").splitlines()
    check(len(csv) == 5 and csv[0].startswith("_file,i,t,"), "写出 summary.csv")

    bad = [m for ok, m in checks if not ok]
    for m in bad:
        print("FAIL:", m)
    if bad:
        print(f"FAILED {len(bad)}/{len(checks)}")
        return 1
    print(f"PASS {len(checks)} checks (perf_probe self-test)")
    return 0


def main():
    ap = argparse.ArgumentParser(description="Nova Buddy 真机性能记录工具")
    ap.add_argument("--port", default=None)
    sub = ap.add_subparsers(dest="cmd")

    p_run = sub.add_parser("run", help="下发跑单")
    p_run.add_argument("--mode", choices=["auto", "live"], default="auto")
    p_run.add_argument("--plan", choices=["full", "quick", "tail", "trans"], default="full")
    p_run.add_argument("--cell-ms", type=int, default=4000)
    p_run.add_argument("--delay-ms", type=int, default=0)
    p_run.add_argument("--wait", action="store_true", help="盯到跑完")
    p_run.add_argument("--no-wait", action="store_true")

    sub.add_parser("stop", help="停止当前记录")

    p_mark = sub.add_parser("mark", help="手动模式打一条标记")
    p_mark.add_argument("note")

    p_fetch = sub.add_parser("fetch", help="取回卡上日志")
    p_fetch.add_argument("--latest", action="store_true")

    p_an = sub.add_parser("analyze", help="分析日志出报告")
    p_an.add_argument("paths", nargs="*")
    p_an.add_argument("--out", default=None)
    p_an.add_argument("--self-test", action="store_true")

    args = ap.parse_args()
    if args.cmd == "run":
        return do_run(args)
    if args.cmd == "stop":
        return do_stop(args)
    if args.cmd == "mark":
        return do_mark(args)
    if args.cmd == "fetch":
        return do_fetch(args)
    if args.cmd == "analyze":
        if args.self_test:
            return run_self_test()
        paths = [Path(p) for p in (args.paths or [OUT_ROOT])]
        rows, headers, marks = load_rows(paths)
        if args.out:
            outdir = Path(args.out)
        elif len(paths) == 1 and paths[0].is_dir():
            outdir = paths[0]       # 传目录就写回该目录，省得再带 --out
        else:
            outdir = None
        text = analyze(rows, headers, marks, outdir)
        if text and not outdir:
            print(text)
        return 0
    ap.print_help()
    return 1


if __name__ == "__main__":
    sys.exit(main())
