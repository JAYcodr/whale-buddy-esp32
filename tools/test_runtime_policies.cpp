// 主机单测：覆盖 frame_policy.h、anim_arbiter.h、flight_recorder.h、gesture_injector.h。
// 将 HANDOFF.md / ARCHITECTURE.md 的核心不变量（防局部重绘覆盖浮层、静态页降帧、
// 10 级动作优先级、环形录制边界与手势插值）固化成自动化回归门禁。

#include "model/anim_arbiter.h"
#include "model/flight_recorder.h"
#include "model/frame_policy.h"
#include "model/gesture_injector.h"
#include "model/swipe_pager.h"

#include <cstdio>

namespace {

int g_checks = 0;
int g_failed = 0;

void check(bool cond, const char* msg) {
  g_checks++;
  if (!cond) {
    g_failed++;
    std::printf("FAIL: %s\n", msg);
  }
}

void testDfsPolicy() {
  using namespace frame_policy;

  // AOD 恒 80MHz（哪怕插电、灵动档或审批中）
  {
    DfsInput in{};
    in.aodActive = true;
    in.usbPresent = true;
    in.powerProfile = PWR_LIVELY;
    check(decideCpuMhz(in) == 80u, "AOD always forces 80MHz");
  }
  // LONG_BATT：审批 160MHz，熄屏 80MHz，常规 80MHz
  {
    DfsInput in{};
    in.powerProfile = PWR_LONG_BATT;
    in.approvalActive = true;
    check(decideCpuMhz(in) == 160u, "LONG_BATT approval boosts to 160MHz");
    in.screenOff = true;
    check(decideCpuMhz(in) == 80u, "LONG_BATT screenOff drops to 80MHz");
    in.screenOff = false;
    in.approvalActive = false;
    check(decideCpuMhz(in) == 80u, "LONG_BATT idle stays at 80MHz");
  }
  // ADAPTIVE：电池无活跃需求降 80，有活跃需求或插电拉 240
  {
    DfsInput in{};
    in.powerProfile = PWR_ADAPTIVE;
    in.usbPresent = false;
    in.activeDemand = false;
    check(decideCpuMhz(in) == 80u, "ADAPTIVE battery idle -> 80MHz");
    in.activeDemand = true;
    check(decideCpuMhz(in) == 240u, "ADAPTIVE battery active -> 240MHz");
    in.activeDemand = false;
    in.usbPresent = true;
    check(decideCpuMhz(in) == 240u, "ADAPTIVE USB -> 240MHz");
    in.dimmedForNap = true;
    check(decideCpuMhz(in) == 80u, "ADAPTIVE dimmedForNap -> 80MHz");
  }
  // LIVELY 恒 240（非 AOD）
  {
    DfsInput in{};
    in.powerProfile = PWR_LIVELY;
    check(decideCpuMhz(in) == 240u, "LIVELY non-AOD -> 240MHz");
  }
}

void testFramePolicyInvariants() {
  using namespace frame_policy;

  // 1. 异常详情浮层展开时，HOME 严禁走 animPage 局部重绘（防止宠物压盖浮层）
  {
    FramePolicyInput in{};
    in.page = PAGE_HOME;
    in.baseFps = 60;
    check(decideFramePolicy(in).animPage, "HOME normal enables animPage");
    in.homeDockErrOverlay = true;
    const auto r = decideFramePolicy(in);
    check(!r.animPage && r.targetFps == 10u,
          "HOME dock error overlay disables animPage and drops to 10fps");
  }

  // 2. AOD / 审批 / AP 配网期间严禁一切页面局部重绘（防表盘上冒出鱼群或舞台）
  {
    FramePolicyInput in{};
    in.page = PAGE_TOKENS;
    in.tokensWantAnim = true;
    in.baseFps = 60;
    check(decideFramePolicy(in).tokensAnim && decideFramePolicy(in).targetFps == 30u,
          "TOKENS animating caps targetFps at 30");

    in.aodActive = true;
    in.aodAnimate = true;
    in.usbPresent = true;
    auto r = decideFramePolicy(in);
    check(!r.tokensPage && !r.tokensAnim && !r.animPage && r.targetFps == 5u,
          "AOD blocks tokensAnim and runs at 5fps on USB");

    in.usbPresent = false;
    check(decideFramePolicy(in).targetFps == 2u, "AOD animated runs at 2fps on battery");
    in.aodAnimate = false;
    check(decideFramePolicy(in).targetFps == 4u, "AOD frozen runs at 4fps");

    in.aodActive = false;
    in.approvalActive = true;
    r = decideFramePolicy(in);
    check(!r.tokensAnim && !r.animPage && !r.p4Anim && r.targetFps == 30u,
          "approval overlay blocks partial redraws and holds 30fps");

    in.approvalActive = false;
    in.wifiApMode = true;
    r = decideFramePolicy(in);
    check(!r.tokensPage && !r.animPage && !r.p4Page,
          "wifiApMode blocks all page partial redraws");
  }

  // 3. 静态页无交互时必须回落 10fps；交互时拉 60fps；P4 扫光 30fps / 心跳 10fps
  {
    FramePolicyInput in{};
    in.page = PAGE_QUOTA;
    in.isClaudeTheme = true;
    check(decideFramePolicy(in).targetFps == 10u, "static QUOTA idles at 10fps");
    in.p4WantAnim = true;
    check(decideFramePolicy(in).p4Anim && decideFramePolicy(in).targetFps == 30u,
          "QUOTA sweep runs at 30fps");
    in.page = PAGE_DETAIL;
    check(decideFramePolicy(in).p4Anim && decideFramePolicy(in).targetFps == 10u,
          "DETAIL pulse runs at 10fps");
    in.p4WantAnim = false;
    in.interactive = true;
    check(decideFramePolicy(in).targetFps == 60u, "interactive boosts static page to 60fps");
  }

  // 4. 熄屏/暗屏恒 5fps；nvaSwitching 让出 6ms，animPage 让出 3ms
  {
    FramePolicyInput in{};
    in.page = PAGE_HOME;
    in.baseFps = 60;
    check(decideFramePolicy(in).minYieldMs == 3u, "animPage yields 3ms for decoder");
    in.nvaSwitching = true;
    check(decideFramePolicy(in).minYieldMs == 6u, "nvaSwitching yields 6ms");
    in.screenOff = true;
    check(decideFramePolicy(in).targetFps == 5u, "screenOff drops to 5fps");
  }
}

void testAnimArbiterPriorities() {
  using namespace anim_arbiter;

  // 全开输入，逐级剥离以验证 1..10 级严格顺序。
  ArbiterInput in{};
  in.aodActive = true;
  in.approvalActive = true;
  in.waitCount = 1;
  in.demoIdx = (int)NvaAnimKey::BUBBLE;
  in.clickAnimActive = true;
  in.clickAnimKey = NvaAnimKey::CLICK_ANGRY;
  in.oneShotActive = true;
  in.oneShotKey = NvaAnimKey::SUCCESS;
  in.runCount = 1;
  in.workInterludeActive = true;
  in.workInterludeKey = NvaAnimKey::EAT_TOKEN;
  in.heldWorkKey = NvaAnimKey::CODING;
  in.isWalking = true;
  in.isRunning = true;
  in.retireYawn = true;
  in.retireSleep = true;
  in.choreoAnim = (int)NvaAnimKey::HUM;
  in.bgAutoKey = NvaAnimKey::STRETCH;

  // #1 AOD 锁定：严禁 apply
  auto d = decidePetAnim(in);
  check(!d.apply && d.reason == AnimReason::AOD_LOCKED, "P1: AOD forbids nvaSetState");

  // #2 审批/等待：强制 WAITING 并清除点击与一次性动画
  in.aodActive = false;
  d = decidePetAnim(in);
  check(d.apply && d.key == NvaAnimKey::WAITING && d.clearClick && d.clearOneShot &&
        d.reason == AnimReason::APPROVAL_OR_WAIT,
        "P2: approval/wait overrides click & oneshot with WAITING");

  // #3 Demo 预览
  in.approvalActive = false;
  in.waitCount = 0;
  d = decidePetAnim(in);
  check(d.apply && d.key == NvaAnimKey::BUBBLE && d.clearClick && d.reason == AnimReason::DEMO,
        "P3: demo overrides click/work");

  // #4 点击动画（once=true）
  in.demoIdx = -1;
  d = decidePetAnim(in);
  check(d.apply && d.key == NvaAnimKey::CLICK_ANGRY && d.once && d.reason == AnimReason::CLICK,
        "P4: click animation beats oneshot/work");

  // #5 一次性动画（SUCCESS/ERROR/WAKE_UP）
  in.clickAnimActive = false;
  d = decidePetAnim(in);
  check(d.apply && d.key == NvaAnimKey::SUCCESS && d.once && d.reason == AnimReason::ONESHOT,
        "P5: oneshot beats work");

  // #6a 工作插曲
  in.oneShotActive = false;
  d = decidePetAnim(in);
  check(d.apply && d.key == NvaAnimKey::EAT_TOKEN && d.reason == AnimReason::WORK_INTERLUDE,
        "P6a: work interlude beats heldWorkKey");

  // #6b 工具工作态
  in.workInterludeActive = false;
  d = decidePetAnim(in);
  check(d.apply && d.key == NvaAnimKey::CODING && d.reason == AnimReason::WORK_TOOL,
        "P6b: heldWorkKey beats walking/sleep/choreo");

  // #7 行走/小跑
  in.runCount = 0;
  d = decidePetAnim(in);
  check(d.apply && d.key == NvaAnimKey::HAPPY_RUN && d.reason == AnimReason::WALK_RUN,
        "P7: running selects HAPPY_RUN");
  in.isRunning = false;
  d = decidePetAnim(in);
  check(d.apply && d.key == NvaAnimKey::CRAB_WALK && d.reason == AnimReason::WALK_RUN,
        "P7: walking selects CRAB_WALK");

  // #8 哈欠/入睡 必须压过 choreo
  in.isWalking = false;
  d = decidePetAnim(in);
  check(d.apply && d.key == NvaAnimKey::YAWN && d.once && d.reason == AnimReason::RETIRE_YAWN,
        "P8a: retire YAWN beats choreo");
  in.retireYawn = false;
  d = decidePetAnim(in);
  check(d.apply && d.key == NvaAnimKey::SLEEP && d.reason == AnimReason::RETIRE_SLEEP,
        "P8b: retire SLEEP beats choreo");

  // #9 导演剧本
  in.retireSleep = false;
  d = decidePetAnim(in);
  check(d.apply && d.key == NvaAnimKey::HUM && !d.enteredBgPool && d.reason == AnimReason::CHOREO,
        "P9: choreo beats bgPool");

  // #10 背景巡游池
  in.choreoAnim = -1;
  d = decidePetAnim(in);
  check(d.apply && d.key == NvaAnimKey::STRETCH && d.enteredBgPool && d.reason == AnimReason::BG_POOL,
        "P10: fallback enters bgPool");
}

void testFlightRecorder() {
  diag::FlightRecorder<4> rec;
  rec.start(1000000ull, 500u);
  check(rec.isRecording() && !rec.isReadyToDump(), "recorder starts active");

  for (uint32_t i = 0; i < 4; i++) {
    diag::FlightSample s{};
    s.drawPushUs = 8000u + i * 1000u;
    s.brtRaw = (uint8_t)(200u - i * 40u);
    s.branch = (uint8_t)diag::FrameBranch::HOME_STAGE;
    rec.record(1000000ull + (uint64_t)i * 16600ull, s);
  }
  // 写满 4 条自动停止并置 readyToDump
  check(!rec.isRecording() && rec.isReadyToDump() && rec.count() == 4,
        "recorder auto-stops when buffer fills");
  check(rec.at(0).tUs == 0u && rec.at(3).tUs == 49800u && rec.at(3).brtRaw == 80u,
        "recorder timestamps and backlight values match");
  rec.markDumped();
  check(!rec.isReadyToDump() && rec.count() == 0, "markDumped resets count");

  // 到时停录测试
  rec.start(2000000ull, 200u);
  diag::FlightSample s{};
  rec.record(2050000ull, s);
  check(!rec.pollDone(2100000ull), "not done before durMs");
  check(rec.pollDone(2250000ull) && !rec.isRecording() && rec.count() == 1,
        "pollDone stops recording after durMs");
}

void testGestureInjector() {
  diag::GestureInjector inj;
  inj.startSwipe(320, 220, 40, 220, 160, 1000);
  check(inj.active(), "swipe starts active");

  diag::InjTouchEvent ev{};
  check(inj.poll(1000, &ev) && ev.type == diag::InjEvtType::TOUCH_DOWN && ev.x == 320,
        "first event is TOUCH_DOWN at start");
  // 未满 16ms 不重复发 MOVE
  check(!inj.poll(1008, &ev), "throttles MOVE below 16ms");
  // 中点 t=1080（进度 50%）应落到 x=180
  check(inj.poll(1080, &ev) && ev.type == diag::InjEvtType::TOUCH_MOVE && ev.x == 180 && ev.y == 220,
        "midpoint MOVE interpolates linearly");
  // 终点 t=1160 发 TOUCH_UP 并结束
  check(inj.poll(1160, &ev) && ev.type == diag::InjEvtType::TOUCH_UP && ev.x == 40 && !inj.active(),
        "final event is TOUCH_UP at destination");

  // hold + 上滑取消：停留 500ms 坐标不动，随后 100ms 上滑 80px
  inj.startHold(184, 400, 500, 184, 320, 100, 2000);
  check(inj.poll(2000, &ev) && ev.type == diag::InjEvtType::TOUCH_DOWN && ev.y == 400,
        "hold starts with TOUCH_DOWN");
  check(inj.poll(2300, &ev) && ev.type == diag::InjEvtType::TOUCH_MOVE && ev.y == 400,
        "hold keeps finger steady during hold phase");
  check(inj.poll(2550, &ev) && ev.type == diag::InjEvtType::TOUCH_MOVE && ev.y == 360,
        "hold slides upward during release-cancel move phase");
  check(inj.poll(2600, &ev) && ev.type == diag::InjEvtType::TOUCH_UP && ev.y == 320 && !inj.active(),
        "hold finishes with TOUCH_UP at cancel target");
}

void testSwipePager() {
  using namespace swipe_pager;
  Config cfg{};
  cfg.pageW = 368;

  // 1. 死区内不启动；越过横向死区后 1:1 跟手
  Pager p;
  uint64_t t = 1000000ull;
  check(!p.onMove(205, 200, 200, 200, 1, t, cfg), "below threshold stays IDLE");
  check(!p.isActive(), "pager remains IDLE");
  t += 10000ull;
  check(p.onMove(185, 202, 200, 200, 1, t, cfg), "crosses horizontal threshold");
  check(p.isDragging() && p.targetDir() == -1 && p.targetRingIdx(6) == 2,
        "left swipe targets next ring page");
  check(p.offsetPx() == -15.0f, "initial offset equals dx");

  // 2. 慢拖不过半并在原地停住松手 -> 回弹原页
  t += 20000ull;
  p.onMove(100, 202, 200, 200, 1, t, cfg);  // offset = -100 (< 184)
  t += 120000ull;                            // 停顿 > velStaleUs
  p.onUp(t, cfg);
  check(p.isSettling() && p.goalPx() == 0.0f, "slow drag <50% reverts to origin");
  SettleResult res = SettleResult::MOVING;
  for (int i = 0; i < 60 && res == SettleResult::MOVING; i++) {
    t += 16000ull;
    res = p.stepSettle(t, cfg);
  }
  check(res == SettleResult::REVERT_ORIGIN && !p.isActive() && p.offsetPx() == 0.0f,
        "spring settles back to origin cleanly");

  // 3. 慢拖过半松手 -> 吸附到下一页；且在收尾中途可再次按下“接住”
  p.reset();
  t = 2000000ull;
  p.onMove(185, 200, 200, 200, 5, t, cfg);  // originIdx = 5 (CHAT)
  t += 20000ull;
  p.onMove(0, 200, 200, 200, 5, t, cfg);    // offset = -200 (> 184)
  t += 120000ull;
  p.onUp(t, cfg);
  check(p.isSettling() && p.targetRingIdx(6) == 0, "ring wraps 5 -> 0 on left swipe");
  t += 16000ull;
  check(p.stepSettle(t, cfg) == SettleResult::MOVING, "settling moves toward goal");
  const float midOff = p.offsetPx();
  // 中途按下接住
  check(p.onDown(150, t) && p.isDragging() && fabsf(p.offsetPx() - midOff) < 0.01f,
        "touch down catches settling page without jump");
  // 再松手（过半）完成切页
  t += 120000ull;
  p.onUp(t, cfg);
  res = SettleResult::MOVING;
  for (int i = 0; i < 60 && res == SettleResult::MOVING; i++) {
    t += 16000ull;
    res = p.stepSettle(t, cfg);
  }
  check(res == SettleResult::COMMIT_TARGET && !p.isActive(), "settle commits target page");

  // 4. 轻甩（小位移高速度）-> 切页；右滑从 0 环绕到 5
  p.reset();
  t = 3000000ull;
  p.onMove(112, 200, 100, 200, 0, t, cfg);  // +12px 右滑
  t += 16000ull;
  p.onMove(140, 200, 100, 200, 0, t, cfg);  // +28px in 16ms -> ~1750 px/s
  p.onUp(t, cfg);
  check(p.isSettling() && p.goalPx() == 368.0f && p.targetRingIdx(6) == 5,
        "fling commits right swipe and wraps 0 -> 5");
}

}  // namespace

int main() {
  testDfsPolicy();
  testFramePolicyInvariants();
  testAnimArbiterPriorities();
  testFlightRecorder();
  testGestureInjector();
  testSwipePager();
  std::printf("%d checks, %d failed\n", g_checks, g_failed);
  return g_failed == 0 ? 0 : 1;
}
