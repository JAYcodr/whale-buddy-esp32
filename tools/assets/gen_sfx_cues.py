#!/usr/bin/env python3
"""由 tools/assets/sfx_table.json 生成 src/audio/sfx_table.inc。

音效参数的唯一真源是那个 JSON，本脚本和 tools/assets/audio_preview.py 都读它：
改一个频率/时长，本地试听与固件行为同时变，不会出现两边对不上。

用法：
    python3 tools/assets/gen_sfx_cues.py            # 生成
    python3 tools/assets/gen_sfx_cues.py --check    # 只校验，不落盘（check_all.sh 用）
"""

import argparse
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
TABLE = os.path.join(HERE, "sfx_table.json")
OUT = os.path.join(ROOT, "src", "audio", "sfx_table.inc")

MAX_TONES = 4   # 单条 cue 最多几段音，生成时校验


def emit() -> str:
    with open(TABLE, encoding="utf-8") as f:
        table = json.load(f)

    lines = [
        "// 本文件由 tools/assets/gen_sfx_cues.py 自动生成，不要手改。",
        "// 参数真源：tools/assets/sfx_table.json（本地试听 tools/assets/audio_preview.py 读同一份）。",
        "",
        "struct SfxToneDef { uint16_t f0, f1, durMs; };",
        "struct SfxCueDef { uint8_t n; SfxToneDef tones[%d]; };" % MAX_TONES,
        "",
    ]

    # 每个宠物一张按 SfxKind 索引的表
    for pet, label in (("nova", "kSfxNova"), ("clawd", "kSfxClawd")):
        cues = table["pets"][pet]["cues"]
        by_kind = {}
        for name, cue in cues.items():
            k = cue.get("sfx_kind")
            if not k:
                continue
            by_kind[k] = cue
            if len(cue["tones"]) > MAX_TONES:
                raise SystemExit(
                    f"{pet}.{name} 有 {len(cue['tones'])} 段音，超过 MAX_TONES={MAX_TONES}")
        order = ["NAV_TICK", "NEW_EVENT", "APPROVAL_ARRIVE", "ACCEPT",
                 "DENY", "LOW_BATT", "SETTING_OK", "NAV_CONFIRM"]
        missing = [k for k in order if k not in by_kind]
        if missing:
            raise SystemExit(f"{pet} 缺少这些 SfxKind：{missing}")
        lines.append(f"// {table['pets'][pet]['label']}")
        lines.append(f"static constexpr SfxCueDef {label}[{len(order)}] = {{")
        for k in order:
            cue = by_kind[k]
            tones = ", ".join(f"{{ {t[0]}, {t[1]}, {t[2]} }}" for t in cue["tones"])
            pad = "," if len(cue["tones"]) < MAX_TONES else ""
            lines.append(f"  /* SfxKind::{k} */ {{ {len(cue['tones'])}, {{ {tones} }} }},"
                         f"  // {cue['desc']}")
        lines.append("};")
        lines.append("")

    # Clawd 点按反应表：直接按 NvaAnimKey 枚举索引，不存字符串（省 flash、也不用比较）
    clawd = table["pets"]["clawd"]["cues"]
    reacts = [(n, c) for n, c in clawd.items() if c.get("anim")]
    lines.append("// Clawd 点击反应：按 NvaAnimKey 枚举索引，没配的动作落回 CLICK 那条。")
    lines.append("struct SfxReactionDef { uint8_t anim; SfxCueDef cue; };")
    lines.append(f"static constexpr SfxReactionDef kSfxClawdReactions[{len(reacts)}] = {{")
    for name, cue in reacts:
        tones = ", ".join(f"{{ {t[0]}, {t[1]}, {t[2]} }}" for t in cue["tones"])
        lines.append(f"  {{ (uint8_t)NvaAnimKey::{cue['anim']},"
                     f" {{ {len(cue['tones'])}, {{ {tones} }} }} }}," f"  // {cue['desc']}")
    lines.append("};")
    lines.append("")
    return "\n".join(lines)


def main() -> int:
    ap = argparse.ArgumentParser(description="生成 src/audio/sfx_table.inc")
    ap.add_argument("--check", action="store_true", help="只校验不写盘")
    args = ap.parse_args()
    text = emit()
    if args.check:
        if not os.path.exists(OUT):
            print(f"FAIL: {os.path.relpath(OUT, ROOT)} 不存在，先跑 gen_sfx_cues.py")
            return 1
        with open(OUT, encoding="utf-8") as f:
            if f.read() != text:
                print(f"FAIL: {os.path.relpath(OUT, ROOT)} 与 sfx_table.json 不同步")
                return 1
        print(f"OK: {os.path.relpath(OUT, ROOT)} 与 JSON 同步")
        return 0
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, "w", encoding="utf-8") as f:
        f.write(text)
    n_cues = sum(len(t["cues"]) for t in json.load(open(TABLE, encoding="utf-8"))["pets"].values())
    print(f"已生成 {os.path.relpath(OUT, ROOT)}（{n_cues} 条 cue）")
    return 0


if __name__ == "__main__":
    sys.exit(main())
