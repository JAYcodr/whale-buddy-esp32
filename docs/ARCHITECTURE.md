# Nova Buddy — 架构参考（唯一技术真源）

> **同步**：2026-12-01 · 分支 `main` · 提交 `eecfdea` · 固件 `0.6.0` · 插件 `0.3.0`
> **读者**：AI 与改动者。只回答三件事：**代码在哪、契约是什么、改一处会碰坏什么**。为什么这么设计在 [docs/archive/](archive/)（历史决策档案）。
> **维护**：契约变了先改 §3 再改代码；新增模块 / 任务 / 主题 / 宠物 / 板型同步 §2 / §4 / §7 / §8；坑进了 §6 就只在这里维护一份（别的文档不再抄第二遍）；图里不许出现代码已删除的名字。
> **怎么读**：别整份啃。按下面这张表挑 1–2 节；改代码的常规路径是 **§6（坑）→ §7（影响面）→ §2.1（模块边界）**。
> **图**：[docs/diagrams/](diagrams/) 是下列 mermaid 的 PNG 导出；两者冲突以本文件为准。
> **入口**：[AGENTS.md](../AGENTS.md)（文档地图、常用命令、提交约定）。

## 目录

| 节 | 内容 | 什么时候看 |
|---|---|---|
| [§0](#0-速览) | 形态 / 板型 / 主题 / 宠物速览、代码地图（§0.1）、配置与凭据（§0.2） | 第一次接手、找不到文件 |
| [§1](#1-分层与数据流) | 宿主 ↔ 设备全景图；跨界只有 MQTT 一条路 | 判断某件事该在 Mac 还是设备上做 |
| [§2](#2-设备端模块任务与同步) | 模块边界（§2.1）、任务划分（§2.2）、跨任务同步（§2.3）、单帧循环（§2.4）、板型抽象（§2.5） | 改固件、加模块、动任务或帧循环 |
| [§3](#3-协议宿主--设备) | 主题总表（§3.1）、载荷契约（§3.2）、状态主链路（§3.3）、审批（§3.4）、语音看板（§3.5）、TTS（§3.6）、抓取支线（§3.7）、宠物剧本（§3.8） | 动任何 MQTT 字段 |
| [§4](#4-页面主题宠物电源) | 页面环（§4.1）、24 动作与调度（§4.2）、电源与帧率（§4.3）、配网（§4.4）、两张注册表（§4.5） | 改 UI、主题、宠物、AOD |
| [§5](#5-渲染管线) | 全屏 / 增量推屏、脏矩形口径、几何约束 | 画面错位、花屏、推屏耗时 |
| [§6](#6-不变量与坑改之前先看这张表) | 按域分组的坑清单（协议 / 渲染 / 电源 / 音频 / 配网 / 宠物 / 宿主 / 设置 / 工程） | 动手前只扫你那一段 |
| [§7](#7-施工影响地图) | 改一处牵连哪几处、必测什么 | 评估回归面 |
| [§8](#8-模块耦合速查) | 谁跟谁怎么连、边界在哪 | 想加跨模块调用 |
| [§9](#9-改完怎么验) | 验收口径：改完跑什么、看什么数 | 提交前 |

---

## 0. 速览

| 项 | 内容 |
|---|---|
| 形态 | 桌面副屏 + 桌面宠物：Mac 侧算事实（凭据、会话、出网），ESP32 侧管感觉（像素、动画、声音） |
| 主设备 | Waveshare ESP32-S3-Touch-AMOLED-1.8：368×448 SH8601 QSPI、FT3168 触摸、AXP2101 电源、PCF85063 RTC、QMI8658 IMU、ES8311 音频、TF 卡 |
| 其他板型 | 1.75c / 2.16(S3) / 2.16(C6)：逻辑画布 **184×224**，放大后落在 466 / 480 圆屏上；无 TF、无扩展 IO（详见 §2.5） |
| 固件 | Arduino / PlatformIO，`env:waveshare-esp32s3-touch-amoled-1-8`（仅这个 env 开 `-O2` 并 `unflags -Os`）；1.8 用 16MB 无 OTA（`no_ota_16mb.csv`，spiffs 12MB） |
| 宿主 | DSH 插件 `host-plugin/`：`dsh-plugin-nova-buddy@0.3.0`，ESM，运行依赖只有 `mqtt` |
| 链路 | WiFi + MQTT（局域网匿名 broker）；主题 `nova/<deviceId>/…`；QoS1；retain 按主题；LWT 发 `hello {online:false}` |
| 七页 | HOME 宠物 / QUOTA 额度 / RANK 榜单 / DETAIL 心跳 / SETTINGS 设置 / TOKENS 鲸鱼 / CHAT 语音看板 |
| 三主题 | `OCEAN` 深海原版（回滚用）/ `TIDE` 深蓝潮汐 / `CLAUDE` 值班簿（默认，另有浅色 `claudeLight`） |
| 双宠物 | `nova`（24 个 `.nva`，LittleFS 内置）/ `clawd`（24 个 `.nva`，TF 卡外挂；缺卡时回落 nova） |
| 结构约束 | `main.cpp` 只做装配与 `task_ui` 主循环；业务在 `src/app/`；页面外壳在 `src/ui/page_*.cpp`；主题实现在 `src/ui/themes/`；纯策略在 `src/model/` |

### 0.1 代码地图（宿主 / 工具；固件模块见 §2.1）

| 路径 | 职责 | 改动注意 |
|---|---|---|
| `host-plugin/index.js` | cordis 入口：inject `tokenMeter` / `sessionController` / `sessions`+`sessionTitle`，装配 bridge | 见 §6.7-1 / §6.7-2 |
| `host-plugin/lib/bridge.js` | 会话聚合、state/sessions 节流发布、审批仲裁、chat 投递、定时器、按宠物分支 | 最大模块，改动风险最高 |
| `host-plugin/lib/fetchers.js` | 余额 / OpenCode / OpenDesign / ModelDial 抓取与磁盘缓存 | 失败域独立 |
| `host-plugin/lib/tokens.js` | 会话日志 → 按日 token 聚合 | 见 §6.1-9 |
| `host-plugin/lib/ai.js` · `adpcm.js` | LLM 剧本 / 摘要 / 回复 / TTS，WAV → NVAD ADPCM；`petBounds` 与固件宠物档案对齐 | 主备两路、15–25s 超时 |
| `host-plugin/lib/asr.js` | mic 分片重组 + MiMo ASR | 60s 过期淘汰 |
| `host-plugin/lib/power.js` | 电源事件日志、续航/充电估算 | 只写 `~/.dsh/nova-buddy/` |
| `host-plugin/bin/nova-buddy.js` | CLI：`auth opendesign`、`test-push`、`test-choreo`、`test-tts`、`tokens`、`power` | — |
| `host-plugin/test/` | `node --test`：approval / bridge / chat / choreo / fetchers / power / tokens | 改载荷或审批先跑 |
| `tools/sim/` | Mac 模拟器：复用 `ui/` + `anim/` + `model/` 源码（不编 `app/`、`net/`、`hw/`），`-DNOVA_HOST_SIM`，输出 PNG + `manifest.txt` | 基线 100 项，见 §9 |
| `tools/sim/motion_probe.*` | 动效时间轴探针（不截图，按帧采样缓动曲线） | 计入门禁 |
| `tools/check_all.sh` | 总回归：14 个 run_step + 4 个门禁，见 §9 | 改代码必跑 |
| `tools/` 其他 | `power_probe.mjs`、`asr_probe.mjs`、`rec_receiver.mjs`、`trace_probe.py`、`perf_probe.py`、`usb_shot.py`、`verify_state_payload.mjs`、`pio.sh`、`stage_tf_pet.py` | 见 §9 |
| `tools/assets/` | `gen_voice.mjs`（机内语音条）、`gen_sfx_cues.py`（音效表）、`convert_pet.py` / `convert_clawd.py`（精灵表 → NVA2）、`audio_preview.py`（本地试听） | 生成物别手改 |
| `assets/pets/nova/` → `data/pets/nova/` | 24 个 `.nva`（10.4MB）；`tools/prep_data.sh` 打成 LittleFS 镜像 | 改动画名要同步 `nva.h` 枚举与六处同序表（§4.2） |
| `assets/pets/clawd/` | 24 个 `.nva`（240KB）+ 预览图；不进 LittleFS，由 `tools/stage_tf_pet.py` 串口写进 TF 卡 `/sdcard/pets/clawd/` | 只在 1.8 板有效（唯一有 SD_MMC 的板） |
| `assets/audio/` → `data/audio/` | 17 条 `.adp` 语音（392KB）：boot / run / tap0-2 + 12 条点击·唤醒变体 | 响度锁 RMS≈-20dB、峰值≤-7dB；改文本同步 `pet_profile.h` 台词表 |
| `deploy/mosquitto/` | broker 的 docker-compose 与配置 | — |
| `attic/` | 硬件点屏验证页，不参与编译 | — |

### 0.2 配置与凭据

| 项 | 位置 | 说明 |
|---|---|---|
| broker | 插件配置 `brokerUrl` → 环境 `NOVA_MQTT_URL` → 默认 `mqtt://192.168.31.15:1883` | 设备侧另存 NVS（不在设置表里）：`brokerHost/brokerPort`，配网页写 |
| 插件配置 | profile 插件条目：`deviceApproval`、`fallbackMs`、`ttsVoice`、`ttsStyle`、`quietHours`、`choreoIntervalMs`、`tokens`、`powerLog` | `index.js` 原样传给 bridge |
| LLM / TTS | `~/.dsh/nova-buddy/config.json`：`llm.primary/fallback{name,url,apiKey,model,maxTokens,reasoningEffort}`、`tts{url,apiKey,model,voice,voiceRef,style,quietHours}` | 剧本、摘要、回复、TTS 共用 |
| ASR key | 环境 `XIAOMI_API_KEY` → `~/.dsh/.credentials.yaml` 同名 → `config.tts.apiKey` | `asr.js:loadMiMoApiKey` |
| 抓取凭据 | DeepSeek key：环境 `DEEPSEEK_API_KEY` → `~/.dsh/nova-buddy/deepseek.key` → `~/.dsh/.credentials.yaml`；OpenCode 读 `~/.local/share/opencode/auth.json`；OpenDesign cookie 存 `~/.dsh/nova-buddy/opendesign.cookie`（600） | 401/403 → 该卡 `kind:'na'`，其余照常 |
| 宿主缓存 | `~/.dsh/nova-buddy/`：`cache.json`、`tokens-cache.json`、`power-events.jsonl`、`power-summary.json`、`deepseek.key` | 缓存可删自动重建；key 文件别删 |
| 设备设置 | NVS，**16 项**键表 `src/model/settings.h:kSettings`：`home/pwr/snd/brt/tts/quiet/choreo/sleep_s/chg_lim/chg_spd/aod/aod_night/mic_gain/theme/cl_light/pet` | 键名逐字固定；`toHost` 的 5 项（`snd/tts/quiet/choreo/pet`）同时是 `prefs` 的 JSON 键 |
| 编译开关 | 板型宏（`BOARD_WAVESHARE_…`，见 §2.5）、1.8 的 `-O2`/`-fno-math-errno`/`ESP32QSPI_MAX_PIXELS_AT_ONCE=8192`、可选 `NOVA_SLIDE_EASE_QUART` | 去掉 `-fno-math-errno` 鲸群每像素走 libm，+30ms/帧 |

---

## 1. 分层与数据流

```mermaid
%%{init: {'theme': 'base', 'themeVariables': {'fontFamily': 'Menlo, monospace', 'fontSize': '12px'}}}%%
graph TD
    subgraph MAC["宿主 Mac · DSH 运行期"]
        EVT(["session/event<br/>session/disposed<br/>approval/request"])
        SESS["sessionController<br/>sessions · sessionTitle"]
        subgraph PLUG["host-plugin · dsh-plugin-nova-buddy 0.3.0"]
            BR["bridge.js<br/>会话聚合 · 审批仲裁<br/>chat 投递 · 定时发布"]
            FET["fetchers.js<br/>余额 / OpenCode / OpenDesign / ModelDial"]
            TOK["tokens.js<br/>会话日志 → 日 token"]
            AI["ai.js + adpcm.js<br/>剧本 · 摘要 · 回复 · TTS"]
            ASR["asr.js<br/>mic 分片重组 · MiMo ASR"]
            PWR["power.js<br/>电源事件日志 · 续航估算"]
        end
        FS[("~/.dsh/nova-buddy/<br/>cache · tokens-cache<br/>cookie · power-*")]
    end

    subgraph LAN["局域网"]
        BRK[("Mosquitto<br/>:1883 · QoS1<br/>retain · LWT")]
    end

    subgraph DEV["ESP32-S3 · 逻辑画布 368×448"]
        NET["task_net<br/>WiFiManager · MQTT · tx 队列"]
        PROTO["net/proto.cpp<br/>JSON → NovaState"]
        STATE[("NovaState<br/>互斥锁")]
        APP["task_ui · app/<br/>input_router · action_dispatch<br/>power_fsm · choreo_runner<br/>render_loop · serial_cmd"]
        TH["ui/themes/{ocean,tide,claude}<br/>ThemeOps 函数表"]
        DEC["task_decode<br/>.nva 解码"]
        AUD["audio<br/>提示音 · ADPCM · 录音"]
        BUS["task_bus<br/>唯一 I2C"]
        HW["hw/*<br/>SH8601 · FT3168 · AXP2101<br/>QMI8658 · ES8311 · SD"]
        ASSET[("LittleFS /sdcard<br/>/pets/&lt;id&gt; · /audio")]
    end

    EVT --> BR
    BR --> SESS
    BR --> FET
    BR --> TOK
    BR --> AI
    BR --> ASR
    BR --> PWR
    FET --> FS
    TOK --> FS
    PWR --> FS
    BR -->|"下行 12 topic"| BRK
    BRK -->|"hello · up · mic/*"| BR
    BRK -->|TCP| NET
    NET --> PROTO
    PROTO --> STATE
    STATE --> APP
    STATE --> TH
    ASSET --> DEC
    APP -->|"nav.draw → 选 ThemeOps"| TH
    APP -->|"nvaSetState / 通知"| DEC
    DEC -->|"front 帧"| TH
    BUS -->|"BusSnapshot · InputEvent×32"| APP
    AUD -->|"录音快照 PCM"| APP
    APP -->|"netStartMicUpload"| NET
    APP -->|"sfxPlay / hwTone / hwPlayAdpcm"| AUD
    APP -->|"hwDisplayPush*"| HW
    BUS --> HW
    AUD --> HW
    NET -->|"netPublish* 走 tx 队列"| BRK

    classDef expr fill:#e3f2fd,stroke:#1565c0,stroke-width:1.5px,color:#1d1d1f
    classDef core fill:#fce4ec,stroke:#c2185b,stroke-width:1.5px,color:#1d1d1f
    classDef infra fill:#e8f5e9,stroke:#388e3c,stroke-width:1.5px,color:#1d1d1f
    classDef store fill:#fff3e0,stroke:#f57c00,stroke-width:1.5px,color:#1d1d1f
    class BR,FET,TOK,AI,ASR,PWR,NET,PROTO,APP,TH core
    class EVT,SESS,BUS expr
    class BRK,FS,STATE,HW,ASSET store
    class AUD,DEC infra
```

**图注**：跨界只有 MQTT 一条路。设备不碰密钥与公网，Mac 不碰像素；`proto.cpp` 是下行数据变状态的唯一落点。设备内部的「逻辑」只在 `app/` 与 `model/` 里，「长相」只在 `ui/themes/` 里；两者通过 `NovaState` 与页面外壳交换。

---

## 2. 设备端：模块、任务与同步

### 2.1 模块与依赖

| 模块 | 职责 | 直接依赖 | 边界 |
|---|---|---|---|
| `main.cpp` | `setup()` 装配（hwInit → settings → theme → nva 根目录 → task_bus → task_net → 开机音 → task_ui）与 `task_ui` 主循环 | 全部 | 只有它能碰 canvas；`loop()` 已空转 |
| `app/input_router.*` | 触摸拖拽/点按、Key1 长短按、串口注入手势 → `UiAction` | nav · pages · bus · gesture_injector · action_dispatch | 不画屏 |
| `app/action_dispatch.*` | `UiAction` → 具体动作（切页/主题/宠物/设置/审批/chat/码头） | nav · pages · settings · nva · sfx · net · power_fsm | `UiAction` 的 `switch` 必须补全 |
| `app/power_fsm.*` | AOD 进出与渐变、退场机、翻扣暗屏、电池熄屏、背光缓存 | aod_policy · settings · state · hw | 只发 `needFull`，不直接推屏 |
| `app/choreo_runner.*` | 宠物动作调度：点击/一次性/工具感知/走动/退场/剧本/巡游池，喂 `anim_arbiter` | anim_arbiter · pages · pet_profile · nva · sfx | 不碰协议 |
| `app/render_loop.*` | 帧率决策、全屏/增量推屏、按下高亮、帧率与忙时统计、Flight 采样 | frame_policy · nav · pages · display · nva | 唯一调 `hwDisplayPush*` 的地方 |
| `app/serial_cmd.*` | 串口 JSON 命令、USB 截图、Flight 导出、手势注入入口 | state · settings · net · hw · pages | 调试面，不进业务分支 |
| `app/pet_runtime.h` | 宠物资产根目录解析（TF → LittleFS → 回落 nova）与当前宠物反查 | pet_profile · nva | 纯头文件 |
| `ui/nav.*` | 页面环、滑动、`uiPageOps` 生命周期驱动 | pages · state · transition | 页面只画不改状态 |
| `ui/page_*.cpp` | 页面外壳：共享几何/状态、点按命中、脏矩形口径、ThemeOps 分派 | theme · themes · icons · nva · state · settings · easing | 点按返回 `UiAction`，逻辑回 `app/` |
| `ui/themes/{ocean,tide,claude}/page_*.cpp` | 每套主题的具体绘制 | theme · claude_layout/palette · shared 头 | 只吃 `NovaState` / `NovaSettings` |
| `ui/themes/*_shared.h` | 同页三套主题共用的常量与绘制原子（home/tokens/chat/settings） | theme | 无状态 |
| `ui/themes/theme_ops.h` | `HomeOps/TokensOps/ChatOps/RankOps/SettingsOps` 函数表 + 按主题分派 | pages · theme | 加主题＝加一份实现并注册 |
| `ui/theme.cpp` · `theme.h` | 色板、`ThemeSpec` 三套描述符、组件、4-bpp 字体访问器 | — | 字体 6.7MB，不进逻辑 |
| `ui/claude_layout.h` · `claude_palette.h` · `tide_palette.h` | 值班簿/潮汐的布局真值与语义色板（888 空间混色后只 `to565` 一次） | — | 不含裸 368 |
| `ui/transition.cpp` | 180ms 双缓存滑屏合成 + POP_IN/OUT 弹窗转场 | display · canvas · easing | 只在切页/审批时 |
| `anim/nva.cpp` | `.nva`（NVA2）解析、zlib、XOR 帧差、双缓冲、`task_decode`；24 动作，常驻 IDLE/SUCCESS/ERROR 3 槽，其余走共享流式槽 | theme | 解码只写后缓冲；单帧 `w*h ≤ 220×224` |
| `audio/sfx.cpp` | 音效合成（Clawd 专属音效）、语音条播放、静音闸 | sfx_table.inc · hw/audio | 表由工具生成 |
| `hw/bus.cpp` | I2C 唯一主：触摸 / 电量 / RTC / IMU / 扩展 IO / 麦克风增益 | power · rtc · imu · input · expander · audio | 任何 I2C 都走它 |
| `hw/display.cpp` · `display_geom.h` | QSPI 推送、板型缩放/letterbox、推屏几何规划（纯算术） | expander · power · pins | 约束见 §5 |
| `hw/audio.cpp` | ES8311 播放与录音、I2S、功放建立延时 | pins · ES8311 | 增益写寄存器只走 bus |
| `hw/power.cpp` | AXP2101、充电策略与电源事件 | battery_model | 无 UI 依赖 |
| `hw/sdcard.cpp` | TF 卡挂载/自检/格式化/串口分片写入 | — | 仅 `BOARD_HAS_SDMMC` 板编译出实体 |
| `hw/input.cpp` · `rtc.cpp` · `imu.cpp` · `expander.cpp` | 触摸+按键、RTC、翻面检测、XCA9554 | bus | 都被 `task_bus` 周期驱动 |
| `hw/border.cpp` | 2.16 屏边告警灯（预留，当前无调用点） | display | — |
| `net/net.cpp` | WiFiManager、MQTT 任务、发送队列、mic 上传、PS/发射功率 | proto · settings · state | 不写业务字段，只写连接态 |
| `net/proto.cpp` | JSON 编解码、`apply*`、`protoBuild*` | state · settings · rtc · audio · bus · battery_model · aod_policy | 下行唯一落点，持锁写 |
| `model/state.cpp` | 全局态 + 互斥锁 + 整份拷贝 | — | 见 §6.9-1 |
| `model/settings.cpp` · `settings.h` | NVS 表驱动读写、迁移、`prefs` | log | 键名不可改 |
| `model/settings_menu.h` | 设置页行表（分组/选项/滑块/开关/动作） | settings | 加设置项＝加行 + `kSettings` 一条 |
| `model/pet_profile.h` | 宠物档案：尺寸/镜像白名单/台词/资产路径 | 无 Arduino 依赖 | **加宠物只改 `kProfiles[]` 一行** |
| `model/anim_arbiter.h` | 宠物 10 级动作优先级仲裁（纯函数） | nva.h | 主机单测直接编译 |
| `model/frame_policy.h` | 帧率 / DFS / 局部重绘互斥（纯函数） | — | 固化了 §5、§6 的硬不变量 |
| `model/aod_policy.h` | AOD 进出条件、亮度封顶、防烧屏漂移、退场机（纯逻辑） | — | 主机单测直接编译 |
| `model/battery_model.h` | 电量/充电估算与策略 | 无 Arduino 依赖 | 主机单测直接编译 |
| `model/flight_recorder.h` | 定长环形帧记录（诊断用，串口导出） | — | 默认关闭，零开销 |
| `model/gesture_injector.h` | 串口 swipe/hold → `InputEvent` 序列 | — | 只在调试时激活 |
| `audio/sfx_table.inc` | 音效参数表 | 由 `tools/assets/gen_sfx_cues.py` 生成 | 真源是 `tools/assets/sfx_table.json` |

### 2.2 任务划分

| 任务 | 核 | 优先 | 栈 | 触发 | 独占资源 | 职责 |
|---|---|---|---|---|---|---|
| `task_ui` | 1 | 5 | 10240 | 按 `frame_policy` 算出的 deadline（不再是固定 16.6ms） | **canvas / framebuffer** | 串口命令、输入路由、动作分发、AOD/退场、七页绘制与推屏、动画状态机、DFS、帧率统计 |
| `task_bus` | 0 | 6 | 4096 | 20ms（4ms×5 切片，触摸 IRQ 可打断） | **I2C** | 触摸/按键/PEK、电池（每 50 tick）、RTC（每 10 tick）、IMU 翻面；写 `BusSnapshot`、投 `InputEvent` |
| `task_net` | 0 | 4 | 12288 | 25ms 轮询（配网 10ms） | **WiFi / MQTT 句柄** | 配网 portal、MQTT 连接与退避（2→30s 封顶）、订阅 12 topic、收包→`protoApplyMessage`、排空发送队列（深 8）、默认 30s 上报 stat、PS 档位与发射功率、mic 分片上传 |
| `task_decode` | 1 | 3 | 8192 | `ulTaskNotifyTake` | **.nva 解码缓冲** | zlib 解压 + XOR 帧差 → 后缓冲，成功后切 front 指针 |
| `audio` | 无亲和 | 5 | 6144 | 队列（深 16） | **I2S / ES8311** | 提示音、ADPCM 播放、录音；`voiceGen` 代际号丢弃过期请求 |
| `sd_fmt` | — | 2 | 6144 | 一次性 | TF 卡 | 仅在格式化时创建，避免擦除 5–15s 拖死看门狗 |
| `loop()` | — | — | — | — | — | `vTaskDelay(portMAX_DELAY)`，主循环已全部搬进任务 |

### 2.3 跨任务同步（三选一，别混用）

| 机制 | 用于 | 规则 |
|---|---|---|
| 互斥锁 `novaStateWithLock` | `NovaState`（3KB+ 大结构） | 读写都整份拷贝；持锁期间不做 I2C / 推送 / 等队列 |
| `portMUX` 临界区 | `BusSnapshot`（POD） | 只拷 POD，极短，不放业务分支 |
| FreeRTOS 队列 / 通知 | `InputEvent`×32、音频队列×16、发送队列×8、解码通知 | 满了就丢并计数（`netPublishQueueDropCount` / `hwAudioQueueDropCount` / `hwBusInputDropCount`），不回压 UI |

`task_ui` 与 `task_decode` 同在 Core 1 是有意的：解码优先级低，取不到新帧就重播上一帧，**解压不许阻塞渲染**。

### 2.4 `task_ui` 单帧

```mermaid
flowchart TD
    A["for(;;) · esp_task_wdt_reset"] --> B["app::pollSerialCommands<br/>shot/stat/page/tap/demo/theme/pet<br/>sd*/trace/swipe/hold/trans/aod*<br/>rec/get/set"]
    B --> C["hwBusSnapshot + netSetPowerState<br/>burnStep = (now/30s)%25"]
    C --> D["回写硬件字段进 NovaState<br/>fps/pushUs/heap/psram/电量/时间/cpu/烧屏<br/>审批 TTL 到期 → approvalActive=false"]
    D --> E["novaStateRead 整份拷贝 → st"]
    E --> F["录音快照：实时电平 / clipReady<br/>→ netStartMicUpload"]
    F --> G["app::PowerFsm::stepAod<br/>退场机 DRAINING→YAWN→AOD / 翻扣 / 电池熄屏"]
    G --> H["观测字段回写 + hwPowerSetAodActive<br/>电源事件排空（100ms 节流）"]
    H --> I["frame_policy::decideCpuMhz<br/>240 / 160 / 80"]
    I --> J["审批到达/收起 → playTransition(POP_IN/OUT)"]
    J --> K["netSetPowerSave<br/>审批/配网/录音/交互 5s 内 NONE"]
    K --> L["app::InputRouter::poll<br/>触摸/按键/注入手势 → UiAction"]
    L --> M["app::handleAction<br/>切页/主题/宠物/设置/审批/chat/码头"]
    M --> N["PowerFsm::stepBacklightAndSleep<br/>背光渐变 / 翻扣 / 电池熄屏"]
    N --> O["run→0 判定 → oneShot SUCCESS / ERROR"]
    O --> P["变化检测置 needFull<br/>各 gen / 时间 / 电量 / RSSI / stale<br/>审批呼吸 / dock 浮层 / 决策回执过期"]
    P --> Q["pageSettingsTick / pageQuotaTick<br/>返回脏列表 / 脏页标志"]
    Q --> R["app::ChoreoRunner::step<br/>anim_arbiter 10 级仲裁 → nvaSetState"]
    R --> S["pageRankTick / pageChatTick<br/>fling 与秒表驱动"]
    S --> T["rl.tickPress + 汇总 interactive"]
    T --> U["app::RenderLoop::stepAndYield<br/>frame_policy 选 fps → 全屏或增量推屏"]
    U --> A
```

**图注**：单帧里只有两处会「画」——`nav.draw`（全屏）和 `stepAndYield` 里的增量分支。任何新增的「到点自动重绘」都要落到 `needFull` / `needXxxList` 这两个闸上，否则页面不会自己刷新。

### 2.5 板型抽象

`src/boards/*.h` 是唯一允许写屏幕尺寸与引脚的地方（`check_all.sh` 拦裸 `368`）。

| env | 物理屏 | 逻辑画布 | 放大方式 | 有 TF | 备注 |
|---|---|---|---|---|---|
| `…amoled-1-8`（**主目标**） | 368×448 | 368×448 | 1:1 | ✅ | 16MB 分区、8MB PSRAM、XCA9554 |
| `…amoled-1-75c` | 466×466 | 184×224 | letterbox 276×336 居中 | ❌ | 1.5×，无扩展 IO |
| `…amoled-2-16`（S3） | 480×480 | 184×224 | letterbox 368×448 | ❌ | 2× 整数放大，PSRAM 放整帧 |
| `…c6-amoled-2-16` | 480×480 | 184×224 | 流式 2× 推送 | ❌ | 无 PSRAM，靠 `BOARD_DISPLAY_PUSH_STREAMED` |

页面代码只认 `UI_W/UI_H/UI_SAFE_*`（来自 `hw/display.h` → 板头），模拟器固定 368×448。**新页面先在 1.8 上按 368×448 设计，再确认 184×224 下不溢出。**

---

## 3. 协议（宿主 ↔ 设备）

### 3.1 主题总表

前缀 `nova/`，`<id>` = MAC 后 3 字节（例 `D93468`）。下行 12、上行 3 类。

| 主题 | 方向 | QoS | retain | 生产 → 消费 | 触发 |
|---|---|---|---|---|---|
| `state` | ↓ | 1 | ✅ | `buildStatePayload` → `applyState` | 会话事件；同内容 5s 不重发，最短 400ms |
| `sessions` | ↓ | 1 | ✅ | `buildSessionsPayload` → `applySessions` | 同 state，节流同 |
| `quota` | ↓ | 1 | ✅ | `fetchAllQuota` → `applyQuota` | 连接 / 5min / `sync` |
| `rank` | ↓ | 1 | ✅ | `fetchModelDialRank` → `applyRank` | 6h TTL / 强制刷新 |
| `tokens` | ↓ | 1 | ✅ | `tokenCollector` → `applyTokens` | 60s，内容不变不发 |
| `approval` | ↓ | 1 | ❌ | `onApprovalRequest` → `applyApproval` | 事件，**不许 retain** |
| `approval_end` | ↓ | 1 | ❌ | `settleApproval` → `applyApprovalEnd` | 已裁决 / 超时 |
| `time` | ↓ | 0 | ✅ | `pushTime` → `applyTime` | 30s 心跳 + hello |
| `choreo` | ↓ | 1 | ❌ | `generateChoreography` → `applyChoreo` | 15min + turn-end 120s 冷却；宠物切换会立即重编 |
| `tts` | ↓ | 1 | ❌ | `publishTts` → `applyTtsChunk` | 事件，1800B/片 |
| `chat` | ↓ | 1 | ❌ | `bridge` → `applyChat` | 事件：`asr` / `delivery` / `reply` |
| `mic_ack` | ↓ | 1 | ❌ | `handleMicMessage` → `applyMicAck` | 每次录音 |
| `hello` | ↑ | 1 | ✅(LWT) | 设备 → `handleHello` | 连接时 / 断线 LWT（`{"online":false}`） |
| `up` | ↑ | 1 | ❌ | 设备 → `handleUp` | `decision` `stat` `prefs` `sync` `pwr` `chat_send` `chat_tts` |
| `mic/start` `mic/chunk` `mic/end` | ↑ | 1 | ❌ | 设备 → `handleMicMessage` | 每次录音；片 = 6B 头 + 2048B PCM |

### 3.2 载荷契约

| 主题 | 字段 | 约束 |
|---|---|---|
| `state` | `run` `wait` `sess` | 会话计数；主会话按 `waiting > running > error > idle` 选 |
| | `msg` | ≤112B 单行；**不许含「异常」**（设备拿它兜底判错） |
| | `err` | **只能是字面量 `true`**；`1`、`"true"`、对象都会被 ArduinoJson 的默认值运算符取成 0 |
| | `ctx.pct` | 0..100，`tokenMeter.contextPressure`，只在 turn/end、step/end 采样 |
| | `model` `title` `tool` `errMsg` | ≤32 / ≤40 / ≤24 / ≤136B，主屏码头用 |
| `sessions` | `items[≤4]` | 每项 `{id,name,cwd,st∈{run,wait,err,idle},el,act,note,steps[≤3]{t,s,a}}`；`origin:'subagent'` 与已归档会话不上屏 |
| | `lastSay` `lastAgo` | 上一条播报文本与秒数（语音看板「再说一遍」用） |
| `approval` | `id` `tool` `reason` `ttl` | `reason`≤140；可选 `sess` `note`；`approval_end` 只要 `id` |
| `choreo` | `mood` `steps[≤6]` | 每步 `{x∈[80,288]（Nova）/ [69,299]（Clawd）,speed:walk/run,anim,dur(ms),say}`；宿主收口 `mood≤20`、`say≤18 字`、`dur 10–24s`（设备兜底 1.5–30s）；`anim` 只认 24 枚举（§4.2），未知回落 `0=idle` |
| `tts` | `id` `seq` `tot` `b64` | 1800B ADPCM/片；设备上限 `98304B`，超了整条静默丢 |
| `chat` | `asr` | `{t,id,ok,text/err,ms}` → 草稿卡 |
| | `delivery` | `{t,id,kind:sent/run/reply/fail/mute,pos,secs/ago,target,name,text}` |
| | `reply` | `{t,id,ok,text/err}` → 收尾卡 |
| `mic_ack` | `id` `ok` `missing` `file` `err` | `missing`=缺片数；`ok=false` 直接进 ERR |
| `up` | `hello` | `{online,hello{id,fw,w,h,fps,ip,pwr,aod,onSrc,offSrc},prefs{snd,tts,quiet,choreo,pet}}` |
| | `stat` | `{fps,drop,heap,psram,mhz,rssi,mv,pct,chg,stage,tmp,drawFps,pushUs,idle,draws,pwr,brt,lcd,aod,tx,cpu{ui,dec}}` |
| | `pwr` | `{seq,why,pct,raw,gauge,st,mv,cmv,rmv,vb,vs,ma,tmp,usb,chg,mohm,…}`；`why`∈boot/usb_in/usb_out/stage/probe/therm/low_bat |
| | `decision` `chat_send` `chat_tts` | `{id,accept}` / `{id,toPc}`；`{id,text,target,mode:queue/steer}`；`{text}` |

> 设备上行 JSON 装 `NetTxMsg.payload[448]`（在 `net.cpp` 内），所以单条聊天正文上限 `NOVA_CHAT_TEXT_MAX=300B`（≈100 汉字），超限**整条拒绝**、不截断。下行无此限制（MQTT 读缓冲 4096，TTS 片靠它才收得下）。

### 3.3 状态主链路

```mermaid
sequenceDiagram
    autonumber
    participant DSH as DSH 运行期
    participant BR as bridge.js
    participant BRK as Mosquitto
    participant NET as task_net
    participant ST as NovaState
    participant APP as task_ui
    participant TH as ThemeOps

    DSH->>BR: session/event {turn/start, tool/call, turn/end…}
    BR->>BR: sessions.set(sid,{running,waiting,lastTool,msg,ctxPct…})
    BR->>BR: buildStatePayload（waiting>running>error 选主会话）
    Note over BR: 同内容 5s 内不重发；距上次 <400ms 则挂 400ms 定时器
    BR->>BRK: publish state（QoS1，retain）
    BRK->>NET: TCP 推送
    NET->>NET: onMqttMessage 校验前缀，取 suffix
    NET->>ST: protoApplyMessage → applyState（持锁写，stateGen++）
    ST-->>APP: 下一轮 novaStateRead 看到 stateGen 变化
    APP->>APP: needFull=true
    APP->>TH: nav.draw → 按 activeTheme() 取 ThemeOps
    TH-->>APP: 画进 canvas
    APP->>APP: hwDisplayPush 全屏
```

### 3.4 审批闭环

```mermaid
sequenceDiagram
    autonumber
    participant DSH as DSH approval/request
    participant BR as bridge.js
    participant BRK as Mosquitto
    participant DEV as 设备
    participant U as 手指

    DSH->>BR: approval/request（waterfall，prepend）
    BR->>BR: 判 deviceApproval 与 onlineIds
    alt 无在线设备 / deviceApproval=off
        BR->>DSH: next() 交回本机对话框
    else 有设备
        BR->>BRK: publish approval（不 retain）+ TTS「X 需要确认」
        BR->>BR: pendingApprovals[id] + fallbackMs 定时器（默认 20000）
        BRK->>DEV: applyApproval → apGen++ / apTtlMs
        DEV->>DEV: 亮屏 + POP_IN 弹窗 + 倒计时环
        U->>DEV: 批准 / 拒绝 / 转电脑
        DEV->>BRK: up {evt:decision,id,accept|toPc}
        BRK->>BR: handleUp → settleApproval
        BR-->>DSH: allowed-once / rejected，或 next()
        DEV->>DEV: 关弹窗，播 success/error/thinking，主屏会话行落回执
    end
    Note over BR,DEV: 超时 → settleApproval(timeout) → 发 approval_end → 返回 rejected<br/>浏览器先答 → 发 approval_end；mirror 模式与设备 Promise.race
```

| 项 | 行为 |
|---|---|
| 模式 | `mirror`（默认，谁先答听谁的）/ `prefer`（只等设备）/ `off`（不接管） |
| 超时 | 两种模式都返回 `rejected`，**不再回退本机对话框** |
| 转电脑 | 只有设备点「转电脑」（`toPc`）才 `next()` |
| 重投 | 同 `id` 幂等：不重置 `apArrivedMs`、不 `apGen++` |
| 落回执 | 值班簿主题在主屏会话行显示审批结论（`pageHomeSetDecision`），到点自清 |

### 3.5 语音看板（按住说话 → 会话 → 回执）

```mermaid
sequenceDiagram
    autonumber
    participant U as 手指
    participant DEV as page_chat
    participant NET as task_net
    participant BRK as Mosquitto
    participant BR as bridge.js
    participant ASR as asr.js → MiMo
    participant SC as sessionController
    participant AI as ai.js

    U->>DEV: 按住「按住说话」→ hwAudioRecStart(gainDb)
    U->>DEV: 松手（上滑=作废）→ hwAudioRecStop
    DEV->>DEV: clipReady → recState=2(UPLOADING)
    DEV->>NET: netStartMicUpload(pcm,samples,clipId,…)
    NET->>BRK: mic/start{id,sr,ch,bits,bytes,chunks,gain,durMs,peakDb,rmsDb,clip}
    NET->>BRK: mic/chunk ×N（6B 头 + 2048B PCM）
    NET->>BRK: mic/end{id,chunks,bytes}
    BRK->>BR: handleMicMessage → micReassembler（按 deviceId:clipId，60s 过期）
    BR->>BRK: mic_ack{ok:true,file:'mimo_asr',missing:0}
    BR->>ASR: buildWavBuffer → transcribeMiMoWav（15s 超时）
    BR->>BRK: chat{t:asr,id,ok,text,ms}
    BRK->>DEV: applyChat → chatDraftActive，锁推荐会话
    U->>DEV: 确认 / 改会话 → 发送
    DEV->>BRK: up{evt:chat_send,id,text,target,mode}
    BRK->>BR: handleChatSend
    BR->>SC: list() 校验目标 → prompt({requestId,sessionId,mode}) + follow()
    BR->>BRK: chat{t:delivery,kind:sent}
    SC-->>BR: user/message(rpcId 匹配) → chat{t:delivery,kind:run}
    SC-->>BR: turn/end → AI.summarizeSessionReply（≤40 显示宽）
    BR->>BRK: chat{t:delivery,kind:reply,text} + tts(force)
```

设备录音状态：`0 IDLE → 1 RECORDING → 2 UPLOADING → 3 SENT_WAIT_ACK → 4 SAVED`，异常 `5 ERR`；`3` 超 10s 无回执 → `5`（"回执超时"），`4` 超 **20s** 无识别结果 → `5`（"识别超时"，覆盖宿主 15s ASR 超时）。

**投递规则**：目标 `waiting`（等审批）拒收回 `fail`；失效会话回 `fail`「请重选」；`queue` 排队、`steer` 打断；宿主 `pendingChatQueue` 上限 8 条、15s 过期。草稿必须锁真实会话（目标失效/等待审批时自动预选推荐会话）。草稿正文超 300B 时上屏标记 `chatDraftTruncated` 并拒绝发送，不静默截断。

### 3.6 TTS 链路

```mermaid
flowchart LR
    A["文本<br/>clipForTts ≤40 显示宽"] --> B["MiMo TTS<br/>mimo-v2.5-tts / voiceclone"]
    B --> C["WAV → NVAD 4bit ADPCM<br/>16kHz ≈ 8000 B/s"]
    C --> D["base64 分片 1800B<br/>seq / tot"]
    D -->|"nova/id/tts 不 retain"| E["applyTtsChunk<br/>PSRAM 累积，上限 98304 B"]
    E --> F{"攒满 tot?"}
    F -->|是| G["hwPlayAdpcmOwned"]
    G --> H["audio 队列<br/>voiceGen 代际校验"]
    H --> I["I2S → ES8311"]
    F -->|"超限 / 错序 / 过期"| J["free + 静默丢弃"]
```

**两个上限**：① 单条 98304B ≈ 12s ≈ 43–55 汉字，超了整条丢弃**且无提示** → 所有 TTS 文本先 `clipForTts(≤40 显示宽)`；② `force:true` 跳过 4s 节流，必须配 `ttsDedupHit` 30s 去重。设备侧另有三道闸：`ttsEnabled`、`soundPct>0`、夜间静音（23–08）。播报文案按宠物分支（Clawd 不说「主人」，走硬核工程口味）。

### 3.7 三条出网抓取支线

| 支线 | 触发 | 数据源 | 缓存 / 失败域 |
|---|---|---|---|
| 额度 `quota` | 连接、5min、`sync` | DeepSeek 余额（Bearer key，走 DSH credentialsService）、OpenCode `auth.json`、OpenDesign cookie×2 | `cache.json`；单源 401/403 → 该卡 `na`+`reauth`；超时用缓存 + `ageSec`；无 cookie → `no-session` |
| 榜单 `rank` | 6h TTL、强制刷新 | `modeldial.com/api/v1/radar/latest.json`，失败回退 HTML 解析 | `cache.json`，6h TTL |
| Token `tokens` | 60s | `$DSH_HOME/sessions/**/session*.jsonl.zstd` | `tokens-cache.json`；按 `mtimeMs+size` 增量，首扫全量 |

**token 页不走 `ctx.sessions`**：`list()` 只列当前进程 live session，拿不到历史。DSH 会话文件是逐条 append 的多帧 zstd 流，必须按 magic `28 B5 2F FD` 切帧逐帧解；口径与 tokenMeter 对齐（同 `(turn,step)` 后到替换，按事件 `time` 归日）。

### 3.8 宠物剧本

```mermaid
sequenceDiagram
    autonumber
    participant TM as choreoTimer 15min
    participant BR as bridge.js
    participant AI as ai.js
    participant LLM as 主/备 LLM
    participant DEV as page_home
    participant NVA as task_decode

    TM->>BR: 定时器/切换宠物 → refreshChoreo(reason)
    BR->>AI: generateChoreography(上下文摘要, {pet})
    AI->>LLM: system=行为导演 + user=时间/运行数/余额/上轮动作/宠物
    LLM-->>AI: {"mood":…,"steps":[…]}
    AI->>AI: normalizeChoreo：按 petBounds(pet) 收 x、dur 10–24s、去重、优先未用动作
    AI-->>BR: {mood,steps}
    BR->>DEV: publish choreo（不 retain）
    loop 每步
        DEV->>DEV: updateRoam 取 step.x 为目标，到位后按 durMs 计时
        DEV->>DEV: s_choreoAnim = step.anim；step.say → 气泡 8.5s
        DEV->>NVA: nvaSetState(anim) → 通知解码 → 播满一圈推进下一步
    end
    Note over DEV: 仅 run==0 && wait==0 && 无审批 && choreoEnabled && 非 SLEEP/YAWN 时执行；<br/>用户点过屏后 s_userTargetLock 接管，休息态不起步；<br/>换宠物会清空 choreoPayload / recentAnims / chatHistories 并立即重编
```

---

## 4. 页面、主题、宠物、电源

### 4.1 页面环

```mermaid
stateDiagram-v2
    [*] --> HOME: settings.homePage
    HOME --> QUOTA: 左滑
    QUOTA --> RANK: 左滑
    RANK --> DETAIL: 左滑
    DETAIL --> CHAT: 左滑
    CHAT --> TOKENS: 左滑
    TOKENS --> HOME: 左滑
    QUOTA --> HOME: 右滑
    RANK --> QUOTA: 右滑
    DETAIL --> RANK: 右滑
    CHAT --> DETAIL: 右滑
    TOKENS --> CHAT: 右滑
    HOME --> TOKENS: 右滑

    DETAIL --> SETTINGS: 点右上「设置」
    SETTINGS --> DETAIL: 下滑 / 右滑
    HOME --> SETTINGS: Key1 长按 800ms
    HOME --> HOME: Key1 短按回默认主页

    state 审批浮层 {
        [*] --> APPROVAL: approvalActive
        APPROVAL --> [*]: 决定 / TTL 到期 / approval_end
    }
    note right of 审批浮层
        approvalActive 时 nav.draw 无视当前页，
        直接 pageApprovalDraw —— 审批压所有页
    end note
```

环序 `kPageRing = TOKENS → HOME → QUOTA → RANK → DETAIL → CHAT`（`nav.cpp`）；滑动阈值 `|dx| ≥ 48 && |dx| > |dy|`。SETTINGS 在环外，从 DETAIL 右上角或 Key1 长按进。切页与主题切换都走 `uiPageOps()` 的 `onEnter/onExit/onThemeChange`，瞬态状态（fling、拖动、demo）必须在那里清理。

### 4.2 HOME 舞台与 24 动作

动作顺序 `0..23` 是硬契约（0..8 与旧版逐项兼容，新动作只能追加）：
`idle thinking working waiting success error click sleep quota` · `click_happy click_shy click_angry click_giggle crab_walk happy_run coding archive` · `stretch yawn wake_up hum eat_token bubble quota_worry`。

**六处同序**（改一处必改全部）：`nva.h:NvaAnimKey`、`nva.cpp:ANIM_NAMES`、`proto.cpp:kAnimNames`（`static_assert == 24`）、`ai.js:VALID_ANIMS`、`themes/home_shared.h:kDemoTags`（`static_assert`）、`pet_profile.h:AnimIdx`。

> 24 个动作逐条的语义、`allowMirror` 与资产名：**现役真源是 `pet_profile.h`**；历史对照表在 [archive/pet-expressiveness-plan.md](archive/pet-expressiveness-plan.md) §1（只作参考，别按它改）。

**调度优先级**（`model/anim_arbiter.h`，自上而下、先命中先定；返回值同时带上 `AnimReason`，可进 Flight Recorder 观测「为什么播了这个动作」）

| # | 条件 | 动作 | 说明 |
|---|---|---|---|
| 1 | AOD 生效 | AOD 定格姿势 | `apply=false`，主状态机与一次性动画都**不许**调 `nvaSetState` |
| 2 | 审批浮层 / `wait>0` | WAITING | 中断一切点击/一次性动画 |
| 3 | 串口 `demo` 或点状态胶囊 | demo `0..23` | 再点一圈回到自动 |
| 4 | 局部点击动画 | click_* / click_angry / wake_up | 见交互表，最长 13.5s 兜底 |
| 5 | 任务完成 / 异常 / 醒来 | SUCCESS / ERROR / WAKE_UP | 一次性：SUCCESS 13.5s、ERROR 8.5s |
| 6a | 长任务插曲到期 | STRETCH / HUM / BUBBLE 等 | 由 `ChoreoRunner` 计时，优先于工具动作 |
| 6b | `run>0` | 由 `lastTool` 映射 CODING / ARCHIVE / WORKING / THINKING | 关键词表在 `pageHomeWorkAnimForTool` |
| 7 | 正在走动 | CRAB_WALK / HAPPY_RUN | 小跑 92 px/s、漫步 38 px/s，hop 压到 2.0f |
| 8 | 闲置退场机 | YAWN → SLEEP / AOD | 阈值统一为 `batSleepSec`（默认 30s，下限 10s），见 §4.3 |
| 9 | 有剧本 | choreo `step.anim` | 休息态不推步 |
| 10 | 其余 | 巡游池 HUM / BUBBLE / STRETCH / QUOTA（余额 <15 或订阅条 ≥80% 换 QUOTA_WORRY）/ EAT_TOKEN（今日 ≥1 亿）/ THINKING（有会话） | 播满 1 cycle 换一个，回 IDLE 停 2 cycle |

**交互**

| 操作 | 结果 |
|---|---|
| 点宠物（清醒） | `click / click_happy / click_shy / click_giggle` 轮换，防连播 + 专属台词 |
| 8s 内连戳 ≥3 次 | `click_angry` + 傲娇台词，连击清零 |
| 点宠物（SLEEP / YAWN） | `wake_up` + 唤醒台词 |
| 点舞台空白 | 小跑到落点（`s_userTargetLock`，14s 后恢复巡游） |
| 点状态胶囊 | 切 demo，到头回自动 |
| 点「码头」 | 展开/收起异常详情（`DOCK_TOGGLE`）；展开期间禁主屏局部重绘 |

**语音条**：点击/唤醒音频与气泡同源，`/audio/<variant>_<0|1>.adp`（`click_wave` / `click_happy` / `click_shy` / `click_giggle` / `click_angry` / `wake`）；文件缺失时回退旧 `tap0-2`，所以换资产没重刷 LittleFS 也不会哑。Clawd 不说话、不用 `.adp`，走 `sfx_table.json` 合成的电子音效。

**表现规则**：镜像白名单按宠物分别配置（Nova 14 个、Clawd 5 个，见 `pet_profile.h:mirrorMask`），带文字/道具的动作不镜像；spark、Zzz、气泡只在当前帧框 `curX0..curY1` 内画，推送区域取上一帧框 ∪ 本帧框，越界的粒子直接丢；绘制与命中判定必须用同一组 `burnOffset`。

### 4.3 电源、退场与帧率

```mermaid
stateDiagram-v2
    direction LR
    [*] --> 活跃
    活跃 --> 静态: 非动画页
    静态 --> 活跃: 事件
    活跃 --> 暗屏: 翻面
    暗屏 --> 活跃: 翻正
    活跃 --> 退场: 闲置到 batSleepSec
    退场 --> 活跃: 任何输入
    退场 --> SLEEP: 插电且 AOD=关
    退场 --> AOD: 播完 → 哈欠 → 表盘
    AOD --> 活跃: 触摸 / 按键 / 审批
    AOD --> 熄屏: 电池 ≤10%
    活跃 --> 熄屏: 电池 + 超时 + AOD 关
    熄屏 --> 活跃: 触摸 / 审批
    熄屏 --> [*]: 长按 PEK 关机
```

| 目标帧率 | 条件 | 依据 |
|---|---|---|
| `baseFps`（自适应 60/30、长续航 30/15、灵动 60） | 主屏动画、非浮层 | 插电 60 / 电池 30（`settingsEffectiveFps`） |
| `min(baseFps,30)` | TOKENS 鲸群 / 砖堆动画 | 一帧 63KB，喂不到 60；慢移肉眼无差 |
| 30 | 值班簿 CLAUDE 的 QUOTA / CHAT 页动画 | 页面自报 `pageXxxIsAnimating` + 增量矩形 |
| 10 | DETAIL 页 / 其余静态页 | 事件驱动为主 |
| 60 | 拖拽 / fling / 转场 / 按下高亮 | 延迟必须 <16ms。**转场实测只有 ~30fps**（全屏合成一帧 ~20ms），详见 [`PERF-REPORT-2026-12-01.md`](PERF-REPORT-2026-12-01.md) |
| 30 | 审批浮层 | 倒计时环 + 呼吸边框够用 |
| 4（插电 5 / 电池 2 有动画时） | AOD | 只在分钟变化 / 30s 位移 / 状态变化时真画 |
| 5 | 熄屏 / 暗屏 | 只为防烧屏位移 |

- **帧率与局部重绘互斥**在 `model/frame_policy.h` 一处收口：AOD / 审批浮层 / 配网期间 `animPage/tokensPage/p4Page` 一律为假；HOME 异常浮层展开时禁主屏舞台局部重绘；静态页无交互无动画回落 10fps。
- **AOD**：规则在 `model/aod_policy.h`（纯逻辑、可单测）。只有 `USB`/`ALWAYS` 允许进入；**进入只看端侧输入闲置**，宿主 `run/wait` 不参与；阈值统一用 `batSleepSec`（下限 10s）；姿态 `run>0→WORKING / wait>0→WAITING / 否则 SLEEP`；亮度封顶 59%（默认两档），夜间 23–07 压到 39%，翻扣压 0 但保持 AOD；防烧屏 = `burnOffset ±2px/30s` + `drift ±3px/10min`。
- **退场机**（`aod::RetireMachine`）：到阈值不硬切——先让当前动作播完（DRAINING，硬上限 15s）→ 哈欠（YAWN，硬上限 10.5s）→ 进 AOD；有长任务时跳过哈欠直接进表盘显示 WORKING；任何输入/审批/配网立刻归位 ACTIVE。
- **DFS**：`LIVELY` 240；`ADAPTIVE` 有插电或活跃需求 240，否则 80；`LONG_BATT` 熄屏 80、审批 160、其余 80；AOD 一律 80。
- **WiFi**：审批 / 配网 / 录音上传 / 交互后 5s 内 `WIFI_PS_NONE`，其余 `MAX_MODEM`；电池下按 RSSI 三档降发射功率（13/17/20dBm），插电满功率。

### 4.4 配网与在线

```mermaid
stateDiagram-v2
    [*] --> 无凭据
    无凭据 --> 配网AP: autoConnect 失败
    配网AP --> 已联网: 手机填 SSID / Broker IP / 端口
    已联网 --> 在线: mqtt.begin + setWill → subscribe ×12 + publishHello
    在线 --> 重连中: 断链（broker 发 LWT hello offline）
    重连中 --> 在线: connect 成功
    重连中 --> 重连中: 退避 2→4→8→16→30s 封顶
    在线 --> 配网AP: 设置页「重新配网」<br/>必须先 s_wm->disconnect()
    配网AP --> 已联网: 保存 / 取消
```

### 4.5 主题与宠物：两张注册表

```mermaid
graph LR
    subgraph SHELL["页面外壳（共享逻辑）"]
        H["page_home.cpp"]
        T["page_tokens.cpp"]
        C["page_chat.cpp"]
        R["page_rank.cpp"]
        S["page_settings.cpp"]
        Q["page_quota.cpp"]
        D["page_detail.cpp"]
        AP["page_approval.cpp"]
    end
    subgraph OPS["ThemeOps 函数表"]
        HO["HomeOps"]
        TO["TokensOps"]
        CO["ChatOps"]
        RO["RankOps"]
        SO["SettingsOps"]
    end
    subgraph IMPL["ui/themes/{ocean,tide,claude}/"]
        OI["三套实现 + *_shared.h"]
    end
    subgraph PET["model/pet_profile.h"]
        PP["kProfiles[2]<br/>nova / clawd"]
    end
    NVA["anim/nva.cpp<br/>nvaInit / nvaSwitchRoot"]
    H --> HO
    T --> TO
    C --> CO
    R --> RO
    S --> SO
    HO --> OI
    TO --> OI
    CO --> OI
    RO --> OI
    SO --> OI
    Q -.->|"仍是内联分支"| OI
    D -.->|"仍是内联分支"| OI
    AP -.->|"仍是内联分支"| OI
    PP -->|"walkMaxFrameW / mirrorMask<br/>quotes / assetDir"| H
    PP -->|"assetDirSd / assetDirFs"| NVA
```

| 注册表 | 真源 | 加一项要改什么 |
|---|---|---|
| 主题 | `ui/theme.h:UiTheme` + `ui/theme.cpp:kThemeSpecs[3]` + 各页 `ThemeOps` | 新主题＝加 `UiTheme` 值、加 `ThemeSpec`、每页加一份 `*Ops` 实现并在 `theme_ops.h` 注册（已拆分的 5 页） |
| 主题细节 | `claude_palette.h`（炭黑/暖纸）、`tide_palette.h`、`claude_layout.h`（布局真值） | 颜色只在 palette 里派生（`.64/.46/.11`），别在页面里写色值；布局常量都有名字，别写裸数字 |
| 宠物 | `model/pet_profile.h:kProfiles[]` | 新宠物＝加一行（尺寸、镜像掩码、台词、资产路径），并在 `assets/pets/<id>/` 放 24 个 `.nva`；宿主 `ai.js:petBounds` 的宽度表必须同步 |

**主题分派现状**：HOME / TOKENS / CHAT / RANK / SETTINGS 已拆成 `ThemeOps`（页面外壳只管状态与几何，绘制在主题目录）；QUOTA / DETAIL / APPROVAL 仍是页面内 `isClaudeTheme()` 分支——**要改这三页的值班簿视觉，改动点还在页面文件里，别去 themes 目录找**。

**浅色模式**：`claudeLight` 只影响 CLAUDE 主题（炭黑 `kCarbon` ↔ 暖纸 `kPaper`），OCEAN/TIDE 忽略；切主题/切浅色都走 `nav.applyTheme()` → 各页 `onThemeChange`。

---

## 5. 渲染管线

```mermaid
flowchart TD
    A["needFull?"] -->|是| B["nav.draw 全屏<br/>AOD 时 pageHomeDrawAod<br/>审批浮层优先于当前页"]
    B --> C["hwDisplayPush<br/>1.8：329,728 B 一次 draw16bitRGBBitmap<br/>小板：letterbox / 2× 流式"]
    A -->|否| D{"页 / 状态"}
    D --> E["SETTINGS 列表<br/>pageSettingsDrawList → settingsListRect"]
    D --> F["RANK 列表<br/>pageRankDrawList → rankListRect"]
    D --> G["HOME 舞台<br/>pageHomeDrawStage → pushRect(dx,dy,dw,dh)"]
    D --> H["TOKENS 砖堆/鲸群带<br/>pageTokensDrawStage + pageTokensStageDamage"]
    D --> I["CLAUDE 三页动画<br/>pageQuota/Detail/ChatDamage 多块增量"]
    D --> J["AOD 宠物位移<br/>pageHomeDrawAodPet"]
    D --> K["按下高亮<br/>drawPressedOverlay → pressedRect"]

    C --> Z["hw_geom::planDisplayPushRect<br/>行列偶对齐 · 宽≥18 · 宽≥240 整行带零拷贝<br/>否则 64KB 内部 SRAM 条带"]
    E --> Z
    F --> Z
    G --> Z
    H --> Z
    I --> Z
    J --> Z
    K --> Z

    classDef full fill:#fce4ec,stroke:#c2185b
    classDef dirty fill:#e3f2fd,stroke:#1565c0
    classDef push fill:#fff3e0,stroke:#f57c00
    class A,B,C full
    class D,E,F,G,H,I,J,K dirty
    class Z push
```

| 项 | 数值 / 规则 |
|---|---|
| 全屏推一帧 | ≈52ms（AOD 实测，含绘制）；所以全屏只用于切页 / 状态翻转 |
| 首页舞台 | ≈10.5ms（60fps 实测）；鲸群带 63KB @ 2.7MB/s ≈ 23ms → 锁 30fps |
| `pushRect` | 列/行偶对齐；宽 <18 会丢列；宽 ≥240 整行带零拷贝；其余走 64KB 内部 SRAM 条带（几何规划在 `hw/display_geom.h`，有主机单测） |
| 增量矩形契约 | `-1` = 该页没有增量表（整块推）；`0` = 本帧没变（不推）；`N>0` = out 前 N 块要逐块推。返回值别改成 bool |
| TOKENS 页 | 舞台增量 + 选中日切换时补推 HUD 两条带（`ThemeSpec.tokensHudTopRect/BotRect`） |
| CLAUDE 三页 | 动画期间整页重画进帧缓冲，推屏只推真变过的块（`pageQuota/Detail/ChatDamage`，≤8 块） |
| 脏矩形口径 | 只推「内容真正活动的带」：鲸鱼只在 88px 里动，早期推 194px = 白搬 58%（27ms） |
| CHAT 页 | OCEAN/TIDE：`recGen/chatGen/boardGen` 任一变化 → 全屏；录音中按 83ms 节流刷电平。CLAUDE：走增量矩形 |
| HOME 舞台 | 上一帧框 ∪ 本帧框；spark / Zzz / 气泡都在并集内画，超出即丢（不留残影）；dock 展开时锁全屏 |
| 小板 | 1.75c：276×336 letterbox；2.16：368×448（2×）；C6：流式 2× 单次 QSPI 事务。缩放路径在 `hw/display.cpp`，别在页面里补偿 |

---

## 6. 不变量与坑（改之前先看这张表）

**这一份是唯一副本**：别的文档（含 `HANDOFF.md`）不再抄第二遍。编号 `§6.域-序号` 是稳定引用，**别重排**，新坑追加到对应域末尾。动手前只扫自己那一段。

### 6.1 协议与载荷

| # | 规则 | 违反的后果 |
|---|---|---|
| 1 | `err` 只能是字面量 `true`，异常原文走平级 `errMsg`；`state.msg` 不许含「异常」二字（`proto.cpp` 用 `strstr` 兜底判错） | ArduinoJson 7 对 `{"err":1}` / `"true"` / 对象一律求值 0 → 错误态永不显示；正常消息带「异常」被判成报错 |
| 2 | `approval` / `approval_end` / `choreo` / `tts` / `chat` / `mic_ack` **都不 retain** | 重连重放幽灵弹窗 / 旧剧本 / 旧语音 |
| 3 | 审批同 `id` 幂等：不重置 `apArrivedMs`、不 `apGen++` | 倒计时回满、到达音重播 |
| 4 | 上行 JSON 装 `NetTxMsg.payload[448]`（`net.cpp` 内）；下行读缓冲 4096 | 上行截断成非法 JSON，宿主静默丢包 |
| 5 | 聊天正文上限 `NOVA_CHAT_TEXT_MAX = 300B`，超了**整条拒绝不截断**；草稿超限上屏标 `chatDraftTruncated` 并禁发送 | 静默截断会把一句话切在半个汉字上 |
| 6 | `stat` 载荷缓冲 320B，加字段时一起看 | 字段被吞 / 越界写 |
| 7 | 中文字段截断一律 `novaSafeUtf8Copy` | 半个 UTF-8 字符 → 花屏方块 |
| 8 | `prefs` 只带 `toHost` 的 5 项（`snd/tts/quiet/choreo/pet`），键名逐字固定 | 宿主侧读到脏配置 / 换宠物不生效 |
| 9 | 会话日志按 magic `28 B5 2F FD` 逐帧解压；token 页**不能**走 `ctx.sessions`（只列 live session） | `createZstdDecompress` 解完首帧即报 `Unknown frame descriptor`；历史账目全空 |

### 6.2 渲染与页面

| # | 规则 | 违反的后果 |
|---|---|---|
| 1 | `pushRect` 三条几何约束：行列偶对齐、宽 ≥18、宽 ≥240 走整行带零拷贝 | 丢列、花屏、撕裂 |
| 2 | 增量矩形契约：`-1` = 无增量表（整块推）、`0` = 本帧没变、`N>0` = 前 N 块逐块推；**别改成 bool** | 该推的不推（画面不跟）/ 全屏白推（掉帧） |
| 3 | 浮层一律禁局部重绘：AOD、审批、配网、HOME 异常浮层；由 `model/frame_policy.h` 的 `animPage/tokensPage/p4Page` 收口。新增任何 `pageXxxDrawStage` 局部路径，条件里都要带这三道闸 | 历史事故：停在鲸群页进表盘，鱼群按 AOD 的 4fps 继续往表盘上画 |
| 4 | 绘制与命中判定必须共用同一个矩形函数（含 `burnOffset`） | 两边各算一次迟早差一格，按钮点歪 2px |
| 5 | spark / Zzz / 气泡只在当前帧框 `curX0..curY1` 内画，推送区取上一帧框 ∪ 本帧框，越界的粒子直接丢 | 残影 / 脏矩形外的像素不被推、也不被清 |
| 6 | 新页面不许出现裸 `368` / `448`，屏参只在 `src/boards/`，页面只认 `UI_W/UI_H/UI_SAFE_*` | `check_all.sh` 直接拦；小板布局溢出 |
| 7 | 脏矩形只推「内容真正活动的带」（鲸鱼只在 88px 里动，别推 194px） | 白搬 58% 像素，27ms/帧 |
| 8 | DIN 92 没有冒号，`--:--` 会掉到 fallback 字体；没时间就整块换文字提示 | 表盘上出现字体不一致的怪字形 |
| 9 | 测试数据别用太理想的：码头会话名宽度写死 108px 的 bug 被「修渲染管线」这种短标题完美绕过（模拟器用例已改用「issue 核查与复盘」） | 短标题全绿、真实长标题溢出，上线才发现 |

### 6.3 电源 / 充电 / AOD

| # | 规则 | 违反的后果 |
|---|---|---|
| 1 | `hwBattery()` 只读缓存，别再往里加 I2C 读取 | 每次取电量都阻塞总线，触摸掉帧 |
| 2 | 库仑计（0xA4）已开但**未校准**，只写进 `state` 给设置页看，不参与百分比 | 百分比乱跳 |
| 3 | TS/NTC 的 JEITA 保护**没开**，温度用 PMU die 温度且偏保守 | 把 die 温度当电池温度做保护，误停充 |
| 4 | **没设** `setLowBatShutdownThreshold()`（`power.cpp` 有注释说明）：它按未校准 gauge SOC 触发，可能在 3.7V 就硬关机。低电锚点交给模型（3.4V/10s → 0%） | 满电被关机 |
| 5 | 到上限停充后**拔插才重新武装**，显示值会停在 90，不会自己掉到 86 再充 | 以为充电坏了 |
| 6 | 充电使能位跨复位保持（`0x18 bit1`），必须由 `hwPowerInit()` 显式 `enableCellbatteryCharge()` | 重启后永远不充 |
| 7 | 上限 100% 不能写 `pct >= limit`：满电会触发停充、AXP 到不了 DONE。`chargeGovernorStep()` 里 `limitPct >= 100` 直接清 latch | 设了 100% 反而充不满 |
| 8 | 首帧 `rawPct`：CV/DONE 阶段也要算 OCV 表值，否则开机 `rawPct=0`，满电包从 0 按 1%/s 爬 | 刷完机显示 10% |
| 9 | `battPct` 变化触发的全屏重绘有限流（5% 桶或 15s），别删 | 充电时整屏一直在推 |
| 10 | **AOD 期间任何 `nvaSetState` 都要跳过** | 宠物被状态机改成 WAITING/IDLE，第一次上真机就是站着睡 |
| 11 | 电池熄屏与 AOD 的边界在 `aod::shouldScreenOff()`：只要 `canUseAod()` 成立就不熄屏（交 AOD），否则按 `batSleepSec`；插电永不熄屏 | 改一头就把表盘熄掉，或把电耗干 |
| 12 | 退场机不许跳过：到阈值先等当前动作播完（DRAINING ≤15s）→ 哈欠（≤10.5s）→ 进 AOD。验收 `{"cmd":"aodidle","sec":30}` 后静置 40 秒 | 硬切把动作掐一半 |
| 13 | **进入 AOD 只看端侧输入闲置**，宿主 `run/wait` 不参与（那是「有没有任务」不是「有没有人」）；5 小时长任务会让屏亮一整天 | 屏在没人时亮一整天 |

### 6.4 音频 / TTS / ASR

| # | 规则 | 违反的后果 |
|---|---|---|
| 1 | TTS 单条上限 `98304B` ≈ 12.3 秒 ≈ 43–55 汉字，超了 `applyTtsChunk` 直接丢弃**且无提示** → 所有播报文本先 `clipForTts(≤40 显示宽)` | 表现为「没声音」，且日志里什么都没有 |
| 2 | `force:true` 跳过 4 秒节流，必须配 `ttsDedupHit`（30s 窗口） | 连续异常语音串成一片 |
| 3 | ASR 两端超时是配套的：宿主 15s、设备等 20s（`NOVA_REC_ASR_TIMEOUT_MS`） | 只改一头，设备先报「识别超时」 |
| 4 | 短音听不见（`44d66ad`）：功放建立时间固定 150ms，点击音闸门要跟**实际音效长度**走。现场调 `{"cmd":"sfxdiag","pa":1}` / `{"cmd":"tone","f0":1000,"ms":60}` | 第一声总是被切掉 |
| 5 | 点击/唤醒语音只认 `/audio/<variant>_0\|1.adp`；缺文件回退旧 `tap0-2`（所以换资产没重刷 LittleFS 也不会哑） | 改了文件名 → 永远播旧音 |

### 6.5 配网

| # | 规则 | 违反的后果 |
|---|---|---|
| 1 | 「重新配网」要先 `s_wm->disconnect()` 再开 portal；**错误修法**：`WiFi.disconnect(true,false)` + `WIFI_AP_STA` | 主循环有 `if (wifiUp && s_portalActive) stopConfigPortal();`，portal 起来下一轮自己关掉（「点了没反应」）/ 真机 panic |
| 2 | 二维码静区要自己留 4 模块（ISO 18004）；`max_qrcode_version` 只影响 calloc 大小，不影响实际版本 | 组件自带 `print_console` 只留 border=2，扫不出 |

### 6.6 宠物与资产

| # | 规则 | 违反的后果 |
|---|---|---|
| 1 | 资产根目录只经 `app::resolveActivePetRoot()`：TF > LittleFS > 回落 nova | 换宠物后读不到资产 → 黑屏 / 掉回光球；Clawd 丢卡时不能崩 |
| 2 | TF 卡串口写必须分片（USB-Serial/JTAG 接收队列只有 256B，一行超了命令静默消失）。用 `tools/stage_tf_pet.py`；**任何一块失败要整文件重来**，否则 `FILE_APPEND` 追加重复片段、`parsePack` 判非法 | 写进去的是坏文件，而且不报错 |
| 3 | 动作枚举六处同序、`0..8` 不许改序、新动作只追加 | 资产名 / 协议名 / 导演白名单三者错位，播出错动作 |
| 4 | 镜像白名单按宠物分别配置（`pet_profile.h:mirrorMask`，Nova 14 个 / Clawd 5 个），带文字 / 道具的动作不镜像 | 文字左右翻转 |

### 6.7 宿主插件（`host-plugin/`）

| # | 规则 | 违反的后果 |
|---|---|---|
| 1 | 监听必须带 `{ global: true }`（`session/event` / `session/disposed` / `approval/request` 按 agent scope 路由，profile 根作用域的监听会被 cordis 过滤掉）；审批 `prepend` | 事件永远不到 |
| 2 | `ctx.tokenMeter` 要在派发路径外求值：`export const inject = ['tokenMeter']` + apply 里取一次存变量 | 回调里直接访问抛 `cannot get property "tokenMeter" without inject`，被吞成一条 warn：表现为「事件到了但桥接没执行」 |
| 3 | 改完必须 **⌘Q 完全退出 DSH** 再启动 | ESM 模块缓存不因改文件失效，你会以为改没生效 |
| 4 | 换宠物要清按宠物的缓存（`choreoPayload` / `recentAnims` / `recentMood` / `chatHistories`）并立即重编剧本；新增任何「跟着宠物走」的缓存都要挂进这个清理口 | 拿诺瓦的剧本和人设套给克码 |
| 5 | `ai.js:petBounds` 的走动宽度必须跟 `pet_profile.h` 对齐 | choreo 的 x 越界，宠物走出舞台 |

### 6.8 设置页

| # | 规则 | 违反的后果 |
|---|---|---|
| 1 | **两张表一起改**：`model/settings_menu.h:kRows`（分组 / 顺序 / 行名 / 控件 / 选项集）决定界面，`model/settings.h:kSettings` 决定 NVS 键、默认值、取值域、是否随 `prefs` 上报 | 只改一边 = 「读不到」或「没入口」 |
| 2 | 亮度 / 音量是滑块：拖动只改 `settingsMut()` 内存，**松手才发一次 `UiAction`** 落 NVS 并播 `SETTING_OK`；副作用（`pwr.bright.invalidate()`、`netPublishPrefs()`）在 `app/action_dispatch.cpp` 的 `handleAction` 里 | 每个 pointermove 都 `settingsSave()`，一秒几十次写会磨 flash；绕过 `handleAction` 会漏掉背光缓存失效和 `prefs` 上报 |
| 3 | 亮度存储换过格式：NVS `brt` 从 0–4 档改成 20–100 百分比，迁移只在 `settingsLoad()`，写路径一律写新格式 | 老设备读成 4% 亮度 |
| 4 | AOD 封顶也换了单位：`aod::brightnessPct(userPct, nightCap, night)`，`kCap1Pct=39 / kCap2Pct=59` | 封顶失效，夜里刺眼 |
| 5 | 列表会压 header：主题实现里**先画列表、最后画 header**（`drawList()` 后 `drawHeader()`），顺序别倒；局部推屏只推 `pageSettingsListRect()` | 滚到中间时最上面一行画进顶栏 |
| 6 | 设置页**不吃垂直 swipe**（`nav.onSwipe` 对 SETTINGS 返回空动作），垂直手势归列表滚动，返回走左上箭头 / Key1 | 想滚列表结果切页 |
| 7 | 串口 `tap` / `page` 都算一次交互（`g_pendingInteract`）：不刷新 `lastInteractMs` 的话，切到设置页几十秒后就被 AOD 接管 | 串口调试一直看到表盘 |
| 8 | `{"cmd":"page","page":"settings_*"}` 的 4 个参数是**跳转点**（滚到对应组，不是 tab） | 以为 tab 坏了 |

### 6.9 工程与资源红线

| # | 规则 | 违反的后果 |
|---|---|---|
| 1 | 排他资源：I2C 只 `task_bus`（含麦克风增益寄存器）；canvas 只 `task_ui`；MQTT 句柄只 `task_net`；解码缓冲只 `task_decode`；TF 卡只在 `sd_fmt` 期间 | 总线冲突 / 帧撕裂 / 句柄竞态 |
| 2 | 分层：`model/` 禁引 hw/ui/net/app/Arduino；`hw/` 禁引 ui/net/app；`ui/` 不直调 hw 写接口 | 主机单测编不过 / 依赖反向 / `check_all.sh` 门禁失败 |
| 3 | `src/app/` 单文件 ≤500 行 | `check_all.sh` 门禁失败（渲染 / 动作逻辑请拆回页面或纯策略） |
| 4 | 16MB 分区只覆盖 1.8 env，`spiffs` label 不可改名；TF 卡只有 1.8 有（`BOARD_HAS_SDMMC`） | 其他板 8MB 装不下 24 包；改名后 `LittleFS.begin()` 挂载失败；编译出空实现 |
| 5 | 主题差异只能落在 `ThemeOps` / palette / `ThemeSpec`；老主题（OCEAN/TIDE）的渲染分支不许为新主题改动 | 像素基线里 51 个老主题 case 全红，等于重做一遍视觉 |
| 6 | 新增主题 / 宠物 / 设置项一律走结构表注册，禁止在页面或业务里加 `isClaudeTheme()` / `isTideTheme()` / `petKind ==` 特判 | 每加一套就要改 N 个页面，回归面无边界 |
| 7 | **中文字形只有 GB2312 一级常用字**（`tools/fonts/gen_aafonts.py` 的 0xB0–0xD7 区 + `PUNCT_AND_EXTRA`）。缺字是**静默不画** | 屏上出现空行 / 半句话，且没有任何报错；Emoji 一定不画 |
| 8 | 凭据不进仓库：key / token / cookie / 账号密码 / 个人联系方式；`~/.dsh/nova-buddy/*.key`、`*.cookie` 只在本地 | 泄露即轮换。内网 IP / deviceId / broker 地址不算红线，别为此改默认值 |

## 7. 施工影响地图

| 改动点 | 影响模块 | 风险 | 必测 |
|---|---|---|---|
| `proto.cpp` 任一 `apply*` | NovaState → 所有页面 | 高 | `node tools/verify_state_payload.mjs` + 真机 `{"cmd":"stat"}` |
| `state.h` 加字段 | `novaStateInit` 的 memset 与所有整份拷贝点 | 中 | 编译 + 主屏/额度/榜单/审批四页 |
| `bridge.buildStatePayload` | 载荷体积、节流、主会话选择 | 高 | `cd host-plugin && npm test` |
| `bridge.onApprovalRequest` / `settleApproval` | 审批闭环、DSH waterfall 链 | **极高** | 真机点按 + 浏览器先答 + 超时三条路径 |
| `bridge.handleChatSend` / `chat` 回执 | 语音看板投递与回执 | 高 | `chat.test.mjs` + 真机一轮 |
| `ai.js:petBounds` / `pet_profile.h` | 宠物走动边界、choreo x 范围 | 中 | 两只宠物各跑一轮 `test-choreo` |
| `ui/themes/*` 任一页实现 | 该页三套主题 + 像素基线 | 中高 | `bash tools/sim/check.sh`；只改 CLAUDE 时确认老主题哈希未变 |
| `ui/themes/theme_ops.h` 加字段/改签名 | 五页外壳 + 十五份实现 | 高 | 编译 + 五页各切三主题 |
| `app/choreo_runner.cpp` / `model/anim_arbiter.h` | HOME 表现、24 动作、AOD 退场 | 中高 | `bash tools/test_runtime_policies.sh` + 真机戳戳乐 |
| `app/render_loop.cpp` / `model/frame_policy.h` | 帧率、功耗、`pushUs`、局部重绘 | 中 | 每页 `{"cmd":"stat"}` 看 `pushUs` / `drawFps`；`test_runtime_policies.sh` |
| `app/power_fsm.cpp` / `model/aod_policy.h` | AOD、熄屏、翻扣、退场 | 中 | `bash tools/test_aod.sh` + 真机停在各页进出 AOD |
| `hw/bus.cpp` 周期 / 顺序 | 触摸延迟、I2C 掉线恢复 | 中 | 触摸拖拽 + 电池/RTC 读数 |
| `anim/nva.cpp` 解码缓冲 | 帧撕裂、内存（2×MAX_FRAME_PIXELS + xorScratch；常驻槽仍只有 IDLE/SUCCESS/ERROR 3 个） | 高 | 两只宠物各 24 个动作播一圈 |
| `hw/display.cpp` / `display_geom.h` | 花屏 / 丢列 / 撕裂 / 小板缩放 | 高 | `bash tools/test_display_geom.sh` + 各页脏矩形 + letterbox 板 |
| `pages.h` 新增 `UiAction` | `app/action_dispatch.cpp` 的 switch 必须补齐 | 中 | 新交互 + 现有交互回归 |
| `settings.h` 新字段 | NVS 键 + 默认值 + prefs + `settings_menu.h` 行 | 中 | `bash tools/test_settings.sh` + 断电重启仍生效 |
| `hw/audio.cpp` 录音 / 增益 / 功放延时 | 录音电平、mic 上传、短音可闻性 | 中 | `node tools/rec_receiver.mjs` + 真机点一下听 |
| `hw/sdcard.cpp` / `stage_tf_pet.py` | Clawd 资产通道、格式化 | 中高 | 串口 `{"cmd":"sd"}`、`{"cmd":"pet","pet":"clawd"}` + 完整重写一遍 |
| `sfx_table.json` / `gen_sfx_cues.py` | 电子音效 | 低 | `python3 tools/assets/gen_sfx_cues.py --check` + `--play` 试听 |
| `convert_pet.py` / `convert_clawd.py` / 分区表 | 资产体积与分区 | 高 | 重转 → `bash tools/prep_data.sh` → 全量烧录并确认 LittleFS 挂载 |
| `src/boards/*.h` | 全部页面几何与推屏路径 | 高 | 目标板 `test_display_geom.sh` + 真机截图 |

---

## 8. 模块耦合速查

| A | B | 关系 | 边界 |
|---|---|---|---|
| `task_net` | `proto.cpp` | 收包直接调 `protoApplyMessage` | 清晰：proto 只管编解码 + 写状态 |
| `task_ui` | `task_decode` / `task_bus` | 通知+信号量换 front 缓冲；快照 + 事件队列 | 清晰：UI 不碰 I2C，不共享解码缓冲 |
| `task_ui` | `hw/display` | 只经 `app/render_loop` 调 `hwDisplayPush*` | 有意收口：canvas 只归 UI，推屏只归一处置 |
| `app/*` 之间 | — | 通过 `ActionCtx` 传引用（nav/st/cfg/pwr/choreo/rl） | ⚠️ 加字段要改所有构造点；别在模块内另建第二份状态 |
| `ui/page_*.cpp` | `ui/themes/*` | 页面外壳调 `ThemeOps`，把几何与状态传下去 | ⚠️ QUOTA/DETAIL/APPROVAL 还是内联分支，边界尚未收口 |
| `model/*` | 硬件/UI | 纯逻辑，零 Arduino 依赖 | 主机单测直接编译；新策略优先放这里 |
| `task_net` | `settings` | 读 broker 配置；配网回调写 + `settingsSave` | ⚠️ 回调在 net 任务写 NVS，与 UI 的 `settingsMut()` 无锁 —— 实际只在 portal 期间 |
| `bridge.js` | DSH 事件 / `ctx.tokenMeter` | `global:true` + waterfall `prepend`；tokenMeter 派发外求值 | ⚠️ 见 §6.7-1 / §6.7-2 |
| `bridge.js` | `sessionController` | `list` 校验 + `follow` / `prompt` 投递 | 失败必须回 `chat{fail}`，不能静默 |
| `ai.js` | 外部 LLM / TTS / ASR | 主备两路、15–25s 超时；按宠物分支人设 | 失败返回 null，不阻塞桥接 |
| `power.js` | `stat` / `pwr` 上行 | 有界日志 + CSV/MD 报告 | 只写 `~/.dsh/nova-buddy/` |

---

## 9. 改完怎么验

| 改了什么 | 跑什么 | 看什么数 |
|---|---|---|
| 任何代码 | `bash tools/check_all.sh` | 末行必须是 `PASS 21/21`：17 个 run_step（含文档断链巡检、性能模型、性能探针）＋ 4 个门禁（烧屏 lint 只警告不失败、裸 368、分层依赖、`app/` 500 行），后面挂着各步计数 `proto 322 · battery 1082 · aod 529 · settings 17 · geom 16407 · easing 59 · policy 52 · perf 74 · motion 9 · junit 68 · baseline 100/100` |
| 只调某一域的单测 | `bash tools/test_{battery,aod,proto,settings,display_geom,motion_easing,runtime_policies,perf_win}.sh` | 单项最快；全绿不等于整体绿，提交前仍要跑总回归 |
| 视觉 / 主题 / 页面 | `bash tools/sim/check.sh`（100 项 = 51 个 OCEAN/TIDE 老主题 case + 49 个值班簿/浅色 case） | 只改 CLAUDE 时，老主题那 51 行必须逐字节不变；有意改画面才 `--update` 并在提交正文说明 |
| MQTT 字段 / 载荷 | `node tools/verify_state_payload.mjs` + 真机 `{"cmd":"stat"}` | 下行 12 主题的字段契约 |
| 动效曲线 / 时长 | `bash tools/sim/motion_probe.sh`；报告 `python3 tools/sim/render_motion_report.py` | 逐帧采样缓动，比肉眼靠谱；已计入门禁 |
| 帧率 / 卡顿 | `python3 tools/perf_probe.py run --mode auto --wait` → `fetch` → `analyze`；设备侧落卡 `/perf/*.jsonl` | 154 格矩阵的 fps 与单帧分位；字段读法见 [PERF-LOG.md](PERF-LOG.md)，12-01 结论见 [PERF-REPORT-2026-12-01.md](PERF-REPORT-2026-12-01.md) |
| 设计稿对位 | `python3 tools/sim/ref_diff.py` | 差异率 + 行列热点（定位是哪一块偏了） |
| 推屏几何 / 小板 | `bash tools/test_display_geom.sh`；真机截图 `python3 tools/usb_shot.py` | letterbox 黑边、越界、丢列 |
| Flight Recorder | 串口 `{"cmd":"trace","ms":1500}`（`ms<=0` 停止并 dump） | 环形帧记录：查「这一帧为什么播了这个动作 / 为什么这么省电」 |
| 录音链路 | `node tools/rec_receiver.mjs`（收片存 WAV + 回 `mic_ack`）；识别对拍 `node tools/asr_probe.mjs` | 不接 DSH 也能验设备侧录音 |
| 电子音效 | `python3 tools/assets/gen_sfx_cues.py --check`；试听 `python3 tools/assets/audio_preview.py --play` | 表必须是 `sfx_table.json` 的忠实投影 |
| 本文的图 | 抽出 mermaid 后 `mmdc -p /tmp/pptr.json -i x.mmd -o x.png -w 1500 -b white`（`pptr` 配置 `{"args":["--no-sandbox"]}`） | 新版 mmdc 不认 `-o /dev/null`，验语法也要给个 `.png` 路径 |

**验收口径只有两条**：运行时闭环 + 真实数据（延迟、对比度、溢出、`pushUs`、`phys_footprint`）。不看代码行数，也不接受「应该没问题」。
