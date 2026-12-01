# docs/archive — 已归档的任务书与历史交接

> **什么时候来这里**：只有想知道「当时为什么这么定」、追某个决定的来历、或者核对一条已删代码的旧行为时。
> **什么时候别来**：改代码、查契约、查行号、查数字 —— 一律看 [`docs/ARCHITECTURE.md`](../ARCHITECTURE.md) 与 [`HANDOFF.md`](../../HANDOFF.md)。
> 这里全部是一次性文档，停在各自的提交上：**行号会失效、基线数会变、架构描述会过时**，按它改代码必错。

| 文档 | 停在 | 里面有什么 | 现役真源在哪 |
|---|---|---|---|
| [MOTION-CONTEXT.md](MOTION-CONTEXT.md) | `84a2746` | 动效上下文事实摘录（渲染管线、缓动、时间基准、旧行号） | [`src/ui/easing.h`](../../src/ui/easing.h) + ARCHITECTURE §4.3 / §5 |
| [动效细腻化任务书.md](动效细腻化任务书.md) | `84a2746` | T1–T9 逐条验收标准（已全部落地） | 同上；`bash tools/sim/motion_probe.sh` 是可复跑的口径 |
| [pet-expressiveness-plan.md](pet-expressiveness-plan.md) | `5ed1917` | 24 动作扩容的派活单、动作语义与镜像白名单表、四端对齐表 | [`src/model/pet_profile.h`](../../src/model/pet_profile.h) + ARCHITECTURE §4.2 |
| [CLAWD-HANDOFF.md](CLAWD-HANDOFF.md) | `0239e5f` | Clawd 素材盘点、44 套 → 24 槽位映射、TF 容量约束（当时还没接入） | [`src/model/pet_profile.h`](../../src/model/pet_profile.h)；落地提交 `6dac765` |
| [NOVA-BUDDY-PLAN.md](NOVA-BUDDY-PLAN.md) | v0.3 | 需求、方案取舍、协议沿革（8MB Flash / 9 个 `.nva` 时代的规划） | 决策档案，不当规范读 |
| [tide-theme-task-card.md](tide-theme-task-card.md) | 双主题期 | TIDE 潮汐主题的视觉契约与实现任务卡 | `src/ui/themes/tide/` + ARCHITECTURE §4.5 |
| [voice-bridge-implementation-brief.md](voice-bridge-implementation-brief.md) | 重做 `page_chat` 前 | 语音看板的实施规格（六态、录制状态机） | ARCHITECTURE §3.5 |
| [voice-session-bridge-brief.md](voice-session-bridge-brief.md) · [review-1](voice-session-bridge-review-1.md) · [review-2](voice-session-bridge-review-2.md) | 2026-11-24 | 「设备语音接入 DSH 会话」的决策过程与两轮评审 | 结论已落地：`host-plugin/lib/asr.js` + `chat` 链路 |
| [值班簿-落地交接.md](值班簿-落地交接.md) | 值班簿 P5 | 值班簿 v2.1 的落地过程、布局真值与踩坑记录 | `src/ui/themes/claude/` + ARCHITECTURE §4.5 |

## 归档规矩

- 新文档进这里，条件只有一个：**它的任务已经完工，且内容不是长期契约**。长期契约（协议字段、不变量、影响面）一律进 ARCHITECTURE，不许留在这里。
- 迁入时在 H1 下面压一行 `> [已归档]`，写清楚停在哪个提交、现役真源在哪。
- 归档文档不再更新。发现里面写错了也不改——改的应该是现役真源。
