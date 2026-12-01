#include "ui/themes/settings_shared.h"
#include "ui/themes/theme_ops.h"
#include <math.h>
#include <stdio.h>

namespace {
using namespace settings_menu;
}  // namespace

namespace claude_draw {

namespace cl = ui::claude;

// 0..46 是 topBar，46..86（40px 高）是独立返回标题栏，和列表发丝线隔开。
constexpr int16_t C_HDR_FILL_H = ui::themes::SET_HDR_H_CLAUDE;  // 86
constexpr int16_t C_BACK_X     = 20;
constexpr int16_t C_TITLE_TOP  = 46;
constexpr int16_t C_TITLE_H    = C_HDR_FILL_H - C_TITLE_TOP;     // 40
constexpr int16_t C_TOG_W      = 40;
constexpr int16_t C_TOG_H      = 26;

uint16_t cTint(uint16_t col, uint8_t alpha) { return ui::blend565(cl::T().bg, col, alpha); }

// 分组序号：按 RK_GROUP 出现顺序数 01..N（和 TIDE 的编号块同语义）。
uint8_t cGroupNo(uint8_t idx) {
  uint8_t n = 0;
  for (uint8_t i = 0; i <= idx && i < kRowCount; i++) {
    if (kRows[i].kind == RK_GROUP) n++;
  }
  return n;
}

void cTextRightVC(NovaCanvas& c, const AaFont* f, int16_t rightX, int16_t top, int16_t h,
                  const char* s, uint16_t fg, uint16_t bg) {
  if (!s || !s[0]) return;
  const ui::TextMetrics m = ui::measureText(c, f, s);
  const int16_t ty = (int16_t)(top + (h - (int16_t)m.h) / 2 - m.y1);
  cl::textRight(c, f, rightX, ty, s, fg, bg);
}

void drawHeaderClaude(NovaCanvas& c, const NovaState& st) {
  const cl::Palette& T = cl::T();
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);

  c.fillRect(0, 0, UI_W, C_HDR_FILL_H, T.bg);   // 不透明标题带，先擦掉滚上来的行
  cl::topBar(c, st);   // 0..46 + 46 处发丝线，自带烧屏偏移

  // 返回尖角：2px 粗折线，居中于 46..86 标题带，提升可见度与触控体验
  const int16_t bx = (int16_t)(C_BACK_X + ox);
  const int16_t cy = (int16_t)(C_TITLE_TOP + C_TITLE_H / 2 + oy);
  c.drawLine((int16_t)(bx + 7), (int16_t)(cy - 7), bx, cy, T.ink);
  c.drawLine(bx, cy, (int16_t)(bx + 7), (int16_t)(cy + 7), T.ink);
  c.drawLine((int16_t)(bx + 8), (int16_t)(cy - 7), (int16_t)(bx + 1), cy, T.ink);
  c.drawLine((int16_t)(bx + 1), cy, (int16_t)(bx + 8), (int16_t)(cy + 7), T.ink);

  ui::themes::setDrawTextVC(c, ui::fontCjk16(), (int16_t)(bx + 18),
                            (int16_t)(C_TITLE_TOP + oy), C_TITLE_H, "设置", T.ink, T.bg);

  char ver[24];
  snprintf(ver, sizeof(ver), "v%s", NOVA_FW_VER);
  cTextRightVC(c, ui::fontAscii14(), (int16_t)(cl::X1 + ox),
               (int16_t)(C_TITLE_TOP + oy), C_TITLE_H, ver, T.muted, T.bg);

  cl::hline(c, 0, (int16_t)(C_HDR_FILL_H - 1 + oy), UI_W, T.line);
}

void drawGroupClaude(NovaCanvas& c, int16_t labelTop, const char* label, uint8_t idx,
                     int16_t ox, int16_t oy) {
  const cl::Palette& T = cl::T();
  char num[8];
  snprintf(num, sizeof(num), "%02u", (unsigned)cGroupNo(idx));
  const int16_t base = (int16_t)(labelTop + 28 + oy);
  ui::drawText(c, ui::fontAscii14(), (int16_t)(cl::X0 + ox), base, num, T.accentInk, T.bg);
  ui::drawText(c, ui::fontCjk14(), (int16_t)(cl::X0 + 30 + ox), base, label, T.dim, T.bg);
  cl::hline(c, (int16_t)(cl::X0 + ox), (int16_t)(labelTop + 36 + oy),
            (int16_t)(cl::X1 - cl::X0), T.line);
}

void drawToggleClaude(NovaCanvas& c, int16_t top, bool on, int16_t ox, int16_t oy) {
  const cl::Palette& T = cl::T();
  const int16_t y = (int16_t)(top + (ui::themes::SET_ROW_H - C_TOG_H) / 2);
  const int16_t xr = (int16_t)(cl::X1 + ox - C_TOG_W);
  const int16_t xl = (int16_t)(xr - C_TOG_W);

  // 选中格填 selBg：炭黑主题是白块，暖纸主题是陶土块（不再刷黑块压黑字）。
  const ui::Rect rOn{ xl, y, C_TOG_W, C_TOG_H };
  const ui::Rect rOff{ xr, y, C_TOG_W, C_TOG_H };
  if (on) {
    c.fillRect(rOn.x, rOn.y, rOn.w, rOn.h, T.selBg);
    ui::drawTextCenteredInRect(c, ui::fontCjk14(), rOn, "开", T.selInk, T.selBg);
    cl::ghostBox(c, rOff.x, rOff.y, rOff.w, rOff.h, T.line2);
    ui::drawTextCenteredInRect(c, ui::fontCjk14(), rOff, "关", T.muted, T.bg);
  } else {
    cl::ghostBox(c, rOn.x, rOn.y, rOn.w, rOn.h, T.line2);
    ui::drawTextCenteredInRect(c, ui::fontCjk14(), rOn, "开", T.muted, T.bg);
    c.fillRect(rOff.x, rOff.y, rOff.w, rOff.h, T.selBg);
    ui::drawTextCenteredInRect(c, ui::fontCjk14(), rOff, "关", T.selInk, T.selBg);
  }
}

void drawChoiceClaude(NovaCanvas& c, int16_t top, const NovaSettings& cfg, const RowDef& r,
                      int16_t ox, int16_t oy, const ui::themes::SettingsDrawCtx& ctx) {
  const cl::Palette& T = cl::T();
  const ChoiceSet& cs = kSets[r.set];
  const uint16_t cur = rowValue(cfg, r.id);
  for (uint8_t i = 0; i < cs.n; i++) {
    ui::Rect pr = ui::themes::setPillRectClaude(top, r.set, i);
    pr.x = (int16_t)(pr.x + ox);
    pr.y = (int16_t)(pr.y + oy);
    const bool on = (cs.values[i] == cur);
    if (on) {
      c.fillRect(pr.x, pr.y, pr.w, pr.h, T.accent);
      ui::drawTextCenteredInRect(c, ui::fontCjk14(), pr, cs.labels[i], T.onAccent, T.accent);
    } else {
      // 展开区底是 T.block（暖纸下是暖灰面板），描边与文字柔光混色也要跟着这块底算。
      cl::ghostBox(c, pr.x, pr.y, pr.w, pr.h, cTint(T.line2, 200));
      ui::drawTextCenteredInRect(c, ui::fontCjk14(), pr, cs.labels[i], T.ink, T.block);
    }
  }
}

void drawSliderClaude(NovaCanvas& c, int16_t top, const NovaSettings& cfg, const RowDef& r,
                      int16_t ox, int16_t oy, const ui::themes::SettingsDrawCtx& ctx) {
  const cl::Palette& T = cl::T();
  const bool bright = (r.id == R_BRIGHT);
  const uint16_t lo = bright ? 20 : 0;
  const uint16_t hi = 100;
  uint16_t v = rowValue(cfg, r.id);
  if (v < lo) v = lo;
  if (v > hi) v = hi;

  float dispV = (float)v;
  if (ctx.sliderAnimRow >= 0 && kRows[ctx.sliderAnimRow].id == r.id) {
    dispV = ctx.sliderShownVal;
    if (dispV < (float)lo) dispV = (float)lo;
    if (dispV > (float)hi) dispV = (float)hi;
  }
  const int16_t pct = (int16_t)lroundf((dispV - (float)lo) * 100.0f / (float)(hi - lo));

  const int16_t x0 = (int16_t)(cl::X0 + ox);
  const int16_t x1 = (int16_t)(cl::X1 + ox);
  const int16_t cy = (int16_t)(top + ui::themes::SET_ROW_H + ui::themes::SET_SLIDER_H / 2 + oy);
  const int16_t trackW = (int16_t)(x1 - x0);

  c.fillRect(x0, (int16_t)(cy - 1), trackW, 2, T.line2);
  const int16_t fillW = (int16_t)((int32_t)trackW * pct / 100);
  if (fillW > 0) c.fillRect(x0, (int16_t)(cy - 1), fillW, 2, T.accent);

  // 滑块：9×9 实心方块，四周留 1px 底色描边（方角语法，不做圆头）
  const int16_t kx = (int16_t)(x0 + fillW);
  c.fillRect((int16_t)(kx - 4), (int16_t)(cy - 4), 9, 9, T.block);
  c.fillRect((int16_t)(kx - 3), (int16_t)(cy - 3), 7, 7, T.ink);

  char pctBuf[8];
  snprintf(pctBuf, sizeof(pctBuf), "%u%%", (unsigned)v);
  cl::textRight(c, ui::fontAscii18(), x1, (int16_t)(cy - 14), pctBuf, T.ink, T.block);
}

void drawPlayClaude(NovaCanvas& c, int16_t cx, int16_t cy) {
  const cl::Palette& T = cl::T();
  ui::aaDrawCircle(c, cx, cy, 17, T.line2);
  const int16_t x0 = (int16_t)(cx - 3);
  c.fillTriangle(x0, (int16_t)(cy - 6), x0, (int16_t)(cy + 6), (int16_t)(x0 + 9), cy, T.accent);
}

void drawItemClaude(NovaCanvas& c, const NovaSettings& cfg, int16_t top, uint8_t idx,
                    int16_t ox, int16_t oy, const ui::themes::SettingsDrawCtx& ctx) {
  const cl::Palette& T = cl::T();
  const RowDef& r = kRows[idx];
  const bool confirm = ((int8_t)idx == ctx.confirmRow);
  const bool open = ((int8_t)idx == ctx.openRow);
  const int16_t t = (int16_t)(top + oy);
  const int16_t x0 = (int16_t)(cl::X0 + ox);
  const int16_t x1 = (int16_t)(cl::X1 + ox);

  uint16_t nameCol = T.ink;
  if (r.id == R_REPROV) nameCol = T.warn;
  if (r.id == R_RESET) nameCol = T.danger;
  if (confirm) {
    c.fillRect(x0, t, (int16_t)(cl::X1 - cl::X0), ui::themes::SET_ROW_H, cTint(T.danger, 26));
    nameCol = T.danger;
  }

  ui::themes::setDrawTextVC(c, ui::fontCjk16(), x0, t, ui::themes::SET_ROW_H, r.label, nameCol, T.bg);

  char val[24];
  switch (r.kind) {
    case RK_CHOICE:
      valueText(cfg, r.id, val, sizeof(val));
      cTextRightVC(c, ui::fontCjk14(), x1, t, ui::themes::SET_ROW_H, val,
                   (r.id == R_THEME) ? T.accentInk : T.dim, T.bg);
      break;
    case RK_SLIDER:
      if (!open) {
        valueText(cfg, r.id, val, sizeof(val));
        cTextRightVC(c, ui::fontAscii18(), x1, t, ui::themes::SET_ROW_H, val, T.ink, T.bg);
      }
      break;
    case RK_TOGGLE:
      drawToggleClaude(c, t, rowValue(cfg, r.id) != 0, ox, oy);
      break;
    case RK_ACT:
      if (r.id == R_TEST) {
        drawPlayClaude(c, (int16_t)(x1 - 18), (int16_t)(t + ui::themes::SET_ROW_H / 2));
      } else if (confirm) {
        const ui::Rect badge{ (int16_t)(x1 - 78), (int16_t)(t + (ui::themes::SET_ROW_H - C_TOG_H) / 2), 78, C_TOG_H };
        c.fillRect(badge.x, badge.y, badge.w, badge.h, T.danger);
        ui::drawTextCenteredInRect(c, ui::fontCjk14(), badge, "再点确认", T.bg, T.danger);
      } else {
        const char* lbl = (r.id == R_REPROV) ? "启动" : "重置";
        const ui::Rect act{ (int16_t)(x1 - 56), (int16_t)(t + (ui::themes::SET_ROW_H - 28) / 2), 56, 28 };
        cl::ghostBox(c, act.x, act.y, act.w, act.h, T.line2);
        ui::drawTextCenteredInRect(c, ui::fontCjk14(), act, lbl, T.ink, T.bg);
      }
      break;
    default:
      break;
  }

  const float frac = ctx.rowExpandFrac(idx);
  if (frac >= 0.55f && (r.kind == RK_SLIDER || r.kind == RK_CHOICE)) {
    const int16_t exH = (int16_t)(ctx.fullExtraH(idx) * frac);
    if (exH > 0) c.fillRect(x0, (int16_t)(t + ui::themes::SET_ROW_H), (int16_t)(cl::X1 - cl::X0), exH, T.block);
    if (r.kind == RK_SLIDER) drawSliderClaude(c, top, cfg, r, ox, oy, ctx);
    else drawChoiceClaude(c, top, cfg, r, ox, oy, ctx);
  }

  // 行底线：通栏发丝线（不是卡片内缩线）
  cl::hline(c, x0, (int16_t)(t + ctx.rowH(idx) - 1), (int16_t)(cl::X1 - cl::X0), T.line);
}

void drawScrollbarClaude(NovaCanvas& c, int16_t oy, const ui::themes::SettingsDrawCtx& ctx) {
  const cl::Palette& T = cl::T();
  const int16_t total = ctx.contentH();
  const int16_t listTop = ui::themes::SET_LIST_TOP_CLAUDE;
  const int16_t viewH   = ui::themes::SET_VIEW_H_CLAUDE;
  if (total <= viewH) return;
  const int16_t trackY = (int16_t)(listTop + ui::themes::SET_BAR_INSET + oy);
  const int16_t trackH = (int16_t)(viewH - 2 * ui::themes::SET_BAR_INSET);
  int16_t thumbH = (int16_t)((int32_t)trackH * viewH / total);
  if (thumbH < 28) thumbH = 28;
  const float m = ctx.maxScrollF();
  float clamped = ctx.scrollY;
  if (clamped < 0.0f) clamped = 0.0f;
  if (clamped > m) clamped = m;
  const int16_t thumbY = (m > 0.0f)
      ? (int16_t)(trackY + (int32_t)lroundf((float)(trackH - thumbH) * (clamped / m)))
      : trackY;
  const int16_t sx = (int16_t)(UI_W - 4 + *ctx.viewOx);   // 滚动条也要吃偏移
  c.fillRect(sx, trackY, 2, trackH, T.line);
  c.fillRect(sx, thumbY, 2, thumbH, T.accent);
}

void drawListClaude(NovaCanvas& c, const NovaState& st, const NovaSettings& cfg,
                    int16_t ox, int16_t oy, const ui::themes::SettingsDrawCtx& ctx) {
  const cl::Palette& T = cl::T();
  const int16_t listTop = ui::themes::SET_LIST_TOP_CLAUDE;
  const int16_t viewH   = ui::themes::SET_VIEW_H_CLAUDE;
  // 清屏带比列表上下各宽 2px：烧屏偏移 ±2 都不会在带边留旧像素。
  c.fillRect(0, (int16_t)(listTop + oy - 2), UI_W, (int16_t)(viewH + 4), T.bg);

  // 这里的 y 一律是「未偏移」坐标；偏移由各行绘制函数自己加（只加一次）。
  const int16_t scrollPx = (int16_t)lroundf(ctx.scrollY);
  int16_t y = (int16_t)(listTop - scrollPx);

  uint8_t i = 0;
  while (i < kRowCount) {
    if (kRows[i].kind != RK_GROUP) {
      y = (int16_t)(y + ctx.rowH(i));
      i++;
      continue;
    }

    const int16_t gh = ctx.rowH(i);
    const int16_t labelTop = (i == 0) ? y : (int16_t)(y + ui::themes::SET_GRP_GAP);
    if (gh > 0 && y + gh + oy > listTop - 2 && y + oy < UI_H) {
      drawGroupClaude(c, labelTop, kRows[i].label, i, ox, oy);
    }
    y = (int16_t)(y + gh);

    const uint8_t firstItem = (uint8_t)(i + 1);
    uint8_t endItem = firstItem;
    int16_t groupH = 0;
    while (endItem < kRowCount && kRows[endItem].kind != RK_GROUP) {
      groupH = (int16_t)(groupH + ctx.rowH(endItem));
      endItem++;
    }

    int16_t iy = y;
    for (uint8_t j = firstItem; j < endItem; j++) {
      const int16_t rh = ctx.rowH(j);
      if (rh > 0 && iy + rh + oy > listTop - 2 && iy + oy < UI_H) {
        drawItemClaude(c, cfg, iy, j, ox, oy, ctx);
      }
      iy = (int16_t)(iy + rh);
    }
    y = (int16_t)(y + groupH);
    i = endItem;
  }

  if (y + ui::themes::SET_TAIL_H + oy > listTop - 2 && y + oy < UI_H) {
    char tail[48];
    snprintf(tail, sizeof(tail), "v%s · Nova-%s", NOVA_FW_VER, st.net.deviceId);
    ui::drawTextCentered(c, ui::fontCjk14(), (int16_t)(UI_W / 2 + ox),
                         (int16_t)(y + 30 + oy), tail, T.muted, T.bg);
  }

  drawScrollbarClaude(c, oy, ctx);
}

void drawSettingsClaude(NovaCanvas& c, const NovaState& st, const NovaSettings& cfg, const ui::themes::SettingsDrawCtx& ctx) {
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  *ctx.viewOx = ox;
  *ctx.viewOy = oy;
  c.fillScreen(cl::T().bg);
  drawListClaude(c, st, cfg, ox, oy, ctx);
  drawHeaderClaude(c, st);
}

}  // namespace claude_draw

namespace {
void drawClaudeWrap(NovaCanvas& c, const NovaState& st, const NovaSettings& cfg,
                    const ui::themes::SettingsDrawCtx& ctx) {
  claude_draw::drawSettingsClaude(c, st, cfg, ctx);
}
}  // namespace

namespace ui::themes {
const SettingsOps& settingsOpsClaude() {
  static constexpr SettingsOps kOps = { drawClaudeWrap, drawClaudeWrap };
  return kOps;
}
}  // namespace ui::themes
