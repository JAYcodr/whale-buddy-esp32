#pragma once

#include <math.h>
#include <stdint.h>

#include "model/settings_menu.h"
#include "ui/canvas.h"
#include "ui/claude_layout.h"
#include "ui/theme.h"

namespace ui::themes {

constexpr int16_t SET_HDR_H          = 60;
constexpr int16_t SET_HDR_H_CLAUDE   = 86;   // 值班簿：46px topBar + 40px 返回标题栏
constexpr int16_t SET_LIST_TOP       = SET_HDR_H + 1;
constexpr int16_t SET_LIST_TOP_CLAUDE = SET_HDR_H_CLAUDE + 1;
constexpr int16_t SET_VIEW_H         = UI_H - SET_LIST_TOP;
constexpr int16_t SET_VIEW_H_CLAUDE  = UI_H - SET_LIST_TOP_CLAUDE;
constexpr int16_t SET_BACK_TAP_W     = 120;
constexpr int16_t SET_BACK_TAP_W_CLAUDE = 140;

inline int16_t setHdrH()     { return ui::isClaudeTheme() ? SET_HDR_H_CLAUDE : SET_HDR_H; }
inline int16_t setListTop()  { return (int16_t)(setHdrH() + 1); }
inline int16_t setViewH()    { return (int16_t)(UI_H - setListTop()); }
inline int16_t setBackTapW() { return ui::isClaudeTheme() ? SET_BACK_TAP_W_CLAUDE : SET_BACK_TAP_W; }

constexpr int16_t SET_CARD_X         = 16;
constexpr int16_t SET_CARD_W         = UI_W - 2 * SET_CARD_X;
constexpr int16_t SET_CARD_R         = 16;
constexpr int16_t SET_INNER_PAD      = 16;
constexpr int16_t SET_TEXT_X         = SET_CARD_X + SET_INNER_PAD;
constexpr int16_t SET_RIGHT_X        = SET_CARD_X + SET_CARD_W - SET_INNER_PAD;
constexpr int16_t SET_INNER_W        = SET_RIGHT_X - SET_TEXT_X;

constexpr int16_t SET_GRP_H          = 38;
constexpr int16_t SET_GRP_GAP        = 12;
constexpr int16_t SET_ROW_H          = 62;
constexpr int16_t SET_OPT_H          = 44;
constexpr int16_t SET_OPT_GAP        = 8;
constexpr int16_t SET_OPT_TOP_PAD    = 4;
constexpr int16_t SET_OPT_BOT_PAD    = 14;
constexpr int16_t SET_SLIDER_H       = 58;
constexpr int16_t SET_SLIDER_BOT_PAD = 10;
constexpr int16_t SET_SLIDER_INSET   = 14;
constexpr int16_t SET_SW_W           = 46;
constexpr int16_t SET_SW_H           = 26;
constexpr int16_t SET_TAIL_H         = 52;
constexpr int16_t SET_BAR_W          = 3;
constexpr int16_t SET_BAR_INSET      = 10;

struct SettingsDrawCtx {
  const NovaSettings* cfg;
  float       scrollY;
  int8_t      openRow;
  float       openFrac;
  int8_t      closeRow;
  float       closeFrac;
  int8_t      dragRow;
  int8_t      confirmRow;
  int8_t      knobRow;
  float       knobScale;
  int8_t      sliderAnimRow;
  float       sliderShownVal;
  const bool* toggleAnimActive;
  const float* toggleT;
  int16_t*    viewOx;
  int16_t*    viewOy;

  bool rowShown(uint8_t i) const {
    return !cfg || settings_menu::rowVisible(*cfg, settings_menu::kRows[i].id);
  }

  float rowExpandFrac(uint8_t i) const {
    if ((int8_t)i == openRow) return openFrac;
    if ((int8_t)i == closeRow) return closeFrac;
    return 0.0f;
  }

  int16_t fullExtraH(uint8_t i) const {
    const settings_menu::RowDef& r = settings_menu::kRows[i];
    if (r.kind == settings_menu::RK_SLIDER) return (int16_t)(SET_SLIDER_H + SET_SLIDER_BOT_PAD);
    if (r.kind == settings_menu::RK_CHOICE) {
      const uint8_t rows = settings_menu::choiceRows(settings_menu::kSets[r.set].n);
      const int16_t optArea = (int16_t)(rows * SET_OPT_H + (rows - 1) * SET_OPT_GAP);
      return (int16_t)(SET_OPT_TOP_PAD + optArea + SET_OPT_BOT_PAD);
    }
    return 0;
  }

  int16_t rowH(uint8_t i) const {
    if (!rowShown(i)) return 0;
    const settings_menu::RowDef& r = settings_menu::kRows[i];
    if (r.kind == settings_menu::RK_GROUP) {
      return (i == 0) ? SET_GRP_H : (int16_t)(SET_GRP_H + SET_GRP_GAP);
    }
    const float frac = rowExpandFrac(i);
    if (frac <= 0.0f) return SET_ROW_H;
    return (int16_t)(SET_ROW_H + (int16_t)lroundf((float)fullExtraH(i) * frac));
  }

  int16_t contentH() const {
    int16_t h = SET_TAIL_H;
    for (uint8_t i = 0; i < settings_menu::kRowCount; i++) h = (int16_t)(h + rowH(i));
    return h;
  }

  float maxScrollF() const {
    const int16_t h = contentH();
    const int16_t vh = setViewH();
    return (h > vh) ? (float)(h - vh) : 0.0f;
  }
};

inline ui::Rect setChoicePillRect(int16_t rowTopY, uint8_t setIdx, uint8_t optIdx) {
  const uint8_t n = settings_menu::kSets[setIdx].n;
  const uint8_t cols = settings_menu::choiceCols(n);
  const int16_t w = (int16_t)((SET_INNER_W - SET_OPT_GAP * (cols - 1)) / cols);
  const uint8_t col = (uint8_t)(optIdx % cols);
  const uint8_t row = (uint8_t)(optIdx / cols);
  const int16_t x = (int16_t)(SET_TEXT_X + col * (w + SET_OPT_GAP));
  const int16_t y = (int16_t)(rowTopY + SET_ROW_H + SET_OPT_TOP_PAD + row * (SET_OPT_H + SET_OPT_GAP));
  return ui::Rect{ x, y, w, SET_OPT_H };
}

inline ui::Rect setPillRectClaude(int16_t rowTopY, uint8_t setIdx, uint8_t optIdx) {
  const uint8_t n = settings_menu::kSets[setIdx].n;
  const uint8_t cols = settings_menu::choiceCols(n);
  const int16_t gap = SET_OPT_GAP;
  const int16_t w = (int16_t)((ui::claude::X1 - ui::claude::X0 - gap * (cols - 1)) / cols);
  const uint8_t col = (uint8_t)(optIdx % cols);
  const uint8_t row = (uint8_t)(optIdx / cols);
  const int16_t x = (int16_t)(ui::claude::X0 + col * (w + gap));
  const int16_t y = (int16_t)(rowTopY + SET_ROW_H + SET_OPT_TOP_PAD + row * (SET_OPT_H + SET_OPT_GAP));
  return ui::Rect{ x, y, w, SET_OPT_H };
}

inline void setDrawTextVC(NovaCanvas& c, const AaFont* f, int16_t x, int16_t top, int16_t h,
                          const char* s, uint16_t fg, uint16_t bg) {
  if (!s || !s[0]) return;
  const ui::TextMetrics m = ui::measureText(c, f, s);
  const int16_t ty = (int16_t)(top + (h - (int16_t)m.h) / 2 - m.y1);
  ui::drawText(c, f, x, ty, s, fg, bg);
}

inline void setDrawTextVCRight(NovaCanvas& c, const AaFont* f, int16_t rightX, int16_t top,
                               int16_t h, const char* s, uint16_t fg, uint16_t bg) {
  if (!s || !s[0]) return;
  const ui::TextMetrics m = ui::measureText(c, f, s);
  const int16_t tx = (int16_t)(rightX - (int16_t)m.w - m.x1);
  const int16_t ty = (int16_t)(top + (h - (int16_t)m.h) / 2 - m.y1);
  ui::drawText(c, f, tx, ty, s, fg, bg);
}

inline void setDrawPlayButton(NovaCanvas& c, int16_t cx, int16_t cy, bool active) {
  const uint16_t ring = active ? ui::COL_ACCENT : rgb565(46, 68, 98);
  ui::aaDrawCircle(c, cx, cy, 18, ring);
  ui::aaDrawCircle(c, cx, cy, 17, ring);
  const int16_t x0 = (int16_t)(cx - 4);
  c.fillTriangle(x0, (int16_t)(cy - 6), x0, (int16_t)(cy + 6), (int16_t)(x0 + 10), cy, ui::COL_ACCENT);
}

inline void setDrawChevronRight(NovaCanvas& c, int16_t tipX, int16_t cy, uint16_t col) {
  c.drawLine((int16_t)(tipX - 6), (int16_t)(cy - 5), (int16_t)(tipX - 1), cy, col);
  c.drawLine((int16_t)(tipX - 1), cy, (int16_t)(tipX - 6), (int16_t)(cy + 5), col);
  c.drawLine((int16_t)(tipX - 7), (int16_t)(cy - 5), (int16_t)(tipX - 2), cy, col);
  c.drawLine((int16_t)(tipX - 2), cy, (int16_t)(tipX - 7), (int16_t)(cy + 5), col);
}

}  // namespace ui::themes
