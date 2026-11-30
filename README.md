# Nova Buddy · 桌面 AI 搭子（诺瓦 & Clawd）

> **你桌上那块 1.8 寸小屏里，住着一只替你盯梢 AI、顺便吃掉几个亿 Token 的桌面宠物。**

它跑在一块 **Waveshare ESP32-S3 AMOLED 触控屏（368×448）** 上，是你在电脑上跑 **DeepSeek Harness（DSH）** 时的**桌面外挂副屏 + 摸鱼搭子 + 无线对讲机**。

现在内置 **双桌面宠物**（鲸鱼娘 **诺瓦** & 像素小螃蟹 **Clawd**）与 **三套视觉主题**（默认 **值班簿** / **深蓝潮汐** / **深海原版**），在设置页即可一键热切，无需重刷固件：

- **你在电脑前肝代码时**：桌宠在旁边散步、打盹、把今天烧掉的几个亿 Token 堆成砖堆账本或游动的小鲸鱼；哪几个 Agent 正在干活、哪位卡在终端前等你点同意，扫一眼屏幕就知道。
- **你离开键盘去倒水、躺床上时**：按住语音看板底部的「按住说话」，就能直接往电脑里**正在跑的那个会话**里喊话——回复还会压成一句话，用元气女声念给你听。

<p align="center">
  <img src="docs/previews/page_home_claude.png" width="175" alt="值班簿主屏：Clawd 监工与实时运行状态" />
  <img src="docs/previews/page_tokens_claude.png" width="175" alt="值班簿 Token 用量账本：每日砖堆与小 Clawd" />
  <img src="docs/previews/page_chat_claude.png" width="175" alt="值班簿语音看板：多会话巡检与按住说话" />
  <img src="docs/previews/page_approval_claude.png" width="175" alt="值班簿高危命令拦截审批弹窗" />
</p>

---

## 双宠物 & 三套主题

### 1. 两只性格截然不同的桌面宠物

在设置页「行为 → 桌面宠物」中可随时切换 **诺瓦** 与 **Clawd**（均映射固件标准 24 动作槽位，`Clawd` 资产优先读取 TF 卡 `/sdcard/pets/clawd`，整套仅 `198.9 KB`）：

| 角色 | 画风与来源 | 互动与音效特点 |
|---|---|---|
| **诺瓦（Nova）** | 软萌鲸鱼娘小女仆（来自 `dsh-pet`） | 24 个 `NVA2` 抗锯齿动作（10.4 MB）；自带 6 组气泡台词、Q 弹戳戳乐与 17 条元气女声提示音 |
| **Clawd（克码人生）** | 方正像素风橘红小螃蟹（来自 [`alwinecor/clawd-stickers`](https://github.com/alwinecor/clawd-stickers)） | `1.5× NEAREST` 锐利像素缩放；保留 `todo`、`lgtm`、`git push --force`、`rm -rf`、小黄鸭、咖啡杯等程序员梗动作；默认安静陪伴不弹气泡，点击/完成/报错改为 **8-bit chiptune 电子音序列**，AOD 熄屏时会戴上蓝色睡帽打盹 |

### 2. 三套风格并存的界面主题

在设置页「屏幕 → 界面风格」实时切换，即时生效：

- **值班簿（默认）**：暖炭黑底 + 陶土橘红 + 鼠尾草绿，账本式高信息密度排版，提供 Token 砖堆账本、22 格等宽额度砖槽、原位声波录音条与主屏审批回执。
- **深蓝潮汐（TIDE）**：高饱和深海蓝底 + 巨型数字时钟与纯白反色状态胶囊。
- **深海原版（OCEAN）**：经典纯黑底色 + 游动小鲸鱼 Token 曲线 + 顶部圆点页码指示。

<p align="center">
  <img src="docs/previews/tide_home_idle.png" width="150" alt="深蓝潮汐主题 · 诺瓦" />
  <img src="docs/previews/clawd_tide_home.png" width="150" alt="深蓝潮汐主题 · Clawd" />
  <img src="docs/previews/page_home.png" width="150" alt="深海原版主题 · 诺瓦" />
  <img src="docs/previews/clawd_aod.png" width="150" alt="Clawd 熄屏时钟：戴蓝睡帽打盹" />
  <img src="docs/previews/settings_pet_switch.png" width="150" alt="设置页一键切换桌面宠物" />
</p>

---

## 日常怎么玩：核心功能介绍

### 1. 会看你忙什么的桌宠 + 后台 AI 导演 + AOD 熄屏值班

平时不用管它，它自己就会在 `368×448` 的屏幕上四处溜达：

- **戳戳乐 & 指哪跑哪**：点一下宠物会 Q 弹地压扁回弹，诺瓦会轮流冒出撒娇气泡，连戳三下会炸毛；Clawd 则用清脆的 8-bit 电子音回应。点舞台空白处它会小跑过去；点状态胶囊还能手动切换招牌动作（24 个）。
- **状态同步**：你在敲代码它跟着敲键盘 / 列 `todo`，翻文件时它归档，闲下来喝咖啡、伸懒腰、吐泡泡；今天烧满一亿 Token 会触发吃 Token 动画。
- **后台 AI 导演**：你不理它的时候，宿主端会每 15 分钟悄悄编一段 5 步摸鱼小剧本；深夜还会切到打哈欠与劝睡节奏。
- **熄屏也能继续值班（AOD）**：插着电闲下来 2 分钟，屏幕会自动切进大号电子钟模式，宠物缩在表盘底下睡觉；就算这时电脑后台还有长任务在跑，最底下一行仍会替你盯着（`运行 N · 会话 M · 今日 …`），一碰即醒。

### 2. 离开电脑也不掉线：像对讲机一样直接插话进会话

有时候 AI 跑着跑着你离开工位了，懒得切回电脑敲键盘，直接按住语音看板底部的 **「按住说话」**：

1. **按住开麦，反悔上滑**：值班簿主题下按钮原地变成跳动的声波砖柱（OCEAN/TIDE 为全屏声波浮层）；讲到一半发现说瓢了，手指往上一滑松开即作废。
2. **绝不替你社死**：松手后先出一张「识别到」确认卡片——**没有倒计时自动发送**，确认文字无误、投递目标会话也对得上，再亲手点「发送」（也可当场切换目标会话）。
3. **撞上正在干活的窗口会问你**：目标会话如果刚好在跑任务，按钮会变成「排队 / 打断」，由你拍板要不要直接插队。
4. **电报式一句话回执**：话送进电脑真实的会话里后，等它跑完，小屏同一张卡会一路变身 `已送达` → `在跑 · N 秒` → 压缩到 **40 个字宽以内**的干货结论，并用小米 MiMo TTS（默认「冰糖」声线）读给你听；夜里 `23:00–08:00` 自动静音。

<p align="center">
  <img src="docs/previews/page_chat_rec_claude.png" width="190" alt="值班簿语音看板：原位声波录音态" />
  <img src="docs/design/voice-bridge-final-states.png" width="560" alt="语音看板交互全流程：巡检 → 选会话 → 按住说话 → 确认发送 → 单卡回执" />
</p>

> 💡 想提前在浏览器里体验交互？可以直接离线打开 [docs/design/voice-bridge-final.html](docs/design/voice-bridge-final.html)，它是 1:1 的 `368×448` 可交互原型。

### 3. Token 账本、订阅额度、编程榜单与设备心跳

左右滑动覆盖全部 6 张核心看板：**Token 用量 → 桌宠主屏 → 订阅额度 → 编程榜单 → 设备心跳 → 语音看板**：

- **Token 用量**：值班簿下按每日砖堆展示近 14 天消耗（`1 砖 5000 万`），点击任意一列可查看当天新产生与缓存命中率；深海原版下则是一群游向右侧的发光小鲸鱼。
- **订阅额度**：DeepSeek 账户余额（CNY）、OpenCode Go 和 OpenDesign 周期额度与重置倒计时，值班簿用 22 格等宽砖槽呈现（附点卡刷新扫光动效），余额低于 `¥5` 自动转红提醒。
- **ModelDial 编程榜**：将 24 款主流编码模型装进口袋，手指上下翻榜，点右上角可在 `B·F·K 维度` 与 `审美·耗时` 之间切换，点行可展开明细。
- **设备心跳**：实时查看 FPS、推屏耗时、CPU 主频、MQTT 心跳、堆与 PSRAM 余量及 Wi-Fi 信号。

<p align="center">
  <img src="docs/previews/page_quota_sim_claude.png" width="175" alt="值班簿订阅额度：22 格砖槽" />
  <img src="docs/previews/page_rank_claude.png" width="175" alt="ModelDial 24 款编码模型榜单" />
  <img src="docs/previews/page_detail_claude.png" width="175" alt="设备心跳与硬件遥测" />
  <img src="docs/previews/page_settings_claude.png" width="175" alt="单页设置：界面风格与滑块控制" />
</p>

### 4. 关键时刻替你踩刹车的小门卫

Agent 突然想执行 `rm -rf` 或者敏感工具时，无论你当前停在哪个页面，屏幕都会立刻弹出审批弹窗——展示工具名、命令原文与所在会话；点「批准执行」放行，点「拒绝拦截」拦下，也可转回电脑端处理，**20 秒无人响应自动拒绝**。

### 5. 一页搞定的设置

点左上角或按一下实体键 Key1 进设置，没有套娃子菜单，一页排开：界面风格（值班簿 / 深蓝潮汐 / 深海原版）、桌面宠物（诺瓦 / Clawd）、亮度与音量滑块即时生效、AOD 策略、麦克风增益、充电上限/速度；像「重新配网」「恢复出厂」这类危险操作必须 3 秒内连点两次才作数。

---

## 给折腾党：底子有多硬核

- **满血 60fps 局部脏矩形 + 双缓存滑屏**：自研 `NVA2` 帧动画（24 动作槽位、XOR 帧间差分 + zlib 压缩），PSRAM 解码配合内部 SRAM 分带 DMA 局部刷新，稳定跑满 **60 fps**；页面左右滑动采用 `180ms` PSRAM 双缓存 `easeOutCubic` 合成，全套缓动体系收在 `src/ui/easing.h`。
- **双角色统一档案与零依赖单测**：角色尺寸边界、镜像白名单、台词开关与资产路径收敛在 [`src/model/pet_profile.h`](src/model/pet_profile.h)，配合主机端纯逻辑单测与 51 项像素基线回归（`tools/check_all.sh`）。
- **专门定制的 `4-bpp` 抗锯齿字体**：内嵌 `PingFang SC`（覆盖 ASCII + GB2312 一级 3,755 常用字及宠萌符号，共 3,902 字形）和 `DIN Alternate Bold` 仪表大数字，配合亚像素抗锯齿圆角与图元。
- **省电不装死**：插电活跃时 UI 忙率 ~52%（240MHz），进入 AOD 熄屏时钟后直降到每分钟仅 5 次刷新、UI 忙率 **~2%**（80MHz），带防烧屏周期微漂移。
- **认真的电量估算与热保护充电**：补齐 AXP2101 针对 600mAh 小电池的充电参数与动态限流（PMU 到 49°C / 53°C / 59°C 自动降流/停充）；结合 **OCV 曲线 + 充电阶段机 + 满空锚点 + 单调平滑** 计算百分比。
- **零侵入宿主桥接**：`host-plugin/` 基于 MQTT 双向通信，Token 统计直读压缩会话日志，语音压缩走独立的一次性小模型调用，绝不修改工作会话本身的 prompt。

<details>
<summary>📂 展开查看仓库目录结构</summary>

```text
.
├── src/
│   ├── main.cpp           # UI 主循环、180ms 滑屏合成、双宠物加载与串口截图命令
│   ├── anim/              # .nva 帧动画解码与 PSRAM 调度
│   ├── audio/             # ES8311 提示音、Clawd 8-bit chiptune 电子音与 ADPCM 播放
│   ├── boards/            # Waveshare ESP32-S3-Touch-AMOLED-1.8 引脚与屏参
│   ├── hw/                # QSPI 显示、I2C 总线任务、FT3168 触摸、AXP2101 电源、PCF85063 RTC、QMI8658 IMU
│   ├── model/             # NVS 设置、全局状态、宠物档案（pet_profile.h）、电量模型、AOD 策略
│   ├── net/               # WiFiManager Captive Portal 配网、MQTT 客户端与 JSON 协议
│   └── ui/                # 4-bpp 字体引擎、三套主题调色板与 7 页 UI（OCEAN / TIDE / 值班簿）
├── assets/pets/
│   ├── nova/              # 诺瓦 24 动作 .nva 包（CC BY-NC-SA 4.0）
│   └── clawd/             # Clawd 24 动作 .nva 包与 manifest.json（MIT）
├── host-plugin/           # DSH MQTT 桥接插件：会话注入（bridge.js）、ASR（asr.js）、编排与压缩（ai.js）、ADPCM（adpcm.js）
├── deploy/mosquitto/      # Eclipse Mosquitto 2.0 Docker Compose 配置示例
├── tools/
│   ├── assets/            # 动画转换（convert_pet.py / convert_clawd.py）与机内语音生成（gen_voice.mjs）
│   ├── fonts/             # 4-bpp 字体生成脚本 (gen_aafonts.py)
│   ├── sim/               # Mac 本机 Clang PNG 模拟器（无需开发板一键出全页与全主题渲染图）
│   ├── icons/             # 图标 SVG 与 gen_icons.py（生成 src/ui/icons_data.cpp）
│   ├── asr_probe.mjs      # 用本地 wav 对拍 ASR 识别结果与耗时
│   ├── rec_receiver.mjs   # 本地收麦克风分片存 WAV
│   ├── power_probe.mjs    # 在线设备功耗与渲染帧率采样
│   ├── pio.sh             # PlatformIO 构建封装脚本
│   ├── prep_data.sh       # LittleFS .nva 与音频资产打包脚本
│   └── usb_shot.py        # 通过 USB CDC (NVSH) 抓取开发板实时屏幕截图
├── AGENTS.md              # AI / 新接手者入口（文档地图 + 命令 + 硬规则）
├── HANDOFF.md             # 交接备忘：实测数字与未修问题
└── docs/
    ├── design/            # 语音交互原型（voice-bridge-final.html）与设计稿
    ├── previews/          # 模拟器与真机截图存档
    ├── ARCHITECTURE.md    # 改动入口：代码地图 / MQTT 契约 / 坑（AI 先读这份）
    ├── CLAWD-HANDOFF.md   # Clawd 角色接入与转码规范
    ├── NOVA-BUDDY-PLAN.md # 需求与方案取舍、协议沿革
    └── upstream/          # fork 前基线文档（已废弃）
```

</details>

---

## 快速上手

### 0. 先读哪份文档

| 文档 | 用途 |
|---|---|
| [`AGENTS.md`](AGENTS.md) | 给 AI / 新接手者的入口：文档地图、常用命令、硬规则 |
| [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) | **改动入口**：代码地图、MQTT 契约、任务与资源归属、坑与影响面 |
| [`docs/CLAWD-HANDOFF.md`](docs/CLAWD-HANDOFF.md) | Clawd 角色素材映射、像素缩放与电子音接入规范 |
| [`docs/NOVA-BUDDY-PLAN.md`](docs/NOVA-BUDDY-PLAN.md) | 需求与方案取舍、协议沿革 |
| [`HANDOFF.md`](HANDOFF.md) | 最近实测数字、已知未修问题、验收路径 |
| [`docs/MOTION-CONTEXT.md`](docs/MOTION-CONTEXT.md) | 动效曲线与参数；`docs/动效细腻化任务书.md` 是专项验收标准 |
| [`docs/pet-expressiveness-plan.md`](docs/pet-expressiveness-plan.md) | 24 动作 / 16MB 分区的任务书：动作语义、镜像白名单、四端对齐表 |
| [`docs/VOICE-AUDIO.md`](docs/VOICE-AUDIO.md) | 换 / 加机内语音条：本地 TTS 生成、参考音切换、响度与烧录 |

### 1. 没买开发板？先在电脑上跑一遍看看

Mac 上内置了一个零硬件的 Clang UI 模拟器，能把所有界面、主题与单测直接跑通：

```bash
# 一键把所有页面渲染成 PNG 到 tools/sim/out/
./tools/sim/run.sh

# 一条命令跑完所有回归（含电量/AOD/设置/宿主单测 + 51 项像素基线）
bash tools/check_all.sh

# 设备在线且 broker 可达时，采样实机功耗与帧率
node tools/power_probe.mjs --id D93468 --minutes 20 --tag aod-off
```

### 2. 给开发板打包资源并烧录固件

```bash
# 第一步：打包 .nva 动画等资源并上传 LittleFS 分区
./tools/prep_data.sh
./tools/pio.sh run -e waveshare-esp32s3-touch-amoled-1-8 -t uploadfs --upload-port /dev/cu.usbmodemXXXX

# 第二步：编译并烧录固件
./tools/pio.sh run -e waveshare-esp32s3-touch-amoled-1-8 -t upload --upload-port /dev/cu.usbmodemXXXX
```

> 若要使用 **Clawd** 角色，将 `assets/pets/clawd/*.nva` 放入 TF 卡 `/pets/clawd/` 目录插入卡槽即可（也支持内置 LittleFS `/pets/clawd`）。烧完开机连上设备自建热点即可配网，并填写你的 MQTT Broker 地址与端口。

### 3. 打开语音对讲与编排（按需配置 Key）

| 你想要的能力 | 怎么配 | 为什么选它 / 备注 |
|---|---|---|
| **按住说话识别（ASR）** | 环境变量 `XIAOMI_API_KEY` | 走小米 MiMo `mimo-v2.5-asr`，实测比常规 ASR 更能扛桌面低音量录音 |
| **回复读给你听（TTS）** | `MIMO_API_KEY`，或 `~/.dsh/nova-buddy/config.json` 里的 `tts.apiKey` | 走 MiMo TTS，默认元气音色「冰糖」，也支持声纹克隆 |
| **长回复压成一句话** | `~/.dsh/nova-buddy/config.json` 里的 `llm.primary` / `llm.fallback` | 顺带也负责给桌宠编摸鱼小剧本；只在回复超过 40 字宽时触发一次 |

### 4. 拉起 MQTT Broker 与主机插件

```bash
# 启动 Mosquitto MQTT Broker
docker compose -f deploy/mosquitto/docker-compose.yml up -d

# 安装 DSH 主机插件，给小屏推一包实时测试数据
cd host-plugin
npm install
node bin/nova-buddy.js test-push --id <你的6位设备ID>
```

---

## 致谢与灵感来源（Credits & Attribution）

这个小东西站在很多优秀的开源项目肩膀上长大，特此向以下项目与作者致谢：

1. **[alwinecor/clawd-stickers](https://github.com/alwinecor/clawd-stickers)**（`cc-clawd` · 克码人生 · Clawd，[`MIT`](https://github.com/alwinecor/clawd-stickers/blob/main/LICENSE) 许可）
   - 提供了 **Clawd** 像素风橘红小螃蟹角色形象与 44 套原版精灵表动画；本项目通过 [`tools/assets/convert_clawd.py`](tools/assets/convert_clawd.py) 按 `1.5× NEAREST` 像素缩放与脚底锚点对齐转换为 24 个 `NVA2` 动作包（`assets/pets/clawd/`）。
2. **[vthinkxie/claude-desktop-buddy-esp32](https://github.com/vthinkxie/claude-desktop-buddy-esp32)**（基于 [anthropics/claude-desktop-buddy](https://github.com/anthropics/claude-desktop-buddy) 移植）
   - 借鉴并继承了 Waveshare ESP32 AMOLED 系列板的硬件 HAL 驱动框架（SH8601 QSPI、FT3168、AXP2101、QMI8658、PCF85063、ES8311、TCA9554）与板级引脚抽象。
3. **[JAYcodr/dsh-modeldial-leaderboard](https://github.com/JAYcodr/dsh-modeldial-leaderboard)** 与 **[ModelDial](https://modeldial.com/)**（榜单数据协议：`CC BY 4.0`）
   - 借鉴并整合了其 ModelDial 编码模型排行榜 HTML 解析器（综合分、后端、前端、知识、审美、可维护性、耗时与花费等完整维度）。
4. **[PC2005-cloud/dsh-pet](https://github.com/PC2005-cloud/dsh-pet)** —— 诺瓦角色素材与桌宠灵魂交互
   - **角色素材（鲸鱼娘 / Nova）**：形象取自 dsh-pet，许可是 [`CC BY-NC-SA 4.0`](https://creativecommons.org/licenses/by-nc-sa/4.0/deed.zh-hans)（署名 · 非商业 · 相同方式共享）。原型「溟月」出自 B 站 [@上善无形](https://space.bilibili.com/4456176)，DeepSeek 女仆款出自 [@ZipZipPipe](https://space.bilibili.com/4168597)；出处与授权见 [dsh-pet 许可节](https://github.com/PC2005-cloud/dsh-pet#许可) 与 [形象声明](https://www.bilibili.com/opus/1247156596114456581)。
   - **交互细节**：借鉴了一次播放播完推进（`onended` / 周期门控）、触碰 Q 弹挤压曲线（`squashScale`）、`leadSec` 起脚与 `tailSec` 收脚平缓减速、`noMirror` 镜像规则、点击音效防抖节流与独立气泡计时等。
5. **[kallen-noelle/aipets](https://github.com/kallen-noelle/aipets)**
   - 借鉴了其 LLM 行为导演提示词上下文（`recentClips` 近期动作记忆与动作库语义描述）、相邻/首尾动作防重复选择器（`ClipSelector`）及互动暂停/恢复逻辑。
6. **[78/xiaozhi-esp32](https://github.com/78/xiaozhi-esp32)**
   - 参考了其 ESP32-S3 Wi-Fi `WIFI_PS_MAX_MODEM` + `listen_interval=10` 低功耗策略及音频交互经验。
7. **核心开源库与社区方案**
   - [moononournation/Arduino_GFX](https://github.com/moononournation/Arduino_GFX)（`GFX Library for Arduino @ 1.6.9`，含 Waveshare SH8601 窄窗口补丁）
   - [LVGL](https://github.com/lvgl/lvgl)（参考了其 `4-bpp` 16 级 Alpha 抗锯齿字体渲染格式思路）
   - [tzapu/WiFiManager](https://github.com/tzapu/WiFiManager)、[256dpi/arduino-mqtt](https://github.com/256dpi/arduino-mqtt)、[bblanchon/ArduinoJson](https://github.com/bblanchon/ArduinoJson)、[lewisxhe/XPowersLib](https://github.com/lewisxhe/XPowersLib)、[lewisxhe/SensorLib](https://github.com/lewisxhe/SensorLib)

## 开源许可

代码部分保留原基线仓库 [LICENSE](LICENSE) 许可条款。

- **ModelDial 排行榜数据**：遵循 `CC BY 4.0` 署名要求。
- **Clawd 角色素材（克码人生 · Clawd，含 `assets/pets/clawd/` 与衍生 `.nva` 动画包）**：来自 [alwinecor/clawd-stickers](https://github.com/alwinecor/clawd-stickers)，遵循 **`MIT`** 许可协议，再分发时须保留原作者 `alwinecor` 署名与 MIT 许可声明。
- **Nova 角色素材（鲸鱼娘，含 `assets/pets/nova/`、`data/pets/nova/` 与全部形象衍生资产）**：来自 [PC2005-cloud/dsh-pet](https://github.com/PC2005-cloud/dsh-pet)，单独适用 [`CC BY-NC-SA 4.0`](https://creativecommons.org/licenses/by-nc-sa/4.0/deed.zh-hans)（署名 · 非商业 · 相同方式共享），与代码许可分开：**包含 Nova 形象素材的整包或衍生作品不得用于商业用途**，再分发时须保留上方署名并以相同协议共享。
