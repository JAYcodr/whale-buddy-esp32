#!/usr/bin/env python3
"""真机 Flight Recorder 抓取与分析工具（零复位裸开串口）。

用途：
  在真机执行动效、转场、AOD 背光渐变或手势交互时，发 `{"cmd":"trace","ms":...}` 触发
  固件内存环形缓冲录制（录制期内零串口日志干扰），完成后自动收齐 `TRAC_BEGIN..TRAC_END`，
  保存原始 JSONL 并输出 P50/P95/P99 drawPushUs、实际帧率、分支占比、背光曲线与动作跃迁。

用法：
  # 抓 1.5s 并在 80ms 后触发一次左滑转场
  python3 tools/trace_probe.py --ms 1500 --swipe 320,220,40,220,180 --out /tmp/slide.jsonl

  # 抓 1.2s AOD 进入背光渐变
  python3 tools/trace_probe.py --ms 1200 --aodforce 1 --out /tmp/aod_in.jsonl

  # 离线分析已保存的 JSONL
  python3 tools/trace_probe.py --analyze /tmp/slide.jsonl

  # 无硬件自检（接入 check_all.sh）
  python3 tools/trace_probe.py --self-test
"""

import argparse
import json
import os
import sys
import termios
import time
from collections import Counter
from pathlib import Path

DEFAULT_PORT = "/dev/cu.usbmodem21101"


def open_port(port: str) -> int:
    """裸开串口：不碰 DTR/RTS，清 HUPCL / 拉 CLOCAL，避免触发 ESP32 USB-JTAG 硬件复位。"""
    fd = os.open(port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    attrs = termios.tcgetattr(fd)
    attrs[0] = 0
    attrs[1] = 0
    attrs[2] &= ~termios.HUPCL
    attrs[2] |= termios.CLOCAL
    attrs[4] = attrs[5] = termios.B115200
    termios.tcsetattr(fd, termios.TCSANOW, attrs)
    return fd


def drain(fd: int, settle_s: float = 0.25) -> bytes:
    end = time.time() + settle_s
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


def percentile(sorted_vals: list[float], pct: float) -> float:
    if not sorted_vals:
        return 0.0
    if len(sorted_vals) == 1:
        return sorted_vals[0]
    k = (len(sorted_vals) - 1) * (pct / 100.0)
    lo = int(k)
    hi = min(lo + 1, len(sorted_vals) - 1)
    return sorted_vals[lo] + (sorted_vals[hi] - sorted_vals[lo]) * (k - lo)


def parse_trace_stream(text: str) -> tuple[dict, list[dict]]:
    """从混杂串口日志的文本里精确抽出 TRAC_BEGIN..TRAC_END 段。"""
    meta = {}
    samples = []
    inside = False
    for raw in text.splitlines():
        line = raw.strip()
        if line.startswith("TRAC_BEGIN"):
            rest = line[len("TRAC_BEGIN"):].strip()
            meta = json.loads(rest) if rest else {}
            samples = []
            inside = True
            continue
        if line == "TRAC_END" and inside:
            inside = False
            break
        if inside and line.startswith("{"):
            samples.append(json.loads(line))
    return meta, samples


def summarize_samples(samples: list[dict], meta: dict | None = None) -> dict:
    meta = meta or {}
    n = len(samples)
    if n == 0:
        return {"count": 0, "dropped": meta.get("dropped", 0)}

    t_span_ms = (samples[-1]["t"] - samples[0]["t"]) / 1000.0 if n >= 2 else 0.0
    drawn = [s for s in samples if s.get("br") != "idle"]
    push_ms = sorted(s["us"] / 1000.0 for s in drawn)
    dts_ms = []
    for i in range(1, n):
        dt = (samples[i]["t"] - samples[i - 1]["t"]) / 1000.0
        if dt > 0:
            dts_ms.append(dt)
    eff_fps = (len(drawn) * 1000.0 / t_span_ms) if t_span_ms > 0 else 0.0

    branches = Counter(s.get("br", "idle") for s in samples)
    brts = [s.get("brt", 0) for s in samples]
    mhzs = Counter(s.get("mhz", 0) for s in samples)

    # 动作状态与仲裁层级跃迁轨迹
    transitions = []
    prev_pair = None
    for s in samples:
        pair = (s.get("nva", -1), s.get("ar", -1))
        if pair != prev_pair:
            transitions.append({
                "t_ms": round(s["t"] / 1000.0, 1),
                "nva": pair[0],
                "reason": pair[1],
            })
            prev_pair = pair

    # 统计超过本帧目标帧率预算的帧数（仅统计实际绘帧）
    over_budget = 0
    for s in drawn:
        tfps = max(1, s.get("fps", 10))
        budget_us = 1_000_000.0 / tfps
        if s.get("us", 0) > budget_us:
            over_budget += 1

    return {
        "count": n,
        "drawn": len(drawn),
        "dropped": meta.get("dropped", 0),
        "span_ms": round(t_span_ms, 1),
        "eff_fps": round(eff_fps, 1),
        "push_p50_ms": round(percentile(push_ms, 50), 2),
        "push_p95_ms": round(percentile(push_ms, 95), 2),
        "push_p99_ms": round(percentile(push_ms, 99), 2),
        "push_max_ms": round(max(push_ms, default=0.0), 2),
        "dt_max_ms": round(max(dts_ms, default=0.0), 2),
        "over_budget": over_budget,
        "brt_min": min(brts),
        "brt_max": max(brts),
        "brt_changes": sum(1 for i in range(1, len(brts)) if brts[i] != brts[i - 1]),
        "branches": dict(branches),
        "mhz": dict(mhzs),
        "anim_transitions": transitions,
    }


def print_summary(rep: dict) -> None:
    if rep["count"] == 0:
        print("trace_probe: 0 samples captured")
        return
    print(
        f"trace_probe: samples={rep['count']} drawn={rep['drawn']} dropped={rep['dropped']} "
        f"span={rep['span_ms']}ms effFps={rep['eff_fps']} overBudget={rep['over_budget']}"
    )
    print(
        f"  draw+push ms: p50={rep['push_p50_ms']}  p95={rep['push_p95_ms']}  "
        f"p99={rep['push_p99_ms']}  max={rep['push_max_ms']}  (maxFrameGap={rep['dt_max_ms']}ms)"
    )
    print(
        f"  backlight   : raw {rep['brt_min']}..{rep['brt_max']} ({rep['brt_changes']} steps)"
    )
    print(f"  branches    : {rep['branches']}")
    print(f"  cpu MHz     : {rep['mhz']}")
    if rep["anim_transitions"]:
        trail = " -> ".join(
            f"@{t['t_ms']}ms(nva={t['nva']},r={t['reason']})"
            for t in rep["anim_transitions"][:8]
        )
        print(f"  anim trail  : {trail}")


def capture_live(args) -> int:
    fd = open_port(args.port)
    try:
        drain(fd, 0.25)
        os.write(fd, (json.dumps({"cmd": "trace", "ms": args.ms}) + "\n").encode())

        # 可选联动注入：等 60ms 让起始帧先落袋，再触发手势或转场。
        trigger_cmd = None
        if args.tap:
            x, y = (int(v) for v in args.tap.split(","))
            trigger_cmd = {"cmd": "tap", "x": x, "y": y}
        elif args.swipe:
            parts = [int(v) for v in args.swipe.split(",")]
            if len(parts) < 4:
                raise SystemExit("--swipe 格式应为 x0,y0,x1,y1[,ms]")
            trigger_cmd = {
                "cmd": "swipe",
                "x0": parts[0], "y0": parts[1],
                "x1": parts[2], "y1": parts[3],
                "ms": parts[4] if len(parts) >= 5 else 180,
            }
        elif args.hold:
            parts = [int(v) for v in args.hold.split(",")]
            if len(parts) < 3:
                raise SystemExit("--hold 格式应为 x,y,ms[,endX,endY,moveMs]")
            trigger_cmd = {
                "cmd": "hold",
                "x": parts[0], "y": parts[1], "ms": parts[2],
                "endX": parts[3] if len(parts) >= 4 else parts[0],
                "endY": parts[4] if len(parts) >= 5 else parts[1],
                "moveMs": parts[5] if len(parts) >= 6 else 140,
            }
        elif args.trans:
            trigger_cmd = {"cmd": "trans", "page": args.trans, "dir": args.dir}
        elif args.aodforce is not None:
            trigger_cmd = {"cmd": "aodforce", "on": args.aodforce}

        if trigger_cmd is not None:
            time.sleep(0.06)
            os.write(fd, (json.dumps(trigger_cmd) + "\n").encode())

        deadline = time.time() + (args.ms / 1000.0) + 6.0
        buf = bytearray()
        while time.time() < deadline:
            try:
                chunk = os.read(fd, 65536)
            except BlockingIOError:
                time.sleep(0.01)
                continue
            except OSError as exc:
                print(f"读串口失败: {exc}", file=sys.stderr)
                return 1
            if chunk:
                buf.extend(chunk)
                if b"TRAC_END" in buf:
                    break
    finally:
        os.close(fd)

    text = buf.decode("utf-8", "replace")
    meta, samples = parse_trace_stream(text)
    if not samples:
        print("未收到完整 TRAC_BEGIN..TRAC_END 数据段", file=sys.stderr)
        return 1

    if args.out:
        out_p = Path(args.out)
        out_p.parent.mkdir(parents=True, exist_ok=True)
        out_p.write_text("\n".join(json.dumps(s) for s in samples) + "\n", encoding="utf-8")
        print(f"Saved {out_p} ({len(samples)} frames)")

    print_summary(summarize_samples(samples, meta))
    return 0


def run_self_test() -> int:
    # 模拟混有普通串口日志 + 背光渐变 + 转场脉冲的完整流。
    fake_stream = "\n".join([
        "[pwr] evt=probe seq=12",
        'TRAC_BEGIN {"count":5,"dropped":0,"durMs":500}',
        '{"t":0,"us":8500,"br":"home_stage","fps":60,"dw":120,"dh":140,"dc":1,"pg":0,"nva":0,"ar":11,"mhz":240,"brt":180,"fl":32}',
        '{"t":16600,"us":11200,"br":"home_stage","fps":60,"dw":120,"dh":140,"dc":1,"pg":0,"nva":14,"ar":7,"mhz":240,"brt":120,"fl":32}',
        '{"t":33200,"us":19500,"br":"home_stage","fps":60,"dw":140,"dh":140,"dc":1,"pg":0,"nva":14,"ar":7,"mhz":240,"brt":60,"fl":32}',
        '{"t":213200,"us":180000,"br":"trans","fps":60,"dw":368,"dh":448,"dc":1,"pg":1,"nva":14,"ar":7,"mhz":240,"brt":0,"fl":48}',
        '{"t":230000,"us":0,"br":"idle","fps":10,"dw":0,"dh":0,"dc":0,"pg":1,"nva":14,"ar":7,"mhz":80,"brt":0,"fl":1}',
        "TRAC_END",
        "trailing log",
    ])
    meta, samples = parse_trace_stream(fake_stream)
    assert meta["count"] == 5 and len(samples) == 5
    rep = summarize_samples(samples, meta)
    assert rep["drawn"] == 4
    assert rep["over_budget"] == 2  # 19.5ms 和 180ms 超过 16.6ms 预算
    assert rep["brt_min"] == 0 and rep["brt_max"] == 180 and rep["brt_changes"] == 3
    assert rep["branches"]["home_stage"] == 3 and rep["branches"]["trans"] == 1
    assert len(rep["anim_transitions"]) == 2
    print("trace_probe self-test: 6 checks, 0 failed")
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description="真机 Flight Recorder 抓取与分析工具")
    ap.add_argument("--port", default=DEFAULT_PORT)
    ap.add_argument("--ms", type=int, default=1500, help="录制时长（100..10000ms）")
    ap.add_argument("--out", help="保存原始 JSONL 路径")
    ap.add_argument("--tap", help="录制开始后注入点击 x,y")
    ap.add_argument("--swipe", help="录制开始后注入滑动 x0,y0,x1,y1[,ms]")
    ap.add_argument("--hold", help="录制开始后注入按住 x,y,ms[,endX,endY,moveMs]")
    ap.add_argument("--trans", help="录制开始后走真实转场切到目标页（home/quota/rank/detail/settings/tokens/chat）")
    ap.add_argument("--dir", type=int, default=1, help="配合 --trans 的方向（1=左滑进，-1=右滑进）")
    ap.add_argument("--aodforce", type=int, choices=[0, 1], help="录制开始后强制进/出 AOD（测背光渐变曲线）")
    ap.add_argument("--analyze", help="离线分析已有 JSONL 文件")
    ap.add_argument("--self-test", action="store_true", help="离线自检解析与统计逻辑")
    args = ap.parse_args()

    if args.self_test:
        return run_self_test()
    if args.analyze:
        lines = Path(args.analyze).read_text(encoding="utf-8").splitlines()
        samples = [json.loads(ln) for ln in lines if ln.strip().startswith("{")]
        print_summary(summarize_samples(samples))
        return 0
    return capture_live(args)


if __name__ == "__main__":
    raise SystemExit(main())
