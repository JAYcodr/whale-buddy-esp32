#pragma once
// 帧率、CPU DFS 与局部重绘互斥策略：纯逻辑、无 Arduino 依赖。
// 集中固化 HANDOFF.md / ARCHITECTURE.md §4.3 & §6 的硬不变量：
//   1. AOD / 审批浮层 / AP 配网期间严禁 animPage / tokensPage / p4Page 局部重绘；
//   2. 异常详情浮层展开时严禁 HOME 舞台局部重绘（否则宠物盖住浮层）；
//   3. 静态页无交互无动画时必须回落 10fps（防空转 60fps 耗电）；
//   4. AOD 期间恒 80MHz，熄屏/暗屏恒 5fps。

#include <stdint.h>

namespace frame_policy {

// 与 settings.h:PowerProfile 数值保持一致（0=ADAPTIVE, 1=LONG_BATT, 2=LIVELY）
enum PowerMode : uint8_t {
  PWR_ADAPTIVE  = 0,
  PWR_LONG_BATT = 1,
  PWR_LIVELY    = 2,
};

// 与 pages.h:UiPage 数值保持一致
enum PageId : uint8_t {
  PAGE_HOME     = 0,
  PAGE_QUOTA    = 1,
  PAGE_RANK     = 2,
  PAGE_DETAIL   = 3,
  PAGE_SETTINGS = 4,
  PAGE_TOKENS   = 5,
  PAGE_CHAT     = 6,
};

struct DfsInput {
  bool    aodActive      = false;
  bool    screenOff      = false;
  bool    dimmedForNap   = false;
  bool    approvalActive = false;
  bool    usbPresent     = false;
  bool    activeDemand   = false;
  uint8_t powerProfile   = PWR_ADAPTIVE;
};

inline uint32_t decideCpuMhz(const DfsInput& in) {
  if (in.aodActive) return 80u;
  if (in.powerProfile == PWR_LONG_BATT) {
    if (in.screenOff || in.dimmedForNap) return 80u;
    return in.approvalActive ? 160u : 80u;
  }
  if (in.powerProfile == PWR_ADAPTIVE) {
    if (in.screenOff || in.dimmedForNap || (!in.usbPresent && !in.activeDemand)) {
      return 80u;
    }
    return 240u;
  }
  return 240u;  // LIVELY
}

struct FramePolicyInput {
  uint8_t page               = PAGE_HOME;
  bool    isClaudeTheme      = true;
  bool    aodActive          = false;
  bool    aodFading          = false;
  bool    aodAnimate         = false;
  bool    approvalActive     = false;
  bool    wifiApMode         = false;
  bool    screenOff          = false;
  bool    dimmedForNap       = false;
  bool    homeDockErrOverlay = false;  // dockExpanded && turnError && errMsg[0]
  bool    tokensWantAnim     = false;  // pageTokensIsAnimating()
  bool    p4WantAnim         = false;  // pageQuota/Detail/ChatIsAnimating()
  bool    interactive        = false;  // 触摸/惯性/设置补间/按下高亮/AOD渐变/转场
  bool    usbPresent         = true;
  bool    nvaSwitching       = false;
  uint8_t baseFps            = 60;     // settingsEffectiveFps(usbPresent)
};

struct FramePolicyResult {
  bool     animPage   = false;
  bool     tokensPage = false;
  bool     tokensAnim = false;
  bool     p4Page     = false;
  bool     p4Anim     = false;
  uint8_t  targetFps  = 10;
  uint32_t minYieldMs = 1;
};

inline FramePolicyResult decideFramePolicy(const FramePolicyInput& in) {
  FramePolicyResult r{};
  const bool modalBlocked = in.aodActive || in.approvalActive || in.wifiApMode;

  r.animPage = !modalBlocked && (in.page == PAGE_HOME) && !in.homeDockErrOverlay;
  r.tokensPage = !modalBlocked && (in.page == PAGE_TOKENS);
  r.tokensAnim = r.tokensPage && in.tokensWantAnim;
  r.p4Page = !modalBlocked && in.isClaudeTheme &&
             (in.page == PAGE_QUOTA || in.page == PAGE_DETAIL || in.page == PAGE_CHAT);
  r.p4Anim = r.p4Page && in.p4WantAnim;

  const uint8_t tokensFps = (in.baseFps > 30u) ? 30u : in.baseFps;
  const uint8_t p4Fps = (in.page == PAGE_DETAIL) ? 10u : 30u;

  uint8_t fps = 10u;
  if (r.animPage) {
    fps = in.baseFps;
  } else if (r.tokensAnim) {
    fps = tokensFps;
  } else if (r.p4Anim) {
    fps = p4Fps;
  } else if (in.interactive) {
    fps = 60u;
  } else if (in.approvalActive) {
    fps = 30u;
  }

  if (in.screenOff || in.dimmedForNap) {
    fps = 5u;
  } else if (in.aodActive && !in.aodFading) {
    fps = in.aodAnimate ? (in.usbPresent ? 5u : 2u) : 4u;
  }

  r.targetFps = (fps == 0u) ? 1u : fps;
  r.minYieldMs = in.nvaSwitching ? 6u : (r.animPage ? 3u : 1u);
  return r;
}

}  // namespace frame_policy
