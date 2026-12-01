#include "ui/pages.h"
#include "model/settings_menu.h"
#include "ui/easing.h"
#include "ui/theme.h"
#include "ui/tide_palette.h"
#include "ui/themes/settings_shared.h"
#include "ui/themes/theme_ops.h"
#include <Arduino.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef NOVA_HOST_SIM
#include <esp_heap_caps.h>
#endif

// 设置页：分组卡片式一页清单（针对 1.8" 368×448 穿戴屏幕降低密度、放大触控热区）。
//
// 6 个分组各自收进一张圆角卡片里，点行就地展开控件，不跳页、不换 tab。
// 滚动与阻尼回弹对齐 page_rank.cpp 物理参数（0.4 阻尼、160ms 回弹、0.94 惯性衰减），
// 展开/收起采用 150ms easeOutCubic 动画并走局部区域推送，保证 60fps 丝滑手感。

namespace {

// ---------- 尺寸（368×448；值班簿留 46px topBar + 40px 标题栏）----------
inline int16_t hdrH()     { return ui::themes::setHdrH(); }
inline int16_t listTop()  { return ui::themes::setListTop(); }
inline int16_t viewH()    { return ui::themes::setViewH(); }
inline int16_t backTapW() { return ui::themes::setBackTapW(); }

constexpr int16_t CARD_X         = 16;
constexpr int16_t CARD_W         = UI_W - 2 * CARD_X;   // 336
constexpr int16_t CARD_R         = 16;
constexpr int16_t INNER_PAD      = 16;
constexpr int16_t TEXT_X         = CARD_X + INNER_PAD;   // 32
constexpr int16_t RIGHT_X        = CARD_X + CARD_W - INNER_PAD;  // 336
constexpr int16_t INNER_W        = RIGHT_X - TEXT_X;     // 304

constexpr int16_t GRP_H          = 38;
constexpr int16_t GRP_GAP        = 12;
constexpr int16_t ROW_H          = 62;
constexpr int16_t OPT_H          = 44;
constexpr int16_t OPT_GAP        = 8;
constexpr int16_t OPT_TOP_PAD    = 4;
constexpr int16_t OPT_BOT_PAD    = 14;
constexpr int16_t SLIDER_H       = 58;
constexpr int16_t SLIDER_BOT_PAD = 10;
constexpr int16_t SLIDER_INSET   = 14;
constexpr int16_t SW_W           = 46;
constexpr int16_t SW_H           = 26;
constexpr int16_t TAIL_H         = 52;
constexpr int16_t BAR_W          = 3;
constexpr int16_t BAR_INSET      = 10;

constexpr float    OVERSCROLL_MAX  = 28.0f;
constexpr float    OVERSCROLL_DAMP = 0.4f;
constexpr uint32_t BOUNCE_MS       = 160u;
constexpr float    FLING_DECAY     = 0.94f;
constexpr float    FLING_STOP_V    = 0.3f;
constexpr uint32_t EXPAND_ANIM_MS  = 150u;
constexpr uint32_t TOGGLE_ANIM_MS  = 140u;
constexpr uint32_t KNOB_GROW_MS    = 100u;
constexpr uint32_t KNOB_SHRINK_MS  = 120u;
constexpr float    KNOB_GRAB_SCALE = 1.25f;
constexpr float    SLIDER_TAU_MS   = 35.0f;
constexpr uint32_t CONFIRM_TIMEOUT_MS = 3000u;

constexpr uint16_t COL_HDR_LINE   = rgb565(18, 26, 40);
constexpr uint16_t COL_ROW_LINE   = rgb565(22, 34, 54);
constexpr uint16_t COL_CONFIRM_BG = rgb565(46, 18, 28);
constexpr uint16_t COL_BAR_TRACK  = rgb565(12, 19, 28);
constexpr uint16_t COL_BAR_THUMB  = rgb565(56, 80, 114);

// ---------- 滚动与动画状态 ----------
using namespace settings_menu;
struct TouchSample {
  int16_t  y;
  uint32_t ms;
};

float       s_scrollY           = 0.0f;
bool        s_scrollTouchActive = false;
int16_t     s_lastTouchY        = 0;
TouchSample s_samples[3]        = {};
uint8_t     s_sampleCount       = 0;

bool        s_flinging          = false;
float       s_flingVel          = 0.0f;   // 每 16.67ms 帧的 scrollY 增量
uint32_t    s_lastTickMs        = 0;

bool        s_bouncing          = false;
float       s_bounceFrom        = 0.0f;
float       s_bounceTo          = 0.0f;
uint32_t    s_bounceStartMs     = 0;

// 展开 / 收起平滑动画
int8_t      s_openRow           = -1;
float       s_openFrac          = 0.0f;
float       s_openFrom          = 0.0f;
int8_t      s_closeRow          = -1;
float       s_closeFrac         = 0.0f;
float       s_closeFrom         = 0.0f;
uint32_t    s_animStartMs       = 0;
bool        s_animActive        = false;
bool        s_scrollTween       = false;
float       s_scrollFrom        = 0.0f;
float       s_scrollTo          = 0.0f;

// 滑块 / 危险操作 / 开关补间状态
int8_t      s_dragRow           = -1;
int8_t      s_confirmRow        = -1;
uint32_t    s_confirmAtMs       = 0;
enum class KnobScalePhase : uint8_t { IDLE, GROW, SHRINK };
KnobScalePhase s_knobPhase      = KnobScalePhase::IDLE;
uint32_t    s_knobStartMs       = 0;
float       s_knobScale         = 1.0f;
// 值班簿页最近一次绘制用的烧屏偏移：绘制时叠加，命中/拖动时先减掉。
int16_t     s_viewOx            = 0;
int16_t     s_viewOy            = 0;
float       s_knobScaleFrom     = 1.0f;
int8_t      s_knobRow           = -1;
int8_t      s_sliderAnimRow     = -1;
float       s_sliderShownVal    = 0.0f;
bool        s_sliderSettling    = false;
uint32_t    s_sliderPrevMs      = 0;
bool        s_toggleAnimActive[kRowCount]  = {};
uint32_t    s_toggleAnimStartMs[kRowCount] = {};
float       s_toggleFrom[kRowCount]        = {};
float       s_toggleT[kRowCount]           = {};

// ---------- 取值 / 回写 ----------
UiAction::Kind rowActionKind(uint8_t id) {
  switch (id) {
    case R_BRIGHT:    return UiAction::SET_BRIGHT;
    case R_SLEEP:     return UiAction::SET_BATSLEEP;
    case R_AOD:       return UiAction::SET_AOD_MODE;
    case R_AOD_NIGHT: return UiAction::SET_AOD_NIGHT;
    case R_VOLUME:    return UiAction::SET_SOUND;
    case R_TTS:       return UiAction::SET_TTS;
    case R_QUIET:     return UiAction::SET_QUIET;
    case R_MIC_GAIN:  return UiAction::SET_MIC_GAIN;
    case R_CHGLIM:    return UiAction::SET_CHGLIMIT;
    case R_CHGSPD:    return UiAction::SET_CHGSPEED;
    case R_HOME:      return UiAction::SET_HOME;
    case R_PWR:       return UiAction::SET_POWER;
    case R_CHOREO:    return UiAction::SET_CHOREO;
    case R_THEME:     return UiAction::SET_THEME;
    case R_CL_LIGHT:  return UiAction::SET_CLAUDE_LIGHT;
    case R_PET:       return UiAction::SET_PET;
    case R_TEST:      return UiAction::TEST_SOUND;
    case R_REPROV:    return UiAction::REPROVISION;
    case R_RESET:     return UiAction::RESTORE_DEFAULTS;
    default:          return UiAction::NONE;
  }
}

// ---------- 布局计算 ----------
ui::Rect choicePillRect(int16_t rowTopY, uint8_t setIdx, uint8_t optIdx) {
  const uint8_t n = kSets[setIdx].n;
  const uint8_t cols = choiceCols(n);
  const int16_t w = (int16_t)((INNER_W - OPT_GAP * (cols - 1)) / cols);
  const uint8_t col = (uint8_t)(optIdx % cols);
  const uint8_t row = (uint8_t)(optIdx / cols);
  const int16_t x = (int16_t)(TEXT_X + col * (w + OPT_GAP));
  const int16_t y = (int16_t)(rowTopY + ROW_H + OPT_TOP_PAD + row * (OPT_H + OPT_GAP));
  return ui::Rect{ x, y, w, OPT_H };
}

// 值班簿的胶囊矩形：左右拉到 X0/X1（18/350），和行文字同一条边。
// 命中判定和绘制共用这一份，改了几何两边一起动。
ui::Rect pillRectBase(int16_t rowTopY, uint8_t setIdx, uint8_t optIdx) {
  const uint8_t n = kSets[setIdx].n;
  const uint8_t cols = choiceCols(n);
  const int16_t gap = OPT_GAP;
  const int16_t w = (int16_t)((ui::claude::X1 - ui::claude::X0 - gap * (cols - 1)) / cols);
  const uint8_t col = (uint8_t)(optIdx % cols);
  const uint8_t row = (uint8_t)(optIdx / cols);
  const int16_t x = (int16_t)(ui::claude::X0 + col * (w + gap));
  const int16_t y = (int16_t)(rowTopY + ROW_H + OPT_TOP_PAD + row * (OPT_H + OPT_GAP));
  return ui::Rect{ x, y, w, OPT_H };
}

int16_t fullExtraH(uint8_t i) {
  const RowDef& r = kRows[i];
  if (r.kind == RK_SLIDER) {
    return (int16_t)(SLIDER_H + SLIDER_BOT_PAD);
  }
  if (r.kind == RK_CHOICE) {
    const uint8_t rows = choiceRows(kSets[r.set].n);
    const int16_t optArea = (int16_t)(rows * OPT_H + (rows - 1) * OPT_GAP);
    return (int16_t)(OPT_TOP_PAD + optArea + OPT_BOT_PAD);
  }
  return 0;
}

float rowExpandFrac(uint8_t i) {
  if ((int8_t)i == s_openRow) return s_openFrac;
  if ((int8_t)i == s_closeRow) return s_closeFrac;
  return 0.0f;
}

int16_t rowH(uint8_t i) {
  const RowDef& r = kRows[i];
  if (!rowVisible(settingsGet(), r.id)) return 0;
  if (r.kind == RK_GROUP) {
    return (i == 0) ? GRP_H : (int16_t)(GRP_H + GRP_GAP);
  }
  const float frac = rowExpandFrac(i);
  if (frac <= 0.0f) return ROW_H;
  return (int16_t)(ROW_H + (int16_t)lroundf((float)fullExtraH(i) * frac));
}

// 目标终态下的行高（用于计算展开动画目标 scrollY）。
int16_t targetRowH(uint8_t i) {
  const RowDef& r = kRows[i];
  if (!rowVisible(settingsGet(), r.id)) return 0;
  if (r.kind == RK_GROUP) {
    return (i == 0) ? GRP_H : (int16_t)(GRP_H + GRP_GAP);
  }
  if ((int8_t)i == s_openRow) {
    return (int16_t)(ROW_H + fullExtraH(i));
  }
  return ROW_H;
}

int16_t contentH() {
  int16_t h = TAIL_H;
  for (uint8_t i = 0; i < kRowCount; i++) h = (int16_t)(h + rowH(i));
  return h;
}

int16_t targetContentH() {
  int16_t h = TAIL_H;
  for (uint8_t i = 0; i < kRowCount; i++) h = (int16_t)(h + targetRowH(i));
  return h;
}

int16_t rowTop(uint8_t i) {
  int16_t y = 0;
  for (uint8_t k = 0; k < i; k++) y = (int16_t)(y + rowH(k));
  return y;
}

int16_t targetRowTop(uint8_t i) {
  int16_t y = 0;
  for (uint8_t k = 0; k < i; k++) y = (int16_t)(y + targetRowH(k));
  return y;
}

float maxScrollF() {
  const int16_t h = contentH();
  const int16_t vh = viewH();
  return (h > vh) ? (float)(h - vh) : 0.0f;
}

float targetMaxScrollF() {
  const int16_t h = targetContentH();
  const int16_t vh = viewH();
  return (h > vh) ? (float)(h - vh) : 0.0f;
}

void clampScroll() {
  const float m = maxScrollF();
  if (s_scrollY < 0.0f) s_scrollY = 0.0f;
  if (s_scrollY > m) s_scrollY = m;
}

void startBounce(float target, uint32_t ms) {
  s_flinging = false;
  s_flingVel = 0.0f;
  s_bouncing = true;
  s_bounceFrom = s_scrollY;
  s_bounceTo = target;
  s_bounceStartMs = ms;
}

float clampTargetScroll(float y) {
  const float m = targetMaxScrollF();
  if (y < 0.0f) return 0.0f;
  if (y > m) return m;
  return y;
}

float visibleScrollForTargetRow(int8_t idx, float curTargetScroll) {
  float sy = clampTargetScroll(curTargetScroll);
  if (idx < 0 || (uint8_t)idx >= kRowCount) return sy;
  const float top = (float)targetRowTop((uint8_t)idx);
  const float bot = top + (float)targetRowH((uint8_t)idx);
  if (top < sy) {
    sy = top;
  } else if (bot > sy + (float)viewH()) {
    sy = bot - (float)viewH();
  }
  return clampTargetScroll(sy);
}

// ---------- 命中 ----------
struct Hit {
  int8_t  row;    // -1 = 没命中
  uint8_t zone;   // 0 = 行主体，1 = 选项胶囊，2 = 滑块，3 = 展开区留白
  uint8_t opt;    // zone==1 时的选项下标
};

Hit hitTest(int16_t x, int16_t y) {
  Hit h{ -1, 0, 0 };
  const int16_t lTop = listTop();
  if (y < lTop) return h;

  const int16_t scrollPx = (int16_t)lroundf(s_scrollY);
  const int16_t contentY = (int16_t)(y - lTop + scrollPx);
  int16_t acc = 0;
  for (uint8_t i = 0; i < kRowCount; i++) {
    const int16_t rh = rowH(i);
    if (rh > 0 && contentY >= acc && contentY < acc + rh) {
      h.row = (int8_t)i;
      const RowDef& r = kRows[i];
      if (r.kind == RK_GROUP) return h;
      if (x < CARD_X || x >= CARD_X + CARD_W) { h.row = -1; return h; }

      const int16_t rel = (int16_t)(contentY - acc);
      if ((int8_t)i == s_openRow && rel >= ROW_H) {
        if (r.kind == RK_SLIDER) {
          h.zone = 2;
          return h;
        }
        if (s_openFrac >= 0.90f) {
          const ChoiceSet& cs = kSets[r.set];
          for (uint8_t o = 0; o < cs.n; o++) {
            const ui::Rect pr = ui::isClaudeTheme() ? pillRectBase(0, r.set, o)
                                                    : choicePillRect(0, r.set, o);
            if (x >= pr.x && x < pr.x + pr.w && rel >= pr.y && rel < pr.y + pr.h) {
              h.zone = 1;
              h.opt = o;
              return h;
            }
          }
        }
        h.zone = 3;
        return h;
      }
      return h;
    }
    acc = (int16_t)(acc + rh);
  }
  return h;
}

// ---------- 绘制 ----------
void applySliderX(int16_t x) {
  if (s_dragRow < 0) return;
  const RowDef& r = kRows[s_dragRow];
  const bool bright = (r.id == R_BRIGHT);
  const int16_t lo = bright ? 20 : 0;
  const int16_t hi = 100;
  const bool claude = ui::isClaudeTheme();
  const int16_t x0 = claude ? ui::claude::X0
                            : (ui::isTideTheme() ? (int16_t)(UI_SAFE_L + 2)
                                                 : (int16_t)(TEXT_X + SLIDER_INSET));
  const int16_t x1 = claude ? ui::claude::X1
                            : (ui::isTideTheme() ? (int16_t)(UI_SAFE_R - 4)
                                                 : (int16_t)(RIGHT_X - SLIDER_INSET));
  int16_t t = (int16_t)(x - x0);
  if (t < 0) t = 0;
  if (t > x1 - x0) t = (int16_t)(x1 - x0);
  const int32_t raw = (int32_t)lo + (int32_t)(hi - lo) * t / (x1 - x0);
  uint16_t v = (uint16_t)((raw + 2) / 5 * 5);   // 吸附到 5% 步进
  if (v < lo) v = lo;
  if (v > hi) v = hi;

  NovaSettings& cfg = settingsMut();
  if (r.id == R_BRIGHT) cfg.brightPct = (uint8_t)v;
  else                  cfg.soundPct = (uint8_t)v;
  if (s_sliderAnimRow == s_dragRow && fabsf((float)v - s_sliderShownVal) >= 0.05f) {
    s_sliderSettling = true;
  }
}

void resetTransientState(bool resetScroll) {
  s_openRow = -1;
  s_openFrac = 0.0f;
  s_openFrom = 0.0f;
  s_closeRow = -1;
  s_closeFrac = 0.0f;
  s_closeFrom = 0.0f;
  s_animActive = false;
  s_scrollTween = false;
  s_dragRow = -1;
  s_confirmRow = -1;
  s_knobPhase = KnobScalePhase::IDLE;
  s_knobScale = 1.0f;
  s_knobScaleFrom = 1.0f;
  s_knobRow = -1;
  s_sliderAnimRow = -1;
  s_sliderSettling = false;
  s_sliderPrevMs = 0;
  s_scrollTouchActive = false;
  s_flinging = false;
  s_bouncing = false;
  s_flingVel = 0.0f;
  s_sampleCount = 0;
  for (uint8_t i = 0; i < kRowCount; i++) {
    s_toggleAnimActive[i] = false;
    s_toggleFrom[i] = 0.0f;
    s_toggleT[i] = 1.0f;
  }
  if (resetScroll) s_scrollY = 0.0f;
}

}  // namespace

// ================= 对外接口 =================

void pageSettingsSetTab(uint8_t tab) {
  static const uint8_t kTarget[4] = { R_GRP_SCR, R_GRP_SND, R_GRP_BAT, R_GRP_DEV };
  resetTransientState(false);
  const int8_t idx = (tab < 4) ? findRowById(kTarget[tab]) : 0;
  if (idx > 0) {
    s_scrollY = (float)(rowTop((uint8_t)idx) + GRP_GAP);
  } else {
    s_scrollY = 0.0f;
  }
  clampScroll();
}

void pageSettingsOnEnter() {
  resetTransientState(true);
}

void pageSettingsOnExit() {
  resetTransientState(false);
}

void pageSettingsCancelDrag() {
  s_dragRow = -1;
  s_scrollTouchActive = false;
  s_sampleCount = 0;
  s_knobPhase = KnobScalePhase::IDLE;
  s_knobScale = 1.0f;
  s_knobRow = -1;
  s_sliderSettling = false;
}

#ifdef NOVA_HOST_SIM
void pageSettingsDebugOpen(uint8_t id) {
  const int8_t idx = findRowById(id);
  if (idx >= 0) {
    s_openRow = idx;
    s_openFrac = 1.0f;
    s_closeRow = -1;
    s_closeFrac = 0.0f;
    s_animActive = false;
    s_scrollTween = false;
    s_scrollY = visibleScrollForTargetRow(idx, s_scrollY);
  }
}

void pageSettingsDebugConfirm(uint8_t id) {
  const int8_t idx = findRowById(id);
  if (idx < 0) return;
  s_confirmRow = idx;
  s_confirmAtMs = 0;
  const int16_t top = rowTop((uint8_t)idx);
  s_scrollY = (float)(top - viewH() / 2);
  clampScroll();
}
#endif

bool pageSettingsIsAnimating() {
  if (s_flinging || s_bouncing || s_animActive) return true;
  if (s_knobPhase != KnobScalePhase::IDLE || s_sliderSettling) return true;
  for (uint8_t i = 0; i < kRowCount; i++) {
    if (s_toggleAnimActive[i]) return true;
  }
  return false;
}

bool pageSettingsIsScrolling() {
  return s_flinging || s_bouncing || s_scrollTween;
}

ui::Rect pageSettingsListRect() {
  const int16_t lTop = listTop();
  const int16_t vh = viewH();
  if (ui::isClaudeTheme()) {
    // 底/顶各放宽 2px：列表吃烧屏偏移，推屏矩形要跟着宽，否则带边留旧像素。
    return { 0, (int16_t)(lTop - 2), UI_W, (int16_t)(vh + 2) };
  }
  return { 0, lTop, UI_W, vh };
}

bool pageSettingsTick(uint32_t nowMs) {
  bool dirty = false;

  if (s_confirmRow >= 0 && nowMs > s_confirmAtMs &&
      (nowMs - s_confirmAtMs) >= CONFIRM_TIMEOUT_MS) {
    s_confirmRow = -1;
    dirty = true;
  }

  // 1. 展开 / 收起动画
  if (s_animActive) {
    const uint32_t elapsed = (nowMs > s_animStartMs) ? (nowMs - s_animStartMs) : 0u;
    if (elapsed >= EXPAND_ANIM_MS) {
      s_openFrac = (s_openRow >= 0) ? 1.0f : 0.0f;
      s_closeRow = -1;
      s_closeFrac = 0.0f;
      s_animActive = false;
      if (s_scrollTween) {
        s_scrollY = s_scrollTo;
        s_scrollTween = false;
      }
      clampScroll();
    } else {
      const float e = ease::outCubic((float)elapsed / (float)EXPAND_ANIM_MS);
      if (s_openRow >= 0) {
        s_openFrac = s_openFrom + (1.0f - s_openFrom) * e;
      }
      if (s_closeRow >= 0) {
        s_closeFrac = s_closeFrom * (1.0f - e);
      }
      if (s_scrollTween) {
        s_scrollY = s_scrollFrom + (s_scrollTo - s_scrollFrom) * e;
      }
    }
    dirty = true;
  }

  // 1b. 开关补间（140 ms outCubic）
  for (uint8_t i = 0; i < kRowCount; i++) {
    if (!s_toggleAnimActive[i]) continue;
    const uint32_t elapsed =
        (nowMs > s_toggleAnimStartMs[i]) ? (nowMs - s_toggleAnimStartMs[i]) : 0u;
    if (elapsed >= TOGGLE_ANIM_MS) {
      s_toggleAnimActive[i] = false;
      s_toggleT[i] = 1.0f;
    } else {
      const float e = ease::outCubic((float)elapsed / (float)TOGGLE_ANIM_MS);
      s_toggleT[i] = s_toggleFrom[i] + (1.0f - s_toggleFrom[i]) * e;
    }
    dirty = true;
  }

  // 1c. 滑块旋钮抓取缩放（100ms outBack 放大 / 120ms outCubic 恢复）与位置阻尼跟随
  if (s_knobPhase == KnobScalePhase::GROW) {
    const uint32_t elapsed = (nowMs > s_knobStartMs) ? (nowMs - s_knobStartMs) : 0u;
    if (elapsed >= KNOB_GROW_MS) {
      s_knobScale = KNOB_GRAB_SCALE;
      s_knobPhase = KnobScalePhase::IDLE;
    } else {
      const float e = ease::outBack((float)elapsed / (float)KNOB_GROW_MS);
      s_knobScale = ease::lerp(s_knobScaleFrom, KNOB_GRAB_SCALE, e);
    }
    dirty = true;
  } else if (s_knobPhase == KnobScalePhase::SHRINK) {
    const uint32_t elapsed = (nowMs > s_knobStartMs) ? (nowMs - s_knobStartMs) : 0u;
    if (elapsed >= KNOB_SHRINK_MS) {
      s_knobScale = 1.0f;
      s_knobPhase = KnobScalePhase::IDLE;
      s_knobRow = -1;
    } else {
      const float e = ease::outCubic((float)elapsed / (float)KNOB_SHRINK_MS);
      s_knobScale = ease::lerp(s_knobScaleFrom, 1.0f, e);
    }
    dirty = true;
  }

  if (s_sliderAnimRow >= 0 && (s_dragRow == s_sliderAnimRow || s_sliderSettling)) {
    uint32_t dtMs = 16u;
    if (s_sliderPrevMs != 0 && nowMs > s_sliderPrevMs) {
      dtMs = nowMs - s_sliderPrevMs;
      if (dtMs > 100u) dtMs = 100u;
    } else if (s_sliderPrevMs != 0) {
      dtMs = 0u;
    }
    if (nowMs > s_sliderPrevMs || s_sliderPrevMs == 0) {
      s_sliderPrevMs = nowMs;
    }
    const float targetV = (float)rowValue(settingsGet(), kRows[s_sliderAnimRow].id);
    const float diff = targetV - s_sliderShownVal;
    if (fabsf(diff) < 0.05f) {
      if (s_sliderShownVal != targetV) {
        s_sliderShownVal = targetV;
        dirty = true;
      }
      s_sliderSettling = false;
    } else if (dtMs > 0u) {
      s_sliderShownVal += diff * ease::approachFactor(dtMs, SLIDER_TAU_MS);
      s_sliderSettling = true;
      dirty = true;
    }
  } else {
    s_sliderPrevMs = nowMs;
  }

  // 2. 越界回弹（与 page_rank.cpp 同一套 easeOutCubic 参数）
  if (!s_scrollTouchActive) {
    const float maxS = maxScrollF();
    if (s_bouncing) {
      int32_t elapsed = (int32_t)(nowMs - s_bounceStartMs);
      if (elapsed < 0) elapsed = 0;
      if ((uint32_t)elapsed >= BOUNCE_MS) {
        s_scrollY = s_bounceTo;
        s_bouncing = false;
      } else {
        const float e = ease::outCubic((float)elapsed / (float)BOUNCE_MS);
        s_scrollY = s_bounceFrom + (s_bounceTo - s_bounceFrom) * e;
      }
      dirty = true;
    } else if (s_flinging) {
      int32_t rawDt = (int32_t)(nowMs - s_lastTickMs);
      s_lastTickMs = nowMs;
      if (rawDt < 1) rawDt = 1;
      if (rawDt > 50) rawDt = 50;
      const float frames = (float)rawDt / 16.67f;

      const bool inOver = (s_scrollY < 0.0f || s_scrollY > maxS);
      if (!inOver) {
        s_scrollY += s_flingVel * frames;
        s_flingVel *= powf(FLING_DECAY, frames);

        if (s_scrollY < 0.0f) {
          s_scrollY *= OVERSCROLL_DAMP;
          if (s_scrollY <= -OVERSCROLL_MAX) {
            s_scrollY = -OVERSCROLL_MAX;
            startBounce(0.0f, nowMs);
          }
        } else if (s_scrollY > maxS) {
          s_scrollY = maxS + (s_scrollY - maxS) * OVERSCROLL_DAMP;
          if (s_scrollY >= maxS + OVERSCROLL_MAX) {
            s_scrollY = maxS + OVERSCROLL_MAX;
            startBounce(maxS, nowMs);
          }
        } else if (fabsf(s_flingVel) < FLING_STOP_V) {
          s_flinging = false;
          s_flingVel = 0.0f;
        }
      } else {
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
      dirty = true;
    }
  }

  return dirty;
}

// ══════════════════════════════════════════════════════════════════════
// 潮汐（TIDE）设置页绘制
// 契约 §4⑥：去卡片通栏 + 38px 液位滑块 + 锐利双格开关 + 红屏二次确认。
// 只换绘制原语，kRows / rowTop / hitTest / 滚动与滑块坐标换算全部复用，
// 保证两种主题下手感和命中完全一致。
// ══════════════════════════════════════════════════════════════════════

static ui::themes::SettingsDrawCtx buildDrawCtx(const NovaSettings& cfg) {
  return ui::themes::SettingsDrawCtx{
    &cfg,
    s_scrollY, s_openRow, s_openFrac, s_closeRow, s_closeFrac,
    s_dragRow, s_confirmRow, s_knobRow, s_knobScale,
    s_sliderAnimRow, s_sliderShownVal,
    s_toggleAnimActive, s_toggleT, &s_viewOx, &s_viewOy,
  };
}

static void syncVisibilityAndScroll(const NovaSettings& cfg) {
  if (s_openRow >= 0 && !rowVisible(cfg, kRows[s_openRow].id)) {
    s_openRow = -1;
    s_openFrac = 0.0f;
    s_animActive = false;
  }
  if (!s_scrollTouchActive && !s_flinging && !s_bouncing && !s_scrollTween) {
    clampScroll();
  }
}

void pageSettingsDrawList(NovaCanvas& c, const NovaState& st, const NovaSettings& cfg) {
  syncVisibilityAndScroll(cfg);
  ui::themes::settingsOps(ui::activeTheme()).drawList(c, st, cfg, buildDrawCtx(cfg));
}

void pageSettingsDraw(NovaCanvas& c, const NovaState& st, const NovaSettings& cfg) {
  syncVisibilityAndScroll(cfg);
  ui::themes::settingsOps(ui::activeTheme()).draw(c, st, cfg, buildDrawCtx(cfg));
}

UiAction pageSettingsTap(int16_t x, int16_t y, const NovaSettings& cfg) {
  s_scrollTouchActive = false;
  s_sampleCount = 0;
  if (ui::isClaudeTheme()) {   // 命中在「未偏移」坐标系里做，绘制时再叠加
    x = (int16_t)(x - s_viewOx);
    y = (int16_t)(y - s_viewOy);
  }

  // header：左上返回（覆盖 < 与「设置」标题）
  if (y <= hdrH()) {
    if (x < backTapW()) {
      resetTransientState(false);
      return UiAction{ UiAction::GO_PAGE, (int)UiPage::DETAIL };
    }
    return UiAction{};
  }

  const Hit h = hitTest(x, y);
  if (h.row < 0) return UiAction{};

  const RowDef& r = kRows[h.row];
  if (r.kind == RK_GROUP) return UiAction{};

  // 点别的行 → 取消待确认
  if (s_confirmRow >= 0 && s_confirmRow != h.row) s_confirmRow = -1;

  // --- 展开区留白：不误折叠 ---
  if (h.zone == 3) return UiAction{};

  // --- 展开区的选项 ---
  if (h.zone == 1) {
    const ChoiceSet& cs = kSets[r.set];
    s_closeRow = s_openRow;
    s_closeFrom = s_openFrac;
    s_closeFrac = s_openFrac;
    s_openRow = -1;
    s_openFrac = 0.0f;
    s_animStartMs = millis();
    s_animActive = (s_closeRow >= 0);
    const float maxAfter = targetMaxScrollF();
    if (s_scrollY > maxAfter) {
      s_scrollTween = true;
      s_scrollFrom = s_scrollY;
      s_scrollTo = maxAfter;
    } else {
      s_scrollTween = false;
    }
    return UiAction{ rowActionKind(r.id), (int)cs.values[h.opt] };
  }

  // --- 滑块：按下就交给 touch 处理，tap 不做事 ---
  if (h.zone == 2) return UiAction{};

  // --- 行主体 ---
  switch (r.kind) {
    case RK_CHOICE:
    case RK_SLIDER: {
      const int8_t prevOpen = s_openRow;
      const float  prevFrac = s_openFrac;
      if (prevOpen == h.row) {
        s_closeRow = prevOpen;
        s_closeFrom = prevFrac;
        s_closeFrac = prevFrac;
        s_openRow = -1;
        s_openFrac = 0.0f;
        s_animStartMs = millis();
        s_animActive = true;
        const float maxAfter = targetMaxScrollF();
        if (s_scrollY > maxAfter) {
          s_scrollTween = true;
          s_scrollFrom = s_scrollY;
          s_scrollTo = maxAfter;
        } else {
          s_scrollTween = false;
        }
      } else {
        float desiredScroll = s_scrollY;
        // 若此前展开的行在当前点击行上方，收起它会让下方行上移；
        // 用目标 scrollY 同步回退这段高度差，让被点行留在原处不跳动。
        if (prevOpen >= 0 && prevOpen < h.row) {
          desiredScroll -= (float)fullExtraH((uint8_t)prevOpen) * prevFrac;
        }
        s_closeRow = prevOpen;
        s_closeFrom = prevFrac;
        s_closeFrac = prevFrac;
        s_openRow = h.row;
        s_openFrom = (h.row == s_closeRow) ? s_closeFrac : 0.0f;
        s_openFrac = s_openFrom;
        if (s_closeRow == h.row) {
          s_closeRow = -1;
          s_closeFrac = 0.0f;
        }
        s_animStartMs = millis();
        s_animActive = true;
        if (r.kind == RK_SLIDER) {
          s_sliderAnimRow = h.row;
          s_sliderShownVal = (float)rowValue(cfg, r.id);
          s_sliderSettling = false;
          s_sliderPrevMs = s_animStartMs;
        }
        const float targetY = visibleScrollForTargetRow(s_openRow, desiredScroll);
        if (fabsf(targetY - s_scrollY) >= 0.5f) {
          s_scrollTween = true;
          s_scrollFrom = s_scrollY;
          s_scrollTo = targetY;
        } else {
          s_scrollTween = false;
        }
      }
      // value=2：只重绘并播轻提示音，不走 FADE 转场。
      return UiAction{ UiAction::SETTINGS_REDRAW, 2 };
    }

    case RK_TOGGLE:
      s_toggleFrom[h.row] = s_toggleAnimActive[h.row] ? (1.0f - s_toggleT[h.row]) : 0.0f;
      s_toggleT[h.row] = s_toggleFrom[h.row];
      s_toggleAnimStartMs[h.row] = millis();
      s_toggleAnimActive[h.row] = true;
      return UiAction{ rowActionKind(r.id), rowValue(cfg, r.id) ? 0 : 1 };

    case RK_ACT: {
      const UiAction::Kind kind = rowActionKind(r.id);
      const bool dangerous = (kind == UiAction::REPROVISION || kind == UiAction::RESTORE_DEFAULTS);
      if (dangerous) {
        if (s_confirmRow == h.row) {
          s_confirmRow = -1;
          return UiAction{ kind, 0 };
        }
        s_confirmRow = h.row;
        s_confirmAtMs = millis();
        return UiAction{ UiAction::SETTINGS_REDRAW, 2 };
      }
      return UiAction{ kind, 0 };
    }
    default:
      return UiAction{};
  }
}

bool pageSettingsHitRect(int16_t x, int16_t y, const NovaState&, const NovaSettings&,
                         ui::Rect* out) {
  if (!out) return false;
  if (ui::isClaudeTheme()) {
    x = (int16_t)(x - s_viewOx);
    y = (int16_t)(y - s_viewOy);
  }
  if (y <= hdrH()) return false;
  const Hit h = hitTest(x, y);
  if (h.row < 0) return false;
  if (kRows[h.row].kind == RK_GROUP) return false;
  if (h.zone == 2 || h.zone == 3) return false;

  const int16_t lTop = listTop();
  const int16_t scrollPx = (int16_t)lroundf(s_scrollY);
  ui::Rect r{ 0, 0, 0, 0 };
  if (h.zone == 1) {
    const int16_t rTop = (int16_t)(lTop - scrollPx + rowTop((uint8_t)h.row));
    r = ui::isClaudeTheme() ? pillRectBase(rTop, kRows[h.row].set, h.opt)
                            : choicePillRect(rTop, kRows[h.row].set, h.opt);
  } else {
    const int16_t rTop = (int16_t)(lTop - scrollPx + rowTop((uint8_t)h.row));
    r = ui::Rect{ (int16_t)(CARD_X + 2), (int16_t)(rTop + 2),
                  (int16_t)(CARD_W - 4), (int16_t)(ROW_H - 4) };
  }

  int16_t y0 = r.y < lTop ? lTop : r.y;
  int16_t y1 = (int16_t)(r.y + r.h);
  if (y1 > UI_H) y1 = UI_H;
  if (y1 <= y0) return false;
  if (ui::isClaudeTheme()) {
    // 松手高亮用的是屏幕坐标：把偏移加回去
    r.x = (int16_t)(r.x + s_viewOx);
    y0 = (int16_t)(y0 + s_viewOy);
    y1 = (int16_t)(y1 + s_viewOy);
  }
  *out = ui::Rect{ r.x, y0, r.w, (int16_t)(y1 - y0) };
  return true;
}

bool pageSettingsScrollBy(int16_t dy) {
  if (dy == 0) return false;
  s_flinging = false;
  s_bouncing = false;
  s_flingVel = 0.0f;
  s_scrollTween = false;
  const float before = s_scrollY;
  s_scrollY += (float)dy;
  clampScroll();
  if (s_scrollY != before) {
    s_confirmRow = -1;
    return true;
  }
  return false;
}

bool pageSettingsTouchDown(int16_t x, int16_t y, uint32_t nowMs) {
  s_flinging = false;
  s_bouncing = false;
  s_flingVel = 0.0f;
  s_scrollTween = false;
  if (ui::isClaudeTheme()) {
    x = (int16_t)(x - s_viewOx);
    y = (int16_t)(y - s_viewOy);
  }

  const Hit h = hitTest(x, y);
  if (h.row >= 0 && h.zone == 2) {
    s_confirmRow = -1;
    s_dragRow = h.row;
    s_scrollTouchActive = false;
    const uint32_t grabMs = millis();
    if (s_sliderAnimRow != h.row) {
      s_sliderAnimRow = h.row;
      s_sliderShownVal = (float)rowValue(settingsGet(), kRows[h.row].id);
      s_sliderPrevMs = grabMs;
    }
    s_knobRow = h.row;
    s_knobPhase = KnobScalePhase::GROW;
    s_knobStartMs = grabMs;
    s_knobScaleFrom = s_knobScale;
    applySliderX(x);
    return true;
  }

  s_scrollTouchActive = true;
  s_lastTouchY = y;
  s_sampleCount = 1;
  s_samples[0] = { y, nowMs };
  return false;
}

bool pageSettingsTouchMove(int16_t x, int16_t, uint32_t) {
  if (s_dragRow < 0) return false;
  if (ui::isClaudeTheme()) x = (int16_t)(x - s_viewOx);
  applySliderX(x);
  return true;
}

UiAction pageSettingsTouchUp(uint32_t) {
  if (s_dragRow < 0) return UiAction{};
  const uint8_t id = kRows[s_dragRow].id;
  const uint16_t v = rowValue(settingsGet(), id);
  s_knobRow = s_dragRow;
  s_knobPhase = KnobScalePhase::SHRINK;
  s_knobStartMs = millis();
  s_knobScaleFrom = s_knobScale;
  s_dragRow = -1;
  return UiAction{ rowActionKind(id), (int)v };
}

bool pageSettingsScrollTouchMove(int16_t y, uint32_t nowMs) {
  if (ui::isClaudeTheme()) y = (int16_t)(y - s_viewOy);
  if (!s_scrollTouchActive) {
    s_scrollTouchActive = true;
    s_lastTouchY = y;
    s_sampleCount = 1;
    s_samples[0] = { y, nowMs };
    return false;
  }

  const int16_t dy = (int16_t)(y - s_lastTouchY);
  s_lastTouchY = y;

  if (s_sampleCount == 0 ||
      nowMs != s_samples[s_sampleCount - 1].ms ||
      y != s_samples[s_sampleCount - 1].y) {
    if (s_sampleCount < 3) {
      s_samples[s_sampleCount++] = { y, nowMs };
    } else {
      s_samples[0] = s_samples[1];
      s_samples[1] = s_samples[2];
      s_samples[2] = { y, nowMs };
    }
  }

  const float maxS = maxScrollF();
  const float prev = s_scrollY;
  float next = prev;
  float remaining = -(float)dy;

  if (remaining != 0.0f) {
    if (next < 0.0f) {
      if (remaining > 0.0f) {
        const float fingerToZero = -next / OVERSCROLL_DAMP;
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
        const float fingerToMax = (next - maxS) / OVERSCROLL_DAMP;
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
      const float cand = next + remaining;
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
  s_confirmRow = -1;
  return true;
}

void pageSettingsScrollTouchUp(uint32_t nowMs) {
  s_scrollTouchActive = false;
  const float maxS = maxScrollF();
  if (s_scrollY < 0.0f) {
    startBounce(0.0f, nowMs);
    s_sampleCount = 0;
    return;
  }
  if (s_scrollY > maxS) {
    startBounce(maxS, nowMs);
    s_sampleCount = 0;
    return;
  }

  if (s_sampleCount >= 2) {
    const TouchSample& first = s_samples[0];
    const TouchSample& last  = s_samples[s_sampleCount - 1];
    const int32_t staleMs = (int32_t)(nowMs - last.ms);
    const int32_t dtMs    = (int32_t)(last.ms - first.ms);
    if (staleMs <= 100 && dtMs > 0 && dtMs <= 200) {
      float v = ((float)(first.y - last.y) / (float)dtMs) * 16.67f;
      if (v > 80.0f) v = 80.0f;
      if (v < -80.0f) v = -80.0f;
      if (fabsf(v) >= FLING_STOP_V) {
        s_flinging = true;
        s_flingVel = v;
        s_lastTickMs = nowMs;
      }
    }
  }
  s_sampleCount = 0;
}

void pageSettingsScrollCancel() {
  s_scrollTouchActive = false;
  s_sampleCount = 0;
}
