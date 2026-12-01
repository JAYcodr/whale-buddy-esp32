# 性能记录（PERF-LOG）— 真机帧率怎么测、日志怎么读

> 给要读这份数据的人看：这东西解决什么麻烦、一行日志是什么意思、哪些数字别当真。
> 代码事实（模块归属、串口命令表）在 [`ARCHITECTURE.md`](ARCHITECTURE.md) 与 [`HANDOFF.md`](../HANDOFF.md) §8。

## 1. 它解决什么问题

「这页有多少帧」在真机上没法靠肉眼判断，也没法靠代码推：

- 固件是按需推帧的 —— 静态页没有内容变化时**一帧都不推**，`fps=0` 是设计而不是卡死；
- 同一个页面在插电 / 电池、自适应 / 长续航 / 灵动档下的目标帧率完全不同；
- 台架（主机模拟器）只验证画面像素，验证不了「这块 AMOLED 一帧要画多久、会不会掉帧」。

所以做法是：**设备自己跑一张清单**（主题 × 页面 × 场景 × 电源档），每格测几秒，
把这一格的统计写成一行 JSON 落到 TF 卡；事后一次取回，出矩阵报告。

好处很实际：

- 测量窗口里**零串口、零网络、零人为操作**，数字不被探针本身拖慢；
- 拔掉 USB 在电池上也能跑（日志写卡，不需要串口在线），跑完插回来取；
- 一轮 150 多格约 10 分钟，比「宿主一格一格串口驱动」快一个量级。

## 2. 一次测量是怎么走的

```
宿主                                   设备（task_ui）
perf_probe.py run ──串口一行 JSON──▶ rec start（可带 delayMs：发完就拔线）
                                      ┌ 按 perf_plan 的跑单逐格推进
                                      │  1. 切主题/浅色/电源档（只改内存）
                                      │  2. 切页面、注入手势、强制 AOD 或审批浮层
                                      │  3. 稳定 500ms（转场格 0ms）
                                      │  4. 开窗：每帧喂 Window（间隔/耗时/分支/目标帧率）
                                      │  5. 关窗：压成一行 JSON，追加写 /perf/*.jsonl
                                      └ 跑完：恢复设置、回主屏、打 REC_DONE
perf_probe.py fetch ◀──RLOG_BEGIN+原始字节+RLOG_END── /perf/*.jsonl
perf_probe.py analyze ──▶ report.md + summary.csv
```

写卡发生在**关窗之后**（下一步稳定期里），所以卡顿不会落进被测量的窗口。

## 3. 一行数据怎么读

一条行 = 一格 = 一段测量窗口。字段分五组：

| 组 | 字段 | 含义 |
|---|---|---|
| 身份 | `i` `t` `ms` `lbl` `_file` | 序号 / 相对起点毫秒 / 窗口长度 / 这一格的标签 / 来自哪个文件 |
| 状态 | `th` `lt` `pg` `tab` `pwr` `usb` `mhz` `aod` `lcd` `ap` `brt` `pet` | 主题(:0 深海 1 潮汐 2 值班簿) / 浅色 / 页面 / 设置页滚到哪组 / 电源档 / 是否插电 / CPU 频率 / AOD / 亮屏 / 审批浮层 / 背光 / 宠物 |
| 帧 | `f` `tk` `tf` `tmn` `tmx` `fps` `tps` `p50` `p95` `p99` `mx` `ov` | 推帧数 / 轮询节拍数 / 目标帧率（众数/最小/最大）/ 实测推帧率 / 轮询率 / 帧间隔分位（ms）/ 最大间隔 / **超预算帧数**（间隔 > 1.5×目标） |
| 耗时 | `u50` `u95` `umx` `uis` | 单帧「绘制 + 推屏」分位与总量（µs） |
| 负载与归因 | `ui` `dec` `heap` `psr` `br` `nva` `ar` | UI/解码忙时 % / 空闲堆 / PSRAM / 推帧分支分布 / 宠物动作分布 / 动作仲裁来源分布 |
| 可信度 | `sg` `qg` `tg` `cg` `tch` `nc` `nr` `ns` `bat` `mv` | 窗口内 state/quota/token/chat 代次增量（>0 = 被推送刷过）/ 有没有被人碰屏 / 页面内容规模 / 电量 |

两条判读口径：

- **`fps` 是「真推了多少帧」，不是「目标多少」**：静态页 `fps=0` 正常，看 `tps` 才知道轮询节拍有没有跑够 10Hz。
- **`tf` 是设备当时的目标**：`fps < tf` 才有意义；`fps≈0 且 tf=10` 多数是「这页没东西画」。

## 4. 为什么这么设计（几条踩过的坑）

1. **直方图而不是存每帧**：现有 `trace`（FlightRecorder）每帧 24 字节、容量 256 帧，60fps 只够 4.2 秒。这里按桶压缩（帧间隔 1ms/桶、推屏 200µs/桶），任意长窗口都只占 3.6KB，分位误差 ≤ 1 桶。

2. **AOD / 熄屏在跑单期间被压掉**：开跑时把 `aod` 置 0、亮屏时间拉到 600s（只改内存），否则第 30 秒整块屏幕掉进表盘，后半程数据全废。跑完恢复。

3. **不写 NVS**：主题/浅色/电源档在整轮里要切几百次，全走 `settingsMut()` 内存态，收尾一次性 `settingsSave()`。否则一轮下来擦几百次 Flash。

4. **静止格先撤惯性**：从「滑动」格切到「静止」格时，先把列表惯性、设置页拖拽动画取消掉，否则那一格的 `tf` 还是 60，等于拿滚动数据冒充静止数据。

5. **真人碰屏会被标脏**：`tch=1` 的行说明测量期间有人碰了设备，这一格建议剔除重跑；`sg/qg/tg/cg > 0` 说明窗口内宿主推了新数据（会额外触发整帧重绘）。

## 5. 命令速查

```bash
# 插电全量（约 10 分钟，跑完自动取数）
python3 tools/perf_probe.py run --mode auto --wait

# 只自检链路（只 CLAUDE、2 秒一格，约 1 分钟）
python3 tools/perf_probe.py run --mode auto --plan quick --cell-ms 2000 --wait

# 拔线电池：武装 20 秒 → 拔线 → 设备自己跑 → 插回取数
python3 tools/perf_probe.py run --mode auto --delay-ms 20000 --no-wait
python3 tools/perf_probe.py fetch --latest

# 手动记录（每 2 秒一行），随手划，可打标
python3 tools/perf_probe.py run --mode live --cell-ms 2000
python3 tools/perf_probe.py mark "翻到 chat 再划回去"
python3 tools/perf_probe.py stop

# 出报告
python3 tools/perf_probe.py analyze tools/perf/out/<run>
```

串口命令本身（不走工具也能手发）：

```
{"cmd":"rec","op":"start","mode":"auto","plan":"full|quick","cellMs":4000,"delayMs":0}
{"cmd":"rec","op":"start","mode":"live","cellMs":2000}
{"cmd":"rec","op":"stop"} / {"cmd":"rec","op":"status"} / {"cmd":"rec","op":"list"}
{"cmd":"rec","op":"dump","file":"/perf/xxx.jsonl"} / {"cmd":"rec","op":"clear","confirm":1}
{"cmd":"rec","op":"mark","note":"..."}
{"cmd":"get"} / {"cmd":"set","k":"cl_light","v":1}
```

## 6. 报告怎么读

`report.md` 五节：① 主题×页面动画实测 ② 静止场景（验证不空转）③ 电源档与供电
④ 异常榜 ⑤ 数据可信度。判读顺序建议：先看 ⑤ 有没有脏格，再看 ④ 哪些格子掉帧，
最后用 ①③ 解释原因（帧间隔分位高 = 抖动，单帧耗时长 = 画得慢）。

## 7. 已知边界

| 边界 | 说明 |
|---|---|
| HOME 没有「静止态」 | 主屏舞台宠物一直在动，`home.idle` 与 `home.anim` 数字接近是正常的 |
| RANK 在值班簿主题下不滚动 | 一屏 8 行、没有滚动，所以这一页只有静止格 |
| CHAT 的动画依赖宿主数据 | 没有聊天/录音事件时这一页基本不动，`fps≈0` 属正常 |
| 宠物影响画面成本 | 诺瓦素材在 LittleFS、克码在 TF 卡，两者解码路径不同；每行都带 `pet`，别混着比 |
| 电池格必须在拔线状态测 | 插着串口 `usbPresent` 恒为 true，自适应档必然 60fps —— 电池数字只能拔线跑 |
