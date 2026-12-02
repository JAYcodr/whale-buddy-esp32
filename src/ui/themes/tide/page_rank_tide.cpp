#include "model/rank_view.h"
#include "ui/themes/theme_ops.h"
#include "ui/theme.h"
#include "ui/tide_palette.h"
#include <math.h>
#include <stdio.h>

namespace {

constexpr int16_t LIST_TOP    = 98;
constexpr int16_t LIST_BOTTOM = 391;
constexpr int16_t ROW_H           = 54;
constexpr int16_t ROW_PITCH       = 59;
constexpr int16_t TIDE_LIST_RIGHT = UI_W - 12;
constexpr ui::Rect BTN_MODE{ 238, 63 - 5, 110, 28 };

int16_t maxScrollFor(uint8_t nRows) {
  const int16_t viewH = LIST_BOTTOM - LIST_TOP;
  const int16_t totalH = (int16_t)nRows * ROW_PITCH - 5;
  return (totalH > viewH) ? (totalH - viewH) : 0;
}

bool drawRankRowsAndScrollbarTide(NovaCanvas& c, const NovaState& st, float scrollY, uint8_t viewMode,
                                  int8_t topLiftPx) {
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  const int16_t listTop = (int16_t)(LIST_TOP + oy);
  const int16_t listBot = (int16_t)(LIST_BOTTOM + oy);
  c.fillRect(0, (int16_t)(listTop - 2), UI_W, (int16_t)(listBot - (listTop - 2)), ui::tide::BG_COBALT);

  const rank_model::RankListView v = rank_model::buildRankListView(st, viewMode, false);
  int16_t scrollPx = (int16_t)lroundf(scrollY);
  bool topTouched = false;

  for (uint8_t i = 0; i < v.count; i++) {
    const rank_model::RankItem& item = v.items[i];
    const RankRow& row = *item.row;
    const int16_t lift = (i == 0 && item.rank == 1) ? topLiftPx : 0;
    const int16_t ry = (int16_t)(listTop + i * ROW_PITCH - scrollPx + lift);
    if (ry + ROW_H <= listTop - 2 || ry >= listBot) continue;
    if (ry < (int16_t)(60 + oy)) topTouched = true;

    const bool active = item.isActive;
    const uint16_t rowBg = active ? ui::tide::WHITE : ui::tide::BG_COBALT;
    const uint16_t fgMain = active ? ui::tide::SURF_INK : ui::tide::WHITE;
    const uint16_t fgDim  = active ? ui::tide::MUTED_ON_W : ui::tide::WHITE_DIM;

    c.fillRect(ox, ry, TIDE_LIST_RIGHT, ROW_H, rowBg);

    // 第 1 名：左侧 5px 纯白竖标上下各缩 4px，与第 2 名反白行形成清晰切割。
    if (item.rank == 1) {
      c.fillRect(ox, (int16_t)(ry + 4), 5, (int16_t)(ROW_H - 8),
                 active ? ui::tide::SURF_INK : ui::tide::WHITE);
    }

    // 两位记分牌序号（01 / 02 / 03 ...）
    ui::drawText(c, ui::fontNum24(), (int16_t)(12 + ox), (int16_t)(ry + 36),
                 item.rankText, fgMain, rowBg);

    // 模型名 + 强度标 / NEW 标
    ui::TextMetrics scoreM = ui::measureText(c, ui::fontNum24(), item.scoreText);

    const int16_t nameX = (int16_t)(52 + ox);
    const int16_t scoreX = (int16_t)(TIDE_LIST_RIGHT + ox - 10 - (int16_t)scoreM.w);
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
    if (viewMode == 0) {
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
    ui::drawTextRight(c, ui::fontNum24(), (int16_t)(TIDE_LIST_RIGHT + ox - 12), (int16_t)(ry + 36),
                      item.scoreText, fgMain, rowBg);

    // 行间 1px 柔和分割线
    c.fillRect(ox, (int16_t)(ry + ROW_H), TIDE_LIST_RIGHT, 1, ui::tide::WHITE_LINE);
  }

  const int16_t maxS = maxScrollFor(st.rank.nRows);
  if (maxS > 0) {
    const int16_t sbX = (int16_t)(UI_W - 6 + ox);
    const int16_t sbY = listTop;
    const int16_t sbH = (int16_t)(LIST_BOTTOM - LIST_TOP - 6);
    c.fillRect(sbX, sbY, 4, sbH, ui::blend565(ui::tide::BG_COBALT, ui::tide::WHITE, 50));
    int16_t thumbH = (int16_t)((int32_t)sbH * (LIST_BOTTOM - LIST_TOP) / (st.rank.nRows * ROW_PITCH));
    if (thumbH < 24) thumbH = 24;
    int16_t clampedScroll = scrollPx;
    if (clampedScroll < 0) clampedScroll = 0;
    if (clampedScroll > maxS) clampedScroll = maxS;
    const int16_t thumbY = (int16_t)(sbY + (int32_t)(sbH - thumbH) * clampedScroll / maxS);
    c.fillRect(sbX, thumbY, 4, thumbH, ui::tide::WHITE);
  }

  return topTouched;
}

void drawRankHeaderAndFooterTide(NovaCanvas& c, const NovaState& st, bool drawTopBar, float scrollY, bool hasScrolled, uint8_t viewMode) {
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  const int16_t listTop = (int16_t)(LIST_TOP + oy);
  const int16_t listBot = (int16_t)(LIST_BOTTOM + oy);
  if (drawTopBar) {
    c.fillRect(0, 0, UI_W, (int16_t)(listTop - 2), ui::tide::BG_COBALT);
    ui::tide::drawTopStrip(c, st, 3, ui::tide::BG_COBALT);
  } else {
    c.fillRect(0, (int16_t)(38 + oy), UI_W, (int16_t)(listTop - 2 - 38), ui::tide::BG_COBALT);
  }
  c.fillRect(0, listBot, UI_W, (int16_t)(UI_H - listBot), ui::tide::BG_COBALT);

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
  ui::drawText(c, ui::fontCjk16(), (int16_t)(UI_SAFE_L + ox), (int16_t)(80 + oy),
               titleBuf, ui::tide::WHITE, ui::tide::BG_COBALT);

  // 模式切换钮：纯白实心反色（钴蓝字），往上缩 4px 给下方 2px 白线留出呼吸缝
  const char* modeLbl = (viewMode == 0) ? "B·F·K 维度" : "审美·耗时";
  const ui::Rect tideModeR{ (int16_t)(BTN_MODE.x + ox), (int16_t)(BTN_MODE.y - 5 + oy),
                            BTN_MODE.w, BTN_MODE.h };
  c.fillRect(tideModeR.x, tideModeR.y, tideModeR.w, tideModeR.h, ui::tide::WHITE);
  ui::drawTextCenteredInRect(c, ui::fontCjk14(), tideModeR, modeLbl,
                             ui::tide::BG_COBALT, ui::tide::WHITE);

  // 表头下方 2px 纯白实线
  c.fillRect(0, (int16_t)(93 + oy), UI_W, 2, ui::tide::WHITE);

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
    ui::drawTextCentered(c, ui::fontCjk14(), (int16_t)(UI_W / 2 + ox), (int16_t)(424 + oy), footBuf,
                         ui::tide::WHITE_DIM, ui::tide::BG_COBALT);
  } else {
    ui::drawTextCentered(c, ui::fontCjk14(), (int16_t)(UI_W / 2 + ox), (int16_t)(424 + oy),
                         "上下滑动翻榜 · ModelDial CC BY 4.0",
                         ui::tide::WHITE_DIM, ui::tide::BG_COBALT);
  }
}

void drawRankTide(NovaCanvas& c, const NovaState& st, float scrollY, bool hasScrolled, uint8_t viewMode,
                  int8_t topLiftPx) {
  c.fillScreen(ui::tide::BG_COBALT);

  if (st.rank.nRows == 0) {
    const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
    const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
    ui::tide::drawTopStrip(c, st, 3, ui::tide::BG_COBALT);
    ui::drawText(c, ui::fontCjk16(), (int16_t)(UI_SAFE_L + ox), (int16_t)(84 + oy),
                 "编程榜", ui::tide::WHITE, ui::tide::BG_COBALT);
    c.fillRect(0, (int16_t)(90 + oy), UI_W, 2, ui::tide::WHITE);
    ui::drawTextCentered(c, ui::fontCjk16(), (int16_t)(UI_W / 2 + ox), (int16_t)(200 + oy),
                         "暂无榜单数据", ui::tide::WHITE, ui::tide::BG_COBALT);
    ui::drawTextCentered(c, ui::fontCjk14(), (int16_t)(UI_W / 2 + ox), (int16_t)(232 + oy),
                         "等待 DSH 同步 ModelDial", ui::tide::WHITE_DIM, ui::tide::BG_COBALT);
    return;
  }

  drawRankRowsAndScrollbarTide(c, st, scrollY, viewMode, topLiftPx);
  drawRankHeaderAndFooterTide(c, st, true, scrollY, hasScrolled, viewMode);
}

void drawListTide(NovaCanvas& c, const NovaState& st, float scrollY, bool hasScrolled, uint8_t viewMode,
                  int8_t topLiftPx) {
  if (st.rank.nRows == 0) return;
  bool topTouched = drawRankRowsAndScrollbarTide(c, st, scrollY, viewMode, topLiftPx);
  drawRankHeaderAndFooterTide(c, st, topTouched, scrollY, hasScrolled, viewMode);
}

void drawTide(NovaCanvas& c, const NovaState& st, float scrollY, bool hasScrolled, uint8_t viewMode,
              int8_t topLiftPx) {
  drawRankTide(c, st, scrollY, hasScrolled, viewMode, topLiftPx);
}

UiAction tapTide(int16_t x, int16_t y, uint8_t& viewMode, float, const NovaState& st) {
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  // 与绘制 tideModeR（BTN_MODE.y - 5）对齐。
  const ui::Rect mode = { (int16_t)(BTN_MODE.x + ox), (int16_t)(BTN_MODE.y - 5 + oy),
                          BTN_MODE.w, BTN_MODE.h };
  if (mode.contains(x, y)) {
    viewMode = (viewMode + 1) % 2;
    return UiAction{ UiAction::RANK_REDRAW, 0 };
  }
  return UiAction{};
}

bool hitRectTide(int16_t x, int16_t y, const NovaState& st, float, ui::Rect* out) {
  if (!out || st.rank.nRows == 0) return false;
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  const ui::Rect mode = { (int16_t)(BTN_MODE.x + ox), (int16_t)(BTN_MODE.y - 5 + oy),
                          BTN_MODE.w, BTN_MODE.h };
  if (mode.contains(x, y)) { *out = mode; return true; }
  return false;
}

}  // namespace

namespace ui::themes {
const RankOps& rankOpsTide() {
  static constexpr RankOps kOps = { drawTide, drawListTide, tapTide, hitRectTide, nullptr };
  return kOps;
}
}  // namespace ui::themes
