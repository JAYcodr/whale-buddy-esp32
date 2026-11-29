#include "ui/pages.h"
#include "ui/easing.h"
#include "ui/theme.h"
#include "ui/tide_palette.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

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

uint16_t medalColor(uint8_t rank) {
  if (rank == 1) return ui::COL_GOLD;
  if (rank == 2) return ui::COL_SILVER;
  if (rank == 3) return ui::COL_BRONZE;
  return ui::COL_DIM;
}

int16_t maxScrollFor(uint8_t nRows) {
  int16_t viewH = LIST_BOTTOM - LIST_TOP;
  int16_t totalH = (int16_t)nRows * ROW_PITCH - 5;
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

bool drawRankRowsAndScrollbar(NovaCanvas& c, const NovaState& st) {
  c.fillRect(0, LIST_TOP - 2, UI_W, LIST_BOTTOM - (LIST_TOP - 2), ui::COL_BG);

  int16_t scrollPx = (int16_t)lroundf(s_scrollY);
  bool topTouched = false;

  for (int i = 0; i < st.nRows && i < MAX_RANK_ROWS; i++) {
    const RankRow& row = st.rows[i];
    const int16_t rx = 18;
    const int16_t ry = LIST_TOP + i * ROW_PITCH - scrollPx;
    const int16_t rw = 326;
    const int16_t rh = ROW_H;

    if (ry + rh <= LIST_TOP - 2 || ry >= LIST_BOTTOM) continue;
    if (ry < 60) topTouched = true;

    bool active = (st.activeModel[0] && strstr(st.activeModel, row.m) != nullptr);
    uint16_t rowBg = active ? rgb565(12, 34, 34) : ui::COL_CARD;
    uint16_t rowBd = active ? rgb565(36, 128, 104) : ui::COL_BORDER;
    ui::aaFillRoundRect(c, rx, ry, rw, rh, 13, rowBg, rowBd);

    if (row.r <= 3) {
      uint16_t mc = medalColor(row.r);
      // Keep the 3px medal stripe inside the straight left edge (clear of r=13 corner curves).
      ui::aaFillRoundRect(c, rx + 2, ry + 12, 3, rh - 24, 1, mc, mc);
    }

    // Rank badge
    char rankStr[8];
    snprintf(rankStr, sizeof(rankStr), "%u", row.r);
    ui::Rect badgeR{ (int16_t)(rx + 8), (int16_t)(ry + 13), 28, 28 };
    if (row.r <= 3) {
      uint16_t mc = medalColor(row.r);
      ui::aaFillRoundRect(c, badgeR.x, badgeR.y, badgeR.w, badgeR.h, 8, mc, mc);
      ui::drawTextCenteredInRect(c, ui::fontAscii14(), badgeR, rankStr, ui::COL_BG, mc);
    } else {
      ui::aaFillRoundRect(c, badgeR.x, badgeR.y, badgeR.w, badgeR.h, 8,
                          ui::COL_CARD_HI, ui::COL_CARD_HI);
      ui::drawTextCenteredInRect(c, ui::fontAscii14(), badgeR, rankStr,
                                 ui::COL_DIM, ui::COL_CARD_HI);
    }

    // Score string measured upfront so model name gets maximum non-overlapping width.
    char scoreBuf[12];
    snprintf(scoreBuf, sizeof(scoreBuf), "%.1f", row.s);
    ui::TextMetrics scoreM = ui::measureText(c, ui::fontAscii18(), scoreBuf);

    // Top sub-row: model name + strength pill + optional NEW pill (pills reserved before score).
    const int16_t nameX = rx + 44;
    const int16_t scoreLimitX = rx + rw - 12 - (int16_t)scoreM.w - 8;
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
    if (s_viewMode == 0) {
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
    ui::drawTextRight(c, ui::fontAscii18(), rx + rw - 12, ry + 35, scoreBuf,
                      row.r == 1 ? ui::COL_GOLD : (active ? ui::COL_MINT : ui::COL_TEXT), rowBg);
  }

  int16_t maxS = maxScrollFor(st.nRows);
  if (maxS > 0) {
    const int16_t sbX = 351;
    const int16_t sbY = LIST_TOP;
    const int16_t sbH = LIST_BOTTOM - LIST_TOP - 6;
    ui::aaFillRoundRect(c, sbX, sbY, 4, sbH, 2, ui::COL_TRACK, ui::COL_TRACK);
    int16_t thumbH = (int16_t)((int32_t)sbH * (LIST_BOTTOM - LIST_TOP) /
                               (st.nRows * ROW_PITCH));
    if (thumbH < 24) thumbH = 24;
    int16_t clampedScroll = scrollPx;
    if (clampedScroll < 0) clampedScroll = 0;
    if (clampedScroll > maxS) clampedScroll = maxS;
    int16_t thumbY = sbY + (int16_t)((int32_t)(sbH - thumbH) * clampedScroll / maxS);
    ui::aaFillRoundRect(c, sbX, thumbY, 4, thumbH, 2, ui::COL_ACCENT, ui::COL_ACCENT);
  }

  return topTouched;
}

void drawRankHeaderAndFooter(NovaCanvas& c, const NovaState& st, bool drawTopBar) {
  if (drawTopBar) {
    c.fillRect(0, 0, UI_W, LIST_TOP - 2, ui::COL_BG);
    ui::drawTopBar(c, st, 3);
  } else {
    c.fillRect(0, 60, UI_W, LIST_TOP - 2 - 60, ui::COL_BG);
  }
  c.fillRect(0, LIST_BOTTOM, UI_W, UI_H - LIST_BOTTOM, ui::COL_BG);

  int16_t maxS = maxScrollFor(st.nRows);
  int16_t clampedScroll = (int16_t)lroundf(s_scrollY);
  if (clampedScroll < 0) clampedScroll = 0;
  if (clampedScroll > maxS) clampedScroll = maxS;

  int firstVis = (clampedScroll + 12) / ROW_PITCH + 1;
  int lastVis = (clampedScroll + (LIST_BOTTOM - LIST_TOP) - 12) / ROW_PITCH + 1;
  if (firstVis < 1) firstVis = 1;
  if (lastVis > st.nRows) lastVis = st.nRows;
  if (lastVis < firstVis) lastVis = firstVis;

  char titleBuf[40];
  snprintf(titleBuf, sizeof(titleBuf), "编程榜 %d-%d/%u", firstVis, lastVis, (unsigned)st.nRows);
  ui::drawText(c, ui::fontCjk16(), 20, 84, titleBuf, ui::COL_TEXT, ui::COL_BG);

  const char* modeLbl = (s_viewMode == 0) ? "B·F·K 维度" : "审美 · 耗时";
  ui::aaFillRoundRect(c, BTN_MODE.x, BTN_MODE.y, BTN_MODE.w, BTN_MODE.h, 13,
                      ui::COL_CARD_HI, ui::COL_BORDER);
  ui::drawTextCenteredInRect(c, ui::fontCjk14(), BTN_MODE, modeLbl,
                             ui::COL_ACCENT, ui::COL_CARD_HI);

  if (s_hasScrolled) {
    char ageBuf[16];
    if (st.rankRxMs == 0) {
      snprintf(ageBuf, sizeof(ageBuf), "--");
    } else {
      uint32_t ageSec = (st.nowMs >= st.rankRxMs) ? ((st.nowMs - st.rankRxMs) / 1000u) : 0u;
      if (ageSec < 60) snprintf(ageBuf, sizeof(ageBuf), "%us前", (unsigned)ageSec);
      else if (ageSec < 3600) snprintf(ageBuf, sizeof(ageBuf), "%um前", (unsigned)(ageSec / 60));
      else snprintf(ageBuf, sizeof(ageBuf), "%uh前", (unsigned)(ageSec / 3600));
    }
    char footBuf[64];
    const char* src = st.rankSrc[0] ? st.rankSrc : "ModelDial";
    const char* lic = st.rankLic[0] ? st.rankLic : "CC BY 4.0";
    snprintf(footBuf, sizeof(footBuf), "%s · %s · 更新于 %s", src, lic, ageBuf);
    ui::drawTextCentered(c, ui::fontCjk14(), UI_W / 2, 424, footBuf, ui::COL_MUTED, ui::COL_BG);
  } else {
    ui::drawTextCentered(c, ui::fontCjk14(), UI_W / 2, 424,
                         "上下滑动翻榜 · ModelDial CC BY 4.0", ui::COL_MUTED, ui::COL_BG);
  }
}

// ── 潮汐（TIDE）编程榜 ────────────────────────────────────────────────
// 契约 §4④：钴海蓝记分牌；通栏平铺去圆角卡片；活跃模型整行反白为纯白底
// + SURF_INK 深蓝字；第 1 名左侧 5px 纯白竖标；滚动条底轨混合白、滑块纯白。
constexpr int16_t TIDE_LIST_RIGHT = UI_W - 12;   // 行右边界（留足 6px 缝隙不蹭滚动条）

bool drawRankRowsAndScrollbarTide(NovaCanvas& c, const NovaState& st) {
  c.fillRect(0, LIST_TOP - 2, UI_W, LIST_BOTTOM - (LIST_TOP - 2), ui::tide::BG_COBALT);

  int16_t scrollPx = (int16_t)lroundf(s_scrollY);
  bool topTouched = false;

  for (int i = 0; i < st.nRows && i < MAX_RANK_ROWS; i++) {
    const RankRow& row = st.rows[i];
    const int16_t ry = (int16_t)(LIST_TOP + i * ROW_PITCH - scrollPx);
    if (ry + ROW_H <= LIST_TOP - 2 || ry >= LIST_BOTTOM) continue;
    if (ry < 60) topTouched = true;

    const bool active = (st.activeModel[0] && strstr(st.activeModel, row.m) != nullptr);
    const uint16_t rowBg = active ? ui::tide::WHITE : ui::tide::BG_COBALT;
    const uint16_t fgMain = active ? ui::tide::SURF_INK : ui::tide::WHITE;
    const uint16_t fgDim  = active ? ui::tide::MUTED_ON_W : ui::tide::WHITE_DIM;

    c.fillRect(0, ry, TIDE_LIST_RIGHT, ROW_H, rowBg);

    // 第 1 名：左侧 5px 纯白竖标上下各缩 4px，与第 2 名反白行形成清晰切割。
    if (row.r == 1) {
      c.fillRect(0, (int16_t)(ry + 4), 5, (int16_t)(ROW_H - 8),
                 active ? ui::tide::SURF_INK : ui::tide::WHITE);
    }

    // 两位记分牌序号（01 / 02 / 03 ...）
    char rankStr[8];
    snprintf(rankStr, sizeof(rankStr), "%02u", row.r);
    ui::drawText(c, ui::fontNum24(), 12, (int16_t)(ry + 36), rankStr, fgMain, rowBg);

    // 模型名 + 强度标 / NEW 标
    char scoreBuf[12];
    snprintf(scoreBuf, sizeof(scoreBuf), "%.1f", row.s);
    ui::TextMetrics scoreM = ui::measureText(c, ui::fontNum24(), scoreBuf);

    const int16_t nameX = 52;
    const int16_t scoreX = (int16_t)(TIDE_LIST_RIGHT - 10 - (int16_t)scoreM.w);
    bool hasE = (row.e[0] != '\0');
    int16_t eW = 0;
    if (hasE) {
      ui::TextMetrics em = ui::measureText(c, ui::fontAscii14(), row.e);
      eW = (int16_t)(em.w + 10);
    }
    int16_t newW = 0;
    if (row.isNew) {
      ui::TextMetrics nm2 = ui::measureText(c, ui::fontAscii14(), "NEW");
      newW = (int16_t)(nm2.w + 10);
    }
    int16_t nameMaxW = (int16_t)(scoreX - 6 - nameX - (hasE ? eW + 4 : 0) -
                                 (row.isNew ? newW + 4 : 0));
    if (nameMaxW < 30) nameMaxW = 30;

    char modelBuf[36];
    ui::fitUtf8Line(c, ui::fontCjk14(), row.m, nameMaxW, modelBuf, sizeof(modelBuf));
    ui::drawText(c, ui::fontCjk14(), nameX, (int16_t)(ry + 24), modelBuf, fgMain, rowBg);

    ui::TextMetrics nm = ui::measureText(c, ui::fontCjk14(), modelBuf);
    int16_t px = (int16_t)(nameX + (int16_t)nm.w + 6);
    if (hasE) {
      c.drawRect(px, (int16_t)(ry + 9), eW, 20, fgDim);
      ui::drawTextCenteredInRect(c, ui::fontAscii14(), { px, (int16_t)(ry + 9), eW, 20 },
                                 row.e, fgDim, rowBg);
      px = (int16_t)(px + eW + 5);
    }
    if (row.isNew) {
      c.fillRect(px, (int16_t)(ry + 9), newW, 20, fgMain);
      ui::drawTextCenteredInRect(c, ui::fontAscii14(), { px, (int16_t)(ry + 9), newW, 20 },
                                 "NEW", rowBg, fgMain);
    }

    // 副行指标：全纯白 / 浅蓝，去掉原版五颜六色
    char numBuf[10];
    if (s_viewMode == 0) {
      ui::drawText(c, ui::fontAscii14(), nameX, (int16_t)(ry + 45), "B", fgDim, rowBg);
      snprintf(numBuf, sizeof(numBuf), "%u", row.b);
      ui::drawText(c, ui::fontAscii14(), (int16_t)(nameX + 13), (int16_t)(ry + 45),
                   numBuf, fgMain, rowBg);
      ui::drawText(c, ui::fontAscii14(), (int16_t)(nameX + 48), (int16_t)(ry + 45), "F", fgDim, rowBg);
      snprintf(numBuf, sizeof(numBuf), "%u", row.f);
      ui::drawText(c, ui::fontAscii14(), (int16_t)(nameX + 61), (int16_t)(ry + 45),
                   numBuf, fgMain, rowBg);
      ui::drawText(c, ui::fontAscii14(), (int16_t)(nameX + 96), (int16_t)(ry + 45), "K", fgDim, rowBg);
      snprintf(numBuf, sizeof(numBuf), "%u", row.k);
      ui::drawText(c, ui::fontAscii14(), (int16_t)(nameX + 109), (int16_t)(ry + 45),
                   numBuf, fgMain, rowBg);
    } else {
      ui::drawText(c, ui::fontAscii14(), nameX, (int16_t)(ry + 45), "A", fgDim, rowBg);
      snprintf(numBuf, sizeof(numBuf), "%u", row.a);
      ui::drawText(c, ui::fontAscii14(), (int16_t)(nameX + 13), (int16_t)(ry + 45),
                   numBuf, fgMain, rowBg);
      ui::drawText(c, ui::fontAscii14(), (int16_t)(nameX + 48), (int16_t)(ry + 45), "Q", fgDim, rowBg);
      snprintf(numBuf, sizeof(numBuf), "%u", row.q);
      ui::drawText(c, ui::fontAscii14(), (int16_t)(nameX + 61), (int16_t)(ry + 45),
                   numBuf, fgMain, rowBg);
      char rawMeta[28], meta[28];
      if (row.dur[0] && row.cost[0]) snprintf(rawMeta, sizeof(rawMeta), "%s %s", row.dur, row.cost);
      else if (row.dur[0]) snprintf(rawMeta, sizeof(rawMeta), "%s", row.dur);
      else snprintf(rawMeta, sizeof(rawMeta), "%s", row.cost[0] ? row.cost : "--");
      ui::fitUtf8Line(c, ui::fontCjk14(), rawMeta, 104, meta, sizeof(meta));
      ui::drawText(c, ui::fontCjk14(), (int16_t)(nameX + 96), (int16_t)(ry + 45), meta, fgDim, rowBg);
    }

    // 总分右对齐（fontNum24）
    ui::drawTextRight(c, ui::fontNum24(), (int16_t)(TIDE_LIST_RIGHT - 12), (int16_t)(ry + 36),
                      scoreBuf, fgMain, rowBg);

    // 行间 1px 柔和分割线
    c.fillRect(0, (int16_t)(ry + ROW_H), TIDE_LIST_RIGHT, 1, ui::tide::WHITE_LINE);
  }

  const int16_t maxS = maxScrollFor(st.nRows);
  if (maxS > 0) {
    const int16_t sbX = UI_W - 6;
    const int16_t sbY = LIST_TOP;
    const int16_t sbH = (int16_t)(LIST_BOTTOM - LIST_TOP - 6);
    c.fillRect(sbX, sbY, 4, sbH, ui::blend565(ui::tide::BG_COBALT, ui::tide::WHITE, 50));
    int16_t thumbH = (int16_t)((int32_t)sbH * (LIST_BOTTOM - LIST_TOP) / (st.nRows * ROW_PITCH));
    if (thumbH < 24) thumbH = 24;
    int16_t clampedScroll = scrollPx;
    if (clampedScroll < 0) clampedScroll = 0;
    if (clampedScroll > maxS) clampedScroll = maxS;
    const int16_t thumbY = (int16_t)(sbY + (int32_t)(sbH - thumbH) * clampedScroll / maxS);
    c.fillRect(sbX, thumbY, 4, thumbH, ui::tide::WHITE);
  }

  return topTouched;
}

void drawRankHeaderAndFooterTide(NovaCanvas& c, const NovaState& st, bool drawTopBar) {
  if (drawTopBar) {
    c.fillRect(0, 0, UI_W, LIST_TOP - 2, ui::tide::BG_COBALT);
    ui::tide::drawTopStrip(c, st, 3, ui::tide::BG_COBALT);
  } else {
    c.fillRect(0, 38, UI_W, LIST_TOP - 2 - 38, ui::tide::BG_COBALT);
  }
  c.fillRect(0, LIST_BOTTOM, UI_W, UI_H - LIST_BOTTOM, ui::tide::BG_COBALT);

  int16_t maxS = maxScrollFor(st.nRows);
  int16_t clampedScroll = (int16_t)lroundf(s_scrollY);
  if (clampedScroll < 0) clampedScroll = 0;
  if (clampedScroll > maxS) clampedScroll = maxS;

  int firstVis = (clampedScroll + 12) / ROW_PITCH + 1;
  int lastVis = (clampedScroll + (LIST_BOTTOM - LIST_TOP) - 12) / ROW_PITCH + 1;
  if (firstVis < 1) firstVis = 1;
  if (lastVis > st.nRows) lastVis = st.nRows;
  if (lastVis < firstVis) lastVis = firstVis;

  char titleBuf[40];
  snprintf(titleBuf, sizeof(titleBuf), "编程榜 %d-%d/%u", firstVis, lastVis, (unsigned)st.nRows);
  ui::drawText(c, ui::fontCjk16(), UI_SAFE_L, 80, titleBuf, ui::tide::WHITE, ui::tide::BG_COBALT);

  // 模式切换钮：纯白实心反色（钴蓝字），往上缩 4px 给下方 2px 白线留出呼吸缝
  const char* modeLbl = (s_viewMode == 0) ? "B·F·K 维度" : "审美·耗时";
  const ui::Rect tideModeR{ BTN_MODE.x, (int16_t)(BTN_MODE.y - 5), BTN_MODE.w, BTN_MODE.h };
  c.fillRect(tideModeR.x, tideModeR.y, tideModeR.w, tideModeR.h, ui::tide::WHITE);
  ui::drawTextCenteredInRect(c, ui::fontCjk14(), tideModeR, modeLbl,
                             ui::tide::BG_COBALT, ui::tide::WHITE);

  // 表头下方 2px 纯白实线
  c.fillRect(0, 93, UI_W, 2, ui::tide::WHITE);

  if (s_hasScrolled) {
    char ageBuf[16];
    if (st.rankRxMs == 0) {
      snprintf(ageBuf, sizeof(ageBuf), "--");
    } else {
      uint32_t ageSec = (st.nowMs >= st.rankRxMs) ? ((st.nowMs - st.rankRxMs) / 1000u) : 0u;
      if (ageSec < 60) snprintf(ageBuf, sizeof(ageBuf), "%us前", (unsigned)ageSec);
      else if (ageSec < 3600) snprintf(ageBuf, sizeof(ageBuf), "%um前", (unsigned)(ageSec / 60));
      else snprintf(ageBuf, sizeof(ageBuf), "%uh前", (unsigned)(ageSec / 3600));
    }
    char footBuf[64];
    const char* src = st.rankSrc[0] ? st.rankSrc : "ModelDial";
    const char* lic = st.rankLic[0] ? st.rankLic : "CC BY 4.0";
    snprintf(footBuf, sizeof(footBuf), "%s · %s · 更新于 %s", src, lic, ageBuf);
    ui::drawTextCentered(c, ui::fontCjk14(), UI_W / 2, 424, footBuf,
                         ui::tide::WHITE_DIM, ui::tide::BG_COBALT);
  } else {
    ui::drawTextCentered(c, ui::fontCjk14(), UI_W / 2, 424,
                         "上下滑动翻榜 · ModelDial CC BY 4.0",
                         ui::tide::WHITE_DIM, ui::tide::BG_COBALT);
  }
}

void drawRankTide(NovaCanvas& c, const NovaState& st) {
  c.fillScreen(ui::tide::BG_COBALT);

  int16_t maxS = maxScrollFor(st.nRows);
  if (!s_touchActive && !s_flinging && !s_bouncing) {
    if (s_scrollY > (float)maxS) s_scrollY = (float)maxS;
    if (s_scrollY < 0.0f) s_scrollY = 0.0f;
  }

  if (st.nRows == 0) {
    ui::tide::drawTopStrip(c, st, 3, ui::tide::BG_COBALT);
    ui::drawText(c, ui::fontCjk16(), UI_SAFE_L, 84, "编程榜", ui::tide::WHITE, ui::tide::BG_COBALT);
    c.fillRect(0, 90, UI_W, 2, ui::tide::WHITE);
    ui::drawTextCentered(c, ui::fontCjk16(), UI_W / 2, 200, "暂无榜单数据",
                         ui::tide::WHITE, ui::tide::BG_COBALT);
    ui::drawTextCentered(c, ui::fontCjk14(), UI_W / 2, 232, "等待 DSH 同步 ModelDial",
                         ui::tide::WHITE_DIM, ui::tide::BG_COBALT);
    return;
  }

  drawRankRowsAndScrollbarTide(c, st);
  drawRankHeaderAndFooterTide(c, st, true);
}

// ── 值班簿（CLAUDE）榜单页：点线引导 + 14 格砖条 ────────────────────────
// 设计真值：design-preview/pages.html 的 drawRank / rankRows
// （cells 14 / cw 5 / gap 2 → 砖条 x=60..156；厂商 172；行距 37，一屏 8 行）。
// 双维度是稿子明确的交互：B·F·K 按 row.s 排、右侧看价格；审美·耗时按 row.a 排、右侧看时长。
// 排序在本地做（宿主给的 r 只是 B·F·K 序），换成审美维度后名次会重排——这是稿子的行为。
namespace cl = ui::claude;

uint8_t s_rkMode = 0;    // 0 = B·F·K，1 = 审美 · 耗时
int8_t  s_rkSel  = -1;   // 选中行（排序后的下标，-1 = 没选）

struct RkRowView {
  const RankRow* row;
  float          score;
  uint8_t        rank;
};

struct RkView {
  RkRowView rows[cl::rkRowsMax];
  uint8_t   n;
  float     maxS;
  float     minS;
};

float rkScoreFor(const RankRow& r, uint8_t mode) {
  return (mode == 0) ? r.s : (float)r.a;
}

RkView rkViewFor(const NovaState& st, uint8_t mode) {
  RkView v{};
  const uint8_t n = (st.nRows > MAX_RANK_ROWS) ? (uint8_t)MAX_RANK_ROWS : st.nRows;
  uint8_t idx[MAX_RANK_ROWS];
  for (uint8_t i = 0; i < n; i++) idx[i] = i;
  // 选择排序；并列时保留宿主顺序（宿主已经按 r 排好），和稿子的 Array.sort 稳定语义一致。
  for (uint8_t i = 0; i < n; i++) {
    uint8_t best = i;
    for (uint8_t j = (uint8_t)(i + 1); j < n; j++) {
      if (rkScoreFor(st.rows[idx[j]], mode) > rkScoreFor(st.rows[idx[best]], mode)) best = j;
    }
    if (best != i) {
      const uint8_t t = idx[i];
      idx[i] = idx[best];
      idx[best] = t;
    }
  }
  v.n = (n > cl::rkRowsMax) ? (uint8_t)cl::rkRowsMax : n;
  for (uint8_t i = 0; i < v.n; i++) {
    v.rows[i].row = &st.rows[idx[i]];
    v.rows[i].score = rkScoreFor(st.rows[idx[i]], mode);
    v.rows[i].rank = (uint8_t)(i + 1);
  }
  v.maxS = (v.n > 0) ? v.rows[0].score : 0.0f;
  v.minS = (v.n > 0) ? v.rows[v.n - 1].score : 0.0f;
  return v;
}

void rkDrawRow(NovaCanvas& c, const RkView& v, uint8_t i, int16_t ox, int16_t oy) {
  const cl::Palette& T = cl::T();
  const RankRow& r = *v.rows[i].row;
  const uint8_t rk = v.rows[i].rank;
  const bool isTop = (rk == 1);
  const bool isSel = (s_rkSel == (int8_t)i);
  const int16_t x0 = (int16_t)(cl::X0 + ox);
  const int16_t x1 = (int16_t)(cl::X1 + ox);
  const int16_t y = (int16_t)(cl::rkFirstY + oy + (int16_t)i * cl::rkRowH);

  // 第一名实心星、选中行 ❯、其余空心星（稿子三态）。
  if (isSel) {
    cl::caret(c, (int16_t)(cl::rkCaretX + ox), (int16_t)(y + cl::rkMarkYOff), 5, T.accent);
  } else if (isTop) {
    cl::star(c, (int16_t)(cl::rkStarX + ox), (int16_t)(y + cl::rkMarkYOff), 5, T.accent);
  } else {
    cl::starOutline(c, (int16_t)(cl::rkStarX + ox), (int16_t)(y + cl::rkMarkYOff), 5,
                    ui::blend565(T.bg, T.ghostInk, 230));
  }

  char rkBuf[8];
  snprintf(rkBuf, sizeof(rkBuf), "%02u", (unsigned)rk);
  ui::drawText(c, ui::fontAscii14(), (int16_t)(cl::rkRankX + ox), (int16_t)(y + 4), rkBuf,
               (isTop || isSel) ? T.accentInk : T.muted, T.bg);

  char scoreBuf[12];
  snprintf(scoreBuf, sizeof(scoreBuf), "%.1f", v.rows[i].score);
  const int16_t sw = (int16_t)ui::textAdvance(c, ui::fontAscii18(), scoreBuf);
  cl::textRight(c, ui::fontAscii18(), x1, (int16_t)(y + cl::rkScoreLift), scoreBuf,
                (isTop || isSel) ? T.accentInk : T.ink, T.bg);

  const int16_t nameX = (int16_t)(cl::rkNameX + ox);
  int16_t nameMax = (int16_t)(x1 - sw - 8 - nameX - 6);
  if (nameMax < 30) nameMax = 30;
  char nameBuf[40];
  ui::fitUtf8Line(c, ui::fontCjk14(), r.m, nameMax, nameBuf, sizeof(nameBuf));
  ui::drawText(c, ui::fontCjk14(), nameX, (int16_t)(y + 4), nameBuf,
               isSel ? T.accentInk : T.ink, T.bg);
  const int16_t nw = (int16_t)ui::textAdvance(c, ui::fontCjk14(), nameBuf);

  // 点线引导：名字后 6px 起、分数左侧 8px 止；稿子 dottedLine 是 1 亮 2 暗。
  const int16_t dotX = (int16_t)(nameX + nw + 6);
  const int16_t dotW = (int16_t)(x1 - sw - 8 - dotX);
  if (dotW > 4) cl::dottedH(c, dotX, y, dotW, ui::blend565(T.bg, T.line2, 217), 1, 2);

  const int16_t barX = (int16_t)(cl::rkNameX + ox);
  const int16_t barY = (int16_t)(y + cl::rkBarYOff);
  const float span = (v.maxS - v.minS > 0.1f) ? (v.maxS - v.minS) : 0.1f;
  float ratio = (v.rows[i].score - v.minS) / span;
  if (ratio < 0.0f) ratio = 0.0f;
  if (ratio > 1.0f) ratio = 1.0f;
  int on = (int)lroundf(4.0f + ratio * (float)(cl::rkCells - 4));
  if (on < 4) on = 4;
  if (on > cl::rkCells) on = cl::rkCells;
  const uint16_t fillCol = (isTop || isSel) ? T.accent : T.ghost;
  const uint16_t slotCol = ui::blend565(T.bg, T.line2, 166);   // 0.65 alpha
  for (int k = 0; k < cl::rkCells; k++) {
    const int16_t bx = (int16_t)(barX + k * (cl::rkCellW + cl::rkCellGap));
    if (k < on) c.fillRect(bx, barY, cl::rkCellW, cl::rkCellH, fillCol);
    else cl::ghostBox(c, bx, barY, cl::rkCellW, cl::rkCellH, slotCol);
  }

  // 右端数值：B·F·K 维度看价格，审美维度看时长（稿子同）。
  char valBuf[16];
  snprintf(valBuf, sizeof(valBuf), "%s", (s_rkMode == 0) ? r.cost : r.dur);
  const int16_t vw = (int16_t)ui::textAdvance(c, ui::fontAscii14(), valBuf);
  const int16_t vendX = (int16_t)(cl::rkVendorX + ox);
  int16_t vendMax = (int16_t)(x1 - vw - 12 - vendX);
  if (vendMax < 20) vendMax = 20;
  char vendBuf[16];
  ui::fitUtf8Line(c, ui::fontCjk14(), r.e, vendMax, vendBuf, sizeof(vendBuf));
  ui::drawText(c, ui::fontCjk14(), vendX, (int16_t)(barY + 6), vendBuf, T.dim, T.bg);
  if (r.isNew) {
    const int16_t nvx = (int16_t)(vendX + (int16_t)ui::textAdvance(c, ui::fontCjk14(), vendBuf) + 6);
    ui::drawText(c, ui::fontAscii14(), nvx, (int16_t)(barY + 6), "NEW", T.warn, T.bg);
  }
  cl::textRight(c, ui::fontAscii14(), x1, (int16_t)(barY + 6), valBuf, T.muted, T.bg);
}

void drawRankClaude(NovaCanvas& c, const NovaState& st) {
  const cl::Palette& T = cl::T();
  const int16_t ox = ui::burnOffsetX(st.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.burnInStep);
  c.fillRect(0, 0, UI_W, UI_H, T.bg);
  cl::topBar(c, st);

  cl::eyebrow(c, "RANK", "编程榜", s_rkMode == 0 ? "B·F·K 维度" : "审美 · 耗时", T.accent, false,
              ui::fontCjk14(), ox, oy, T.accentInk);
  const int16_t x0 = (int16_t)(cl::X0 + ox);
  const int16_t x1 = (int16_t)(cl::X1 + ox);
  cl::hline(c, x0, (int16_t)(cl::rkRuleTop + oy), (int16_t)(cl::X1 - cl::X0), T.line);

  const RkView v = rkViewFor(st, s_rkMode);
  if (v.n == 0) {
    ui::drawTextCentered(c, ui::fontCjk16(), (int16_t)(cl::CX + ox), (int16_t)(200 + oy),
                         "暂无榜单数据", T.ink, T.bg);
    ui::drawTextCentered(c, ui::fontCjk14(), (int16_t)(cl::CX + ox), (int16_t)(232 + oy),
                         "等待 DSH 同步 ModelDial", T.muted, T.bg);
    cl::footer(c, 3, 6, cl::sigForPet(settingsGet().petKind), ox, oy);
    return;
  }

  for (uint8_t i = 0; i < v.n; i++) rkDrawRow(c, v, i, ox, oy);

  cl::hline(c, x0, (int16_t)(cl::rkRuleBot + oy), (int16_t)(cl::X1 - cl::X0), T.line);
  cl::elbow(c, x0, (int16_t)(cl::rkFootBase - 10 + oy), 9, T.muted);
  const int16_t fx = (int16_t)(x0 + cl::rkFootIndent);
  if (s_rkSel >= 0 && s_rkSel < (int8_t)v.n) {
    const RankRow& cur = *v.rows[s_rkSel].row;
    char lineBuf[64];
    snprintf(lineBuf, sizeof(lineBuf), "%s · %s", cur.m, cur.dur);
    char fit[64];
    int16_t rightW = (int16_t)ui::textAdvance(c, ui::fontAscii14(), cur.cost);
    ui::fitUtf8Line(c, ui::fontCjk14(), lineBuf, (int16_t)(x1 - fx - rightW - 10), fit,
                    sizeof(fit));
    ui::drawText(c, ui::fontCjk14(), fx, (int16_t)(cl::rkFootBase + oy), fit, T.ink, T.bg);
    cl::textRight(c, ui::fontAscii14(), x1, (int16_t)(cl::rkFootBase + oy), cur.cost, T.accentInk,
                  T.bg);
  } else {
    ui::drawText(c, ui::fontCjk14(), fx, (int16_t)(cl::rkFootBase + oy),
                 "点右上切维度 · 点行看明细", T.muted, T.bg);
    char topBuf[20];
    snprintf(topBuf, sizeof(topBuf), "TOP %u/%u", (unsigned)v.n, (unsigned)st.nRows);
    cl::textRight(c, ui::fontAscii14(), x1, (int16_t)(cl::rkFootBase + oy), topBuf, T.muted, T.bg);
  }
  cl::footer(c, 3, 6, cl::sigForPet(settingsGet().petKind), ox, oy);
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

bool pageRankTick(uint32_t nowMs) {
  if (ui::isClaudeTheme()) {   // 值班簿一屏 8 行、不滚动：别让老主题的惯性状态推列表脏框
    s_touchActive = false;
    s_flinging = false;
    s_bouncing = false;
    s_flingVel = 0.0f;
    return false;
  }
  if (s_touchActive || s_lastNRows == 0) return false;

  float maxS = (float)maxScrollFor(s_lastNRows);

  if (s_bouncing) {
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

  if (!s_flinging) return false;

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

void pageRankDrawList(NovaCanvas& c, const NovaState& st) {
  s_lastNRows = st.nRows;
  // 值班簿不滚动、也没有列表脏框：局部重绘这条路对它不成立，走整帧。
  if (ui::isClaudeTheme()) return;
  if (st.nRows == 0) return;

  if (ui::isTideTheme()) {
    bool topTouched = drawRankRowsAndScrollbarTide(c, st);
    drawRankHeaderAndFooterTide(c, st, topTouched);
    return;
  }

  bool topTouched = drawRankRowsAndScrollbar(c, st);
  // Keep fb outside [96, 391) spotless so partial display pushes never leak clipped row edges.
  drawRankHeaderAndFooter(c, st, topTouched);
}

void pageRankDraw(NovaCanvas& c, const NovaState& st) {
  s_lastNRows = st.nRows;
  // 值班簿：点线引导 + 14 格砖条（P4）。
  if (ui::isClaudeTheme()) {
    drawRankClaude(c, st);
    return;
  }
  if (ui::isTideTheme()) {
    drawRankTide(c, st);
    return;
  }
  c.fillScreen(ui::COL_BG);

  int16_t maxS = maxScrollFor(st.nRows);
  if (!s_touchActive && !s_flinging && !s_bouncing) {
    if (s_scrollY > (float)maxS) s_scrollY = (float)maxS;
    if (s_scrollY < 0.0f) s_scrollY = 0.0f;
  }

  if (st.nRows == 0) {
    ui::drawTopBar(c, st, 3);
    ui::drawText(c, ui::fontCjk16(), 22, 85, "ModelDial 编程榜", ui::COL_TEXT, ui::COL_BG);
    ui::drawCard(c, 22, 120, 324, 144, ui::COL_CARD, ui::COL_BORDER, 18);
    ui::drawTextCentered(c, ui::fontCjk16(), UI_W / 2, 182, "暂无榜单数据",
                         ui::COL_TEXT, ui::COL_CARD);
    ui::drawTextCentered(c, ui::fontCjk14(), UI_W / 2, 218, "等待 DSH 同步 ModelDial",
                         ui::COL_DIM, ui::COL_CARD);
    return;
  }

  drawRankRowsAndScrollbar(c, st);
  drawRankHeaderAndFooter(c, st, true);
}

UiAction pageRankTap(int16_t x, int16_t y) {
  if (ui::isClaudeTheme()) {
    // 稿子的两个热区：右上角眉标那一带切维度；行区（80..394）点行看明细。
    if (y >= 46 && y <= 80 && x >= cl::rkNoteHitX) {
      s_rkMode = (uint8_t)((s_rkMode + 1) % 2);
      s_rkSel = -1;
      return UiAction{ UiAction::RANK_REDRAW, 0 };
    }
    if (y >= 80 && y <= 394) {
      const int idx = (int)((y - 80) / cl::rkRowH);
      if (idx >= 0 && idx < (int)cl::rkRowsMax) {
        s_rkSel = (s_rkSel == (int8_t)idx) ? -1 : (int8_t)idx;
        return UiAction{ UiAction::RANK_REDRAW, 0 };
      }
    }
    return UiAction{};
  }
  const ui::Rect btn = ui::isTideTheme()
                         ? ui::Rect{ BTN_MODE.x, (int16_t)(BTN_MODE.y - 5), BTN_MODE.w, BTN_MODE.h }
                         : BTN_MODE;
  if (btn.contains(x, y)) {
    s_viewMode = (s_viewMode + 1) % 2;
    return UiAction{ UiAction::RANK_REDRAW, 0 };
  }
  return UiAction{};
}

bool pageRankHitRect(int16_t x, int16_t y, const NovaState& st, const NovaSettings&,
                     ui::Rect* out) {
  if (!out || st.nRows == 0) return false;
  if (ui::isClaudeTheme()) {
    const int16_t ox = ui::burnOffsetX(st.burnInStep);
    const int16_t oy = ui::burnOffsetY(st.burnInStep);
    if (y >= 46 && y <= 80 && x >= cl::rkNoteHitX) {
      *out = ui::Rect{ (int16_t)(cl::rkNoteHitX + ox), (int16_t)(46 + oy), 150, 34 };
      return true;
    }
    const int idx = (int)((y - oy - 80) / cl::rkRowH);
    if (y >= 80 && y <= 394 && idx >= 0 && idx < (int)cl::rkRowsMax) {
      const int16_t ry = (int16_t)(80 + idx * cl::rkRowH + oy);
      *out = ui::Rect{ (int16_t)(cl::X0 + ox), ry, (int16_t)(cl::X1 - cl::X0), cl::rkRowH };
      return true;
    }
    return false;
  }
  const ui::Rect btn = ui::isTideTheme()
                         ? ui::Rect{ BTN_MODE.x, (int16_t)(BTN_MODE.y - 5), BTN_MODE.w, BTN_MODE.h }
                         : BTN_MODE;
  if (btn.contains(x, y)) {
    *out = btn;
    return true;
  }
  return false;
}

ui::Rect pageRankListRect() {
  // 推送从 LIST_TOP 上方的清底色带起 2px（96）：98 是滚动裁切线，
  // 这 2px 差值是有意的，别对齐成 98。
  return { 0, LIST_TOP - 2, UI_W, LIST_BOTTOM - (LIST_TOP - 2) };
}

void pageRankOnExit() {
  s_rkSel = -1;
  s_touchActive = false;
  s_flinging = false;
  s_bouncing = false;
  s_flingVel = 0.0f;
  s_sampleCount = 0;
}
