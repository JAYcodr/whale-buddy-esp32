#include "ui/themes/theme_ops.h"
#include "ui/theme.h"
#include <stdio.h>

namespace {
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

void rkDrawRow(NovaCanvas& c, const RkView& v, uint8_t i, int16_t ox, int16_t oy, int8_t liftPx = 0) {
  const cl::Palette& T = cl::T();
  const RankRow& r = *v.rows[i].row;
  const uint8_t rk = v.rows[i].rank;
  const bool isTop = (rk == 1);
  const bool isSel = (s_rkSel == (int8_t)i);
  const int16_t x0 = (int16_t)(cl::X0 + ox);
  const int16_t x1 = (int16_t)(cl::X1 + ox);
  const int16_t y = (int16_t)(cl::rkFirstY + oy + (int16_t)i * cl::rkRowH + liftPx);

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

void drawRankClaude(NovaCanvas& c, const NovaState& st, int8_t topLiftPx) {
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

  for (uint8_t i = 0; i < v.n; i++) rkDrawRow(c, v, i, ox, oy, (i == 0) ? topLiftPx : 0);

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


void drawClaude(NovaCanvas& c, const NovaState& st, float, bool, uint8_t, int8_t topLiftPx) {
  drawRankClaude(c, st, topLiftPx);
}

void drawListClaude(NovaCanvas& c, const NovaState& st, float, bool, uint8_t, int8_t topLiftPx) {
  const RkView v = rkViewFor(st, s_rkMode);
  if (v.n == 0) return;
  const cl::Palette& T = cl::T();
  const int16_t ox = ui::burnOffsetX(st.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.burnInStep);
  const ui::Rect rr = pageRankListRect();
  c.fillRect(rr.x, rr.y, rr.w, rr.h, T.bg);
  for (uint8_t i = 0; i < v.n; i++) {
    rkDrawRow(c, v, i, ox, oy, (i == 0) ? topLiftPx : 0);
  }
}

UiAction tapClaude(int16_t x, int16_t y, uint8_t&) {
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

bool hitRectClaude(int16_t x, int16_t y, const NovaState& st, ui::Rect* out) {
  if (!out || st.nRows == 0) return false;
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

void onExitClaude() { s_rkSel = -1; }

}  // namespace

namespace ui::themes {
const RankOps& rankOpsClaude() {
  static constexpr RankOps kOps = { drawClaude, drawListClaude, tapClaude, hitRectClaude, onExitClaude };
  return kOps;
}
}  // namespace ui::themes
