#pragma once

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "model/settings.h"
#include "model/state.h"
#include "ui/easing.h"
#include "ui/pages.h"
#include "ui/theme.h"

namespace ui::themes::tokens_shared {

constexpr int16_t kStageTop    = 148;
constexpr int16_t kStageH      = 194;
constexpr int16_t kPushTop     = 194;
constexpr int16_t kPushH       = 88;
constexpr float   kStageSpan   = 336.0f;
constexpr float   kStageX0     = 16.0f;
constexpr float   kStageCy     = 238.0f;
constexpr float   kWaveAmp     = 17.0f;
constexpr float   kWaveTurns   = 1.15f;
constexpr float   kPi          = 3.14159265f;

constexpr uint32_t kSwimStaggerMs  = 55u;
constexpr uint32_t kSwimItemDurMs  = 750u;
constexpr uint32_t kPowerSaveBobMs = 5000u;
constexpr uint32_t kSelColDurMs    = 160u;
constexpr uint32_t kSelScaleDurMs  = 220u;

constexpr uint16_t kColToday = rgb565(99, 212, 255);
constexpr uint16_t kColPeak  = rgb565(62, 134, 196);
constexpr uint16_t kColFish  = rgb565(33, 72, 109);
constexpr uint16_t kColEye   = rgb565(7, 12, 18);

struct TokensState {
  int      selIdx       = -1;
  uint32_t enterMs      = 0;
  uint32_t animAnchorMs = 0;
  bool     colActive[MAX_TOKEN_DAYS]  = {};
  uint32_t colStartMs[MAX_TOKEN_DAYS] = {};
  float    colFrom[MAX_TOKEN_DAYS]    = {};
  int      pulseIdx     = -1;
  bool     pulseActive  = false;
  uint32_t pulseStartMs = 0;
};

inline TokensState& tokensState() {
  static TokensState s;
  return s;
}

struct WhaleGeom {
  float cx;
  float cy;
  float w;
  float h;
  float alpha;
};

inline float clampf(float v, float lo, float hi) {
  return v < lo ? lo : (v > hi ? hi : v);
}

inline uint8_t clampByte(float v) {
  if (v <= 0.0f) return 0;
  if (v >= 255.0f) return 255;
  return (uint8_t)(v + 0.5f);
}

inline float distToSeg(float px, float py, float ax, float ay, float bx, float by) {
  float vx = bx - ax;
  float vy = by - ay;
  float wx = px - ax;
  float wy = py - ay;
  float c1 = vx * wx + vy * wy;
  if (c1 <= 0.0f) return sqrtf(wx * wx + wy * wy);
  float c2 = vx * vx + vy * vy;
  if (c2 <= c1) {
    float dx = px - bx;
    float dy = py - by;
    return sqrtf(dx * dx + dy * dy);
  }
  float t = c1 / c2;
  float dx = px - (ax + t * vx);
  float dy = py - (ay + t * vy);
  return sqrtf(dx * dx + dy * dy);
}

inline float sdTriangle(float px, float py,
                        float ax, float ay, float bx, float by, float cx, float cy) {
  float e0x = bx - ax, e0y = by - ay;
  float e1x = cx - bx, e1y = cy - by;
  float e2x = ax - cx, e2y = ay - cy;

  float v0x = px - ax, v0y = py - ay;
  float v1x = px - bx, v1y = py - by;
  float v2x = px - cx, v2y = py - cy;

  float d0 = distToSeg(px, py, ax, ay, bx, by);
  float d1 = distToSeg(px, py, bx, by, cx, cy);
  float d2 = distToSeg(px, py, cx, cy, ax, ay);
  float minD = d0 < d1 ? d0 : d1;
  if (d2 < minD) minD = d2;

  float s0 = e0x * v0y - e0y * v0x;
  float s1 = e1x * v1y - e1y * v1x;
  float s2 = e2x * v2y - e2y * v2x;
  bool inside = ((s0 >= 0.0f && s1 >= 0.0f && s2 >= 0.0f) ||
                 (s0 <= 0.0f && s1 <= 0.0f && s2 <= 0.0f));
  return inside ? -minD : minD;
}

inline bool shouldBobContinually(const NovaSettings& cfg, bool usbPresent) {
  if (cfg.powerProfile == PowerProfile::LIVELY) return true;
  if (cfg.powerProfile == PowerProfile::LONG_BATT) return false;
  return usbPresent;
}

inline uint32_t totalSwimDuration(uint8_t nDays) {
  if (nDays == 0) return 0;
  return (uint32_t)(nDays - 1) * kSwimStaggerMs + kSwimItemDurMs;
}

inline uint64_t findMaxDayTokens(const NovaState& st) {
  uint64_t maxV = 1;
  for (uint8_t i = 0; i < st.tokens.nDays && i < MAX_TOKEN_DAYS; i++) {
    if (st.tokens.days[i].tokens > maxV) maxV = st.tokens.days[i].tokens;
  }
  return maxV;
}

inline WhaleGeom computeWhaleGeom(const NovaState& st, uint8_t i, uint64_t maxV,
                                  uint32_t nowMs, float bobScale) {
  const TokensState& ts = tokensState();
  const uint8_t n = st.tokens.nDays;
  const float v = (float)st.tokens.days[i].tokens;
  const float t = sqrtf(clampf(v / (float)maxV, 0.0f, 1.0f));
  float w = 13.0f + t * 23.0f;
  float h = w * 0.58f;

  const float slot = kStageSpan / (float)n;
  float cx = kStageX0 + slot * ((float)i + 0.5f) + sinf((float)i * 2.7f + 1.1f) * 2.6f;
  float phase = (n > 1) ? ((float)i / (float)(n - 1)) * kWaveTurns * 2.0f * kPi : 0.0f;
  float wob = sinf((float)i * 1.9f + 0.6f) * 2.2f;
  float cy = kStageCy + sinf(phase) * kWaveAmp + wob;

  float alpha = 1.0f;
  uint32_t swimElapsed = (nowMs >= ts.enterMs) ? (nowMs - ts.enterMs) : 0u;
  uint32_t delay = (uint32_t)i * kSwimStaggerMs;
  if (swimElapsed < delay + kSwimItemDurMs) {
    if (swimElapsed <= delay) {
      alpha = 0.0f;
    } else {
      float u = (float)(swimElapsed - delay) / (float)kSwimItemDurMs;
      float ease = ease::outCubic(u);
      cx -= (1.0f - ease) * 140.0f;
      float sc = 0.55f + 0.45f * ease;
      w *= sc;
      h *= sc;
      alpha = clampf(u / 0.6f, 0.0f, 1.0f);
    }
  }

  if (bobScale > 0.0f && alpha > 0.0f) {
    float period = 3.6f + (float)(i % 5) * 0.35f;
    float bobPhase = ((float)nowMs * 0.001f + (float)i * 0.73f) * (2.0f * kPi / period);
    cy += sinf(bobPhase) * 2.6f * bobScale;
  }

  // 与绘制/命中共用 burnOffset（§6.2-4）；OCEAN/TIDE Token 舞台走这里。
  cx += (float)ui::burnOffsetX(st.tel.burnInStep);
  cy += (float)ui::burnOffsetY(st.tel.burnInStep);
  return WhaleGeom{ cx, cy, w, h, alpha };
}

inline float whaleSelT(uint8_t idx, uint32_t nowMs) {
  const TokensState& ts = tokensState();
  const float target = ((int)idx == ts.selIdx) ? 1.0f : 0.0f;
  if (!ts.colActive[idx]) return target;
  const uint32_t elapsed = (nowMs >= ts.colStartMs[idx]) ? (nowMs - ts.colStartMs[idx]) : 0u;
  if (elapsed >= kSelColDurMs) return target;
  const float p = ease::outCubic((float)elapsed / (float)kSelColDurMs);
  return ease::lerp(ts.colFrom[idx], target, p);
}

inline float whalePulseScale(uint8_t idx, uint32_t nowMs) {
  const TokensState& ts = tokensState();
  if (!ts.pulseActive || (int)idx != ts.pulseIdx) return 1.0f;
  const uint32_t elapsed = (nowMs >= ts.pulseStartMs) ? (nowMs - ts.pulseStartMs) : 0u;
  if (elapsed >= kSelScaleDurMs) return 1.0f;
  const float u = (float)elapsed / (float)kSelScaleDurMs;
  constexpr float kRiseSplit = 0.35f;
  constexpr float kPeakScale = 1.08f;
  if (u < kRiseSplit) {
    return ease::lerp(1.0f, kPeakScale, ease::outCubic(u / kRiseSplit));
  }
  return ease::lerp(kPeakScale, 1.0f, ease::outBack((u - kRiseSplit) / (1.0f - kRiseSplit)));
}

inline void drawWhale(NovaCanvas& c, const WhaleGeom& g, uint16_t col,
                      bool isToday, bool isPeak, float selT,
                      uint16_t eyeCol = kColEye, bool noGlow = false) {
  if (g.alpha <= 0.01f || g.w < 4.0f || g.h < 3.0f) return;
  uint16_t* fb = c.getFramebuffer();
  if (!fb) return;

  const int16_t W = (int16_t)c.width();
  const float x0 = g.cx - g.w * 0.5f;
  const float y0 = g.cy - g.h * 0.5f;
  const float glowPad = noGlow ? 1.5f
                               : ((selT > 0.01f) ? 10.0f : (isToday ? 8.0f : (isPeak ? 4.0f : 1.0f)));

  int16_t px0 = (int16_t)floorf(x0 - glowPad);
  int16_t py0 = (int16_t)floorf(y0 - glowPad);
  int16_t px1 = (int16_t)ceilf(x0 + g.w + glowPad);
  int16_t py1 = (int16_t)ceilf(y0 + g.h + glowPad);
  if (px0 < 0) px0 = 0;
  if (py0 < kPushTop) py0 = kPushTop;
  if (px1 >= W) px1 = W - 1;
  if (py1 >= kPushTop + kPushH) py1 = kPushTop + kPushH - 1;

  const float bodyCx = x0 + g.w * 0.455f;
  const float bodyCy = y0 + g.h * 0.50f;
  const float bodyRx = g.w * 0.405f;
  const float bodyRy = g.h * 0.43f;
  const float invRx2 = 1.0f / (bodyRx * bodyRx);
  const float invRy2 = 1.0f / (bodyRy * bodyRy);
  const float bodyScale = (bodyRx < bodyRy ? bodyRx : bodyRy);

  const float bellyCx = x0 + g.w * 0.44f;
  const float bellyCy = y0 + g.h * 0.74f;
  const float bellyInvRx2 = 1.0f / ((g.w * 0.28f) * (g.w * 0.28f));
  const float bellyInvRy2 = 1.0f / ((g.h * 0.12f) * (g.h * 0.12f));
  const uint16_t bellyCol = ui::blend565(col, 0xFFFF, 34);

  const float eyeCx = x0 + g.w * 0.24f;
  const float eyeCy = y0 + g.h * 0.43f;
  const float eyeR  = (g.w * 0.062f > 1.0f) ? (g.w * 0.062f) : 1.0f;

  const float tx0 = x0 + g.w * 0.78f, ty0 = y0 + g.h * 0.48f;
  const float tx1 = x0 + g.w * 1.00f, ty1 = y0 + g.h * 0.06f;
  const float tx2 = x0 + g.w * 0.90f, ty2 = y0 + g.h * 0.50f;
  const float tx3 = x0 + g.w * 1.00f, ty3 = y0 + g.h * 0.94f;
  const float fx0 = x0 + g.w * 0.30f, fy0 = y0 + g.h * 0.12f;
  const float fx1 = x0 + g.w * 0.42f, fy1 = y0 + g.h * 0.01f;
  const float fx2 = x0 + g.w * 0.46f, fy2 = y0 + g.h * 0.16f;

  const float baseGlow = noGlow ? 0.0f : (isToday ? 0.42f : (isPeak ? 0.16f : 0.0f));
  const float maxGlowStrength = noGlow ? 0.0f : ease::lerp(baseGlow, 0.55f, selT);

  for (int16_t py = py0; py <= py1; py++) {
    uint16_t* row = fb + (int32_t)py * W;
    const float fy = (float)py + 0.5f;
    const float dyB = fy - bodyCy;
    const float dyNorm2 = dyB * dyB * invRy2;

    for (int16_t px = px0; px <= px1; px++) {
      const float fx = (float)px + 0.5f;
      const float dxB = fx - bodyCx;
      const float ell2 = dxB * dxB * invRx2 + dyNorm2;
      if (ell2 > 4.0f && fx < x0 + g.w * 0.72f) continue;

      const float ellNorm = sqrtf(ell2);
      const float sdBody = (ellNorm - 1.0f) * bodyScale;

      float sd = sdBody;
      if (sdBody >= 0.75f) {
        if (fx > x0 + g.w * 0.72f) {
          float sdT1 = sdTriangle(fx, fy, tx0, ty0, tx1, ty1, tx2, ty2);
          float sdT2 = sdTriangle(fx, fy, tx0, ty0, tx2, ty2, tx3, ty3);
          if (sdT1 < sd) sd = sdT1;
          if (sdT2 < sd) sd = sdT2;
        }
        if (fy < bodyCy && fx > x0 + g.w * 0.24f && fx < x0 + g.w * 0.52f) {
          float sdFin = sdTriangle(fx, fy, fx0, fy0, fx1, fy1, fx2, fy2);
          if (sdFin < sd) sd = sdFin;
        }
      }

      if (sd < 0.75f) {
        float cov = clampf(0.5f - sd, 0.0f, 1.0f) * g.alpha;
        uint16_t fg = col;

        if (sdBody < -0.5f && fy > bodyCy) {
          float bdx = fx - bellyCx;
          float bdy = fy - bellyCy;
          if (bdx * bdx * bellyInvRx2 + bdy * bdy * bellyInvRy2 <= 1.0f) {
            fg = bellyCol;
          }
        }
        float edx = fx - eyeCx;
        float edy = fy - eyeCy;
        float ed2 = edx * edx + edy * edy;
        float eyeOuter = eyeR + 0.7f;
        if (ed2 < eyeOuter * eyeOuter) {
          float ed = sqrtf(ed2) - eyeR;
          float eyeCov = clampf(0.5f - ed, 0.0f, 1.0f);
          fg = ui::blend565(fg, eyeCol, clampByte(eyeCov * 255.0f));
        }

        row[px] = ui::blend565(row[px], fg, clampByte(cov * 255.0f));
      } else if (maxGlowStrength > 0.0f && ellNorm < 1.9f) {
        float u = clampf(1.0f - (ellNorm - 1.0f) / 0.9f, 0.0f, 1.0f);
        float glowCov = maxGlowStrength * u * u * g.alpha;
        if (glowCov > 0.01f) {
          row[px] = ui::blend565(row[px], col, clampByte(glowCov * 255.0f));
        }
      }
    }
  }
}

inline void formatTokenCompact(uint64_t tok, char* numOut, size_t numCap, const char** unitOut) {
  if (tok >= 100000000ULL) {
    snprintf(numOut, numCap, "%.2f", (double)tok / 100000000.0);
    *unitOut = "亿";
  } else if (tok >= 10000000ULL) {
    uint64_t wan = (tok + 5000ULL) / 10000ULL;
    snprintf(numOut, numCap, "%llu", (unsigned long long)wan);
    *unitOut = "万";
  } else if (tok >= 10000ULL) {
    snprintf(numOut, numCap, "%.1f", (double)tok / 10000.0);
    *unitOut = "万";
  } else {
    snprintf(numOut, numCap, "%llu", (unsigned long long)tok);
    *unitOut = "";
  }
}

inline void formatExactTokens(uint64_t tok, char* out, size_t cap) {
  char raw[32];
  snprintf(raw, sizeof(raw), "%llu", (unsigned long long)tok);
  size_t len = strlen(raw);
  size_t pos = 0;
  for (size_t i = 0; i < len && pos + 1 < cap; i++) {
    if (i > 0 && ((len - i) % 3) == 0 && pos + 2 < cap) {
      out[pos++] = ',';
    }
    out[pos++] = raw[i];
  }
  out[pos] = '\0';
}

inline float computeBobScale(const NovaState& st, const NovaSettings& cfg, uint32_t nowMs) {
  const TokensState& ts = tokensState();
  if (st.tokens.nDays == 0) return 0.0f;
  if (shouldBobContinually(cfg, st.tel.usbPresent)) return 1.0f;
  uint32_t swimEnd = totalSwimDuration(st.tokens.nDays);
  uint32_t sinceEnter = (nowMs >= ts.enterMs) ? (nowMs - ts.enterMs) : 0u;
  uint32_t sinceAnchor = (nowMs >= ts.animAnchorMs) ? (nowMs - ts.animAnchorMs) : 0u;
  uint32_t totalBobWindow = (kPowerSaveBobMs > swimEnd) ? kPowerSaveBobMs : (swimEnd + 1500u);
  if (sinceEnter < swimEnd) return 1.0f;
  if (sinceAnchor >= totalBobWindow) return 0.0f;
  uint32_t rem = totalBobWindow - sinceAnchor;
  return (rem < 1000u) ? ((float)rem / 1000.0f) : 1.0f;
}

inline int hitTestWhale(int16_t x, int16_t y, const NovaState& st, uint32_t nowMs) {
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  if (st.tokens.nDays == 0 || y < (int16_t)(kStageTop + oy) ||
      y >= (int16_t)(kStageTop + kStageH + oy)) {
    return -1;
  }
  const uint64_t maxV = findMaxDayTokens(st);
  const uint8_t n = (st.tokens.nDays > MAX_TOKEN_DAYS) ? MAX_TOKEN_DAYS : st.tokens.nDays;
  int best = -1;
  float bestD2 = 1e9f;
  for (uint8_t i = 0; i < n; i++) {
    WhaleGeom g = computeWhaleGeom(st, i, maxV, nowMs, 0.0f);
    float rx = g.w * 0.65f + 8.0f;
    float ry = g.h * 0.70f + 14.0f;
    float dx = (float)x - g.cx;
    float dy = (float)y - g.cy;
    float norm2 = (dx * dx) / (rx * rx) + (dy * dy) / (ry * ry);
    if (norm2 <= 1.0f && norm2 < bestD2) {
      bestD2 = norm2;
      best = (int)i;
    }
  }
  return best;
}

inline bool whaleIsAnimating(const NovaState& st, const NovaSettings& cfg, uint32_t nowMs) {
  const TokensState& ts = tokensState();
  if (st.tokens.nDays == 0) return false;
  if (ts.pulseActive && nowMs >= ts.pulseStartMs && (nowMs - ts.pulseStartMs) < kSelScaleDurMs) {
    return true;
  }
  for (int i = 0; i < MAX_TOKEN_DAYS; i++) {
    if (ts.colActive[i] && nowMs >= ts.colStartMs[i] && (nowMs - ts.colStartMs[i]) < kSelColDurMs) {
      return true;
    }
  }
  uint32_t swimEnd = totalSwimDuration(st.tokens.nDays);
  uint32_t sinceEnter = (nowMs >= ts.enterMs) ? (nowMs - ts.enterMs) : 0u;
  if (sinceEnter < swimEnd) return true;
  if (shouldBobContinually(cfg, st.tel.usbPresent)) return true;
  uint32_t totalBobWindow = (kPowerSaveBobMs > swimEnd) ? kPowerSaveBobMs : (swimEnd + 1500u);
  uint32_t sinceAnchor = (nowMs >= ts.animAnchorMs) ? (nowMs - ts.animAnchorMs) : 0u;
  return sinceAnchor < totalBobWindow;
}

inline UiAction whaleTap(int16_t x, int16_t y, const NovaState& st, uint32_t nowMs) {
  TokensState& ts = tokensState();
  if (st.tokens.nDays == 0 || y < (int16_t)(60 + ui::burnOffsetY(st.tel.burnInStep))) {
    return UiAction{};
  }
  int hit = hitTestWhale(x, y, st, nowMs);
  int nextSel = (hit >= 0) ? ((ts.selIdx == hit) ? -1 : hit) : -1;
  if (hit < 0 && ts.selIdx < 0) return UiAction{};
  if (nextSel == ts.selIdx) return UiAction{};

  const int prevSel = ts.selIdx;
  if (prevSel >= 0 && prevSel < MAX_TOKEN_DAYS) {
    ts.colFrom[prevSel] = whaleSelT((uint8_t)prevSel, nowMs);
    ts.colStartMs[prevSel] = nowMs;
    ts.colActive[prevSel] = true;
  }
  if (nextSel >= 0 && nextSel < MAX_TOKEN_DAYS) {
    ts.colFrom[nextSel] = whaleSelT((uint8_t)nextSel, nowMs);
    ts.colStartMs[nextSel] = nowMs;
    ts.colActive[nextSel] = true;
    ts.pulseIdx = nextSel;
    ts.pulseStartMs = nowMs;
    ts.pulseActive = true;
  } else {
    ts.pulseActive = false;
    ts.pulseIdx = -1;
  }
  ts.selIdx = nextSel;
  ts.animAnchorMs = nowMs;
  return UiAction{ UiAction::TOKENS_REDRAW, ts.selIdx };
}

inline bool whaleHitRect(int16_t x, int16_t y, const NovaState& st, ui::Rect* out) {
  if (!out || st.tokens.nDays == 0) return false;
  int hit = hitTestWhale(x, y, st, st.tel.nowMs);
  if (hit >= 0) {
    WhaleGeom g = computeWhaleGeom(st, (uint8_t)hit, findMaxDayTokens(st), st.tel.nowMs, 0.0f);
    int16_t pad = 6;
    *out = ui::Rect{
      (int16_t)(g.cx - g.w * 0.5f - pad),
      (int16_t)(g.cy - g.h * 0.5f - pad),
      (int16_t)(g.w + pad * 2),
      (int16_t)(g.h + pad * 2)
    };
    return true;
  }
  return false;
}

inline ui::Rect whaleStageRect() {
  return { 0, kPushTop, UI_W, kPushH };
}

inline int whaleStageDamage(const NovaState&, ui::Rect*, int) {
  return -1;
}

inline void whaleOnEnter(uint32_t) {}
inline void whaleOnExit() {}
inline void whaleOnThemeChange() {}

}  // namespace ui::themes::tokens_shared
