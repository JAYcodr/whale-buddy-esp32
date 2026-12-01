#include "qrcode.h"
#include "ui/pages.h"
#include "anim/nva.h"
#include "model/pet_profile.h"
#include "model/aod_policy.h"
#include "ui/theme.h"
#include "ui/themes/home_shared.h"
#include "ui/themes/theme_ops.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef NOVA_HOST_SIM
#include <esp_attr.h>
#endif

namespace {

using namespace ui::themes::home_shared;

constexpr ui::Rect BTN_CANCEL_PORTAL{ 94, 384, 180, 44 };

namespace {
constexpr int kQrQuiet = 4;        // ISO 18004 要求至少 4 模块
constexpr int kQrMaxModules = 64;

struct QrBitmap {
  int  size = 0;                   // 模块数（不含静区）
  bool ready = false;
  bool mod[kQrMaxModules][kQrMaxModules] = {};
};

QrBitmap s_qr;
char     s_qrPayload[64] = "";     // 记住上次编码的载荷，变了才重建

void qrCapture(esp_qrcode_handle_t h) {
  const int n = esp_qrcode_get_size(h);
  if (n <= 0 || n > kQrMaxModules) { s_qr.ready = false; return; }
  s_qr.size = n;
  for (int y = 0; y < n; y++) {
    for (int x = 0; x < n; x++) {
      s_qr.mod[y][x] = esp_qrcode_get_module(h, x, y);
    }
  }
  s_qr.ready = true;
}

// 懒生成：只在 AP 态第一次绘制时算一次，之后只 blit。
// 不在 onApStart 里做 —— 那个回调跑在网络任务，跨任务写共享位图有撕裂风险。
void qrEnsure(const char* payload) {
  if (s_qr.ready && strcmp(s_qrPayload, payload) == 0) return;
  snprintf(s_qrPayload, sizeof(s_qrPayload), "%s", payload);
  s_qr.ready = false;

  esp_qrcode_config_t cfg = ESP_QRCODE_CONFIG_DEFAULT();
  cfg.display_func = qrCapture;
  cfg.max_qrcode_version = 4;      // 27 字节只需 v2，留到 v4 够用且省堆
  cfg.qrcode_ecc_level = ESP_QRCODE_ECC_LOW;
  if (esp_qrcode_generate(&cfg, payload) != ESP_OK) {
    s_qr.ready = false;
  }
}

// 画到白底卡片上。不做反色 —— 反色码在部分扫码器上读不出。
void qrDraw(NovaCanvas& c, int16_t cx, int16_t cy, int16_t side) {
  const uint16_t white = rgb565(255, 255, 255);
  const uint16_t black = rgb565(0, 0, 0);
  c.fillRect(cx, cy, side, side, white);
  if (!s_qr.ready) return;

  const int total = s_qr.size + kQrQuiet * 2;
  const int scale = side / total;
  if (scale < 1) return;

  // 整数缩放，非整数会让模块边缘糊掉。
  const int16_t px = (int16_t)(cx + (side - total * scale) / 2);
  const int16_t py = (int16_t)(cy + (side - total * scale) / 2);
  for (int y = 0; y < s_qr.size; y++) {
    for (int x = 0; x < s_qr.size; x++) {
      if (!s_qr.mod[y][x]) continue;
      c.fillRect((int16_t)(px + (x + kQrQuiet) * scale),
                 (int16_t)(py + (y + kQrQuiet) * scale),
                 (int16_t)scale, (int16_t)scale, black);
    }
  }
}
}  // namespace

// 主屏码头矩形：高度跟有没有会话名/工具名走，绘制与命中共用。
ui::Rect dockRect(const NovaState& st) {
  const bool hasDetail = (st.live.sessTitle[0] || st.live.lastTool[0]);
  const int16_t h = hasDetail ? 88 : 80;
  return ui::Rect{ (int16_t)(20 + ui::burnOffsetX(st.tel.burnInStep)),
                   (int16_t)(428 - h + ui::burnOffsetY(st.tel.burnInStep)),
                   328, h };
}

// AP 页按钮要跟防烧屏偏移一起动；绘制与命中判定共用这一个矩形，
// 两边各算一次迟早会差一格。
ui::Rect apCancelPortalRect(const NovaState& st) {
  return ui::Rect{ (int16_t)(BTN_CANCEL_PORTAL.x + ui::burnOffsetX(st.tel.burnInStep)),
                   (int16_t)(BTN_CANCEL_PORTAL.y + ui::burnOffsetY(st.tel.burnInStep)),
                   BTN_CANCEL_PORTAL.w, BTN_CANCEL_PORTAL.h };
}


float bounceOppositeTarget(float curX, uint32_t seed, uint8_t petKind) {
  return (float)pet::bounceTarget(petKind, UI_W, curX, seed);
}

#ifndef NOVA_HOST_SIM
RTC_DATA_ATTR uint32_t s_seenChoreoSig = 0;
RTC_DATA_ATTR uint8_t  s_choreoIdx     = 0;
#else
uint32_t s_seenChoreoSig    = 0;
uint8_t  s_choreoIdx        = 0;
#endif

uint32_t choreoSignature(const NovaState& st) {
  uint32_t h = 2166136261u;
  auto mixBytes = [&](const void* p, size_t n) {
    const uint8_t* b = (const uint8_t*)p;
    for (size_t i = 0; i < n; i++) {
      h ^= b[i];
      h *= 16777619u;
    }
  };
  mixBytes(&st.choreo.nSteps, 1);
  mixBytes(st.choreo.mood, strnlen(st.choreo.mood, sizeof(st.choreo.mood)));
  for (uint8_t i = 0; i < st.choreo.nSteps && i < MAX_CHOREO_STEPS; i++) {
    const ChoreoStep& s = st.choreo.steps[i];
    mixBytes(&s.x, sizeof(s.x));
    mixBytes(&s.run, sizeof(s.run));
    mixBytes(&s.anim, sizeof(s.anim));
    mixBytes(&s.durMs, sizeof(s.durMs));
    mixBytes(s.say, strnlen(s.say, sizeof(s.say)));
  }
  return h;
}


void updateRoam(const NovaState& st, const NovaSettings& cfg, uint32_t frame) {
  HomeState& hs = homeState();
  if (frame == hs.lastStepFrame) return;
  hs.lastStepFrame = frame;

  if (hs.pendingSquashTap) {
    hs.pendingSquashTap = false;
    pageHomeTriggerSquash(st.tel.nowMs);
  }
  if (hs.pendingBubbleMs > 0) {
    hs.bubbleUntilMs = st.tel.nowMs + hs.pendingBubbleMs;
    hs.pendingBubbleMs = 0;
  }

  uint32_t dtMs = (hs.prevRoamMs == 0 || st.tel.nowMs <= hs.prevRoamMs) ? 33u : (st.tel.nowMs - hs.prevRoamMs);
  if (dtMs > 120u) dtMs = 120u;
  hs.prevRoamMs = st.tel.nowMs;

  // 睡眠/哈欠停步闸门只看端侧真实闲置（hs.idleResting）或手动 Demo 锁，
  // 绝不能反读 nvaActiveState() == SLEEP/YAWN，否则导演剧本演 sleep/yawn 时会触发自毁重进死循环。
  const bool resting = hs.idleResting ||
                       hs.demoAnim == (int)NvaAnimKey::SLEEP ||
                       hs.demoAnim == (int)NvaAnimKey::YAWN;
  if (resting && !hs.userTargetLock) {
    hs.targetX = hs.petX;
    hs.runSpeed = false;
  }

  float diff = hs.targetX - hs.petX;
  float adiff = diff < 0 ? -diff : diff;
  if (adiff > 6.0f) hs.facingRight = (diff > 0.0f);

  if (adiff > 1.2f) {
    if (hs.walkLeadUntilMs == 0 || (int32_t)(st.tel.nowMs - hs.walkLeadUntilMs) >= 0) {
      float maxSpeedPxPerSec = hs.runSpeed ? 92.0f : 38.0f;
      if (adiff < 16.0f) {
        float factor = adiff / 16.0f;
        if (factor < 0.35f) factor = 0.35f;
        maxSpeedPxPerSec *= factor;
      }
      float step = maxSpeedPxPerSec * ((float)dtMs / 1000.0f);
      if (adiff <= step) {
        hs.petX = hs.targetX;
        hs.runSpeed = false;
        hs.userTargetLock = false;
      } else {
        hs.petX += (diff > 0) ? step : -step;
      }
    }
  } else {
    hs.petX = hs.targetX;
    hs.runSpeed = false;
    hs.userTargetLock = false;
  }
  if (hs.petX < (float)petMinX(cfg.petKind)) hs.petX = (float)petMinX(cfg.petKind);
  if (hs.petX > (float)petMaxX(cfg.petKind)) hs.petX = (float)petMaxX(cfg.petKind);

  if (st.choreo.gen != hs.seenChoreoGen) {
    hs.seenChoreoGen = st.choreo.gen;
    const uint32_t sig = choreoSignature(st);
    if (sig != s_seenChoreoSig) {
      s_seenChoreoSig = sig;
      s_choreoIdx = 0;
      hs.choreoArrived = false;
      hs.choreoStepInit = false;
      hs.choreoStepEnd = 0;
    } else if (st.choreo.nSteps > 0 && s_choreoIdx >= st.choreo.nSteps) {
      s_choreoIdx = 0;
    }
  }

  // Execute LLM choreography script when enabled and in autonomous idle/patrol mode.
  // 犯困/熟睡期间（YAWN / SLEEP / AOD）必须暂停剧本推步，
  // 否则下一步 step.x / step.say 会把熟睡中的诺瓦拉起来“梦游螃蟹步”并顶着 Zzz 弹元气台词。
  if (cfg.choreoEnabled && st.choreo.nSteps > 0 && hs.demoAnim < 0 && st.live.run == 0 && st.live.wait == 0 &&
      !st.approval.active && !hs.userTargetLock && !resting) {
    if (!hs.choreoStepInit) {
      if (hs.drainHold) {
        hs.choreoAnim = -1;
        return;
      }
      if (s_choreoIdx >= st.choreo.nSteps) s_choreoIdx = 0;
      const ChoreoStep& step = st.choreo.steps[s_choreoIdx];
      const bool sleepyStep = (step.anim == (uint8_t)NvaAnimKey::SLEEP ||
                               step.anim == (uint8_t)NvaAnimKey::YAWN);
      hs.targetX = sleepyStep ? hs.petX : (float)step.x;
      float walkDist = fabsf(hs.targetX - hs.petX);
      hs.runSpeed = sleepyStep ? false : step.run;
      hs.choreoAnim = step.anim;
      hs.walkLeadUntilMs = (walkDist > 6.0f) ? (st.tel.nowMs + 220u) : 0;
      hs.choreoArrived = (walkDist <= 1.2f);
      uint32_t dur = step.durMs >= 10000u ? step.durMs : 10000u;
      hs.choreoStepEnd = st.tel.nowMs + dur;
      hs.choreoStartCycle = nvaLoopCycles();
      hs.choreoStepInit = true;
      if (step.say[0]) setBubble(step.say, dur > 8500u ? 8500u : dur, st.tel.nowMs);
      return;
    }

    float remWalk = fabsf(hs.targetX - hs.petX);
    if (!hs.choreoArrived && remWalk <= 1.2f) {
      hs.choreoArrived = true;
      const ChoreoStep& cur = st.choreo.steps[s_choreoIdx];
      uint32_t dur = cur.durMs >= 10000u ? cur.durMs : 10000u;
      hs.choreoStepEnd = st.tel.nowMs + dur;
      hs.choreoStartCycle = nvaLoopCycles();
    }

    if (!hs.drainHold && hs.choreoArrived && (int32_t)(st.tel.nowMs - hs.choreoStepEnd) >= 0) {
      bool cycleComplete = (nvaLoopCycles() > hs.choreoStartCycle);
      bool safetyExpired = ((int32_t)(st.tel.nowMs - (hs.choreoStepEnd + 5000u)) >= 0);
      if (cycleComplete || safetyExpired) {
        s_choreoIdx = (uint8_t)((s_choreoIdx + 1) % st.choreo.nSteps);
        hs.choreoStepInit = false;
      }
    } else if (!hs.drainHold && hs.choreoArrived && isLocomotionAnim(hs.choreoAnim) &&
               fabsf(hs.targetX - hs.petX) <= 1.2f) {
      // 跑步/螃蟹步到达目标或屏幕边缘时自动折返换向，避免原地贴墙跑。
      hs.targetX = bounceOppositeTarget(hs.petX, st.tel.nowMs + frame, cfg.petKind);
      hs.runSpeed = (hs.choreoAnim == (int)NvaAnimKey::HAPPY_RUN);
      hs.walkLeadUntilMs = 0;
    }
    return;
  }
  hs.choreoAnim = -1;
  hs.choreoStepInit = false;

  // 外部状态机主动播放跑步/螃蟹步（工作小插曲、Demo 预览）时，到边缘自动折返。
  if (hs.continuousMove > 0 && !resting && !hs.drainHold && !hs.userTargetLock &&
      !st.approval.active && st.live.wait == 0) {
    if (fabsf(hs.targetX - hs.petX) <= 1.2f) {
      hs.targetX = bounceOppositeTarget(hs.petX, st.tel.nowMs + frame, cfg.petKind);
      hs.runSpeed = (hs.continuousMove == 2);
      hs.walkLeadUntilMs = 0;
    }
    return;
  }

  // Built-in local fallback patrol when no LLM script is active.
  if (hs.petX == hs.targetX && (int32_t)(st.tel.nowMs - hs.nextRoamMs) >= 0 && !st.approval.active) {
    if (resting || hs.drainHold) {
      hs.nextRoamMs = st.tel.nowMs + 12000u;
      return;
    }
    // 停靠点用千分比存（pet_profile.h 的 kStopsPermille），换宠物自动落在新范围内。
    const uint32_t idx = (st.tel.nowMs / 13000u + st.tel.second) % pet::kStopCount;
    hs.targetX = (float)pet::permilleToX(cfg.petKind, UI_W, pet::kStopsPermille[idx]);
    hs.walkLeadUntilMs = st.tel.nowMs + 220u;
    hs.runSpeed = (st.live.run > 0);
    hs.nextRoamMs = st.tel.nowMs + (st.live.run > 0 ? 13000u : 18000u);
  }
}

}  // namespace

using namespace ui::themes::home_shared;

int pageHomeDemoOverride() {
  return homeState().demoAnim;
}

bool pageHomeTakeDecisionExpired(uint32_t nowMs) {
  return ui::themes::homeOps(ui::activeTheme()).takeDecisionExpired(nowMs);
}

void pageHomeSetDecision(const char* text, uint8_t kind, uint32_t nowMs) {
  ui::themes::homeOps(ui::UiTheme::CLAUDE).setDecision(text, kind, nowMs);
}

void pageHomeSetDemoOverride(int idx) {
  homeState().demoAnim = idx;
}

int pageHomeChoreoAnim() {
  return homeState().choreoAnim;
}

bool pageHomeIsWalking() {
  const HomeState& hs = homeState();
  float d = hs.targetX - hs.petX;
  return (d < -1.2f || d > 1.2f);
}

bool pageHomeIsRunning() {
  const HomeState& hs = homeState();
  if (!pageHomeIsWalking()) return false;
  return hs.runSpeed;
}

NvaAnimKey pageHomeWorkAnimForTool(const char* tool) {
  if (!tool || !tool[0]) return NvaAnimKey::THINKING;
  static constexpr const char* const kCodingTools[] = {
    "edit", "write", "patch", "bash", "terminal", "cmd", "command",
    "shell", "exec", "create", "replace", "code", "apply",
  };
  for (const char* kw : kCodingTools) {
    if (containsCaseInsensitive(tool, kw)) return NvaAnimKey::CODING;
  }
  static constexpr const char* const kArchiveTools[] = {
    "read", "grep", "glob", "search", "find", "list", "fetch",
    "view", "cat", "ls", "dir", "outline", "inspect", "web",
  };
  for (const char* kw : kArchiveTools) {
    if (containsCaseInsensitive(tool, kw)) return NvaAnimKey::ARCHIVE;
  }
  return NvaAnimKey::WORKING;
}

int16_t pageHomePetX() {
  return (int16_t)(homeState().petX + 0.5f);
}

bool pageHomeFacingRight() {
  return homeState().facingRight;
}

void pageHomeTriggerSquash(uint32_t nowMs) {
  HomeState& hs = homeState();
  hs.squashStartMs = nowMs;
  hs.squashActive = true;
}

void pageHomeSetDrainHold(bool hold) {
  homeState().drainHold = hold;
}

void pageHomeSetContinuousMove(uint8_t mode) {
  homeState().continuousMove = mode;
}

void pageHomeBookmarkAdvance(const NovaState& st, bool advanceChoreo) {
  HomeState& hs = homeState();
  if (advanceChoreo && st.choreo.nSteps > 0 && hs.choreoStepInit) {
    s_choreoIdx = (uint8_t)((s_choreoIdx + 1) % st.choreo.nSteps);
  }
  hs.choreoStepInit = false;
  hs.choreoAnim = -1;
  hs.targetX = hs.petX;
  hs.runSpeed = false;
  hs.userTargetLock = false;
}

uint8_t pageHomeChoreoIdx() {
  return s_choreoIdx;
}

void pageHomeShowBubble(const char* txt, uint32_t durMs, uint32_t nowMs) {
  setBubble(txt, durMs, nowMs);
}

void pageHomeTick(const NovaState& st, const NovaSettings& cfg, uint32_t frame, bool idleResting) {
  HomeState& hs = homeState();
  hs.idleResting = idleResting;
  updateRoam(st, cfg, frame);
}

void pageHomeDrawStage(NovaCanvas& c, const NovaState& st, const NovaSettings& cfg, uint32_t frame,
                       int16_t* outX, int16_t* outY, int16_t* outW, int16_t* outH) {
  ui::themes::homeOps(ui::activeTheme()).drawStage(c, st, cfg, frame, outX, outY, outW, outH);
}

void pageHomeDraw(NovaCanvas& c, const NovaState& st, const NovaSettings& cfg, uint32_t frame) {
  if (!(st.net.wifiApMode && !st.net.wifiConnected)) {
    ui::themes::homeOps(ui::activeTheme()).draw(c, st, cfg, frame);
    return;
  }

  c.fillScreen(ui::COL_BG);
  ui::drawTopBar(c, st, 1);

  if (st.net.wifiApMode && !st.net.wifiConnected) {
    // AP 卡片以前写死 24,80，不跟防烧屏偏移 —— 这块一屏静止几百秒，
    // 补上二维码后就是 AMOLED 最容易烧出残影的图形。这里整块跟其他页一致地偏移；
    // 命中判定（pageHomeTap / pageHomeHitRect）必须用同一个偏移，否则按钮会点歪。
    const int16_t aox = ui::burnOffsetX(st.tel.burnInStep);
    const int16_t aoy = ui::burnOffsetY(st.tel.burnInStep);

    // AP 页重排：一张 297px 的码塞不进原来 320×290 的三步说明卡片里，
    // 所以改成「扫码头 + 一行提示 + 按钮」。
    ui::drawCard(c, (int16_t)(24 + aox), (int16_t)(62 + aoy), 320, 378,
                 ui::COL_CARD, ui::COL_AMBER, 20);
    ui::drawText(c, ui::fontCjk16(), (int16_t)(44 + aox), (int16_t)(92 + aoy),
                 "扫码连热点", ui::COL_AMBER, ui::COL_CARD);

    // 载荷必须是 nopass 的 Wi-Fi 标准格式；扫码只负责连上本机热点。
    const char* ssid = st.net.apSsid[0] ? st.net.apSsid : "Nova-0000";
    char payload[64];
    snprintf(payload, sizeof(payload), "WIFI:T:nopass;S:%s;;", ssid);
    qrEnsure(payload);

    const int16_t qrSide = 216;
    const int16_t qrX = (int16_t)(24 + aox + (320 - qrSide) / 2);
    const int16_t qrY = (int16_t)(96 + aoy);
    qrDraw(c, qrX, qrY, qrSide);

    char ssidLine[64];
    snprintf(ssidLine, sizeof(ssidLine), "热点 %s · 无密码", ssid);
    ui::drawTextCentered(c, ui::fontCjk14(), (int16_t)(24 + aox + 160),
                         (int16_t)(qrY + qrSide + 26), ssidLine, ui::COL_TEXT, ui::COL_CARD);

    ui::drawTextCentered(c, ui::fontCjk14(), (int16_t)(24 + aox + 160),
                         (int16_t)(qrY + qrSide + 48),
                         "连上后访问 192.168.4.1 填 WiFi", ui::COL_DIM, ui::COL_CARD);

    ui::drawButton(c, apCancelPortalRect(st), "暂不配网", false, ui::COL_AMBER);
    return;
  }

}

// ── AOD（熄屏显示）─────────────────────────────────────────────────────
// 布局按 HTML 提案 A 版、字号 92 落地：时间块在 0..236 区域居中，宠物定格在
// 242..418，底部一行状态。这里不跑动画：调用方在 AOD 期间跳过 nvaTick，
// 所以 nvaDraw 画到的是最后一帧（SLEEP 的睡觉姿势）。
void formatTokenShort(uint64_t v, char* out, size_t cap) {
  if (v >= 100000000ull) {
    snprintf(out, cap, "%.2f 亿", (double)v / 1e8);
  } else if (v >= 10000ull) {
    snprintf(out, cap, "%.0f 万", (double)v / 1e4);
  } else {
    snprintf(out, cap, "%llu", (unsigned long long)v);
  }
}

// 时间行：DIN 92 只有数字，冒号必须矢量画；"--:--" 也走同一条路径，
// 否则 ':' 会落到 20px 的 fallback 字体上，出现两个小点挤在大号破折号下面。
void drawAodTimeLine(NovaCanvas& c, const char* hh, const char* mm, int16_t baseY, int16_t ox) {
  ui::TextMetrics mh = ui::measureText(c, ui::fontNum92(), hh);
  ui::TextMetrics mm2 = ui::measureText(c, ui::fontNum92(), mm);
  const int16_t colonW = 26;
  const int16_t totalW = (int16_t)(mh.w + colonW + mm2.w);
  const int16_t x0 = (int16_t)((UI_W - totalW) / 2 + ox);
  ui::drawText(c, ui::fontNum92(), x0, baseY, hh, ui::COL_TEXT, ui::COL_BG);
  const int16_t colonX = (int16_t)(x0 + mh.w + colonW / 2);
  ui::aaFillCircle(c, colonX, (int16_t)(baseY - 52), 5, ui::COL_TEXT);
  ui::aaFillCircle(c, colonX, (int16_t)(baseY - 24), 5, ui::COL_TEXT);
  ui::drawText(c, ui::fontNum92(), (int16_t)(x0 + mh.w + colonW), baseY, mm,
               ui::COL_TEXT, ui::COL_BG);
}

int16_t s_aodPrevX0 = 100, s_aodPrevY0 = 230, s_aodPrevX1 = 268, s_aodPrevY1 = 420;
bool    s_aodHasPrevBox = false;

// 借现有 AOD 低频刷新节拍（~5 次/分，零额外唤醒）给诺瓦画一颗轻呼吸 z。
// 严格落在宠物脏矩形 [cx-hw, cx+hw] × [bottomY-fh, bottomY] 内。
void drawAodNovaBreathZ(NovaCanvas& c, int16_t cx, int16_t bottomY, int16_t hw, int16_t fh,
                        uint32_t nowMs) {
  if (settingsGet().petKind != (uint8_t)PetKind::NOVA || hw <= 14 || fh <= 24) return;
  const uint8_t step = (uint8_t)((nowMs / 4000u) % 3u);
  static constexpr uint16_t kZCols[3] = {
    rgb565(110, 170, 235),
    rgb565(170, 215, 255),
    rgb565(80, 130, 185),
  };
  const uint16_t col = kZCols[step];
  const int16_t zx = (int16_t)(cx + hw - 14);
  const int16_t zy = (int16_t)(bottomY - fh + 6 - (int16_t)step * 2);
  const int16_t sz = (step == 1) ? 7 : 6;
  c.fillRect(zx, zy, sz, 1, col);
  for (int16_t k = 1; k < sz - 1; k++) {
    c.fillRect((int16_t)(zx + sz - 1 - k), (int16_t)(zy + k), 1, 1, col);
  }
  c.fillRect(zx, (int16_t)(zy + sz - 1), sz, 1, col);
}

void pageHomeDrawAod(NovaCanvas& c, const NovaState& st, uint32_t nowMs) {
  c.fillScreen(ui::COL_BG);

  // 位移：30s 一次的 ±2px（沿用 burnInStep）+ 10 分钟一轮的 ±3px 慢漂移。
  const int16_t ox = (int16_t)(ui::burnOffsetX(st.tel.burnInStep) + aod::driftX(nowMs));
  const int16_t oy = (int16_t)(ui::burnOffsetY(st.tel.burnInStep) + aod::driftY(nowMs));

  // 右上：电量 + 在线点（不画顶栏时钟、不画页面圆点）。
  ui::drawBatteryIcon(c, (int16_t)(UI_SAFE_R - 4 + ox), (int16_t)(29 + oy),
                      st.tel.battPct, st.tel.usbPresent, st.tel.battStage);
  const bool linked = (st.net.wifiConnected && st.net.mqttConnected);
  const uint16_t dotCol = st.net.wifiApMode ? ui::COL_AMBER : (linked ? ui::COL_MINT : ui::COL_RED);
  ui::aaFillCircle(c, (int16_t)(UI_SAFE_R - 64 + ox), (int16_t)(29 + oy), 3, dotCol);

  if (!st.tel.timeValid) {
    // 没有 RTC 时不要用大号假数字（DIN 92 的 '-' 会像下划线，'--:--' 很难看）。
    ui::drawTextCentered(c, ui::fontCjk16(), (int16_t)(UI_W / 2 + ox), (int16_t)(158 + oy),
                         "时间未同步", ui::COL_DIM, ui::COL_BG);
    ui::drawTextCentered(c, ui::fontCjk14(), (int16_t)(UI_W / 2 + ox), (int16_t)(194 + oy),
                         "等待宿主校时", ui::COL_MUTED, ui::COL_BG);
  } else {
    char hh[3], mm[3];
    snprintf(hh, sizeof(hh), "%02u", (unsigned)st.tel.hour);
    snprintf(mm, sizeof(mm), "%02u", (unsigned)st.tel.minute);
    drawAodTimeLine(c, hh, mm, (int16_t)(150 + oy), ox);

    static const char* const kDow[7] = { "日", "一", "二", "三", "四", "五", "六" };
    char dateBuf[40];
    snprintf(dateBuf, sizeof(dateBuf), "%u月%u日 · 周%s",
             (unsigned)st.tel.month, (unsigned)st.tel.day, kDow[st.tel.dow % 7]);
    ui::drawTextCentered(c, ui::fontCjk14(), (int16_t)(UI_W / 2 + ox), (int16_t)(194 + oy),
                         dateBuf, ui::COL_DIM, ui::COL_BG);
  }

  // 宠物：当前睡觉/工作中/等待帧（全屏绘制后同步脏矩形基准框）
  const int16_t cx = (int16_t)(UI_W / 2 + ox);
  const int16_t bottomY = (int16_t)(418 + oy);
  if (!nvaDraw(c, cx, bottomY, false, 1.0f)) {
    ui::aaFillCircle(c, cx, (int16_t)(400 + oy), 34, rgb565(20, 32, 52));
  }
  const int16_t hw = nvaFrameWidth() / 2 + 2;
  const int16_t fh = nvaFrameHeight();
  drawAodNovaBreathZ(c, cx, bottomY, hw, fh, nowMs);
  s_aodPrevX0 = (int16_t)(cx - hw);
  s_aodPrevX1 = (int16_t)(cx + hw);
  s_aodPrevY0 = (int16_t)(bottomY - fh - 2);
  s_aodPrevY1 = (int16_t)(bottomY + 2);
  if (s_aodPrevY0 < (int16_t)(200 + oy)) s_aodPrevY0 = (int16_t)(200 + oy);
  if (s_aodPrevY1 > (int16_t)(422 + oy)) s_aodPrevY1 = (int16_t)(422 + oy);
  s_aodHasPrevBox = true;

  // 底部状态：AOD 里 run 恒为 0，不写它。
  char today[24] = "";
  if (st.tokens.nDays > 0) {
    formatTokenShort(st.tokens.days[st.tokens.nDays - 1].tokens, today, sizeof(today));
  }
  char statusBuf[72];
  if (st.live.run > 0) {
    // 长任务期间也进 AOD，所以「还在干活」必须留在表盘上，不能只剩一个钟。
    if (today[0]) snprintf(statusBuf, sizeof(statusBuf), "运行 %u · 会话 %u · 今日 %s",
                           (unsigned)st.live.run, (unsigned)st.live.sess, today);
    else snprintf(statusBuf, sizeof(statusBuf), "运行 %u · 会话 %u",
                  (unsigned)st.live.run, (unsigned)st.live.sess);
  } else if (today[0]) {
    snprintf(statusBuf, sizeof(statusBuf), "会话 %u · 今日 %s", (unsigned)st.live.sess, today);
  } else {
    snprintf(statusBuf, sizeof(statusBuf), "会话 %u · 待命中", (unsigned)st.live.sess);
  }
  if (st.live.run > 0) {
    const ui::TextMetrics tm = ui::measureText(c, ui::fontCjk14(), statusBuf);
    const int16_t dotX = (int16_t)(UI_W / 2 + ox - (int16_t)tm.w / 2 - 10);
    const uint16_t runDot = (((nowMs / 6000u) & 1u) == 0u) ? ui::COL_MINT : rgb565(56, 150, 105);
    ui::aaFillCircle(c, dotX, (int16_t)(433 + oy), 3, runDot);
  }
  ui::drawTextCentered(c, ui::fontCjk14(), (int16_t)(UI_W / 2 + ox), (int16_t)(438 + oy),
                       statusBuf, ui::COL_MUTED, ui::COL_BG);
}

void pageHomeDrawAodPet(NovaCanvas& c, const NovaState& st, uint32_t nowMs,
                        int16_t* outDx, int16_t* outDy, int16_t* outDw, int16_t* outDh) {
  const int16_t ox = (int16_t)(ui::burnOffsetX(st.tel.burnInStep) + aod::driftX(nowMs));
  const int16_t oy = (int16_t)(ui::burnOffsetY(st.tel.burnInStep) + aod::driftY(nowMs));
  const int16_t cx = (int16_t)(UI_W / 2 + ox);
  const int16_t bottomY = (int16_t)(418 + oy);

  const int16_t hw = nvaFrameWidth() / 2 + 2;
  const int16_t fh = nvaFrameHeight();
  const int16_t minY = (int16_t)(200 + oy);
  const int16_t maxY = (int16_t)(422 + oy);
  int16_t curX0 = (int16_t)(cx - hw);
  int16_t curX1 = (int16_t)(cx + hw);
  int16_t curY0 = (int16_t)(bottomY - fh - 2);
  int16_t curY1 = (int16_t)(bottomY + 2);
  if (curX0 < 0) curX0 = 0;
  if (curX1 > UI_W) curX1 = UI_W;
  if (curY0 < minY) curY0 = minY;
  if (curY1 > maxY) curY1 = maxY;

  int16_t uX0 = s_aodHasPrevBox ? (curX0 < s_aodPrevX0 ? curX0 : s_aodPrevX0) : curX0;
  int16_t uY0 = s_aodHasPrevBox ? (curY0 < s_aodPrevY0 ? curY0 : s_aodPrevY0) : curY0;
  int16_t uX1 = s_aodHasPrevBox ? (curX1 > s_aodPrevX1 ? curX1 : s_aodPrevX1) : curX1;
  int16_t uY1 = s_aodHasPrevBox ? (curY1 > s_aodPrevY1 ? curY1 : s_aodPrevY1) : curY1;
  if (uX0 < 0) uX0 = 0;
  if (uX1 > UI_W) uX1 = UI_W;
  if (uY0 < minY) uY0 = minY;
  if (uY1 > maxY) uY1 = maxY;

  s_aodPrevX0 = curX0; s_aodPrevY0 = curY0; s_aodPrevX1 = curX1; s_aodPrevY1 = curY1;
  s_aodHasPrevBox = true;

  c.fillRect(uX0, uY0, (int16_t)(uX1 - uX0), (int16_t)(uY1 - uY0), ui::COL_BG);
  if (!nvaDraw(c, cx, bottomY, false, 1.0f)) {
    ui::aaFillCircle(c, cx, (int16_t)(400 + oy), 34, rgb565(20, 32, 52));
  } else {
    drawAodNovaBreathZ(c, cx, bottomY, hw, fh, nowMs);
  }

  if (outDx) *outDx = uX0;
  if (outDy) *outDy = uY0;
  if (outDw) *outDw = (int16_t)(uX1 - uX0);
  if (outDh) *outDh = (int16_t)(uY1 - uY0);
}


UiAction pageHomeTap(int16_t x, int16_t y, const NovaState& st) {
  HomeState& hs = homeState();
  if (st.net.wifiApMode && !st.net.wifiConnected && apCancelPortalRect(st).contains(x, y)) {
    return UiAction{ UiAction::CANCEL_PORTAL, 0 };
  }

  if (st.live.dockExpanded && st.live.turnError && st.live.errMsg[0]) {
    return UiAction{ UiAction::DOCK_TOGGLE, 0 };
  }
  const ui::Rect dockHit = ui::themes::homeOps(ui::activeTheme()).dockHitRect(st);
  if (st.live.turnError && dockHit.contains(x, y)) {
    return UiAction{ UiAction::DOCK_TOGGLE, 0 };
  }

  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  int16_t stageTop = 0, stageBot = 0, petHitTop = 0;
  ui::themes::homeOps(ui::activeTheme()).stageHitBounds(oy, &stageTop, &stageBot, &petHitTop);
  if (y >= stageTop && y <= stageBot) {
    int16_t curX = (int16_t)(hs.petX + 0.5f) + ox;
    int16_t dx = x - curX;
    if (dx < 0) dx = -dx;
    if (dx <= 68 && y >= petHitTop) {
      hs.sparkFrames = 24;
      hs.pendingSquashTap = true;
      const NvaAnimKey cur = nvaActiveState();
      const uint8_t petKind = settingsGet().petKind;
      const pet::Quotes* pq = pet::profile(petKind).quotes;
      if (cur == NvaAnimKey::SLEEP || cur == NvaAnimKey::YAWN) {
        hs.comboCount = 0;
        const int wakeQ = hs.quoteIdx % 2;
        if (pq && pq->wake.lines) setBubble(pq->wake.lines[wakeQ], 5500u, st.tel.nowMs);
        hs.quoteIdx++;
        return UiAction{ UiAction::PET_TAP, 0, (int)NvaAnimKey::WAKE_UP, wakeQ };
      }

      uint8_t kept = 0;
      for (uint8_t i = 0; i < hs.comboCount; i++) {
        if (st.tel.nowMs >= hs.comboTimes[i] && (st.tel.nowMs - hs.comboTimes[i]) <= 8000u) {
          hs.comboTimes[kept++] = hs.comboTimes[i];
        }
      }
      hs.comboCount = kept;
      if (hs.comboCount >= 2) {
        hs.comboCount = 0;
        const int angryQ = hs.quoteIdx % 2;
        if (pq && pq->angry.lines) setBubble(pq->angry.lines[angryQ], 6000u, st.tel.nowMs);
        hs.quoteIdx++;
        return UiAction{ UiAction::PET_TAP, 0, (int)NvaAnimKey::CLICK_ANGRY, angryQ };
      }

      hs.comboTimes[hs.comboCount++] = st.tel.nowMs;
      static constexpr NvaAnimKey kClickPool[4] = {
        NvaAnimKey::CLICK,
        NvaAnimKey::CLICK_HAPPY,
        NvaAnimKey::CLICK_SHY,
        NvaAnimKey::CLICK_GIGGLE,
      };
      hs.clickPoolIdx = (uint8_t)((hs.clickPoolIdx + 1) % 4);
      if (kClickPool[hs.clickPoolIdx] == hs.lastClickKey || kClickPool[hs.clickPoolIdx] == cur) {
        hs.clickPoolIdx = (uint8_t)((hs.clickPoolIdx + 1) % 4);
      }
      if (kClickPool[hs.clickPoolIdx] == hs.lastClickKey || kClickPool[hs.clickPoolIdx] == cur) {
        hs.clickPoolIdx = (uint8_t)((hs.clickPoolIdx + 1) % 4);
      }
      const NvaAnimKey chosen = kClickPool[hs.clickPoolIdx];
      hs.lastClickKey = chosen;
      const int clickQ = hs.quoteIdx % 2;
      const pet::QuotePair* qp = pq ? &pq->wave : nullptr;
      if (chosen == NvaAnimKey::CLICK_HAPPY) {
        qp = pq ? &pq->happy : nullptr;
      } else if (chosen == NvaAnimKey::CLICK_SHY) {
        qp = pq ? &pq->shy : nullptr;
      } else if (chosen == NvaAnimKey::CLICK_GIGGLE) {
        qp = pq ? &pq->giggle : nullptr;
      }
      hs.quoteIdx++;
      if (qp && qp->lines && qp->count > 0) {
        setBubble(qp->lines[clickQ % qp->count], 6500u, st.tel.nowMs);
      }
      return UiAction{ UiAction::PET_TAP, 0, (int)chosen, clickQ };
    }
    int16_t tx = (int16_t)(x - ox);
    const uint8_t tapKind = settingsGet().petKind;
    if (tx < petMinX(tapKind)) tx = petMinX(tapKind);
    if (tx > petMaxX(tapKind)) tx = petMaxX(tapKind);
    hs.targetX = (float)tx;
    hs.walkLeadUntilMs = st.tel.nowMs;
    hs.runSpeed = true;
    hs.userTargetLock = true;
    hs.nextRoamMs = st.tel.nowMs + 14000u;
    {
      const pet::Quotes* rq = pet::profile(settingsGet().petKind).quotes;
      if (rq && rq->run) setBubble(rq->run, 4500u, st.tel.nowMs);
    }
    return UiAction{ UiAction::PET_TAP, 1 };
  }

  return UiAction{};
}

bool pageHomeHitRect(int16_t x, int16_t y, const NovaState& st, const NovaSettings&, ui::Rect* out) {
  if (!out) return false;
  if (st.net.wifiApMode && !st.net.wifiConnected && apCancelPortalRect(st).contains(x, y)) {
    *out = apCancelPortalRect(st);
    return true;
  }
  return false;
}

void pageHomeOnEnter(uint32_t nowMs) {
  (void)nowMs;
  HomeState& hs = homeState();
  hs.hasPrevBox = false;
  hs.prevHadBubble = false;
}

void pageHomeOnExit() {
  HomeState& hs = homeState();
  hs.hasPrevBox = false;
  hs.prevHadBubble = false;
  hs.squashActive = false;
  hs.pendingSquashTap = false;
  hs.sparkFrames = 0;
  hs.bubbleBuf[0] = '\0';
  hs.bubbleUntilMs = 0;
  hs.pendingBubbleMs = 0;
}

void pageHomeOnThemeChange() {
  HomeState& hs = homeState();
  hs.hasPrevBox = false;
  hs.prevHadBubble = false;
  hs.demoAnim = -1;
  hs.squashActive = false;
  hs.pendingSquashTap = false;
  hs.sparkFrames = 0;
  hs.bubbleBuf[0] = '\0';
  hs.bubbleUntilMs = 0;
  hs.pendingBubbleMs = 0;
  ui::themes::homeOps(ui::UiTheme::TIDE).onThemeChange();
  ui::themes::homeOps(ui::UiTheme::CLAUDE).onThemeChange();
}
