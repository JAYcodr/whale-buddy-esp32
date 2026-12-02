#include "ui/themes/settings_shared.h"
#include "ui/themes/theme_ops.h"
#include <math.h>
#include <stdio.h>

namespace {
using namespace settings_menu;

constexpr uint16_t COL_HDR_LINE   = rgb565(18, 26, 40);
constexpr uint16_t COL_ROW_LINE   = rgb565(22, 34, 54);
constexpr uint16_t COL_CONFIRM_BG = rgb565(46, 18, 28);
constexpr uint16_t COL_BAR_TRACK  = rgb565(12, 19, 28);
constexpr uint16_t COL_BAR_THUMB  = rgb565(56, 80, 114);

inline int16_t ctxOx(const ui::themes::SettingsDrawCtx& ctx) {
  return ctx.viewOx ? *ctx.viewOx : 0;
}

void drawHeader(NovaCanvas& c, int16_t ox, int16_t oy) {
  c.fillRect(0, 0, UI_W, (int16_t)(ui::themes::SET_HDR_H + oy), ui::COL_BG);
  c.drawLine((int16_t)(31 + ox), (int16_t)(22 + oy), (int16_t)(23 + ox), (int16_t)(30 + oy), ui::COL_ACCENT);
  c.drawLine((int16_t)(23 + ox), (int16_t)(30 + oy), (int16_t)(31 + ox), (int16_t)(38 + oy), ui::COL_ACCENT);
  c.drawLine((int16_t)(32 + ox), (int16_t)(22 + oy), (int16_t)(24 + ox), (int16_t)(30 + oy), ui::COL_ACCENT);
  c.drawLine((int16_t)(24 + ox), (int16_t)(30 + oy), (int16_t)(32 + ox), (int16_t)(38 + oy), ui::COL_ACCENT);
  ui::drawText(c, ui::fontCjk16(), (int16_t)(44 + ox), (int16_t)(37 + oy), "设置", ui::COL_TEXT, ui::COL_BG);
  c.drawFastHLine(0, (int16_t)(ui::themes::SET_HDR_H + oy), UI_W, COL_HDR_LINE);
}

void drawChoiceRow(NovaCanvas& c, int16_t top, const NovaSettings& cfg,
                   const RowDef& r, uint8_t alpha, const ui::themes::SettingsDrawCtx& ctx) {
  const int16_t ox = ctxOx(ctx);
  const ChoiceSet& cs = kSets[r.set];
  const uint16_t cur = rowValue(cfg, r.id);
  for (uint8_t i = 0; i < cs.n; i++) {
    ui::Rect pr = ui::themes::setChoicePillRect(top, r.set, i);
    pr.x = (int16_t)(pr.x + ox);
    const bool on = (cs.values[i] == cur);
    const uint16_t targetBg = on ? ui::COL_ACCENT : ui::COL_CARD_HI;
    const uint16_t targetBd = on ? ui::COL_ACCENT : ui::COL_BORDER;
    const uint16_t targetFg = on ? ui::COL_BG : ui::COL_TEXT;
    const uint16_t bg = ui::blend565(ui::COL_CARD, targetBg, alpha);
    const uint16_t bd = ui::blend565(ui::COL_CARD, targetBd, alpha);
    const uint16_t fg = ui::blend565(ui::COL_CARD, targetFg, alpha);
    ui::aaFillRoundRect(c, pr.x, pr.y, pr.w, pr.h, 11, bg, bd);
    ui::drawTextCenteredInRect(c, ui::fontCjk14(), pr, cs.labels[i], fg, bg);
  }
}

void drawSliderRow(NovaCanvas& c, int16_t top, const NovaSettings& cfg,
                   const RowDef& r, uint8_t alpha, const ui::themes::SettingsDrawCtx& ctx) {
  const int16_t ox = ctxOx(ctx);
  const bool bright = (r.id == R_BRIGHT);
  const uint16_t lo = bright ? 20 : 0;
  const uint16_t hi = 100;
  uint16_t v = rowValue(cfg, r.id);
  if (v < lo) v = lo;
  if (v > hi) v = hi;

  const int16_t x0 = (int16_t)((ui::isTideTheme() ? (int16_t)(UI_SAFE_L + 2)
                                                  : (int16_t)(ui::themes::SET_TEXT_X + ui::themes::SET_SLIDER_INSET)) + ox);
  const int16_t x1 = (int16_t)((ui::isTideTheme() ? (int16_t)(UI_SAFE_R - 4)
                                                  : (int16_t)(ui::themes::SET_RIGHT_X - ui::themes::SET_SLIDER_INSET)) + ox);
  const int16_t cy = (int16_t)(top + ui::themes::SET_ROW_H + ui::themes::SET_SLIDER_H / 2);
  const int16_t trackH = 8;

  const uint16_t trackCol  = ui::blend565(ui::COL_CARD, ui::COL_TRACK, alpha);
  const uint16_t accentCol = ui::blend565(ui::COL_CARD, ui::COL_ACCENT, alpha);
  const uint16_t ringCol   = ui::blend565(ui::COL_CARD, rgb565(30, 56, 86), alpha);
  const uint16_t knobCol   = ui::blend565(ui::COL_CARD, ui::COL_TEXT, alpha);

  ui::aaFillRoundRect(c, x0, (int16_t)(cy - trackH / 2), (int16_t)(x1 - x0), trackH,
                      trackH / 2, trackCol, trackCol);
  const int16_t span = (int16_t)(x1 - x0);
  float dispV = (float)v;
  if (ctx.sliderAnimRow >= 0 && kRows[ctx.sliderAnimRow].id == r.id) {
    dispV = ctx.sliderShownVal;
    if (dispV < (float)lo) dispV = (float)lo;
    if (dispV > (float)hi) dispV = (float)hi;
  }
  const int16_t knobX =
      (int16_t)lroundf((float)x0 + (float)span * (dispV - (float)lo) / (float)(hi - lo));
  if (knobX > x0) {
    int16_t fw = (int16_t)(knobX - x0);
    if (fw < trackH) fw = trackH;
    ui::aaFillRoundRect(c, x0, (int16_t)(cy - trackH / 2), fw, trackH,
                        trackH / 2, accentCol, accentCol);
  }
  const float scale = (ctx.knobRow >= 0 && kRows[ctx.knobRow].id == r.id) ? ctx.knobScale : 1.0f;
  const int16_t ringR = (int16_t)lroundf(15.0f * scale);
  const int16_t knobR = (int16_t)lroundf(12.0f * scale);
  const int16_t dotR  = (int16_t)lroundf(4.0f * scale);
  ui::aaDrawCircle(c, knobX, cy, ringR, ringCol);
  ui::aaFillCircle(c, knobX, cy, knobR, knobCol);
  ui::aaFillCircle(c, knobX, cy, dotR, accentCol);
}

void drawExpandedClipped(NovaCanvas& c, int16_t top, const NovaSettings& cfg,
                         uint8_t idx, bool lastInGroup, float frac, const ui::themes::SettingsDrawCtx& ctx) {
  const int16_t ox = ctxOx(ctx);
  const RowDef& r = kRows[idx];
  const float fade = ease::clamp01((frac - 0.55f) / 0.45f);
  const uint8_t alpha = (uint8_t)lroundf(fade * 255.0f);
  const int16_t yOff = (int16_t)lroundf((1.0f - fade) * 6.0f);
  const int16_t drawTop = (int16_t)(top + yOff);

  if (frac >= 1.0f) {
    if (r.kind == RK_SLIDER) drawSliderRow(c, drawTop, cfg, r, 255, ctx);
    else if (r.kind == RK_CHOICE) drawChoiceRow(c, drawTop, cfg, r, 255, ctx);
    return;
  }

  // 展开过程从 frac>=0.55 开始淡入上移；保存行底边下方区域并在绘制后恢复，避免无裁剪画布下越界。
  uint16_t* fb = c.getFramebuffer();
  const int16_t clipY = (int16_t)(top + ctx.rowH(idx) - (lastInGroup ? 2 : 1));
  const int16_t maxDrawY = (int16_t)(drawTop + ui::themes::SET_ROW_H + ctx.fullExtraH(idx) + 8);
  int16_t y0 = clipY < 0 ? 0 : clipY;
  int16_t y1 = maxDrawY > UI_H ? UI_H : maxDrawY;
  static uint16_t* s_clipBuf = nullptr;
  static size_t s_clipCap = 0;
  const int16_t cardX = (int16_t)(ui::themes::SET_CARD_X + ox);
  int16_t saveRows = (fb && y1 > y0) ? (int16_t)(y1 - y0) : 0;
  if (saveRows > 0) {
    const size_t needPx = (size_t)saveRows * ui::themes::SET_CARD_W;
    if (needPx > s_clipCap) {
      free(s_clipBuf);
#ifndef NOVA_HOST_SIM
      s_clipBuf = (uint16_t*)heap_caps_malloc(needPx * sizeof(uint16_t),
                                              MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
      if (!s_clipBuf) s_clipBuf = (uint16_t*)malloc(needPx * sizeof(uint16_t));
#else
      s_clipBuf = (uint16_t*)malloc(needPx * sizeof(uint16_t));
#endif
      s_clipCap = s_clipBuf ? needPx : 0;
    }
    if (s_clipBuf) {
      for (int16_t row = 0; row < saveRows; row++) {
        memcpy(s_clipBuf + (size_t)row * ui::themes::SET_CARD_W,
               fb + (size_t)(y0 + row) * UI_W + cardX,
               (size_t)ui::themes::SET_CARD_W * sizeof(uint16_t));
      }
    } else {
      saveRows = 0;
    }
  }

  if (r.kind == RK_SLIDER) drawSliderRow(c, drawTop, cfg, r, alpha, ctx);
  else if (r.kind == RK_CHOICE) drawChoiceRow(c, drawTop, cfg, r, alpha, ctx);

  if (saveRows > 0 && s_clipBuf) {
    for (int16_t row = 0; row < saveRows; row++) {
      memcpy(fb + (size_t)(y0 + row) * UI_W + cardX,
             s_clipBuf + (size_t)row * ui::themes::SET_CARD_W,
             (size_t)ui::themes::SET_CARD_W * sizeof(uint16_t));
    }
  }
}

void drawItemRow(NovaCanvas& c, int16_t top, const NovaSettings& cfg, uint8_t idx, bool lastInGroup, const ui::themes::SettingsDrawCtx& ctx) {
  const int16_t ox = ctxOx(ctx);
  const RowDef& r = kRows[idx];
  const bool confirm = ((int8_t)idx == ctx.confirmRow);
  uint16_t rowBg = ui::COL_CARD;
  uint16_t nameCol = ui::COL_TEXT;
  if (r.id == R_REPROV) nameCol = ui::COL_AMBER;
  if (r.id == R_RESET)  nameCol = ui::COL_DIM;
  if (confirm) {
    rowBg = COL_CONFIRM_BG;
    nameCol = ui::COL_RED;
    ui::aaFillRoundRect(c, (int16_t)(ui::themes::SET_CARD_X + 4 + ox), (int16_t)(top + 4),
                        (int16_t)(ui::themes::SET_CARD_W - 8), (int16_t)(ui::themes::SET_ROW_H - 8), 12,
                        COL_CONFIRM_BG, ui::COL_RED);
  }

  ui::themes::setDrawTextVC(c, ui::fontCjk16(), (int16_t)(ui::themes::SET_TEXT_X + ox), top, ui::themes::SET_ROW_H, r.label, nameCol, rowBg);

  char val[24];
  switch (r.kind) {
    case RK_CHOICE:
    case RK_SLIDER:
      valueText(cfg, r.id, val, sizeof(val));
      ui::themes::setDrawTextVCRight(c, ui::fontCjk16(), (int16_t)(ui::themes::SET_RIGHT_X + ox), top, ui::themes::SET_ROW_H, val, ui::COL_ACCENT, rowBg);
      break;
    case RK_TOGGLE: {
      const int16_t sy = (int16_t)(top + (ui::themes::SET_ROW_H - ui::themes::SET_SW_H) / 2);
      const float toggleT = ctx.toggleAnimActive[idx] ? ctx.toggleT[idx] : 1.0f;
      ui::drawSwitch(c, ui::Rect{ (int16_t)(ui::themes::SET_RIGHT_X - ui::themes::SET_SW_W + ox), sy, ui::themes::SET_SW_W, ui::themes::SET_SW_H },
                     rowValue(cfg, r.id) != 0, ui::COL_ACCENT, toggleT);
      break;
    }
    case RK_ACT:
      if (r.id == R_TEST) {
        ui::themes::setDrawPlayButton(c, (int16_t)(ui::themes::SET_RIGHT_X - 18 + ox), (int16_t)(top + ui::themes::SET_ROW_H / 2), false);
      } else if (confirm) {
        ui::themes::setDrawTextVCRight(c, ui::fontCjk14(), (int16_t)(ui::themes::SET_RIGHT_X - 6 + ox), top, ui::themes::SET_ROW_H,
                        "再点一次", ui::COL_RED, rowBg);
      } else {
        ui::themes::setDrawChevronRight(c, (int16_t)(ui::themes::SET_RIGHT_X + ox), (int16_t)(top + ui::themes::SET_ROW_H / 2), ui::COL_MUTED);
      }
      break;
    default:
      break;
  }

  const float frac = ctx.rowExpandFrac(idx);
  if (frac >= 0.55f && (r.kind == RK_SLIDER || r.kind == RK_CHOICE)) {
    drawExpandedClipped(c, top, cfg, idx, lastInGroup, frac, ctx);
  }

  if (!lastInGroup) {
    c.drawFastHLine((int16_t)(ui::themes::SET_TEXT_X + ox), (int16_t)(top + ctx.rowH(idx) - 1), ui::themes::SET_INNER_W, COL_ROW_LINE);
  }
}

void drawScrollbar(NovaCanvas& c, const ui::themes::SettingsDrawCtx& ctx) {
  const int16_t ox = ctxOx(ctx);
  const int16_t oy = ctx.viewOy ? *ctx.viewOy : 0;
  const int16_t total = ctx.contentH();
  if (total <= ui::themes::SET_VIEW_H) return;
  const int16_t trackY = (int16_t)(ui::themes::SET_LIST_TOP + ui::themes::SET_BAR_INSET + oy);
  const int16_t trackH = (int16_t)(ui::themes::SET_VIEW_H - 2 * ui::themes::SET_BAR_INSET);
  int16_t thumbH = (int16_t)((int32_t)trackH * ui::themes::SET_VIEW_H / total);
  if (thumbH < 28) thumbH = 28;
  const float m = ctx.maxScrollF();
  float clamped = ctx.scrollY;
  if (clamped < 0.0f) clamped = 0.0f;
  if (clamped > m) clamped = m;
  const int16_t thumbY = (m > 0.0f)
      ? (int16_t)(trackY + (int32_t)lroundf((float)(trackH - thumbH) * (clamped / m)))
      : trackY;
  const int16_t sx = (int16_t)(UI_W - 5 + ox);
  c.fillRect(sx, trackY, ui::themes::SET_BAR_W, trackH, COL_BAR_TRACK);
  c.fillRect(sx, thumbY, ui::themes::SET_BAR_W, thumbH, COL_BAR_THUMB);
}

void drawList(NovaCanvas& c, const NovaState& st, const NovaSettings& cfg, const ui::themes::SettingsDrawCtx& ctx) {
  const int16_t ox = ctxOx(ctx);
  const int16_t oy = ctx.viewOy ? *ctx.viewOy : 0;
  const int16_t listTop = (int16_t)(ui::themes::SET_LIST_TOP + oy);
  c.fillRect(0, listTop, UI_W, ui::themes::SET_VIEW_H, ui::COL_BG);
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
    if (y + gh > listTop - 1 && y < UI_H) {
      ui::themes::setDrawTextVC(c, ui::fontCjk14(), (int16_t)(ui::themes::SET_CARD_X + 8 + ox), labelTop, ui::themes::SET_GRP_H,
                 kRows[i].label, ui::COL_MUTED, ui::COL_BG);
    }
    y = (int16_t)(y + gh);

    const uint8_t firstItem = (uint8_t)(i + 1);
    uint8_t endItem = firstItem;
    int16_t cardH = 0;
    while (endItem < kRowCount && kRows[endItem].kind != RK_GROUP) {
      cardH = (int16_t)(cardH + ctx.rowH(endItem));
      endItem++;
    }

    if (cardH > 0 && y + cardH > listTop - 1 && y < UI_H) {
      ui::drawCard(c, (int16_t)(ui::themes::SET_CARD_X + ox), y, ui::themes::SET_CARD_W, cardH, ui::COL_CARD, ui::COL_BORDER, ui::themes::SET_CARD_R);
      int8_t lastVis = -1;
      for (uint8_t j = firstItem; j < endItem; j++) {
        if (ctx.rowH(j) > 0) lastVis = (int8_t)j;
      }
      int16_t iy = y;
      for (uint8_t j = firstItem; j < endItem; j++) {
        const int16_t rh = ctx.rowH(j);
        if (rh > 0 && iy + rh > listTop - 1 && iy < UI_H) {
          drawItemRow(c, iy, cfg, j, (int8_t)j == lastVis, ctx);
        }
        iy = (int16_t)(iy + rh);
      }
    }
    y = (int16_t)(y + cardH);
    i = endItem;
  }

  // 尾巴：固件版本 + 设备号，滚到底才看得到
  if (y + ui::themes::SET_TAIL_H > listTop && y < UI_H) {
    char tail[48];
    snprintf(tail, sizeof(tail), "v%s · Nova-%s", NOVA_FW_VER, st.net.deviceId);
    ui::drawTextCentered(c, ui::fontCjk14(), (int16_t)(UI_W / 2 + ox), (int16_t)(y + 30), tail,
                         ui::COL_MUTED, ui::COL_BG);
  }
  drawScrollbar(c, ctx);
}


void drawListOcean(NovaCanvas& c, const NovaState& st, const NovaSettings& cfg,
                   const ui::themes::SettingsDrawCtx& ctx) {
  drawList(c, st, cfg, ctx);
  const int16_t ox = ctxOx(ctx);
  const int16_t oy = ctx.viewOy ? *ctx.viewOy : 0;
  drawHeader(c, ox, oy);
}

void drawOcean(NovaCanvas& c, const NovaState& st, const NovaSettings& cfg,
               const ui::themes::SettingsDrawCtx& ctx) {
  // 绘制叠 ox/oy，命中路径减 s_viewOx/Oy（§6.2-4）。
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  if (ctx.viewOx) *ctx.viewOx = ox;
  if (ctx.viewOy) *ctx.viewOy = oy;
  c.fillScreen(ui::COL_BG);
  drawListOcean(c, st, cfg, ctx);
}

}  // namespace

namespace ui::themes {
const SettingsOps& settingsOpsOcean() {
  static constexpr SettingsOps kOps = { drawOcean, drawListOcean };
  return kOps;
}
}  // namespace ui::themes
