#include "model/rank_view.h"
#include "ui/theme.h"
#include "ui/themes/theme_ops.h"
#include <math.h>
#include <stdio.h>

namespace {
// 设计真值：design-preview/pages.html 的 drawRank / rankRows
// （cells 14 / cw 5 / gap 2 → 砖条 x=60..156；厂商 172；行距 37，一屏可见 8 行，支持滚动到 24 行）。
namespace cl = ui::claude;

uint8_t s_rkMode = 0;    // 0 = B·F·K，1 = 审美 · 耗时
int8_t  s_rkSel  = -1;   // 选中行（排序后的下标，-1 = 没选）

void rkDrawRow(NovaCanvas& c, const rank_model::RankListView& v, uint8_t i,
               int16_t ox, int16_t oy, int16_t y) {
  const cl::Palette& T = cl::T();
  const rank_model::RankItem& item = v.items[i];
  const RankRow& r = *item.row;
  const bool isTop = (item.rank == 1);
  const bool isSel = (s_rkSel == (int8_t)i);
  const int16_t x0 = (int16_t)(cl::X0 + ox);
  const int16_t x1 = (int16_t)(cl::X1 + ox);

  // 第一名实心星、选中行 ❯、其余空心星（稿子三态）。
  if (isSel) {
    cl::caret(c, (int16_t)(cl::rkCaretX + ox), (int16_t)(y + cl::rkMarkYOff), 5, T.accent);
  } else if (isTop) {
    cl::star(c, (int16_t)(cl::rkStarX + ox), (int16_t)(y + cl::rkMarkYOff), 5, T.accent);
  } else {
    cl::starOutline(c, (int16_t)(cl::rkStarX + ox), (int16_t)(y + cl::rkMarkYOff), 5,
                    ui::blend565(T.bg, T.ghostInk, 230));
  }

  ui::drawText(c, ui::fontAscii14(), (int16_t)(cl::rkRankX + ox), (int16_t)(y + 4), item.rankText,
               (isTop || isSel) ? T.accentInk : T.muted, T.bg);

  const int16_t sw = (int16_t)ui::textAdvance(c, ui::fontAscii18(), item.scoreText);
  cl::textRight(c, ui::fontAscii18(), x1, (int16_t)(y + cl::rkScoreLift), item.scoreText,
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
  const float span = (v.maxScore - v.minScore > 0.1f) ? (v.maxScore - v.minScore) : 0.1f;
  float ratio = (item.score - v.minScore) / span;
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

  // 右端数值：B·F·K 维度看价格，审美维度看时长。
  const int16_t vw = (int16_t)ui::textAdvance(c, ui::fontAscii14(), item.subText);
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
  cl::textRight(c, ui::fontAscii14(), x1, (int16_t)(barY + 6), item.subText, T.muted, T.bg);
}

void rkDrawClippedRows(NovaCanvas& c, const rank_model::RankListView& v,
                       int16_t ox, int16_t oy, int16_t scrollPx, int8_t topLiftPx) {
  const cl::Palette& T = cl::T();
  const int16_t viewTop = (int16_t)(cl::rkRuleTop + 3 + oy);
  const int16_t viewBot = (int16_t)(cl::rkRuleBot - 3 + oy);

  for (uint8_t i = 0; i < v.count; i++) {
    const int16_t lift = (i == 0) ? topLiftPx : 0;
    const int16_t y = (int16_t)(cl::rkFirstY + oy + (int16_t)i * cl::rkRowH - scrollPx + lift);
    // 半截行最多允许在边界外 8px，超出直接跳过，避免越界擦到眉标或页脚。
    if (y + 20 <= viewTop || y - 10 >= viewBot) continue;
    if (y - 10 < viewTop - 8 || y + 20 > viewBot + 8) continue;
    rkDrawRow(c, v, i, ox, oy, y);
  }

  // 用底色收齐上下边界 2..8px 溢出，并保持两条分隔线完整（局部重绘不碰 eyebrow/footer）。
  const int16_t maskTop = (int16_t)(cl::rkRuleTop - 8 + oy);
  if (viewTop > maskTop) c.fillRect(0, maskTop, UI_W, (int16_t)(viewTop - maskTop), T.bg);
  c.fillRect(0, viewBot, UI_W, 8, T.bg);
  const int16_t x0 = (int16_t)(cl::X0 + ox);
  cl::hline(c, x0, (int16_t)(cl::rkRuleTop + oy), (int16_t)(cl::X1 - cl::X0), T.line);
  cl::hline(c, x0, (int16_t)(cl::rkRuleBot + oy), (int16_t)(cl::X1 - cl::X0), T.line);
}

void drawRankClaude(NovaCanvas& c, const NovaState& st, float scrollY, int8_t topLiftPx) {
  const cl::Palette& T = cl::T();
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  c.fillRect(0, 0, UI_W, UI_H, T.bg);
  cl::topBar(c, st);

  cl::eyebrow(c, "RANK", "编程榜", s_rkMode == 0 ? "B·F·K 维度" : "审美 · 耗时", T.accent, false,
              ui::fontCjk14(), ox, oy, T.accentInk);
  const int16_t x0 = (int16_t)(cl::X0 + ox);
  const int16_t x1 = (int16_t)(cl::X1 + ox);
  cl::hline(c, x0, (int16_t)(cl::rkRuleTop + oy), (int16_t)(cl::X1 - cl::X0), T.line);

  const rank_model::RankListView v = rank_model::buildRankListView(st, s_rkMode, true);
  if (v.count == 0) {
    ui::drawTextCentered(c, ui::fontCjk16(), (int16_t)(cl::CX + ox), (int16_t)(200 + oy),
                         "暂无榜单数据", T.ink, T.bg);
    ui::drawTextCentered(c, ui::fontCjk14(), (int16_t)(cl::CX + ox), (int16_t)(232 + oy),
                         "等待 DSH 同步 ModelDial", T.muted, T.bg);
    cl::footer(c, 3, 6, cl::sigForPet(settingsGet().petKind), ox, oy);
    return;
  }

  const int16_t scrollPx = (int16_t)lroundf(scrollY);
  rkDrawClippedRows(c, v, ox, oy, scrollPx, topLiftPx);

  cl::elbow(c, x0, (int16_t)(cl::rkFootBase - 10 + oy), 9, T.muted);
  const int16_t fx = (int16_t)(x0 + cl::rkFootIndent);
  if (s_rkSel >= 0 && s_rkSel < (int8_t)v.count) {
    const RankRow& cur = *v.items[s_rkSel].row;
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
                 "点右上切维度 · 滑动翻榜", T.muted, T.bg);
    char topBuf[20];
    if (v.count > cl::rkRowsMax) {
      int firstVis = (int)(scrollPx / cl::rkRowH) + 1;
      if (firstVis < 1) firstVis = 1;
      if (firstVis > (int)v.count) firstVis = (int)v.count;
      int lastVis = firstVis + (int)cl::rkRowsMax - 1;
      if (lastVis > (int)v.count) lastVis = (int)v.count;
      snprintf(topBuf, sizeof(topBuf), "%d-%d/%u", firstVis, lastVis, (unsigned)v.count);
    } else {
      snprintf(topBuf, sizeof(topBuf), "TOP %u/%u", (unsigned)v.count, (unsigned)st.rank.nRows);
    }
    cl::textRight(c, ui::fontAscii14(), x1, (int16_t)(cl::rkFootBase + oy), topBuf, T.muted, T.bg);
  }
  cl::footer(c, 3, 6, cl::sigForPet(settingsGet().petKind), ox, oy);
}

void drawClaude(NovaCanvas& c, const NovaState& st, float scrollY, bool, uint8_t, int8_t topLiftPx) {
  drawRankClaude(c, st, scrollY, topLiftPx);
}

void drawListClaude(NovaCanvas& c, const NovaState& st, float scrollY, bool, uint8_t,
                    int8_t topLiftPx) {
  const rank_model::RankListView v = rank_model::buildRankListView(st, s_rkMode, true);
  if (v.count == 0) return;
  const cl::Palette& T = cl::T();
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  const ui::Rect rr = pageRankListRect();
  c.fillRect(rr.x, rr.y, rr.w, rr.h, T.bg);
  const int16_t scrollPx = (int16_t)lroundf(scrollY);
  rkDrawClippedRows(c, v, ox, oy, scrollPx, topLiftPx);
}

UiAction tapClaude(int16_t x, int16_t y, uint8_t&, float scrollY, const NovaState& st) {
  // 与 hitRectClaude / 绘制共用 burnOffset（§6.2-4）。
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  x = (int16_t)(x - ox);
  y = (int16_t)(y - oy);
  if (y >= 46 && y <= 80 && x >= cl::rkNoteHitX) {
    s_rkMode = (uint8_t)((s_rkMode + 1) % 2);
    s_rkSel = -1;
    return UiAction{ UiAction::RANK_REDRAW, 0 };
  }
  if (y >= (cl::rkRuleTop + 3) && y < (cl::rkRuleBot - 3)) {
    const int16_t scrollPx = (int16_t)lroundf(scrollY);
    const int idx = (int)((y - (cl::rkFirstY - 14) + scrollPx) / cl::rkRowH);
    if (idx >= 0 && idx < MAX_RANK_ROWS) {
      s_rkSel = (s_rkSel == (int8_t)idx) ? -1 : (int8_t)idx;
      return UiAction{ UiAction::RANK_REDRAW, 0 };
    }
  }
  return UiAction{};
}

bool hitRectClaude(int16_t x, int16_t y, const NovaState& st, float scrollY, ui::Rect* out) {
  if (!out || st.rank.nRows == 0) return false;
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  // tip 区与 tapClaude 同一套「先减偏移」语义：命中框仍返回屏幕坐标。
  if (y >= (int16_t)(46 + oy) && y <= (int16_t)(80 + oy) && x >= (int16_t)(cl::rkNoteHitX + ox)) {
    *out = ui::Rect{ (int16_t)(cl::rkNoteHitX + ox), (int16_t)(46 + oy), 150, 34 };
    return true;
  }
  const int16_t viewTop = (int16_t)(cl::rkRuleTop + 3 + oy);
  const int16_t viewBot = (int16_t)(cl::rkRuleBot - 3 + oy);
  if (y < viewTop || y >= viewBot) return false;
  const int16_t scrollPx = (int16_t)lroundf(scrollY);
  const int idx = (int)((y - oy - (cl::rkFirstY - 14) + scrollPx) / cl::rkRowH);
  const uint8_t nMax = (st.rank.nRows > MAX_RANK_ROWS) ? (uint8_t)MAX_RANK_ROWS : st.rank.nRows;
  if (idx >= 0 && idx < (int)nMax) {
    int16_t y0 = (int16_t)((cl::rkFirstY - 14) + idx * cl::rkRowH - scrollPx + oy);
    int16_t y1 = (int16_t)(y0 + cl::rkRowH);
    if (y0 < viewTop) y0 = viewTop;
    if (y1 > viewBot) y1 = viewBot;
    if (y1 <= y0) return false;
    *out = ui::Rect{ (int16_t)(cl::X0 + ox), y0, (int16_t)(cl::X1 - cl::X0), (int16_t)(y1 - y0) };
    return true;
  }
  return false;
}

void onExitClaude() { s_rkSel = -1; }

}  // namespace

namespace ui::themes {
const RankOps& rankOpsClaude() {
  static constexpr RankOps kOps = { drawClaude, drawListClaude, tapClaude, hitRectClaude, onExitClaude };
  return kOps;
}
}  // namespace ui::themes
