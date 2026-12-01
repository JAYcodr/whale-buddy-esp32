#include "app/perf_scene.h"

#include <stdio.h>
#include <string.h>

#include "app/serial_cmd.h"
#include "model/settings.h"
#include "model/state.h"
#include "ui/canvas.h"
#include "ui/nav.h"
#include "ui/pages.h"
#include "ui/theme.h"

namespace app {
namespace perfscene {

namespace {

constexpr uint16_t kGestureGapMs = 1200;  // 一次 fling 大约 1s 收尾，间隔重放保持「在动」
constexpr uint16_t kSweepGapMs   = 700;   // 额度扫光本身 650ms

uint32_t s_lastGestureMs = 0;

// 审批浮层：直接写 NovaState（apGen++ 会让主循环走一次和真审批相同的弹出转场）。
// 只影响渲染路径，不产生 decision 上行。
void clearApproval() {
  novaStateWithLock([](NovaState& st) {
    if (!st.approval.active) return;
    st.approval.active = false;
    st.approval.gen++;
  });
}

void injectApproval(uint32_t nowMs) {
  novaStateWithLock([nowMs](NovaState& st) {
    snprintf(st.approval.id, sizeof(st.approval.id), "%s", "perfrec");
    snprintf(st.approval.tool, sizeof(st.approval.tool), "%s", "bash");
    snprintf(st.approval.reason, sizeof(st.approval.reason), "%s", "性能记录：审批浮层采样");
    st.approval.ttlMs = 120000;
    st.approval.arrivedMs = nowMs;
    st.approval.active = true;
    st.approval.gen++;
  });
}

// 手势按页分派：额度页走扫光（不点卡、不发 sync），列表页走纵向滑动。
void injectGesture(uint8_t page, uint32_t nowMs) {
  const int16_t cx = (int16_t)(UI_W / 2);
  switch (page) {
    case perf::PAGE_QUOTA:
      pageQuotaDebugSweep(nowMs);
      break;
    case perf::PAGE_RANK:
      g_gestureInj.startSwipe(cx, (int16_t)(UI_H - 70), cx, (int16_t)(UI_H - 250), 240u, nowMs);
      break;
    case perf::PAGE_SETTINGS:
      g_gestureInj.startSwipe(cx, (int16_t)(UI_H - 90), cx, (int16_t)(UI_H - 260), 240u, nowMs);
      break;
    case perf::PAGE_CHAT:
      g_gestureInj.startSwipe(cx, (int16_t)(UI_H - 110), cx, (int16_t)(UI_H - 270), 240u, nowMs);
      break;
    default:
      break;
  }
}

}  // namespace

void apply(const perf::Step& p, uint32_t nowMs, UiNav& nav, bool& needFull) {
  // 主题 / 浅色 / 电源档：只改内存设置。整轮几百次切换，不能每次都擦 NVS。
  settingsMut().uiTheme      = p.theme;
  settingsMut().claudeLight  = (p.light != 0);
  settingsMut().powerProfile = (PowerProfile)p.power;
  nav.applyTheme((ui::UiTheme)p.theme, nowMs);

  if (p.scene != perf::SC_APPROVAL) clearApproval();
  if (p.scene != perf::SC_PET) pageHomeSetDemoOverride(-1);

  if (p.page != perf::PAGE_NONE) {
    if (p.page == (uint8_t)UiPage::SETTINGS) pageSettingsSetTab(p.tab);
    nav.switchPage((UiPage)p.page, nowMs);
    if (p.page != (uint8_t)UiPage::HOME) {
      novaStateWithLock([](NovaState& st) { st.live.dockExpanded = false; });
    }
    needFull = true;
  }

  switch (p.scene) {
    case perf::SC_IDLE:
      // 从上一格的滑动惯性里退出来，否则「静止格」会继续以 60fps 目标在动
      pageRankResetScroll();
      pageChatScrollCancel();
      pageSettingsCancelDrag();
      break;
    case perf::SC_PET:
      pageHomeSetDemoOverride((int)p.prompt);
      break;
    case perf::SC_TRANS:
      // 走真实转场：input_router 消费这两个变量后调 playTransition(SLIDE_LEFT)。
      g_pendingTransPage = (int8_t)p.prompt;
      g_pendingTransDir  = 1;
      break;
    case perf::SC_GESTURE:
      injectGesture(p.page, nowMs);
      s_lastGestureMs = nowMs;
      break;
    case perf::SC_AOD_IN:
      g_aodForceReq = 1;
      break;
    case perf::SC_AOD_OUT:
      g_aodForceReq = 0;
      break;
    case perf::SC_APPROVAL:
      injectApproval(nowMs);
      break;
    default:
      break;
  }
}

void keepAlive(const perf::Step& p, uint32_t nowMs) {
  if (p.scene != perf::SC_GESTURE) return;
  const uint16_t gap = (p.page == perf::PAGE_QUOTA) ? kSweepGapMs : kGestureGapMs;
  if ((uint32_t)(nowMs - s_lastGestureMs) < gap) return;
  s_lastGestureMs = nowMs;
  injectGesture(p.page, nowMs);
}

void resetOverrides(uint32_t nowMs, UiNav& nav, bool& needFull) {
  clearApproval();
  pageHomeSetDemoOverride(-1);
  g_aodForceReq = 0;
  nav.switchPage(UiPage::HOME, nowMs);
  needFull = true;
}

}  // namespace perfscene
}  // namespace app
