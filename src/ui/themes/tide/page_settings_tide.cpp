#include "ui/themes/settings_shared.h"
#include "ui/themes/theme_ops.h"
#include "ui/tide_palette.h"
#include <math.h>
#include <stdio.h>

namespace {
using namespace settings_menu;
}  // namespace

namespace tide_draw {

constexpr int16_t T_HDR_H       = 58;
constexpr int16_t T_GROUP_BLK_W = 34;
constexpr int16_t T_SLIDER_H    = 38;

inline int16_t ctxOx(const ui::themes::SettingsDrawCtx& ctx) {
  return ctx.viewOx ? *ctx.viewOx : 0;
}

uint16_t firstGroupIndexPos(uint8_t idx) {
  // 分组头左侧编号块：按 RK_GROUP 出现顺序数 01..06。
  uint8_t n = 0;
  for (uint8_t i = 0; i <= idx && i < kRowCount; i++) {
    if (kRows[i].kind == RK_GROUP) n++;
  }
  return (uint16_t)n;
}

void drawHeaderTide(NovaCanvas& c, int16_t ox, int16_t oy) {
  c.fillRect(0, 0, UI_W, (int16_t)(T_HDR_H + oy), ui::tide::BG_COBALT);

  // 返回箭头（纯白粗线，0px 圆角语法）
  c.drawLine((int16_t)(30 + ox), (int16_t)(22 + oy), (int16_t)(22 + ox), (int16_t)(30 + oy), ui::tide::WHITE);
  c.drawLine((int16_t)(22 + ox), (int16_t)(30 + oy), (int16_t)(30 + ox), (int16_t)(38 + oy), ui::tide::WHITE);
  c.drawLine((int16_t)(31 + ox), (int16_t)(22 + oy), (int16_t)(23 + ox), (int16_t)(30 + oy), ui::tide::WHITE);
  c.drawLine((int16_t)(23 + ox), (int16_t)(30 + oy), (int16_t)(31 + ox), (int16_t)(38 + oy), ui::tide::WHITE);

  ui::drawText(c, ui::fontCjk16(), (int16_t)(44 + ox), (int16_t)(37 + oy), "设置", ui::tide::WHITE, ui::tide::BG_COBALT);

  // 右侧纯白反色小章「潮汐」
  const char* badge = "潮汐";
  ui::TextMetrics bm = ui::measureText(c, ui::fontCjk14(), badge);
  const int16_t bw = (int16_t)(bm.w + 16);
  const int16_t bx = (int16_t)(UI_SAFE_R - bw + ox);
  c.fillRect(bx, (int16_t)(16 + oy), bw, 24, ui::tide::WHITE);
  ui::drawTextCenteredInRect(c, ui::fontCjk14(), { bx, (int16_t)(16 + oy), bw, 24 },
                             badge, ui::tide::BG_COBALT, ui::tide::WHITE);

  // 底 2px 纯白横线
  c.fillRect(0, (int16_t)(T_HDR_H - 2 + oy), UI_W, 2, ui::tide::WHITE);
}

void drawGroupHeaderTide(NovaCanvas& c, int16_t labelTop, const char* label, uint8_t idx,
                         int16_t ox) {
  if (labelTop + ui::themes::SET_GRP_H < ui::themes::SET_LIST_TOP || labelTop > UI_H) return;

  // 左侧 SURF_DEEP 编号块
  char num[8];
  snprintf(num, sizeof(num), "%02u", (unsigned)firstGroupIndexPos(idx));
  const int16_t blkX = (int16_t)(ui::themes::SET_CARD_X + ox);
  const int16_t blkY = (int16_t)(labelTop + 4);
  const int16_t blkH = 26;
  c.fillRect(blkX, blkY, T_GROUP_BLK_W, blkH, ui::tide::SURF_DEEP);
  ui::drawTextCenteredInRect(c, ui::fontAscii14(), { blkX, blkY, T_GROUP_BLK_W, blkH },
                             num, ui::tide::WHITE, ui::tide::SURF_DEEP);

  ui::themes::setDrawTextVC(c, ui::fontCjk14(), (int16_t)(blkX + T_GROUP_BLK_W + 10), labelTop, ui::themes::SET_GRP_H,
             label, ui::tide::WHITE_DIM, ui::tide::BG_COBALT);
}

// 未选：1.5px 白框半透；选中：纯白实心反色（钴蓝字）。
void drawChoiceRowTide(NovaCanvas& c, int16_t top, const NovaSettings& cfg, const RowDef& r, const ui::themes::SettingsDrawCtx& ctx) {
  const int16_t ox = ctxOx(ctx);
  const ChoiceSet& cs = kSets[r.set];
  const uint16_t cur = rowValue(cfg, r.id);
  const uint16_t frameCol = ui::blend565(ui::tide::BG_COBALT, ui::tide::WHITE, 150);
  for (uint8_t i = 0; i < cs.n; i++) {
    ui::Rect pr = ui::themes::setChoicePillRect(top, r.set, i);
    pr.x = (int16_t)(pr.x + ox);
    const bool on = (cs.values[i] == cur);
    if (on) {
      c.fillRect(pr.x, pr.y, pr.w, pr.h, ui::tide::WHITE);
      ui::drawTextCenteredInRect(c, ui::fontCjk14(), pr, cs.labels[i],
                                 ui::tide::BG_COBALT, ui::tide::WHITE);
    } else {
      c.drawRect(pr.x, pr.y, pr.w, pr.h, frameCol);
      c.drawRect(pr.x + 1, pr.y + 1, pr.w - 2, pr.h - 2, frameCol);
      ui::drawTextCenteredInRect(c, ui::fontCjk14(), pr, cs.labels[i],
                                 ui::tide::WHITE, ui::tide::BG_COBALT);
    }
  }
}

// 38px 实心液位滑块：宽度拉齐左右安全边距（与设计稿一致，不再缩成小短条）。
void drawSliderRowTide(NovaCanvas& c, int16_t top, const NovaSettings& cfg, const RowDef& r, const ui::themes::SettingsDrawCtx& ctx) {
  const int16_t ox = ctxOx(ctx);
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
  const uint8_t pct = (uint8_t)lroundf((dispV - (float)lo) * 100.0f / (float)(hi - lo));

  const int16_t x0 = (int16_t)(UI_SAFE_L + 2 + ox);
  const int16_t x1 = (int16_t)(UI_SAFE_R - 4 + ox);
  const int16_t barY = (int16_t)(top + ui::themes::SET_ROW_H + (ui::themes::SET_SLIDER_H + ui::themes::SET_SLIDER_BOT_PAD - T_SLIDER_H) / 2);

  ui::tide::drawSliderBar(c, x0, barY, (int16_t)(x1 - x0), T_SLIDER_H, pct,
                          ui::tide::SURF_OPEN, bright ? "20%" : "0%", "100%");

  // 浓度读数贴在条上方右端（纯白大号 DIN 数字，呼应潮汐层次）。
  char pctBuf[8];
  snprintf(pctBuf, sizeof(pctBuf), "%u%%", (unsigned)v);
  ui::themes::setDrawTextVCRight(c, ui::fontAscii18(), (int16_t)(ui::themes::SET_RIGHT_X + ox), top, ui::themes::SET_ROW_H, pctBuf,
                  ui::tide::WHITE, ui::tide::SURF_OPEN);
}

// 锐利双格开关：左「开」右「关」，选中格纯白实心反色，未选格白框。
void drawToggleTide(NovaCanvas& c, int16_t top, bool on, int16_t ox) {
  constexpr int16_t cellW = 40;
  constexpr int16_t cellH = 26;
  const int16_t y = (int16_t)(top + (ui::themes::SET_ROW_H - cellH) / 2);
  const int16_t x1 = (int16_t)(ui::themes::SET_RIGHT_X - cellW + ox);
  const int16_t x0 = (int16_t)(x1 - cellW);
  const uint16_t frameCol = ui::blend565(ui::tide::BG_COBALT, ui::tide::WHITE, 150);

  // 开
  if (on) {
    c.fillRect(x0, y, cellW, cellH, ui::tide::WHITE);
    ui::drawTextCenteredInRect(c, ui::fontCjk14(), { x0, y, cellW, cellH },
                               "开", ui::tide::BG_COBALT, ui::tide::WHITE);
  } else {
    c.drawRect(x0, y, cellW, cellH, frameCol);
    ui::drawTextCenteredInRect(c, ui::fontCjk14(), { x0, y, cellW, cellH },
                               "开", ui::tide::WHITE_DIM, ui::tide::BG_COBALT);
  }
  // 关
  if (!on) {
    c.fillRect(x1, y, cellW, cellH, ui::tide::WHITE);
    ui::drawTextCenteredInRect(c, ui::fontCjk14(), { x1, y, cellW, cellH },
                               "关", ui::tide::BG_COBALT, ui::tide::WHITE);
  } else {
    c.drawRect(x1, y, cellW, cellH, frameCol);
    ui::drawTextCenteredInRect(c, ui::fontCjk14(), { x1, y, cellW, cellH },
                               "关", ui::tide::WHITE_DIM, ui::tide::BG_COBALT);
  }
}

void drawItemRowTide(NovaCanvas& c, int16_t top, const NovaSettings& cfg,
                     uint8_t idx, bool lastInGroup, const ui::themes::SettingsDrawCtx& ctx) {
  const int16_t ox = ctxOx(ctx);
  const RowDef& r = kRows[idx];
  const bool confirm = ((int8_t)idx == ctx.confirmRow);
  const bool open = ((int8_t)idx == ctx.openRow);

  uint16_t rowBg = open ? ui::tide::SURF_OPEN : ui::tide::BG_COBALT;
  uint16_t nameCol = ui::tide::WHITE;
  if (r.id == R_REPROV) nameCol = ui::tide::WHITE;
  if (r.id == R_RESET)  nameCol = ui::tide::WHITE;

  if (confirm) {
    rowBg = ui::tide::BG_CRIMSON;
    nameCol = ui::tide::WHITE;
    c.fillRect(0, top, UI_W, ui::themes::SET_ROW_H, rowBg);
  } else {
    c.fillRect(0, top, UI_W, ui::themes::SET_ROW_H, rowBg);
  }

  ui::themes::setDrawTextVC(c, ui::fontCjk16(), (int16_t)(UI_SAFE_L + 2 + ox), top, ui::themes::SET_ROW_H, r.label, nameCol, rowBg);

  char val[24];
  switch (r.kind) {
    case RK_CHOICE:
    case RK_SLIDER: {
      if (r.kind == RK_CHOICE) {
        valueText(cfg, r.id, val, sizeof(val));
        if (r.id == R_THEME) {
          // 「界面风格」右侧值做成纯白实心反色小章，与小样一致。
          ui::TextMetrics vm = ui::measureText(c, ui::fontCjk14(), val);
          const int16_t pw = (int16_t)(vm.w + 18);
          const int16_t ph = 26;
          const int16_t px = (int16_t)(ui::themes::SET_RIGHT_X - pw + ox);
          const int16_t py = (int16_t)(top + (ui::themes::SET_ROW_H - ph) / 2);
          c.fillRect(px, py, pw, ph, ui::tide::WHITE);
          ui::drawTextCenteredInRect(c, ui::fontCjk14(), { px, py, pw, ph },
                                     val, ui::tide::BG_COBALT, ui::tide::WHITE);
        } else {
          ui::themes::setDrawTextVCRight(c, ui::fontCjk16(), (int16_t)(ui::themes::SET_RIGHT_X + ox), top, ui::themes::SET_ROW_H, val,
                          confirm ? ui::tide::WHITE : ui::tide::WHITE_DIM, rowBg);
        }
      } else if (!open) {
        valueText(cfg, r.id, val, sizeof(val));
        ui::themes::setDrawTextVCRight(c, ui::fontAscii18(), (int16_t)(ui::themes::SET_RIGHT_X + ox), top, ui::themes::SET_ROW_H, val,
                        ui::tide::WHITE_DIM, rowBg);
      }
      break;
    }
    case RK_TOGGLE:
      drawToggleTide(c, top, rowValue(cfg, r.id) != 0, ox);
      break;
    case RK_ACT:
      if (r.id == R_TEST) {
        ui::themes::setDrawPlayButton(c, (int16_t)(ui::themes::SET_RIGHT_X - 18 + ox), (int16_t)(top + ui::themes::SET_ROW_H / 2), true);
      } else if (confirm) {
        const ui::Rect badgeR{ (int16_t)(ui::themes::SET_RIGHT_X - 74 + ox), (int16_t)(top + (ui::themes::SET_ROW_H - 26) / 2), 74, 26 };
        c.fillRect(badgeR.x, badgeR.y, badgeR.w, badgeR.h, ui::tide::WHITE);
        ui::drawTextCenteredInRect(c, ui::fontCjk14(), badgeR, "再点确认",
                                   ui::tide::BG_CRIMSON, ui::tide::WHITE);
      } else {
        const char* actLbl = (r.id == R_REPROV) ? "启动" : "重置";
        const ui::Rect actR{ (int16_t)(ui::themes::SET_RIGHT_X - 56 + ox), (int16_t)(top + (ui::themes::SET_ROW_H - 28) / 2), 56, 28 };
        c.drawRect(actR.x, actR.y, actR.w, actR.h, ui::tide::WHITE_DIM);
        ui::drawTextCenteredInRect(c, ui::fontCjk14(), actR, actLbl, ui::tide::WHITE, rowBg);
      }
      break;
    default:
      break;
  }

  const float frac = ctx.rowExpandFrac(idx);
  if (frac >= 0.55f && (r.kind == RK_SLIDER || r.kind == RK_CHOICE)) {
    // 展开区底色采用通透深蓝 SURF_OPEN，不再乌黑。
    const int16_t exH = (int16_t)(ctx.fullExtraH(idx) * frac);
    if (exH > 0) c.fillRect(0, (int16_t)(top + ui::themes::SET_ROW_H), UI_W, exH, ui::tide::SURF_OPEN);
    const uint8_t alpha = (uint8_t)lroundf(frac * 255.0f);
    if (frac >= 1.0f) {
      if (r.kind == RK_SLIDER) drawSliderRowTide(c, top, cfg, r, ctx);
      else drawChoiceRowTide(c, top, cfg, r, ctx);
    } else if (alpha > 40) {
      if (r.kind == RK_SLIDER) drawSliderRowTide(c, top, cfg, r, ctx);
      else drawChoiceRowTide(c, top, cfg, r, ctx);
    }
  }

  // 通栏 1px 柔和分割线（严格对齐设计稿，贯穿屏宽至滚动条前）
  c.fillRect(0, (int16_t)(top + ctx.rowH(idx) - 1), UI_W - 8, 1, ui::tide::WHITE_LINE);
}

void drawScrollbarTide(NovaCanvas& c, const ui::themes::SettingsDrawCtx& ctx) {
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
  c.fillRect(sx, trackY, ui::themes::SET_BAR_W, trackH,
             ui::blend565(ui::tide::BG_COBALT, ui::tide::WHITE, 50));
  c.fillRect(sx, thumbY, ui::themes::SET_BAR_W, thumbH, ui::tide::WHITE);
}

void drawListTide(NovaCanvas& c, const NovaState& st, const NovaSettings& cfg, const ui::themes::SettingsDrawCtx& ctx) {
  const int16_t ox = ctxOx(ctx);
  const int16_t oy = ctx.viewOy ? *ctx.viewOy : 0;
  const int16_t listTop = (int16_t)(ui::themes::SET_LIST_TOP + oy);
  c.fillRect(0, listTop, UI_W, ui::themes::SET_VIEW_H, ui::tide::BG_COBALT);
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
      drawGroupHeaderTide(c, labelTop, kRows[i].label, i, ox);
    }
    y = (int16_t)(y + gh);

    const uint8_t firstItem = (uint8_t)(i + 1);
    uint8_t endItem = firstItem;
    while (endItem < kRowCount && kRows[endItem].kind != RK_GROUP) endItem++;

    int16_t iy = y;
    for (uint8_t j = firstItem; j < endItem; j++) {
      const int16_t rh = ctx.rowH(j);
      if (rh > 0 && iy + rh > listTop - 1 && iy < UI_H) {
        drawItemRowTide(c, iy, cfg, j, j + 1 == endItem, ctx);
      }
      iy = (int16_t)(iy + rh);
    }
    y = iy;
    i = endItem;
  }

  if (y + ui::themes::SET_TAIL_H > listTop && y < UI_H) {
    char tail[48];
    snprintf(tail, sizeof(tail), "v%s · Nova-%s", NOVA_FW_VER, st.net.deviceId);
    ui::drawTextCentered(c, ui::fontCjk14(), (int16_t)(UI_W / 2 + ox), (int16_t)(y + 30), tail,
                         ui::tide::WHITE_DIM, ui::tide::BG_COBALT);
  }

  drawScrollbarTide(c, ctx);
}

}  // namespace tide_draw

// ── 值班簿（CLAUDE）设置页：账本式行 + 发丝线 ──────────────────────────
// 这页没有设计稿（pages.html 只覆盖四页仪表），配色按值班簿的语法翻：
// 不画圆角卡片，行与行之间只留 1px 发丝线；选项是方角幽灵框，选中才实心。
// 几何沿用共享的 rowH/rowTop/scroll（ui::themes::SET_LIST_TOP 不动），滚动/展开/命中逻辑一行没改。

namespace {
void drawListTideWrap(NovaCanvas& c, const NovaState& st, const NovaSettings& cfg,
                      const ui::themes::SettingsDrawCtx& ctx) {
  tide_draw::drawListTide(c, st, cfg, ctx);
  const int16_t ox = ctx.viewOx ? *ctx.viewOx : 0;
  const int16_t oy = ctx.viewOy ? *ctx.viewOy : 0;
  tide_draw::drawHeaderTide(c, ox, oy);
}

void drawTideWrap(NovaCanvas& c, const NovaState& st, const NovaSettings& cfg,
                  const ui::themes::SettingsDrawCtx& ctx) {
  // 绘制叠 ox/oy，命中路径减 s_viewOx/Oy（§6.2-4）。
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  if (ctx.viewOx) *ctx.viewOx = ox;
  if (ctx.viewOy) *ctx.viewOy = oy;
  c.fillScreen(ui::tide::BG_COBALT);
  drawListTideWrap(c, st, cfg, ctx);
}
}  // namespace

namespace ui::themes {
const SettingsOps& settingsOpsTide() {
  static constexpr SettingsOps kOps = { drawTideWrap, drawListTideWrap };
  return kOps;
}
}  // namespace ui::themes
