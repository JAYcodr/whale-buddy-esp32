#include "ui/themes/theme_ops.h"
#include "ui/themes/tokens_shared.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

namespace ui::themes {

using namespace ui::themes::tokens_shared;

namespace {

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

void drawWhaleSchool(NovaCanvas& c, const NovaState& st, const NovaSettings& cfg, uint32_t nowMs) {
  uint16_t* fb = c.getFramebuffer();
  if (fb) {
    memset(fb + (int32_t)kPushTop * UI_W, 0, sizeof(uint16_t) * UI_W * kPushH);
  }
  if (st.tokens.nDays == 0) return;

  TokensState& ts = tokensState();
  const uint64_t maxV = findMaxDayTokens(st);
  const float bobScale = computeBobScale(st, cfg, nowMs);
  const uint8_t n = (st.tokens.nDays > MAX_TOKEN_DAYS) ? MAX_TOKEN_DAYS : st.tokens.nDays;

  if (ts.selIdx >= (int)n) ts.selIdx = -1;

  for (uint8_t i = 0; i < n; i++) {
    bool isToday = (i == n - 1);
    bool isPeak  = (st.tokens.days[i].tokens == maxV);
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
  if (st.tokens.nDays == 0) return;

  TokensState& ts = tokensState();
  const uint8_t n = (st.tokens.nDays > MAX_TOKEN_DAYS) ? MAX_TOKEN_DAYS : st.tokens.nDays;
  if (ts.selIdx >= (int)n) ts.selIdx = -1;

  const int showIdx = (ts.selIdx >= 0) ? ts.selIdx : ((int)n - 1);
  const TokenDay& focusDay = st.tokens.days[showIdx];

  char eyebrow[32];
  uint16_t eyeCol = ui::COL_DIM;
  if (ts.selIdx >= 0) {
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
  const uint16_t heroCol = (ts.selIdx >= 0) ? ui::COL_ACCENT : ui::COL_TEXT;
  ui::drawText(c, ui::fontNum46(), startX, 125, heroNum, heroCol, ui::COL_BG);
  if (heroUnit[0]) {
    ui::drawText(c, ui::fontCjk16(), (int16_t)(startX + (int16_t)nm.w + gap - um.x1), 123,
                 heroUnit, ui::COL_DIM, ui::COL_BG);
  }

  char subBuf[64];
  if (ts.selIdx >= 0) {
    char exactBuf[32];
    formatExactTokens(focusDay.tokens, exactBuf, sizeof(exactBuf));
    snprintf(subBuf, sizeof(subBuf), "精确用量 %s tokens", exactBuf);
    ui::drawTextCentered(c, ui::fontCjk14(), UI_W / 2, 145, subBuf, ui::COL_DIM, ui::COL_BG);
  } else {
    char totNum[24];
    const char* totUnit = "";
    formatTokenCompact(st.tokens.total, totNum, sizeof(totNum), &totUnit);
    uint16_t span = st.tokens.spanDays ? st.tokens.spanDays : n;
    snprintf(subBuf, sizeof(subBuf), "累计 %s %s · %u 天 · 一条鱼 = 一天",
             totNum, totUnit, (unsigned)span);
    ui::drawTextCentered(c, ui::fontCjk14(), UI_W / 2, 145, subBuf, ui::COL_MUTED, ui::COL_BG);
  }

  char footBuf[64];
  if (ts.selIdx >= 0) {
    snprintf(footBuf, sizeof(footBuf), "已选 %s · 再点或点上方恢复今日",
             focusDay.date[0] ? focusDay.date : "--");
  } else {
    snprintf(footBuf, sizeof(footBuf), "%u 条鲸一起游 · 点鲸鱼看当日用量", (unsigned)n);
  }
  ui::drawTextCentered(c, ui::fontCjk14(), UI_W / 2, 432, footBuf, ui::COL_MUTED, ui::COL_BG);
}

void drawTokensOcean(NovaCanvas& c, const NovaState& st, uint32_t nowMs) {
  c.fillScreen(ui::COL_BG);
  ui::drawTopBar(c, st, 0);

  if (st.tokens.nDays == 0) {
    ui::drawCard(c, 24, 128, 320, 140, ui::COL_CARD, ui::COL_BORDER, 18);
    ui::drawTextCentered(c, ui::fontCjk16(), UI_W / 2, 188,
                         "暂未收到 Token 统计", ui::COL_TEXT, ui::COL_CARD);
    ui::drawTextCentered(c, ui::fontCjk14(), UI_W / 2, 222,
                         "等待宿主端推送每日鲸群用量", ui::COL_DIM, ui::COL_CARD);
    return;
  }

  TokensState& ts = tokensState();
  const uint8_t n = (st.tokens.nDays > MAX_TOKEN_DAYS) ? MAX_TOKEN_DAYS : st.tokens.nDays;
  if (ts.selIdx >= (int)n) ts.selIdx = -1;

  drawSelectionHud(c, st, false);
  drawWhaleSchool(c, st, settingsGet(), nowMs);

  const uint64_t maxV = findMaxDayTokens(st);
  uint64_t avgV = st.tokens.avgOverride;
  if (avgV == 0) {
    uint64_t sum = 0;
    for (uint8_t i = 0; i < n; i++) sum += st.tokens.days[i].tokens;
    avgV = sum / n;
  }

  char peakStr[16], avgStr[16], cacheStr[16];
  const char* peakUnit = "";
  const char* avgUnit  = "";
  formatTokenCompact(maxV, peakStr, sizeof(peakStr), &peakUnit);
  formatTokenCompact(avgV, avgStr, sizeof(avgStr), &avgUnit);
  snprintf(cacheStr, sizeof(cacheStr), "%.1f", st.tokens.cachePct);

  drawStatCell(c, { 20,  352, 104, 58 }, "最肥的一天", peakStr, peakUnit, ui::COL_TEXT);
  drawStatCell(c, { 132, 352, 104, 58 }, "日均", avgStr, avgUnit, ui::COL_TEXT);
  drawStatCell(c, { 244, 352, 104, 58 }, "缓存命中", cacheStr, "%", ui::COL_ACCENT);
}

void drawHudOcean(NovaCanvas& c, const NovaState& st) {
  drawSelectionHud(c, st, true);
}

const TokensOps kOceanTokensOps = {
  whaleOnEnter,
  whaleIsAnimating,
  drawTokensOcean,
  drawWhaleSchool,
  drawHudOcean,
  whaleTap,
  whaleHitRect,
  whaleStageRect,
  whaleStageDamage,
  whaleOnExit,
  whaleOnThemeChange,
};

}  // namespace

const TokensOps& tokensOpsOcean() { return kOceanTokensOps; }

}  // namespace ui::themes
