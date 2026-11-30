#pragma once

#include <stddef.h>
#include <stdint.h>

#include "model/frame_policy.h"
#include "model/settings.h"
#include "model/state.h"
#include "ui/canvas.h"
#include "ui/theme.h"

class UiNav;

namespace app {

struct PowerFsm;

enum class PressPhase : uint8_t { NONE, FADE_IN, HELD, FADE_OUT };

// 按下高亮状态 + 局部/全屏渲染推送调度。
struct RenderLoop {
  static constexpr uint32_t kPressInMs     = 60u;
  static constexpr uint32_t kPressOutMs    = 120u;
  static constexpr uint8_t  kPressMaxAlpha = 46u;  // +18% 亮度反馈

  PressPhase pressPhase     = PressPhase::NONE;
  uint32_t   pressStartMs   = 0;
  uint8_t    pressAlpha     = 0;
  uint8_t    pressFadeFrom  = 0;
  bool       pressNeedsPush = false;
  ui::Rect   pressedRect{ 0, 0, 0, 0 };
  uint16_t*  pressCleanBuf  = nullptr;
  size_t     pressCleanCap  = 0;

  bool     needFull         = true;
  bool     needRankList     = false;
  bool     needSettingsList = false;
  bool     needTokensSettle = false;
  bool     needTokensHud    = false;
  bool     wasTokensAnim    = false;

  uint32_t frame            = 0;
  uint32_t uiBusyUs         = 0;
  uint8_t  uiBusyPct        = 0;
  uint8_t  decBusyPct       = 0;
  uint32_t drawCount        = 0;
  uint32_t lastDrawMs       = 0;
  float    drawFps          = 0.0f;
  uint32_t fpsFrames        = 0;
  int64_t  fpsWindowStartUs = 0;
  float    curFps           = 0.0f;
  float    lastHomeFps      = 60.0f;
  uint32_t lastPushUs       = 0;
  int64_t  nextFrameAt      = 0;

  void init(int64_t nowUs);

  bool pressAnimating() const {
    return pressPhase == PressPhase::FADE_IN || pressPhase == PressPhase::FADE_OUT;
  }
  void cancelPress();
  void startPressIn(Arduino_Canvas* canvas, const ui::Rect& rawRect, uint32_t ms);
  void startPressOut(uint32_t ms);
  void tickPress(uint32_t nowMs, const PowerFsm& pwr);

  void stepAndYield(Arduino_Canvas* canvas, UiNav& nav, const NovaState& st,
                    const NovaSettings& cfg, const PowerFsm& pwr,
                    bool aodAnimate, bool interactive, bool usbPresent,
                    uint32_t nowMs, uint32_t curCpuMhz, uint8_t lastAnimReason,
                    uint32_t& decBusyUs);

 private:
  bool capturePressClean(Arduino_Canvas* canvas, const ui::Rect& r);
  void restorePressClean(Arduino_Canvas* canvas, const ui::Rect& r);
  void syncPressAfterDraw(Arduino_Canvas* canvas, const ui::Rect& drawnRect);
};

}  // namespace app
