#!/usr/bin/env python3
"""把 tools/assets/sfx_table.json 渲染成 WAV，方便在 Mac 上逐组试听。

## 为什么单独写一个

固件的音效不是音频文件，是 src/hw/audio.cpp 的 beepTask 里实时合成的正弦滑音。
所以「本地试听」必须精确复刻那段合成公式，否则听到的和设备上响的不是一回事：

    16kHz 采样 · 正弦波 · 逐样本线性扫频 f0→f1
    振幅 AUDIO_AMP(6000) × vol%  ·  首尾各 5ms 线性淡入淡出
    每个音独立起相位（固件每条 cue 是独立 AudioReq，phase 各从 0 开始）

本文件与 tools/assets/gen_sfx_cues.py 读同一份 JSON，两边不允许各存一份参数。

## 用法

    python3 tools/assets/audio_preview.py                 # 生成全部分组到 tools/sim/out/sfx/
    python3 tools/assets/audio_preview.py --play          # 生成后再逐组播放
    python3 tools/assets/audio_preview.py --only 09_clawd_tap --play
"""

import argparse
import json
import math
import os
import struct
import subprocess
import sys
import wave

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
TABLE = os.path.join(HERE, "sfx_table.json")

AUDIO_SR = 16000
AUDIO_AMP = 6000
FADE_MS = 5
DEFAULT_VOL_PCT = 75      # 与 NovaSettings::soundPct 默认值一致


def render_tone(f0: int, f1: int, dur_ms: int, vol_pct: int) -> list[float]:
    """复刻 beepTask 的 TONE 分支，逐样本生成 [-1,1] 区间浮点样本。"""
    total = AUDIO_SR * dur_ms // 1000
    if total <= 0:
        return []
    fade = AUDIO_SR * FADE_MS // 1000
    if fade * 2 > total:
        fade = total // 2
    amp_scale = (min(vol_pct, 100)) / 100.0
    out = []
    phase = 0.0
    two_pi = 2.0 * math.pi
    for idx in range(total):
        t = idx / (total - 1) if total > 1 else 0.0
        freq = f0 + (f1 - f0) * t
        if fade > 0 and idx < fade:
            env = idx / fade
        elif fade > 0 and idx >= total - fade:
            env = (total - 1 - idx) / fade
        else:
            env = 1.0
        out.append(AUDIO_AMP * amp_scale * env * math.sin(phase) / 32768.0)
        phase += two_pi * freq / AUDIO_SR
        if phase > two_pi:
            phase -= two_pi
    return out


def render_cue(tones: list, vol_pct: int) -> list[float]:
    samples = []
    for f0, f1, dur in tones:
        samples.extend(render_tone(f0, f1, dur, vol_pct))
    return samples


def silence(ms: int) -> list[float]:
    return [0.0] * (AUDIO_SR * ms // 1000)


def write_wav(path: str, samples: list[float]) -> None:
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(AUDIO_SR)
        frames = bytearray()
        for s in samples:
            v = int(round(max(-1.0, min(1.0, s)) * 32767))
            frames += struct.pack("<h", v)
        w.writeframes(bytes(frames))


def main() -> int:
    ap = argparse.ArgumentParser(description="渲染电子音效表为 WAV 供本地试听")
    ap.add_argument("--out", default="tools/sim/out/sfx",
                    help="输出目录（默认 tools/sim/out/sfx，已在 .gitignore 里）")
    ap.add_argument("--vol", type=int, default=DEFAULT_VOL_PCT, help="音量百分比 0..100")
    ap.add_argument("--gap", type=int, default=500, help="变体之间的静音毫秒")
    ap.add_argument("--only", default="", help="只渲染指定 group id")
    ap.add_argument("--play", action="store_true", help="渲染后逐组用 afplay 播放")
    ap.add_argument("--list", action="store_true", help="只打印清单，不出文件")
    args = ap.parse_args()

    with open(TABLE, encoding="utf-8") as f:
        table = json.load(f)

    out_dir = args.out if os.path.isabs(args.out) else os.path.join(ROOT, args.out)
    only = {s.strip() for s in args.only.split(",") if s.strip()}
    made = []

    for grp in table["groups"]:
        if only and grp["id"] not in only:
            continue
        print(f"\n=== {grp['id']}  {grp['title']} ===")
        combined = []
        marks = []
        for v in grp["variants"]:
            pet = table["pets"][v["pet"]]
            cue = pet["cues"][v["cue"]]
            raw = render_cue(cue["tones"], args.vol)
            dur_ms = len(raw) * 1000 // AUDIO_SR
            marks.append((v["label"], cue["desc"], dur_ms))
            print(f"  {v['label']:24s} {dur_ms:4d}ms  {cue['desc']}")
            combined.extend(raw)
            combined.extend(silence(args.gap))
        if args.list:
            continue
        path = os.path.join(out_dir, f"{grp['id']}.wav")
        write_wav(path, combined)
        made.append((path, marks))
        print(f"  -> {os.path.relpath(path, ROOT)}  "
              f"({len(combined) / AUDIO_SR:.2f}s, {len(grp['variants'])} 条变体)")

    if args.list:
        return 0

    print(f"\n共 {len(made)} 个文件 -> {os.path.relpath(out_dir, ROOT)}/")

    if args.play:
        for path, marks in made:
            print(f"\n▶ {os.path.basename(path)}")
            for i, (label, desc, dur) in enumerate(marks, 1):
                print(f"   {i}. {label} ({dur}ms) — {desc}")
            subprocess.run(["afplay", path], check=False)
    return 0


if __name__ == "__main__":
    sys.exit(main())
