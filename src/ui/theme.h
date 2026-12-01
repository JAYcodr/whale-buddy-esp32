#pragma once
#include "model/battery_model.h"
#include "model/settings.h"
#include "model/state.h"
#include "ui/aafont.h"
#include "ui/canvas.h"
#include "ui/claude_layout.h"
#include "ui/claude_palette.h"
#include "ui/easing.h"
#include "ui/icons.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

namespace ui {

// 全局主题轻状态：OCEAN = 深海原版（老视觉，留作回滚），
// TIDE = 深蓝潮汐（当前默认），CLAUDE = 值班簿（v2.1 新视觉，逐页迁移中）。
// AOD 恒回纯黑，与主题无关。main.cpp 在 settingsLoad / SET_THEME /
// RESTORE_DEFAULTS 之后同步；各页面用 isTideTheme() / isClaudeTheme() 分支。
enum class UiTheme : uint8_t {
  OCEAN  = 0,
  TIDE   = 1,
  CLAUDE = 2,
};

UiTheme activeTheme();
void    setActiveTheme(UiTheme t);
inline bool isTideTheme() { return activeTheme() == UiTheme::TIDE; }
inline bool isClaudeTheme() { return activeTheme() == UiTheme::CLAUDE; }

struct Rect {
  int16_t x, y, w, h;
  bool contains(int16_t px, int16_t py) const {
    return px >= x && py >= y && px < (x + w) && py < (y + h);
  }
};

// 主题轻描述符（数据驱动）：收口布局度量、滑屏分割线与局部推送区域，
// 避免 transition.cpp / main.cpp 散落 if (isTideTheme()) 硬编码。
struct ThemeSpec {
  UiTheme     id;
  const char* name;
  int16_t     topStripH;
  int16_t     slideSplitY;
  bool        pillFollowSlide;
  Rect        tokensHudTopRect;
  Rect        tokensHudBotRect;
  uint16_t    bgPrimary;
  uint16_t    bgNight;
  uint16_t    bgAlert;
  uint16_t    bgTokens;
  uint16_t    fgPrimary;
  uint16_t    fgDim;
  uint16_t    lineMuted;
};

const ThemeSpec& themeSpecFor(UiTheme t);
inline const ThemeSpec& activeThemeSpec() { return themeSpecFor(activeTheme()); }

// 4-bpp anti-aliased fonts (PingFang SC + DIN Alternate Bold).
const AaFont* fontCjk14();
const AaFont* fontCjk16();
const AaFont* fontAscii14();
const AaFont* fontAscii18();
const AaFont* fontNum24();
const AaFont* fontNum46();
const AaFont* fontNum92();   // AOD 大时钟（只有数字/符号，冒号用矢量画）

// Pure OLED black & deep oceanic glass palette.
constexpr uint16_t COL_BG       = rgb565(0, 0, 0);
constexpr uint16_t COL_CARD     = rgb565(12, 18, 30);
constexpr uint16_t COL_CARD_HI  = rgb565(22, 34, 56);
constexpr uint16_t COL_BORDER   = rgb565(30, 48, 78);
constexpr uint16_t COL_TRACK    = rgb565(18, 28, 46);
constexpr uint16_t COL_TEXT     = rgb565(242, 246, 255);
constexpr uint16_t COL_DIM      = rgb565(130, 148, 180);
constexpr uint16_t COL_MUTED    = rgb565(74, 92, 124);
constexpr uint16_t COL_ACCENT   = rgb565(72, 198, 255);
constexpr uint16_t COL_MINT     = rgb565(64, 230, 176);
constexpr uint16_t COL_AMBER    = rgb565(255, 196, 76);
constexpr uint16_t COL_RED      = rgb565(255, 88, 108);
constexpr uint16_t COL_VIOLET   = rgb565(168, 140, 255);
constexpr uint16_t COL_GOLD     = rgb565(255, 206, 72);
constexpr uint16_t COL_SILVER   = rgb565(198, 212, 232);
constexpr uint16_t COL_BRONZE   = rgb565(224, 146, 86);

struct TextMetrics {
  int16_t  x1, y1;
  uint16_t w, h;
};

TextMetrics measureText(NovaCanvas& c, const AaFont* font, const char* s);

// 笔位推进宽度（= 各字形前增值之和）。measureText().w 是墨迹宽度，
// 两者差左右边距；排版里「数字后面接单位」必须用推进宽度，和设计稿 text() 返回值同义。
uint16_t textAdvance(NovaCanvas& c, const AaFont* font, const char* s);
void drawText(NovaCanvas& c, const AaFont* font, int16_t x, int16_t baselineY,
              const char* s, uint16_t fg, uint16_t bg = COL_BG);
void drawIcon(NovaCanvas& c, const AaIcon& icon, int16_t x, int16_t y, uint16_t fg);
inline void drawIconCenteredInRect(NovaCanvas& c, const AaIcon& icon, Rect r, uint16_t fg) {
  drawIcon(c, icon, (int16_t)(r.x + (r.w - (int16_t)icon.w) / 2),
           (int16_t)(r.y + (r.h - (int16_t)icon.h) / 2), fg);
}

void aaFillCircle(NovaCanvas& c, int16_t cx, int16_t cy, int16_t r, uint16_t col);
void aaDrawCircle(NovaCanvas& c, int16_t cx, int16_t cy, int16_t r, uint16_t col);
void aaFillRoundRect(NovaCanvas& c, int16_t x, int16_t y, int16_t w, int16_t h,
                     int16_t r, uint16_t fill, uint16_t border);
void aaDrawRoundRect(NovaCanvas& c, int16_t x, int16_t y, int16_t w, int16_t h,
                     int16_t r, uint16_t border);

inline void drawTextCentered(NovaCanvas& c, const AaFont* font, int16_t centerX, int16_t baselineY,
                             const char* s, uint16_t fg, uint16_t bg = COL_BG) {
  if (!s || !s[0]) return;
  TextMetrics m = measureText(c, font, s);
  int16_t tx = centerX - (int16_t)m.w / 2 - m.x1;
  drawText(c, font, tx, baselineY, s, fg, bg);
}

inline void drawTextRight(NovaCanvas& c, const AaFont* font, int16_t rightX, int16_t baselineY,
                          const char* s, uint16_t fg, uint16_t bg = COL_BG) {
  if (!s || !s[0]) return;
  TextMetrics m = measureText(c, font, s);
  int16_t tx = rightX - (int16_t)m.w - m.x1;
  drawText(c, font, tx, baselineY, s, fg, bg);
}

inline void drawTextCenteredInRect(NovaCanvas& c, const AaFont* font, Rect r,
                                   const char* s, uint16_t fg, uint16_t bg = COL_BG) {
  if (!s || !s[0]) return;
  TextMetrics m = measureText(c, font, s);
  int16_t tx = r.x + (r.w - (int16_t)m.w) / 2 - m.x1;
  int16_t ty = r.y + (r.h - (int16_t)m.h) / 2 - m.y1;
  drawText(c, font, tx, ty, s, fg, bg);
}

inline void drawCard(NovaCanvas& c, int16_t x, int16_t y, int16_t w, int16_t h,
                     uint16_t fill = COL_CARD, uint16_t border = COL_BORDER, int16_t r = 16) {
  aaFillRoundRect(c, x, y, w, h, r, fill, border);
}

inline uint16_t blend565(uint16_t a, uint16_t b, uint8_t t) {
  if (t == 0) return a;
  if (t == 255) return b;
  uint32_t inv = 255 - t;
  uint32_t r  = (((a >> 11) & 0x1F) * inv + ((b >> 11) & 0x1F) * t + 127) / 255;
  uint32_t g  = (((a >> 5)  & 0x3F) * inv + ((b >> 5)  & 0x3F) * t + 127) / 255;
  uint32_t bl = ((a         & 0x1F) * inv + (b         & 0x1F) * t + 127) / 255;
  return (uint16_t)((r << 11) | (g << 5) | bl);
}

void drawSwitch(NovaCanvas& c, Rect r, bool on, uint16_t accent, float t = 1.0f);
void drawSegmented(NovaCanvas& c, Rect r, const char* const* labels, int n, int sel,
                   uint16_t accent, const AaFont* f = nullptr);
void drawLevelBar(NovaCanvas& c, Rect r, int levels, int cur, uint16_t accent,
                  bool firstIsMute);
void drawSectionLabel(NovaCanvas& c, int16_t x, int16_t baseY, const char* s);
void drawPressedOverlay(NovaCanvas& c, Rect r, int16_t radius, uint8_t alpha = 46);

inline void drawButton(NovaCanvas& c, Rect r, const char* label, bool active,
                       uint16_t accent = COL_ACCENT, const AaFont* font = nullptr) {
  const AaFont* f = font ? font : fontCjk16();
  uint16_t bg = active ? accent : COL_CARD_HI;
  uint16_t fg = active ? COL_BG : COL_TEXT;
  uint16_t bd = active ? accent : COL_BORDER;
  aaFillRoundRect(c, r.x, r.y, r.w, r.h, 12, bg, bd);
  drawTextCenteredInRect(c, f, r, label, fg, bg);
}

inline void drawProgressBar(NovaCanvas& c, int16_t x, int16_t y, int16_t w, int16_t h,
                            uint8_t pct, uint16_t fillCol, uint16_t trackCol = COL_TRACK) {
  if (pct > 100) pct = 100;
  int16_t rad = h / 2;
  aaFillRoundRect(c, x, y, w, h, rad, trackCol, trackCol);
  int16_t fw = (int16_t)((int32_t)w * pct / 100);
  if (fw > 0) {
    if (fw < h) fw = h;
    if (fw > w) fw = w;
    aaFillRoundRect(c, x, y, fw, h, rad, fillCol, fillCol);
  }
}

inline size_t nextUtf8Boundary(const char* s, size_t idx) {
  uint8_t b = (uint8_t)s[idx];
  if (b == 0) return idx;
  size_t len = 1;
  if ((b & 0xE0) == 0xC0) len = 2;
  else if ((b & 0xF0) == 0xE0) len = 3;
  else if ((b & 0xF8) == 0xF0) len = 4;
  for (size_t k = 1; k < len; k++) {
    if ((uint8_t)s[idx + k] == 0) return idx + k;
  }
  return idx + len;
}

inline void fitUtf8Line(NovaCanvas& c, const AaFont* font, const char* src,
                        int16_t maxW, char* dst, size_t dstCap) {
  if (!dst || dstCap == 0) return;
  if (!src || !src[0]) { dst[0] = '\0'; return; }
  char srcCopy[192];
  if (src == dst) {
    strncpy(srcCopy, src, sizeof(srcCopy) - 1);
    srcCopy[sizeof(srcCopy) - 1] = '\0';
    src = srcCopy;
  }
  dst[0] = '\0';

  size_t bestEnd = 0;
  size_t i = 0;
  char tmp[192];
  while (src[i]) {
    size_t nx = nextUtf8Boundary(src, i);
    if (nx >= sizeof(tmp) - 1 || nx >= dstCap - 1) break;
    memcpy(tmp, src, nx);
    tmp[nx] = '\0';
    if ((int16_t)measureText(c, font, tmp).w <= maxW) {
      bestEnd = nx;
      i = nx;
    } else {
      break;
    }
  }
  if (src[bestEnd] == '\0') {
    memcpy(dst, src, bestEnd);
    dst[bestEnd] = '\0';
    return;
  }
  size_t trim = bestEnd;
  while (trim > 0) {
    size_t prev = trim - 1;
    while (prev > 0 && ((uint8_t)src[prev] & 0xC0) == 0x80) prev--;
    if (prev + 3 < sizeof(tmp) && prev + 3 < dstCap) {
      memcpy(tmp, src, prev);
      memcpy(tmp + prev, "...", 4);
      if ((int16_t)measureText(c, font, tmp).w <= maxW) {
        memcpy(dst, tmp, prev + 4);
        return;
      }
    }
    trim = prev;
  }
  snprintf(dst, dstCap, "...");
}

inline int drawWrappedUtf8(NovaCanvas& c, const AaFont* font, int16_t x, int16_t baselineY,
                           int16_t maxW, int16_t lineH, int maxLines,
                           const char* text, uint16_t fg, uint16_t bg = COL_BG) {
  if (!text || !text[0] || maxLines <= 0) return 0;
  const char* p = text;
  int drawn = 0;
  char line[192];

  while (*p && drawn < maxLines) {
    while (*p == ' ') p++;
    if (!*p) break;

    if (drawn == maxLines - 1) {
      fitUtf8Line(c, font, p, maxW, line, sizeof(line));
      drawText(c, font, x, baselineY + drawn * lineH, line, fg, bg);
      drawn++;
      break;
    }

    size_t bestEnd = 0;
    size_t lastSpace = 0;
    size_t i = 0;
    while (p[i] && p[i] != '\n') {
      size_t nx = nextUtf8Boundary(p, i);
      if (nx >= sizeof(line) - 1) break;
      memcpy(line, p, nx);
      line[nx] = '\0';
      if ((int16_t)measureText(c, font, line).w <= maxW) {
        bestEnd = nx;
        if (p[i] == ' ' || p[i] == '/' || p[i] == '-' || p[i] == ':') lastSpace = nx;
        i = nx;
      } else {
        break;
      }
    }
    if (bestEnd == 0) bestEnd = nextUtf8Boundary(p, 0);
    else if (p[bestEnd] && p[bestEnd] != '\n' && lastSpace > 2) bestEnd = lastSpace;

    memcpy(line, p, bestEnd);
    line[bestEnd] = '\0';
    drawText(c, font, x, baselineY + drawn * lineH, line, fg, bg);
    drawn++;
    p += bestEnd;
    if (*p == '\n') p++;
  }
  return drawn;
}

inline void drawBatteryIcon(NovaCanvas& c, int16_t rightX, int16_t centerY,
                            uint8_t pct, bool usbPresent, uint8_t stage) {
  if (pct > 100) pct = 100;
  const BattStage s  = (BattStage)stage;
  const bool charging = (s == BattStage::PRE || s == BattStage::CC || s == BattStage::CV);
  const bool paused   = (s == BattStage::LIMITED);
  const bool full     = (s == BattStage::DONE);

  char pctStr[10];
  snprintf(pctStr, sizeof(pctStr), "%u%%", pct);

  uint16_t col;
  if (paused)              col = COL_AMBER;
  else if (charging)       col = COL_MINT;
  else if (full)           col = COL_MINT;
  else if (usbPresent)     col = COL_MINT;   // plugged, idle
  else if (pct <= 10)      col = COL_RED;
  else if (pct <= 20)      col = COL_AMBER;
  else                     col = COL_TEXT;

  const int16_t bw = 26;
  const int16_t bh = 14;
  const int16_t bx = rightX - bw - 3;
  const int16_t by = centerY - bh / 2;

  const uint16_t frameCol = paused ? COL_AMBER
                           : ((!usbPresent && pct <= 10) ? COL_RED : COL_DIM);

  aaDrawRoundRect(c, bx, by, bw, bh, 3, frameCol);
  c.fillRect(bx + bw, centerY - 3, 2, 6, frameCol);
  int16_t fillW = full ? (bw - 4) : (int16_t)(((bw - 4) * pct + 50) / 100);
  if (fillW < 2 && pct > 0) fillW = 2;
  if (fillW > bw - 4) fillW = bw - 4;
  if (fillW > 0) {
    c.fillRect(bx + 2, by + 2, fillW, bh - 4, col);
  }

  // Bolt = "powered and moving charge"; amber bolt = paused by policy;
  // dim bolt = plugged but not charging; full pack = no bolt at all.
  const bool drawBolt = charging || paused || (usbPresent && !full);
  if (drawBolt) {
    const int16_t mx = bx + bw / 2;
    const int16_t fillEndX = bx + 2 + fillW;
    auto drawBoltSolid = [&](uint16_t bCol) {
      c.drawLine(mx + 1, by + 2, mx - 2, centerY, bCol);
      c.drawLine(mx - 2, centerY, mx + 2, centerY, bCol);
      c.drawLine(mx + 2, centerY, mx - 1, by + bh - 3, bCol);
    };
    if (!(charging || paused)) {
      drawBoltSolid(COL_DIM);
    } else if (fillEndX > mx + 2) {
      drawBoltSolid(COL_BG);
    } else if (fillEndX <= mx - 2) {
      // Low battery charging: center of the icon is unfilled (COL_BG), so draw
      // the bolt in bright fill color instead of dark COL_BG on COL_BG.
      drawBoltSolid(col);
    } else {
      // Mid-charge (~42..57%): per-pixel contrast across the fill edge.
      uint16_t* fb = c.getFramebuffer();
      if (fb) {
        auto boltLine = [&](int16_t x0, int16_t y0, int16_t x1, int16_t y1) {
          int16_t dx = x1 > x0 ? (x1 - x0) : (x0 - x1);
          int16_t sx = x0 < x1 ? 1 : -1;
          int16_t dy = -(y1 > y0 ? (y1 - y0) : (y0 - y1));
          int16_t sy = y0 < y1 ? 1 : -1;
          int16_t err = dx + dy;
          for (;;) {
            if (x0 >= 0 && x0 < UI_W && y0 >= 0 && y0 < UI_H) {
              fb[(size_t)y0 * UI_W + x0] = (x0 < fillEndX) ? COL_BG : col;
            }
            if (x0 == x1 && y0 == y1) break;
            int16_t e2 = 2 * err;
            if (e2 >= dy) { err += dy; x0 += sx; }
            if (e2 <= dx) { err += dx; y0 += sy; }
          }
        };
        boltLine(mx + 1, by + 2, mx - 2, centerY);
        boltLine(mx - 2, centerY, mx + 2, centerY);
        boltLine(mx + 2, centerY, mx - 1, by + bh - 3);
      } else {
        drawBoltSolid((fillEndX <= mx) ? col : COL_BG);
      }
    }
  }
  drawTextRight(c, fontAscii14(), bx - 6, centerY + 6, pctStr, col, COL_BG);
}

inline int16_t pagePillDotX(int16_t px0, int i, int activeDot) {
  constexpr int16_t activeW = 18;
  constexpr int16_t dotW    = 5;
  constexpr int16_t gap     = 7;
  int16_t x = (int16_t)(px0 + i * (dotW + gap));
  if (i > activeDot) x = (int16_t)(x + (activeW - dotW));
  return x;
}

inline void drawPagePills(NovaCanvas& c, int16_t centerX, int16_t centerY,
                          int activeDot, int totalDots) {
  if (totalDots <= 0) return;
  constexpr int16_t activeW = 18;
  constexpr int16_t dotW = 5;
  constexpr int16_t gap = 7;
  int16_t totalW = (int16_t)((totalDots - 1) * (dotW + gap) + activeW);
  int16_t px = (int16_t)(centerX - totalW / 2);
  for (int i = 0; i < totalDots; i++) {
    bool act = (i == activeDot);
    int16_t w = act ? activeW : dotW;
    uint16_t col = act ? COL_ACCENT : COL_MUTED;
    aaFillRoundRect(c, px, centerY - 2, w, 4, 2, col, col);
    px += w + gap;
  }
}

// 滑屏期间仅重绘圆点小矩形：背景圆点按插值位移，高亮胶囊先拉长后收回（类 iOS 页面指示器）。
inline void drawPagePillsSlide(NovaCanvas& c, int16_t centerX, int16_t centerY,
                               int fromDot, int toDot, int totalDots, float u) {
  if (totalDots <= 0) return;
  if (fromDot < 0) fromDot = 0;
  if (fromDot >= totalDots) fromDot = totalDots - 1;
  if (toDot < 0) toDot = 0;
  if (toDot >= totalDots) toDot = totalDots - 1;

  constexpr int16_t activeW = 18;
  constexpr int16_t dotW    = 5;
  constexpr int16_t gap     = 7;
  const int16_t totalW = (int16_t)((totalDots - 1) * (dotW + gap) + activeW);
  const int16_t px0    = (int16_t)(centerX - totalW / 2);

  c.fillRect((int16_t)(px0 - 2), (int16_t)(centerY - 3), (int16_t)(totalW + 4), 6, COL_BG);

  const float moveE = ease::outCubic(u);
  for (int i = 0; i < totalDots; i++) {
    const float fx = (float)pagePillDotX(px0, i, fromDot);
    const float tx = (float)pagePillDotX(px0, i, toDot);
    const int16_t dx = (int16_t)lroundf(ease::lerp(fx, tx, moveE));
    aaFillRoundRect(c, dx, (int16_t)(centerY - 2), dotW, 4, 2, COL_MUTED, COL_MUTED);
  }

  const float xFrom = (float)pagePillDotX(px0, fromDot, fromDot);
  const float xTo   = (float)pagePillDotX(px0, toDot, toDot);
  const float pLead  = ease::outQuart(u);
  const float pTrail = ease::inOutCubic(u);
  float xL, xR;
  if (xTo >= xFrom) {
    xL = ease::lerp(xFrom, xTo, pTrail);
    xR = ease::lerp(xFrom + activeW, xTo + activeW, pLead);
  } else {
    xL = ease::lerp(xFrom, xTo, pLead);
    xR = ease::lerp(xFrom + activeW, xTo + activeW, pTrail);
  }
  const int16_t ixL = (int16_t)lroundf(xL);
  int16_t iw = (int16_t)lroundf(xR) - ixL;
  if (iw < dotW) iw = dotW;
  aaFillRoundRect(c, ixL, (int16_t)(centerY - 2), iw, 4, 2, COL_ACCENT, COL_ACCENT);
}

inline int16_t burnOffsetX(uint8_t step) {
  static constexpr int8_t DX[5] = { 0, 1, 2, -1, -2 };
  return DX[step % 5];
}

inline int16_t burnOffsetY(uint8_t step) {
  static constexpr int8_t DY[5] = { 0, 1, -1, 2, -2 };
  return DY[(step / 5) % 5];
}

// ── 值班簿：图形原子 ───────────────────────────────────────────────────
// 设计稿里的 ✷ ❯ ⎿ ▲ ● 都不在真机字库里（Din 只有 0x20-0x39 和 ￥），
// 一律矢量画。星/三角按 1:1 求值成行掩码缓存，避免每帧做点内测试。
namespace claude {

inline void hline(NovaCanvas& c, int16_t x, int16_t y, int16_t w, uint16_t col) {
  if (w <= 0) return;
  c.fillRect(x, y, w, 1, col);
}

inline void vline(NovaCanvas& c, int16_t x, int16_t y, int16_t h, uint16_t col) {
  if (h <= 0) return;
  c.fillRect(x, y, 1, h, col);
}

inline void dot(NovaCanvas& c, int16_t cx, int16_t cy, int16_t r, uint16_t col) {
  aaFillCircle(c, cx, cy, r, col);
}

// 多边形填充：每像素 4x4 子采样，>=2 个（即 >=12.5% 覆盖）算 ink。
// 参数是拿设计稿的星形掩码反解出来的（IoU=1.000，r=6 / 内径 0.40）：
// 单样品或 2x2 采样会把 8 条臂吃成断点，或者把中心糊成方块。
// 浏览器端靠 AA 撑起细臂的视觉重量，这里用覆盖率阈值近似同一效果。
inline void polyFill(NovaCanvas& c, int16_t cx, int16_t cy, const float* vx, const float* vy,
                     int n, int16_t r, uint16_t col) {
  constexpr int kSub = 4;          // 每边子采样数
  constexpr int kMinHits = 2;      // 覆盖阈值（kSub*kSub 里的最少命中数）
  const int span = 2 * r + 1;
  for (int y = 0; y < span; y++) {
    int runStart = -1;
    for (int x = 0; x <= span; x++) {
      bool inked = false;
      if (x < span) {
        int hits = 0;
        for (int sy = 0; sy < kSub; sy++) {
          const float py = (float)(y - r) + ((float)sy + 0.5f) / (float)kSub;
          for (int sx = 0; sx < kSub; sx++) {
            const float px = (float)(x - r) + ((float)sx + 0.5f) / (float)kSub;
            bool in = false;
            for (int i = 0, j = n - 1; i < n; j = i++) {
              if (((vy[i] > py) != (vy[j] > py)) &&
                  (px < (vx[j] - vx[i]) * (py - vy[i]) / (vy[j] - vy[i]) + vx[i])) {
                in = !in;
              }
            }
            if (in && ++hits >= kMinHits) { inked = true; break; }
          }
          if (inked) break;
        }
      }
      if (inked && runStart < 0) runStart = x;
      if (!inked && runStart >= 0) {
        c.fillRect((int16_t)(cx - r + runStart), (int16_t)(cy - r + y),
                   (int16_t)(x - runStart), 1, col);
        runStart = -1;
      }
    }
  }
}

// 八芒星：16 顶点（外 r / 内 0.34r），首点在正上方，与稿子 star() 同一几何。
inline void star(NovaCanvas& c, int16_t cx, int16_t cy, int16_t r, uint16_t col) {
  if (r < 2) r = 2;
  constexpr int N = 16;
  float vx[N], vy[N];
  for (int i = 0; i < N; i++) {
    const float ang = -1.5707963f + (float)i * 0.39269908f;   // -pi/2 + i*pi/8
    const float rr = (i & 1) ? (float)r * 0.40f : (float)r;
    vx[i] = cosf(ang) * rr;
    vy[i] = sinf(ang) * rr;
  }
  polyFill(c, cx, cy, vx, vy, N, r, col);
}

// 空心八芒星：16 边形按 1px 折线描边（稿子 starOutline 是 canvas stroke，线宽 1）。
// 榜单里第 2 名往后都用它——实心星只留给第一名。
inline void starOutline(NovaCanvas& c, int16_t cx, int16_t cy, int16_t r, uint16_t col) {
  if (r < 2) r = 2;
  constexpr int N = 16;
  int px[N], py[N];
  for (int i = 0; i < N; i++) {
    const float ang = -1.5707963f + (float)i * 0.39269908f;
    const float rr = (i & 1) ? (float)r * 0.40f : (float)r;
    px[i] = (int)lroundf((float)cx + cosf(ang) * rr);
    py[i] = (int)lroundf((float)cy + sinf(ang) * rr);
  }
  for (int i = 0; i < N; i++) {
    int x0 = px[i], y0 = py[i];
    const int x1 = px[(i + 1) % N], y1 = py[(i + 1) % N];
    const int dx = (x1 > x0) ? (x1 - x0) : (x0 - x1);
    const int dy = -((y1 > y0) ? (y1 - y0) : (y0 - y1));
    const int sx = (x0 < x1) ? 1 : -1;
    const int sy = (y0 < y1) ? 1 : -1;
    int err = dx + dy;
    while (true) {
      c.fillRect((int16_t)x0, (int16_t)y0, 1, 1, col);
      if (x0 == x1 && y0 == y1) break;
      const int e2 = 2 * err;
      if (e2 >= dy) { err += dy; x0 += sx; }
      if (e2 <= dx) { err += dx; y0 += sy; }
    }
  }
}

// 等待态的警示三角：底边 1.05r、顶点在正上方。
inline void warnTri(NovaCanvas& c, int16_t cx, int16_t cy, int16_t r, uint16_t col) {
  if (r < 2) r = 2;
  const float vx[3] = { 0.0f, (float)r * 1.05f, -(float)r * 1.05f };
  const float vy[3] = { -(float)r, (float)r * 0.85f, (float)r * 0.85f };
  polyFill(c, cx, cy, vx, vy, 3, r, col);
}

// ❯ 右尖角：两条 1px 斜线，行高 s，总宽 s（与稿子同一算法）。
inline void caret(NovaCanvas& c, int16_t x, int16_t y, int16_t s, uint16_t col) {
  for (int16_t i = 0; i < s; i++) {
    c.fillRect((int16_t)(x + i), (int16_t)(y - (s - 1) + i), 1, 1, col);
    c.fillRect((int16_t)(x + i), (int16_t)(y + (s - 1) - i), 1, 1, col);
  }
}

// ⎿ 转录拐角：竖线 + 折向右
inline void elbow(NovaCanvas& c, int16_t x, int16_t y, int16_t len, uint16_t col) {
  vline(c, x, y, len, col);
  hline(c, x, (int16_t)(y + len), len, col);
}

// 1px 幽灵描边框
inline void ghostBox(NovaCanvas& c, int16_t x, int16_t y, int16_t w, int16_t h, uint16_t col) {
  if (w <= 0 || h <= 0) return;
  hline(c, x, y, w, col);
  hline(c, x, (int16_t)(y + h - 1), w, col);
  vline(c, x, y, h, col);
  vline(c, (int16_t)(x + w - 1), y, h, col);
}

// 水平点线：默认 2 亮 2 暗（占位槽）；日均参考线稿子是 setLineDash([2,4])，传 on=2/off=4。
inline void dottedH(NovaCanvas& c, int16_t x, int16_t y, int16_t w, uint16_t col,
                    int16_t on = 2, int16_t off = 2) {
  if (on <= 0 || off < 0) return;
  const int16_t period = (int16_t)(on + off);
  if (period <= 0) return;
  for (int16_t i = 0; i < w; i += period) {
    int16_t seg = (int16_t)((i + on <= w) ? on : (w - i));
    if (seg <= 0) break;
    c.fillRect((int16_t)(x + i), y, seg, 1, col);
  }
}

// 右对齐：按「笔位推进宽度」对齐，和稿子 text(...,'right') 同义。
// 共享的 drawTextRight 是按墨迹右缘对齐，遇到右侧带负边距的字形（A / X 这类）会差 1px；
// 老主题不能动，所以值班簿用自己这一个。
inline void textRight(NovaCanvas& c, const AaFont* font, int16_t rightX, int16_t baselineY,
                      const char* s, uint16_t fg, uint16_t bg) {
  if (!s || !s[0]) return;
  drawText(c, font, (int16_t)(rightX - (int16_t)textAdvance(c, font, s)), baselineY, s, fg, bg);
}

// ── 顶栏 / 页脚 ────────────────────────────────────────────────────────
// 网络状态文案与配色：阈值与老 drawTopBar 完全一致，但这里单独实现一份——
// 老路径一个字节都不能动（sim 基线靠它守着），等 P5 删旧主题时再合并。
inline void netStatus(const NovaState& st, char* buf, size_t cap, uint16_t* col) {
  const Palette& T = ui::claude::T();
  uint16_t c = T.muted;
  if (st.net.wifiApMode && !st.net.wifiConnected) {
    c = T.warn;
    snprintf(buf, cap, "配网");
  } else if (st.net.wifiConnected && st.net.mqttConnected) {
    const bool stale = (st.net.lastMqttRxMs > 0 && st.tel.nowMs > st.net.lastMqttRxMs &&
                        (st.tel.nowMs - st.net.lastMqttRxMs) > 45000);
    const bool waitingHost = (st.net.lastMqttRxMs == 0);
    if (stale) {
      c = T.warn;
      uint32_t staleSec = (st.tel.nowMs - st.net.lastMqttRxMs) / 1000;
      if (staleSec > 999) staleSec = 999;
      snprintf(buf, cap, "滞后%us", (unsigned)staleSec);
    } else if (waitingHost) {
      c = T.warn;
      snprintf(buf, cap, "等主机");
    } else {
      c = T.ok;
      snprintf(buf, cap, "在线");
    }
  } else if (st.net.wifiConnected) {
    c = T.warn;
    snprintf(buf, cap, "无MQTT");
  } else {
    c = T.warn;
    snprintf(buf, cap, "离线");
  }
  if (col) *col = c;
}

// 22x9 像素电池 + 2x3 正极帽 + 1px 描边；充电时填充转绿、中央留 3 行反色小闪电。
// dx/dy 跟防烧屏偏移：电池是固定元素里最该挪的那类，别让它钉在原地。
inline void battery(NovaCanvas& c, int16_t pct, bool usb, int16_t dx = 0, int16_t dy = 0) {
  const Palette& T = ui::claude::T();
  if (pct > 100) pct = 100;
  const bool low = (pct <= 15);
  const int16_t bx = (int16_t)(X1 - battW - 2 + dx);
  const int16_t by = (int16_t)(battY + dy);

  char pctStr[10];
  snprintf(pctStr, sizeof(pctStr), "%u%%", (unsigned)pct);
  textRight(c, fontAscii14(), (int16_t)(bx - battPctGap), (int16_t)(battPctBase + dy), pctStr,
            low ? T.danger : (usb ? T.ok : T.muted), T.bg);

  const uint16_t frame = usb ? T.ok : T.line2;
  ghostBox(c, bx, by, battW, battH, frame);
  c.fillRect((int16_t)(bx + battW), (int16_t)(by + battCapOffY), battCapW, battCapH, frame);

  const int16_t innerW = (int16_t)(battW - 4);
  int16_t fillW = (int16_t)((innerW * pct + 50) / 100);
  if (fillW < 0) fillW = 0;
  if (fillW > innerW) fillW = innerW;
  if (fillW > 0) {
    c.fillRect((int16_t)(bx + 2), (int16_t)(by + 2), fillW, (int16_t)(battH - 4),
               low ? T.danger : (usb ? T.ok : T.dim));
  }
  if (usb) {
    const int16_t mx = (int16_t)(bx + 10);
    c.fillRect(mx, (int16_t)(by + 3), 2, 1, T.bg);
    c.fillRect((int16_t)(mx - 1), (int16_t)(by + 4), 4, 1, T.bg);
    c.fillRect(mx, (int16_t)(by + 5), 2, 1, T.bg);
  }
}

// 顶栏：时钟 / 严格居中的网络状态 / 电池 / 46px 通栏发丝线。页点在页脚，不在这。
inline void topBar(NovaCanvas& c, const NovaState& st) {
  const Palette& T = ui::claude::T();
  const int16_t ox = burnOffsetX(st.tel.burnInStep);
  const int16_t oy = burnOffsetY(st.tel.burnInStep);
  c.fillRect(0, 0, UI_W, (int16_t)(topRule + 1), T.bg);

  char clockBuf[8];
  snprintf(clockBuf, sizeof(clockBuf), "%02u:%02u", st.tel.hour, st.tel.minute);
  drawText(c, fontNum24(), (int16_t)(X0 + ox), (int16_t)(clockBase + oy), clockBuf, T.ink, T.bg);

  char netBuf[20];
  uint16_t netCol = T.muted;
  netStatus(st, netBuf, sizeof(netBuf), &netCol);
  const TextMetrics nm = measureText(c, fontCjk14(), netBuf);
  const int16_t totalW = (int16_t)(2 * netDotR + 1 + netGap + nm.w);
  const int16_t sx = (int16_t)(CX - totalW / 2 + ox);
  aaFillCircle(c, (int16_t)(sx + netDotR), (int16_t)(netCy + oy), netDotR, netCol);
  drawText(c, fontCjk14(), (int16_t)(sx + 2 * netDotR + 1 + netGap),
           (int16_t)(netTextBase + oy), netBuf, netCol == T.ok ? T.dim : netCol, T.bg);

  battery(c, st.tel.battPct, st.tel.usbPresent, ox, oy);
  hline(c, 0, (int16_t)(topRule + oy), UI_W, T.line);
}

// 页脚：6 个页点（当前页 19px 长条）+ 右端签名，三页同一 y 才能翻页零跳动。
// dx/dy 给值页面的防烧屏偏移用（默认 0，P1 的占位体不受影响）。
inline void footer(NovaCanvas& c, int activeDot, int totalDots, const char* sig,
                   int16_t dx = 0, int16_t dy = 0) {
  const Palette& T = ui::claude::T();
  int16_t x = (int16_t)(X0 + footInsetX + dx);
  for (int i = 0; i < totalDots; i++) {
    const bool on = (i == activeDot);
    const int16_t w = on ? footActiveW : footDotW;
    c.fillRect(x, (int16_t)(footDotsY + dy), w, footDotH, on ? T.accent : T.line2);
    x = (int16_t)(x + w + footGap);
  }
  if (sig && sig[0]) {
    textRight(c, fontAscii14(), (int16_t)(X1 - footInsetX + dx), (int16_t)(footBase + dy),
              sig, T.muted, T.bg);
  }
}

// 眉标：星（或等待三角）+ ASCII 标记 + `· 中文` + 右侧备注
inline void eyebrow(NovaCanvas& c, const char* tag, const char* zh, const char* note,
                    uint16_t markCol, bool warnMark, const AaFont* noteFont = nullptr,
                    int16_t dx = 0, int16_t dy = 0, uint16_t noteCol = 0) {
  const Palette& T = ui::claude::T();
  if (warnMark) {
    warnTri(c, (int16_t)(eyebrowStarX + dx), (int16_t)(eyebrowStarY + dy), eyebrowStarR, markCol);
  } else {
    star(c, (int16_t)(eyebrowStarX + dx), (int16_t)(eyebrowStarY + dy), eyebrowStarR, markCol);
  }
  int16_t x = (int16_t)(eyebrowTextX + dx);
  if (tag && tag[0]) {
    drawText(c, fontAscii14(), x, (int16_t)(eyebrowBase + dy), tag, markCol, T.bg);
    x = (int16_t)(x + measureText(c, fontAscii14(), tag).w + eyebrowSubGap);
  }
  if (zh && zh[0]) {
    char buf[64];
    snprintf(buf, sizeof(buf), "· %s", zh);
    drawText(c, fontCjk14(), x, (int16_t)(eyebrowBase + dy), buf, T.dim, T.bg);
  }
  if (note && note[0]) {
    // 稿子的眉标备注走 pf16（din17 里没有中文，靠 fallback 会漏掉宽度差）；
    // noteCol 留给「离线」这类要变色的备注，0 = 默认 muted。
    textRight(c, noteFont ? noteFont : fontAscii14(), (int16_t)(X1 + dx),
              (int16_t)(eyebrowBase + dy), note, noteCol ? noteCol : T.muted, T.bg);
  }
}

// 迁移占位体：新顶栏 + 眉标 + 一行说明 + 新页脚。P2–P4 逐页把 body 换成真内容。
// 页点下标与 nav 环同序（TOKENS 0 / HOME 1 / QUOTA 2 / RANK 3 / DETAIL 4 / CHAT 5）。
inline const char* sigForPet(uint8_t petKind) {
  return (petKind == 1) ? "cc-clawd" : "cc-nova";
}

inline void stub(NovaCanvas& c, const NovaState& st, int activeDot, const char* tag,
                 const char* zh) {
  const Palette& T = ui::claude::T();
  c.fillRect(0, 0, UI_W, UI_H, T.bg);
  topBar(c, st);
  eyebrow(c, tag, zh, "v2.1", T.accent, false);
  drawTextCentered(c, fontCjk14(), CX, 224, "视觉迁移中", T.muted, T.bg);
  footer(c, activeDot, 6, sigForPet(settingsGet().petKind));
}

}  // namespace claude

inline void drawTopBar(NovaCanvas& c, const NovaState& st, int activeDot, int totalDots = 6) {
  // 值班簿：页点不在顶栏（挪到页脚），所以 activeDot 在这里被忽略，
  // 调用方在同一帧末尾再调 claude::footer()。
  if (isClaudeTheme()) {
    claude::topBar(c, st);
    return;
  }
  c.fillRect(0, 0, UI_W, 60, COL_BG);
  const int16_t ox = burnOffsetX(st.tel.burnInStep);
  const int16_t oy = burnOffsetY(st.tel.burnInStep);

  char clockBuf[8];
  snprintf(clockBuf, sizeof(clockBuf), "%02u:%02u", st.tel.hour, st.tel.minute);
  drawText(c, fontNum24(), UI_SAFE_L + 4 + ox, 41 + oy, clockBuf, COL_TEXT, COL_BG);

  uint16_t dotCol = COL_RED;
  uint16_t txtCol = COL_DIM;
  char netBuf[20] = "离线";
  if (st.net.wifiApMode && !st.net.wifiConnected) {
    dotCol = COL_AMBER;
    snprintf(netBuf, sizeof(netBuf), "配网");
  } else if (st.net.wifiConnected && st.net.mqttConnected) {
    bool stale = (st.net.lastMqttRxMs > 0 && st.tel.nowMs > st.net.lastMqttRxMs && (st.tel.nowMs - st.net.lastMqttRxMs) > 45000);
    bool waitingHost = (st.net.lastMqttRxMs == 0);
    if (stale) {
      dotCol = COL_AMBER;
      txtCol = COL_AMBER;
      uint32_t staleSec = (st.tel.nowMs - st.net.lastMqttRxMs) / 1000;
      if (staleSec > 999) staleSec = 999;
      snprintf(netBuf, sizeof(netBuf), "滞后%us", (unsigned)staleSec);
    } else if (waitingHost) {
      dotCol = COL_AMBER;
      snprintf(netBuf, sizeof(netBuf), "等主机");
    } else {
      dotCol = COL_MINT;
      snprintf(netBuf, sizeof(netBuf), "在线");
    }
  } else if (st.net.wifiConnected) {
    dotCol = COL_AMBER;
    snprintf(netBuf, sizeof(netBuf), "无MQTT");
  }
  TextMetrics lm = measureText(c, fontCjk14(), netBuf);
  int16_t pillW = (int16_t)lm.w + 26;
  int16_t pillX = (int16_t)((UI_W - pillW) / 2 + 2 + ox);
  int16_t pillY = (int16_t)(16 + oy);
  aaFillRoundRect(c, pillX, pillY, pillW, 26, 13, COL_CARD, COL_BORDER);
  aaFillCircle(c, pillX + 11, pillY + 13, 3, dotCol);
  drawTextCenteredInRect(c, fontCjk14(), { (int16_t)(pillX + 16), pillY, (int16_t)(pillW - 20), 26 },
                         netBuf, txtCol, COL_CARD);

  drawBatteryIcon(c, UI_SAFE_R - 4 + ox, 29 + oy, st.tel.battPct, st.tel.usbPresent, st.tel.battStage);
  drawPagePills(c, UI_W / 2 + ox, 52 + oy, activeDot, totalDots);
}

inline void fmtResetTime(uint32_t sec, char* out, size_t cap) {
  if (sec == 0) { snprintf(out, cap, "--"); return; }
  uint32_t d = sec / 86400;
  uint32_t h = (sec % 86400) / 3600;
  uint32_t m = (sec % 3600) / 60;
  if (d > 0) {
    if (h > 0) snprintf(out, cap, "%ud%uh", (unsigned)d, (unsigned)h);
    else snprintf(out, cap, "%ud", (unsigned)d);
  } else if (h > 0) {
    if (m > 0) snprintf(out, cap, "%uh%um", (unsigned)h, (unsigned)m);
    else snprintf(out, cap, "%uh", (unsigned)h);
  } else {
    snprintf(out, cap, "%um", (unsigned)m);
  }
}

}  // namespace ui
