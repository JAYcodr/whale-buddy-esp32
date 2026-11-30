#pragma once

#include <stdint.h>

#include "model/settings.h"
#include "model/state.h"
#include "ui/pages.h"
#include "ui/transition.h"

class UiNav;

namespace app {

struct ChoreoRunner;
struct PowerFsm;
struct RenderLoop;

using PlayTransitionFn = void (*)(void* ctx, TransKind kind, uint32_t ms,
                                  const TransPillOpts* pills);

struct ActionCtx {
  UiNav&              nav;
  NovaState&          st;
  const NovaSettings& cfg;
  PowerFsm&           pwr;
  ChoreoRunner&       choreo;
  RenderLoop&         rl;
  bool&               settingsGrab;
  uint32_t&           lastApGen;
  bool&               wasApprovalActive;
  uint32_t            nowMs;
  void*               transCtx;
  PlayTransitionFn    playTransition;
};

const TransPillOpts* makeSlidePillOpts(UiPage fromP, UiPage toP, uint8_t burnInStep,
                                       TransPillOpts* out);
void confirmAndSendChatDraft(ActionCtx& ctx, const char* mode);
void handleAction(ActionCtx& ctx, const UiAction& act, int slideDir = 0, int swipeOrigin = -1);

}  // namespace app
