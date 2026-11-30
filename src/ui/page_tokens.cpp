#include "ui/pages.h"
#include "ui/easing.h"
#include "ui/theme.h"
#include "ui/tide_palette.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

namespace {

constexpr int16_t kStageTop    = 148;
constexpr int16_t kStageH      = 194;
// 鱼真正活动的纵向范围：kStageCy ± (kWaveAmp + wob 2.2 + bob 2.6 + 半高 10.4 + glow 10)
// ≈ 195.8 .. 280.2。以前每帧清+推整个 194px 舞台，等于白搬一半像素——
// QSPI 实测有效带宽只有 2.7 MB/s，那一半就是 27 ms。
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

int      s_selIdx       = -1;
uint32_t s_enterMs      = 0;
uint32_t s_animAnchorMs = 0;
bool     s_colActive[MAX_TOKEN_DAYS]  = {};
uint32_t s_colStartMs[MAX_TOKEN_DAYS] = {};
float    s_colFrom[MAX_TOKEN_DAYS]    = {};
int      s_pulseIdx     = -1;
bool     s_pulseActive  = false;
uint32_t s_pulseStartMs = 0;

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

// Minimum distance from point (px, py) to line segment (ax, ay)-(bx, by).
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

// Signed distance to a triangle (negative inside, positive outside).
float sdTriangle(float px, float py,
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

bool shouldBobContinually(const NovaSettings& cfg, bool usbPresent) {
  if (cfg.powerProfile == PowerProfile::LIVELY) return true;
  if (cfg.powerProfile == PowerProfile::LONG_BATT) return false;
  return usbPresent;  // ADAPTIVE: continual on USB, timed power-save on battery.
}

uint32_t totalSwimDuration(uint8_t nDays) {
  if (nDays == 0) return 0;
  return (uint32_t)(nDays - 1) * kSwimStaggerMs + kSwimItemDurMs;
}

uint64_t findMaxDayTokens(const NovaState& st) {
  uint64_t maxV = 1;
  for (uint8_t i = 0; i < st.nTokenDays && i < MAX_TOKEN_DAYS; i++) {
    if (st.tokenDays[i].tokens > maxV) maxV = st.tokenDays[i].tokens;
  }
  return maxV;
}

WhaleGeom computeWhaleGeom(const NovaState& st, uint8_t i, uint64_t maxV,
                           uint32_t nowMs, float bobScale) {
  const uint8_t n = st.nTokenDays;
  const float v = (float)st.tokenDays[i].tokens;
  const float t = sqrtf(clampf(v / (float)maxV, 0.0f, 1.0f));
  float w = 13.0f + t * 23.0f;
  float h = w * 0.58f;

  const float slot = kStageSpan / (float)n;
  float cx = kStageX0 + slot * ((float)i + 0.5f) + sinf((float)i * 2.7f + 1.1f) * 2.6f;
  float phase = (n > 1) ? ((float)i / (float)(n - 1)) * kWaveTurns * 2.0f * kPi : 0.0f;
  float wob = sinf((float)i * 1.9f + 0.6f) * 2.2f;
  float cy = kStageCy + sinf(phase) * kWaveAmp + wob;

  float alpha = 1.0f;
  uint32_t swimElapsed = (nowMs >= s_enterMs) ? (nowMs - s_enterMs) : 0u;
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

  return WhaleGeom{ cx, cy, w, h, alpha };
}

float whaleSelT(uint8_t idx, uint32_t nowMs) {
  const float target = ((int)idx == s_selIdx) ? 1.0f : 0.0f;
  if (!s_colActive[idx]) return target;
  const uint32_t elapsed = (nowMs >= s_colStartMs[idx]) ? (nowMs - s_colStartMs[idx]) : 0u;
  if (elapsed >= kSelColDurMs) return target;
  const float p = ease::outCubic((float)elapsed / (float)kSelColDurMs);
  return ease::lerp(s_colFrom[idx], target, p);
}

float whalePulseScale(uint8_t idx, uint32_t nowMs) {
  if (!s_pulseActive || (int)idx != s_pulseIdx) return 1.0f;
  const uint32_t elapsed = (nowMs >= s_pulseStartMs) ? (nowMs - s_pulseStartMs) : 0u;
  if (elapsed >= kSelScaleDurMs) return 1.0f;
  const float u = (float)elapsed / (float)kSelScaleDurMs;
  constexpr float kRiseSplit = 0.35f;
  constexpr float kPeakScale = 1.08f;
  if (u < kRiseSplit) {
    return ease::lerp(1.0f, kPeakScale, ease::outCubic(u / kRiseSplit));
  }
  return ease::lerp(kPeakScale, 1.0f, ease::outBack((u - kRiseSplit) / (1.0f - kRiseSplit)));
}

void drawWhale(NovaCanvas& c, const WhaleGeom& g, uint16_t col,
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

  // Body ellipse parameters matching whale-school.html silhouette.
  const float bodyCx = x0 + g.w * 0.455f;
  const float bodyCy = y0 + g.h * 0.50f;
  const float bodyRx = g.w * 0.405f;
  const float bodyRy = g.h * 0.43f;
  const float invRx2 = 1.0f / (bodyRx * bodyRx);
  const float invRy2 = 1.0f / (bodyRy * bodyRy);
  const float bodyScale = (bodyRx < bodyRy ? bodyRx : bodyRy);

  // Belly highlight ellipse.
  const float bellyCx = x0 + g.w * 0.44f;
  const float bellyCy = y0 + g.h * 0.74f;
  const float bellyInvRx2 = 1.0f / ((g.w * 0.28f) * (g.w * 0.28f));
  const float bellyInvRy2 = 1.0f / ((g.h * 0.12f) * (g.h * 0.12f));
  const uint16_t bellyCol = ui::blend565(col, 0xFFFF, 34);

  // Eye circle.
  const float eyeCx = x0 + g.w * 0.24f;
  const float eyeCy = y0 + g.h * 0.43f;
  const float eyeR  = (g.w * 0.062f > 1.0f) ? (g.w * 0.062f) : 1.0f;

  // Tail fluke two overlapping triangles + dorsal fin triangle.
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

      // 椭圆 2 倍半径之外、又不在尾鳍横坐标范围内的像素一定为空
      // （辉光只到 1.9 倍半径）。包围盒四角靠这一条直接跳过。
      if (ell2 > 4.0f && fx < x0 + g.w * 0.72f) continue;

      const float ellNorm = sqrtf(ell2);
      const float sdBody = (ellNorm - 1.0f) * bodyScale;

      float sd = sdBody;
      // 椭圆内部的像素 sdBody 已经是最小距离，三角形不可能更近——
      // 以前对每个像素都白算 2~3 次点到线段距离，这是 40 ms 帧的主因。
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

        // Subtle belly highlight inside body.
        if (sdBody < -0.5f && fy > bodyCy) {
          float bdx = fx - bellyCx;
          float bdy = fy - bellyCy;
          if (bdx * bdx * bellyInvRx2 + bdy * bdy * bellyInvRy2 <= 1.0f) {
            fg = bellyCol;
          }
        }
        // Anti-aliased dark eye —— 先比平方距离，只有真落在眼睛附近才开方。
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

void formatTokenCompact(uint64_t tok, char* numOut, size_t numCap, const char** unitOut) {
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

void formatExactTokens(uint64_t tok, char* out, size_t cap) {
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

void drawStatCell(NovaCanvas& c, ui::Rect r, const char* label,
                  const char* val, const char* unit, uint16_t valCol) {
  ui::drawCard(c, r.x, r.y, r.w, r.h, ui::COL_CARD, ui::COL_BORDER, 12);
  ui::drawText(c, ui::fontCjk14(), r.x + 10, r.y + 21, label, ui::COL_DIM, ui::COL_CARD);
  ui::drawText(c, ui::fontAscii18(), r.x + 10, r.y + 47, val, valCol, ui::COL_CARD);
  if (unit && unit[0]) {
    ui::TextMetrics vm = ui::measureText(c, ui::fontAscii18(), val);
    ui::drawText(c, ui::fontCjk14(), (int16_t)(r.x + 12 + (int16_t)vm.w), r.y + 46,
                 unit, ui::COL_DIM, ui::COL_CARD);
  }
}

float computeBobScale(const NovaState& st, const NovaSettings& cfg, uint32_t nowMs) {
  if (st.nTokenDays == 0) return 0.0f;
  if (shouldBobContinually(cfg, st.usbPresent)) return 1.0f;
  uint32_t swimEnd = totalSwimDuration(st.nTokenDays);
  uint32_t sinceEnter = (nowMs >= s_enterMs) ? (nowMs - s_enterMs) : 0u;
  uint32_t sinceAnchor = (nowMs >= s_animAnchorMs) ? (nowMs - s_animAnchorMs) : 0u;
  uint32_t totalBobWindow = (kPowerSaveBobMs > swimEnd) ? kPowerSaveBobMs : (swimEnd + 1500u);
  if (sinceEnter < swimEnd) return 1.0f;
  if (sinceAnchor >= totalBobWindow) return 0.0f;
  uint32_t rem = totalBobWindow - sinceAnchor;
  // Ease bob amplitude gently to 0 over the final 1000ms before power-save rest.
  return (rem < 1000u) ? ((float)rem / 1000.0f) : 1.0f;
}

void drawWhaleSchool(NovaCanvas& c, const NovaState& st, const NovaSettings& cfg, uint32_t nowMs) {
  // COL_BG 是纯黑 0x0000：memset 比逐像素 fillRect 快一个数量级
  // （fillRect 在 80 MHz + PSRAM canvas 上约 0.5 µs/px）。
  uint16_t* fb = c.getFramebuffer();
  if (fb) {
    memset(fb + (int32_t)kPushTop * UI_W, 0, sizeof(uint16_t) * UI_W * kPushH);
  }
  if (st.nTokenDays == 0) return;

  const uint64_t maxV = findMaxDayTokens(st);
  const float bobScale = computeBobScale(st, cfg, nowMs);
  const uint8_t n = (st.nTokenDays > MAX_TOKEN_DAYS) ? MAX_TOKEN_DAYS : st.nTokenDays;

  if (s_selIdx >= (int)n) s_selIdx = -1;

  for (uint8_t i = 0; i < n; i++) {
    bool isToday = (i == n - 1);
    bool isPeak  = (st.tokenDays[i].tokens == maxV);
    float selT   = whaleSelT(i, nowMs);
    uint16_t baseCol = isToday ? kColToday : (isPeak ? kColPeak : kColFish);
    uint16_t col = ui::blend565(baseCol, ui::COL_ACCENT, (uint8_t)lroundf(selT * 255.0f));
    WhaleGeom g = computeWhaleGeom(st, i, maxV, nowMs, bobScale);
    float sc = whalePulseScale(i, nowMs);
    g.w *= sc;
    g.h *= sc;
    drawWhale(c, g, col, isToday, isPeak, selT);
  }
}

void drawSelectionHud(NovaCanvas& c, const NovaState& st, bool clearFirst) {
  if (clearFirst) {
    c.fillRect(0, 62, UI_W, 92, ui::COL_BG);
    c.fillRect(0, 414, UI_W, UI_H - 414, ui::COL_BG);
  }
  if (st.nTokenDays == 0) return;

  const uint8_t n = (st.nTokenDays > MAX_TOKEN_DAYS) ? MAX_TOKEN_DAYS : st.nTokenDays;
  if (s_selIdx >= (int)n) s_selIdx = -1;

  // Hero metric: selected day or today's consumption.
  const int showIdx = (s_selIdx >= 0) ? s_selIdx : ((int)n - 1);
  const TokenDay& focusDay = st.tokenDays[showIdx];

  char eyebrow[32];
  uint16_t eyeCol = ui::COL_DIM;
  if (s_selIdx >= 0) {
    snprintf(eyebrow, sizeof(eyebrow), "%s · 当日消耗",
             focusDay.date[0] ? focusDay.date : "--");
    eyeCol = ui::COL_ACCENT;
  } else {
    snprintf(eyebrow, sizeof(eyebrow), "今日消耗");
  }
  ui::drawTextCentered(c, ui::fontCjk14(), UI_W / 2, 82, eyebrow, eyeCol, ui::COL_BG);

  char heroNum[24];
  const char* heroUnit = "";
  formatTokenCompact(focusDay.tokens, heroNum, sizeof(heroNum), &heroUnit);
  ui::TextMetrics nm = ui::measureText(c, ui::fontNum46(), heroNum);
  ui::TextMetrics um = heroUnit[0] ? ui::measureText(c, ui::fontCjk16(), heroUnit)
                                   : ui::TextMetrics{ 0, 0, 0, 0 };
  const int16_t gap = heroUnit[0] ? 6 : 0;
  const int16_t totalW = (int16_t)nm.w + gap + (int16_t)um.w;
  const int16_t startX = (int16_t)((UI_W - totalW) / 2 - nm.x1);
  const uint16_t heroCol = (s_selIdx >= 0) ? ui::COL_ACCENT : ui::COL_TEXT;
  ui::drawText(c, ui::fontNum46(), startX, 125, heroNum, heroCol, ui::COL_BG);
  if (heroUnit[0]) {
    ui::drawText(c, ui::fontCjk16(), (int16_t)(startX + (int16_t)nm.w + gap - um.x1), 123,
                 heroUnit, ui::COL_DIM, ui::COL_BG);
  }

  char subBuf[64];
  if (s_selIdx >= 0) {
    char exactBuf[32];
    formatExactTokens(focusDay.tokens, exactBuf, sizeof(exactBuf));
    snprintf(subBuf, sizeof(subBuf), "精确用量 %s tokens", exactBuf);
    ui::drawTextCentered(c, ui::fontCjk14(), UI_W / 2, 145, subBuf, ui::COL_DIM, ui::COL_BG);
  } else {
    char totNum[24];
    const char* totUnit = "";
    formatTokenCompact(st.tokenTotal, totNum, sizeof(totNum), &totUnit);
    uint16_t span = st.tokenSpanDays ? st.tokenSpanDays : n;
    snprintf(subBuf, sizeof(subBuf), "累计 %s %s · %u 天 · 一条鱼 = 一天",
             totNum, totUnit, (unsigned)span);
    ui::drawTextCentered(c, ui::fontCjk14(), UI_W / 2, 145, subBuf, ui::COL_MUTED, ui::COL_BG);
  }

  char footBuf[64];
  if (s_selIdx >= 0) {
    snprintf(footBuf, sizeof(footBuf), "已选 %s · 再点或点上方恢复今日",
             focusDay.date[0] ? focusDay.date : "--");
  } else {
    snprintf(footBuf, sizeof(footBuf), "%u 条鲸一起游 · 点鲸鱼看当日用量", (unsigned)n);
  }
  ui::drawTextCentered(c, ui::fontCjk14(), UI_W / 2, 432, footBuf, ui::COL_MUTED, ui::COL_BG);
}

int hitTestWhale(int16_t x, int16_t y, const NovaState& st, uint32_t nowMs) {
  if (st.nTokenDays == 0 || y < kStageTop || y >= kStageTop + kStageH) return -1;
  const uint64_t maxV = findMaxDayTokens(st);
  const uint8_t n = (st.nTokenDays > MAX_TOKEN_DAYS) ? MAX_TOKEN_DAYS : st.nTokenDays;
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

// ── 潮汐（TIDE）Token 页 ──────────────────────────────────────────────
// 契约 §4②：深翠海青淹没 + 顶部巨数 + 常规鲸鱼为浅翠白、选中/当日鲸鱼反转为
// 深黑填充 + 纯白眼睛；底栏一条 1px 深翠分割线 + 两栏大字。
constexpr int16_t TIDE_HUD_TOP_Y    = 44;
constexpr int16_t TIDE_HUD_TOP_BOT  = 166;
constexpr int16_t TIDE_FOOT_LINE_Y  = 356;
constexpr int16_t TIDE_FOOT_BOT     = 432;

void drawWhaleSchoolTide(NovaCanvas& c, const NovaState& st, const NovaSettings& cfg,
                         uint32_t nowMs) {
  // 舞台必须清成深翠，不能留 OCEAN 的纯黑 memset。
  c.fillRect(0, kPushTop, UI_W, kPushH, ui::tide::BG_TEAL);
  if (st.nTokenDays == 0) return;

  const uint64_t maxV = findMaxDayTokens(st);
  const float bobScale = computeBobScale(st, cfg, nowMs);
  const uint8_t n = (st.nTokenDays > MAX_TOKEN_DAYS) ? MAX_TOKEN_DAYS : st.nTokenDays;
  if (s_selIdx >= (int)n) s_selIdx = -1;

  // 常规鲸鱼：清脆纯白剪影；选中或当日：纯墨黑剪影 + 白色眼睛，关闭脏光晕。
  const uint16_t fishCol = ui::blend565(ui::tide::BG_TEAL, ui::tide::WHITE, 232);

  for (uint8_t i = 0; i < n; i++) {
    const bool isToday = (i == (uint8_t)(n - 1));
    const bool isPeak  = (st.tokenDays[i].tokens == maxV);
    const float selT   = whaleSelT(i, nowMs);
    const bool inverted = (s_selIdx >= 0) ? (s_selIdx == (int)i) : isToday;
    const uint16_t col   = inverted ? ui::tide::SURF_DARK : fishCol;
    const uint16_t eyeCol = inverted ? ui::tide::WHITE : ui::tide::BG_TEAL;

    WhaleGeom g = computeWhaleGeom(st, i, maxV, nowMs, bobScale);
    const float sc = whalePulseScale(i, nowMs);
    g.w *= sc;
    g.h *= sc;
    drawWhale(c, g, col, isToday, isPeak, selT, eyeCol, true);
  }
}

void drawTokensHudTide(NovaCanvas& c, const NovaState& st) {
  const uint16_t bg  = ui::tide::BG_TEAL;
  const uint16_t dim = ui::tide::dimOn(bg);
  c.fillRect(0, 38, UI_W, TIDE_HUD_TOP_BOT - 38, bg);

  if (st.nTokenDays == 0) {
    ui::drawTextCentered(c, ui::fontCjk16(), UI_W / 2, 92, "暂未收到 Token 统计",
                         ui::tide::WHITE, bg);
    ui::drawTextCentered(c, ui::fontCjk14(), UI_W / 2, 122, "等待宿主端推送每日鲸群用量",
                         dim, bg);
    return;
  }

  const uint8_t n = (st.nTokenDays > MAX_TOKEN_DAYS) ? MAX_TOKEN_DAYS : st.nTokenDays;
  if (s_selIdx >= (int)n) s_selIdx = -1;
  const uint64_t maxV = findMaxDayTokens(st);
  const int showIdx = (s_selIdx >= 0) ? s_selIdx : ((int)n - 1);
  const TokenDay& focusDay = st.tokenDays[showIdx];

  // 顶眉标 + 右上角纯黑反色标签
  char dateLbl[32];
  snprintf(dateLbl, sizeof(dateLbl), "%s · %s",
           focusDay.date[0] ? focusDay.date : "--",
           (s_selIdx >= 0) ? "选中用量" : "今日消耗");
  ui::drawText(c, ui::fontCjk14(), UI_SAFE_L, 62, dateLbl, dim, bg);

  char tag[16];
  bool peakTag = (focusDay.tokens == maxV && maxV > 0);
  if (peakTag) snprintf(tag, sizeof(tag), "PEAK");
  else if (s_selIdx >= 0) snprintf(tag, sizeof(tag), "%s", focusDay.date[0] ? focusDay.date : "--");
  else snprintf(tag, sizeof(tag), "TODAY");
  ui::TextMetrics tm = ui::measureText(c, ui::fontAscii14(), tag);
  const int16_t tagW = (int16_t)(tm.w + 18);
  const int16_t tagX = (int16_t)(UI_SAFE_R - tagW);
  c.fillRect(tagX, 46, tagW, 24, ui::tide::SURF_DARK);
  ui::drawTextCenteredInRect(c, ui::fontAscii14(), { tagX, 46, tagW, 24 },
                             tag, ui::tide::WHITE, ui::tide::SURF_DARK);

  // 92px 巨型纯白数字横扫上半屏（如 3031 / 6.61）+ 右侧单位紧贴基线
  char heroNum[24];
  const char* heroUnit = "";
  formatTokenCompact(focusDay.tokens, heroNum, sizeof(heroNum), &heroUnit);
  ui::drawText(c, ui::fontNum92(), UI_SAFE_L, 144, heroNum, ui::tide::WHITE, bg);
  if (heroUnit[0]) {
    ui::TextMetrics nm = ui::measureText(c, ui::fontNum92(), heroNum);
    ui::drawText(c, ui::fontCjk16(), (int16_t)(UI_SAFE_L + nm.w + 8), 140,
                 heroUnit, dim, bg);
  }
}

void drawTokensFootTide(NovaCanvas& c, const NovaState& st) {
  const uint16_t bg  = ui::tide::BG_TEAL;
  const uint16_t dim = ui::tide::dimOn(bg);
  c.fillRect(0, TIDE_FOOT_LINE_Y - 2, UI_W, UI_H - (TIDE_FOOT_LINE_Y - 2), bg);
  c.fillRect(0, TIDE_FOOT_LINE_Y, UI_W, 2, ui::tide::TEAL_LINE);

  const uint8_t n = (st.nTokenDays > MAX_TOKEN_DAYS) ? MAX_TOKEN_DAYS : st.nTokenDays;
  uint64_t avgV = st.tokenAvgOverride;
  if (avgV == 0 && n > 0) {
    uint64_t sum = 0;
    for (uint8_t i = 0; i < n; i++) sum += st.tokenDays[i].tokens;
    avgV = sum / n;
  }

  char avgStr[24];
  const char* avgUnit = "";
  formatTokenCompact(avgV, avgStr, sizeof(avgStr), &avgUnit);

  char avgLine[48];
  snprintf(avgLine, sizeof(avgLine), "日均 %s%s", avgStr, avgUnit);
  char cacheLine[32];
  snprintf(cacheLine, sizeof(cacheLine), "缓存 %.1f%%", st.tokenCachePct);

  ui::drawText(c, ui::fontCjk16(), UI_SAFE_L, 396, avgLine, ui::tide::WHITE, bg);
  ui::drawTextRight(c, ui::fontCjk16(), UI_SAFE_R, 396, cacheLine, ui::tide::WHITE, bg);

  char hint[64];
  if (s_selIdx >= 0) {
    snprintf(hint, sizeof(hint), "已选 %s · 再点恢复今日",
             st.tokenDays[s_selIdx].date[0] ? st.tokenDays[s_selIdx].date : "--");
  } else {
    snprintf(hint, sizeof(hint), "%u 条鲸一起游 · 点鲸鱼看精确用量", (unsigned)n);
  }
  ui::drawText(c, ui::fontCjk14(), UI_SAFE_L, 424, hint, dim, bg);
}

void drawTokensTide(NovaCanvas& c, const NovaState& st, uint32_t nowMs) {
  c.fillScreen(ui::tide::BG_TEAL);
  ui::tide::drawTopStrip(c, st, 0, ui::tide::BG_TEAL);
  drawTokensHudTide(c, st);
  drawWhaleSchoolTide(c, st, settingsGet(), nowMs);
  drawTokensFootTide(c, st);
}

// ── 值班簿（CLAUDE）Token 页：砖堆账本 ────────────────────────────────
// 设计真值：design-preview/tokens.html 的 LD / TL / chartGeom / drawColumn / clawdPose。
// 老主题（OCEAN 鲸群 / TIDE 深翠）一行未改；CLAUDE 走独立状态机 + 脏矩形表：
// 整屏推一次实测 25–40ms，动画期间只推「这一帧真变过的像素」（30fps 预算 33ms）。
namespace cl = ui::claude;

constexpr float   kTokBrickTokens   = 5.0e7f;   // 1 砖 = 5000 万
constexpr int16_t kTokBw            = 18;       // 砖宽（稿子固定 18px）
constexpr int16_t kTokBandTop       = 166;      // 图表带清屏上沿（给 ±2 烧屏偏移留余量）
constexpr int16_t kTokBandBottom    = 384;      // 清到 ruleB 之前

// 入场 / 待机 / 跳跃时序，与稿子 TL 同表。
constexpr uint32_t kTokStaggerMs    = 40;
constexpr uint32_t kTokGrowMs       = 200;
constexpr uint32_t kTokDropStartMs  = 300;
constexpr uint32_t kTokLandMs       = 720;
constexpr uint32_t kTokSquashMs     = 90;
constexpr uint32_t kTokReboundMs    = 160;
constexpr int16_t  kTokReboundPx    = 6;
constexpr uint32_t kTokWaveStartMs  = kTokLandMs + kTokSquashMs + kTokReboundMs;
constexpr uint32_t kTokWaveCycleMs  = 2600;
constexpr uint32_t kTokBlinkFirstMs = 600;
constexpr uint32_t kTokBlinkMs      = 110;
constexpr uint32_t kTokDoubleGapMs  = 110;
constexpr uint32_t kTokHopCrouchMs  = 60;
constexpr uint32_t kTokHopLandMs    = 80;
constexpr uint32_t kTokDustLifeMs   = 320;
constexpr uint8_t  kTokDustPerHit   = 5;
constexpr uint8_t  kTokDustMax      = 8;
constexpr uint8_t  kTokDmgMax       = 12;

inline uint8_t tokDays(const NovaState& st) {
  return (st.nTokenDays > MAX_TOKEN_DAYS) ? (uint8_t)MAX_TOKEN_DAYS : st.nTokenDays;
}

struct TokGeom {
  uint8_t n;
  float   colW;
};

TokGeom tokGeomFor(uint8_t n) {
  TokGeom g{};
  g.n = (n == 0) ? (uint8_t)1 : n;
  g.colW = (float)(cl::X1 - cl::X0) / (float)g.n;
  return g;
}

// 列中心 / 砖左缘：稿子是 cx = left + i*colW + colW/2，bx = round(cx - bw/2)。
inline float tokCxF(const TokGeom& g, int i) {
  return (float)(cl::X0 + 1) + (float)i * g.colW + g.colW * 0.5f;
}

inline int16_t tokBxOf(const TokGeom& g, int i) {
  return (int16_t)lroundf(tokCxF(g, i) - (float)kTokBw * 0.5f);
}

inline float tokBricksOf(uint64_t tok) { return (float)tok / kTokBrickTokens; }

struct TokMetrics {
  float   maxB;     // 半砖量化后的顶格砖数
  int16_t step;     // 一砖一步（含 2px 缝）
  int16_t brickH;   // 砖本体高
  int16_t capH;     // 砖顶实心盖（新量）
};

TokMetrics tokMetricsFor(const NovaState& st) {
  TokMetrics m{};
  float maxTok = 0.0f;
  const uint8_t n = tokDays(st);
  for (uint8_t i = 0; i < n; i++) {
    const float b = tokBricksOf(st.tokenDays[i].tokens);
    if (b > maxTok) maxTok = b;
  }
  m.maxB = ceilf(maxTok * 2.0f) * 0.5f;      // 半砖量化
  if (m.maxB < 0.5f) m.maxB = 0.5f;
  const float chartH = (float)(cl::tokChartBot - cl::tokChartTop);
  float step = floorf(chartH / m.maxB);
  if (step < 8.0f) step = 8.0f;
  m.step = (int16_t)step;
  m.brickH = (int16_t)(m.step - 2);
  float cache = st.tokenCachePct;
  if (cache < 0.0f) cache = 0.0f;
  if (cache > 99.9f) cache = 99.9f;          // 100% 时 capH 会归零，留 2px 下限
  float cap = roundf((float)m.step * (1.0f - cache / 100.0f) * 1.6f);
  if (cap < 2.0f) cap = 2.0f;
  m.capH = (int16_t)cap;
  return m;
}

int16_t tokColTotalH(const TokenDay& d, const TokMetrics& m) {
  const float b = tokBricksOf(d.tokens);
  const int full = (int)floorf(b);
  const bool half = (b - (float)full) >= 0.5f;
  return (int16_t)(full * m.step + (half ? m.step / 2 : 0));
}

int16_t tokColTopY(const TokenDay& d, const TokMetrics& m) {
  return (int16_t)(cl::tokChartBot - tokColTotalH(d, m));
}

// 音频波形循环推高：入场完成后，从左到右循环扫过一道高斯波峰 + 轻微律动。
// 电脑有任务在跑（st.run > 0）时波速加快、幅度略高；0-token 列保持贴底。
int16_t tokColWaveLiftPx(const NovaState& st, uint8_t i, uint8_t n, const TokMetrics& m,
                         uint32_t tSinceEnter) {
  if (n == 0 || i >= n || st.tokenDays[i].tokens == 0) return 0;
  if (tSinceEnter < kTokWaveStartMs) return 0;
  const uint32_t wt = tSinceEnter - kTokWaveStartMs;
  const uint32_t cycleMs = (st.run > 0) ? 1800u : kTokWaveCycleMs;
  const float u = (float)(wt % cycleMs) / (float)cycleMs;
  const float wavePos = -0.22f + u * 1.44f;
  const float colPos = (n > 1) ? ((float)i / (float)(n - 1)) : 0.5f;
  const float dist = colPos - wavePos;
  const float bell = expf(-(dist * dist) / (2.0f * 0.13f * 0.13f));
  const float ripple = 0.5f + 0.5f * sinf((float)wt * 0.0042f - colPos * 5.2f);
  const float amp = bell * 0.85f + ripple * 0.15f;
  const int16_t baseH = tokColTotalH(st.tokenDays[i], m);
  const int16_t maxAvail = (int16_t)((cl::tokChartBot - cl::tokChartTop) - baseH);
  if (maxAvail <= 0) return 0;
  const float scale = (st.run > 0) ? 1.40f : 1.25f;
  int16_t lift = (int16_t)lroundf(amp * ((float)m.step * scale));
  if (lift > maxAvail) lift = maxAvail;
  return (lift > 0) ? lift : 0;
}

int16_t tokColAnimTopY(const NovaState& st, uint8_t i, uint8_t n, const TokMetrics& m,
                       uint32_t tSinceEnter) {
  const int16_t baseH = tokColTotalH(st.tokenDays[i], m);
  const int16_t lift = tokColWaveLiftPx(st, i, n, m, tSinceEnter);
  return (int16_t)(cl::tokChartBot - (baseH + lift));
}

uint64_t tokSumTokens(const NovaState& st) {
  const uint8_t n = tokDays(st);
  uint64_t sum = 0;
  for (uint8_t i = 0; i < n; i++) sum += st.tokenDays[i].tokens;
  return sum;
}

uint64_t tokDailyAvg(const NovaState& st) {
  if (st.tokenAvgOverride > 0) return st.tokenAvgOverride;
  const uint8_t n = tokDays(st);
  return (n > 0) ? (tokSumTokens(st) / n) : 0;
}

uint64_t tokMaxTokens(const NovaState& st) {
  uint64_t maxV = 0;
  const uint8_t n = tokDays(st);
  for (uint8_t i = 0; i < n; i++) {
    if (st.tokenDays[i].tokens > maxV) maxV = st.tokenDays[i].tokens;
  }
  return maxV;
}

void tokDrawHero(NovaCanvas& c, const NovaState& st, int16_t ox, int16_t oy) {
  const ui::claude::Palette& T = cl::T();
  const uint8_t n = tokDays(st);
  if (n == 0) return;
  const int idx = (s_selIdx >= 0 && s_selIdx < (int)n) ? s_selIdx : (int)n - 1;
  const TokenDay& d = st.tokenDays[idx];
  const bool sel = (s_selIdx >= 0);

  char num[24];
  const char* unit = "";
  formatTokenCompact(d.tokens, num, sizeof(num), &unit);
  ui::drawText(c, ui::fontNum46(), (int16_t)(cl::X0 + ox), (int16_t)(cl::tokHeroBase + oy),
               num, sel ? T.accentInk : T.ink, T.bg);
  if (unit[0]) {
    const uint16_t adv = ui::textAdvance(c, ui::fontNum46(), num);
    ui::drawText(c, ui::fontCjk16(), (int16_t)(cl::X0 + adv + 7 + ox),
                 (int16_t)(cl::tokHeroBase - 4 + oy), unit, T.dim, T.bg);
  }

  // 右侧身份标：一眼读出大字正在报哪一天。
  char tag[40];
  const bool isPeak = (d.tokens == tokMaxTokens(st));
  const bool isToday = (idx == (int)n - 1);
  if (sel) {
    snprintf(tag, sizeof(tag), "%s%s", d.date[0] ? d.date : "--",
             isPeak ? " · 峰值" : (isToday ? " · 今日" : ""));
  } else {
    snprintf(tag, sizeof(tag), "今日 · %s", d.date[0] ? d.date : "--");
  }
  cl::textRight(c, ui::fontCjk14(), (int16_t)(cl::X1 + ox),
                (int16_t)(cl::tokHeroBase - 18 + oy), tag,
                sel ? T.accentInk : T.muted, T.bg);

  char fnum[16];
  const char* funit = "";
  const double cache = (double)st.tokenCachePct;
  const uint64_t fresh = (uint64_t)((double)d.tokens * (1.0 - cache / 100.0));
  formatTokenCompact(fresh, fnum, sizeof(fnum), &funit);
  char sub[64];
  snprintf(sub, sizeof(sub), "新 %s%s · 缓存 %.1f%%", fnum, funit, cache);
  ui::drawText(c, ui::fontCjk14(), (int16_t)(cl::X0 + ox), (int16_t)(cl::tokSubBase + oy),
               sub, T.dim, T.bg);
}

void tokDrawChrome(NovaCanvas& c, const NovaState& st, int16_t ox, int16_t oy) {
  const ui::claude::Palette& T = cl::T();
  char note[32];
  {
    char num[16];
    const char* unit = "";
    formatTokenCompact((uint64_t)kTokBrickTokens, num, sizeof(num), &unit);
    snprintf(note, sizeof(note), "1 砖 %s%s", num, unit);
  }
  cl::eyebrow(c, "TOKEN", "用量账本", note, T.accent, false, ui::fontCjk14(), ox, oy);
  tokDrawHero(c, st, ox, oy);
}

// 「11/29」「11-29」都只取末两位；不足两位就整串。
inline const char* tokDayLabel(const TokenDay& d) {
  const char* s = d.date;
  if (!s[0]) return "--";
  const size_t len = strlen(s);
  return (len > 2) ? (s + len - 2) : s;
}

enum class TokPhase : uint8_t { INTRO, IDLE, HOP };
enum class TokExpr : uint8_t { NORMAL, X, SHUT };

struct TokDust {
  float    x, y, vx, vy;
  uint32_t t0;
};

struct TokAnim {
  bool     started;
  uint32_t t0;
  uint32_t advancedMs;
  TokPhase phase;
  bool     introDusted;
  int8_t   lastIdx;
  int8_t   clawdIdx;
  bool     hopActive;
  uint32_t hopStart;
  uint16_t hopDur;
  float    fx, fy, tx, ty, apex;
  int16_t  hopFrom, hopTo;
  uint32_t blinkUntil;
  uint32_t nextBlink;
  uint8_t  blinkCombo;
  uint32_t nextIdleHopMs;
  uint32_t lastSparkMs;
  uint32_t landAt;
  uint8_t  nDust;
  TokDust  dust[kTokDustMax];
  uint32_t rng;
};

TokAnim s_tok;

struct TokPose {
  bool    visible;
  int16_t x;        // 中心 x
  int16_t y;        // 脚底 y
  float   stretch;
  float   squash;
  TokExpr expr;
};

inline uint32_t tokRand() {
  uint32_t v = s_tok.rng ? s_tok.rng : 0x3D27u;
  v ^= v << 13;
  v ^= v >> 17;
  v ^= v << 5;
  s_tok.rng = v;
  return v;
}

inline float tokRand01() { return (float)(tokRand() & 0xFFFFu) / 65535.0f; }

void tokAnimRestart(uint32_t nowMs) {
  memset(&s_tok, 0, sizeof(s_tok));
  s_tok.started = true;
  s_tok.t0 = nowMs;
  s_tok.advancedMs = nowMs;
  s_tok.phase = TokPhase::INTRO;
  s_tok.lastIdx = -1;
  s_tok.clawdIdx = -1;
  s_tok.rng = 0x3D27u;
}

void tokAnimClear() {
  memset(&s_tok, 0, sizeof(s_tok));   // started=false：下一帧按当时的 nowMs 起算入场
  s_tok.phase = TokPhase::INTRO;
  s_tok.lastIdx = -1;
  s_tok.clawdIdx = -1;
  s_tok.rng = 0x3D27u;
}

void tokSpawnDust(int16_t cx, int16_t baseY, uint32_t nowMs) {
  for (uint8_t k = 0; k < kTokDustPerHit; k++) {
    TokDust& d = (s_tok.nDust < kTokDustMax) ? s_tok.dust[s_tok.nDust++]
                                             : s_tok.dust[k % kTokDustMax];
    d.x  = (float)cx + (tokRand01() * 18.0f - 9.0f);
    d.y  = (float)baseY - tokRand01() * 3.0f;
    d.vx = (tokRand01() - 0.5f) * 2.6f;
    d.vy = -tokRand01() * 1.6f - 0.4f;
    d.t0 = nowMs;
  }
}

void tokSpawnSpark(int16_t cx, int16_t topY, uint32_t nowMs) {
  for (uint8_t k = 0; k < 2; k++) {
    TokDust& d = (s_tok.nDust < kTokDustMax) ? s_tok.dust[s_tok.nDust++]
                                             : s_tok.dust[k % kTokDustMax];
    d.x  = (float)cx + (tokRand01() * 10.0f - 5.0f);
    d.y  = (float)topY - 2.0f;
    d.vx = (tokRand01() - 0.5f) * 0.9f;
    d.vy = -1.0f - tokRand01() * 0.9f;
    d.t0 = nowMs;
  }
}

void tokPruneDust(uint32_t nowMs) {
  for (uint8_t i = 0; i < s_tok.nDust;) {
    if ((uint32_t)(nowMs - s_tok.dust[i].t0) > kTokDustLifeMs) {
      s_tok.dust[i] = s_tok.dust[s_tok.nDust - 1];
      s_tok.nDust--;
    } else {
      i++;
    }
  }
}

void tokDustPos(const TokDust& d, uint32_t nowMs, float* x, float* y, float* alpha) {
  const float age = (float)((uint32_t)(nowMs - d.t0));
  const float f = age / 16.7f;                      // 稿子按 60fps 逐帧积分，这里按时间折算
  *x = d.x + d.vx * f;
  *y = d.y + d.vy * f + 0.09f * f * f;
  *alpha = 1.0f - age / (float)kTokDustLifeMs;
  if (*alpha < 0.0f) *alpha = 0.0f;
}

void tokAnchor(const NovaState& st, const TokGeom& g, const TokMetrics& m,
               uint32_t nowMs, int* outIdx, float* outX, float* outY) {
  const uint8_t n = tokDays(st);
  const int homeIdx = (s_selIdx >= 0 && s_selIdx < (int)n) ? s_selIdx : ((int)n - 1);
  int idx = (s_tok.clawdIdx >= 0 && s_tok.clawdIdx < (int)n) ? (int)s_tok.clawdIdx : homeIdx;
  if (idx < 0) idx = 0;
  const uint32_t t = (s_tok.started && nowMs >= s_tok.t0) ? (nowMs - s_tok.t0) : 0u;
  *outIdx = idx;
  *outX = tokCxF(g, idx);
  *outY = (float)tokColAnimTopY(st, (uint8_t)idx, n, m, t) - 2.0f;
}

void tokBeginHop(const NovaState& st, const TokGeom& g, const TokMetrics& m,
                 uint32_t nowMs, int fromIdx, int targetIdx, float fxx, float fyy) {
  const uint8_t n = tokDays(st);
  if (n == 0) return;
  const uint32_t t = (s_tok.started && nowMs >= s_tok.t0) ? (nowMs - s_tok.t0) : 0u;
  const float txx = tokCxF(g, targetIdx);
  const float tyy = (float)tokColAnimTopY(st, (uint8_t)targetIdx, n, m, t) - 2.0f;

  const int span = (targetIdx > fromIdx) ? (targetIdx - fromIdx) : (fromIdx - targetIdx);
  int dur = 200 + 18 * span;
  if (dur < 240) dur = 240;
  if (dur > 440) dur = 440;

  int lo = (fromIdx < targetIdx) ? fromIdx : targetIdx;
  int hi = (fromIdx < targetIdx) ? targetIdx : fromIdx;
  float highest = (fyy < tyy) ? fyy : tyy;
  for (int k = lo; k <= hi && k < (int)n; k++) {
    const float top = (float)tokColAnimTopY(st, (uint8_t)k, n, m, t);
    if (top < highest) highest = top;
  }
  float apex = ((fyy < tyy) ? fyy : tyy) - highest + 26.0f;
  if (apex < 22.0f) apex = 22.0f;

  s_tok.hopActive = true;
  s_tok.phase = TokPhase::HOP;
  s_tok.hopStart = nowMs;
  s_tok.hopDur = (uint16_t)dur;
  s_tok.fx = fxx;
  s_tok.fy = fyy;
  s_tok.tx = txx;
  s_tok.ty = tyy;
  s_tok.apex = apex;
  s_tok.hopFrom = (int16_t)fromIdx;
  s_tok.hopTo = (int16_t)targetIdx;
}

// 一帧只推进一次；同 nowMs 重复调用直接返回（全量重绘 + 局部重绘可能撞同一帧）。
void tokAdvance(const NovaState& st, uint32_t nowMs) {
  const uint8_t n = tokDays(st);
  if (n == 0) { s_tok.nDust = 0; return; }
  if (!s_tok.started) {
    s_tok.started = true;
    s_tok.t0 = nowMs;
    s_tok.advancedMs = nowMs;
    s_tok.phase = TokPhase::INTRO;
    s_tok.introDusted = false;
    s_tok.lastIdx = -1;
    s_tok.clawdIdx = -1;
    s_tok.nDust = 0;
  }
  if (s_tok.advancedMs == nowMs) return;
  s_tok.advancedMs = nowMs;

  if (s_selIdx >= (int)n) s_selIdx = -1;

  const TokGeom g = tokGeomFor(n);
  const TokMetrics m = tokMetricsFor(st);
  int idx = 0;
  float ax = 0.0f, ay = 0.0f;
  tokAnchor(st, g, m, nowMs, &idx, &ax, &ay);

  const uint32_t t = (nowMs >= s_tok.t0) ? (nowMs - s_tok.t0) : 0u;

  if (s_tok.phase == TokPhase::INTRO) {
    if (!s_tok.introDusted && t >= kTokLandMs) {
      s_tok.introDusted = true;
      tokSpawnDust((int16_t)lroundf(ax), (int16_t)lroundf(ay), nowMs);
    }
    if (t >= kTokWaveStartMs) {
      s_tok.phase = TokPhase::IDLE;
      s_tok.lastIdx = (int8_t)idx;
      s_tok.clawdIdx = (int8_t)idx;
      s_tok.nextBlink = nowMs + kTokBlinkFirstMs;
      s_tok.nextIdleHopMs = nowMs + 2800u + (uint32_t)(tokRand01() * 1800.0f);
    }
  }
  if (s_tok.phase == TokPhase::IDLE && (int32_t)(nowMs - s_tok.nextBlink) >= 0) {
    s_tok.blinkUntil = nowMs + kTokBlinkMs;
    if (s_tok.blinkCombo > 0) {
      s_tok.blinkCombo = 0;
      s_tok.nextBlink = nowMs + 2200u + (uint32_t)(tokRand01() * 2000.0f);
    } else if (tokRand01() < 0.35f) {
      s_tok.blinkCombo = 1;
      s_tok.nextBlink = nowMs + kTokBlinkMs + kTokDoubleGapMs;
    } else {
      s_tok.nextBlink = nowMs + 2200u + (uint32_t)(tokRand01() * 2000.0f);
    }
  }
  if (s_tok.hopActive) {
    const uint32_t local = (uint32_t)(nowMs - s_tok.hopStart);
    if (local >= (uint32_t)kTokHopCrouchMs + (uint32_t)s_tok.hopDur) {
      s_tok.hopActive = false;
      s_tok.phase = TokPhase::IDLE;
      s_tok.landAt = nowMs;
      s_tok.lastIdx = (int8_t)idx;
      s_tok.clawdIdx = (int8_t)idx;
      s_tok.nextBlink = nowMs + 1400u;      // 落地后先别眨眼
      tokSpawnDust((int16_t)lroundf(ax), (int16_t)lroundf(ay), nowMs);
    }
  } else if (s_tok.phase == TokPhase::IDLE && n > 1 && s_tok.nextIdleHopMs != 0 &&
             (int32_t)(nowMs - s_tok.nextIdleHopMs) >= 0) {
    // 长时间待机时，小小 Clawd 在相邻砖柱之间来回跳一跳，偶尔跳回选中/今日列。
    const int homeIdx = (s_selIdx >= 0 && s_selIdx < (int)n) ? s_selIdx : ((int)n - 1);
    int toIdx = idx;
    if (idx != homeIdx && tokRand01() < 0.55f) {
      toIdx = homeIdx;
    } else {
      static constexpr int8_t kDeltas[4] = { -2, -1, 1, 2 };
      for (int attempt = 0; attempt < 4; attempt++) {
        const int cand = idx + kDeltas[(tokRand() + attempt) & 3u];
        if (cand >= 0 && cand < (int)n && cand != idx) {
          toIdx = cand;
          break;
        }
      }
      if (toIdx == idx) toIdx = (idx > 0) ? (idx - 1) : 1;
    }
    tokBeginHop(st, g, m, nowMs, idx, toIdx, ax, ay);
    s_tok.clawdIdx = (int8_t)toIdx;
    s_tok.lastIdx = (int8_t)toIdx;
    s_tok.nextIdleHopMs = nowMs + 2800u + (uint32_t)(tokRand01() * 2400.0f);
  }
  // 波峰扫过峰值列时，在砖顶冒出 2 颗向上飘散的像素小火花。
  if (s_tok.phase == TokPhase::IDLE && t >= kTokWaveStartMs &&
      (uint32_t)(nowMs - s_tok.lastSparkMs) >= 900u) {
    const uint64_t maxV = tokMaxTokens(st);
    int peakIdx = 0;
    for (uint8_t i = 0; i < n; i++) {
      if (st.tokenDays[i].tokens >= maxV) { peakIdx = (int)i; break; }
    }
    if (st.tokenDays[peakIdx].tokens > 0) {
      const uint32_t wt = t - kTokWaveStartMs;
      const uint32_t cycleMs = (st.run > 0) ? 1800u : kTokWaveCycleMs;
      const float u = (float)(wt % cycleMs) / (float)cycleMs;
      const float wavePos = -0.22f + u * 1.44f;
      const float colPos = (n > 1) ? ((float)peakIdx / (float)(n - 1)) : 0.5f;
      if (fabsf(colPos - wavePos) < 0.055f) {
        s_tok.lastSparkMs = nowMs;
        const int16_t topY = tokColAnimTopY(st, (uint8_t)peakIdx, n, m, t);
        tokSpawnSpark((int16_t)lroundf(tokCxF(g, peakIdx)), topY, nowMs);
      }
    }
  }
  tokPruneDust(nowMs);
}

TokPose tokPose(const NovaState& st, const TokGeom& g, const TokMetrics& m, uint32_t nowMs) {
  TokPose pose{ false, 0, 0, 0.0f, 0.0f, TokExpr::NORMAL };
  const uint8_t n = tokDays(st);
  if (n == 0) return pose;
  int idx = 0;
  float ax = 0.0f, ay = 0.0f;
  tokAnchor(st, g, m, nowMs, &idx, &ax, &ay);
  (void)idx;
  const uint32_t t = (nowMs >= s_tok.t0) ? (nowMs - s_tok.t0) : 0u;

  if (s_tok.phase == TokPhase::HOP && s_tok.hopActive) {
    const uint32_t local = (uint32_t)(nowMs - s_tok.hopStart);
    pose.visible = true;
    if (local < kTokHopCrouchMs) {
      const float cp = (float)local / (float)kTokHopCrouchMs;
      pose.x = (int16_t)lroundf(s_tok.fx);
      pose.y = (int16_t)lroundf(s_tok.fy);
      pose.expr = TokExpr::X;
      pose.squash = sinf(cp * 1.5707963f);
      return pose;
    }
    const float p = ease::clamp01((float)(local - kTokHopCrouchMs) / (float)s_tok.hopDur);
    const float e = ease::inOutCubic(p);
    pose.x = (int16_t)lroundf(ease::lerp(s_tok.fx, s_tok.tx, e));
    const float yb = ease::lerp(s_tok.fy, s_tok.ty, e);
    pose.y = (int16_t)lroundf(yb - 4.0f * s_tok.apex * p * (1.0f - p));
    pose.expr = TokExpr::X;
    pose.stretch = sinf(p * 3.14159265f);
    return pose;
  }

  if (s_tok.phase == TokPhase::INTRO) {
    if (t < kTokDropStartMs) return pose;
    if (t < kTokLandMs) {
      const float p = (float)(t - kTokDropStartMs) / (float)(kTokLandMs - kTokDropStartMs);
      const float e = p * p * p;                      // easeInCubic：越落越快
      const float sx = (float)UI_W - 22.0f;
      const float sy = 26.0f;
      pose.visible = true;
      pose.x = (int16_t)lroundf(ease::lerp(sx, ax, e));
      pose.y = (int16_t)lroundf(ease::lerp(sy, ay, e));
      pose.expr = TokExpr::X;
      pose.stretch = 1.0f;
      return pose;
    }
    const uint32_t landT = t - kTokLandMs;
    if (landT < kTokSquashMs) {
      const float p = (float)landT / (float)kTokSquashMs;
      pose.visible = true;
      pose.x = (int16_t)lroundf(ax);
      pose.y = (int16_t)lroundf(ay);
      pose.expr = TokExpr::X;
      pose.squash = sinf(p * 1.5707963f);
      return pose;
    }
    const uint32_t rebT = landT - kTokSquashMs;
    if (rebT < kTokReboundMs) {
      const float p = (float)rebT / (float)kTokReboundMs;
      pose.visible = true;
      pose.x = (int16_t)lroundf(ax);
      pose.y = (int16_t)lroundf(ay - (float)kTokReboundPx * sinf(p * 3.14159265f));
      pose.expr = (p > 0.5f) ? TokExpr::NORMAL : TokExpr::X;
      float sq = 1.0f - p * 3.0f;
      if (sq < 0.0f) sq = 0.0f;
      pose.squash = sq * 0.6f;
      return pose;
    }
    pose.visible = true;
    pose.x = (int16_t)lroundf(ax);
    pose.y = (int16_t)lroundf(ay);
    return pose;
  }

  // 待机：锚定在选中列（没选中就是今日）的砖顶。
  pose.visible = true;
  pose.x = (int16_t)lroundf(ax);
  pose.y = (int16_t)lroundf(ay);
  pose.expr = (nowMs < s_tok.blinkUntil) ? TokExpr::SHUT : TokExpr::NORMAL;
  if (s_tok.landAt > 0 && (uint32_t)(nowMs - s_tok.landAt) < kTokHopLandMs) {
    const float p = (float)(nowMs - s_tok.landAt) / (float)kTokHopLandMs;
    pose.squash = sinf(p * 1.5707963f);
    pose.expr = TokExpr::NORMAL;
  }
  return pose;
}

ui::Rect tokPoseBox(const TokPose& p) {
  if (!p.visible) return { 0, 0, 0, 0 };
  const int w = (int)lroundf(22.0f + p.squash * 4.0f - p.stretch * 3.0f);
  const int bh = (int)lroundf(11.0f - p.squash * 4.0f + p.stretch * 3.0f);
  const int legH = (p.squash > 0.02f) ? 2 : 3;
  return { (int16_t)(p.x - w / 2 - 1), (int16_t)(p.y - legH - bh - 1),
           (int16_t)(w + 2), (int16_t)(bh + legH + 2) };
}

inline float tokGrowProgress(uint32_t t, uint8_t i) {
  const int32_t raw = (int32_t)t - (int32_t)i * (int32_t)kTokStaggerMs;
  if (raw <= 0) return 0.0f;
  if (raw >= (int32_t)kTokGrowMs) return 1.0f;
  return ease::outCubic((float)raw / (float)kTokGrowMs);
}

// 单列：空心砖 + 砖顶 2px 实心盖。p 由入场动画给出（1 = 长完），liftPx 为音频波推高。
void tokDrawColumn(NovaCanvas& c, const NovaState& st, uint8_t i, const TokGeom& g,
                   const TokMetrics& m, float p, int16_t liftPx, bool selected,
                   int16_t ox, int16_t oy) {
  if (p <= 0.0f) return;
  const ui::claude::Palette& T = cl::T();
  const TokenDay& d = st.tokenDays[i];
  const int16_t totalH = tokColTotalH(d, m);
  const int16_t shownH = (p >= 1.0f)
      ? (int16_t)(totalH + liftPx)
      : (int16_t)lroundf((float)totalH * p);
  const int16_t bx = (int16_t)(tokBxOf(g, i) + ox);
  const uint16_t edge = selected ? T.ink : T.ghost;

  const int blocksFull = shownH / m.step;
  for (int k = 0; k < blocksFull; k++) {
    const int16_t y = (int16_t)(cl::tokChartBot - (k + 1) * m.step + 1 + oy);
    cl::ghostBox(c, bx, y, kTokBw, m.brickH, edge);
  }
  const int rem = shownH - blocksFull * m.step;
  if (rem > 1) {
    const int h = (rem < m.step - 2) ? rem : (m.step - 2);
    const int16_t yTop = (int16_t)(cl::tokChartBot - blocksFull * m.step - h + oy);
    cl::ghostBox(c, bx, yTop, kTokBw, (int16_t)h, edge);
  }
  if (p >= 1.0f && shownH > 0) {
    const int16_t capY = (int16_t)(cl::tokChartBot - shownH + oy);
    const int16_t capH = (m.capH < m.brickH) ? m.capH : m.brickH;
    c.fillRect(bx, capY, kTokBw, capH, selected ? T.ink : T.accent);
  }
}

void tokDrawClawd(NovaCanvas& c, const TokPose& pose, int16_t ox, int16_t oy) {
  if (!pose.visible) return;
  const ui::claude::Palette& T = cl::T();
  const int w = (int)lroundf(22.0f + pose.squash * 4.0f - pose.stretch * 3.0f);
  const int bh = (int)lroundf(11.0f - pose.squash * 4.0f + pose.stretch * 3.0f);
  const int legH = (pose.squash > 0.02f) ? 2 : 3;
  const int cx = pose.x + ox;
  const int baseY = pose.y + oy;

  c.fillRect((int16_t)(cx - w / 2 - 1), (int16_t)(baseY - legH - bh - 1),
             (int16_t)(w + 2), (int16_t)(bh + legH + 2), T.bg);
  static constexpr int8_t kLegs[4] = { -8, -3, 3, 8 };
  for (int k = 0; k < 4; k++) {
    c.fillRect((int16_t)(cx + kLegs[k]), (int16_t)(baseY - legH), 2, (int16_t)legH, T.accent);
  }
  c.fillRect((int16_t)(cx - w / 2), (int16_t)(baseY - legH - bh), (int16_t)w, (int16_t)bh,
             T.accent);

  const int ey = baseY - legH - bh + 2;
  if (pose.expr == TokExpr::X) {
    for (int k = 0; k < 4; k++) {
      c.fillRect((int16_t)(cx - 6 + k), (int16_t)(ey + k), 1, 1, T.bg);
      c.fillRect((int16_t)(cx - 6 + 3 - k), (int16_t)(ey + k), 1, 1, T.bg);
      c.fillRect((int16_t)(cx + 4 + k), (int16_t)(ey + k), 1, 1, T.bg);
      c.fillRect((int16_t)(cx + 4 + 3 - k), (int16_t)(ey + k), 1, 1, T.bg);
    }
  } else if (pose.expr == TokExpr::SHUT) {
    c.fillRect((int16_t)(cx - 6), (int16_t)(ey + 2), 3, 1, T.bg);
    c.fillRect((int16_t)(cx + 3), (int16_t)(ey + 2), 3, 1, T.bg);
  } else {
    const int eh = ((bh - 3) < 5) ? (bh - 3) : 5;
    if (eh > 0) {
      c.fillRect((int16_t)(cx - 6), (int16_t)ey, 2, (int16_t)eh, T.bg);
      c.fillRect((int16_t)(cx + 4), (int16_t)ey, 2, (int16_t)eh, T.bg);
    }
  }
}

void tokDrawDust(NovaCanvas& c, uint32_t nowMs, int16_t ox, int16_t oy) {
  if (s_tok.nDust == 0) return;
  const ui::claude::Palette& T = cl::T();
  for (uint8_t i = 0; i < s_tok.nDust; i++) {
    float x, y, a;
    tokDustPos(s_tok.dust[i], nowMs, &x, &y, &a);
    if (a <= 0.02f) continue;
    const uint16_t col = ui::blend565(T.bg, T.accent, (uint8_t)lroundf(a * 255.0f));
    c.fillRect((int16_t)lroundf(x + ox), (int16_t)lroundf(y + oy), 2, 2, col);
  }
}

// 眉标 + hero + 副行（不含顶栏和 ruleA）。
// 图表带：底轴 / 日均虚线 / 砖柱 / 峰值标 / 日期 / 尘土 / Clawd。
void tokDrawChart(NovaCanvas& c, const NovaState& st, uint32_t nowMs, const TokGeom& g,
                  const TokMetrics& m, int16_t ox, int16_t oy) {
  const ui::claude::Palette& T = cl::T();
  const uint8_t n = g.n;
  const uint32_t t = (nowMs >= s_tok.t0) ? (nowMs - s_tok.t0) : 0u;

  cl::hline(c, (int16_t)(cl::X0 + ox), (int16_t)(cl::tokChartBot + oy),
            (int16_t)(cl::X1 - cl::X0), T.line2);

  // 日均参考线：稿子是 muted + alpha 0.7 的 2px 点线，文字垫一块底色遮住线。
  const uint64_t avg = tokDailyAvg(st);
  if (avg > 0) {
    const float avgYf = (float)cl::tokChartBot - (float)avg / kTokBrickTokens * (float)m.step;
    if (avgYf > (float)cl::tokChartTop + 2.0f) {
      const int16_t y = (int16_t)(lroundf(avgYf) + oy);
      cl::dottedH(c, (int16_t)(cl::X0 + ox), y, (int16_t)(cl::X1 - cl::X0),
                  ui::blend565(T.bg, T.muted, 178), 2, 4);
      char num[16];
      const char* unit = "";
      formatTokenCompact(avg, num, sizeof(num), &unit);
      char lbl[40];
      snprintf(lbl, sizeof(lbl), "日均 %s%s", num, unit);
      const uint16_t lw = ui::textAdvance(c, ui::fontCjk14(), lbl);
      c.fillRect((int16_t)(cl::X0 + ox), (int16_t)(y - 20), (int16_t)(lw + 5), 16, T.bg);
      ui::drawText(c, ui::fontCjk14(), (int16_t)(cl::X0 + 1 + ox), (int16_t)(y - 6), lbl,
                   T.muted, T.bg);
    }
  }

  const uint64_t maxV = tokMaxTokens(st);
  int peakIdx = 0;
  for (uint8_t i = 0; i < n; i++) {
    if (st.tokenDays[i].tokens >= maxV) { peakIdx = (int)i; break; }
  }

  for (uint8_t i = 0; i < n; i++) {
    const bool selected = (s_selIdx == (int)i);
    const float p = tokGrowProgress(t, i);
    const int16_t lift = (p >= 1.0f) ? tokColWaveLiftPx(st, i, n, m, t) : 0;
    tokDrawColumn(c, st, i, g, m, p, lift, selected, ox, oy);
    if (p >= 1.0f && (int)i == peakIdx && !selected) {
      char num[16];
      const char* unit = "";
      formatTokenCompact(st.tokenDays[i].tokens, num, sizeof(num), &unit);
      const int16_t top = (int16_t)(tokColAnimTopY(st, i, n, m, t) + oy);
      ui::drawTextCentered(c, ui::fontAscii14(), (int16_t)(lroundf(tokCxF(g, i)) + ox),
                           (int16_t)(top - 7), num, T.accentInk, T.bg);
    }
  }

  // 日期行：选中 ink + 下方 16x2 陶土短横；今天 accent；其余 muted。
  for (uint8_t i = 0; i < n; i++) {
    const bool selected = (s_selIdx == (int)i);
    const bool today = (i == (uint8_t)(n - 1));
    const int16_t cx = (int16_t)(lroundf(tokCxF(g, i)) + ox);
    ui::drawTextCentered(c, ui::fontAscii14(), cx, (int16_t)(cl::tokDateBase + oy),
                         tokDayLabel(st.tokenDays[i]),
                         selected ? T.ink : (today ? T.accent : T.muted), T.bg);
    if (selected) {
      c.fillRect((int16_t)(cx - 8), (int16_t)(cl::tokDateBase + 5 + oy), 16, 2, T.accent);
    }
  }

  tokDrawDust(c, nowMs, ox, oy);
  tokDrawClawd(c, tokPose(st, g, m, nowMs), ox, oy);
}

void tokDrawReadout(NovaCanvas& c, const NovaState& st, int16_t ox, int16_t oy) {
  const ui::claude::Palette& T = cl::T();
  const uint8_t n = tokDays(st);
  cl::hline(c, (int16_t)(cl::X0 + ox), (int16_t)(cl::tokRuleB + oy),
            (int16_t)(cl::X1 - cl::X0), T.line);
  cl::elbow(c, (int16_t)(cl::X0 + ox), (int16_t)(cl::tokReadoutBase - 10 + oy), 9, T.muted);

  char left[64];
  char right[32];
  uint16_t leftCol = T.dim;
  uint16_t rightCol = T.muted;
  if (s_selIdx >= 0 && s_selIdx < (int)n) {
    const TokenDay& d = st.tokenDays[s_selIdx];
    char exact[32];
    formatExactTokens(d.tokens, exact, sizeof(exact));
    snprintf(left, sizeof(left), "%s · %s", d.date[0] ? d.date : "--", exact);
    leftCol = T.ink;
    const uint64_t avg = tokDailyAvg(st);
    long rel = 0;
    if (avg > 0) rel = lroundf(((double)d.tokens / (double)avg - 1.0) * 100.0);
    snprintf(right, sizeof(right), "%s%ld%% 日均", (rel >= 0) ? "+" : "", rel);
    rightCol = (rel >= 0) ? T.warn : T.ok;
  } else {
    char num[16];
    const char* unit = "";
    formatTokenCompact(tokSumTokens(st), num, sizeof(num), &unit);
    snprintf(left, sizeof(left), "累计 %s%s · 点砖看当天", num, unit);
    snprintf(right, sizeof(right), "%u 天", (unsigned)n);
  }
  ui::drawText(c, ui::fontCjk14(), (int16_t)(cl::X0 + 12 + ox),
               (int16_t)(cl::tokReadoutBase + oy), left, leftCol, T.bg);
  cl::textRight(c, ui::fontCjk14(), (int16_t)(cl::X1 + ox),
                (int16_t)(cl::tokReadoutBase + oy), right, rightCol, T.bg);
}

void tokDrawEmpty(NovaCanvas& c, const NovaState& st, int16_t ox, int16_t oy) {
  const ui::claude::Palette& T = cl::T();
  cl::star(c, (int16_t)(cl::eyebrowStarX + ox), (int16_t)(cl::eyebrowStarY + oy),
           cl::eyebrowStarR, ui::blend565(T.bg, T.muted, 153));
  int16_t x = (int16_t)(cl::eyebrowTextX + ox);
  ui::drawText(c, ui::fontAscii14(), x, (int16_t)(cl::eyebrowBase + oy), "TOKEN", T.muted, T.bg);
  x = (int16_t)(x + ui::textAdvance(c, ui::fontAscii14(), "TOKEN") + cl::eyebrowSubGap);
  ui::drawText(c, ui::fontCjk14(), x, (int16_t)(cl::eyebrowBase + oy), "· 用量账本", T.dim, T.bg);

  const TokGeom g = tokGeomFor(14);
  cl::hline(c, (int16_t)(cl::X0 + ox), (int16_t)(cl::tokChartBot + oy),
            (int16_t)(cl::X1 - cl::X0), T.line2);
  for (int i = 0; i < 14; i++) {
    cl::ghostBox(c, (int16_t)(tokBxOf(g, i) + ox), (int16_t)(cl::tokChartBot - 11 + oy),
                 kTokBw, 10, T.line2);
  }
  cl::hline(c, (int16_t)(cl::X0 + ox), (int16_t)(cl::tokRuleB + oy),
            (int16_t)(cl::X1 - cl::X0), T.line);
  cl::elbow(c, (int16_t)(cl::X0 + ox), (int16_t)(cl::tokReadoutBase - 10 + oy), 9, T.muted);
  ui::drawText(c, ui::fontCjk14(), (int16_t)(cl::X0 + 12 + ox),
               (int16_t)(cl::tokReadoutBase + oy), "等宿主推送 14 天汇总后自动出现", T.muted, T.bg);
}

// ── 脏矩形：一帧只推变过的地方 ────────────────────────────────────────
ui::Rect tokDmgBuf[kTokDmgMax];
uint8_t  tokDmgN = 0;

void tokDmgAdd(ui::Rect r) {
  if (r.w <= 0 || r.h <= 0) return;
  int16_t x0 = r.x;
  int16_t y0 = r.y;
  int16_t x1 = (int16_t)(r.x + r.w);
  int16_t y1 = (int16_t)(r.y + r.h);
  if (x0 < 0) x0 = 0;
  if (y0 < 0) y0 = 0;
  if (x1 > UI_W) x1 = UI_W;
  if (y1 > UI_H) y1 = UI_H;
  if (x1 <= x0 || y1 <= y0) return;
  ui::Rect n{ x0, y0, (int16_t)(x1 - x0), (int16_t)(y1 - y0) };

  for (uint8_t i = 0; i < tokDmgN; i++) {
    ui::Rect& o = tokDmgBuf[i];
    // 相邻两列的生长条（缝隙 6px）也并掉：QSPI 每次推屏有固定开销（实测 ~1ms），
    // 8 块小矩形反而比 3 块大的慢。
    if (n.x <= o.x + o.w + 20 && o.x <= n.x + n.w + 20 &&
        n.y <= o.y + o.h + 4 && o.y <= n.y + n.h + 4) {
      const int16_t ux0 = (o.x < n.x) ? o.x : n.x;
      const int16_t uy0 = (o.y < n.y) ? o.y : n.y;
      const int16_t ux1 = (int16_t)(((o.x + o.w) > (n.x + n.w)) ? (o.x + o.w) : (n.x + n.w));
      const int16_t uy1 = (int16_t)(((o.y + o.h) > (n.y + n.h)) ? (o.y + o.h) : (n.y + n.h));
      o = { ux0, uy0, (int16_t)(ux1 - ux0), (int16_t)(uy1 - uy0) };
      return;
    }
  }
  if (tokDmgN < kTokDmgMax) {
    tokDmgBuf[tokDmgN++] = n;
  } else {
    // 满了就并进最后一块——宁可多推一点，也不能漏推。
    ui::Rect& o = tokDmgBuf[kTokDmgMax - 1];
    const int16_t ux0 = (o.x < n.x) ? o.x : n.x;
    const int16_t uy0 = (o.y < n.y) ? o.y : n.y;
    const int16_t ux1 = (int16_t)(((o.x + o.w) > (n.x + n.w)) ? (o.x + o.w) : (n.x + n.w));
    const int16_t uy1 = (int16_t)(((o.y + o.h) > (n.y + n.h)) ? (o.y + o.h) : (n.y + n.h));
    o = { ux0, uy0, (int16_t)(ux1 - ux0), (int16_t)(uy1 - uy0) };
  }
}

int16_t tokColShownH(const NovaState& st, uint8_t i, uint8_t n, const TokMetrics& m,
                     uint32_t tSinceEnter) {
  const float p = tokGrowProgress(tSinceEnter, i);
  if (p <= 0.0f) return 0;
  const int16_t totalH = tokColTotalH(st.tokenDays[i], m);
  if (p >= 1.0f) {
    return (int16_t)(totalH + tokColWaveLiftPx(st, i, n, m, tSinceEnter));
  }
  return (int16_t)lroundf((float)totalH * p);
}

ui::Rect tokColumnRectH(const NovaState& st, const TokGeom& g, int i, int16_t colH,
                        int16_t ox, int16_t oy) {
  // 上沿要盖住峰值标（基线 top-7，din17 墨迹顶到 top-19）与选中短横；
  // 峰值列还要左右各放宽 24px——「6.61」这类数字比砖宽，按砖宽切会留半截。
  const int16_t top = (int16_t)(cl::tokChartBot - colH + oy);
  const bool peak = (st.tokenDays[i].tokens == tokMaxTokens(st));
  const int16_t pad = peak ? 26 : 2;
  return { (int16_t)(tokBxOf(g, i) - pad + ox), (int16_t)(top - 22),
           (int16_t)(kTokBw + pad * 2), (int16_t)(colH + 24) };
}

ui::Rect tokDustBBox(uint32_t nowMs, int16_t ox, int16_t oy) {
  ui::Rect r{ 0, 0, 0, 0 };
  for (uint8_t i = 0; i < s_tok.nDust; i++) {
    float x, y, a;
    tokDustPos(s_tok.dust[i], nowMs, &x, &y, &a);
    if (a <= 0.02f) continue;
    const int16_t px = (int16_t)lroundf(x + ox);
    const int16_t py = (int16_t)lroundf(y + oy);
    if (r.w == 0) {
      r = { (int16_t)(px - 1), (int16_t)(py - 1), 4, 4 };
    } else {
      const int16_t x0 = (r.x < px - 1) ? r.x : (int16_t)(px - 1);
      const int16_t y0 = (r.y < py - 1) ? r.y : (int16_t)(py - 1);
      const int16_t x1 = (int16_t)(((r.x + r.w) > (px + 3)) ? (r.x + r.w) : (px + 3));
      const int16_t y1 = (int16_t)(((r.y + r.h) > (py + 3)) ? (r.y + r.h) : (py + 3));
      r = { x0, y0, (int16_t)(x1 - x0), (int16_t)(y1 - y0) };
    }
  }
  return r;
}

struct TokSnap {
  bool     valid;
  float    p[MAX_TOKEN_DAYS];
  int16_t  colH[MAX_TOKEN_DAYS];
  int8_t   sel;
  bool     poseVisible;
  ui::Rect poseBox;
  ui::Rect dustBox;
};

TokSnap s_snap;

void tokBuildDamage(const NovaState& st, const TokGeom& g, const TokMetrics& m,
                    const TokPose& pose, uint32_t nowMs, int16_t ox, int16_t oy) {
  tokDmgN = 0;
  if (!s_snap.valid) {
    tokDmgAdd({ 0, 0, UI_W, UI_H });
    return;
  }
  const uint32_t t = (nowMs >= s_tok.t0) ? (nowMs - s_tok.t0) : 0u;
  const uint8_t n = g.n;
  const uint64_t maxV = tokMaxTokens(st);
  for (uint8_t i = 0; i < n; i++) {
    const float p = tokGrowProgress(t, i);
    const float pp = s_snap.p[i];
    const int16_t hNow = tokColShownH(st, i, n, m, t);
    const int16_t hPrev = s_snap.colH[i];
    if (hNow != hPrev || (p >= 1.0f && pp < 1.0f)) {
      const bool peak = (st.tokenDays[i].tokens >= maxV);
      const int16_t pad = peak ? 26 : 2;
      const int16_t topPad = peak ? 22 : 4;
      const int16_t yNow = (int16_t)(cl::tokChartBot - hNow + oy);
      const int16_t yPrev = (int16_t)(cl::tokChartBot - hPrev + oy);
      const int16_t yMin = (yNow < yPrev) ? yNow : yPrev;
      const int16_t yMax = (yNow > yPrev) ? yNow : yPrev;
      const int blocksNow = hNow / m.step;
      const int blocksPrev = hPrev / m.step;
      if (blocksNow != blocksPrev || (p >= 1.0f && pp < 1.0f)) {
        tokDmgAdd({ (int16_t)(tokBxOf(g, i) - pad + ox), (int16_t)(yMin - topPad),
                    (int16_t)(kTokBw + pad * 2),
                    (int16_t)(cl::tokChartBot + oy - (yMin - topPad) + 2) });
      } else {
        tokDmgAdd({ (int16_t)(tokBxOf(g, i) - pad + ox), (int16_t)(yMin - topPad),
                    (int16_t)(kTokBw + pad * 2),
                    (int16_t)((yMax - yMin) + topPad + m.step + 2) });
      }
    }
  }

  if (s_snap.sel != (int8_t)s_selIdx) {
    if (s_snap.sel >= 0 && s_snap.sel < (int)n) {
      const int16_t hMax = (tokColShownH(st, (uint8_t)s_snap.sel, n, m, t) > s_snap.colH[s_snap.sel])
          ? tokColShownH(st, (uint8_t)s_snap.sel, n, m, t)
          : s_snap.colH[s_snap.sel];
      tokDmgAdd(tokColumnRectH(st, g, s_snap.sel, hMax, ox, oy));
    }
    if (s_selIdx >= 0 && s_selIdx < (int)n) {
      const int16_t hMax = (tokColShownH(st, (uint8_t)s_selIdx, n, m, t) > s_snap.colH[s_selIdx])
          ? tokColShownH(st, (uint8_t)s_selIdx, n, m, t)
          : s_snap.colH[s_selIdx];
      tokDmgAdd(tokColumnRectH(st, g, s_selIdx, hMax, ox, oy));
    }
    tokDmgAdd({ 0, (int16_t)(cl::tokDateBase - 16 + oy), UI_W, 28 });
  }

  if (pose.visible) {
    ui::Rect b = tokPoseBox(pose);
    b.x = (int16_t)(b.x - 1);
    b.y = (int16_t)(b.y - 1);
    b.w = (int16_t)(b.w + 2);
    b.h = (int16_t)(b.h + 2);
    tokDmgAdd(b);
  }
  if (s_snap.poseVisible) tokDmgAdd(s_snap.poseBox);

  const ui::Rect db = tokDustBBox(nowMs, ox, oy);
  if (db.w > 0) tokDmgAdd(db);
  if (s_snap.dustBox.w > 0) tokDmgAdd(s_snap.dustBox);
}

void tokStoreSnapshot(const NovaState& st, const TokGeom& g, const TokMetrics& m,
                      uint32_t nowMs, int16_t ox, int16_t oy) {
  const uint32_t t = (nowMs >= s_tok.t0) ? (nowMs - s_tok.t0) : 0u;
  const uint8_t n = g.n;
  for (uint8_t i = 0; i < n; i++) {
    s_snap.p[i] = tokGrowProgress(t, i);
    s_snap.colH[i] = tokColShownH(st, i, n, m, t);
  }
  s_snap.valid = true;
  s_snap.sel = (int8_t)s_selIdx;
  const TokPose pose = tokPose(st, g, m, nowMs);
  s_snap.poseVisible = pose.visible;
  if (pose.visible) {
    ui::Rect b = tokPoseBox(pose);
    b.x = (int16_t)(b.x - 1);
    b.y = (int16_t)(b.y - 1);
    b.w = (int16_t)(b.w + 2);
    b.h = (int16_t)(b.h + 2);
    s_snap.poseBox = b;
  } else {
    s_snap.poseBox = { 0, 0, 0, 0 };
  }
  s_snap.dustBox = tokDustBBox(nowMs, ox, oy);
}

void drawTokensClaude(NovaCanvas& c, const NovaState& st, uint32_t nowMs) {
  const ui::claude::Palette& T = cl::T();
  const int16_t ox = ui::burnOffsetX(st.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.burnInStep);
  c.fillRect(0, 0, UI_W, UI_H, T.bg);
  cl::topBar(c, st);
  tokAdvance(st, nowMs);

  const uint8_t n = tokDays(st);
  if (n == 0) {
    tokDrawEmpty(c, st, ox, oy);
    cl::footer(c, 0, 6, cl::sigForPet(settingsGet().petKind), ox, oy);
    s_snap.valid = false;
    return;
  }

  const TokGeom g = tokGeomFor(n);
  const TokMetrics m = tokMetricsFor(st);
  tokDrawChrome(c, st, ox, oy);
  tokDrawChart(c, st, nowMs, g, m, ox, oy);
  tokDrawReadout(c, st, ox, oy);
  cl::footer(c, 0, 6, cl::sigForPet(settingsGet().petKind), ox, oy);
  tokStoreSnapshot(st, g, m, nowMs, ox, oy);
}

void drawTokensClaudeStage(NovaCanvas& c, const NovaState& st, uint32_t nowMs) {
  const uint8_t n = tokDays(st);
  if (n == 0) return;
  const ui::claude::Palette& T = cl::T();
  const int16_t ox = ui::burnOffsetX(st.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.burnInStep);
  const TokGeom g = tokGeomFor(n);
  const TokMetrics m = tokMetricsFor(st);

  tokAdvance(st, nowMs);
  const TokPose pose = tokPose(st, g, m, nowMs);

  // Clawd 入场要飞过标题带（稿子从右上 y=26 落下来），那一段得连天空一起重画。
  const bool skyDirty =
      (pose.visible && tokPoseBox(pose).y < kTokBandTop) ||
      (s_snap.valid && s_snap.poseVisible && s_snap.poseBox.y < kTokBandTop);

  tokBuildDamage(st, g, m, pose, nowMs, ox, oy);

  if (skyDirty) {
    c.fillRect(0, 0, UI_W, kTokBandTop, T.bg);
    cl::topBar(c, st);
    tokDrawChrome(c, st, ox, oy);
  }
  c.fillRect(0, kTokBandTop, UI_W, (int16_t)(kTokBandBottom - kTokBandTop), T.bg);
  tokDrawChart(c, st, nowMs, g, m, ox, oy);
  tokStoreSnapshot(st, g, m, nowMs, ox, oy);
}

void drawTokensClaudeHud(NovaCanvas& c, const NovaState& st) {
  const ui::claude::Palette& T = cl::T();
  const int16_t ox = ui::burnOffsetX(st.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.burnInStep);
  const uint8_t n = tokDays(st);
  if (n == 0) {
    drawTokensClaude(c, st, st.nowMs);
    return;
  }
  c.fillRect(0, 92, UI_W, 74, T.bg);
  tokDrawHero(c, st, ox, oy);
  c.fillRect(0, 382, UI_W, 36, T.bg);
  tokDrawReadout(c, st, ox, oy);
}

// 起跳：从「改选中之前」的真实位置弹到新列的砖顶。
// 稿子的 pointerdown 是先改 sel 再取 pose（会瞬移到新列再原地弹），那是 bug；
// updateAnim 那条自动路径用的才是旧列位置，这里按意图实现。
void tokStartHop(const NovaState& st, const TokGeom& g, const TokMetrics& m,
                 uint32_t nowMs, const TokPose& pose) {
  const uint8_t n = tokDays(st);
  if (n == 0) return;
  const int targetIdx = (s_selIdx >= 0 && s_selIdx < (int)n) ? s_selIdx : (int)n - 1;
  const int fromIdx = (s_tok.clawdIdx >= 0 && s_tok.clawdIdx < (int)n)
      ? (int)s_tok.clawdIdx
      : ((s_tok.lastIdx >= 0) ? s_tok.lastIdx : targetIdx);
  const uint32_t t = (s_tok.started && nowMs >= s_tok.t0) ? (nowMs - s_tok.t0) : 0u;
  const float fxx = pose.visible ? (float)pose.x : tokCxF(g, fromIdx);
  const float fyy = pose.visible
      ? (float)pose.y
      : ((float)tokColAnimTopY(st, (uint8_t)fromIdx, n, m, t) - 2.0f);
  tokBeginHop(st, g, m, nowMs, fromIdx, targetIdx, fxx, fyy);
}

UiAction tokTapClaude(int16_t x, int16_t y, const NovaState& st, uint32_t nowMs) {
  const uint8_t n = tokDays(st);
  if (n == 0) return UiAction{};
  const int16_t ox = ui::burnOffsetX(st.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.burnInStep);
  const int16_t lx = (int16_t)(x - ox);
  const int16_t ly = (int16_t)(y - oy);

  tokAdvance(st, nowMs);                    // 先把状态推到当下，入场中点按不排跳跃
  const TokGeom g = tokGeomFor(n);
  const TokMetrics m = tokMetricsFor(st);
  const TokPose poseBefore = tokPose(st, g, m, nowMs);   // 先取位置：改完 sel 锚点就变了

  // 彩蛋：直接戳中小小 Clawd 本体，原地受惊高跳 + 冒尘土 + 电子音（不改当前选中日）。
  if (s_tok.phase != TokPhase::INTRO && poseBefore.visible) {
    const ui::Rect pb = tokPoseBox(poseBefore);
    if (lx >= pb.x - 6 && lx <= pb.x + pb.w + 6 &&
        ly >= pb.y - 6 && ly <= pb.y + pb.h + 6) {
      const int curIdx = (s_tok.clawdIdx >= 0 && s_tok.clawdIdx < (int)n)
          ? (int)s_tok.clawdIdx
          : ((s_selIdx >= 0 && s_selIdx < (int)n) ? s_selIdx : (int)n - 1);
      tokBeginHop(st, g, m, nowMs, curIdx, curIdx, (float)poseBefore.x, (float)poseBefore.y);
      s_tok.apex = 30.0f;
      s_tok.hopDur = 320;
      s_tok.nextIdleHopMs = nowMs + 3500u;
      tokSpawnDust(poseBefore.x, poseBefore.y, nowMs);
      return UiAction{ UiAction::TOKENS_REDRAW, -2 };
    }
  }

  if (ly < (int16_t)(cl::tokChartTop - 12) || ly > (int16_t)(cl::tokDateBase + 8)) {
    return UiAction{};
  }
  const int i = (int)floorf((float)(lx - cl::X0) / g.colW);
  if (i < 0 || i >= (int)n) return UiAction{};

  const int prevSel = s_selIdx;
  s_selIdx = (s_selIdx == i) ? -1 : i;
  if (s_selIdx < 0 && prevSel < 0) return UiAction{};

  if (s_tok.phase != TokPhase::INTRO) {
    const int targetIdx = (s_selIdx >= 0) ? s_selIdx : (int)n - 1;
    const int fromIdx = (s_tok.clawdIdx >= 0 && s_tok.clawdIdx < (int)n)
        ? (int)s_tok.clawdIdx
        : ((s_tok.lastIdx >= 0) ? s_tok.lastIdx : targetIdx);
    if (targetIdx != fromIdx || s_tok.hopActive) tokStartHop(st, g, m, nowMs, poseBefore);
    s_tok.clawdIdx = (int8_t)targetIdx;
    s_tok.lastIdx = (int8_t)targetIdx;
    s_tok.nextIdleHopMs = nowMs + 3500u;
  }
  return UiAction{ UiAction::TOKENS_REDRAW, s_selIdx };
}

}  // namespace

void pageTokensOnEnter(uint32_t nowMs) {
  s_enterMs = nowMs;
  s_animAnchorMs = nowMs;
  s_selIdx = -1;
  tokAnimRestart(nowMs);
  s_pulseIdx = -1;
  s_pulseActive = false;
  for (int i = 0; i < MAX_TOKEN_DAYS; i++) {
    s_colActive[i] = false;
    s_colFrom[i] = 0.0f;
  }
}

bool pageTokensIsAnimating(const NovaState& st, const NovaSettings& cfg, uint32_t nowMs) {
  if (ui::isClaudeTheme()) {
    if (tokDays(st) == 0) return false;
    if (cfg.powerProfile != PowerProfile::LONG_BATT) return true;
    const uint32_t t = (nowMs >= s_tok.t0) ? (nowMs - s_tok.t0) : 0u;
    if (s_tok.phase == TokPhase::INTRO) return t < kTokWaveStartMs;
    if (s_tok.hopActive) return true;
    if (s_tok.landAt > 0 && (uint32_t)(nowMs - s_tok.landAt) < kTokHopLandMs) return true;
    if (s_tok.nDust > 0) return true;
    if (nowMs < s_tok.blinkUntil) return true;
    if (s_tok.phase == TokPhase::IDLE && s_tok.nextBlink != 0 &&
        (int32_t)(nowMs - s_tok.nextBlink) >= 0) {
      return true;   // 眨眼到点了：让下一帧去推进并画
    }
    return false;
  }
  if (st.nTokenDays == 0) return false;
  if (s_pulseActive && nowMs >= s_pulseStartMs && (nowMs - s_pulseStartMs) < kSelScaleDurMs) {
    return true;
  }
  for (int i = 0; i < MAX_TOKEN_DAYS; i++) {
    if (s_colActive[i] && nowMs >= s_colStartMs[i] && (nowMs - s_colStartMs[i]) < kSelColDurMs) {
      return true;
    }
  }
  uint32_t swimEnd = totalSwimDuration(st.nTokenDays);
  uint32_t sinceEnter = (nowMs >= s_enterMs) ? (nowMs - s_enterMs) : 0u;
  if (sinceEnter < swimEnd) return true;
  if (shouldBobContinually(cfg, st.usbPresent)) return true;
  uint32_t totalBobWindow = (kPowerSaveBobMs > swimEnd) ? kPowerSaveBobMs : (swimEnd + 1500u);
  uint32_t sinceAnchor = (nowMs >= s_animAnchorMs) ? (nowMs - s_animAnchorMs) : 0u;
  return sinceAnchor < totalBobWindow;
}

void pageTokensDrawStage(NovaCanvas& c, const NovaState& st, const NovaSettings& cfg,
                         uint32_t nowMs) {
  if (ui::isClaudeTheme()) {
    (void)cfg;
    drawTokensClaudeStage(c, st, nowMs);
    return;
  }
  if (ui::isTideTheme()) {
    drawWhaleSchoolTide(c, st, cfg, nowMs);
    return;
  }
  drawWhaleSchool(c, st, cfg, nowMs);
}

void pageTokensDrawHud(NovaCanvas& c, const NovaState& st) {
  if (ui::isClaudeTheme()) {
    drawTokensClaudeHud(c, st);
    return;
  }
  if (ui::isTideTheme()) {
    drawTokensHudTide(c, st);
    drawTokensFootTide(c, st);
    return;
  }
  drawSelectionHud(c, st, true);
}

void pageTokensDraw(NovaCanvas& c, const NovaState& st, uint32_t nowMs) {
  if (ui::isClaudeTheme()) {
    drawTokensClaude(c, st, nowMs);
    return;
  }
  if (ui::isTideTheme()) {
    drawTokensTide(c, st, nowMs);
    return;
  }
  c.fillScreen(ui::COL_BG);
  ui::drawTopBar(c, st, 0);

  if (st.nTokenDays == 0) {
    ui::drawCard(c, 24, 128, 320, 140, ui::COL_CARD, ui::COL_BORDER, 18);
    ui::drawTextCentered(c, ui::fontCjk16(), UI_W / 2, 188,
                         "暂未收到 Token 统计", ui::COL_TEXT, ui::COL_CARD);
    ui::drawTextCentered(c, ui::fontCjk14(), UI_W / 2, 222,
                         "等待宿主端推送每日鲸群用量", ui::COL_DIM, ui::COL_CARD);
    return;
  }

  const uint8_t n = (st.nTokenDays > MAX_TOKEN_DAYS) ? MAX_TOKEN_DAYS : st.nTokenDays;
  if (s_selIdx >= (int)n) s_selIdx = -1;

  drawSelectionHud(c, st, false);

  // Whale school wave.
  drawWhaleSchool(c, st, settingsGet(), nowMs);

  // Bottom 3 metric cards.
  const uint64_t maxV = findMaxDayTokens(st);
  uint64_t avgV = st.tokenAvgOverride;
  if (avgV == 0) {
    uint64_t sum = 0;
    for (uint8_t i = 0; i < n; i++) sum += st.tokenDays[i].tokens;
    avgV = sum / n;
  }

  char peakStr[16], avgStr[16], cacheStr[16];
  const char* peakUnit = "";
  const char* avgUnit  = "";
  formatTokenCompact(maxV, peakStr, sizeof(peakStr), &peakUnit);
  formatTokenCompact(avgV, avgStr, sizeof(avgStr), &avgUnit);
  snprintf(cacheStr, sizeof(cacheStr), "%.1f", st.tokenCachePct);

  drawStatCell(c, { 20,  352, 104, 58 }, "最肥的一天", peakStr, peakUnit, ui::COL_TEXT);
  drawStatCell(c, { 132, 352, 104, 58 }, "日均", avgStr, avgUnit, ui::COL_TEXT);
  drawStatCell(c, { 244, 352, 104, 58 }, "缓存命中", cacheStr, "%", ui::COL_ACCENT);
}

UiAction pageTokensTap(int16_t x, int16_t y, const NovaState& st, uint32_t nowMs) {
  if (ui::isClaudeTheme()) return tokTapClaude(x, y, st, nowMs);
  if (st.nTokenDays == 0 || y < 60) return UiAction{};
  int hit = hitTestWhale(x, y, st, nowMs);
  int nextSel = (hit >= 0) ? ((s_selIdx == hit) ? -1 : hit) : -1;
  if (hit < 0 && s_selIdx < 0) return UiAction{};
  if (nextSel == s_selIdx) return UiAction{};

  const int prevSel = s_selIdx;
  if (prevSel >= 0 && prevSel < MAX_TOKEN_DAYS) {
    s_colFrom[prevSel] = whaleSelT((uint8_t)prevSel, nowMs);
    s_colStartMs[prevSel] = nowMs;
    s_colActive[prevSel] = true;
  }
  if (nextSel >= 0 && nextSel < MAX_TOKEN_DAYS) {
    s_colFrom[nextSel] = whaleSelT((uint8_t)nextSel, nowMs);
    s_colStartMs[nextSel] = nowMs;
    s_colActive[nextSel] = true;
    s_pulseIdx = nextSel;
    s_pulseStartMs = nowMs;
    s_pulseActive = true;
  } else {
    s_pulseActive = false;
    s_pulseIdx = -1;
  }
  s_selIdx = nextSel;
  s_animAnchorMs = nowMs;
  return UiAction{ UiAction::TOKENS_REDRAW, s_selIdx };
}

bool pageTokensHitRect(int16_t x, int16_t y, const NovaState& st, const NovaSettings&,
                       ui::Rect* out) {
  if (!out || st.nTokenDays == 0) return false;
  if (ui::isClaudeTheme()) {
    const uint8_t n = tokDays(st);
    const int16_t ox = ui::burnOffsetX(st.burnInStep);
    const int16_t oy = ui::burnOffsetY(st.burnInStep);
    const int16_t lx = (int16_t)(x - ox);
    const int16_t ly = (int16_t)(y - oy);
    if (n == 0 || ly < (int16_t)(cl::tokChartTop - 12) || ly > (int16_t)(cl::tokDateBase + 8)) {
      return false;
    }
    const TokGeom g = tokGeomFor(n);
    const int i = (int)floorf((float)(lx - cl::X0) / g.colW);
    if (i < 0 || i >= (int)n) return false;
    const TokMetrics m = tokMetricsFor(st);
    const int16_t top = (int16_t)(tokColTopY(st.tokenDays[i], m) + oy);
    *out = { (int16_t)(tokBxOf(g, i) - 3 + ox), (int16_t)(top - 2), (int16_t)(kTokBw + 6),
             (int16_t)(cl::tokChartBot - top + 4) };
    return true;
  }
  int hit = hitTestWhale(x, y, st, st.nowMs);
  if (hit >= 0) {
    WhaleGeom g = computeWhaleGeom(st, (uint8_t)hit, findMaxDayTokens(st), st.nowMs, 0.0f);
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

ui::Rect pageTokensStageRect() {
  if (ui::isClaudeTheme()) {
    return { 0, kTokBandTop, UI_W, (int16_t)(kTokBandBottom - kTokBandTop) };
  }
  return { 0, kPushTop, UI_W, kPushH };
}

// 值班簿的舞台增量矩形：返回这一帧真正变过的像素块（-1 = 该主题没有增量表，
// 调用方按 pageTokensStageRect() 整块推；0 = 这一帧没变，不用推）。
int pageTokensStageDamage(const NovaState& st, ui::Rect* out, int maxRects) {
  if (!ui::isClaudeTheme() || !out || maxRects <= 0) return -1;
  if (tokDays(st) == 0) return 0;
  const int cnt = (tokDmgN < maxRects) ? (int)tokDmgN : maxRects;
  for (int i = 0; i < cnt; i++) out[i] = tokDmgBuf[i];
  return cnt;
}

void pageTokensOnExit() {
  s_pulseActive = false;
  for (int i = 0; i < MAX_TOKEN_DAYS; i++) {
    s_colActive[i] = false;
  }
}

void pageTokensOnThemeChange() {
  s_selIdx = -1;
  pageTokensOnExit();
  tokAnimClear();
}
