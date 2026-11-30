#include "qrcode.h"
#include "ui/pages.h"
#include "anim/nva.h"
#include "model/pet_profile.h"
#include "model/aod_policy.h"
#include "ui/theme.h"
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef NOVA_HOST_SIM
#include <esp_attr.h>
#include <esp_heap_caps.h>
#endif

void drawDockDetail(NovaCanvas& c, const NovaState& st);

namespace {

constexpr ui::Rect BTN_CANCEL_PORTAL{ 94, 384, 180, 44 };  // AP 页重排后按钮下移，不压二维码
constexpr int16_t STAGE_TOP    = 62;
constexpr int16_t STAGE_BOTTOM = 304;
// 横向活动范围不再写死：由各宠物「走动时的最大帧宽」推导（见 model/pet_profile.h）。
// Nova 走动用 crab_walk 158px → 半宽 79 → [80, 288]，与旧的硬编码值逐像素一致；
// Clawd 走动用 roam 135px → 半宽 68 → [69, 299]。
inline int16_t petMinX(uint8_t kind) { return pet::minX(kind, UI_W); }
inline int16_t petMaxX(uint8_t kind) { return pet::maxX(kind, UI_W); }
constexpr int16_t PET_BASE_Y   = 298;

// ── AP 配网二维码 ────────────────────────────────────────────────────────
// 载荷是 Wi-Fi 标准格式，扫完只负责连上设备热点；家里 WiFi 与 Broker 仍走
// Captive Portal（192.168.4.1）。
//
// 用核心自带的 esp_qrcode（espressif__qrcode 0.1.0~2，随 framework 分发、
// 默认已链接，不需要 lib_deps）。三个必须注意的点：
//   1. 回调是同步的，返回前就把内部缓冲 free 了 —— 不能保存 handle，
//      也只能在这里把点阵抄出来。0.1.0~2 的 config 没有 user_data 字段，
//      Canvas 指针只能走静态变量。
//   2. 实际编码版本由载荷长度决定（27 字节 → v2 / 25 模块）；
//      max_qrcode_version 只影响 calloc 的缓冲大小，设太大只是白占堆。
//   3. 静区（quiet zone）要自己留 4 模块。组件的 print_console 只用 2，
//      照抄会扫不出。
namespace {
constexpr int kQrQuiet = 4;        // ISO 18004 要求至少 4 模块
constexpr int kQrMaxModules = 64;

struct QrBitmap {
  int  size = 0;                   // 模块数（不含静区）
  bool ready = false;
  bool mod[kQrMaxModules][kQrMaxModules] = {};
};

QrBitmap s_qr;
char     s_qrPayload[64] = "";     // 记住上次编码的载荷，变了才重建

void qrCapture(esp_qrcode_handle_t h) {
  const int n = esp_qrcode_get_size(h);
  if (n <= 0 || n > kQrMaxModules) { s_qr.ready = false; return; }
  s_qr.size = n;
  for (int y = 0; y < n; y++) {
    for (int x = 0; x < n; x++) {
      s_qr.mod[y][x] = esp_qrcode_get_module(h, x, y);
    }
  }
  s_qr.ready = true;
}

// 懒生成：只在 AP 态第一次绘制时算一次，之后只 blit。
// 不在 onApStart 里做 —— 那个回调跑在网络任务，跨任务写共享位图有撕裂风险。
void qrEnsure(const char* payload) {
  if (s_qr.ready && strcmp(s_qrPayload, payload) == 0) return;
  snprintf(s_qrPayload, sizeof(s_qrPayload), "%s", payload);
  s_qr.ready = false;

  esp_qrcode_config_t cfg = ESP_QRCODE_CONFIG_DEFAULT();
  cfg.display_func = qrCapture;
  cfg.max_qrcode_version = 4;      // 27 字节只需 v2，留到 v4 够用且省堆
  cfg.qrcode_ecc_level = ESP_QRCODE_ECC_LOW;
  if (esp_qrcode_generate(&cfg, payload) != ESP_OK) {
    s_qr.ready = false;
  }
}

// 画到白底卡片上。不做反色 —— 反色码在部分扫码器上读不出。
void qrDraw(NovaCanvas& c, int16_t cx, int16_t cy, int16_t side) {
  const uint16_t white = rgb565(255, 255, 255);
  const uint16_t black = rgb565(0, 0, 0);
  c.fillRect(cx, cy, side, side, white);
  if (!s_qr.ready) return;

  const int total = s_qr.size + kQrQuiet * 2;
  const int scale = side / total;
  if (scale < 1) return;

  // 整数缩放，非整数会让模块边缘糊掉。
  const int16_t px = (int16_t)(cx + (side - total * scale) / 2);
  const int16_t py = (int16_t)(cy + (side - total * scale) / 2);
  for (int y = 0; y < s_qr.size; y++) {
    for (int x = 0; x < s_qr.size; x++) {
      if (!s_qr.mod[y][x]) continue;
      c.fillRect((int16_t)(px + (x + kQrQuiet) * scale),
                 (int16_t)(py + (y + kQrQuiet) * scale),
                 (int16_t)scale, (int16_t)scale, black);
    }
  }
}
}  // namespace

// 主屏码头矩形：高度跟有没有会话名/工具名走，绘制与命中共用。
ui::Rect dockRect(const NovaState& st) {
  const bool hasDetail = (st.sessTitle[0] || st.lastTool[0]);
  const int16_t h = hasDetail ? 88 : 80;
  return ui::Rect{ (int16_t)(20 + ui::burnOffsetX(st.burnInStep)),
                   (int16_t)(428 - h + ui::burnOffsetY(st.burnInStep)),
                   328, h };
}

// AP 页按钮要跟防烧屏偏移一起动；绘制与命中判定共用这一个矩形，
// 两边各算一次迟早会差一格。
ui::Rect apCancelPortalRect(const NovaState& st) {
  return ui::Rect{ (int16_t)(BTN_CANCEL_PORTAL.x + ui::burnOffsetX(st.burnInStep)),
                   (int16_t)(BTN_CANCEL_PORTAL.y + ui::burnOffsetY(st.burnInStep)),
                   BTN_CANCEL_PORTAL.w, BTN_CANCEL_PORTAL.h };
}

bool containsCaseInsensitive(const char* haystack, const char* needle) {
  if (!haystack || !needle || !needle[0]) return false;
  for (; *haystack; haystack++) {
    const char* a = haystack;
    const char* b = needle;
    while (*a && *b && tolower((unsigned char)*a) == tolower((unsigned char)*b)) {
      a++;
      b++;
    }
    if (*b == '\0') return true;
  }
  return false;
}

float    s_petX             = 184.0f;
float    s_targetX          = 184.0f;
bool     s_runSpeed         = false;
bool     s_userTargetLock   = false;
bool     s_facingRight      = false;
uint32_t s_lastStepFrame    = 0;
uint32_t s_prevRoamMs       = 0;
uint32_t s_walkLeadUntilMs  = 0;
uint32_t s_nextRoamMs       = 8000;
int      s_sparkFrames      = 0;
int      s_demoAnim         = -1;  // -1 = auto
bool     s_idleResting      = false;
bool     s_drainHold        = false;
uint8_t  s_continuousMove   = 0;   // 0=none, 1=crab_walk, 2=happy_run

bool isLocomotionAnim(int animIdx) {
  return animIdx == (int)NvaAnimKey::CRAB_WALK ||
         animIdx == (int)NvaAnimKey::HAPPY_RUN;
}

// 撞到边缘折返：目标区间用千分比表达，换宠物自动适配范围。
// Nova 下折算回 [92..152] / [216..276]，与原硬编码逐值一致（见 pet_profile.h）。
float bounceOppositeTarget(float curX, uint32_t seed, uint8_t petKind) {
  return (float)pet::bounceTarget(petKind, UI_W, curX, seed);
}

#ifndef NOVA_HOST_SIM
RTC_DATA_ATTR uint32_t s_seenChoreoSig = 0;
RTC_DATA_ATTR uint8_t  s_choreoIdx     = 0;
#else
uint32_t s_seenChoreoSig    = 0;
uint8_t  s_choreoIdx        = 0;
#endif
uint32_t s_seenChoreoGen    = 0;
bool     s_choreoArrived    = true;
bool     s_choreoStepInit   = false;
uint32_t s_choreoStepEnd    = 0;

uint32_t choreoSignature(const NovaState& st) {
  uint32_t h = 2166136261u;
  auto mixBytes = [&](const void* p, size_t n) {
    const uint8_t* b = (const uint8_t*)p;
    for (size_t i = 0; i < n; i++) {
      h ^= b[i];
      h *= 16777619u;
    }
  };
  mixBytes(&st.nChoreoSteps, 1);
  mixBytes(st.choreoMood, strnlen(st.choreoMood, sizeof(st.choreoMood)));
  for (uint8_t i = 0; i < st.nChoreoSteps && i < MAX_CHOREO_STEPS; i++) {
    const ChoreoStep& s = st.choreoSteps[i];
    mixBytes(&s.x, sizeof(s.x));
    mixBytes(&s.run, sizeof(s.run));
    mixBytes(&s.anim, sizeof(s.anim));
    mixBytes(&s.durMs, sizeof(s.durMs));
    mixBytes(s.say, strnlen(s.say, sizeof(s.say)));
  }
  return h;
}

const char* demoTagLabel(int idx) {
  static constexpr const char* const kDemoTags[] = {
    "展示: 待机", "展示: 思考", "展示: 忙碌",
    "展示: 等待", "展示: 庆祝", "展示: 委屈",
    "展示: 挥手", "展示: 熟睡", "展示: 富足",
    "展示: 跃动", "展示: 害羞", "展示: 傲娇", "展示: 挠痒",
    "展示: 蟹步", "展示: 小跑", "展示: 敲码", "展示: 归档",
    "展示: 懒腰", "展示: 哈欠", "展示: 惊醒",
    "展示: 哼歌", "展示: 干饭", "展示: 冒泡", "展示: 算账",
  };
  static_assert(sizeof(kDemoTags) / sizeof(kDemoTags[0]) == (size_t)NvaAnimKey::COUNT,
                "kDemoTags 必须与 NvaAnimKey::COUNT 同步");
  const int safe = (idx >= 0) ? (idx % (int)NvaAnimKey::COUNT) : 0;
  return kDemoTags[safe];
}
uint32_t s_choreoStartCycle = 0;
int      s_choreoAnim       = -1;

uint32_t s_squashStartMs    = 0;
bool     s_squashActive     = false;
bool     s_pendingSquashTap = false;

char     s_bubbleBuf[64]    = "";
uint32_t s_bubbleUntilMs    = 0;
uint32_t s_pendingBubbleMs  = 0;

uint32_t   s_comboTimes[2]  = {};
uint8_t    s_comboCount     = 0;
uint8_t    s_clickPoolIdx   = 0;
NvaAnimKey s_lastClickKey   = NvaAnimKey::COUNT;

int16_t s_prevX0 = 72, s_prevY0 = 62, s_prevX1 = 296, s_prevY1 = 304;
bool    s_hasPrevBox = false;
ui::Rect s_prevBubbleRect{ 0, 0, 0, 0 };
bool     s_prevHadBubble = false;

uint8_t s_quoteIdx = 0;

void copyUtf8Safe(char* dst, size_t cap, const char* src) {
  if (!dst || cap == 0) return;
  dst[0] = '\0';
  if (!src || !src[0]) return;
  size_t i = 0;
  while (src[i]) {
    size_t nx = ui::nextUtf8Boundary(src, i);
    if (nx >= cap) break;
    i = nx;
  }
  memcpy(dst, src, i);
  dst[i] = '\0';
}

void setBubble(const char* txt, uint32_t durMs, uint32_t nowMs = 0) {
  if (!txt || !txt[0]) return;
  copyUtf8Safe(s_bubbleBuf, sizeof(s_bubbleBuf), txt);
  if (nowMs > 0) {
    s_bubbleUntilMs = nowMs + durMs;
    s_pendingBubbleMs = 0;
  } else {
    s_pendingBubbleMs = durMs;
  }
}

// Ported from dsh-pet/src/shared/physics/squash.ts: ease-in compress (0..0.45) + easeOutBack bounce (0.45..1).
float calcSquashScaleY(uint32_t nowMs) {
  if (!s_squashActive) return 1.0f;
  uint32_t elapsed = nowMs - s_squashStartMs;
  constexpr uint32_t SQ_DUR_MS = 320;
  constexpr float SQ_MIN = 0.86f;
  if (elapsed >= SQ_DUR_MS) {
    s_squashActive = false;
    return 1.0f;
  }
  float u = (float)elapsed / (float)SQ_DUR_MS;
  if (u < 0.45f) {
    float p = u / 0.45f;
    return 1.0f - (1.0f - SQ_MIN) * p * p;
  }
  float p = (u - 0.45f) / 0.55f;
  float pm1 = p - 1.0f;
  constexpr float c1 = 1.70158f;
  constexpr float c3 = c1 + 1.0f;
  float f = 1.0f + c3 * pm1 * pm1 * pm1 + c1 * pm1 * pm1;
  if (f < 0.0f) f = 0.0f;
  float sy = SQ_MIN + (1.0f - SQ_MIN) * f;
  return (sy > 1.10f) ? 1.10f : sy;
}

// 哪些动作允许水平镜像，由 pet_profile.h 的 mirrorMask 决定：
// Clawd 很多动作带英文像素字（hello/LGTM/18:00/HEAD）或 Zzz，翻了字就反了；
// Nova 只有少数带字的动作不能翻。加动作时只改表，不再改这里。
bool spriteAllowsMirror(NvaAnimKey k, uint8_t petKind) {
  return pet::allowsMirror(petKind, (uint8_t)k);
}

void drawSpark(NovaCanvas& c, int16_t x, int16_t y, uint16_t col, int16_t size) {
  ui::aaFillCircle(c, x, y, (size >= 3) ? 2 : 1, col);
  c.drawLine(x - size - 1, y, x + size + 1, y, col);
  c.drawLine(x, y - size - 1, x, y + size + 1, col);
}

void updateRoam(const NovaState& st, const NovaSettings& cfg, uint32_t frame) {
  if (frame == s_lastStepFrame) return;
  s_lastStepFrame = frame;

  if (s_pendingSquashTap) {
    s_pendingSquashTap = false;
    pageHomeTriggerSquash(st.nowMs);
  }
  if (s_pendingBubbleMs > 0) {
    s_bubbleUntilMs = st.nowMs + s_pendingBubbleMs;
    s_pendingBubbleMs = 0;
  }

  uint32_t dtMs = (s_prevRoamMs == 0 || st.nowMs <= s_prevRoamMs) ? 33u : (st.nowMs - s_prevRoamMs);
  if (dtMs > 120u) dtMs = 120u;
  s_prevRoamMs = st.nowMs;

  // 睡眠/哈欠停步闸门只看端侧真实闲置（s_idleResting）或手动 Demo 锁，
  // 绝不能反读 nvaActiveState() == SLEEP/YAWN，否则导演剧本演 sleep/yawn 时会触发自毁重进死循环。
  const bool resting = s_idleResting ||
                       s_demoAnim == (int)NvaAnimKey::SLEEP ||
                       s_demoAnim == (int)NvaAnimKey::YAWN;
  if (resting && !s_userTargetLock) {
    s_targetX = s_petX;
    s_runSpeed = false;
  }

  float diff = s_targetX - s_petX;
  float adiff = diff < 0 ? -diff : diff;
  if (adiff > 6.0f) s_facingRight = (diff > 0.0f);

  if (adiff > 1.2f) {
    if (s_walkLeadUntilMs == 0 || (int32_t)(st.nowMs - s_walkLeadUntilMs) >= 0) {
      float maxSpeedPxPerSec = s_runSpeed ? 92.0f : 38.0f;
      if (adiff < 16.0f) {
        float factor = adiff / 16.0f;
        if (factor < 0.35f) factor = 0.35f;
        maxSpeedPxPerSec *= factor;
      }
      float step = maxSpeedPxPerSec * ((float)dtMs / 1000.0f);
      if (adiff <= step) {
        s_petX = s_targetX;
        s_runSpeed = false;
        s_userTargetLock = false;
      } else {
        s_petX += (diff > 0) ? step : -step;
      }
    }
  } else {
    s_petX = s_targetX;
    s_runSpeed = false;
    s_userTargetLock = false;
  }
  if (s_petX < (float)petMinX(cfg.petKind)) s_petX = (float)petMinX(cfg.petKind);
  if (s_petX > (float)petMaxX(cfg.petKind)) s_petX = (float)petMaxX(cfg.petKind);

  if (st.choreoGen != s_seenChoreoGen) {
    s_seenChoreoGen = st.choreoGen;
    const uint32_t sig = choreoSignature(st);
    if (sig != s_seenChoreoSig) {
      s_seenChoreoSig = sig;
      s_choreoIdx = 0;
      s_choreoArrived = false;
      s_choreoStepInit = false;
      s_choreoStepEnd = 0;
    } else if (st.nChoreoSteps > 0 && s_choreoIdx >= st.nChoreoSteps) {
      s_choreoIdx = 0;
    }
  }

  // Execute LLM choreography script when enabled and in autonomous idle/patrol mode.
  // 犯困/熟睡期间（YAWN / SLEEP / AOD）必须暂停剧本推步，
  // 否则下一步 step.x / step.say 会把熟睡中的诺瓦拉起来“梦游螃蟹步”并顶着 Zzz 弹元气台词。
  if (cfg.choreoEnabled && st.nChoreoSteps > 0 && s_demoAnim < 0 && st.run == 0 && st.wait == 0 &&
      !st.approvalActive && !s_userTargetLock && !resting) {
    if (!s_choreoStepInit) {
      if (s_drainHold) {
        s_choreoAnim = -1;
        return;
      }
      if (s_choreoIdx >= st.nChoreoSteps) s_choreoIdx = 0;
      const ChoreoStep& step = st.choreoSteps[s_choreoIdx];
      const bool sleepyStep = (step.anim == (uint8_t)NvaAnimKey::SLEEP ||
                               step.anim == (uint8_t)NvaAnimKey::YAWN);
      s_targetX = sleepyStep ? s_petX : (float)step.x;
      float walkDist = fabsf(s_targetX - s_petX);
      s_runSpeed = sleepyStep ? false : step.run;
      s_choreoAnim = step.anim;
      s_walkLeadUntilMs = (walkDist > 6.0f) ? (st.nowMs + 220u) : 0;
      s_choreoArrived = (walkDist <= 1.2f);
      uint32_t dur = step.durMs >= 10000u ? step.durMs : 10000u;
      s_choreoStepEnd = st.nowMs + dur;
      s_choreoStartCycle = nvaLoopCycles();
      s_choreoStepInit = true;
      if (step.say[0]) setBubble(step.say, dur > 8500u ? 8500u : dur, st.nowMs);
      return;
    }

    float remWalk = fabsf(s_targetX - s_petX);
    if (!s_choreoArrived && remWalk <= 1.2f) {
      s_choreoArrived = true;
      const ChoreoStep& cur = st.choreoSteps[s_choreoIdx];
      uint32_t dur = cur.durMs >= 10000u ? cur.durMs : 10000u;
      s_choreoStepEnd = st.nowMs + dur;
      s_choreoStartCycle = nvaLoopCycles();
    }

    if (!s_drainHold && s_choreoArrived && (int32_t)(st.nowMs - s_choreoStepEnd) >= 0) {
      bool cycleComplete = (nvaLoopCycles() > s_choreoStartCycle);
      bool safetyExpired = ((int32_t)(st.nowMs - (s_choreoStepEnd + 5000u)) >= 0);
      if (cycleComplete || safetyExpired) {
        s_choreoIdx = (uint8_t)((s_choreoIdx + 1) % st.nChoreoSteps);
        s_choreoStepInit = false;
      }
    } else if (!s_drainHold && s_choreoArrived && isLocomotionAnim(s_choreoAnim) &&
               fabsf(s_targetX - s_petX) <= 1.2f) {
      // 跑步/螃蟹步到达目标或屏幕边缘时自动折返换向，避免原地贴墙跑。
      s_targetX = bounceOppositeTarget(s_petX, st.nowMs + frame, cfg.petKind);
      s_runSpeed = (s_choreoAnim == (int)NvaAnimKey::HAPPY_RUN);
      s_walkLeadUntilMs = 0;
    }
    return;
  }
  s_choreoAnim = -1;
  s_choreoStepInit = false;

  // 外部状态机主动播放跑步/螃蟹步（工作小插曲、Demo 预览）时，到边缘自动折返。
  if (s_continuousMove > 0 && !resting && !s_drainHold && !s_userTargetLock &&
      !st.approvalActive && st.wait == 0) {
    if (fabsf(s_targetX - s_petX) <= 1.2f) {
      s_targetX = bounceOppositeTarget(s_petX, st.nowMs + frame, cfg.petKind);
      s_runSpeed = (s_continuousMove == 2);
      s_walkLeadUntilMs = 0;
    }
    return;
  }

  // Built-in local fallback patrol when no LLM script is active.
  if (s_petX == s_targetX && (int32_t)(st.nowMs - s_nextRoamMs) >= 0 && st.wait == 0 && !st.approvalActive) {
    if (resting || s_drainHold) {
      s_nextRoamMs = st.nowMs + 12000u;
      return;
    }
    // 停靠点用千分比存（pet_profile.h 的 kStopsPermille），换宠物自动落在新范围内。
    const uint32_t idx = (st.nowMs / 13000u + st.second) % pet::kStopCount;
    s_targetX = (float)pet::permilleToX(cfg.petKind, UI_W, pet::kStopsPermille[idx]);
    s_walkLeadUntilMs = st.nowMs + 220u;
    s_runSpeed = (st.run > 0);
    s_nextRoamMs = st.nowMs + (st.run > 0 ? 13000u : 18000u);
  }
}

// ── 值班簿（CLAUDE）主屏 ──────────────────────────────────────────────
// 真值：design-preview/home.html（L 块 + drawHome / drawStage / drawLedger / drawSession）。
// 编排（漫游、点按池、挤压、nva）完全复用 OCEAN 那套，只换绘制与坐标：
// 舞台 76..296、账本 316/352、发丝线 364/416、会话 ❯ 行 384/406、页脚 433/440。
namespace hc = ui::claude;

struct HcDust {
  float    x, y, vx, vy;
  uint32_t t0;
  bool     live;
};

HcDust   s_hcDust[6];
bool     s_hcWasWalking = false;
uint32_t s_hcRng = 0x9E3779B9u;
uint32_t s_hcDecisionUntil = 0;   // 审批结论回执的显示截止
uint8_t  s_hcDecisionKind  = 0;   // 0=ok 1=warn 2=dim
const char* s_hcDecisionText = "";

inline uint16_t hcBlendOnBg(uint16_t col, float a) {
  if (a >= 1.0f) return col;
  if (a <= 0.0f) return hc::T().bg;
  return ui::blend565(hc::T().bg, col, (uint8_t)lroundf(a * 255.0f));
}

inline uint32_t hcNextRand() {
  uint32_t v = s_hcRng ? s_hcRng : 0x9E3779B9u;
  v ^= v << 13;
  v ^= v >> 17;
  v ^= v << 5;
  s_hcRng = v;
  return v;
}

inline float hcRand01() { return (float)(hcNextRand() & 0xFFFFu) / 65535.0f; }

void hcSpawnDust(float cx, float groundY, uint32_t nowMs) {
  for (int k = 0; k < 4; k++) {
    int slot = -1;
    for (int i = 0; i < 6; i++) {
      if (!s_hcDust[i].live) { slot = i; break; }
    }
    if (slot < 0) slot = k;
    HcDust& d = s_hcDust[slot];
    d.x  = cx + (hcRand01() * 26.0f - 13.0f);
    d.y  = groundY - 1.0f;
    d.vx = (hcRand01() - 0.5f) * 2.2f;
    d.vy = -hcRand01() * 1.4f - 0.5f;
    d.t0 = nowMs;
    d.live = true;
  }
}

// 眉标：状态词 + 中文 + 右侧备注（稿子里 standby/active/wait 三态；
// 固件多出的 error / local 两态沿用同一套排版）。
void hcDrawHead(NovaCanvas& c, const NovaState& st, uint32_t nowMs, int16_t ox, int16_t oy) {
  const hc::Palette& T = hc::T();
  const bool wait = (st.wait > 0);
  const bool run = (st.run > 0);
  const bool offline = !(st.wifiConnected && st.mqttConnected);

  const char* tag = "STANDBY";
  const char* zh = "待机陪伴中";
  const char* note = "本地";
  uint16_t col = T.accent;
  bool warnMark = false;
  if (wait) {
    tag = "WAIT"; zh = "等待确认"; note = ""; col = T.warn; warnMark = true;
  } else if (run) {
    tag = "ACTIVE"; zh = "敲码中"; note = st.activeModel; col = T.ok;
  } else if (st.turnError) {
    tag = "ERROR"; zh = "上轮异常"; note = ""; col = T.danger; warnMark = true;
  } else if (offline) {
    tag = "LOCAL"; zh = "本地陪伴中"; note = "离线"; col = T.accent; warnMark = true;
  }

  // 呼吸/心跳：active 缓慢呼吸、wait 心跳；都只在三角/星上，不闪文字。
  float alpha = 1.0f;
  if (warnMark) {
    alpha = 0.55f + 0.45f * fabsf(sinf((float)nowMs / 620.0f));
  } else if (run) {
    alpha = 0.72f + 0.28f * sinf((float)nowMs / 900.0f);
  }
  const uint16_t markCol = hcBlendOnBg(col, alpha);
  if (warnMark) {
    hc::warnTri(c, (int16_t)(hc::eyebrowStarX + ox), (int16_t)(hc::eyebrowStarY + oy),
                hc::eyebrowStarR, markCol);
  } else {
    hc::star(c, (int16_t)(hc::eyebrowStarX + ox), (int16_t)(hc::eyebrowStarY + oy),
             hc::eyebrowStarR, markCol);
  }
  int16_t x = (int16_t)(hc::eyebrowTextX + ox);
  ui::drawText(c, ui::fontAscii14(), x, (int16_t)(hc::eyebrowBase + oy), tag, col, T.bg);
  x = (int16_t)(x + ui::textAdvance(c, ui::fontAscii14(), tag) + hc::eyebrowSubGap);
  char zhBuf[48];
  snprintf(zhBuf, sizeof(zhBuf), "· %s", zh);
  ui::drawText(c, ui::fontCjk14(), x, (int16_t)(hc::eyebrowBase + oy), zhBuf, T.dim, T.bg);
  if (note && note[0]) {
    // 稿子是 din17：ASCII 走 Din、中文逐字回退到 Pf16，drawText 的 fallback 天然同义。
    // 备注必须按剩余宽度裁剪——真机模型名能长到 opencode-go/deepseek-v4.1-flash，
    // 不裁就会压在中文状态词上（真机截图抓到的）。
    const int16_t zhEnd = (int16_t)(x + ui::textAdvance(c, ui::fontCjk14(), zhBuf));
    const int16_t avail = (int16_t)(hc::X1 - (zhEnd + 8));
    if (avail > 24) {
      char nb[64];
      ui::fitUtf8Line(c, ui::fontAscii14(), note, avail, nb, sizeof(nb));
      hc::textRight(c, ui::fontAscii14(), (int16_t)(hc::X1 + ox), (int16_t)(hc::eyebrowBase + oy),
                    nb, T.muted, T.bg);
    }
  }
}

// 账本：运行 / 等待 / 会话 + 右侧 CTX 与 16 格 4px 砖条。
void hcDrawLedger(NovaCanvas& c, const NovaState& st, int16_t ox, int16_t oy) {
  const hc::Palette& T = hc::T();
  struct Col { int16_t x; const char* label; int val; uint16_t col; };
  const Col cols[3] = {
    { hc::X0,       "运行", st.run,  (st.run > 0)  ? T.ok   : T.muted },
    { (int16_t)(hc::X0 + 90),  "等待", st.wait, (st.wait > 0) ? T.warn : T.muted },
    { (int16_t)(hc::X0 + 180), "会话", st.sess, (st.sess > 0) ? T.ink  : T.muted },
  };
  for (int i = 0; i < 3; i++) {
    ui::drawText(c, ui::fontCjk14(), (int16_t)(cols[i].x + ox),
                 (int16_t)(hc::ledgerLabelBase + oy), cols[i].label, T.muted, T.bg);
    char num[8];
    snprintf(num, sizeof(num), "%d", cols[i].val);
    ui::drawText(c, ui::fontNum24(), (int16_t)(cols[i].x - 1 + ox),
                 (int16_t)(hc::ledgerNumBase + oy), num, cols[i].col, T.bg);
  }

  hc::textRight(c, ui::fontAscii14(), (int16_t)(hc::X1 + ox),
                (int16_t)(hc::ledgerLabelBase + oy), "CTX", T.muted, T.bg);
  const int ctx = (st.ctxPct < 0) ? 0 : (st.ctxPct > 100 ? 100 : st.ctxPct);
  char ctxNum[8];
  snprintf(ctxNum, sizeof(ctxNum), "%d", ctx);
  const uint16_t pctW = ui::textAdvance(c, ui::fontAscii14(), "%");
  hc::textRight(c, ui::fontAscii14(), (int16_t)(hc::X1 + ox),
                (int16_t)(hc::ledgerNumBase + oy), "%", T.muted, T.bg);
  hc::textRight(c, ui::fontNum24(), (int16_t)(hc::X1 - pctW - 2 + ox),
                (int16_t)(hc::ledgerNumBase + oy), ctxNum, T.ink, T.bg);

  // CTX 16 格：16×4 + 15×1 = 79px，贴 rule1 上方 5px。
  const uint16_t fill = (st.ctxPct >= 80) ? T.danger : (st.ctxPct >= 60 ? T.warn : T.ok);
  const int16_t barW = 16 * 4 + 15;
  const int16_t barX = (int16_t)(hc::X1 - barW + ox);
  const int16_t barY = (int16_t)(hc::rule1 - 5 + oy);
  const int on = (int)lroundf((float)ctx / 100.0f * 16.0f);
  for (int i = 0; i < 16; i++) {
    c.fillRect((int16_t)(barX + i * 5), barY, 4, 4, (i < on) ? fill : T.line2);
  }
}

// 会话条：标题 + ❯ 工具 + 当前动作。
void hcDrawSession(NovaCanvas& c, const NovaState& st, const NovaSettings& cfg,
                   uint32_t nowMs, int16_t ox, int16_t oy) {
  const hc::Palette& T = hc::T();

  char titleBuf[64];
  const char* title = st.sessTitle[0] ? st.sessTitle : "空闲中";
  ui::fitUtf8Line(c, ui::fontCjk14(), title, (int16_t)(hc::X1 - hc::X0), titleBuf, sizeof(titleBuf));
  ui::drawText(c, ui::fontCjk14(), (int16_t)(hc::X0 + ox), (int16_t)(hc::sessTitleBase + oy),
               titleBuf, T.ink, T.bg);

  // 回执优先：审批结论在会话行显示 1.6s（审批页会立刻关掉，回执只能落在这里）。
  const bool showDecision = (s_hcDecisionUntil != 0 && (int32_t)(s_hcDecisionUntil - nowMs) > 0);
  if (showDecision) {
    const uint16_t dcol = (s_hcDecisionKind == 0) ? T.ok : (s_hcDecisionKind == 1 ? T.warn : T.dim);
    hc::elbow(c, (int16_t)(hc::X0 + ox), (int16_t)(hc::sessMsgBase - 10 + oy), 9, dcol);
    char buf[64];
    ui::fitUtf8Line(c, ui::fontCjk14(), s_hcDecisionText, (int16_t)(hc::X1 - hc::X0 - 14),
                    buf, sizeof(buf));
    ui::drawText(c, ui::fontCjk14(), (int16_t)(hc::X0 + 12 + ox),
                 (int16_t)(hc::sessMsgBase + oy), buf, dcol, T.bg);
    return;
  }

  hc::caret(c, (int16_t)(hc::X0 + ox), (int16_t)(hc::sessMsgBase - 5 + oy), 4, T.accentInk);
  char tool[24] = "NOVA";
  if (st.lastTool[0]) {
    size_t k = 0;
    for (; st.lastTool[k] && k + 1 < sizeof(tool); k++) {
      const char ch = st.lastTool[k];
      tool[k] = (ch >= 'a' && ch <= 'z') ? (char)(ch - 32) : ch;
    }
    tool[k] = '\0';
  }
  int16_t x = (int16_t)(hc::X0 + 9 + ox);
  ui::drawText(c, ui::fontAscii14(), x, (int16_t)(hc::sessMsgBase + oy), tool, T.accentInk, T.bg);
  x = (int16_t)(x + ui::textAdvance(c, ui::fontAscii14(), tool) + 8);

  const char* msg = st.msg[0] ? st.msg : pet::profile(cfg.petKind).tapHint;
  const int16_t avail = (int16_t)(hc::X1 + ox - x);
  if (avail > 20) {
    char buf[96];
    ui::fitUtf8Line(c, ui::fontCjk14(), msg, avail, buf, sizeof(buf));
    ui::drawText(c, ui::fontCjk14(), x, (int16_t)(hc::sessMsgBase + oy), buf,
                 st.turnError ? T.danger : T.dim, T.bg);
  }
}

// 舞台：地面线 + 两端标尺 + 环绕粒子 + 微星 + 尘土 + 宠物本体。
// 只允许在返回的脏矩形里落笔（真机靠它局部推屏）。
void hcDrawStage(NovaCanvas& c, const NovaState& st, const NovaSettings& cfg, uint32_t frame,
                 int16_t* outDx, int16_t* outDy, int16_t* outDw, int16_t* outDh) {
  updateRoam(st, cfg, frame);

  const hc::Palette& T = hc::T();
  const int16_t ox = ui::burnOffsetX(st.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.burnInStep);
  const int16_t cx = (int16_t)(s_petX + 0.5f) + ox;
  const int16_t groundY = (int16_t)(hc::ground + oy);

  const float diff = s_targetX - s_petX;
  const bool walking = (diff < -1.2f || diff > 1.2f);
  if (s_hcWasWalking && !walking) hcSpawnDust((float)(s_petX + 0.5f), (float)groundY, st.nowMs);
  s_hcWasWalking = walking;
  const int16_t hop = walking ? (int16_t)(fabsf(sinf(frame * 0.28f)) * 2.0f) : 0;
  const int16_t bottomY = (int16_t)(groundY - hop);

  const int16_t sprW = nvaFrameWidth();
  const int16_t sprH = nvaFrameHeight();
  int16_t halfW = (int16_t)(sprW / 2 + 12);
  if (halfW < 88) halfW = 88;
  int16_t curX0 = (int16_t)(cx - halfW);
  int16_t curX1 = (int16_t)(cx + halfW);
  int16_t curY0 = (int16_t)(bottomY - sprH - 14);
  int16_t curY1 = groundY;   // 下沿开区间止于地平线：地平线归 chrome，局部重绘不许碰

  if (curX0 < 0) curX0 = 0;
  if (curX1 > UI_W) curX1 = UI_W;
  if (curY0 < hc::stageTop) curY0 = hc::stageTop;
  if (curY1 > groundY) curY1 = groundY;

  const int16_t uX0 = s_hasPrevBox ? (curX0 < s_prevX0 ? curX0 : s_prevX0) : 0;
  const int16_t uY0 = s_hasPrevBox ? (curY0 < s_prevY0 ? curY0 : s_prevY0) : hc::stageTop;
  const int16_t uX1 = s_hasPrevBox ? (curX1 > s_prevX1 ? curX1 : s_prevX1) : UI_W;
  const int16_t uY1 = s_hasPrevBox ? (curY1 > s_prevY1 ? curY1 : s_prevY1) : groundY;

  s_prevX0 = curX0; s_prevY0 = curY0; s_prevX1 = curX1; s_prevY1 = curY1;
  s_hasPrevBox = true;

  c.fillRect(uX0, uY0, (int16_t)(uX1 - uX0), (int16_t)(uY1 - uY0), T.bg);

  const float tSec = (float)st.nowMs * 0.001f;
  const bool busy = (st.run > 0 || st.wait > 0);
  const uint16_t sCol = (st.wait > 0) ? T.warn : (busy ? T.ok : T.accent);

  // 环绕粒子：3 颗，半径 76，纵幅 36（稿子 drawStage 的 aura）。
  for (int i = 0; i < 3; i++) {
    const float a = tSec * (busy ? 1.25f : 0.65f) + (float)i * 2.0944f;
    const int16_t px = (int16_t)((float)cx + cosf(a) * 76.0f);
    const int16_t py = (int16_t)((float)(groundY - 88) + sinf(a * 1.15f) * 36.0f);
    const float al = 0.24f + 0.28f * (0.5f + 0.5f * cosf(a * 1.7f + (float)i));
    if (px < curX0 + 2 || px > curX1 - 2 || py < curY0 + 2 || py > curY1 - 2) continue;
    ui::aaFillCircle(c, px, py, (i == 0) ? 2 : 1, hcBlendOnBg(sCol, al));
  }

  // 微星：点按本体时头顶闪一下（复用现有帧计数）。
  if (s_sparkFrames > 0) {
    const float prog = 1.0f - (float)s_sparkFrames / 24.0f;
    const int16_t sx = (int16_t)((float)cx + 48.0f);
    const int16_t sy = (int16_t)((float)(groundY - 104) - (1.0f - prog) * 8.0f);
    if (sx >= curX0 + 3 && sx <= curX1 - 3 && sy >= curY0 + 3 && sy <= curY1 - 3) {
      hc::star(c, sx, sy, 4, hcBlendOnBg(T.accent, prog > 0.35f ? 1.0f : prog / 0.35f));
    }
    s_sparkFrames--;
  }

  // 宠物本体：nva 帧 + 挤压。
  const NvaAnimKey activeState = nvaActiveState();
  const bool flipX = s_facingRight && spriteAllowsMirror(activeState, cfg.petKind);
  const float squashY = calcSquashScaleY(st.nowMs);
  if (!nvaDraw(c, cx, bottomY, flipX, squashY)) {
    ui::aaFillCircle(c, cx, (int16_t)(bottomY - 76), 36, hcBlendOnBg(sCol, 0.5f));
  }

  // 熟睡：头顶 Zzz（严格包在脏框里）。
  if (activeState == NvaAnimKey::SLEEP) {
    const float dir = flipX ? -1.0f : 1.0f;
    for (int i = 0; i < 3; i++) {
      const float u = fmodf((float)frame * 0.022f + (float)i * 0.333f, 1.0f);
      float env = (u < 0.25f) ? (u / 0.25f) : (1.0f - (u - 0.25f) / 0.75f);
      if (env < 0.08f) continue;
      const uint8_t alpha = (uint8_t)(env * 210.0f);
      const uint16_t zCol = ui::blend565(T.bg, T.accent, alpha);
      const int16_t zx = (int16_t)((float)cx + dir * (28.0f + u * 24.0f + sinf(u * 6.283f) * 3.0f))
                         - (flipX ? 10 : 0);
      const int16_t zy = (int16_t)((float)(bottomY - 116) - u * 34.0f);
      if (zx < curX0 + 2 || zx + 14 > curX1 - 2) continue;
      if (zy - 16 < curY0 + 2 || zy + 2 > curY1 - 2) continue;
      ui::drawText(c, ui::fontAscii14(), zx, zy, (u > 0.55f) ? "Z" : "z", zCol, T.bg);
    }
  }

  // 落地尘土：2x2，340ms 淡出。
  for (int i = 0; i < 6; i++) {
    HcDust& d = s_hcDust[i];
    if (!d.live) continue;
    const uint32_t age = (uint32_t)(st.nowMs - d.t0);
    if (age > 340u) { d.live = false; continue; }
    const float f = (float)age / 16.7f;
    const float a = 1.0f - (float)age / 340.0f;
    const int16_t px = (int16_t)lroundf(d.x + d.vx * f);
    const int16_t py = (int16_t)lroundf(d.y + d.vy * f + 0.08f * f * f);
    if (px < curX0 || px + 2 > curX1 || py < curY0 || py + 2 > curY1) continue;
    c.fillRect(px, py, 2, 2, hcBlendOnBg(T.accent, a));
  }

  if (outDx) *outDx = uX0;
  if (outDy) *outDy = uY0;
  if (outDw) *outDw = (int16_t)(uX1 - uX0);
  if (outDh) *outDh = (int16_t)(uY1 - uY0);
}

void drawHomeClaude(NovaCanvas& c, const NovaState& st, const NovaSettings& cfg, uint32_t frame) {
  const hc::Palette& T = hc::T();
  const int16_t ox = ui::burnOffsetX(st.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.burnInStep);
  c.fillRect(0, 0, UI_W, UI_H, T.bg);
  hc::topBar(c, st);
  hcDrawHead(c, st, st.nowMs, ox, oy);

  // 地平线 + 两端 3px 标尺脚标：静态 chrome，局部重绘永远不碰它。
  hc::hline(c, (int16_t)(hc::X0 + ox), (int16_t)(hc::ground + oy),
            (int16_t)(hc::X1 - hc::X0), T.line2);
  hc::vline(c, (int16_t)(hc::X0 + ox), (int16_t)(hc::ground - 3 + oy), 4, T.line2);
  hc::vline(c, (int16_t)(hc::X1 - 1 + ox), (int16_t)(hc::ground - 3 + oy), 4, T.line2);

  s_hasPrevBox = false;
  hcDrawStage(c, st, cfg, frame, nullptr, nullptr, nullptr, nullptr);

  hcDrawLedger(c, st, ox, oy);
  hc::hline(c, (int16_t)(hc::X0 + ox), (int16_t)(hc::rule1 + oy),
            (int16_t)(hc::X1 - hc::X0), T.line);
  hcDrawSession(c, st, cfg, st.nowMs, ox, oy);
  hc::hline(c, (int16_t)(hc::X0 + ox), (int16_t)(hc::rule2 + oy),
            (int16_t)(hc::X1 - hc::X0), T.line);
  hc::footer(c, 1, 6, hc::sigForPet(cfg.petKind), ox, oy);

  // 异常详情浮层：码头会话列表在值班簿里不画（账本只留计数），但这张卡还能用。
  if (st.dockExpanded && st.turnError && st.errMsg[0]) {
    drawDockDetail(c, st);
  }
}

}  // namespace

int pageHomeDemoOverride() {
  return s_demoAnim;
}

bool pageHomeTakeDecisionExpired(uint32_t nowMs) {
  if (s_hcDecisionUntil != 0 && (int32_t)(nowMs - s_hcDecisionUntil) >= 0) {
    s_hcDecisionUntil = 0;
    s_hcDecisionText = "";
    return true;
  }
  return false;
}

void pageHomeSetDecision(const char* text, uint8_t kind, uint32_t nowMs) {
  s_hcDecisionText = (text && text[0]) ? text : "";
  s_hcDecisionKind = kind;
  s_hcDecisionUntil = (text && text[0]) ? (nowMs + 1600u) : 0;
}

void pageHomeSetDemoOverride(int idx) {
  s_demoAnim = (idx >= 0 && idx < (int)NvaAnimKey::COUNT) ? idx : -1;
}

int pageHomeChoreoAnim() {
  return s_choreoAnim;
}

bool pageHomeIsWalking() {
  float diff = s_targetX - s_petX;
  return (diff < -1.2f || diff > 1.2f);
}

bool pageHomeIsRunning() {
  return s_runSpeed && pageHomeIsWalking();
}

NvaAnimKey pageHomeWorkAnimForTool(const char* tool) {
  if (!tool || !tool[0]) return NvaAnimKey::THINKING;
  static constexpr const char* const kCodingTools[] = {
    "edit", "write", "patch", "bash", "terminal", "cmd", "command",
    "shell", "exec", "create", "replace", "code", "apply",
  };
  for (const char* kw : kCodingTools) {
    if (containsCaseInsensitive(tool, kw)) return NvaAnimKey::CODING;
  }
  static constexpr const char* const kArchiveTools[] = {
    "read", "grep", "glob", "search", "find", "list", "fetch",
    "view", "cat", "ls", "dir", "outline", "inspect", "web",
  };
  for (const char* kw : kArchiveTools) {
    if (containsCaseInsensitive(tool, kw)) return NvaAnimKey::ARCHIVE;
  }
  return NvaAnimKey::WORKING;
}

void pageHomeTriggerSquash(uint32_t nowMs) {
  s_squashStartMs = nowMs;
  s_squashActive = true;
}

void pageHomeSetDrainHold(bool hold) {
  s_drainHold = hold;
}

void pageHomeSetContinuousMove(uint8_t mode) {
  s_continuousMove = mode;
}

void pageHomeBookmarkAdvance(const NovaState& st, bool advanceChoreo) {
  if (advanceChoreo && st.nChoreoSteps > 0 && s_choreoStepInit) {
    s_choreoIdx = (uint8_t)((s_choreoIdx + 1) % st.nChoreoSteps);
  }
  s_choreoStepInit = false;
  s_choreoAnim = -1;
  s_targetX = s_petX;
  s_runSpeed = false;
  s_userTargetLock = false;
}

uint8_t pageHomeChoreoIdx() {
  return s_choreoIdx;
}

void pageHomeShowBubble(const char* txt, uint32_t durMs, uint32_t nowMs) {
  setBubble(txt, durMs, nowMs);
}

void pageHomeTick(const NovaState& st, const NovaSettings& cfg, uint32_t frame, bool idleResting) {
  s_idleResting = idleResting;
  updateRoam(st, cfg, frame);
}

void pageHomeDrawStage(NovaCanvas& c, const NovaState& st, const NovaSettings& cfg, uint32_t frame,
                       int16_t* outX, int16_t* outY, int16_t* outW, int16_t* outH) {
  hcDrawStage(c, st, cfg, frame, outX, outY, outW, outH);
}

// 异常详情浮层。舞台区 62..304 正好能放 5 行 14px 正文，
// 用 drawWrappedUtf8 自动折行，不自己算 UTF-8 边界。
void drawDockDetail(NovaCanvas& c, const NovaState& st) {
  const int16_t ox = ui::burnOffsetX(st.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.burnInStep);
  const int16_t x = (int16_t)(20 + ox);
  const int16_t y = (int16_t)(62 + oy);
  const int16_t w = 328;
  const int16_t h = 232;

  ui::drawCard(c, x, y, w, h, rgb565(8, 12, 20), ui::COL_RED, 18);
  ui::drawText(c, ui::fontCjk16(), (int16_t)(x + 18), (int16_t)(y + 32),
               "本轮异常", ui::COL_RED, rgb565(8, 12, 20));

  if (st.sessTitle[0]) {
    char titleBuf[56];
    ui::fitUtf8Line(c, ui::fontCjk14(), st.sessTitle, w - 110, titleBuf, sizeof(titleBuf));
    ui::drawTextRight(c, ui::fontCjk14(), (int16_t)(x + w - 18), (int16_t)(y + 31),
                      titleBuf, ui::COL_DIM, rgb565(8, 12, 20));
  }

  c.drawFastHLine((int16_t)(x + 18), (int16_t)(y + 46), (int16_t)(w - 36), ui::COL_BORDER);

  ui::drawWrappedUtf8(c, ui::fontCjk14(), (int16_t)(x + 18), (int16_t)(y + 76),
                      (int16_t)(w - 36), 24, 5, st.errMsg, ui::COL_TEXT, rgb565(8, 12, 20));

  ui::drawTextCentered(c, ui::fontCjk14(), (int16_t)(x + w / 2), (int16_t)(y + h - 16),
                       "轻触任意处收起", ui::COL_MUTED, rgb565(8, 12, 20));
}

// AP 配网页：布局与二维码是验收契约（换主题也得能扫），所以保持原样不动像素。
void drawHomeAp(NovaCanvas& c, const NovaState& st) {
  c.fillScreen(ui::COL_BG);
  ui::drawTopBar(c, st, 1);

  // AP 卡片以前写死 24,80，不跟防烧屏偏移 —— 这块一屏静止几百秒，
  // 补上二维码后就是 AMOLED 最容易烧出残影的图形。这里整块跟其他页一致地偏移；
  // 命中判定（pageHomeTap / pageHomeHitRect）必须用同一个偏移，否则按钮会点歪。
  const int16_t aox = ui::burnOffsetX(st.burnInStep);
  const int16_t aoy = ui::burnOffsetY(st.burnInStep);

  // AP 页重排：一张 297px 的码塞不进原来 320×290 的三步说明卡片里，
  // 所以改成「扫码头 + 一行提示 + 按钮」。
  ui::drawCard(c, (int16_t)(24 + aox), (int16_t)(62 + aoy), 320, 378,
               ui::COL_CARD, ui::COL_AMBER, 20);
  ui::drawText(c, ui::fontCjk16(), (int16_t)(44 + aox), (int16_t)(92 + aoy),
               "扫码连热点", ui::COL_AMBER, ui::COL_CARD);

  // 载荷必须是 nopass 的 Wi-Fi 标准格式；扫码只负责连上本机热点。
  const char* ssid = st.apSsid[0] ? st.apSsid : "Nova-0000";
  char payload[64];
  snprintf(payload, sizeof(payload), "WIFI:T:nopass;S:%s;;", ssid);
  qrEnsure(payload);

  const int16_t qrSide = 216;
  const int16_t qrX = (int16_t)(24 + aox + (320 - qrSide) / 2);
  const int16_t qrY = (int16_t)(96 + aoy);
  qrDraw(c, qrX, qrY, qrSide);

  char ssidLine[64];
  snprintf(ssidLine, sizeof(ssidLine), "热点 %s · 无密码", ssid);
  ui::drawTextCentered(c, ui::fontCjk14(), (int16_t)(24 + aox + 160),
                       (int16_t)(qrY + qrSide + 26), ssidLine, ui::COL_TEXT, ui::COL_CARD);

  ui::drawTextCentered(c, ui::fontCjk14(), (int16_t)(24 + aox + 160),
                       (int16_t)(qrY + qrSide + 48),
                       "连上后访问 192.168.4.1 填 WiFi", ui::COL_DIM, ui::COL_CARD);
  ui::drawButton(c, apCancelPortalRect(st), "暂不配网", false, ui::COL_AMBER);
}

void pageHomeDraw(NovaCanvas& c, const NovaState& st, const NovaSettings& cfg, uint32_t frame) {
  if (st.wifiApMode && !st.wifiConnected) {
    drawHomeAp(c, st);
    return;
  }
  drawHomeClaude(c, st, cfg, frame);
  // 异常详情浮层：点会话行展开，铺在舞台区上——账本只留计数，完整原因靠这张卡看全。
  if (st.dockExpanded && st.turnError && st.errMsg[0]) {
    drawDockDetail(c, st);
  }
}

// ── AOD（熄屏显示）─────────────────────────────────────────────────────
// 布局按 HTML 提案 A 版、字号 92 落地：时间块在 0..236 区域居中，宠物定格在
// 242..418，底部一行状态。这里不跑动画：调用方在 AOD 期间跳过 nvaTick，
// 所以 nvaDraw 画到的是最后一帧（SLEEP 的睡觉姿势）。
void formatTokenShort(uint64_t v, char* out, size_t cap) {
  if (v >= 100000000ull) {
    snprintf(out, cap, "%.2f 亿", (double)v / 1e8);
  } else if (v >= 10000ull) {
    snprintf(out, cap, "%.0f 万", (double)v / 1e4);
  } else {
    snprintf(out, cap, "%llu", (unsigned long long)v);
  }
}

// 时间行：DIN 92 只有数字，冒号必须矢量画；"--:--" 也走同一条路径，
// 否则 ':' 会落到 20px 的 fallback 字体上，出现两个小点挤在大号破折号下面。
void drawAodTimeLine(NovaCanvas& c, const char* hh, const char* mm, int16_t baseY, int16_t ox) {
  ui::TextMetrics mh = ui::measureText(c, ui::fontNum92(), hh);
  ui::TextMetrics mm2 = ui::measureText(c, ui::fontNum92(), mm);
  const int16_t colonW = 26;
  const int16_t totalW = (int16_t)(mh.w + colonW + mm2.w);
  const int16_t x0 = (int16_t)((UI_W - totalW) / 2 + ox);
  ui::drawText(c, ui::fontNum92(), x0, baseY, hh, ui::COL_TEXT, ui::COL_BG);
  const int16_t colonX = (int16_t)(x0 + mh.w + colonW / 2);
  ui::aaFillCircle(c, colonX, (int16_t)(baseY - 52), 5, ui::COL_TEXT);
  ui::aaFillCircle(c, colonX, (int16_t)(baseY - 24), 5, ui::COL_TEXT);
  ui::drawText(c, ui::fontNum92(), (int16_t)(x0 + mh.w + colonW), baseY, mm,
               ui::COL_TEXT, ui::COL_BG);
}

int16_t s_aodPrevX0 = 100, s_aodPrevY0 = 230, s_aodPrevX1 = 268, s_aodPrevY1 = 420;
bool    s_aodHasPrevBox = false;

void pageHomeDrawAod(NovaCanvas& c, const NovaState& st, uint32_t nowMs) {
  c.fillScreen(ui::COL_BG);

  // 位移：30s 一次的 ±2px（沿用 burnInStep）+ 10 分钟一轮的 ±3px 慢漂移。
  const int16_t ox = (int16_t)(ui::burnOffsetX(st.burnInStep) + aod::driftX(nowMs));
  const int16_t oy = (int16_t)(ui::burnOffsetY(st.burnInStep) + aod::driftY(nowMs));

  // 右上：电量 + 在线点（不画顶栏时钟、不画页面圆点）。
  ui::drawBatteryIcon(c, (int16_t)(UI_SAFE_R - 4 + ox), (int16_t)(29 + oy),
                      st.battPct, st.usbPresent, st.battStage);
  const bool linked = (st.wifiConnected && st.mqttConnected);
  const uint16_t dotCol = st.wifiApMode ? ui::COL_AMBER : (linked ? ui::COL_MINT : ui::COL_RED);
  ui::aaFillCircle(c, (int16_t)(UI_SAFE_R - 64 + ox), (int16_t)(29 + oy), 3, dotCol);

  if (!st.timeValid) {
    // 没有 RTC 时不要用大号假数字（DIN 92 的 '-' 会像下划线，'--:--' 很难看）。
    ui::drawTextCentered(c, ui::fontCjk16(), (int16_t)(UI_W / 2 + ox), (int16_t)(158 + oy),
                         "时间未同步", ui::COL_DIM, ui::COL_BG);
    ui::drawTextCentered(c, ui::fontCjk14(), (int16_t)(UI_W / 2 + ox), (int16_t)(194 + oy),
                         "等待宿主校时", ui::COL_MUTED, ui::COL_BG);
  } else {
    char hh[3], mm[3];
    snprintf(hh, sizeof(hh), "%02u", (unsigned)st.hour);
    snprintf(mm, sizeof(mm), "%02u", (unsigned)st.minute);
    drawAodTimeLine(c, hh, mm, (int16_t)(150 + oy), ox);

    static const char* const kDow[7] = { "日", "一", "二", "三", "四", "五", "六" };
    char dateBuf[40];
    snprintf(dateBuf, sizeof(dateBuf), "%u月%u日 · 周%s",
             (unsigned)st.month, (unsigned)st.day, kDow[st.dow % 7]);
    ui::drawTextCentered(c, ui::fontCjk14(), (int16_t)(UI_W / 2 + ox), (int16_t)(194 + oy),
                         dateBuf, ui::COL_DIM, ui::COL_BG);
  }

  // 宠物：当前睡觉/工作中/等待帧（全屏绘制后同步脏矩形基准框）
  const int16_t cx = (int16_t)(UI_W / 2 + ox);
  const int16_t bottomY = (int16_t)(418 + oy);
  if (!nvaDraw(c, cx, bottomY, false, 1.0f)) {
    ui::aaFillCircle(c, cx, (int16_t)(400 + oy), 34, rgb565(20, 32, 52));
  }
  const int16_t hw = nvaFrameWidth() / 2 + 2;
  const int16_t fh = nvaFrameHeight();
  s_aodPrevX0 = (int16_t)(cx - hw);
  s_aodPrevX1 = (int16_t)(cx + hw);
  s_aodPrevY0 = (int16_t)(bottomY - fh - 2);
  s_aodPrevY1 = (int16_t)(bottomY + 2);
  if (s_aodPrevY0 < (int16_t)(200 + oy)) s_aodPrevY0 = (int16_t)(200 + oy);
  if (s_aodPrevY1 > (int16_t)(422 + oy)) s_aodPrevY1 = (int16_t)(422 + oy);
  s_aodHasPrevBox = true;

  // 底部状态：AOD 里 run 恒为 0，不写它。
  char today[24] = "";
  if (st.nTokenDays > 0) {
    formatTokenShort(st.tokenDays[st.nTokenDays - 1].tokens, today, sizeof(today));
  }
  char statusBuf[72];
  if (st.run > 0) {
    // 长任务期间也进 AOD，所以「还在干活」必须留在表盘上，不能只剩一个钟。
    if (today[0]) snprintf(statusBuf, sizeof(statusBuf), "运行 %u · 会话 %u · 今日 %s",
                           (unsigned)st.run, (unsigned)st.sess, today);
    else snprintf(statusBuf, sizeof(statusBuf), "运行 %u · 会话 %u",
                  (unsigned)st.run, (unsigned)st.sess);
  } else if (today[0]) {
    snprintf(statusBuf, sizeof(statusBuf), "会话 %u · 今日 %s", (unsigned)st.sess, today);
  } else {
    snprintf(statusBuf, sizeof(statusBuf), "会话 %u · 待命中", (unsigned)st.sess);
  }
  ui::drawTextCentered(c, ui::fontCjk14(), (int16_t)(UI_W / 2 + ox), (int16_t)(438 + oy),
                       statusBuf, ui::COL_MUTED, ui::COL_BG);
}

void pageHomeDrawAodPet(NovaCanvas& c, const NovaState& st, uint32_t nowMs,
                        int16_t* outDx, int16_t* outDy, int16_t* outDw, int16_t* outDh) {
  const int16_t ox = (int16_t)(ui::burnOffsetX(st.burnInStep) + aod::driftX(nowMs));
  const int16_t oy = (int16_t)(ui::burnOffsetY(st.burnInStep) + aod::driftY(nowMs));
  const int16_t cx = (int16_t)(UI_W / 2 + ox);
  const int16_t bottomY = (int16_t)(418 + oy);

  const int16_t hw = nvaFrameWidth() / 2 + 2;
  const int16_t fh = nvaFrameHeight();
  const int16_t minY = (int16_t)(200 + oy);
  const int16_t maxY = (int16_t)(422 + oy);
  int16_t curX0 = (int16_t)(cx - hw);
  int16_t curX1 = (int16_t)(cx + hw);
  int16_t curY0 = (int16_t)(bottomY - fh - 2);
  int16_t curY1 = (int16_t)(bottomY + 2);
  if (curX0 < 0) curX0 = 0;
  if (curX1 > UI_W) curX1 = UI_W;
  if (curY0 < minY) curY0 = minY;
  if (curY1 > maxY) curY1 = maxY;

  int16_t uX0 = s_aodHasPrevBox ? (curX0 < s_aodPrevX0 ? curX0 : s_aodPrevX0) : curX0;
  int16_t uY0 = s_aodHasPrevBox ? (curY0 < s_aodPrevY0 ? curY0 : s_aodPrevY0) : curY0;
  int16_t uX1 = s_aodHasPrevBox ? (curX1 > s_aodPrevX1 ? curX1 : s_aodPrevX1) : curX1;
  int16_t uY1 = s_aodHasPrevBox ? (curY1 > s_aodPrevY1 ? curY1 : s_aodPrevY1) : curY1;
  if (uX0 < 0) uX0 = 0;
  if (uX1 > UI_W) uX1 = UI_W;
  if (uY0 < minY) uY0 = minY;
  if (uY1 > maxY) uY1 = maxY;

  s_aodPrevX0 = curX0; s_aodPrevY0 = curY0; s_aodPrevX1 = curX1; s_aodPrevY1 = curY1;
  s_aodHasPrevBox = true;

  c.fillRect(uX0, uY0, (int16_t)(uX1 - uX0), (int16_t)(uY1 - uY0), ui::COL_BG);
  if (!nvaDraw(c, cx, bottomY, false, 1.0f)) {
    ui::aaFillCircle(c, cx, (int16_t)(400 + oy), 34, rgb565(20, 32, 52));
  }

  if (outDx) *outDx = uX0;
  if (outDy) *outDy = uY0;
  if (outDw) *outDw = (int16_t)(uX1 - uX0);
  if (outDh) *outDh = (int16_t)(uY1 - uY0);
}

UiAction pageHomeTap(int16_t x, int16_t y, const NovaState& st) {
  if (st.wifiApMode && !st.wifiConnected && apCancelPortalRect(st).contains(x, y)) {
    return UiAction{ UiAction::CANCEL_PORTAL, 0 };
  }

  // 详情浮层开着时，点哪都先收起，避免误触到舞台/胶囊。
  if (st.dockExpanded && st.turnError && st.errMsg[0]) {
    return UiAction{ UiAction::DOCK_TOGGLE, 0 };
  }
  // 异常时点会话行展开详情（值班簿没有码头，会话行就是入口）；非异常时这一行不拦点击。
  if (st.turnError) {
    const int16_t doy = ui::burnOffsetY(st.burnInStep);
    if (y >= (int16_t)(hc::sessTitleBase - 18 + doy) && y <= (int16_t)(hc::rule2 - 2 + doy)) {
      return UiAction{ UiAction::DOCK_TOGGLE, 0 };
    }
  }

  // Demo 动作预览仅通过串口 {"cmd":"demo","anim":N} 调试使用，避免日常误触进入。
  const int16_t stageTop = hc::stageTop;
  const int16_t stageBot = hc::ground;
  if (y >= stageTop && y <= stageBot) {
    const int16_t ox = ui::burnOffsetX(st.burnInStep);
    const int16_t oy = ui::burnOffsetY(st.burnInStep);
    int16_t curX = (int16_t)(s_petX + 0.5f) + ox;
    int16_t dx = x - curX;
    if (dx < 0) dx = -dx;
    const int16_t petHitTop = (int16_t)(hc::ground - nvaFrameHeight() - 4 + oy);
    if (dx <= 68 && y >= petHitTop) {
      s_sparkFrames = 24;
      s_pendingSquashTap = true;
      const NvaAnimKey cur = nvaActiveState();
      // 台词统一从 pet_profile.h 取：quotes == nullptr 的宠物（Clawd）自然拿不到文案，
      // 气泡就不显示；要恢复只给它填一组 Quotes 即可，这里一行都不用动。
      const uint8_t petKind = settingsGet().petKind;
      const pet::Quotes* pq = pet::profile(petKind).quotes;
      if (cur == NvaAnimKey::SLEEP || cur == NvaAnimKey::YAWN) {
        s_comboCount = 0;
        const int wakeQ = s_quoteIdx % 2;
        if (pq && pq->wake.lines) setBubble(pq->wake.lines[wakeQ], 5500u, st.nowMs);
        s_quoteIdx++;
        return UiAction{ UiAction::PET_TAP, 0, (int)NvaAnimKey::WAKE_UP, wakeQ };
      }

      uint8_t kept = 0;
      for (uint8_t i = 0; i < s_comboCount; i++) {
        if (st.nowMs >= s_comboTimes[i] && (st.nowMs - s_comboTimes[i]) <= 8000u) {
          s_comboTimes[kept++] = s_comboTimes[i];
        }
      }
      s_comboCount = kept;
      if (s_comboCount >= 2) {
        s_comboCount = 0;
        const int angryQ = s_quoteIdx % 2;
        if (pq && pq->angry.lines) setBubble(pq->angry.lines[angryQ], 6000u, st.nowMs);
        s_quoteIdx++;
        return UiAction{ UiAction::PET_TAP, 0, (int)NvaAnimKey::CLICK_ANGRY, angryQ };
      }

      s_comboTimes[s_comboCount++] = st.nowMs;
      static constexpr NvaAnimKey kClickPool[4] = {
        NvaAnimKey::CLICK,
        NvaAnimKey::CLICK_HAPPY,
        NvaAnimKey::CLICK_SHY,
        NvaAnimKey::CLICK_GIGGLE,
      };
      s_clickPoolIdx = (uint8_t)((s_clickPoolIdx + 1) % 4);
      if (kClickPool[s_clickPoolIdx] == s_lastClickKey || kClickPool[s_clickPoolIdx] == cur) {
        s_clickPoolIdx = (uint8_t)((s_clickPoolIdx + 1) % 4);
      }
      if (kClickPool[s_clickPoolIdx] == s_lastClickKey || kClickPool[s_clickPoolIdx] == cur) {
        s_clickPoolIdx = (uint8_t)((s_clickPoolIdx + 1) % 4);
      }
      const NvaAnimKey chosen = kClickPool[s_clickPoolIdx];
      s_lastClickKey = chosen;
      const int clickQ = s_quoteIdx % 2;
      const pet::QuotePair* qp = pq ? &pq->wave : nullptr;
      if (chosen == NvaAnimKey::CLICK_HAPPY) {
        qp = pq ? &pq->happy : nullptr;
      } else if (chosen == NvaAnimKey::CLICK_SHY) {
        qp = pq ? &pq->shy : nullptr;
      } else if (chosen == NvaAnimKey::CLICK_GIGGLE) {
        qp = pq ? &pq->giggle : nullptr;
      }
      s_quoteIdx++;
      if (qp && qp->lines && qp->count > 0) {
        setBubble(qp->lines[clickQ % qp->count], 6500u, st.nowMs);
      }
      return UiAction{ UiAction::PET_TAP, 0, (int)chosen, clickQ };
    }
    int16_t tx = (int16_t)(x - ox);
    const uint8_t tapKind = settingsGet().petKind;
    if (tx < petMinX(tapKind)) tx = petMinX(tapKind);
    if (tx > petMaxX(tapKind)) tx = petMaxX(tapKind);
    s_targetX = (float)tx;
    s_walkLeadUntilMs = st.nowMs;
    s_runSpeed = true;
    s_userTargetLock = true;
    s_nextRoamMs = st.nowMs + 14000u;
    {
      const pet::Quotes* rq = pet::profile(settingsGet().petKind).quotes;
      if (rq && rq->run) setBubble(rq->run, 4500u, st.nowMs);
    }
    return UiAction{ UiAction::PET_TAP, 1 };
  }

  return UiAction{};
}

bool pageHomeHitRect(int16_t x, int16_t y, const NovaState& st, const NovaSettings&, ui::Rect* out) {
  if (!out) return false;
  if (st.wifiApMode && !st.wifiConnected && apCancelPortalRect(st).contains(x, y)) {
    *out = apCancelPortalRect(st);
    return true;
  }
  return false;
}

void pageHomeOnEnter(uint32_t nowMs) {
  (void)nowMs;
  s_hasPrevBox = false;
  s_prevHadBubble = false;
}

void pageHomeOnExit() {
  s_hasPrevBox = false;
  s_prevHadBubble = false;
  s_squashActive = false;
  s_pendingSquashTap = false;
  s_sparkFrames = 0;
  s_bubbleBuf[0] = '\0';
  s_bubbleUntilMs = 0;
  s_pendingBubbleMs = 0;
}

