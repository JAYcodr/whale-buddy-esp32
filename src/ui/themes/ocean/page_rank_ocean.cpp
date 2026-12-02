#include "model/rank_view.h"
#include "ui/themes/theme_ops.h"
#include "ui/theme.h"
#include <math.h>
#include <stdio.h>

namespace {

constexpr int16_t LIST_TOP    = 98;
constexpr int16_t LIST_BOTTOM = 391;
constexpr int16_t ROW_H       = 54;
constexpr int16_t ROW_PITCH   = 59;
constexpr ui::Rect BTN_MODE{ 238, 63, 110, 28 };

uint16_t medalColor(uint8_t rank) {
  if (rank == 1) return ui::COL_GOLD;
  if (rank == 2) return ui::COL_SILVER;
  if (rank == 3) return ui::COL_BRONZE;
  return ui::COL_DIM;
}

int16_t maxScrollFor(uint8_t nRows) {
  const int16_t viewH = LIST_BOTTOM - LIST_TOP;
  const int16_t totalH = (int16_t)nRows * ROW_PITCH - 5;
  return (totalH > viewH) ? (totalH - viewH) : 0;
}

bool drawRankRowsAndScrollbar(NovaCanvas& c, const NovaState& st, float scrollY, uint8_t viewMode,
                              int8_t topLiftPx) {
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  const int16_t listTop = (int16_t)(LIST_TOP + oy);
  const int16_t listBot = (int16_t)(LIST_BOTTOM + oy);
  c.fillRect(0, (int16_t)(listTop - 2), UI_W, (int16_t)(listBot - (listTop - 2)), ui::COL_BG);

  const rank_model::RankListView v = rank_model::buildRankListView(st, viewMode, false);
  int16_t scrollPx = (int16_t)lroundf(scrollY);
  bool topTouched = false;

  for (uint8_t i = 0; i < v.count; i++) {
    const rank_model::RankItem& item = v.items[i];
    const RankRow& row = *item.row;
    const int16_t rx = (int16_t)(18 + ox);
    const int16_t lift = (i == 0 && item.rank == 1) ? topLiftPx : 0;
    const int16_t ry = (int16_t)(listTop + i * ROW_PITCH - scrollPx + lift);

    if (ry + ROW_H <= listTop - 2 || ry >= listBot) continue;
    if (ry < (int16_t)(60 + oy)) topTouched = true;

    const bool active = item.isActive;
    uint16_t rowBg = active ? rgb565(12, 34, 34) : ui::COL_CARD;
    uint16_t rowBd = active ? rgb565(36, 128, 104) : ui::COL_BORDER;
    ui::aaFillRoundRect(c, rx, ry, 326, ROW_H, 13, rowBg, rowBd);

    if (item.rank <= 3) {
      uint16_t mc = medalColor(item.rank);
      // Keep the 3px medal stripe inside the straight left edge (clear of r=13 corner curves).
      ui::aaFillRoundRect(c, rx + 2, ry + 12, 3, ROW_H - 24, 1, mc, mc);
    }

    // Rank badge
    char rankStr[8];
    snprintf(rankStr, sizeof(rankStr), "%u", item.rank);
    ui::Rect badgeR{ (int16_t)(rx + 8), (int16_t)(ry + 13), 28, 28 };
    if (item.rank <= 3) {
      uint16_t mc = medalColor(item.rank);
      ui::aaFillRoundRect(c, badgeR.x, badgeR.y, badgeR.w, badgeR.h, 8, mc, mc);
      ui::drawTextCenteredInRect(c, ui::fontAscii14(), badgeR, rankStr, ui::COL_BG, mc);
    } else {
      ui::aaFillRoundRect(c, badgeR.x, badgeR.y, badgeR.w, badgeR.h, 8,
                          ui::COL_CARD_HI, ui::COL_CARD_HI);
      ui::drawTextCenteredInRect(c, ui::fontAscii14(), badgeR, rankStr,
                                 ui::COL_DIM, ui::COL_CARD_HI);
    }

    // Score string measured upfront so model name gets maximum non-overlapping width.
    ui::TextMetrics scoreM = ui::measureText(c, ui::fontAscii18(), item.scoreText);

    // Top sub-row: model name + strength pill + optional NEW pill (pills reserved before score).
    const int16_t nameX = rx + 44;
    const int16_t scoreLimitX = rx + 326 - 12 - (int16_t)scoreM.w - 8;
    const int16_t pillH = 18;
    ui::TextMetrics mg = ui::measureText(c, ui::fontCjk14(), "Mg");
    int16_t midY = (int16_t)((ry + 23) + mg.y1 + (int16_t)mg.h / 2);
    int16_t pillY = (int16_t)(midY - pillH / 2);

    bool hasE = (row.e[0] != '\0');
    int16_t ePillW = 0;
    if (hasE) {
      ui::TextMetrics em = ui::measureText(c, ui::fontAscii14(), row.e);
      ePillW = (int16_t)em.w + 8;
      if (ePillW < 26) ePillW = 26;
    }
    int16_t newPillW = 0;
    if (row.isNew) {
      ui::TextMetrics newM = ui::measureText(c, ui::fontAscii14(), "NEW");
      newPillW = (int16_t)newM.w + 8;
    }

    int16_t reserveW = (hasE ? (5 + ePillW) : 0) + (row.isNew ? (5 + newPillW) : 0);
    int16_t nameMaxW = scoreLimitX - nameX - reserveW;
    if (nameMaxW < 24) nameMaxW = 24;

    char modelBuf[36];
    ui::fitUtf8Line(c, ui::fontCjk14(), row.m, nameMaxW, modelBuf, sizeof(modelBuf));
    ui::drawText(c, ui::fontCjk14(), nameX, ry + 23, modelBuf,
                 active ? ui::COL_MINT : ui::COL_TEXT, rowBg);

    ui::TextMetrics nm = ui::measureText(c, ui::fontCjk14(), modelBuf);
    int16_t px = (int16_t)(nameX + (int16_t)nm.w + 5);
    if (hasE) {
      ui::aaFillRoundRect(c, px, pillY, ePillW, pillH, 5, ui::COL_CARD_HI, ui::COL_BORDER);
      ui::drawTextCenteredInRect(c, ui::fontAscii14(), { px, pillY, ePillW, pillH },
                                 row.e, ui::COL_DIM, ui::COL_CARD_HI);
      px = (int16_t)(px + ePillW + 5);
    }
    if (row.isNew) {
      const uint16_t newBg = rgb565(18, 52, 46);
      const uint16_t newBd = rgb565(36, 128, 104);
      ui::aaFillRoundRect(c, px, pillY, newPillW, pillH, 5, newBg, newBd);
      ui::drawTextCenteredInRect(c, ui::fontAscii14(), { px, pillY, newPillW, pillH },
                                 "NEW", ui::COL_MINT, newBg);
    }

    // Bottom sub-row: aligned numeric metrics (no progress bars)
    char numBuf[8];
    if (viewMode == 0) {
      ui::drawText(c, ui::fontAscii14(), rx + 44, ry + 45, "B", ui::COL_ACCENT, rowBg);
      snprintf(numBuf, sizeof(numBuf), "%u", row.b);
      ui::drawText(c, ui::fontAscii14(), rx + 57, ry + 45, numBuf, ui::COL_TEXT, rowBg);

      ui::drawText(c, ui::fontAscii14(), rx + 98, ry + 45, "F", ui::COL_MINT, rowBg);
      snprintf(numBuf, sizeof(numBuf), "%u", row.f);
      ui::drawText(c, ui::fontAscii14(), rx + 111, ry + 45, numBuf, ui::COL_TEXT, rowBg);

      ui::drawText(c, ui::fontAscii14(), rx + 152, ry + 45, "K", ui::COL_VIOLET, rowBg);
      snprintf(numBuf, sizeof(numBuf), "%u", row.k);
      ui::drawText(c, ui::fontAscii14(), rx + 165, ry + 45, numBuf, ui::COL_TEXT, rowBg);
    } else {
      ui::drawText(c, ui::fontAscii14(), rx + 44, ry + 45, "A", ui::COL_AMBER, rowBg);
      snprintf(numBuf, sizeof(numBuf), "%u", row.a);
      ui::drawText(c, ui::fontAscii14(), rx + 57, ry + 45, numBuf, ui::COL_TEXT, rowBg);

      ui::drawText(c, ui::fontAscii14(), rx + 98, ry + 45, "Q", ui::COL_VIOLET, rowBg);
      snprintf(numBuf, sizeof(numBuf), "%u", row.q);
      ui::drawText(c, ui::fontAscii14(), rx + 111, ry + 45, numBuf, ui::COL_TEXT, rowBg);

      char rawMeta[28], meta[28];
      if (row.dur[0] && row.cost[0]) {
        snprintf(rawMeta, sizeof(rawMeta), "%s %s", row.dur, row.cost);
      } else if (row.dur[0]) {
        snprintf(rawMeta, sizeof(rawMeta), "%s", row.dur);
      } else {
        snprintf(rawMeta, sizeof(rawMeta), "%s", row.cost[0] ? row.cost : "--");
      }
      ui::fitUtf8Line(c, ui::fontCjk14(), rawMeta, 104, meta, sizeof(meta));
      ui::drawText(c, ui::fontCjk14(), rx + 152, ry + 45, meta, ui::COL_DIM, rowBg);
    }

    // Score (DIN 22px right-aligned)
    ui::drawTextRight(c, ui::fontAscii18(), rx + 326 - 12, ry + 35, item.scoreText,
                      row.r == 1 ? ui::COL_GOLD : (active ? ui::COL_MINT : ui::COL_TEXT), rowBg);
  }

  int16_t maxS = maxScrollFor(st.rank.nRows);
  if (maxS > 0) {
    const int16_t sbX = (int16_t)(351 + ox);
    const int16_t sbY = listTop;
    const int16_t sbH = (int16_t)(LIST_BOTTOM - LIST_TOP - 6);
    ui::aaFillRoundRect(c, sbX, sbY, 4, sbH, 2, ui::COL_TRACK, ui::COL_TRACK);
    int16_t thumbH = (int16_t)((int32_t)sbH * (LIST_BOTTOM - LIST_TOP) /
                               (st.rank.nRows * ROW_PITCH));
    if (thumbH < 24) thumbH = 24;
    int16_t clampedScroll = scrollPx;
    if (clampedScroll < 0) clampedScroll = 0;
    if (clampedScroll > maxS) clampedScroll = maxS;
    int16_t thumbY = sbY + (int16_t)((int32_t)(sbH - thumbH) * clampedScroll / maxS);
    ui::aaFillRoundRect(c, sbX, thumbY, 4, thumbH, 2, ui::COL_ACCENT, ui::COL_ACCENT);
  }

  return topTouched;
}

void drawRankHeaderAndFooter(NovaCanvas& c, const NovaState& st, bool drawTopBar, float scrollY, bool hasScrolled, uint8_t viewMode) {
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  const int16_t listTop = (int16_t)(LIST_TOP + oy);
  const int16_t listBot = (int16_t)(LIST_BOTTOM + oy);
  if (drawTopBar) {
    c.fillRect(0, 0, UI_W, (int16_t)(listTop - 2), ui::COL_BG);
    ui::drawTopBar(c, st, 3);
  } else {
    c.fillRect(0, (int16_t)(60 + oy), UI_W, (int16_t)(listTop - 2 - 60), ui::COL_BG);
  }
  c.fillRect(0, listBot, UI_W, (int16_t)(UI_H - listBot), ui::COL_BG);

  int16_t maxS = maxScrollFor(st.rank.nRows);
  int16_t clampedScroll = (int16_t)lroundf(scrollY);
  if (clampedScroll < 0) clampedScroll = 0;
  if (clampedScroll > maxS) clampedScroll = maxS;

  int firstVis = (clampedScroll + 12) / ROW_PITCH + 1;
  int lastVis = (clampedScroll + (LIST_BOTTOM - LIST_TOP) - 12) / ROW_PITCH + 1;
  if (firstVis < 1) firstVis = 1;
  if (lastVis > st.rank.nRows) lastVis = st.rank.nRows;
  if (lastVis < firstVis) lastVis = firstVis;

  char titleBuf[40];
  snprintf(titleBuf, sizeof(titleBuf), "编程榜 %d-%d/%u", firstVis, lastVis, (unsigned)st.rank.nRows);
  ui::drawText(c, ui::fontCjk16(), (int16_t)(20 + ox), (int16_t)(84 + oy), titleBuf, ui::COL_TEXT, ui::COL_BG);

  const char* modeLbl = (viewMode == 0) ? "B·F·K 维度" : "审美 · 耗时";
  const ui::Rect modeBtn{ (int16_t)(BTN_MODE.x + ox), (int16_t)(BTN_MODE.y + oy),
                          BTN_MODE.w, BTN_MODE.h };
  ui::aaFillRoundRect(c, modeBtn.x, modeBtn.y, modeBtn.w, modeBtn.h, 13,
                      ui::COL_CARD_HI, ui::COL_BORDER);
  ui::drawTextCenteredInRect(c, ui::fontCjk14(), modeBtn, modeLbl,
                             ui::COL_ACCENT, ui::COL_CARD_HI);

  if (hasScrolled) {
    char ageBuf[16];
    if (st.rank.rxMs == 0) {
      snprintf(ageBuf, sizeof(ageBuf), "--");
    } else {
      uint32_t ageSec = (st.tel.nowMs >= st.rank.rxMs) ? ((st.tel.nowMs - st.rank.rxMs) / 1000u) : 0u;
      if (ageSec < 60) snprintf(ageBuf, sizeof(ageBuf), "%us前", (unsigned)ageSec);
      else if (ageSec < 3600) snprintf(ageBuf, sizeof(ageBuf), "%um前", (unsigned)(ageSec / 60));
      else snprintf(ageBuf, sizeof(ageBuf), "%uh前", (unsigned)(ageSec / 3600));
    }
    char footBuf[64];
    const char* src = st.rank.src[0] ? st.rank.src : "ModelDial";
    const char* lic = st.rank.lic[0] ? st.rank.lic : "CC BY 4.0";
    snprintf(footBuf, sizeof(footBuf), "%s · %s · 更新于 %s", src, lic, ageBuf);
    ui::drawTextCentered(c, ui::fontCjk14(), (int16_t)(UI_W / 2 + ox), (int16_t)(424 + oy),
                         footBuf, ui::COL_MUTED, ui::COL_BG);
  } else {
    ui::drawTextCentered(c, ui::fontCjk14(), (int16_t)(UI_W / 2 + ox), (int16_t)(424 + oy),
                         "上下滑动翻榜 · ModelDial CC BY 4.0", ui::COL_MUTED, ui::COL_BG);
  }
}

void drawListOcean(NovaCanvas& c, const NovaState& st, float scrollY, bool hasScrolled, uint8_t viewMode,
                   int8_t topLiftPx) {
  if (st.rank.nRows == 0) return;
  bool topTouched = drawRankRowsAndScrollbar(c, st, scrollY, viewMode, topLiftPx);
  drawRankHeaderAndFooter(c, st, topTouched, scrollY, hasScrolled, viewMode);
}

void drawOcean(NovaCanvas& c, const NovaState& st, float scrollY, bool hasScrolled, uint8_t viewMode,
               int8_t topLiftPx) {
  c.fillScreen(ui::COL_BG);
  if (st.rank.nRows == 0) {
    const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
    const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
    ui::drawTopBar(c, st, 3);
    ui::drawText(c, ui::fontCjk16(), (int16_t)(22 + ox), (int16_t)(85 + oy),
                 "ModelDial 编程榜", ui::COL_TEXT, ui::COL_BG);
    ui::drawCard(c, (int16_t)(22 + ox), (int16_t)(120 + oy), 324, 144, ui::COL_CARD, ui::COL_BORDER, 18);
    ui::drawTextCentered(c, ui::fontCjk16(), (int16_t)(UI_W / 2 + ox), (int16_t)(182 + oy),
                         "暂无榜单数据", ui::COL_TEXT, ui::COL_CARD);
    ui::drawTextCentered(c, ui::fontCjk14(), (int16_t)(UI_W / 2 + ox), (int16_t)(218 + oy),
                         "等待 DSH 同步 ModelDial", ui::COL_DIM, ui::COL_CARD);
    return;
  }
  drawRankRowsAndScrollbar(c, st, scrollY, viewMode, topLiftPx);
  drawRankHeaderAndFooter(c, st, true, scrollY, hasScrolled, viewMode);
}

UiAction tapOcean(int16_t x, int16_t y, uint8_t& viewMode, float, const NovaState& st) {
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  const ui::Rect mode = { (int16_t)(BTN_MODE.x + ox), (int16_t)(BTN_MODE.y + oy),
                          BTN_MODE.w, BTN_MODE.h };
  if (mode.contains(x, y)) {
    viewMode = (viewMode + 1) % 2;
    return UiAction{ UiAction::RANK_REDRAW, 0 };
  }
  return UiAction{};
}

bool hitRectOcean(int16_t x, int16_t y, const NovaState& st, float, ui::Rect* out) {
  if (!out || st.rank.nRows == 0) return false;
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  const ui::Rect mode = { (int16_t)(BTN_MODE.x + ox), (int16_t)(BTN_MODE.y + oy),
                          BTN_MODE.w, BTN_MODE.h };
  if (mode.contains(x, y)) { *out = mode; return true; }
  return false;
}

}  // namespace

namespace ui::themes {
const RankOps& rankOpsOcean() {
  static constexpr RankOps kOps = { drawOcean, drawListOcean, tapOcean, hitRectOcean, nullptr };
  return kOps;
}
}  // namespace ui::themes
