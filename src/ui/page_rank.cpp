#include "ui/pages.h"
#include "model/frame_policy.h"
#include "model/settings.h"
#include "ui/claude_layout.h"
#include "ui/easing.h"
#include "ui/theme.h"
#include "ui/themes/theme_ops.h"
#include <math.h>
namespace {

constexpr int16_t LIST_TOP       = 98;
constexpr int16_t LIST_BOTTOM    = 391;
constexpr int16_t ROW_H          = 54;
constexpr int16_t ROW_PITCH      = 59;
constexpr float   OVERSCROLL_MAX = 28.0f;
constexpr float   OVERSCROLL_DAMP = 0.4f;
constexpr uint32_t BOUNCE_MS     = 160;
constexpr float   FLING_DECAY    = 0.94f;
constexpr float   FLING_STOP_V   = 0.3f;
constexpr ui::Rect BTN_MODE{ 238, 63, 110, 28 };

float   s_scrollY    = 0.0f;
uint8_t s_viewMode   = 0;  // 0 = B/F/K metrics, 1 = Aesthetic/Maint/Duration/Cost
uint8_t s_lastNRows  = 0;
bool    s_hasScrolled = false;

struct TouchSample {
  int16_t  y;
  uint32_t ms;
};

TouchSample s_samples[3] = {};
uint8_t  s_sampleCount = 0;
int16_t  s_lastTouchY  = 0;
bool     s_touchActive = false;

bool     s_flinging    = false;
float    s_flingVel    = 0.0f;  // scrollY delta per 16.67ms frame
uint32_t s_lastTickMs  = 0;

bool     s_bouncing      = false;
float    s_bounceFrom    = 0.0f;
float    s_bounceTo      = 0.0f;
uint32_t s_bounceStartMs = 0;

constexpr uint32_t IDLE_NUDGE_PERIOD_MS = 5000;
constexpr uint32_t IDLE_NUDGE_DUR_MS    = 180;
uint32_t s_idleAnchorMs = 0;
int8_t   s_idleLiftPx   = 0;

bool updateIdleNudge(uint32_t nowMs, bool allowIdleNudge) {
  const bool blocked = !allowIdleNudge ||
                       (uint8_t)settingsGet().powerProfile == frame_policy::PWR_LONG_BATT ||
                       s_touchActive || s_flinging || s_bouncing || s_lastNRows == 0;
  if (blocked) {
    s_idleAnchorMs = nowMs;
    if (s_idleLiftPx != 0) {
      s_idleLiftPx = 0;
      return true;
    }
    return false;
  }
  if (s_idleAnchorMs == 0) s_idleAnchorMs = nowMs;
  const uint32_t elapsed = nowMs - s_idleAnchorMs;
  const uint32_t phase = elapsed % IDLE_NUDGE_PERIOD_MS;
  int8_t nextLift = 0;
  if (elapsed >= IDLE_NUDGE_PERIOD_MS && phase < IDLE_NUDGE_DUR_MS) {
    nextLift = (int8_t)(-lroundf(sinf((float)phase * 3.14159265f / (float)IDLE_NUDGE_DUR_MS)));
  }
  if (nextLift != s_idleLiftPx) {
    s_idleLiftPx = nextLift;
    return true;
  }
  return false;
}

int16_t maxScrollFor(uint8_t nRows) {
  const uint8_t n = (nRows > MAX_RANK_ROWS) ? (uint8_t)MAX_RANK_ROWS : nRows;
  if (ui::isClaudeTheme()) {
    if (n <= ui::claude::rkRowsMax) return 0;
    return (int16_t)(n - ui::claude::rkRowsMax) * ui::claude::rkRowH;
  }
  int16_t viewH = LIST_BOTTOM - LIST_TOP;
  int16_t totalH = (int16_t)n * ROW_PITCH - 5;
  return (totalH > viewH) ? (totalH - viewH) : 0;
}

void startBounce(float target, uint32_t ms) {
  s_flinging = false;
  s_flingVel = 0.0f;
  s_bouncing = true;
  s_bounceFrom = s_scrollY;
  s_bounceTo = target;
  s_bounceStartMs = ms;
}


}  // namespace

void pageRankResetScroll() {
  s_scrollY = 0.0f;
  s_hasScrolled = false;
  s_flinging = false;
  s_bouncing = false;
  s_flingVel = 0.0f;
  s_sampleCount = 0;
  s_touchActive = false;
  s_idleAnchorMs = 0;
  s_idleLiftPx = 0;
}

bool pageRankScrollPx(int16_t deltaY, uint8_t nRows) {
  s_lastNRows = nRows;
  s_flinging = false;
  s_bouncing = false;
  s_flingVel = 0.0f;
  float maxS = (float)maxScrollFor(nRows);
  float next = s_scrollY - (float)deltaY;
  if (next < 0.0f) next = 0.0f;
  if (next > maxS) next = maxS;
  if (next == s_scrollY) return false;
  s_scrollY = next;
  s_hasScrolled = true;
  return true;
}

void pageRankTouchDown(int16_t y, uint32_t ms) {
  s_flinging = false;
  s_bouncing = false;
  s_flingVel = 0.0f;
  s_touchActive = true;
  s_idleAnchorMs = ms;
  s_idleLiftPx = 0;
  s_lastTouchY = y;
  s_sampleCount = 1;
  s_samples[0] = { y, ms };
}

bool pageRankTouchMove(int16_t y, uint32_t ms, uint8_t nRows) {
  s_lastNRows = nRows;
  if (nRows == 0) return false;

  int16_t dy = y - s_lastTouchY;
  s_lastTouchY = y;

  if (s_sampleCount == 0 ||
      ms != s_samples[s_sampleCount - 1].ms ||
      y != s_samples[s_sampleCount - 1].y) {
    if (s_sampleCount < 3) {
      s_samples[s_sampleCount++] = { y, ms };
    } else {
      s_samples[0] = s_samples[1];
      s_samples[1] = s_samples[2];
      s_samples[2] = { y, ms };
    }
  }

  float maxS = (float)maxScrollFor(nRows);
  float prev = s_scrollY;
  float next = prev;
  float remaining = -(float)dy;

  if (remaining != 0.0f) {
    // Keep 1:0.4 mapping symmetric while inside overscroll so reversing direction feels natural.
    if (next < 0.0f) {
      if (remaining > 0.0f) {
        float fingerToZero = -next / OVERSCROLL_DAMP;
        if (remaining <= fingerToZero) {
          next += remaining * OVERSCROLL_DAMP;
          remaining = 0.0f;
        } else {
          next = 0.0f;
          remaining -= fingerToZero;
        }
      } else {
        next += remaining * OVERSCROLL_DAMP;
        remaining = 0.0f;
      }
    } else if (next > maxS) {
      if (remaining < 0.0f) {
        float fingerToMax = (next - maxS) / OVERSCROLL_DAMP;
        if (-remaining <= fingerToMax) {
          next += remaining * OVERSCROLL_DAMP;
          remaining = 0.0f;
        } else {
          next = maxS;
          remaining += fingerToMax;
        }
      } else {
        next += remaining * OVERSCROLL_DAMP;
        remaining = 0.0f;
      }
    }

    if (remaining != 0.0f) {
      float cand = next + remaining;
      if (cand < 0.0f) {
        next = cand * OVERSCROLL_DAMP;
      } else if (cand > maxS) {
        next = maxS + (cand - maxS) * OVERSCROLL_DAMP;
      } else {
        next = cand;
      }
    }
  }

  if (next < -OVERSCROLL_MAX) next = -OVERSCROLL_MAX;
  if (next > maxS + OVERSCROLL_MAX) next = maxS + OVERSCROLL_MAX;

  if (fabsf(next - prev) < 0.01f) return false;
  s_scrollY = next;
  s_hasScrolled = true;
  return true;
}

void pageRankTouchUp(uint32_t ms, uint8_t nRows) {
  s_lastNRows = nRows;
  s_touchActive = false;

  if (nRows == 0) {
    s_flinging = false;
    s_bouncing = false;
    s_sampleCount = 0;
    return;
  }

  float maxS = (float)maxScrollFor(nRows);
  if (s_scrollY < 0.0f) {
    startBounce(0.0f, ms);
    s_sampleCount = 0;
    return;
  }
  if (s_scrollY > maxS) {
    startBounce(maxS, ms);
    s_sampleCount = 0;
    return;
  }

  if (s_sampleCount >= 2) {
    const TouchSample& first = s_samples[0];
    const TouchSample& last = s_samples[s_sampleCount - 1];
    int32_t staleMs = (int32_t)(ms - last.ms);
    int32_t dtMs = (int32_t)(last.ms - first.ms);
    if (staleMs <= 100 && dtMs > 0 && dtMs <= 200) {
      float v = ((float)(first.y - last.y) / (float)dtMs) * 16.67f;
      if (v > 80.0f) v = 80.0f;
      if (v < -80.0f) v = -80.0f;
      if (fabsf(v) >= FLING_STOP_V) {
        s_flinging = true;
        s_flingVel = v;
        s_lastTickMs = ms;
      }
    }
  }
  s_sampleCount = 0;
}

bool pageRankTick(uint32_t nowMs, bool allowIdleNudge) {
  if (s_touchActive || s_lastNRows == 0) return updateIdleNudge(nowMs, allowIdleNudge);

  float maxS = (float)maxScrollFor(s_lastNRows);

  if (s_bouncing) {
    s_idleAnchorMs = nowMs;
    s_idleLiftPx = 0;
    int32_t elapsed = (int32_t)(nowMs - s_bounceStartMs);
    if (elapsed < 0) elapsed = 0;
    if ((uint32_t)elapsed >= BOUNCE_MS) {
      s_scrollY = s_bounceTo;
      s_bouncing = false;
      return true;
    }
    float u = (float)elapsed / (float)BOUNCE_MS;
    float ease = ease::outCubic(u);
    s_scrollY = s_bounceFrom + (s_bounceTo - s_bounceFrom) * ease;
    return true;
  }

  if (!s_flinging) return updateIdleNudge(nowMs, allowIdleNudge);
  s_idleAnchorMs = nowMs;
  s_idleLiftPx = 0;

  int32_t rawDt = (int32_t)(nowMs - s_lastTickMs);
  s_lastTickMs = nowMs;
  if (rawDt < 1) rawDt = 1;
  if (rawDt > 50) rawDt = 50;
  float frames = (float)rawDt / 16.67f;

  bool inOver = (s_scrollY < 0.0f || s_scrollY > maxS);
  if (!inOver) {
    s_scrollY += s_flingVel * frames;
    s_flingVel *= powf(FLING_DECAY, frames);

    if (s_scrollY < 0.0f) {
      s_scrollY *= OVERSCROLL_DAMP;
      if (s_scrollY <= -OVERSCROLL_MAX) {
        s_scrollY = -OVERSCROLL_MAX;
        startBounce(0.0f, nowMs);
        return true;
      }
    } else if (s_scrollY > maxS) {
      s_scrollY = maxS + (s_scrollY - maxS) * OVERSCROLL_DAMP;
      if (s_scrollY >= maxS + OVERSCROLL_MAX) {
        s_scrollY = maxS + OVERSCROLL_MAX;
        startBounce(maxS, nowMs);
        return true;
      }
    } else if (fabsf(s_flingVel) < FLING_STOP_V) {
      s_flinging = false;
      s_flingVel = 0.0f;
    }
  } else {
    // Decelerate quickly inside damped overscroll before snapping into easeOutCubic bounce.
    s_scrollY += s_flingVel * OVERSCROLL_DAMP * frames;
    s_flingVel *= powf(0.55f, frames);

    if (s_scrollY <= -OVERSCROLL_MAX) {
      s_scrollY = -OVERSCROLL_MAX;
      startBounce(0.0f, nowMs);
    } else if (s_scrollY >= maxS + OVERSCROLL_MAX) {
      s_scrollY = maxS + OVERSCROLL_MAX;
      startBounce(maxS, nowMs);
    } else if (fabsf(s_flingVel) < 1.0f ||
               (s_scrollY < 0.0f && s_flingVel > 0.0f) ||
               (s_scrollY > maxS && s_flingVel < 0.0f)) {
      startBounce(s_scrollY < 0.0f ? 0.0f : maxS, nowMs);
    }
  }
  return true;
}

bool pageRankIsFlinging() {
  return s_flinging || s_bouncing;
}

bool pageRankIsScrolling() {
  return s_touchActive || s_flinging || s_bouncing;
}

void pageRankDrawList(NovaCanvas& c, const NovaState& st) {
  s_lastNRows = st.rank.nRows;
  ui::themes::rankOps(ui::activeTheme()).drawList(c, st, s_scrollY, s_hasScrolled, s_viewMode, s_idleLiftPx);
}

void pageRankDraw(NovaCanvas& c, const NovaState& st) {
  s_lastNRows = st.rank.nRows;
  const int16_t maxS = maxScrollFor(st.rank.nRows);
  if (!s_touchActive && !s_flinging && !s_bouncing) {
    if (s_scrollY > (float)maxS) s_scrollY = (float)maxS;
    if (s_scrollY < 0.0f) s_scrollY = 0.0f;
  }
  ui::themes::rankOps(ui::activeTheme()).draw(c, st, s_scrollY, s_hasScrolled, s_viewMode, s_idleLiftPx);
}

UiAction pageRankTap(int16_t x, int16_t y, const NovaState& st) {
  return ui::themes::rankOps(ui::activeTheme()).tap(x, y, s_viewMode, s_scrollY, st);
}

bool pageRankHitRect(int16_t x, int16_t y, const NovaState& st, const NovaSettings&,
                     ui::Rect* out) {
  return ui::themes::rankOps(ui::activeTheme()).hitRect(x, y, st, s_scrollY, out);
}

ui::Rect pageRankListRect() {
  if (ui::isClaudeTheme()) {
    // 避开 rkRuleTop(78+oy) 与 rkRuleBot(398+oy)，完整覆盖 8 行与第 1 名 1px 上顶微动。
    return { 0, ui::claude::rkRuleTop + 3, UI_W,
             ui::claude::rkRuleBot - 3 - (ui::claude::rkRuleTop + 3) };
  }
  // 推送从 LIST_TOP 上方的清底色带起 2px（96）：98 是滚动裁切线，
  // 这 2px 差值是有意的，别对齐成 98。
  return { 0, LIST_TOP - 2, UI_W, LIST_BOTTOM - (LIST_TOP - 2) };
}

void pageRankOnExit() {
  const auto& ops = ui::themes::rankOps(ui::activeTheme());
  if (ops.onExit) ops.onExit();
  s_touchActive = false;
  s_flinging = false;
  s_bouncing = false;
  s_flingVel = 0.0f;
  s_sampleCount = 0;
  s_idleAnchorMs = 0;
  s_idleLiftPx = 0;
}
