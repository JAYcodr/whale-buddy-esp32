#pragma once

#include <stdint.h>

#include "anim/nva.h"
#include "model/aod_policy.h"
#include "model/settings.h"
#include "model/state.h"

namespace app {

enum class AodFade : uint8_t {
  NONE = 0,
  ENTER_DIM,
  ENTER_RISE,
  EXIT_DIM,
  EXIT_RISE,
};

struct BrightCache {
  uint8_t  applied    = 255;
  uint16_t appliedRaw = 256;
  void invalidate() { applied = 255; appliedRaw = 256; }
};

struct AodStepIn {
  uint32_t            nowMs           = 0;
  uint32_t            lastInteractMs  = 0;
  const NovaSettings* cfg             = nullptr;
  const NovaState*    st              = nullptr;
  bool                usbPresent      = false;
  bool                onHomePage      = false;
  bool                nvaReady        = false;
  bool                walking         = false;
  NvaAnimKey          frontKey        = NvaAnimKey::IDLE;
  bool                nvaSwitching    = false;
  bool                oneShotActive   = false;
  bool                oneShotEnded    = false;
  uint32_t            loopCycles      = 0;
};

struct AodStepOut {
  bool       bookmarkAdvance = false;
  bool       enterYawnNow    = false;
  bool       applySleepPose  = false;
  bool       wokeFromAod     = false;
  NvaAnimKey wakeKey         = NvaAnimKey::WAKE_UP;
};

// 管理 AOD、翻扣暗屏、电池熄屏与背光渐变的统一状态机。
struct PowerFsm {
  static constexpr uint32_t kAodDimMs       = 250u;
  static constexpr uint32_t kAodEnterRiseMs = 250u;
  static constexpr uint32_t kAodExitRiseMs  = 180u;

  bool                  screenOff       = false;
  bool                  dimmedForNap    = false;
  bool                  aodActive       = false;
  bool                  prevAodActive   = false;
  bool                  aodForced       = false;
  uint32_t              aodEnterMs      = 0;
  NvaAnimKey            aodPoseApplied  = NvaAnimKey::COUNT;
  bool                  swallowTap      = false;
  aod::RetireMachine    retire;
  aod::RetireStepResult retireRes;
  AodFade               aodFade         = AodFade::NONE;
  uint32_t              aodFadeStartMs  = 0;
  uint8_t               aodFadeFromRaw  = 0;
  BrightCache           bright;

  bool isFading() const { return aodFade != AodFade::NONE; }
  uint8_t effBrightPct(const NovaSettings& cfg) const {
    return (bright.applied <= 100u) ? bright.applied : cfg.brightPct;
  }

  void applyBrightRaw(uint8_t raw, uint8_t effPct);
  uint8_t currentBrightRaw(const NovaSettings& cfg) const;

  void beginAodEnter(uint32_t nowMs, const NovaSettings& cfg, bool& needFull);
  void beginAodExit(uint32_t nowMs, const NovaSettings& cfg, bool clearForced,
                    bool urgent, bool& needFull);

  AodStepOut stepAod(const AodStepIn& in, uint32_t& lastInteractMs, bool& needFull);
  void stepBacklightAndSleep(uint32_t nowMs, const NovaSettings& cfg, const NovaState& st,
                             bool usbPresent, bool faceDown, uint32_t lastInteractMs,
                             bool& needFull);
};

}  // namespace app
