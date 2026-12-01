#pragma once

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "anim/nva.h"
#include "model/pet_profile.h"
#include "model/settings.h"
#include "model/state.h"
#include "ui/pages.h"
#include "ui/theme.h"

namespace ui::themes::home_shared {

constexpr int16_t STAGE_TOP    = 62;
constexpr int16_t STAGE_BOTTOM = 304;
constexpr int16_t PET_BASE_Y   = 298;

struct HomeState {
  float    petX             = 184.0f;
  float    targetX          = 184.0f;
  bool     runSpeed         = false;
  bool     userTargetLock   = false;
  bool     facingRight      = false;
  uint32_t lastStepFrame    = 0;
  uint32_t prevRoamMs       = 0;
  uint32_t walkLeadUntilMs  = 0;
  uint32_t nextRoamMs       = 8000;
  int      sparkFrames      = 0;
  int      demoAnim         = -1;
  bool     idleResting      = false;
  bool     drainHold        = false;
  uint8_t  continuousMove   = 0;

  uint32_t seenChoreoGen    = 0;
  bool     choreoArrived    = true;
  bool     choreoStepInit   = false;
  uint32_t choreoStepEnd    = 0;
  uint32_t choreoStartCycle = 0;
  int      choreoAnim       = -1;

  uint32_t squashStartMs    = 0;
  bool     squashActive     = false;
  bool     pendingSquashTap = false;

  char     bubbleBuf[64]    = "";
  uint32_t bubbleUntilMs    = 0;
  uint32_t pendingBubbleMs  = 0;

  uint32_t   comboTimes[2]  = {};
  uint8_t    comboCount     = 0;
  uint8_t    clickPoolIdx   = 0;
  NvaAnimKey lastClickKey   = NvaAnimKey::COUNT;

  int16_t  prevX0 = 72, prevY0 = 62, prevX1 = 296, prevY1 = 304;
  bool     hasPrevBox = false;
  ui::Rect prevBubbleRect{ 0, 0, 0, 0 };
  bool     prevHadBubble = false;
  uint8_t  quoteIdx = 0;
};

inline HomeState& homeState() {
  static HomeState s;
  return s;
}

inline int16_t petMinX(uint8_t kind) { return pet::minX(kind, UI_W); }
inline int16_t petMaxX(uint8_t kind) { return pet::maxX(kind, UI_W); }

// 等待回复且未在行走时，做 1200ms 周期 0..2px 轻柔浮动，避免定格像死机。
inline int16_t waitBobPx(const NovaState& st, bool walking) {
  if (walking || st.live.wait == 0 || st.approval.active) return 0;
  const float phase = (float)(st.tel.nowMs % 1200u) * (6.2831853f / 1200.0f);
  return (int16_t)lroundf(1.0f - cosf(phase));
}

inline ui::Rect dockRect(const NovaState& st) {
  const bool hasDetail = (st.live.sessTitle[0] || st.live.lastTool[0]);
  const int16_t h = hasDetail ? 88 : 80;
  return ui::Rect{ (int16_t)(20 + ui::burnOffsetX(st.tel.burnInStep)),
                   (int16_t)(428 - h + ui::burnOffsetY(st.tel.burnInStep)),
                   328, h };
}

inline bool containsCaseInsensitive(const char* haystack, const char* needle) {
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

inline bool isLocomotionAnim(int animIdx) {
  return animIdx == (int)NvaAnimKey::CRAB_WALK ||
         animIdx == (int)NvaAnimKey::HAPPY_RUN;
}

inline const char* demoTagLabel(int idx) {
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

inline void copyUtf8Safe(char* dst, size_t cap, const char* src) {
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

inline void setBubble(const char* txt, uint32_t durMs, uint32_t nowMs = 0) {
  if (!txt || !txt[0]) return;
  HomeState& hs = homeState();
  copyUtf8Safe(hs.bubbleBuf, sizeof(hs.bubbleBuf), txt);
  if (nowMs > 0) {
    hs.bubbleUntilMs = nowMs + durMs;
    hs.pendingBubbleMs = 0;
  } else {
    hs.pendingBubbleMs = durMs;
  }
}

inline float calcSquashScaleY(uint32_t nowMs) {
  HomeState& hs = homeState();
  if (!hs.squashActive) return 1.0f;
  uint32_t elapsed = nowMs - hs.squashStartMs;
  constexpr uint32_t SQ_DUR_MS = 320;
  constexpr float SQ_MIN = 0.86f;
  if (elapsed >= SQ_DUR_MS) {
    hs.squashActive = false;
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

inline bool spriteAllowsMirror(NvaAnimKey k, uint8_t petKind) {
  return pet::allowsMirror(petKind, (uint8_t)k);
}

inline void drawSpark(NovaCanvas& c, int16_t x, int16_t y, uint16_t col, int16_t size) {
  ui::aaFillCircle(c, x, y, (size >= 3) ? 2 : 1, col);
  c.drawLine(x - size - 1, y, x + size + 1, y, col);
  c.drawLine(x, y - size - 1, x, y + size + 1, col);
}

inline void drawDockDetail(NovaCanvas& c, const NovaState& st) {
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  const int16_t x = (int16_t)(20 + ox);
  const int16_t y = (int16_t)(62 + oy);
  const int16_t w = 328;
  const int16_t h = 232;

  ui::drawCard(c, x, y, w, h, rgb565(8, 12, 20), ui::COL_RED, 18);
  ui::drawText(c, ui::fontCjk16(), (int16_t)(x + 18), (int16_t)(y + 32),
               "本轮异常", ui::COL_RED, rgb565(8, 12, 20));

  if (st.live.sessTitle[0]) {
    char titleBuf[56];
    ui::fitUtf8Line(c, ui::fontCjk14(), st.live.sessTitle, w - 110, titleBuf, sizeof(titleBuf));
    ui::drawTextRight(c, ui::fontCjk14(), (int16_t)(x + w - 18), (int16_t)(y + 31),
                      titleBuf, ui::COL_DIM, rgb565(8, 12, 20));
  }

  c.drawFastHLine((int16_t)(x + 18), (int16_t)(y + 46), (int16_t)(w - 36), ui::COL_BORDER);

  ui::drawWrappedUtf8(c, ui::fontCjk14(), (int16_t)(x + 18), (int16_t)(y + 76),
                      (int16_t)(w - 36), 24, 5, st.live.errMsg, ui::COL_TEXT, rgb565(8, 12, 20));

  ui::drawTextCentered(c, ui::fontCjk14(), (int16_t)(x + w / 2), (int16_t)(y + h - 16),
                       "轻触任意处收起", ui::COL_MUTED, rgb565(8, 12, 20));
}

}  // namespace ui::themes::home_shared
