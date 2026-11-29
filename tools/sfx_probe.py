#!/usr/bin/env python3
"""音效探测工具：手动发单条/连环音效，每次自动报告设备侧计数器。

## 为什么要有这个

「短音听不到」和「一条音响两次」是两种完全不同的故障，混在一起测永远看不清。
本工具每次发完音都会打印设备侧计数器变化：

    aq = hwTone() 成功入队次数
    ap = beepTask 真正走进发声分支的次数
    al = 播放途中被录音打断
    sk = 出队时正赶上录音请求，直接丢弃

对照关系：
    你听到 0 次，ap 涨 1  → 设备以为播了，但喇叭没出声（功放/硬件/振幅）
    你听到 2 次，ap 涨 1  → 一次入队播了两次（不太可能，除非 DMA 重放）
    你听到 0 次，ap 涨 0  → 命令没进来（串口/队列）

## 用法

    # 看当前状态
    python3 tools/sfx_probe.py stat

    # 单条音（默认 96ms / 1000Hz / vol75 / amp 用固件默认）
    python3 tools/sfx_probe.py tone --ms 96
    python3 tools/sfx_probe.py tone --ms 40 --amp 13000
    python3 tools/sfx_probe.py tone --ms 200 --hz 500 --vol 100

    # 连环 n 条，自动报每条的前后计数
    python3 tools/sfx_probe.py repeat --n 5 --ms 96 --gap 1.2

    # 功放控制（单独跑，或用 --pa on 内嵌）
    python3 tools/sfx_probe.py pa --mode on
    python3 tools/sfx_probe.py pa --mode auto --delay 40

    # 预设用例（会逐条打印该做什么）
    python3 tools/sfx_probe.py case --name basic

## 功放模式
    auto  固件默认：有声才开，静默 600ms 后关（每次首音要重新上电）
    on    强制常开，排除功放建立时间
    off   强制关，用来验证「关了确实不响」

不用 pyserial：它开 /dev/cu.usbmodem* 会拉 DTR/RTS 触发 rst:0x15 硬件复位，
一复位计数器全清零，测不成。这里走裸 os.open + termios。
"""

import argparse
import json
import os
import sys
import termios
import time

DEFAULT_PORT = "/dev/cu.usbmodem21101"


class Dev:
    def __init__(self, port: str) -> None:
        self.fd = os.open(port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
        a = termios.tcgetattr(self.fd)
        a[0] = 0
        a[1] = 0
        a[2] &= ~termios.HUPCL
        a[2] |= termios.CLOCAL
        a[4] = a[5] = termios.B115200
        termios.tcsetattr(self.fd, termios.TCSANOW, a)
        self._drain(0.3)

    def close(self) -> None:
        os.close(self.fd)

    def _drain(self, secs: float) -> str:
        end = time.time() + secs
        out = b""
        while time.time() < end:
            try:
                d = os.read(self.fd, 65536)
            except BlockingIOError:
                time.sleep(0.01)
                continue
            except OSError:
                break
            if d:
                out += d
        return out.decode("utf-8", "replace")

    def send(self, obj: dict, settle: float = 0.25) -> str:
        os.write(self.fd, (json.dumps(obj) + "\n").encode())
        time.sleep(settle)
        return self._drain(0.08)

    def counters(self) -> dict:
        os.write(self.fd, b'{"cmd":"stat"}\n')
        time.sleep(1.0)
        txt = self._drain(0.35)
        out = {}
        for line in txt.splitlines():
            if line.startswith("audio="):
                for kv in line.split():
                    if kv.startswith("audio="):
                        kv = kv[len("audio="):]
                    if "=" in kv:
                        k, v = kv.split("=", 1)
                        out[k] = v
        return out

    def pa(self, mode: str, delay: int | None = None) -> dict:
        val = {"auto": -1, "on": 1, "off": 0}[mode]
        cmd = {"cmd": "sfxdiag", "pa": val}
        if delay is not None:
            cmd["delayMs"] = delay
        self.send(cmd, 0.3)
        return self.counters()

    def amp(self, value: int) -> None:
        self.send({"cmd": "sfxdiag", "amp": value}, 0.3)

    def tone(self, hz: int, ms: int, vol: int, settle: float = 0.05) -> dict:
        self.send({"cmd": "tone", "f0": hz, "f1": hz, "ms": ms, "vol": vol},
                  settle)
        return self.counters()


def d(before: dict, after: dict, key: str) -> int:
    try:
        return int(after.get(key, 0)) - int(before.get(key, 0))
    except (TypeError, ValueError):
        return -1


def report(tag: str, before: dict, after: dict, expect_sound: bool = True) -> None:
    aq, ap = d(before, after, "aq"), d(before, after, "ap")
    al, sk = d(before, after, "al"), d(before, after, "sk")
    flag = ""
    if expect_sound and ap == 0:
        flag = "  ← 设备没进发声分支"
    elif expect_sound and aq == 0:
        flag = "  ← 命令没进队列"
    print(f"  [{tag}] aq+{aq} ap+{ap} al+{al} sk+{sk}{flag}")


# ── 预设用例 ────────────────────────────────────────────────────────────
CASES = {
    "basic": [
        ("静默 3 秒让功放落回关闭态", None),
        ("40ms  默认振幅 6000   vol75", {"hz": 1000, "ms": 40, "vol": 75}),
        ("96ms  默认振幅 6000   vol75", {"hz": 1000, "ms": 96, "vol": 75}),
        ("200ms 默认振幅 6000   vol75", {"hz": 1000, "ms": 200, "vol": 75}),
    ],
    "amp": [
        ("静默 3 秒", None),
        ("96ms amp6000  (原状)", {"hz": 1000, "ms": 96, "vol": 75, "amp": 6000}),
        ("96ms amp13000 (+7dB)", {"hz": 1000, "ms": 96, "vol": 75, "amp": 13000}),
        ("96ms amp20000 (+10dB)", {"hz": 1000, "ms": 96, "vol": 75, "amp": 20000}),
        ("96ms amp26000 (+13dB 上限)", {"hz": 1000, "ms": 96, "vol": 75, "amp": 26000}),
    ],
    "duration": [
        ("静默 3 秒", None),
        ("20ms  amp20000", {"hz": 1000, "ms": 20, "vol": 75, "amp": 20000}),
        ("40ms  amp20000", {"hz": 1000, "ms": 40, "vol": 75, "amp": 20000}),
        ("60ms  amp20000", {"hz": 1000, "ms": 60, "vol": 75, "amp": 20000}),
        ("96ms  amp20000", {"hz": 1000, "ms": 96, "vol": 75, "amp": 20000}),
        ("200ms amp20000", {"hz": 1000, "ms": 200, "vol": 75, "amp": 20000}),
    ],
    "repeat": [
        ("静默 3 秒", None),
        ("96ms 第1条（功放要上电）", {"hz": 1000, "ms": 96, "vol": 75}),
        ("96ms 第2条（间隔 0.4s，功放还开着）", {"hz": 1000, "ms": 96, "vol": 75, "gap": 0.4}),
        ("96ms 第3条（间隔 0.4s，功放还开着）", {"hz": 1000, "ms": 96, "vol": 75, "gap": 0.4}),
        ("96ms 第4条（间隔 3s，功放已关）", {"hz": 1000, "ms": 96, "vol": 75, "gap": 3.0}),
    ],
    "pitch": [
        ("静默 3 秒", None),
        ("500Hz  200ms", {"hz": 500, "ms": 200, "vol": 75}),
        ("1000Hz 200ms", {"hz": 1000, "ms": 200, "vol": 75}),
        ("2000Hz 200ms", {"hz": 2000, "ms": 200, "vol": 75}),
        ("4000Hz 200ms", {"hz": 4000, "ms": 200, "vol": 75}),
    ],
}


def main() -> int:
    ap = argparse.ArgumentParser(
        description="音效探测：手动发单条/连环音效并报告设备计数器",
        formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog=__doc__)
    ap.add_argument("--port", default=DEFAULT_PORT)
    sub = ap.add_subparsers(dest="cmd", required=True)

    p = sub.add_parser("stat", help="打印当前计数器与功放状态")

    p = sub.add_parser("tone", help="发一条音")
    p.add_argument("--hz", type=int, default=1000)
    p.add_argument("--ms", type=int, default=96)
    p.add_argument("--vol", type=int, default=75)
    p.add_argument("--amp", type=int, default=None, help="临时改振幅（不传则用固件当前值）")
    p.add_argument("--pa", choices=["auto", "on", "off"], default=None)
    p.add_argument("--delay", type=int, default=None, help="功放建立延时 ms")

    p = sub.add_parser("repeat", help="连续发 n 条")
    p.add_argument("--n", type=int, default=5)
    p.add_argument("--hz", type=int, default=1000)
    p.add_argument("--ms", type=int, default=96)
    p.add_argument("--vol", type=int, default=75)
    p.add_argument("--gap", type=float, default=1.2)
    p.add_argument("--amp", type=int, default=None)
    p.add_argument("--pa", choices=["auto", "on", "off"], default=None)

    p = sub.add_parser("pa", help="改功放模式")
    p.add_argument("--mode", choices=["auto", "on", "off"], required=True)
    p.add_argument("--delay", type=int, default=None)

    p = sub.add_parser("case", help="跑预设用例")
    p.add_argument("--name", choices=sorted(CASES), required=True)
    p.add_argument("--pa", choices=["auto", "on", "off"], default=None)

    p = sub.add_parser("reset", help="恢复固件默认（amp=6000, pa=auto, delay=10）")

    args = ap.parse_args()
    dev = Dev(args.port)
    try:
        if args.cmd == "stat":
            c = dev.counters()
            print("设备侧计数器：")
            for k in ("aq", "ap", "al", "sk", "pa", "force", "delay", "amp"):
                print(f"  {k:8s} = {c.get(k, '?')}")
            return 0

        if args.cmd == "reset":
            dev.send({"cmd": "sfxdiag", "pa": -1, "delayMs": 10, "amp": 0}, 0.3)
            print("已恢复默认：pa=auto delay=10 amp=6000")
            return 0

        if args.cmd == "pa":
            c = dev.pa(args.mode, args.delay)
            print(f"功放模式 -> {args.mode}"
                  f"{f', 延时 {args.delay}ms' if args.delay is not None else ''}")
            print(f"  设备回报 pa={c.get('pa')} force={c.get('force')} delay={c.get('delay')}")
            return 0

        if args.cmd == "tone":
            if args.pa:
                dev.pa(args.pa, args.delay)
            if args.amp is not None:
                dev.amp(args.amp)
            before = dev.counters()
            print(f"▶ {args.ms}ms {args.hz}Hz vol{args.vol}% "
                  f"amp={args.amp if args.amp is not None else '固件默认'}")
            after = dev.tone(args.hz, args.ms, args.vol)
            report("结果", before, after)
            return 0

        if args.cmd == "repeat":
            if args.pa:
                dev.pa(args.pa, None)
            if args.amp is not None:
                dev.amp(args.amp)
            print(f"▶ {args.n} 条 {args.ms}ms {args.hz}Hz，间隔 {args.gap}s")
            time.sleep(2.5)
            for i in range(1, args.n + 1):
                before = dev.counters()
                after = dev.tone(args.hz, args.ms, args.vol)
                report(f"第{i}条", before, after)
                if i < args.n:
                    time.sleep(args.gap)
            return 0

        if args.cmd == "case":
            steps = CASES[args.name]
            if args.pa:
                dev.pa(args.pa, None)
            print(f"▶ 用例 {args.name}（{len(steps)} 步），请每步之后记下：响了几次\n")
            for i, (label, opts) in enumerate(steps, 1):
                if opts is None:
                    print(f"--- {i}. {label} ---")
                    time.sleep(3.0)
                    continue
                if "amp" in opts:
                    dev.amp(opts["amp"])
                before = dev.counters()
                print(f"--- {i}. {label} ---")
                after = dev.tone(opts["hz"], opts["ms"], opts["vol"])
                report("设备", before, after)
                time.sleep(max(opts.get("gap", 1.6), 1.6))
            return 0
    finally:
        dev.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
