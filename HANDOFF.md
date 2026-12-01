# Nova Buddy — 交接

> **更新**：2026-12-01 · `main` @ `40b70f9` · 固件 `0.6.0` · 插件 `0.3.0`
> **上一版**：2026-11-26（0.6.0 刚落地）。这一版补上：值班簿主题 + 浅色、Clawd 双宠物 + TF 通道、`app/` 与 `ui/themes/` 拆分、诊断工具与单测扩容，以及 2026-12-01 复跑的全部本地数字。
> **分工**：模块归属、MQTT 契约、不变量与影响地图 → [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md)（改代码前先读）。本文件只回答四件事：**现在能跑什么、怎么验、还有什么没修、哪些坑别再踩**。

## 0. 一句话现状

固件和宿主都在跑，**1.8 寸真机是唯一验证过的板子**；本地 18 项回归今天全绿（33 秒），100 个像素基线全中。没有已知的"坏了"的功能，未修的都是收口级：4 页没跟防烧屏偏移、值班簿还有 3 页没拆 ThemeOps、`main.cpp` 还压着 669 行主循环。

## 1. 环境与版本

| 项 | 值 |
|---|---|
| 仓库 | `/Volumes/hamelin-ssd/gemini工作区/nova-buddy`（GitHub `JAYcodr/whale-buddy-esp32`，分支 `main`） |
| HEAD | `40b70f9`（2026-11-30） |
| 固件 | `0.6.0`（`src/model/settings.h:NOVA_FW_VER`） |
| 插件 | `dsh-plugin-nova-buddy@0.3.0`；`~/.dsh/profiles/desktop/node_modules/dsh-plugin-nova-buddy` 是**指向 `host-plugin/` 的 symlink**，改完必须 ⌘Q 完全退出 DSH 再启动（ESM 模块缓存不失效） |
| DSH / Node | `0.2.2-rc.5` / `v25.9.0` |
| 设备 | Waveshare ESP32-S3 Touch AMOLED 1.8（SH8601 + FT3168），deviceId `D93468`，IP `192.168.31.219`（上次记录） |
| Broker | `mqtt://192.168.31.15:1883` |
| 其他板型 | 仓库带 1.75c / 2.16(S3) / 2.16(C6) 三块板头（逻辑画布 184×224，放大到 466/480），但**没有任何真机验证记录**，别当成已验证 |

## 2. 本地验收现状（2026-12-01 复跑）

```bash
bash tools/check_all.sh          # PASS 18/18 · 33s
bash tools/sim/check.sh          # sim baseline OK (100 cases)
cd host-plugin && node --test    # 68 tests
```

明细：`proto 322 · battery 1082 · aod 529 · settings 17 · geom 16407 · easing 59 · policy 52 · motion 9 · junit 68 · baseline 100/100`。

- 基线 100 = **51 个 OCEAN/TIDE 老 case + 49 个值班簿/浅色 case**。改值班簿时老主题那 51 个必须逐字节不变。
- 真机侧今天**没有**复测：下面 §7 的功耗、帧率、AOD 数字都标了原始日期，别当成 12-01 的数据。

## 3. 本轮做了什么（11-27 → 12-01，41 个提交；下表只列主干）

| 主题 | 提交 | 一句话 |
|---|---|---|
| 值班簿主题（CLAUDE） | `7752235` … `40b70f9` | v2.1 落地：底盘 → Token 砖堆页 → 主屏 + 审批接管 → 四页仪表群（Quota/Rank/Detail/Chat）→ 设置页配色；`claudeLight` 浅色模式 |
| 主题拆分 | `6438043` `8ee0d91` `8b864c8` `23ab826` | RANK / SETTINGS / CHAT / TOKENS / HOME 拆进 `ui/themes/{ocean,tide,claude}/`，用 `ThemeOps` 函数表分派 |
| 应用层拆分 | `1569d2c` `398fc91` | `main.cpp` 瘦身 → `app/{serial_cmd,power_fsm,action_dispatch,input_router,choreo_runner,render_loop}` + `pet_runtime.h` |
| Clawd 双宠物 | `6dac765` | 第二只宠物：24 个 `.nva` 走 TF 卡、档案表 `pet_profile.h`、镜像白名单、专属电子音效、宿主按宠物分支剧本与播报 |
| 诊断 | `98f3389` | Flight Recorder（定长环形帧记录，串口导出）+ 串口手势注入（swipe/hold）+ 状态机纯模块单测 |
| 测试 | `17de258` `f92e25b` | 推屏几何 / 缓动 / fetchers 单测接入总回归；动效时间轴探针 `motion_probe` |
| 修复 | `85ef952` `44d66ad` `2c13524` `ab74a77` | 聊天草稿 52 汉字截断（#22）、短音听不见（功放建立 150ms）、USB_IDLE 误显示放电倒计时（#18）、ASR 等待放宽到 20s（#19） |
| 工具 | `ec67021` `3f87474` | sim `--no-png` / `--only` 加速；`ref_diff.py` 参考图差异比对 |

> Issue 状态：#1–#5 早已关闭（见旧版记录）；#18 / #19 / #22 / #23 均已由上述提交修掉；#26 / #27 是这两个修复与架构治理的 PR，已合入。仓库内没有"仍开着"的 issue 记录。

## 4. 链路现状

**最后一次真机全链路实测是 2026-11-26 之前**。本轮改的是 UI 层与调度层，协议字段只多了一个 `prefs.pet`，所以链路结论沿用，但请把它当"历史结论"而不是今天复测过的。

| 方向 | 主题 | 节奏 / 语义 |
|---|---|---|
| 上行 | `hello` | 连接时发、retain，带 `hello{id,fw,w,h,fps,ip,pwr,aod,onSrc,offSrc}` + `prefs{snd,tts,quiet,choreo,pet}`；断线由 LWT 发 `{"online":false}` |
| 上行 | `up` | `decision` / `stat`（默认 30s）/ `prefs` / `sync` / `pwr` / `chat_send` / `chat_tts` |
| 上行 | `mic/start` `mic/chunk` `mic/end` | 每次录音；片 = 6B 头 + 2048B PCM |
| 下行 | `state` `sessions` | 事件驱动；同内容 5s 不重发、最短间隔 400ms；retain |
| 下行 | `quota` | 连接 / 5min / `sync`；retain |
| 下行 | `rank` | 6h TTL；retain |
| 下行 | `tokens` | 60s，内容不变不发；retain |
| 下行 | `time` | 30s 心跳 + hello 后补推；QoS0、retain |
| 下行 | `approval` `approval_end` `choreo` `tts` `chat` `mic_ack` | **都不 retain**（重连重放会出幽灵弹窗 / 旧剧本 / 旧语音） |

三条新增支线（本轮前后陆续通的）：

- **语音看板**：mic 分片 → 宿主重组 → MiMo ASR → `chat{asr}` 草稿 → `chat_send` → `sessionController.prompt` → `chat{delivery}` 回执 → 摘要播报。
- **TTS**：MiMo TTS → NVAD ADPCM → 1800B/片 → 设备 PSRAM 累积 → `hwPlayAdpcmOwned`；单条上限 98304B。
- **Clawd 音效**：不走 `.adp` 语音条，走 `sfx_table.json` 合成的 8-bit 电子音（`sfxPlayClawdReaction` / `sfxPlayClawdEvent`），按宠物切换。

## 5. 已知未修 / 待办

| # | 事项 | 证据 / 现状 | 建议 |
|---|---|---|---|
| 1 | 4 页没跟防烧屏偏移 | `check_all` 的 lint 警告（只警告不失败）：`page_chat` / `page_rank` / `page_settings` / `page_tokens` —— 这四个文件里 `burnOffset` 出现 0 次，其它页都有 | 把绘制坐标接上 `burnOffsetX/Y(st.burnInStep)`，浮层与 AP 页同样要接 |
| 2 | 值班簿还有 3 页没拆 ThemeOps | `page_quota` / `page_detail` / `page_approval` 仍是页面内 `isClaudeTheme()` 分支 | 照 HOME/TOKENS 的拆法收口，拆之前改视觉就在页面文件里改 |
| 3 | `main.cpp` 669 行 | `src/app/` 已拆出 6 个模块，但 `task_ui` 主循环还在一处 | 继续把循环体往 `app/` 拆；`check_all` 只拦 `app/` 单文件 >500 行 |
| 4 | 另外三块板未真机验 | 仓库无验证记录 | 上板前先跑 `bash tools/test_display_geom.sh`，再看 letterbox 有没有黑边/越界 |
| 5 | AOD 拔电头 30 分钟偶发掉回主屏 | 2026-11-23 观察，之后 1 小时稳态未复现，成因未定位（疑似拔电瞬间的 PEK/触摸伪事件） | 下次插电用 `{"cmd":"statrate","ms":5000}` 长时间观察 |
| 6 | 文档滞后 | `README.md` 还写「51 项像素基线」；`docs/design/值班簿-落地交接.md` §2 还写"三套渲染内联"（已拆） | 改到哪顺手更新；架构事实以 `docs/ARCHITECTURE.md` 为准 |
| 7 | 旧主题不删 | 用户 2026-11-30 明确否决删除（`97f409f` 已被 `afc9219` revert） | 别提案删 OCEAN/TIDE；它们是回滚路径 |

## 6. 别踩回去的坑

### 插件侧（host-plugin）

1. **监听必须带 `{ global: true }`**：`session/event`、`session/disposed`、`approval/request` 按 agent scope 路由，profile 根作用域的监听会被 cordis 过滤掉。
2. **`ctx.tokenMeter` 要在派发路径外求值**：回调里直接访问会抛 `cannot get property "tokenMeter" without inject`，异常被吞成一条 warn，表现是「事件到了但桥接没执行」。要 `export const inject = ['tokenMeter']` + apply 里取一次存变量。
3. **改完必须 ⌘Q 完全退出 DSH**：ESM 模块缓存不因改文件失效。
4. **换宠物要清按宠物的缓存**：`prefs.pet` 变化时 `bridge.js` 会清 `choreoPayload` / `recentAnims` / `recentMood` / `chatHistories` 并立即重编剧本。新增任何"跟着宠物走"的缓存，都要挂进这个清理口，否则会拿诺瓦的剧本和人设套给克码。

### 协议侧

5. **`err` 只能是字面量 `true`**：ArduinoJson 7 实测 `doc["err"] | false` 对 `{"err":1}`、`{"err":"true"}`、`{"err":{...}}` 一律求值 **0**；异常原文必须走平级 `errMsg`。
6. **`state.msg` 里别出现「异常」二字**：`proto.cpp` 有 `strstr(st.msg, "异常")` 兜底判错，正常消息带这两个字会误报。
7. **聊天正文 300B 是硬上限**：超了整条拒绝、不截断（`NOVA_CHAT_TEXT_MAX`）。草稿超限时屏上会标 `chatDraftTruncated` 并禁用发送。

### TTS / ASR

8. **单条上限 98304B ≈ 12.3 秒 ≈ 43–55 汉字**，超了 `applyTtsChunk` 直接 `free + return false`，**整条静默丢弃、无提示**。播报文本进合成前必须 `clipForTts(≤40 显示宽)`。
9. **`force:true` 会跳过 4 秒节流**，必须配 `ttsDedupHit`（30s 窗口），否则连续异常语音串成一片。
10. **ASR 两端超时是配套的**：宿主 15s、设备等 20s（`NOVA_REC_ASR_TIMEOUT_MS`，#19）。只改一头会让设备先报"识别超时"。

### 配网侧

11. **「重新配网」要先 `s_wm->disconnect()` 再开 portal**：主循环里有 `if (wifiUp && s_portalActive) stopConfigPortal();`，STA 连着时 `wifiUp` 恒 true，portal 起来下一轮就被自己关掉——表现是「点了没反应」。**错误修法**：`WiFi.disconnect(true,false)` + `WIFI_AP_STA` → 真机 panic。
12. **二维码静区要自己留 4 模块**（ISO 18004）：组件自带 `print_console` 只留 border=2，扫不出。另：`max_qrcode_version` 只影响 calloc 大小，不影响实际版本。

### UI / 渲染

13. **浮层必须禁局部重绘**：AOD、审批、配网、HOME 异常浮层展开，四类都要把局部路径关掉。现在统一由 `model/frame_policy.h` 收口（`animPage/tokensPage/p4Page`），**新增任何 `pageXxxDrawStage` 局部路径，条件里都要带这些闸**。历史事故：停在鲸群页进表盘，鱼群按 AOD 的 4fps 继续往表盘上画。
14. **绘制与命中必须共用同一个矩形函数**（含 `burnOffset`）：两边各算一次迟早差一格，按钮点歪。
15. **测试数据别用太理想的**：码头会话名宽度写死 108px 的 bug，被「修渲染管线」这种短标题完美绕过；模拟器用例已改用「issue 核查与复盘」。
16. **改值班簿别动老主题分支**：OCEAN/TIDE 的 51 个 page case 哈希必须与改动前逐字节一致，改完用 `git diff` 比一下 baseline 里非 claude 的行。
17. **新页面不许出现裸 `368`/`448`**：屏参只在 `src/boards/`，页面只认 `UI_W/UI_H/UI_SAFE_*`；`check_all.sh` 会拦。

### 音频

18. **短音听不见**（`44d66ad`）：功放建立时间固定 150ms，点击音闸门要跟**实际音效长度**走，不能按固定阈值放行。现场调：`{"cmd":"sfxdiag","pa":1}` 强制开 PA、`{"cmd":"tone","f0":1000,"ms":60}` 试音。

### 宠物与资产

19. **TF 卡串口写必须分片**：设备 USB-Serial/JTAG 的接收队列只有 256 字节，`sdput` 一行 base64 一超就被截断、命令静默消失。用 `tools/stage_tf_pet.py`（默认 640B 块 / 120B 片 / 22ms 间隔）；**任何一块失败要整文件重来**，否则 `FILE_APPEND` 会把重复片段追加进去、`parsePack` 判非法。
20. **Clawd 缺卡不能崩**：`app::resolveActivePetRoot()` 按 TF → LittleFS → 回落 nova，缺资产时主屏弹一句提示就继续跑。
21. **六处动作枚举同序、只许追加**：`nva.h` / `nva.cpp:ANIM_NAMES` / `proto.cpp:kAnimNames` / `ai.js:VALID_ANIMS` / `themes/home_shared.h:kDemoTags` / `pet_profile.h:AnimIdx`。

### 电源 / 充电

22. `hwBattery()` 只读缓存，别再往里加 I2C 读取。
23. 库仑计（0xA4）已开但**未校准**，只写进 state 给设置页看，不参与百分比计算。
24. TS/NTC 的 JEITA 保护**没开**，温度用 PMU die 温度并偏保守，别当电池温度。
25. **没设** `setLowBatShutdownThreshold()`（`power.cpp:273` 有注释说明原因）：它按未校准的 gauge SOC 触发，可能在 3.7V 就硬关机；低电锚点交给模型（3.4V/10s → 0%）。
26. 到上限停充后**拔插才重新武装**，显示值会停在 90，不会自己掉到 86 再充。
27. **充电使能位跨复位保持**：`0x18 bit1` 不会因 ESP32 重启恢复，必须由 `hwPowerInit()` 显式 `enableCellbatteryCharge()`，否则永远不充。
28. **上限 100% 不能当「在 100 停充」**：`pct >= limit` 会让满电触发停充、AXP 到不了 DONE；`chargeGovernorStep()` 里 `limitPct >= 100` 直接清 latch。
29. **首帧 rawPct**：CV/DONE 阶段也要算 OCV 表值，否则开机 `rawPct=0`，满电包从 0 按 1%/s 爬（实测刷完机显示 10%）。
30. `battPct` 变化触发的全屏重绘有限流（5% 桶或 15s），别删，否则充电时整屏推。

### AOD 侧

31. **AOD 期间任何 `nvaSetState` 都要跳过**，否则宠物被状态机改成 WAITING/IDLE（第一次上真机就是站着睡）。
32. **电池熄屏与 AOD 的边界**：`aod::shouldScreenOff()` 里只要 `canUseAod()` 为真就不熄屏（常开且电量 >10% 时由 AOD 接管），否则按 `batSleepSec` 熄屏；插电时永不熄屏。两边都要满足才能「插电常亮 / 电池进表盘」，改一头就会把表盘熄掉或把电耗干。
33. **DIN 92 没有冒号**，`--:--` 会落到 fallback 字体；没时间就整块换文字提示。
34. **别把宿主 `run/wait` 塞回闲置判定**：那是"有没有任务"，不是"有没有人"；5 小时长任务会让屏亮一整天。
35. **退场机不许跳过**：到闲置阈值后要先等当前动作播完（DRAINING ≤15s）→ 哈欠（≤10.5s）→ 进 AOD，硬切会把动作掐一半。验收：`{"cmd":"aodidle","sec":30}` 后静置 40 秒。
36. `stat` 载荷缓冲 320B，加字段记得一起看。

### 设置页（0.5.1 起；行表已搬到 `model/`）

- **两张表一起改**：`src/model/settings_menu.h:kRows` 决定页面上的分组/顺序/行名/控件类型/选项集（当前 **6 组 25 行** = 6 个组标题 + 19 个设置项）；`src/model/settings.h:kSettings` 决定 NVS 键、默认值、取值域、是否随 `prefs` 上宿主。加一个设置项＝两边各加一条，只加一边会「读不到」或「没入口」。
- **亮度 / 音量是滑块**：拖动时只改 `settingsMut()` 内存（`page_settings.cpp` 里直接写 `cfg.brightPct/soundPct`），**松手才发一次 `UiAction`** 落 NVS 并播 `SETTING_OK`；副作用（`pwr.bright.invalidate()`、`netPublishPrefs()`）在 `app/action_dispatch.cpp` 的 `handleAction` 里。别改成每个 pointermove 都 `settingsSave()`，一秒几十次写会磨 flash。
- **亮度存储换过格式**：NVS `brt` 从 0–4 档改成 20–100 百分比，迁移只在 `settingsLoad()`（`raw<=4 → 20+raw*20`），写路径一律写新格式；`hwDisplayBrightness(pct)` 把 20–100 线性映射到面板 50–255（20% 对齐老固件最暗档）。
- **AOD 封顶也换了单位**：`aod::brightnessPct(userPct, nightCap, night)`，封顶线 `kCap1Pct=39 / kCap2Pct=59`（对应老 1 档 / 2 档）。
- **恢复默认**：`settingsRestoreDefaults()` 遍历 `kSettings` 回 `def` 并落盘；配网信息（`brokerHost/brokerPort`）不在表里，保持不动。
- **别踩回去**：
  1. 列表会压 header —— 绘制没有裁剪，滚到中间时最上面那行会画进顶栏。主题实现里是**先画列表、最后画 header** 把它盖住（`page_settings_ocean.cpp:drawListOcean` 就是 `drawList()` 后 `drawHeader()`），顺序别倒；局部推屏只推 `pageSettingsListRect()`。
  2. 设置页**不吃垂直 swipe**：`nav.onSwipe` 对 SETTINGS 直接返回空动作，垂直手势归列表滚动，返回走左上箭头 / Key1。
  3. 串口 `tap` / `page` 都算一次交互（`g_pendingInteract`）：不刷新 `lastInteractMs` 的话，切到设置页几十秒后就被 AOD 接管，串口调试一直看到表盘。
  4. `page` 命令的设置页参数是 4 个跳转点（滚到对应组，不是 tab）：`settings` 顶部、`settings_aod`/`settings_display` 熄屏显示、`settings_sound`/`settings_adv` 声音、`settings_batt`/`settings_power` 电池。
  5. 滑块不要自己 `settingsSave()`：绕过 `handleAction` 会漏掉背光缓存失效和 `prefs` 上报。

## 7. 测试与实测数字

### 命令矩阵

| 目的 | 命令 | 覆盖 | 耗时（2026-12-01 实测） |
|---|---|---|---|
| 总回归 | `bash tools/check_all.sh` | 14 个 run_step + 4 个门禁 | 33s |
| 像素基线 | `bash tools/sim/check.sh` | 100 个 case（`--no-png` 只比 manifest） | 9.6s |
| 出图 | `bash tools/sim/run.sh` → `tools/sim/out/` | **109 张 PNG** + manifest | 9.4s |
| 参考图比对 | `python3 tools/sim/ref_diff.py` | 设计稿 vs 出图，差异率 + 行列热点 | 按图数 |
| 动效探针 | `bash tools/sim/motion_probe.sh` | 缓动曲线逐帧采样（不截图） | 计入门禁 |
| 协议载荷 | `node tools/verify_state_payload.mjs` | 下行 12 主题的字段契约 | 0.1s |
| 宿主单测 | `cd host-plugin && node --test` | 7 个测试文件、68 个用例 | 8.7s |
| 纯逻辑单测 | `bash tools/test_{battery,aod,proto,settings,display_geom,motion_easing,runtime_policies}.sh` | 策略/几何/缓动/电量 | 合计 7.2s |
| 固件编译 | `bash tools/pio.sh run -e waveshare-esp32s3-touch-amoled-1-8` | 1.8 env | 增量（改一个 .cpp）≈8s |
| 烧录 | 同上 `-t upload` | — | — |

> 编译产物（2026-12-01）：固件 **3,052,972 B**，app 分区（`no_ota_16mb.csv` 的 factory，4.0MB）用了 74%；内部 SRAM **109,500 B / 320KB**（33%）。冷编耗时未测。

> 出图的三个数别混：**109 张 PNG** 里，100 个是基线 case（其中 14 个是"只比哈希、不出整页图"的局部重绘/几何契约用例：12 个 `claude_*` + `page_home_stage_local` + `page_tokens_local`），另外 23 张是 Clawd / TIDE 的看图用例（`clawd_*`、`tide_*`），**不进基线**。

### 帧率矩阵实测（2026-12-01，插电 + 拔线电池各一趟，154 格 ×2）

设备侧跑单 + 落卡，工具 `tools/perf_probe.py`，完整报告 [`docs/PERF-REPORT-2026-12-01.md`](docs/PERF-REPORT-2026-12-01.md)。要点：

| 场景 | 插电 | 电池 | 备注 |
|---|---|---|---|
| 主屏宠物动画（三主题） | 52.5 / 56.4 / 58.5 fps | 29.6 / 29.9 / 30.0 fps | 单帧 15–16ms / 27ms（80MHz） |
| TOKENS 砖堆 | 30.0 fps | 30.0（值班簿） | 长续航档只有 13fps |
| 额度页扫光（值班簿） | 23.2 fps | 15.7 fps | 电池降到 80MHz 是主因 |
| 设置页滚动 | 6.1–23.2 fps | 16.2–18.4 fps | **单帧 37–40ms，全场最慢** |
| 横向转场 | 30.6 fps | 30.5 fps | 目标写 60，实际一帧 ~20ms |
| AOD 稳态 / 进入 | 5.0 / 6.0 fps | 2.0 / 3.4 fps | 与设计一致 |
| 审批浮层 | 30.0 fps | 30.0 fps | 单帧 ~2ms |

> 主屏比 2026-11-22 的 60fps/10.5ms 慢约 10% **已定位**：本次全程 `pet=clawd`（TF 卡解码）。
> A/B 对照（同固件同页）：克码 52.5–58.5fps / 单帧 15–16ms，诺瓦 59.6–60.0fps / 13.2ms——
> TF 卡与日志共用 SDMMC 带宽，差 8–11%。要稳 60fps 就切回诺瓦，或把 Clawd 素材搬进 LittleFS。

### AOD / 帧率实测（2026-11-22，USB 供电，0.5.0 时代，**未复测**）

| 场景 | 绘制/分钟 | UI 忙时 | 解码忙时 | 主频 | push |
|---|---|---|---|---|---|
| 插电首页 60fps | 3591 | 52–64% | 4–14% | 240MHz | 10.5ms |
| AOD（无 state 事件） | 5 | ~2% | 0% | 80MHz | 51.8ms |
| AOD（会话活动，20 条 state） | 16 | 1.9% | 0% | 80MHz | 51.8ms |

触摸唤醒：`aod=0 → brt=4, mhz=240`，即时。

### 电池实测（2026-11-23 凌晨，AOD 常开，600mAh 标称，**未复测**）

01:02 → 02:10 稳态：3920mV/69% → 3779mV/47%，斜率 **−127 mV/h、−19.7 %/h**，反推平均电流 ≈ **118 mA**；100% → 10% 约 **4.6h**，按 3.4V 截止约 **5h**。稳态 AOD 5–6 次绘制/分钟、`cpu ui 0–4%`、`dec 0%`。

- AXP2101 没有电流 ADC、库仑计未校准，pct 是 OCV 估算 —— 以上是斜率法不是电流法。
- 结论仍然是：**AOD 常开只适合插电**，默认「仅插电」是对的。

## 8. 真机调试手法

```bash
# 截图（USB CDC，Python venv 里装了 pyserial + PIL）
.venv-shot/bin/python tools/usb_shot.py --port /dev/cu.usbmodem21101 --out /tmp/x.png
```

串口命令（一行一个 JSON，`\n` 结尾；27 条 JSON 命令，另有纯文本 `shot` / `reprov` 兼容旧脚本）：

| 命令 | 作用 |
|---|---|
| `{"cmd":"stat"}` | fps / pushUs / heap / psram / mhz / 电量 / aod / tx / cpu 忙时 |
| `{"cmd":"bat"}` | pct / mv / stage / chg / limited / usb / tmp / gauge |
| `{"cmd":"batcal"}` | 电量标定参数（`{"reset":1}` 重置） |
| `{"cmd":"shot"}` | 抓一帧（USB NVSH） |
| `{"cmd":"page","page":"quota"}` | 切页：`home/quota/rank/detail/settings/tokens/chat`；设置页 4 个跳转点 `settings`(顶部) `settings_aod`(熄屏显示) `settings_sound`(声音) `settings_batt`(电池) |
| `{"cmd":"theme","v":2}` | 切主题 0/1/2（深海原版 / 深蓝潮汐 / 值班簿） |
| `{"cmd":"tap","x":184,"y":406}` | 注入点击，走 `nav.onTap` + `handleAction` 与真触屏同路径 |
| `{"cmd":"swipe","x0":320,"x1":40,"ms":180}` | 注入滑动手势（合成 DOWN→MOVE×N→UP） |
| `{"cmd":"hold","ms":800,"endY":300}` | 注入长按/上滑取消（按住说话用） |
| `{"cmd":"trans","page":"quota","dir":1}` | 直接跑一次切页转场 |
| `{"cmd":"demo","anim":3}` | 强制动画状态 0..23，`-1` 回自动 |
| `{"cmd":"pet","pet":"clawd"}` | 切宠物（`1`/`clawd` = 克码），会真的加载 idle/success/error 三个包做校验 |
| `{"cmd":"trace","ms":1500}` | Flight Recorder 采样，`ms<=0` 停止并 dump |
| `{"cmd":"aod","on":0\|1\|2}` | AOD：关 / 仅插电 / 常开（写 NVS） |
| `{"cmd":"aodidle","sec":30}` | 亮屏时间阈值（10–600s，与设置页「亮屏时间」同一个键） |
| `{"cmd":"aodforce","on":1}` | 跳过进出判定强制进 AOD（验收用） |
| `{"cmd":"statrate","ms":5000}` | `stat` 上行改密（5–300s，0 = 默认 30s） |
| `{"cmd":"pwr","profile":1}` | 功耗档 0 自适应 / 1 长续航 / 2 灵动 |
| `{"cmd":"wifi","ssid":"...","pass":"..."}` | 直接连指定 WiFi（不弹 portal） |
| `{"cmd":"reprov"}` | 进配网模式（会断网、MQTT 掉线） |
| `{"cmd":"tone","f0":1000,"ms":60,"vol":75}` | 试音（正弦/滑音） |
| `{"cmd":"sfxdiag","pa":1,"delayMs":150}` | 功放/延时诊断；`pa` 可强制开关 PA |
| `{"cmd":"sd"}` | TF 卡状态 + 列根目录 |
| `{"cmd":"sdtest"}` | 64KB 非破坏读写自检 |
| `{"cmd":"sdformat","confirm":"FAT32"}` | 格式化（**破坏性**，必须带 confirm） |
| `{"cmd":"sdmkdir","path":"/pets/x"}` | 建目录 |
| `{"cmd":"sdput","path":"/pets/x/idle.nva","append":false,"b64":"..."}` | 分片写文件（单行 ≤960B 原始字节；用 `stage_tf_pet.py` 别手搓） |
| `{"cmd":"rec","op":"start","mode":"auto","plan":"full\|quick\|tail\|trans","cellMs":4000,"delayMs":0}` | 性能记录跑单（`delayMs` = 拔线前武装）；落卡 `/perf/*.jsonl` |
| `{"cmd":"rec","op":"start","mode":"live","cellMs":2000}` | 手动记录：每 2s 一行，人随手划 |
| `{"cmd":"rec","op":"stop\|status\|list\|dump\|clear\|mark"}` | 停止 / 进度 / 列文件 / 取回（`RLOG_BEGIN..RLOG_END`）/ 清空（要 `confirm:1`）/ 打标 |
| `{"cmd":"get"}` / `{"cmd":"set","k":"cl_light","v":1}` | 16 项设置读写（崩溃后逐项恢复用） |

⚠️ **`animPage` 生效时设备走局部重绘**，MQTT 推的 state 会被宠物动画覆盖部分区域。手动验 UI 时注意：屏幕上的实时状态是插件推的，会覆盖你手动推的测试 payload。

**验 AP 页**：`wifiApMode` 是固件内部状态，MQTT 推不了，要用串口 `reprov`。

**验语音链路**：`node tools/rec_receiver.mjs`（本地收片存 WAV + 回 `mic_ack`）；识别对拍 `node tools/asr_probe.mjs`。

## 9. 防烧屏

每 30 秒 `burnInStep` 翻一格，偏移 ±2px；AOD 另有 ±3px/10min 慢漂移。**所有页面都必须跟 `burnOffsetX/Y`，包括 AP 页和浮层**。验证方法：隔 35 秒抓两帧做像素 diff，卡片/按钮都应该有位移。

现状：`page_chat` / `page_rank` / `page_settings` / `page_tokens` 四页还没跟（`check_all` 的 lint 会警告），见 §5-1。

## 10. Git 与文档约定

- 主分支 `main`；提交信息 `[修复] / [新增] / [重构] / [优化] / [设计] / [文档] / [测试] / [工具]` + 中文短句，正文写「原因 / 影响 / 验证」。
- 改视觉必须同步 `tools/sim/baseline.txt` 并在提交正文说明；没改视觉别动基线。
- 文档分工：`docs/ARCHITECTURE.md`（代码与契约）· 本文件（现状与坑）· `docs/NOVA-BUDDY-PLAN.md`（为什么）· `docs/MOTION-CONTEXT.md`（动效参数）· `docs/CLAWD-HANDOFF.md`（Clawd 素材）· `docs/VOICE-AUDIO.md`（机内语音）· `docs/design/值班簿-落地交接.md`（值班簿落地过程）。
