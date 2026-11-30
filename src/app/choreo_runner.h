#pragma once

#include <stdint.h>

#include "anim/nva.h"
#include "model/settings.h"
#include "model/state.h"

namespace app {

struct PowerFsm;

// 管理宠物动作编排、工作插曲、闲置后台池与 anim_arbiter 仲裁。
struct ChoreoRunner {
  bool       clickAnimActive        = false;
  NvaAnimKey clickAnimKey           = NvaAnimKey::CLICK;
  uint32_t   clickSafetyEndMs       = 0;
  uint32_t   lastTapVoiceMs         = 0;
  uint8_t    tapVoiceIdx            = 0;

  bool       oneShotActive          = false;
  uint32_t   oneShotSafetyEndMs     = 0;
  NvaAnimKey oneShotKey             = NvaAnimKey::SUCCESS;

  NvaAnimKey bgAutoKey              = NvaAnimKey::IDLE;
  NvaAnimKey bgLastNonIdle          = NvaAnimKey::QUOTA;
  uint8_t    bgPoolCursor           = 0;
  uint32_t   bgNextSwitchCycle      = 1;
  bool       wasInBgPool            = false;
  bool       bgResumePending        = false;
  uint64_t   lastWakeTokenTotal     = 0;

  NvaAnimKey heldWorkKey            = NvaAnimKey::THINKING;
  uint32_t   lastWorkSwitchMs       = 0;
  uint32_t   toolFreshUntilMs       = 0;
  char       lastSeenTool[24]       = "";
  uint32_t   lastWorkStateGen       = 0;

  uint32_t   nextInterludeMs        = 0;
  bool       workInterludeActive    = false;
  NvaAnimKey workInterludeKey       = NvaAnimKey::STRETCH;
  NvaAnimKey lastInterludeKey       = NvaAnimKey::COUNT;
  uint32_t   workInterludeStartCycle = 0;
  uint32_t   workInterludeEndMs     = 0;
  uint8_t    workInterludeCursor    = 0;
  uint64_t   lastWorkTokenTotal     = 0;

  uint8_t    lastAnimReason         = 0;
  uint32_t   decBusyUs              = 0;
  uint32_t   lastDecBusyUs          = 0;

  void init(uint8_t rtcCursor) { bgPoolCursor = rtcCursor; }
  void clearTransient() {
    clickAnimActive = false;
    oneShotActive = false;
    workInterludeActive = false;
  }

  // 返回本帧是否需要解码驱动，以及更新 RTC 书签游标。
  bool step(uint32_t nowMs, const NovaState& st, const NovaSettings& cfg,
            const PowerFsm& pwr, bool usbPresent, uint32_t frame,
            uint8_t& rtcPoolCursor);
};

}  // namespace app
