#include "app/perf_rec.h"

#include <Arduino.h>
#include <esp_task_wdt.h>
#include <stdio.h>
#include <string.h>

#include "app/input_router.h"
#include "app/perf_scene.h"
#include "hw/sdcard.h"
#include "ui/nav.h"
#include "ui/pages.h"
#include "ui/theme.h"

namespace app {
namespace perfrec {

namespace {

constexpr uint16_t kSettleMs  = 500;  // 切页/切主题后先稳定再开窗（转场格例外）
constexpr size_t   kRowCap    = 960;
constexpr size_t   kTmpCap    = 320;

enum class Phase : uint8_t { ARMING = 0, SETTLE, WINDOW, DONE };

struct Rec {
  Mode  mode  = Mode::OFF;
  Phase phase = Phase::ARMING;

  perf::Step steps[perf::kMaxPlanSteps];
  uint16_t   nSteps = 0;
  uint16_t   cur    = 0;

  uint32_t armAtMs     = 0;   // 延时自启：发完命令就拔线的场合用
  uint32_t runStartMs  = 0;
  uint32_t stepStartMs = 0;
  uint32_t winStartMs  = 0;
  uint32_t winStartUs  = 0;
  uint32_t lastUs      = 0;

  uint16_t cellMs  = 4000;
  uint8_t  planId  = 0;   // 0=full 1=quick 2=tail
  bool     stopReq = false;
  const char* planName = "full";

  perf::Window  win;
  perf::RowMeta meta;

  uint32_t sg0 = 0, qg0 = 0, tg0 = 0, cg0 = 0;
  uint32_t touch0 = 0;
  uint8_t  lastTargetFps = 0;

  NovaSettings snap;
  bool         hasSnap = false;

  char     file[64] = { 0 };
  bool     fileCreated = false;
  uint32_t rows = 0;
  uint32_t dropped = 0;
};

Rec s;

inline uint8_t clamp255(uint32_t v) { return (uint8_t)(v > 255u ? 255u : v); }

bool appendLine(const char* line, int n) {
  if (n <= 0 || !s.file[0]) return false;
  if (hwSdWriteFileChunk(s.file, s.fileCreated, (const uint8_t*)line, (size_t)n)) {
    s.fileCreated = true;
    return true;
  }
  s.dropped++;
  return false;
}

void makeFileName(const NovaState& st, uint32_t nowMs) {
  const char* mode = (s.mode == Mode::AUTO) ? "auto" : "live";
  const char* src  = st.tel.usbPresent ? "usb" : "bat";
  char stamp[24];
  if (st.tel.timeValid) {
    snprintf(stamp, sizeof(stamp), "%02u%02u-%02u%02u%02u", (unsigned)st.tel.month,
             (unsigned)st.tel.day, (unsigned)st.tel.hour, (unsigned)st.tel.minute, (unsigned)st.tel.second);
  } else {
    snprintf(stamp, sizeof(stamp), "boot-%lu", (unsigned long)(nowMs / 1000u));
  }
  snprintf(s.file, sizeof(s.file), "/perf/%s-%s-%s.jsonl", mode, src, stamp);
}

void writeHeader(const NovaSettings& snap, const NovaState& st, uint32_t nowMs) {
  char buf[kTmpCap];
  const int n = snprintf(
      buf, sizeof(buf),
      "{\"hd\":{\"fw\":\"%s\",\"mode\":\"%s\",\"plan\":\"%s\",\"steps\":%u,\"cellMs\":%u,"
      "\"usb\":%u,\"bat\":%u,\"mv\":%u,\"t0\":%lu,\"snap\":{\"theme\":%u,\"cl\":%u,\"pwr\":%u,"
      "\"aod\":%u,\"sleep\":%u,\"pet\":%u}}}\n",
      NOVA_FW_VER, (s.mode == Mode::AUTO) ? "auto" : "live", s.planName, (unsigned)s.nSteps,
      (unsigned)s.cellMs, st.tel.usbPresent ? 1u : 0u, (unsigned)st.tel.battPct, (unsigned)st.tel.battMv,
      (unsigned long)nowMs, (unsigned)snap.uiTheme, snap.claudeLight ? 1u : 0u,
      (unsigned)snap.powerProfile, (unsigned)snap.aodMode, (unsigned)snap.batSleepSec,
      (unsigned)snap.petKind);
  appendLine(buf, n);
}

void openWindow(uint32_t nowMs, const NovaState& st) {
  s.win.reset();
  s.winStartMs  = nowMs;
  s.winStartUs  = s.lastUs;
  s.win.startUs = s.lastUs;
  s.touch0 = g_realTouchCount;
  s.sg0 = st.live.gen;
  s.qg0 = st.quota.gen;
  s.tg0 = st.tokens.gen;
  s.cg0 = st.chat.gen;
  s.phase = Phase::WINDOW;
}

void closeWindow(uint32_t nowMs, UiNav& nav, const NovaState& st, const NovaSettings& cfg,
                 uint8_t tab) {
  const uint32_t spanUs = (s.lastUs > s.winStartUs) ? (s.lastUs - s.winStartUs)
                                                    : (uint32_t)((nowMs - s.winStartMs) * 1000u);
  perf::RowMeta& m = s.meta;
  m = perf::RowMeta{};
  m.index  = (uint16_t)s.rows;
  m.tMs    = nowMs - s.runStartMs;
  m.theme  = (uint8_t)ui::activeTheme();
  m.light  = cfg.claudeLight ? 1 : 0;
  m.page   = (uint8_t)nav.currentPage();
  m.tab    = tab;
  m.power  = (uint8_t)cfg.powerProfile;
  m.usb    = st.tel.usbPresent ? 1 : 0;
  m.mhz    = clamp255(st.tel.cpuMhz);
  m.brt    = st.tel.effBright;
  m.aod    = st.tel.aodActive ? 1 : 0;
  m.lcd    = st.tel.lcdOff ? 0 : 1;
  m.ap     = st.approval.active ? 1 : 0;
  m.pet    = (uint8_t)cfg.petKind;
  m.sg     = clamp255(st.live.gen - s.sg0);
  m.qg     = clamp255(st.quota.gen - s.qg0);
  m.tg     = clamp255(st.tokens.gen - s.tg0);
  m.cg     = clamp255(st.chat.gen - s.cg0);
  m.tch    = (g_realTouchCount != s.touch0) ? 1 : 0;
  m.bat    = st.tel.battPct;
  m.mv     = st.tel.battMv;
  m.uiPct  = st.tel.uiBusyPct;
  m.decPct = st.tel.decBusyPct;
  m.heap   = st.tel.freeHeap;
  m.psr    = st.tel.freePsram;
  // 页面内容规模：空页渲染偏轻，分析时要能区分「这页没数据」和「这页画得快」
  m.nc = (uint8_t)(st.quota.nCards > 15 ? 15 : st.quota.nCards);
  m.nr = (uint8_t)(st.rank.nRows > 15 ? 15 : st.rank.nRows);
  m.ns = (uint8_t)(st.live.sess > 15 ? 15 : st.live.sess);

  if (s.mode == Mode::AUTO && s.cur < s.nSteps) {
    snprintf(m.label, sizeof(m.label), "%s", s.steps[s.cur].label);
  } else {
    snprintf(m.label, sizeof(m.label), "%s", "live");
  }

  char buf[kRowCap];
  const int n = s.win.formatRow(buf, sizeof(buf), m, spanUs);
  if (n <= 0) {
    s.dropped++;
  } else if (appendLine(buf, n)) {
    s.rows++;
  }
  s.win.reset();
}

void finishRun(uint32_t nowMs, UiNav& nav, bool& needFull) {
  if (s.phase == Phase::DONE) return;
  perfscene::resetOverrides(nowMs, nav, needFull);
  if (s.hasSnap) {
    settingsMut() = s.snap;
    settingsSave();
    s.hasSnap = false;
  }
  nav.applyTheme((ui::UiTheme)settingsGet().uiTheme, nowMs);
  needFull = true;

  char buf[kTmpCap];
  const int n = snprintf(buf, sizeof(buf),
                         "{\"end\":{\"rows\":%lu,\"dropped\":%lu,\"ms\":%lu,\"file\":\"%s\"}}\n",
                         (unsigned long)s.rows, (unsigned long)s.dropped,
                         (unsigned long)(nowMs - s.runStartMs), s.file);
  appendLine(buf, n);
  Serial.printf("REC_DONE {\"rows\":%lu,\"dropped\":%lu,\"ms\":%lu,\"file\":\"%s\"}\n",
                (unsigned long)s.rows, (unsigned long)s.dropped,
                (unsigned long)(nowMs - s.runStartMs), s.file);
  s.phase = Phase::DONE;
  s.mode = Mode::OFF;
  s.win.reset();
}

void beginRun(uint32_t nowMs, UiNav& nav, const NovaState& st, const NovaSettings& cfg,
              bool& needFull) {
  s.runStartMs  = nowMs;
  s.rows        = 0;
  s.dropped     = 0;
  s.cur         = 0;
  s.fileCreated = false;
  s.file[0]     = '\0';
  s.snap        = cfg;
  s.hasSnap     = true;
  s.stopReq     = false;

  // 跑的时候不许 AOD / 熄屏插播：只改内存，finishRun 里一次性恢复
  settingsMut().aodMode     = 0;
  settingsMut().batSleepSec = 600;

  if (s.mode == Mode::AUTO) {
    if (s.planId == 1)      s.nSteps = perf::buildQuickPlan(s.steps, perf::kMaxPlanSteps, s.cellMs);
    else if (s.planId == 2) s.nSteps = perf::buildTailPlan(s.steps, perf::kMaxPlanSteps, s.cellMs);
    else if (s.planId == 3) s.nSteps = perf::buildTransPlan(s.steps, perf::kMaxPlanSteps, s.cellMs);
    else                    s.nSteps = perf::buildFullPlan(s.steps, perf::kMaxPlanSteps, s.cellMs);
  } else {
    s.nSteps = 0;
  }

  makeFileName(st, nowMs);
  writeHeader(s.snap, st, nowMs);

  s.stepStartMs = nowMs;
  s.phase = Phase::SETTLE;
  needFull = true;

  if (s.mode == Mode::AUTO) {
    if (s.nSteps == 0) {
      finishRun(nowMs, nav, needFull);
      return;
    }
    perfscene::apply(s.steps[0], nowMs, nav, needFull);
    if (s.steps[0].scene == perf::SC_TRANS) {
      s.stepStartMs = nowMs;
      openWindow(nowMs, st);
    }
  }
  Serial.printf("REC_BEGIN {\"mode\":\"%s\",\"plan\":\"%s\",\"steps\":%u,\"file\":\"%s\"}\n",
                (s.mode == Mode::AUTO) ? "auto" : "live", s.planName, (unsigned)s.nSteps,
                s.file);
}

}  // namespace

// ── render_loop 钩子：每轮一次，推帧了才计帧 ────────────────────────

void onLoop(uint32_t nowUs, bool drew, uint16_t pushUs, uint8_t branch, uint8_t targetFps,
            uint8_t page, uint8_t nva, uint8_t anim) {
  (void)page;
  s.lastTargetFps = targetFps;   // 即使没在录制，stat 也要能回显当前目标帧率
  if (s.mode == Mode::OFF) return;
  s.lastUs = nowUs;
  if (s.phase != Phase::WINDOW) return;
  s.win.onTick(nowUs, targetFps);
  if (drew) s.win.onFrame(nowUs, pushUs, branch, targetFps, nva, anim);
}

void onTransRun(uint32_t frames, uint32_t totalUs) {
  if (s.mode == Mode::OFF || s.phase != Phase::WINDOW) return;
  s.win.onBulkFrames(frames, totalUs, (uint8_t)diag::FrameBranch::TRANSITION, 60);
}

// ── 主循环钩子：状态机推进 / 开窗关窗 / 落卡 ────────────────────────

void step(uint32_t nowMs, UiNav& nav, const NovaState& st, const NovaSettings& cfg,
          bool& needFull) {
  if (s.mode == Mode::OFF || s.phase == Phase::DONE) return;
  if (s.stopReq) {
    finishRun(nowMs, nav, needFull);
    return;
  }
  if (s.phase == Phase::ARMING) {
    if (s.armAtMs && (int32_t)(nowMs - s.armAtMs) < 0) return;
    beginRun(nowMs, nav, st, cfg, needFull);
    return;
  }
  if (s.phase == Phase::SETTLE) {
    const uint16_t settleMs = (s.mode == Mode::AUTO && s.cur < s.nSteps &&
                               s.steps[s.cur].scene == perf::SC_TRANS)
                                  ? 0u
                                  : kSettleMs;
    if ((uint32_t)(nowMs - s.stepStartMs) >= settleMs) openWindow(nowMs, st);
    return;
  }

  // Phase::WINDOW
  if (s.mode == Mode::AUTO) {
    const perf::Step& p = s.steps[s.cur];
    perfscene::keepAlive(p, nowMs);
    const uint16_t settleMs = (p.scene == perf::SC_TRANS) ? 0u : kSettleMs;
    if ((uint32_t)(nowMs - s.stepStartMs) < (uint32_t)settleMs + p.ms) return;

    closeWindow(nowMs, nav, st, cfg, p.tab);
    s.cur++;
    if (s.cur >= s.nSteps) {
      finishRun(nowMs, nav, needFull);
      return;
    }
    s.stepStartMs = nowMs;
    s.phase = Phase::SETTLE;
    perfscene::apply(s.steps[s.cur], nowMs, nav, needFull);
    if (s.steps[s.cur].scene == perf::SC_TRANS) {
      s.stepStartMs = nowMs;
      openWindow(nowMs, st);   // 转场转瞬即逝，窗口必须与它同时打开
    }
    return;
  }

  // LIVE：窗口一个接一个滚动，人怎么划就怎么记
  if ((uint32_t)(nowMs - s.winStartMs) >= s.cellMs) {
    closeWindow(nowMs, nav, st, cfg, 0xFF);
    openWindow(nowMs, st);
  }
}

bool active() { return s.mode != Mode::OFF && s.phase != Phase::DONE; }
Mode mode() { return s.mode; }
uint8_t lastTargetFps() { return s.lastTargetFps; }

// ── 串口入口 ─────────────────────────────────────────────────────────

bool startAuto(uint16_t cellMs, uint32_t delayMs) {
  if (s.mode != Mode::OFF) return false;
  s.mode     = Mode::AUTO;
  s.planName = "full";
  s.planId   = 0;
  s.cellMs   = (cellMs >= 500u) ? cellMs : 4000u;
  s.armAtMs  = delayMs ? (millis() + delayMs) : 0;
  s.phase    = Phase::ARMING;
  Serial.printf("{\"rec\":{\"ok\":true,\"mode\":\"auto\",\"plan\":\"full\",\"armIn\":%lu}}\n",
                (unsigned long)delayMs);
  return true;
}

bool startQuick(uint16_t cellMs, uint32_t delayMs) {
  if (s.mode != Mode::OFF) return false;
  s.mode     = Mode::AUTO;
  s.planName = "quick";
  s.planId   = 1;
  s.cellMs   = (cellMs >= 500u) ? cellMs : 2000u;
  s.armAtMs  = delayMs ? (millis() + delayMs) : 0;
  s.phase    = Phase::ARMING;
  Serial.printf("{\"rec\":{\"ok\":true,\"mode\":\"auto\",\"plan\":\"quick\",\"armIn\":%lu}}\n",
                (unsigned long)delayMs);
  return true;
}

bool startTail(uint16_t cellMs) {
  if (s.mode != Mode::OFF) return false;
  s.mode     = Mode::AUTO;
  s.planName = "tail";
  s.planId   = 2;
  s.cellMs   = (cellMs >= 500u) ? cellMs : 4000u;
  s.armAtMs  = 0;
  s.phase    = Phase::ARMING;
  Serial.println("{\"rec\":{\"ok\":true,\"mode\":\"auto\",\"plan\":\"tail\",\"armIn\":0}}");
  return true;
}

bool startTrans(uint16_t cellMs) {
  if (s.mode != Mode::OFF) return false;
  s.mode     = Mode::AUTO;
  s.planName = "trans";
  s.planId   = 3;
  s.cellMs   = (cellMs >= 200u) ? cellMs : 400u;
  s.armAtMs  = 0;
  s.phase    = Phase::ARMING;
  Serial.println("{\"rec\":{\"ok\":true,\"mode\":\"auto\",\"plan\":\"trans\",\"armIn\":0}}");
  return true;
}

bool startLive(uint16_t cellMs) {
  if (s.mode != Mode::OFF) return false;
  s.mode     = Mode::LIVE;
  s.planName = "live";
  s.planId   = 0;
  s.cellMs   = (cellMs >= 500u) ? cellMs : 2000u;
  s.armAtMs  = 0;
  s.phase    = Phase::ARMING;
  Serial.printf("{\"rec\":{\"ok\":true,\"mode\":\"live\",\"windowMs\":%u}}\n",
                (unsigned)s.cellMs);
  return true;
}

void stop(uint32_t nowMs) {
  (void)nowMs;
  if (s.mode == Mode::OFF) {
    Serial.println("{\"rec\":{\"ok\":false,\"err\":\"not_running\"}}");
    return;
  }
  s.stopReq = true;  // 真正收尾放在 step()：那里才有 nav/st/cfg
  Serial.println("{\"rec\":{\"stopping\":true}}");
}

void printStatus(uint32_t nowMs) {
  const char* phaseStr = (s.phase == Phase::ARMING)   ? "arming"
                         : (s.phase == Phase::SETTLE) ? "settle"
                         : (s.phase == Phase::WINDOW) ? "window"
                                                      : "idle";
  Serial.printf(
      "{\"rec\":{\"mode\":\"%s\",\"plan\":\"%s\",\"phase\":\"%s\",\"done\":%u,\"steps\":%u,"
      "\"rows\":%lu,\"dropped\":%lu,\"file\":\"%s\",\"elapsedMs\":%lu,\"armInMs\":%ld}}\n",
      (s.mode == Mode::AUTO) ? "auto" : (s.mode == Mode::LIVE) ? "live" : "off", s.planName,
      phaseStr, (unsigned)s.cur, (unsigned)s.nSteps, (unsigned long)s.rows,
      (unsigned long)s.dropped, s.file,
      (unsigned long)(s.runStartMs ? (nowMs - s.runStartMs) : 0),
      (s.mode == Mode::OFF || !s.armAtMs) ? 0L : (long)(s.armAtMs - nowMs));
}

void listFiles() {
  const int n = hwSdListDir("/perf", 32);
  Serial.printf("{\"recls\":{\"dir\":\"/perf\",\"count\":%d,\"mounted\":%u}}\n", n,
                hwSdMounted() ? 1u : 0u);
}

void clearFiles(bool yes) {
  if (!yes) {
    Serial.println("{\"recclr\":{\"ok\":false,\"err\":\"confirm_required\"}}");
    return;
  }
  const int n = hwSdPurgeDir("/perf");
  s.file[0] = '\0';
  Serial.printf("{\"recclr\":{\"ok\":true,\"removed\":%d}}\n", n);
}

bool dumpFile(const char* file) {
  const char* path = (file && file[0]) ? file : s.file;
  if (!path || !path[0]) {
    Serial.println("{\"recdump\":{\"ok\":false,\"err\":\"no_file\"}}");
    return false;
  }
  const size_t total = hwSdFileSize(path);
  if (total == 0) {
    Serial.printf("{\"recdump\":{\"ok\":false,\"err\":\"empty\",\"file\":\"%s\"}}\n", path);
    return false;
  }
  Serial.printf("RLOG_BEGIN {\"file\":\"%s\",\"bytes\":%lu}\n", path, (unsigned long)total);
  static uint8_t chunk[1024];
  size_t off = 0;
  while (off < total) {
    size_t want = total - off;
    if (want > sizeof(chunk)) want = sizeof(chunk);
    const size_t got = hwSdReadAt(path, off, chunk, want);
    if (got == 0) break;
    Serial.write(chunk, got);
    off += got;
    esp_task_wdt_reset();
  }
  Serial.printf("\nRLOG_END {\"file\":\"%s\",\"sent\":%lu}\n", path, (unsigned long)off);
  return off == total;
}

void mark(const char* note) {
  if (s.mode == Mode::OFF) return;
  char buf[kTmpCap];
  const int n = snprintf(buf, sizeof(buf), "{\"mark\":{\"t\":%lu,\"note\":\"%s\"}}\n",
                         (unsigned long)(millis() - s.runStartMs), note ? note : "");
  appendLine(buf, n);
}

}  // namespace perfrec
}  // namespace app
