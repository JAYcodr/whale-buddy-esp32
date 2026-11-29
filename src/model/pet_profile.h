#pragma once
#include <stddef.h>
#include <stdint.h>

// 宠物档案：把「跟具体宠物相关的一切」集中到一张表里，纯数据 + 纯函数，
// 不依赖 Arduino / 文件系统 / 屏幕，主机单测可以直接 include。
//
// ## 为什么要有这个文件
//
// Clawd 接进来之前，宠物相关的数据散在 7 个地方：边界写死在 page_home.cpp、
// 坐标钳制在 proto.cpp 和 host ai.js 各存一份、台词 6 组数组 + 9 处三元、
// 镜像白名单一个 switch、音效 3 个函数、资产路径 main.cpp、底部文案 3 处三元。
// 加一个动作或改一句台词都要跨文件改，漏一处就是不一致。
//
// ## 新增一个宠物要改什么
//
// 只改下面 kPetProfiles 里加一行，填好：
//   - walkMaxFrameW（**唯一的尺寸常量**，其余横向边界全由它算出来）
//   - mirrorMask（哪些动作允许水平镜像翻转）
//   - quotes（nullptr = 这只宠物不说话，气泡一律不显示）
//   - assetDir / 三条提示文案
//
// ## 边界为什么只填 frameW
//
// 角色中心能走到的范围由「走动时的最大帧宽」决定：帧宽 w 时半宽是 ceil(w/2)，
// 中心最左只能到 半宽+1，最右是 stageW-半宽-1。
// Nova 走动用 crab_walk 158px → 半宽 79 → [80, 288]（与旧硬编码逐像素一致）；
// Clawd 走动用 roam 135px → 半宽 68 → [69, 299]。
namespace pet {

// 动作索引与 anim/nva.h 的 NvaAnimKey 同序（0..23）。这里用裸下标而不是
// 枚举，是为了让本文件保持零依赖：nva.h 会拉进 ui/canvas.h → Arduino_GFX。
enum AnimIdx : uint8_t {
  IDLE = 0, THINKING, WORKING, WAITING, SUCCESS, ERROR, CLICK, SLEEP, QUOTA,
  CLICK_HAPPY, CLICK_SHY, CLICK_ANGRY, CLICK_GIGGLE,
  CRAB_WALK, HAPPY_RUN, CODING, ARCHIVE,
  STRETCH, YAWN, WAKE_UP, HUM, EAT_TOKEN, BUBBLE, QUOTA_WORRY,
  ANIM_COUNT
};

// 注意：Arduino.h 有 #define bit(b)，这里必须换个名字，否则被宏展开。
constexpr uint32_t animBit(AnimIdx i) { return 1u << (uint8_t)i; }

// 台词组：每组两条轮换。kCount = 0 的组表示该角色不配这句。
struct QuotePair {
  const char* const* lines;
  uint8_t count;
};

struct Quotes {
  QuotePair wave;    // CLICK
  QuotePair happy;   // CLICK_HAPPY
  QuotePair shy;     // CLICK_SHY
  QuotePair giggle;  // CLICK_GIGGLE
  QuotePair angry;   // CLICK_ANGRY
  QuotePair wake;    // WAKE_UP
  const char* run;   // 点空白处让它跑过去
};

struct Profile {
  const char* name;          // 设置页与提示文案里的称呼
  const char* assetDirSd;    // TF 卡路径（优先）
  const char* assetDirFs;    // LittleFS 路径（回退）
  int16_t     walkMaxFrameW; // ★ 唯一的尺寸常量：走动类动作的最大帧宽
  uint32_t    mirrorMask;    // bit i = 动作 i 允许镜像（带字的动作不能翻）
  const Quotes* quotes;      // nullptr = 不说话，气泡一律不显示
  const char* idleHint;      // 待机时底栏那行
  const char* tapHint;       // 引导语：轻触舞台逗它跑
  const char* offlineHint;   // 离线时的引导语
};

// ── Nova 台词（与 page_home.cpp 的历史内容逐字一致）────────────────────
namespace nova_quotes {
constexpr const char* kWave[]   = { "在呢主人!", "随时待命哦~" };
constexpr const char* kHappy[]  = { "摸摸头充满电!", "今天也要加油!" };
constexpr const char* kShy[]    = { "突然戳我干嘛呀~", "咦，别一直盯着看!" };
constexpr const char* kGiggle[] = { "嘿嘿，好痒呀~", "哈哈，别挠啦!" };
constexpr const char* kAngry[]  = { "别老戳人家啦!", "再戳要生气咯!" };
constexpr const char* kWake[]   = { "呜哇! 没在偷懒!", "唔...醒啦主人!" };
constexpr Quotes kQuotes = {
  { kWave,   2 }, { kHappy, 2 }, { kShy, 2 },
  { kGiggle, 2 }, { kAngry, 2 }, { kWake, 2 },
  "跑过来啦~",
};
}  // namespace nova_quotes

constexpr Profile kProfiles[] = {
  // Nova：走动最大帧 crab_walk 158px → 半宽 79 → 中心 [80, 288]（与旧常量一致）。
  {
    "诺瓦",
    "/sdcard/pets/nova",
    "/pets/nova",
    158,
    animBit(IDLE) | animBit(SUCCESS) | animBit(CLICK) | animBit(SLEEP) |
        animBit(CLICK_HAPPY) | animBit(CLICK_SHY) | animBit(CLICK_GIGGLE) |
        animBit(CRAB_WALK) | animBit(HAPPY_RUN) | animBit(STRETCH) | animBit(YAWN) |
        animBit(WAKE_UP) | animBit(HUM) | animBit(BUBBLE),
    &nova_quotes::kQuotes,
    "待机摸鱼中 · 轻戳诺瓦互动",
    "轻触舞台逗诺瓦跑动 · 左右划切页",
    "点空白处让诺瓦跑过去 · 点胶囊换动作",
  },
  // Clawd：走动最大帧 roam 135px → 半宽 68 → 中心 [69, 299]。
  // 带英文像素字（hello / LGTM / HEAD / 18:00）的动作不能镜像，否则字会反。
  // quotes = nullptr：小螃蟹不说话，气泡一律不显示（要恢复只填一组 Quotes 即可）。
  {
    "Clawd",
    "/sdcard/pets/clawd",
    "/pets/clawd",
    135,
    animBit(IDLE) | animBit(CRAB_WALK) | animBit(HAPPY_RUN) |
        animBit(WAKE_UP) | animBit(HUM),
    nullptr,
    "待机摸鱼中 · 轻戳克码互动",
    "轻触舞台逗克码跑动 · 左右划切页",
    "点空白处让克码跑过去 · 点胶囊换动作",
  },
};

constexpr uint8_t kCount = (uint8_t)(sizeof(kProfiles) / sizeof(kProfiles[0]));
static_assert(kCount == 2, "PetKind 目前只有 NOVA/CLAWD 两项，加宠物要同步 settings.h");

inline const Profile& profile(uint8_t kind) {
  return kProfiles[kind < kCount ? kind : 0];
}

// ── 由 walkMaxFrameW 推导出来的横向活动范围 ────────────────────────────
// 角色以 (centerX, bottomY) 贴图，帧宽 w 时左边缘 = centerX - w/2。
// 想让它整帧留在屏内，centerX 最小是 ceil(w/2)；再各留 1px 内缩避免贴边硬切。
inline int16_t halfWidth(uint8_t kind) {
  return (int16_t)((profile(kind).walkMaxFrameW + 1) / 2);
}
inline int16_t minX(uint8_t kind, int16_t /*stageW*/) {
  // 左边只取决于宠物自身宽度，与屏宽无关（保留 stageW 参数是为了调用处对称可读）。
  return (int16_t)(halfWidth(kind) + 1);
}
inline int16_t maxX(uint8_t kind, int16_t stageW) {
  return (int16_t)(stageW - halfWidth(kind) - 1);
}

// ── 漫游停靠点：用「区间千分比」表示，换宠物自动适配范围 ──────────────
// 旧代码是写死的 {108,184,260,140,228,184}，那是按 Nova 的范围手算的；
// 改成千分比后，同样的 6 个视觉位置在两个角色上都能复现：
//   Nova  [80,288] ← {135,500,865,288,712,500}‰ → {108,184,260,140,228,184}（逐值一致）
inline int16_t permilleToX(uint8_t kind, int16_t stageW, uint16_t permille) {
  const int32_t lo = minX(kind, stageW);
  const int32_t span = (int32_t)maxX(kind, stageW) - lo;
  return (int16_t)(lo + (span * (int32_t)permille + 500) / 1000);
}

constexpr uint16_t kStopsPermille[] = { 135, 500, 865, 288, 712, 500 };
constexpr uint8_t kStopCount = (uint8_t)(sizeof(kStopsPermille) / sizeof(kStopsPermille[0]));

// 走到边缘折返时挑的反向目标区间（同样是千分比）
constexpr uint16_t kBounceLeftLoMs = 58;   // [58, 346]‰ ↔ Nova [92,152]
constexpr uint16_t kBounceLeftHiMs = 346;
constexpr uint16_t kBounceRightLoMs = 654; // [654, 942]‰ ↔ Nova [216,276]
constexpr uint16_t kBounceRightHiMs = 942;

inline int16_t bounceTarget(uint8_t kind, int16_t stageW, float curX, uint32_t seed) {
  const float span = (float)((seed * 29u) % 61u);
  const float mid = (float)((minX(kind, stageW) + maxX(kind, stageW)) / 2);
  if (curX >= mid) {
    const int16_t lo = permilleToX(kind, stageW, kBounceLeftLoMs);
    const int16_t hi = permilleToX(kind, stageW, kBounceLeftHiMs);
    return (int16_t)(lo + span * ((float)(hi - lo) / 60.0f));
  }
  const int16_t lo = permilleToX(kind, stageW, kBounceRightLoMs);
  const int16_t hi = permilleToX(kind, stageW, kBounceRightHiMs);
  return (int16_t)(lo + span * ((float)(hi - lo) / 60.0f));
}

// ── 便捷判定 ────────────────────────────────────────────────────────────
inline bool allowsMirror(uint8_t kind, uint8_t animIdx) {
  if (animIdx >= (uint8_t)ANIM_COUNT) return false;
  return (profile(kind).mirrorMask & animBit((AnimIdx)animIdx)) != 0;
}

inline bool canSpeak(uint8_t kind) { return profile(kind).quotes != nullptr; }

// 取某组台词的第 n 条；不说话的角色返回 nullptr，调用方据此跳过气泡。
inline const char* quoteLines(uint8_t kind, const char* const* lines) {
  return canSpeak(kind) ? (lines ? *lines : nullptr) : nullptr;
}

}  // namespace pet
