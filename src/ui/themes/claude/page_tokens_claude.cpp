#include "ui/themes/theme_ops.h"
#include "ui/themes/tokens_shared.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

namespace ui::themes {

using namespace ui::themes::tokens_shared;

namespace {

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
  return (st.tokens.nDays > MAX_TOKEN_DAYS) ? (uint8_t)MAX_TOKEN_DAYS : st.tokens.nDays;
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
    const float b = tokBricksOf(st.tokens.days[i].tokens);
    if (b > maxTok) maxTok = b;
  }
  m.maxB = ceilf(maxTok * 2.0f) * 0.5f;      // 半砖量化
  if (m.maxB < 0.5f) m.maxB = 0.5f;
  const float chartH = (float)(cl::tokChartBot - cl::tokChartTop);
  float step = floorf(chartH / m.maxB);
  if (step < 8.0f) step = 8.0f;
  m.step = (int16_t)step;
  m.brickH = (int16_t)(m.step - 2);
  float cache = st.tokens.cachePct;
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
// 电脑有任务在跑（st.live.run > 0）时波速加快、幅度略高；0-token 列保持贴底。
int16_t tokColWaveLiftPx(const NovaState& st, uint8_t i, uint8_t n, const TokMetrics& m,
                         uint32_t tSinceEnter) {
  if (n == 0 || i >= n || st.tokens.days[i].tokens == 0) return 0;
  if (tSinceEnter < kTokWaveStartMs) return 0;
  const uint32_t wt = tSinceEnter - kTokWaveStartMs;
  const uint32_t cycleMs = (st.live.run > 0) ? 1800u : kTokWaveCycleMs;
  const float u = (float)(wt % cycleMs) / (float)cycleMs;
  const float wavePos = -0.22f + u * 1.44f;
  const float colPos = (n > 1) ? ((float)i / (float)(n - 1)) : 0.5f;
  const float dist = colPos - wavePos;
  const float bell = expf(-(dist * dist) / (2.0f * 0.13f * 0.13f));
  const float ripple = 0.5f + 0.5f * sinf((float)wt * 0.0042f - colPos * 5.2f);
  const float amp = bell * 0.85f + ripple * 0.15f;
  const int16_t baseH = tokColTotalH(st.tokens.days[i], m);
  const int16_t maxAvail = (int16_t)((cl::tokChartBot - cl::tokChartTop) - baseH);
  if (maxAvail <= 0) return 0;
  const float scale = (st.live.run > 0) ? 1.40f : 1.25f;
  int16_t lift = (int16_t)lroundf(amp * ((float)m.step * scale));
  if (lift > maxAvail) lift = maxAvail;
  return (lift > 0) ? lift : 0;
}

int16_t tokColAnimTopY(const NovaState& st, uint8_t i, uint8_t n, const TokMetrics& m,
                       uint32_t tSinceEnter) {
  const int16_t baseH = tokColTotalH(st.tokens.days[i], m);
  const int16_t lift = tokColWaveLiftPx(st, i, n, m, tSinceEnter);
  return (int16_t)(cl::tokChartBot - (baseH + lift));
}

uint64_t tokSumTokens(const NovaState& st) {
  const uint8_t n = tokDays(st);
  uint64_t sum = 0;
  for (uint8_t i = 0; i < n; i++) sum += st.tokens.days[i].tokens;
  return sum;
}

uint64_t tokDailyAvg(const NovaState& st) {
  if (st.tokens.avgOverride > 0) return st.tokens.avgOverride;
  const uint8_t n = tokDays(st);
  return (n > 0) ? (tokSumTokens(st) / n) : 0;
}

uint64_t tokMaxTokens(const NovaState& st) {
  uint64_t maxV = 0;
  const uint8_t n = tokDays(st);
  for (uint8_t i = 0; i < n; i++) {
    if (st.tokens.days[i].tokens > maxV) maxV = st.tokens.days[i].tokens;
  }
  return maxV;
}

void tokDrawHero(NovaCanvas& c, const NovaState& st, int16_t ox, int16_t oy) {
  const ui::claude::Palette& T = cl::T();
  const uint8_t n = tokDays(st);
  if (n == 0) return;
  const int idx = (tokensState().selIdx >= 0 && tokensState().selIdx < (int)n) ? tokensState().selIdx : (int)n - 1;
  const TokenDay& d = st.tokens.days[idx];
  const bool sel = (tokensState().selIdx >= 0);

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
  const double cache = (double)st.tokens.cachePct;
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
  const int homeIdx = (tokensState().selIdx >= 0 && tokensState().selIdx < (int)n) ? tokensState().selIdx : ((int)n - 1);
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

  if (tokensState().selIdx >= (int)n) tokensState().selIdx = -1;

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
    const int homeIdx = (tokensState().selIdx >= 0 && tokensState().selIdx < (int)n) ? tokensState().selIdx : ((int)n - 1);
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
      if (st.tokens.days[i].tokens >= maxV) { peakIdx = (int)i; break; }
    }
    if (st.tokens.days[peakIdx].tokens > 0) {
      const uint32_t wt = t - kTokWaveStartMs;
      const uint32_t cycleMs = (st.live.run > 0) ? 1800u : kTokWaveCycleMs;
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
  const TokenDay& d = st.tokens.days[i];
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

  const uint16_t hole = T.onAccent;   // 孔洞永远近黑：浅色主题里别把 Clawd 的眼睛刷成纸色
  const int ey = baseY - legH - bh + 2;
  if (pose.expr == TokExpr::X) {
    for (int k = 0; k < 4; k++) {
      c.fillRect((int16_t)(cx - 6 + k), (int16_t)(ey + k), 1, 1, hole);
      c.fillRect((int16_t)(cx - 6 + 3 - k), (int16_t)(ey + k), 1, 1, hole);
      c.fillRect((int16_t)(cx + 4 + k), (int16_t)(ey + k), 1, 1, hole);
      c.fillRect((int16_t)(cx + 4 + 3 - k), (int16_t)(ey + k), 1, 1, hole);
    }
  } else if (pose.expr == TokExpr::SHUT) {
    c.fillRect((int16_t)(cx - 6), (int16_t)(ey + 2), 3, 1, hole);
    c.fillRect((int16_t)(cx + 3), (int16_t)(ey + 2), 3, 1, hole);
  } else {
    const int eh = ((bh - 3) < 5) ? (bh - 3) : 5;
    if (eh > 0) {
      c.fillRect((int16_t)(cx - 6), (int16_t)ey, 2, (int16_t)eh, hole);
      c.fillRect((int16_t)(cx + 4), (int16_t)ey, 2, (int16_t)eh, hole);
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
    if (st.tokens.days[i].tokens >= maxV) { peakIdx = (int)i; break; }
  }

  for (uint8_t i = 0; i < n; i++) {
    const bool selected = (tokensState().selIdx == (int)i);
    const float p = tokGrowProgress(t, i);
    const int16_t lift = (p >= 1.0f) ? tokColWaveLiftPx(st, i, n, m, t) : 0;
    tokDrawColumn(c, st, i, g, m, p, lift, selected, ox, oy);
    if (p >= 1.0f && (int)i == peakIdx && !selected) {
      char num[16];
      const char* unit = "";
      formatTokenCompact(st.tokens.days[i].tokens, num, sizeof(num), &unit);
      const int16_t top = (int16_t)(tokColAnimTopY(st, i, n, m, t) + oy);
      ui::drawTextCentered(c, ui::fontAscii14(), (int16_t)(lroundf(tokCxF(g, i)) + ox),
                           (int16_t)(top - 7), num, T.accentInk, T.bg);
    }
  }

  // 日期行：选中 ink + 下方 16x2 陶土短横；今天 accent；其余 muted。
  for (uint8_t i = 0; i < n; i++) {
    const bool selected = (tokensState().selIdx == (int)i);
    const bool today = (i == (uint8_t)(n - 1));
    const int16_t cx = (int16_t)(lroundf(tokCxF(g, i)) + ox);
    ui::drawTextCentered(c, ui::fontAscii14(), cx, (int16_t)(cl::tokDateBase + oy),
                         tokDayLabel(st.tokens.days[i]),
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
  if (tokensState().selIdx >= 0 && tokensState().selIdx < (int)n) {
    const TokenDay& d = st.tokens.days[tokensState().selIdx];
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
  const int16_t totalH = tokColTotalH(st.tokens.days[i], m);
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
  const bool peak = (st.tokens.days[i].tokens == tokMaxTokens(st));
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
      const bool peak = (st.tokens.days[i].tokens >= maxV);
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

  if (s_snap.sel != (int8_t)tokensState().selIdx) {
    if (s_snap.sel >= 0 && s_snap.sel < (int)n) {
      const int16_t hMax = (tokColShownH(st, (uint8_t)s_snap.sel, n, m, t) > s_snap.colH[s_snap.sel])
          ? tokColShownH(st, (uint8_t)s_snap.sel, n, m, t)
          : s_snap.colH[s_snap.sel];
      tokDmgAdd(tokColumnRectH(st, g, s_snap.sel, hMax, ox, oy));
    }
    if (tokensState().selIdx >= 0 && tokensState().selIdx < (int)n) {
      const int16_t hMax = (tokColShownH(st, (uint8_t)tokensState().selIdx, n, m, t) > s_snap.colH[tokensState().selIdx])
          ? tokColShownH(st, (uint8_t)tokensState().selIdx, n, m, t)
          : s_snap.colH[tokensState().selIdx];
      tokDmgAdd(tokColumnRectH(st, g, tokensState().selIdx, hMax, ox, oy));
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
  s_snap.sel = (int8_t)tokensState().selIdx;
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
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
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
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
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
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  const uint8_t n = tokDays(st);
  if (n == 0) {
    drawTokensClaude(c, st, st.tel.nowMs);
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
  const int targetIdx = (tokensState().selIdx >= 0 && tokensState().selIdx < (int)n) ? tokensState().selIdx : (int)n - 1;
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
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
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
          : ((tokensState().selIdx >= 0 && tokensState().selIdx < (int)n) ? tokensState().selIdx : (int)n - 1);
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

  const int prevSel = tokensState().selIdx;
  tokensState().selIdx = (tokensState().selIdx == i) ? -1 : i;
  if (tokensState().selIdx < 0 && prevSel < 0) return UiAction{};

  if (s_tok.phase != TokPhase::INTRO) {
    const int targetIdx = (tokensState().selIdx >= 0) ? tokensState().selIdx : (int)n - 1;
    const int fromIdx = (s_tok.clawdIdx >= 0 && s_tok.clawdIdx < (int)n)
        ? (int)s_tok.clawdIdx
        : ((s_tok.lastIdx >= 0) ? s_tok.lastIdx : targetIdx);
    if (targetIdx != fromIdx || s_tok.hopActive) tokStartHop(st, g, m, nowMs, poseBefore);
    s_tok.clawdIdx = (int8_t)targetIdx;
    s_tok.lastIdx = (int8_t)targetIdx;
    s_tok.nextIdleHopMs = nowMs + 3500u;
  }
  return UiAction{ UiAction::TOKENS_REDRAW, tokensState().selIdx };
}

void claudeOnEnter(uint32_t nowMs) {
  tokAnimRestart(nowMs);
}

bool claudeIsAnimating(const NovaState& st, const NovaSettings& cfg, uint32_t nowMs) {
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
    return true;
  }
  return false;
}

void claudeDrawStage(NovaCanvas& c, const NovaState& st, const NovaSettings&, uint32_t nowMs) {
  drawTokensClaudeStage(c, st, nowMs);
}

bool claudeHitRect(int16_t x, int16_t y, const NovaState& st, ui::Rect* out) {
  if (!out || st.tokens.nDays == 0) return false;
  const uint8_t n = tokDays(st);
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  const int16_t lx = (int16_t)(x - ox);
  const int16_t ly = (int16_t)(y - oy);
  if (n == 0 || ly < (int16_t)(cl::tokChartTop - 12) || ly > (int16_t)(cl::tokDateBase + 8)) {
    return false;
  }
  const TokGeom g = tokGeomFor(n);
  const int i = (int)floorf((float)(lx - cl::X0) / g.colW);
  if (i < 0 || i >= (int)n) return false;
  const TokMetrics m = tokMetricsFor(st);
  const int16_t top = (int16_t)(tokColTopY(st.tokens.days[i], m) + oy);
  *out = { (int16_t)(tokBxOf(g, i) - 3 + ox), (int16_t)(top - 2), (int16_t)(kTokBw + 6),
           (int16_t)(cl::tokChartBot - top + 4) };
  return true;
}

ui::Rect claudeStageRect() {
  return { 0, kTokBandTop, UI_W, (int16_t)(kTokBandBottom - kTokBandTop) };
}

int claudeStageDamage(const NovaState& st, ui::Rect* out, int maxRects) {
  if (!out || maxRects <= 0) return -1;
  if (tokDays(st) == 0) return 0;
  const int cnt = (tokDmgN < maxRects) ? (int)tokDmgN : maxRects;
  for (int i = 0; i < cnt; i++) out[i] = tokDmgBuf[i];
  return cnt;
}

void claudeOnExit() {}

void claudeOnThemeChange() {
  tokAnimClear();
}

const TokensOps kClaudeTokensOps = {
  claudeOnEnter,
  claudeIsAnimating,
  drawTokensClaude,
  claudeDrawStage,
  drawTokensClaudeHud,
  tokTapClaude,
  claudeHitRect,
  claudeStageRect,
  claudeStageDamage,
  claudeOnExit,
  claudeOnThemeChange,
};

}  // namespace

const TokensOps& tokensOpsClaude() { return kClaudeTokensOps; }

}  // namespace ui::themes
