#include "ui/themes/theme_ops.h"
#include "ui/themes/tokens_shared.h"
#include "ui/tide_palette.h"

#include <stdio.h>

namespace ui::themes {

using namespace ui::themes::tokens_shared;

namespace {

constexpr int16_t TIDE_HUD_TOP_BOT  = 166;
constexpr int16_t TIDE_FOOT_LINE_Y  = 356;

void drawWhaleSchoolTide(NovaCanvas& c, const NovaState& st, const NovaSettings& cfg,
                         uint32_t nowMs) {
  c.fillRect(0, kPushTop, UI_W, kPushH, ui::tide::BG_TEAL);
  if (st.tokens.nDays == 0) return;

  TokensState& ts = tokensState();
  const uint64_t maxV = findMaxDayTokens(st);
  const float bobScale = computeBobScale(st, cfg, nowMs);
  const uint8_t n = (st.tokens.nDays > MAX_TOKEN_DAYS) ? MAX_TOKEN_DAYS : st.tokens.nDays;
  if (ts.selIdx >= (int)n) ts.selIdx = -1;

  const uint16_t fishCol = ui::blend565(ui::tide::BG_TEAL, ui::tide::WHITE, 232);

  for (uint8_t i = 0; i < n; i++) {
    const bool isToday = (i == (uint8_t)(n - 1));
    const bool isPeak  = (st.tokens.days[i].tokens == maxV);
    const float selT   = whaleSelT(i, nowMs);
    const bool inverted = (ts.selIdx >= 0) ? (ts.selIdx == (int)i) : isToday;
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
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  const uint16_t bg  = ui::tide::BG_TEAL;
  const uint16_t dim = ui::tide::dimOn(bg);
  c.fillRect(0, (int16_t)(38 + oy - 2), UI_W, (int16_t)(TIDE_HUD_TOP_BOT - 38 + 4), bg);

  if (st.tokens.nDays == 0) {
    ui::drawTextCentered(c, ui::fontCjk16(), (int16_t)(UI_W / 2 + ox), (int16_t)(92 + oy),
                         "暂未收到 Token 统计", ui::tide::WHITE, bg);
    ui::drawTextCentered(c, ui::fontCjk14(), (int16_t)(UI_W / 2 + ox), (int16_t)(122 + oy),
                         "等待宿主端推送每日鲸群用量", dim, bg);
    return;
  }

  TokensState& ts = tokensState();
  const uint8_t n = (st.tokens.nDays > MAX_TOKEN_DAYS) ? MAX_TOKEN_DAYS : st.tokens.nDays;
  if (ts.selIdx >= (int)n) ts.selIdx = -1;
  const uint64_t maxV = findMaxDayTokens(st);
  const int showIdx = (ts.selIdx >= 0) ? ts.selIdx : ((int)n - 1);
  const TokenDay& focusDay = st.tokens.days[showIdx];

  char dateLbl[32];
  snprintf(dateLbl, sizeof(dateLbl), "%s · %s",
           focusDay.date[0] ? focusDay.date : "--",
           (ts.selIdx >= 0) ? "选中用量" : "今日消耗");
  ui::drawText(c, ui::fontCjk14(), (int16_t)(UI_SAFE_L + ox), (int16_t)(62 + oy), dateLbl, dim, bg);

  char tag[16];
  bool peakTag = (focusDay.tokens == maxV && maxV > 0);
  if (peakTag) snprintf(tag, sizeof(tag), "PEAK");
  else if (ts.selIdx >= 0) snprintf(tag, sizeof(tag), "%s", focusDay.date[0] ? focusDay.date : "--");
  else snprintf(tag, sizeof(tag), "TODAY");
  ui::TextMetrics tm = ui::measureText(c, ui::fontAscii14(), tag);
  const int16_t tagW = (int16_t)(tm.w + 18);
  const int16_t tagX = (int16_t)(UI_SAFE_R - tagW + ox);
  c.fillRect(tagX, (int16_t)(46 + oy), tagW, 24, ui::tide::SURF_DARK);
  ui::drawTextCenteredInRect(c, ui::fontAscii14(),
                             { tagX, (int16_t)(46 + oy), tagW, 24 },
                             tag, ui::tide::WHITE, ui::tide::SURF_DARK);

  char heroNum[24];
  const char* heroUnit = "";
  formatTokenCompact(focusDay.tokens, heroNum, sizeof(heroNum), &heroUnit);
  ui::drawText(c, ui::fontNum92(), (int16_t)(UI_SAFE_L + ox), (int16_t)(144 + oy),
               heroNum, ui::tide::WHITE, bg);
  if (heroUnit[0]) {
    ui::TextMetrics nm = ui::measureText(c, ui::fontNum92(), heroNum);
    ui::drawText(c, ui::fontCjk16(), (int16_t)(UI_SAFE_L + ox + nm.w + 8), (int16_t)(140 + oy),
                 heroUnit, dim, bg);
  }
}

void drawTokensFootTide(NovaCanvas& c, const NovaState& st) {
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  const uint16_t bg  = ui::tide::BG_TEAL;
  const uint16_t dim = ui::tide::dimOn(bg);
  c.fillRect(0, (int16_t)(TIDE_FOOT_LINE_Y - 2 + oy - 2), UI_W,
             (int16_t)(UI_H - (TIDE_FOOT_LINE_Y - 2 + oy - 2)), bg);
  c.fillRect(0, (int16_t)(TIDE_FOOT_LINE_Y + oy), UI_W, 2, ui::tide::TEAL_LINE);

  const uint8_t n = (st.tokens.nDays > MAX_TOKEN_DAYS) ? MAX_TOKEN_DAYS : st.tokens.nDays;
  uint64_t avgV = st.tokens.avgOverride;
  if (avgV == 0 && n > 0) {
    uint64_t sum = 0;
    for (uint8_t i = 0; i < n; i++) sum += st.tokens.days[i].tokens;
    avgV = sum / n;
  }

  char avgStr[24];
  const char* avgUnit = "";
  formatTokenCompact(avgV, avgStr, sizeof(avgStr), &avgUnit);

  char avgLine[48];
  snprintf(avgLine, sizeof(avgLine), "日均 %s%s", avgStr, avgUnit);
  char cacheLine[32];
  snprintf(cacheLine, sizeof(cacheLine), "缓存 %.1f%%", st.tokens.cachePct);

  ui::drawText(c, ui::fontCjk16(), (int16_t)(UI_SAFE_L + ox), (int16_t)(396 + oy),
               avgLine, ui::tide::WHITE, bg);
  ui::drawTextRight(c, ui::fontCjk16(), (int16_t)(UI_SAFE_R + ox), (int16_t)(396 + oy),
                    cacheLine, ui::tide::WHITE, bg);

  const TokensState& ts = tokensState();
  char hint[64];
  if (ts.selIdx >= 0) {
    snprintf(hint, sizeof(hint), "已选 %s · 再点恢复今日",
             st.tokens.days[ts.selIdx].date[0] ? st.tokens.days[ts.selIdx].date : "--");
  } else {
    snprintf(hint, sizeof(hint), "%u 条鲸一起游 · 点鲸鱼看精确用量", (unsigned)n);
  }
  ui::drawText(c, ui::fontCjk14(), (int16_t)(UI_SAFE_L + ox), (int16_t)(424 + oy), hint, dim, bg);
}

void drawTokensTide(NovaCanvas& c, const NovaState& st, uint32_t nowMs) {
  c.fillScreen(ui::tide::BG_TEAL);
  ui::tide::drawTopStrip(c, st, 0, ui::tide::BG_TEAL);
  drawTokensHudTide(c, st);
  drawWhaleSchoolTide(c, st, settingsGet(), nowMs);
  drawTokensFootTide(c, st);
}

void drawHudTide(NovaCanvas& c, const NovaState& st) {
  drawTokensHudTide(c, st);
  drawTokensFootTide(c, st);
}

const TokensOps kTideTokensOps = {
  whaleOnEnter,
  whaleIsAnimating,
  drawTokensTide,
  drawWhaleSchoolTide,
  drawHudTide,
  whaleTap,
  whaleHitRect,
  whaleStageRect,
  whaleStageDamage,
  whaleOnExit,
  whaleOnThemeChange,
};

}  // namespace

const TokensOps& tokensOpsTide() { return kTideTokensOps; }

}  // namespace ui::themes
