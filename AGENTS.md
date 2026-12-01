# AGENTS.md — AI 与新接手者的入口

Nova Buddy = ESP32-S3（368×448 AMOLED）桌面副屏 + DSH 宿主插件。设备管显示与交互，Mac 管会话、凭据与出网，两者只通过 MQTT 通信。

本文件只管三件事：**指路、给命令、列红线**。技术细节不在这里展开——那会变成第二份需要同步的文档。

## 先读哪份

| 文档 | 什么时候读 | 里面有什么 |
|---|---|---|
| [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) | **改代码前必读**；按顶部索引跳读，别整份啃 | 代码地图、MQTT 契约、任务与资源归属、页面/电源状态机、不变量与坑（§6）、影响地图（§7）、耦合速查（§8）、验收口径（§9） |
| [`HANDOFF.md`](HANDOFF.md) | 接着上一轮活干 | 当前版本与环境、本轮做了什么、已知未修、最新实测数字、27 条串口命令 |
| [`docs/VOICE-AUDIO.md`](docs/VOICE-AUDIO.md) | 换 / 加机内语音条 | 本地 TTS 生成、参考音切换、响度、打包烧录 |
| [`docs/design/`](docs/design/) · [`docs/previews/`](docs/previews/) | 看设计稿 / 真机截图 | HTML 原型与各页截图（只读真值，别改） |
| [`docs/archive/`](docs/archive/) | **只在追历史来历时** | 已完工的任务书与旧交接：行号、数字、架构描述都停在当年那个提交，别当规范读 |

## 常用命令

| 目的 | 命令 |
|---|---|
| 全量回归（改代码必跑） | `bash tools/check_all.sh` |
| 全页渲染 PNG | `bash tools/sim/run.sh` → `tools/sim/out/` |
| 像素基线比对 | `bash tools/sim/check.sh`（100 项；有意改画面才 `--update`） |
| 编译 / 烧录 | `bash tools/pio.sh run -e waveshare-esp32s3-touch-amoled-1-8`（加 `-t upload` 烧录） |
| LittleFS 资源打包 | `bash tools/prep_data.sh` |
| Clawd 上 TF 卡 | `python3 tools/stage_tf_pet.py` → 串口 `{"cmd":"pet","pet":"clawd"}` |
| 机内语音条 | `node tools/assets/gen_voice.mjs` → `bash tools/prep_data.sh`；核对 `node tools/assets/nvad_decode.mjs <x.adp> <x.wav>` |
| 宿主插件测试 | `cd host-plugin && npm test` |
| 真机指标 | 串口 `{"cmd":"stat"}`；采样 `node tools/power_probe.mjs --id <ID> --minutes 30` |

> 协议载荷 / 动效探针 / 参考图比对 / 真机截图 / 录音链路的命令在 ARCHITECTURE §9；串口命令全表在 HANDOFF §8。

## 硬红线

完整清单与违反后果见 ARCHITECTURE §6；这里只留最容易踩死的几条。

- **资源排他**：I2C 只 `task_bus`；canvas 只 `task_ui`；MQTT 句柄只 `task_net`；`.nva` 解码缓冲只 `task_decode`。
- **协议**：`err` 只能是字面量 `true`；`approval` / `approval_end` / `choreo` / `tts` / `chat` / `mic_ack` 不 retain；审批同 `id` 幂等。
- **屏参**：`src/` 里不许出现裸 `368` / `448`（`check_all.sh` 会拦），只放 `src/boards/`；页面只认 `UI_W/UI_H/UI_SAFE_*`。
- **分层与体量**：`model/` 禁引 hw/ui/net/app 与 Arduino；`hw/` 禁引 ui/net/app；`ui/` 不直调 hw 写接口；`src/app/` 单文件 ≤500 行。
- **中文字形只有 GB2312 一级常用字**（`tools/fonts/gen_aafonts.py` 的 0xB0–0xD7 区 + `PUNCT_AND_EXTRA`）：屏上文案严禁生僻字与 Emoji，缺字是**静默不画**，不是豆腐块。非用不可的字先加进 `PUNCT_AND_EXTRA` 再重新生成字库。
- **旧主题不删**：OCEAN / TIDE 是回滚路径（2026-11-30 明确否决删除，`97f409f` 已 revert）。新主题就再加一套，别改老主题分支。
- **动作枚举六处同序、只许追加**：`nva.h` / `nva.cpp:ANIM_NAMES` / `proto.cpp:kAnimNames` / `ai.js:VALID_ANIMS` / `themes/home_shared.h:kDemoTags` / `pet_profile.h:AnimIdx`。
- **改 `host-plugin/` 之后必须 ⌘Q 完全退出 DSH 再启动**：ESM 模块缓存不会因为改文件而失效。
- **凭据别进仓库**：key / token / cookie / 账号密码 / 个人联系方式不提交（内网 IP、deviceId、broker 地址不算红线，别为此改默认值）。
- **像素基线是验收口径**：改视觉就同步 `tools/sim/baseline.txt` 并在提交正文说明；没改视觉别动。
- **提交**：`[修复] / [新增] / [重构] / [优化] / [设计] / [文档] / [测试] / [工具]` + 中文短句，正文写「原因 / 影响 / 验证」。

## 目录分工与防膨胀

- `src/hw/`：硬件驱动（屏幕 / 背光 / PMU / 传感器 / 音频 / SD）。
- `src/model/`：纯数据与策略，主机单测零依赖。
- `src/app/`：应用调度（输入路由、UiAction 分发、电源状态机、动作编排、渲染循环、串口调试）；`src/main.cpp` 只留 `setup()`、`loop()` 与 `task_ui` 主循环（现状 669 行，还想继续往 `app/` 拆）。
- `src/ui/`：页面外壳，只读 `NovaState` / `NovaSettings` 并发出 `UiAction`。
- `src/ui/themes/{ocean,tide,claude}/`：主题绘制实现 + `theme_ops.h` 函数表；新增主题＝加一份实现并注册，**别在页面里加 `isClaudeTheme()` 分支**。
- 新增宠物 / 主题 / 设置项一律走结构表注册（`pet::kProfiles`、`ThemeSpec`、`kSettings`），禁止在页面或业务里加 `isClaudeTheme()` / `isTideTheme()` / `petKind ==` 特判。
- 非生成源码（`*_data.cpp` 除外）单文件原则上 ≤ 500 行。
