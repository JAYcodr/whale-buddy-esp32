#pragma once
// 性能记录：单格（一段测量窗口）的逐帧统计累积器。
//
// 设计约束（对齐 docs/ARCHITECTURE.md §4.3 与 HANDOFF.md §7）：
//   1. 纯逻辑：只依赖 stdint/stdio/string，可上主机单测（tools/test_perf_win.sh）；
//   2. 口径与 NovaState.tel.drawCount / stat draws 一致：一帧 = 一次「绘制 + 推屏」；
//   3. 内存定长（约 3.6KB），不随窗口长度增长——AOD 200ms/帧 与 60fps 都能装；
//   4. 分位数取桶下界，误差 ≤ 1 个桶宽（帧间隔 1ms、推屏 200µs），末尾桶是溢出桶。
//
// 为什么不用 diag::FlightRecorder：它按 24B/帧存原始样本、容量 256 帧，60fps 只够
// 4.2 秒；这里要的是「任意长窗口的统计量」，所以压成直方图。
//
// 为什么还要 tick 直方图：静态页（target 10fps）一帧都不推，fps=0 是设计；
// 但轮询节拍到底有没有跑到 10Hz 只能看 tick。两者一起才能区分「没东西画」和「卡住」。

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "model/flight_recorder.h"  // diag::FrameBranch

namespace perf {

constexpr uint16_t kBuckets      = 256;  // 直方图定长
constexpr uint16_t kIvBucketUs   = 1000; // 帧间隔/tick 间隔：1ms 一桶（0..254ms，255=溢出）
constexpr uint16_t kPushBucketUs = 200;  // 推屏耗时：200µs 一桶（0..51.0ms，255=溢出）
constexpr uint8_t  kNvaSlots     = 24;   // NvaAnimKey 0..23（六处同序，只许追加）
constexpr uint8_t  kAnimSlots    = 12;   // AnimReason 0..11
constexpr uint8_t  kBranchSlots  = 11;   // diag::FrameBranch 0..10
constexpr uint8_t  kTargetSlots  = 7;    // 60/30/15/10/5/4/2，其余并入最后一档

inline uint8_t branchSlot(uint8_t b) { return (b < kBranchSlots) ? b : 0; }

// 目标帧率分档：查表把 60/30/15/10/5/4/2 分槽，其它值落到 "other" 槽。
inline uint8_t targetSlot(uint8_t fps) {
  switch (fps) {
    case 60: return 0;
    case 30: return 1;
    case 15: return 2;
    case 10: return 3;
    case 5:  return 4;
    case 4:  return 5;
    case 2:  return 6;
    default: return kTargetSlots - 1;
  }
}

inline uint8_t targetSlotFps(uint8_t slot) {
  static const uint8_t kFps[kTargetSlots] = { 60, 30, 15, 10, 5, 4, 2 };
  return kFps[(slot < kTargetSlots) ? slot : (kTargetSlots - 1)];
}

// 一格（测量窗口）的上下文，由调用方填好后交给 Window::formatRow()。
// 字段全部是观测值，不参与任何绘制决策。
struct RowMeta {
  uint16_t index = 0;      // 第几格（0 起）
  uint32_t tMs = 0;        // 相对本次运行起点的毫秒
  char     label[28] = { 0 };
  uint8_t  theme = 0;      // UiTheme
  uint8_t  light = 0;      // 值班簿浅色
  uint8_t  page = 0;       // UiPage
  uint8_t  tab = 0xFF;     // 设置页 tab，0xFF = 非设置页
  uint8_t  power = 0;      // PowerProfile
  uint8_t  usb = 0;
  uint8_t  mhz = 0;
  uint8_t  brt = 0;
  uint8_t  aod = 0;
  uint8_t  lcd = 0;
  uint8_t  ap = 0;         // 审批浮层在屏
  uint8_t  pet = 0;        // petKind
  uint8_t  sg = 0, qg = 0, tg = 0, cg = 0;  // 窗口内 state/quota/token/chat 代次增量
  uint8_t  tch = 0;        // 窗口内检测到真人触摸
  uint8_t  nc = 0;         // 页面内容规模：额度卡数
  uint8_t  nr = 0;         // 排行行数
  uint8_t  ns = 0;         // 会话数
  uint8_t  bat = 0;
  uint16_t mv = 0;
  uint8_t  uiPct = 0;
  uint8_t  decPct = 0;
  uint32_t heap = 0;
  uint32_t psr = 0;
  char     note[40] = { 0 };
};

struct Window {
  // ── 观测累计 ──
  uint32_t frames      = 0;
  uint32_t ticks       = 0;
  uint32_t overBudget  = 0;   // 帧间隔 > 1.5× 目标间隔的帧数
  uint32_t pushSumUs   = 0;
  uint32_t bulkFrames  = 0;   // 转场等「同步批量推帧」的帧数（逐帧时间戳拿不到）
  uint32_t bulkUs      = 0;   // 这些批量帧的总耗时
  uint8_t  bulkTarget  = 0;   // 批量帧当时的目标帧率（转场恒 60）
  uint16_t pushMaxUs   = 0;
  uint32_t ivMaxUs     = 0;
  uint16_t ivHist[kBuckets]   = { 0 };
  uint16_t tickHist[kBuckets] = { 0 };
  uint16_t pushHist[kBuckets] = { 0 };
  uint16_t tfHist[kTargetSlots]   = { 0 };
  uint16_t brHist[kBranchSlots]   = { 0 };
  uint16_t nvaHist[kNvaSlots]     = { 0 };
  uint16_t animHist[kAnimSlots]   = { 0 };
  uint8_t  tfMin = 0;
  uint8_t  tfMax = 0;

  // ── 时间戳 ──
  uint32_t startUs     = 0;
  uint32_t lastFrameUs = 0;
  uint32_t lastTickUs  = 0;
  bool     hasFrame    = false;
  bool     hasTick     = false;

  void reset() { *this = Window{}; }

  // 每个主循环迭代调一次（与有没有推帧无关），用于统计轮询节拍。
  void onTick(uint32_t nowUs, uint8_t targetFps) {
    if (hasTick) histAdd(tickHist, nowUs - lastTickUs);
    hasTick = true;
    lastTickUs = nowUs;
    ticks++;
    noteTarget(targetFps);
  }

  // 只有真的推了一帧才调（与 fpsFrames++ 同点），用来看「实际推帧速率」。
  void onFrame(uint32_t nowUs, uint16_t pushUs, uint8_t branch, uint8_t targetFps,
               uint8_t nva, uint8_t anim) {
    if (hasFrame) {
      const uint32_t iv = nowUs - lastFrameUs;
      histAdd(ivHist, iv);
      if (iv > ivMaxUs) ivMaxUs = iv;
      // 超预算：目标 60fps 的预算 16.6ms，实际间隔 > 25ms 记一次。
      const uint32_t budgetUs = (targetFps > 0) ? (1000000u / targetFps) : 0u;
      if (budgetUs > 0 && (uint64_t)iv * 2u > (uint64_t)budgetUs * 3u) overBudget++;
    }
    hasFrame = true;
    lastFrameUs = nowUs;
    frames++;

    pushSumUs += pushUs;
    if (pushUs > pushMaxUs) pushMaxUs = pushUs;
    histAddPush(pushHist, pushUs);

    brHist[branchSlot(branch)]++;
    if (nva < kNvaSlots) nvaHist[nva]++;
    if (anim < kAnimSlots) animHist[anim]++;
    noteTarget(targetFps);
  }

  // 转场是「一口气同步推 N 帧」，逐帧时间戳拿不到；这里按批计入：
  // 帧数与总耗时是真的，帧间隔/单帧分位那一列对转场格不适用（报告会标注）。
  void onBulkFrames(uint32_t count, uint32_t totalUs, uint8_t branch, uint8_t targetFps) {
    if (count == 0) return;
    frames += count;
    bulkFrames += count;
    bulkUs += totalUs;
    bulkTarget = targetFps;
    pushSumUs += totalUs;
    uint32_t avg = totalUs / count;
    if (avg > 0xFFFFu) avg = 0xFFFFu;
    if ((uint16_t)avg > pushMaxUs) pushMaxUs = (uint16_t)avg;
    const uint16_t add = (uint16_t)(count > 0xFFFFu ? 0xFFFFu : count);
    if (brHist[branchSlot(branch)] <= 0xFFFFu - add) brHist[branchSlot(branch)] += add;
    const uint32_t budgetUs = (targetFps > 0) ? (1000000u / targetFps) : 0u;
    if (budgetUs > 0 && (uint64_t)avg * 2u > (uint64_t)budgetUs * 3u) overBudget += count;
    noteTarget(targetFps);
  }

  static uint32_t rateX10(uint32_t count, uint32_t spanUs) {
    if (spanUs == 0) return 0;
    return (uint32_t)(((uint64_t)count * 10000000ull) / spanUs);
  }

  // 分位数（返回桶下界；直方图空返回 0）。
  // total 只是「期望样本数」，实际以直方图内的累计为准——单帧窗口里帧间隔直方图是空的，
  // 传进来的 frames=1 不能当真样本，否则会把溢出桶当成 p50。
  static uint32_t pctOf(const uint16_t* hist, uint32_t total, uint8_t pct, uint32_t widthUs) {
    (void)total;
    uint32_t sum = 0;
    for (uint16_t i = 0; i < kBuckets; i++) sum += hist[i];
    if (sum == 0) return 0;
    uint32_t want = (uint32_t)(((uint64_t)sum * pct + 99ull) / 100ull);
    if (want == 0) want = 1;
    uint32_t acc = 0;
    for (uint16_t i = 0; i < kBuckets; i++) {
      acc += hist[i];
      if (acc >= want) return (uint32_t)i * widthUs;
    }
    return (uint32_t)(kBuckets - 1) * widthUs;
  }

  uint8_t dominantTarget() const {
    uint8_t best = 0;
    uint16_t bestN = 0;
    for (uint8_t i = 0; i < kTargetSlots; i++) {
      if (tfHist[i] > bestN) { bestN = tfHist[i]; best = i; }
    }
    return targetSlotFps(best);
  }

  // 一行的完整 JSON（含 RowMeta 的上下文）。返回长度，超容量返回 -1。
  int formatRow(char* buf, size_t cap, const RowMeta& m, uint32_t spanUs) const;

 private:
  void noteTarget(uint8_t fps) {
    tfHist[targetSlot(fps)]++;
    if (tfMin == 0 || fps < tfMin) tfMin = fps;
    if (fps > tfMax) tfMax = fps;
  }

  static void histAdd(uint16_t* hist, uint32_t valueUs) {
    uint32_t idx = valueUs / kIvBucketUs;
    if (idx >= kBuckets) idx = kBuckets - 1;
    if (hist[idx] < 0xFFFF) hist[idx]++;
  }
  static void histAddPush(uint16_t* hist, uint32_t valueUs) {
    uint32_t idx = valueUs / kPushBucketUs;
    if (idx >= kBuckets) idx = kBuckets - 1;
    if (hist[idx] < 0xFFFF) hist[idx]++;
  }
};

// 序列化用的小追加器：保证不会写出缓冲区边界。
struct JsonOut {
  char*  p;
  char*  end;
  bool   ok = true;

  void addf(const char* fmt, ...) {
    if (!ok) return;
    const size_t room = (size_t)(end - p);
    if (room == 0) { ok = false; return; }
    va_list ap;
    va_start(ap, fmt);
    const int n = vsnprintf(p, room, fmt, ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= room) { ok = false; p = end; return; }
    p += n;
  }
};

inline int Window::formatRow(char* buf, size_t cap, const RowMeta& m, uint32_t spanUs) const {
  if (!buf || cap < 64) return -1;
  JsonOut o{ buf, buf + cap - 1 };
  const uint32_t fps10  = rateX10(frames, spanUs);
  const uint32_t tick10 = rateX10(ticks, spanUs);

  o.addf("{\"i\":%u,\"t\":%lu,\"ms\":%lu,\"lbl\":\"%s\"", (unsigned)m.index,
         (unsigned long)m.tMs, (unsigned long)(spanUs / 1000u), m.label);
  o.addf(",\"th\":%u,\"lt\":%u,\"pg\":%u", (unsigned)m.theme, (unsigned)m.light,
         (unsigned)m.page);
  if (m.tab != 0xFF) o.addf(",\"tab\":%u", (unsigned)m.tab);
  o.addf(",\"pwr\":%u,\"usb\":%u,\"mhz\":%u,\"brt\":%u,\"aod\":%u,\"lcd\":%u,\"ap\":%u,\"pet\":%u",
         (unsigned)m.power, (unsigned)m.usb, (unsigned)m.mhz, (unsigned)m.brt,
         (unsigned)m.aod, (unsigned)m.lcd, (unsigned)m.ap, (unsigned)m.pet);
  o.addf(",\"f\":%lu,\"tk\":%lu,\"tf\":%u,\"tmn\":%u,\"tmx\":%u",
         (unsigned long)frames, (unsigned long)ticks, (unsigned)dominantTarget(),
         (unsigned)tfMin, (unsigned)tfMax);
  o.addf(",\"fps\":%lu.%lu,\"tps\":%lu.%lu", (unsigned long)(fps10 / 10u),
         (unsigned long)(fps10 % 10u), (unsigned long)(tick10 / 10u),
         (unsigned long)(tick10 % 10u));
  o.addf(",\"p50\":%lu,\"p95\":%lu,\"p99\":%lu,\"mx\":%lu,\"ov\":%lu",
         (unsigned long)(pctOf(ivHist, frames, 50, kIvBucketUs) / 1000u),
         (unsigned long)(pctOf(ivHist, frames, 95, kIvBucketUs) / 1000u),
         (unsigned long)(pctOf(ivHist, frames, 99, kIvBucketUs) / 1000u),
         (unsigned long)(ivMaxUs / 1000u), (unsigned long)overBudget);
  o.addf(",\"bf\":%lu,\"bus\":%lu,\"btf\":%u", (unsigned long)bulkFrames,
         (unsigned long)bulkUs, (unsigned)bulkTarget);
  o.addf(",\"u50\":%lu,\"u95\":%lu,\"umx\":%lu,\"uis\":%lu",
         (unsigned long)pctOf(pushHist, frames, 50, kPushBucketUs),
         (unsigned long)pctOf(pushHist, frames, 95, kPushBucketUs),
         (unsigned long)pushMaxUs, (unsigned long)pushSumUs);
  o.addf(",\"ui\":%u,\"dec\":%u,\"heap\":%lu,\"psr\":%lu", (unsigned)m.uiPct,
         (unsigned)m.decPct, (unsigned long)m.heap, (unsigned long)m.psr);

  // 分支/NVA/仲裁分布：只写非零项，省体积也便于人眼扫。
  o.addf(",\"br\":{");
  bool first = true;
  for (uint8_t i = 0; i < kBranchSlots; i++) {
    if (brHist[i] == 0) continue;
    o.addf("%s\"%s\":%u", first ? "" : ",", diag::frameBranchName(i), (unsigned)brHist[i]);
    first = false;
  }
  o.addf("},\"nva\":{");
  first = true;
  for (uint8_t i = 0; i < kNvaSlots; i++) {
    if (nvaHist[i] == 0) continue;
    o.addf("%s\"%u\":%u", first ? "" : ",", (unsigned)i, (unsigned)nvaHist[i]);
    first = false;
  }
  o.addf("},\"ar\":{");
  first = true;
  for (uint8_t i = 0; i < kAnimSlots; i++) {
    if (animHist[i] == 0) continue;
    o.addf("%s\"%u\":%u", first ? "" : ",", (unsigned)i, (unsigned)animHist[i]);
    first = false;
  }
  o.addf("}");
  o.addf(",\"sg\":%u,\"qg\":%u,\"tg\":%u,\"cg\":%u,\"tch\":%u", (unsigned)m.sg,
         (unsigned)m.qg, (unsigned)m.tg, (unsigned)m.cg, (unsigned)m.tch);
  o.addf(",\"nc\":%u,\"nr\":%u,\"ns\":%u", (unsigned)m.nc, (unsigned)m.nr, (unsigned)m.ns);
  o.addf(",\"bat\":%u,\"mv\":%u", (unsigned)m.bat, (unsigned)m.mv);
  if (m.note[0]) o.addf(",\"note\":\"%s\"", m.note);
  o.addf("}\n");
  if (!o.ok) return -1;
  return (int)(o.p - buf);
}

}  // namespace perf
