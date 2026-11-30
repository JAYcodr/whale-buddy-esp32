#include <Arduino.h>
#include <ArduinoJson.h>
#include <esp_heap_caps.h>
#include <esp_mac.h>
#include <esp_task_wdt.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "anim/nva.h"
#include "audio/sfx.h"
#include "hw/audio.h"
#include "hw/bus.h"
#include "hw/hw.h"
#include "hw/sdcard.h"
#include <mbedtls/base64.h>
#include "model/anim_arbiter.h"
#include "model/flight_recorder.h"
#include "model/frame_policy.h"
#include "model/gesture_injector.h"
#include "model/pet_profile.h"
#include "model/settings.h"
#include "model/state.h"
#include "net/net.h"
#include "ui/canvas.h"
#include "ui/easing.h"
#include "ui/nav.h"
#include "ui/pages.h"
#include "ui/theme.h"
#include "ui/transition.h"

namespace {

constexpr uint32_t KEY1_LONG_MS = 800;
RTC_DATA_ATTR uint8_t s_rtcBgPoolCursor = 0;

bool hasQuotaWorry(const NovaState& st) {
  for (uint8_t i = 0; i < st.nCards && i < 3; i++) {
    const QuotaCard& card = st.cards[i];
    if (strcmp(card.kind, "bal") == 0 && card.val < 15.0) return true;
    if (strcmp(card.kind, "win") == 0) {
      for (uint8_t b = 0; b < card.nBars && b < 2; b++) {
        if (card.bars[b].pct >= 80) return true;
      }
    }
  }
  return false;
}

// 资产路径全部来自 model/pet_profile.h，这里只做「TF 卡优先、内置回退、都缺就回落诺瓦」。
void resolveActivePetRoot(uint8_t wantPet, char* out, size_t cap, bool* outMissing = nullptr) {
  if (outMissing) *outMissing = false;
  const pet::Profile& pf = pet::profile(wantPet);
  if (nvaPetHasAssets(pf.assetDirSd)) { snprintf(out, cap, "%s", pf.assetDirSd); return; }
  if (nvaPetHasAssets(pf.assetDirFs)) { snprintf(out, cap, "%s", pf.assetDirFs); return; }
  if (wantPet != 0 && outMissing) *outMissing = true;   // 非默认宠物缺资产才提示
  snprintf(out, cap, "%s", pet::profile(0).assetDirFs);
}

// 当前真正在跑的宠物：按 nva 根目录反查 profile，不再写死两个路径。
uint8_t activeAudioPet() {
  const char* root = nvaRootDir();
  for (uint8_t i = 1; i < pet::kCount; i++) {
    const pet::Profile& pf = pet::kProfiles[i];
    if (strcmp(root, pf.assetDirFs) == 0 || strcmp(root, pf.assetDirSd) == 0) return i;
  }
  return 0;
}

inline void playPetSfx(SfxKind kind, uint8_t volPct) {
  sfxPlayPet(kind, volPct, activeAudioPet());
}

NvaAnimKey pickWorkInterlude(const NovaState& st, uint8_t& cursor, NvaAnimKey lastKey,
                             uint64_t& lastWorkTokens, uint64_t todayTokens,
                             uint8_t petKind, const char** outBubble) {
  struct InterludeOpt { NvaAnimKey key; const char* say; };
  InterludeOpt opts[9];
  uint8_t nOpts = 0;
  // 台词分两套，Nova 软萌、Clawd 极客。不说话的角色（quotes == nullptr）拿到空串，
  // 调用方据此不弹气泡 —— 这就是「Clawd 先不加台词」的开关。
  const bool clawd = (petKind == (uint8_t)PetKind::CLAWD) && pet::canSpeak(petKind);

  if (todayTokens > lastWorkTokens || st.ctxPct >= 35) {
    opts[nOpts++] = { NvaAnimKey::EAT_TOKEN, clawd ? "Token 栈要溢出啦!" : "补充 Token 能量~" };
  }
  opts[nOpts++] = { NvaAnimKey::STRETCH, clawd ? "18:00 到了吗? 活动下~" : "敲久了伸个懒腰~" };
  opts[nOpts++] = { NvaAnimKey::HUM, clawd ? "端杯咖啡继续 Debug~" : "边哼歌边等你~" };
  opts[nOpts++] = { NvaAnimKey::HAPPY_RUN, clawd ? "横跑两步清清缓存~" : "跑两圈提提神~" };
  opts[nOpts++] = { NvaAnimKey::BUBBLE, clawd ? "写码也要有点松弛感~" : "呼噜噜吐个泡泡~" };
  if (hasQuotaWorry(st)) {
    opts[nOpts++] = { NvaAnimKey::QUOTA_WORRY, clawd ? "倒计时嘀嗒响, 省点烧..." : "额度有点紧张..." };
  } else {
    opts[nOpts++] = { NvaAnimKey::QUOTA, clawd ? "LGTM, 额度管够冲!" : "元气满满继续干!" };
  }
  opts[nOpts++] = { NvaAnimKey::CRAB_WALK, clawd ? "横着巡检一遍分支~" : "横着溜达一圈~" };
  if (todayTokens >= 500000ULL && todayTokens <= lastWorkTokens && st.ctxPct < 35) {
    opts[nOpts++] = { NvaAnimKey::EAT_TOKEN, clawd ? "炫一口 Token 继续编!" : "炫口 Token 继续!" };
  }
  if (st.timeValid && aod::isNight(st.hour)) {
    opts[nOpts++] = { NvaAnimKey::YAWN, clawd ? "02:00 还在加班吗..." : "夜深了打个哈欠..." };
  }
  // Clawd 不说话：把插曲台词汇总成空，避免气泡。
  if (!pet::canSpeak(petKind)) {
    for (uint8_t i = 0; i < nOpts; i++) opts[i].say = nullptr;
  }

  cursor = (uint8_t)((cursor + 1) % nOpts);
  if (nOpts > 1 && opts[cursor].key == lastKey) {
    cursor = (uint8_t)((cursor + 1) % nOpts);
  }
  const InterludeOpt& pick = opts[cursor];
  if (pick.key == NvaAnimKey::EAT_TOKEN) {
    lastWorkTokens = todayTokens;
  }
  if (outBubble) *outBubble = pick.say;
  return pick.key;
}

void sendUsbScreenshot() {
  Arduino_Canvas* c = hwCanvas();
  if (!c) return;
  const uint16_t* fb = c->getFramebuffer();
  if (!fb) return;

  const uint16_t w = (uint16_t)HW_W;
  const uint16_t h = (uint16_t)HW_H;
  const size_t bytes = (size_t)w * h * sizeof(uint16_t);
  uint8_t hdr[12] = {
    'N', 'V', 'S', 'H',
    (uint8_t)(w & 0xFF), (uint8_t)(w >> 8),
    (uint8_t)(h & 0xFF), (uint8_t)(h >> 8),
    (uint8_t)(bytes & 0xFF),
    (uint8_t)((bytes >> 8) & 0xFF),
    (uint8_t)((bytes >> 16) & 0xFF),
    (uint8_t)((bytes >> 24) & 0xFF),
  };
  Serial.write(hdr, sizeof(hdr));
  const uint8_t* ptr = (const uint8_t*)fb;
  size_t sent = 0;
  while (sent < bytes) {
    size_t chunk = bytes - sent;
    if (chunk > 4096) chunk = 4096;
    size_t wlen = Serial.write(ptr + sent, chunk);
    if (wlen == 0) { vTaskDelay(pdMS_TO_TICKS(1)); continue; }
    sent += wlen;
  }
  Serial.flush();
}

// 串口 tap 注入：串口任务写、UI 任务读。坐标是独立标量，
// 即使读到中间的写也不会画错，最多点歪一格，所以 volatile 足够。
volatile int8_t  s_aodForceReq = -1;   // 串口 {"cmd":"aodforce","on":0|1}，V0.5.0 验收用
volatile bool    s_pendingTap  = false;
volatile bool    s_pendingInteract = false;  // 串口 tap/page 也算人动了一下
volatile int16_t s_pendingTapX = 0;
volatile int16_t s_pendingTapY = 0;
volatile int8_t  s_pendingTransPage = -1;
volatile int8_t  s_pendingTransDir  = 0;

// 低侵入环形帧记录仪 + 虚拟手势注入器（仅在 UI 任务访问，零跨任务锁开销）。
diag::FlightRecorder<256> s_flightRec;
diag::GestureInjector     s_gestureInj;

int8_t parseSerialPageId(const char* p) {
  if (!p) return -1;
  if (strcmp(p, "home") == 0)     return (int8_t)UiPage::HOME;
  if (strcmp(p, "quota") == 0)    return (int8_t)UiPage::QUOTA;
  if (strcmp(p, "rank") == 0)     return (int8_t)UiPage::RANK;
  if (strcmp(p, "detail") == 0)   return (int8_t)UiPage::DETAIL;
  if (strcmp(p, "settings") == 0) return (int8_t)UiPage::SETTINGS;
  if (strcmp(p, "tokens") == 0)   return (int8_t)UiPage::TOKENS;
  if (strcmp(p, "chat") == 0)     return (int8_t)UiPage::CHAT;
  return -1;
}

void dumpFlightTrace() {
  if (!s_flightRec.isReadyToDump()) return;
  Serial.printf("TRAC_BEGIN {\"count\":%u,\"dropped\":%lu,\"durMs\":%lu}\n",
                (unsigned)s_flightRec.count(),
                (unsigned long)s_flightRec.dropped(),
                (unsigned long)s_flightRec.durationMs());
  for (size_t i = 0; i < s_flightRec.count(); i++) {
    const diag::FlightSample& s = s_flightRec.at(i);
    Serial.printf("{\"t\":%lu,\"us\":%lu,\"br\":\"%s\",\"fps\":%u,"
                  "\"dw\":%d,\"dh\":%d,\"dc\":%u,\"pg\":%u,"
                  "\"nva\":%u,\"ar\":%u,\"mhz\":%u,\"brt\":%u,\"fl\":%u}\n",
                  (unsigned long)s.tUs,
                  (unsigned long)s.drawPushUs,
                  diag::frameBranchName(s.branch),
                  (unsigned)s.targetFps,
                  (int)s.dmgW, (int)s.dmgH, (unsigned)s.dmgCnt,
                  (unsigned)s.page, (unsigned)s.nvaState, (unsigned)s.animReason,
                  (unsigned)s.cpuMhz, (unsigned)s.brtRaw, (unsigned)s.flags);
    // 批量吐串口时喂狗，避免 256 行串口阻塞触发 WDT。
    if ((i & 31u) == 31u) esp_task_wdt_reset();
  }
  Serial.println("TRAC_END");
  s_flightRec.markDumped();
}

void pollSerialCommands(UiNav& nav, bool& needFull,
                        uint32_t& fpsFrames, int64_t& fpsWindowStartUs, int64_t& nextFrameAt) {
  static char line[1536];
  static size_t pos = 0;
  while (Serial.available() > 0) {
    char ch = (char)Serial.read();
    if (ch == '\r') continue;
    if (ch == '\n') {
      line[pos] = '\0';
      if (line[0] == '{') {
        JsonDocument doc;
        if (deserializeJson(doc, line) == DeserializationError::Ok) {
          const char* cmd = doc["cmd"] | "";
          if (strcmp(cmd, "shot") == 0) {
            sendUsbScreenshot();
            fpsFrames = 0;
            fpsWindowStartUs = esp_timer_get_time();
            nextFrameAt = fpsWindowStartUs;
          } else if (strcmp(cmd, "stat") == 0) {
            static NovaState snap;
            novaStateRead(&snap);
            Serial.printf("STAT fps=%.1f drawFps=%.1f pushUs=%lu idle=%lu draws=%lu "
                          "heap=%lu psram=%lu mhz=%u anim=%d pwr=%u brt=%u lcd=%u aod=%u "
                          "cpu=%u/%u bat=%u%% %umV stage=%u chg=%umA tmp=%dC usb=%d\n",
                          snap.fps, snap.drawFps, (unsigned long)snap.pushUs,
                          (unsigned long)(snap.nowMs > snap.lastDrawMs ? snap.nowMs - snap.lastDrawMs : 0),
                          (unsigned long)snap.drawCount,
                          (unsigned long)snap.freeHeap, (unsigned long)snap.freePsram,
                          (unsigned)snap.cpuMhz, (int)nvaActiveState(),
                          (unsigned)snap.pwrProfile, (unsigned)snap.effBright,
                          snap.lcdOff ? 0u : 1u, snap.aodActive ? 1u : 0u,
                          (unsigned)snap.uiBusyPct, (unsigned)snap.decBusyPct,
                          (unsigned)snap.battPct, (unsigned)snap.battMv,
                          (unsigned)snap.battStage, (unsigned)snap.chgMa,
                          (int)snap.battTempC, snap.usbPresent ? 1 : 0);
            Serial.printf("fails=qin=%lu qaudio=%lu qnet=%lu fs=%lu nvs=%lu\n",
                          (unsigned long)hwBusInputDropCount(),
                          (unsigned long)hwAudioQueueDropCount(),
                          (unsigned long)netPublishQueueDropCount(),
                          (unsigned long)hwAudioFsFailCount(),
                          (unsigned long)settingsNvsFailCount());
            {
              // 音效链路：aq=入队 ap=播放 al=中断 sk=录音抢占，对不上就是链路问题不是音效问题。
              const AudioDiag ad = hwAudioDiag();
              Serial.printf("audio=aq=%lu ap=%lu al=%lu sk=%lu pa=%d force=%d delay=%lu amp=%u\n",
                            (unsigned long)ad.tonesQueued, (unsigned long)ad.tonesPlayed,
                            (unsigned long)ad.tonesAborted, (unsigned long)ad.tonesRecSkip,
                            ad.paOn ? 1 : 0, (int)ad.paForce,
                            (unsigned long)ad.paDelayMs, (unsigned)ad.amp);
            }
          } else if (strcmp(cmd, "sfxdiag") == 0) {
            // 运行时改功放 / 振幅，配合 {"cmd":"tone"} 做对照实验，不用重烧。
            //   pa       : -1 自动（默认） / 0 强制关 / 1 强制开
            //   delayMs  : 功放上电到出声的等待（默认 150，真机实测建立时间）
            //   amp      : 合成振幅（0 = 恢复默认 6000）
            if (doc.containsKey("pa"))      hwAudioSetPaForce((int8_t)(doc["pa"] | -1));
            if (doc.containsKey("delayMs")) hwAudioSetPaDelayMs((uint32_t)(doc["delayMs"] | 150));
            if (doc.containsKey("amp"))     hwAudioSetAmp((uint16_t)(doc["amp"] | 0));
            const AudioDiag ad = hwAudioDiag();
            Serial.printf("{\"sfxdiag\":{\"pa\":%d,\"force\":%d,\"delay\":%lu,\"amp\":%u}}\n",
                          ad.paOn ? 1 : 0, (int)ad.paForce,
                          (unsigned long)ad.paDelayMs, (unsigned)ad.amp);
          } else if (strcmp(cmd, "tone") == 0) {
            // 任意参数发声，隔离「是否被调用」与「是否真的响」。
            const int f0  = doc["f0"]  | 1000;
            const int f1  = doc["f1"]  | f0;
            const int ms  = doc["ms"]  | 60;
            const int vol = doc["vol"] | 75;
            hwTone((uint16_t)(f0 < 20 ? 20 : f0), (uint16_t)(f1 < 20 ? 20 : f1),
                   (uint16_t)(ms < 1 ? 1 : (ms > 3000 ? 3000 : ms)),
                   (uint8_t)(vol < 0 ? 0 : (vol > 100 ? 100 : vol)));
            Serial.printf("{\"tone\":{\"f0\":%d,\"f1\":%d,\"ms\":%d,\"vol\":%d}}\n",
                          f0, f1, ms, vol);
          } else if (strcmp(cmd, "bat") == 0) {
            // Machine-readable power dump for the real-hardware acceptance run.
            HwBattery b = hwBattery();
            BatteryCal cal = hwBatteryCal();
            PowerWatermark wm = hwPowerWatermark();
            const unsigned long durSec = (wm.durMs + 500u) / 1000u;
            Serial.printf("{\"bat\":{\"pct\":%d,\"mv\":%d,\"stage\":%u,\"chg\":%u,"
                          "\"limited\":%s,\"tempCap\":%s,\"usb\":%s,\"vbusLim\":%s,"
                          "\"tmp\":%d,\"gauge\":%d,\"raw\":%u,\"compMv\":%u,"
                          "\"effMa\":%u,\"bootMv\":%u,\"seed\":%d,\"pwrLost\":%s,"
                          "\"mohm\":%u,\"mah\":%u,\"vbusMv\":%u,\"vsysMv\":%u,"
                          "\"thermReg\":%s,\"onSrc\":%u,\"offSrc\":%u,"
                          "\"vbusLimMv\":%u,\"chgLed\":\"%s\",\"wdt\":%u,"
                          "\"wm\":{\"dur\":%lu,\"sp\":%u,\"vmin\":%u,\"vmax\":%u,"
                          "\"vsmin\":%u,\"vbmin\":%u,\"tmax\":%d,\"vlimS\":%u,"
                          "\"tregS\":%u,\"tcapS\":%u,\"scrS\":%u,\"aodS\":%u}}}\n",
                          b.pct, b.mV, (unsigned)b.stage, (unsigned)b.chgMa,
                          b.chargeLimited ? "true" : "false",
                          b.chargeTempCapped ? "true" : "false",
                          b.usbPresent ? "true" : "false",
                          b.vbusLimited ? "true" : "false",
                          b.tempC, (int)b.gaugePct,
                          (unsigned)b.rawPct, (unsigned)b.compMv,
                          (unsigned)b.effMa, (unsigned)b.bootMv,
                          (int)b.seedPct, b.seedPowerLost ? "true" : "false",
                          (unsigned)cal.chgMohm, (unsigned)cal.designMah,
                          (unsigned)b.vbusMv, (unsigned)b.vsysMv,
                          b.thermReg ? "true" : "false",
                          (unsigned)b.pwrOnSrc, (unsigned)b.pwrOffSrc,
                          (unsigned)b.vbusVolLimMv,
                          b.chgLedOff ? "off" : "auto",
                          b.wdtEnabled ? (unsigned)b.wdtTimeoutSec : 0u,
                          durSec, (unsigned)wm.startPct,
                          (unsigned)wm.vbatMinMv, (unsigned)wm.vbatMaxMv,
                          (unsigned)wm.vsysMinMv, (unsigned)wm.vbusMinMv,
                          (int)wm.tmpMaxC,
                          (unsigned)powerMsToClampedSec(wm.vbusLimMs),
                          (unsigned)powerMsToClampedSec(wm.thermRegMs),
                          (unsigned)powerMsToClampedSec(wm.tempCapMs),
                          (unsigned)powerMsToClampedSec(wm.screenOnMs),
                          (unsigned)powerMsToClampedSec(wm.aodMs));
          } else if (strcmp(cmd, "batcal") == 0) {
            if ((doc["reset"] | 0) != 0) hwPowerResetCal();
            BatteryCal cal = hwBatteryCal();
            Serial.printf("{\"batcal\":{\"chgMohm\":%u,\"designMah\":%u,\"cvTauMs\":%lu,"
                          "\"fullRestMv\":%u,\"lowAnchorMv\":%u,\"limitPct\":%u,"
                          "\"rSamples\":%u,\"capSamples\":%u,\"cvSamples\":%u}}\n",
                          (unsigned)cal.chgMohm, (unsigned)cal.designMah,
                          (unsigned long)cal.cvTauMs,
                          (unsigned)cal.fullRestMv, (unsigned)cal.lowAnchorMv,
                          (unsigned)settingsGet().chargeLimitPct,
                          (unsigned)cal.rSamples, (unsigned)cal.capSamples,
                          (unsigned)cal.cvSamples);
          } else if (strcmp(cmd, "reprov") == 0) {
            netRequestReprovision();
          } else if (strcmp(cmd, "wifi") == 0) {
            const char* ssid = doc["ssid"] | "";
            const char* pass = doc["pass"] | "";
            if (ssid[0]) netRequestWifiConnect(ssid, pass);
          } else if (strcmp(cmd, "page") == 0) {
            const char* p = doc["page"] | "home";
            const uint32_t serialNowMs = millis();
            const UiPage prevSerialPage = nav.currentPage();
            if (strcmp(p, "home") == 0)          { nav.switchPage(UiPage::HOME, serialNowMs); needFull = true; }
            else if (strcmp(p, "quota") == 0)    { nav.switchPage(UiPage::QUOTA, serialNowMs); needFull = true; }
            else if (strcmp(p, "rank") == 0)     { nav.switchPage(UiPage::RANK, serialNowMs); needFull = true; }
            else if (strcmp(p, "detail") == 0)   { nav.switchPage(UiPage::DETAIL, serialNowMs); needFull = true; }
            else if (strcmp(p, "settings") == 0) { nav.switchPage(UiPage::SETTINGS, serialNowMs); pageSettingsSetTab(0); needFull = true; }
            else if (strcmp(p, "settings_adv") == 0 || strcmp(p, "settings_sound") == 0) { nav.switchPage(UiPage::SETTINGS, serialNowMs); pageSettingsSetTab(2); needFull = true; }
            else if (strcmp(p, "settings_power") == 0 || strcmp(p, "settings_batt") == 0) { nav.switchPage(UiPage::SETTINGS, serialNowMs); pageSettingsSetTab(3); needFull = true; }
            else if (strcmp(p, "settings_display") == 0 || strcmp(p, "settings_aod") == 0) { nav.switchPage(UiPage::SETTINGS, serialNowMs); pageSettingsSetTab(1); needFull = true; }
            else if (strcmp(p, "tokens") == 0)   { nav.switchPage(UiPage::TOKENS, serialNowMs); needFull = true; }
            else if (strcmp(p, "chat") == 0)     { nav.switchPage(UiPage::CHAT, serialNowMs); needFull = true; }
            if (prevSerialPage == UiPage::HOME && nav.currentPage() != UiPage::HOME) {
              novaStateWithLock([](NovaState& s) { s.dockExpanded = false; });
            }
            s_pendingInteract = true;
          } else if (strcmp(cmd, "theme") == 0) {
            // 验收用：直接切主题（setting 落盘 + 立即 applyTheme），省掉戳设置页的来回。
            const int tv = doc["v"] | settingsGet().uiTheme;
            if (tv >= 0 && tv <= 2) {
              settingsApplyAction(UiAction::SET_THEME, tv);
              nav.applyTheme((ui::UiTheme)tv, millis());
              needFull = true;
              s_pendingInteract = true;
            }
          } else if (strcmp(cmd, "tap") == 0) {
            // 真机验收用：把手动戳屏变成可重放的命令。
            // UI 任务里才拿得到 nav / handleAction，这里只放下坐标。
            s_pendingTapX = (int16_t)(doc["x"] | 0);
            s_pendingTapY = (int16_t)(doc["y"] | 0);
            s_pendingTap = true;
          } else if (strcmp(cmd, "demo") == 0) {
            int anim = doc["anim"] | -1;
            pageHomeSetDemoOverride(anim);
            needFull = true;
          } else if (strcmp(cmd, "statrate") == 0) {
            // 采数用：临时把 stat 上行从 30s 改密（5..300s，0=默认）
            netSetStatIntervalMs((uint32_t)(doc["ms"] | 0));
          } else if (strcmp(cmd, "pwr") == 0) {
            int pr = doc["profile"] | 0;
            if (pr < 0 || pr > 2) pr = 0;
            settingsMut().powerProfile = (PowerProfile)pr;
            settingsSave();
            needFull = true;
          } else if (strcmp(cmd, "aod") == 0) {
            int am = doc["on"] | 255;
            if (am >= 0 && am <= 2) {
              settingsMut().aodMode = (uint8_t)am;
              settingsSave();
              needFull = true;
            }
          } else if (strcmp(cmd, "aodforce") == 0) {
            s_aodForceReq = (doc["on"] | 0) ? 1 : 0;
          } else if (strcmp(cmd, "aodidle") == 0) {
            // 验收用：把进入阈值临时改短（策略层下限 30s）
            int sec = doc["sec"] | 120;
            if (sec < 30) sec = 30;
            if (sec > 600) sec = 600;
            settingsMut().aodIdleSec = (uint16_t)sec;
            settingsSave();
          } else if (strcmp(cmd, "sd") == 0) {
            hwSdPrintStatus(true);
          } else if (strcmp(cmd, "sdtest") == 0) {
            hwSdRunSelfTest();
          } else if (strcmp(cmd, "sdformat") == 0) {
            if (strcmp(doc["confirm"] | "", "FAT32") == 0) {
              hwSdFormat();
            } else {
              Serial.println("{\"sdformat\":{\"ok\":false,\"err\":\"confirm_required\"}}");
            }
          } else if (strcmp(cmd, "sdmkdir") == 0) {
            const char* p = doc["path"] | "";
            bool ok = hwSdMkdir(p);
            Serial.printf("{\"sdmkdir\":{\"ok\":%s,\"path\":\"%s\"}}\n", ok ? "true" : "false", p);
          } else if (strcmp(cmd, "sdput") == 0) {
            const char* p = doc["path"] | "";
            bool append = doc["append"] | false;
            const char* b64 = doc["b64"] | "";
            size_t b64Len = strlen(b64);
            uint8_t raw[960];
            size_t outLen = 0;
            bool ok = (b64Len > 0) &&
                      (mbedtls_base64_decode(raw, sizeof(raw), &outLen,
                                             (const unsigned char*)b64, b64Len) == 0) &&
                      hwSdWriteFileChunk(p, append, raw, outLen);
            Serial.printf("{\"sdput\":{\"ok\":%s,\"bytes\":%u}}\n", ok ? "true" : "false", (unsigned)outLen);
          } else if (strcmp(cmd, "pet") == 0) {
            const char* p = doc["pet"] | "";
            uint8_t want = (strcmp(p, "clawd") == 0 || (doc["pet"] | -1) == 1) ? 1 : 0;
            settingsMut().petKind = want;
            settingsSave();
            char nextRoot[64];
            bool missingClawd = false;
            resolveActivePetRoot(want, nextRoot, sizeof(nextRoot), &missingClawd);
            bool switched = nvaSwitchRoot(nextRoot);
            netPublishPrefs();
            needFull = true;
            Serial.printf("{\"pet\":{\"want\":%u,\"ok\":%s,\"root\":\"%s\",\"missing\":%s}}\n",
                          (unsigned)want, switched ? "true" : "false", nvaRootDir(),
                          missingClawd ? "true" : "false");
          } else if (strcmp(cmd, "trace") == 0) {
            // 飞行记录仪：录制窗口内不打串口日志（零干扰帧率），到期自动吐出 TRAC_BEGIN..TRAC_END。
            const int durMs = doc["ms"] | 1500;
            if (durMs <= 0) {
              s_flightRec.stopNow();
            } else {
              s_flightRec.start((uint64_t)esp_timer_get_time(), (uint32_t)durMs);
            }
          } else if (strcmp(cmd, "swipe") == 0) {
            const int16_t x0 = (int16_t)(doc["x0"] | (UI_W - 40));
            const int16_t y0 = (int16_t)(doc["y0"] | (UI_H / 2));
            const int16_t x1 = (int16_t)(doc["x1"] | 40);
            const int16_t y1 = (int16_t)(doc["y1"] | y0);
            const uint32_t durMs = (uint32_t)(doc["ms"] | 180);
            s_gestureInj.startSwipe(x0, y0, x1, y1, durMs, millis());
            s_pendingInteract = true;
          } else if (strcmp(cmd, "hold") == 0) {
            const int16_t x = (int16_t)(doc["x"] | (UI_W / 2));
            const int16_t y = (int16_t)(doc["y"] | (UI_H - 48));
            const int16_t endX = (int16_t)(doc["endX"] | x);
            const int16_t endY = (int16_t)(doc["endY"] | y);
            const uint32_t holdMs = (uint32_t)(doc["ms"] | 800);
            const uint32_t moveMs = (uint32_t)(doc["moveMs"] | 140);
            s_gestureInj.startHold(x, y, holdMs, endX, endY, moveMs, millis());
            s_pendingInteract = true;
          } else if (strcmp(cmd, "trans") == 0) {
            const int8_t pid = parseSerialPageId(doc["page"] | "quota");
            if (pid >= 0) {
              s_pendingTransPage = pid;
              s_pendingTransDir = (int8_t)(doc["dir"] | 1);
              s_pendingInteract = true;
            }
          }
        }
      } else if (strstr(line, "shot") != nullptr) {
        sendUsbScreenshot();
        fpsFrames = 0;
        fpsWindowStartUs = esp_timer_get_time();
        nextFrameAt = fpsWindowStartUs;
      } else if (strstr(line, "reprov") != nullptr) {
        netRequestReprovision();
      }
      pos = 0;
    } else if (pos + 1 < sizeof(line)) {
      line[pos++] = ch;
    }
  }
}

void uiTaskFn(void*) {
  esp_task_wdt_add(nullptr);
  Arduino_Canvas* canvas = hwCanvas();
  UiNav nav;
  nav.init(settingsGet().homePage, millis());

  bool screenOff = false;
  bool dimmedForNap = false;
  bool needFull = true;
  bool uiAnimating = false;
  bool needRankList = false;
  bool wasRankFlinging = false;
  bool needSettingsList = false;
  bool wasSettingsAnim = false;
  bool wasApprovalActive = false;
  bool wasTokensAnim = false;
  bool needTokensSettle = false;
  bool needTokensHud = false;

  // v0.5.0：AOD + 观测
  bool     aodActive = false;
  bool     prevAodActive = false;
  bool     aodForced = false;       // 串口 aodforce 打开的验收模式
  uint32_t aodEnterMs = 0;
  NvaAnimKey aodPoseApplied = NvaAnimKey::COUNT;
  bool     swallowTap = false;      // 唤醒 AOD 的那一击不派发
  aod::RetireMachine    retire;
  aod::RetireStepResult retireRes;
  enum class AodFade : uint8_t { NONE, ENTER_DIM, ENTER_RISE, EXIT_DIM, EXIT_RISE };
  constexpr uint32_t kAodDimMs       = 250u;
  constexpr uint32_t kAodEnterRiseMs = 250u;
  constexpr uint32_t kAodExitRiseMs  = 180u;
  AodFade  aodFade        = AodFade::NONE;
  uint32_t aodFadeStartMs = 0;
  uint8_t  aodFadeFromRaw = 0;

  struct BrightCache {
    uint8_t  applied    = 255;
    uint16_t appliedRaw = 256;
    void invalidate() { applied = 255; appliedRaw = 256; }
  } bright;
  uint32_t uiBusyUs = 0;
  uint32_t decBusyUs = 0;
  uint32_t lastDecBusyUs = 0;
  uint8_t  uiBusyPct = 0;
  uint8_t  decBusyPct = 0;
  uint32_t drawCount = 0;
  uint32_t lastDrawMs = 0;
  float    drawFps = 0.0f;

  int16_t tpStartX = 0, tpStartY = 0, tpLastY = 0;
  bool    tpActive = false, tpDraggedV = false;
  bool    settingsGrab = false;   // 设置页里按下的那个滑块
  bool    chatHoldActive = false; // 命令方块页按住说话手势锁
  enum class PressPhase : uint8_t { NONE, FADE_IN, HELD, FADE_OUT };
  constexpr uint32_t kPressInMs     = 60u;
  constexpr uint32_t kPressOutMs    = 120u;
  constexpr uint8_t  kPressMaxAlpha = 46u;  // +18% 亮度反馈
  PressPhase pressPhase     = PressPhase::NONE;
  uint32_t   pressStartMs   = 0;
  uint8_t    pressAlpha     = 0;
  uint8_t    pressFadeFrom  = 0;
  bool       pressNeedsPush = false;
  ui::Rect   pressedRect{ 0, 0, 0, 0 };
  uint16_t*  pressCleanBuf  = nullptr;
  size_t     pressCleanCap  = 0;
  uint32_t key1DownAt = 0;
  bool     key1LongFired = false;
  uint32_t lastInteractMs = millis();
  bool     clickAnimActive = false;
  NvaAnimKey clickAnimKey = NvaAnimKey::CLICK;
  uint32_t clickSafetyEndMs = 0;
  uint32_t lastTapVoiceMs = 0;
  bool     oneShotActive = false;
  uint32_t oneShotSafetyEndMs = 0;
  NvaAnimKey oneShotKey = NvaAnimKey::SUCCESS;
  NvaAnimKey bgAutoKey = NvaAnimKey::IDLE;
  NvaAnimKey bgLastNonIdle = NvaAnimKey::QUOTA;
  uint8_t    bgPoolCursor = s_rtcBgPoolCursor;
  uint32_t   bgNextSwitchCycle = 1;
  bool       wasInBgPool = false;
  bool       bgResumePending = false;
  uint64_t   lastWakeTokenTotal = 0;
  NvaAnimKey heldWorkKey = NvaAnimKey::THINKING;
  uint32_t   lastWorkSwitchMs = 0;
  uint32_t   toolFreshUntilMs = 0;
  char       lastSeenTool[24] = "";
  uint32_t   lastWorkStateGen = 0;
  uint32_t   nextInterludeMs = 0;
  bool       workInterludeActive = false;
  NvaAnimKey workInterludeKey = NvaAnimKey::STRETCH;
  NvaAnimKey lastInterludeKey = NvaAnimKey::COUNT;
  uint32_t   workInterludeStartCycle = 0;
  uint32_t   workInterludeEndMs = 0;
  uint8_t    workInterludeCursor = 0;
  uint64_t   lastWorkTokenTotal = 0;

  uint32_t lastApGen = 0;
  uint32_t lastStateGen = 0;
  uint32_t lastQuotaGen = 0;
  uint32_t lastRankGen = 0;
  uint32_t lastChoreoGen = 0;
  uint32_t lastTokenGen = 0;
  uint32_t lastRecGen = 0;
  uint32_t lastChatGen = 0;
  uint32_t lastBoardGen = 0;
  uint32_t lastRecMeterDrawMs = 0;
  uint32_t lastChatSecDrawMs = 0;
  uint8_t  lastRecLiveLevel = 255;
  uint32_t lastRecLiveDurBucket = 0;
  uint16_t lastRunCount = 0;

  novaStateWithLock([](NovaState& s) {
    s.recGainDb = settingsGet().micGainDb;
  });
  hwBusRequestMicGain(settingsGet().micGainDb);
  uint8_t  tapVoiceIdx = 0;
  bool     lastWifiUp = false;
  bool     lastApMode = false;
  bool     lastMqttUp = false;
  uint32_t lastMqttRxSeen = 0;
  bool     lastStaleFlag = false;
  uint32_t lastStaleShownSec = 0;
  uint32_t lastQuotaBucket = 0;
  uint8_t  lastMinute = 255;
  uint8_t  lastSecond = 255;
  uint32_t lastUrgentBreathMs = 0;
  uint8_t  lastBattPct = 255;
  uint32_t lastBattDrawMs = 0;
  bool     lastUsbPresent = false;
  uint8_t  lastBattStage = 255;
  uint16_t lastDetailMv = 0;
  uint16_t lastDetailChgMa = 0;
  bool     lastDetailTempCap = false;
  uint32_t lastDetailDrawMs = 0;
  uint8_t  lastBurnStep = 0;
  uint8_t  lastRestPose = 0;
  uint32_t curCpuMhz = getCpuFrequencyMhz();

  uint32_t frame = 0;
  uint32_t fpsFrames = 0;
  int64_t  fpsWindowStartUs = esp_timer_get_time();
  float    curFps = 0.0f;
  float    lastHomeFps = 60.0f;
  uint32_t lastPushUs = 0;
  int64_t  nextFrameAt = esp_timer_get_time();

  auto applyCpuMhz = [&](uint32_t targetMhz) {
    if (targetMhz != curCpuMhz) {
      if (setCpuFrequencyMhz(targetMhz)) curCpuMhz = targetMhz;
    }
  };

  // 亮度去重：只有有效寄存值变化才写 QSPI。
  auto applyBrightRaw = [&](uint8_t raw, uint8_t effPct) {
    if (raw != bright.appliedRaw) {
      bright.appliedRaw = raw;
      hwDisplayBrightnessRaw(raw);
    }
    bright.applied = effPct;
  };

  auto clipToScreen = [](const ui::Rect& r) -> ui::Rect {
    int16_t x0 = r.x < 0 ? 0 : r.x;
    int16_t y0 = r.y < 0 ? 0 : r.y;
    int16_t x1 = (r.x + r.w) > UI_W ? UI_W : (int16_t)(r.x + r.w);
    int16_t y1 = (r.y + r.h) > UI_H ? UI_H : (int16_t)(r.y + r.h);
    return { x0, y0, (int16_t)(x1 - x0), (int16_t)(y1 - y0) };
  };

  auto rectsOverlap = [](const ui::Rect& a, const ui::Rect& b) -> bool {
    return a.w > 0 && a.h > 0 && b.w > 0 && b.h > 0 &&
           a.x < (b.x + b.w) && (a.x + a.w) > b.x &&
           a.y < (b.y + b.h) && (a.y + a.h) > b.y;
  };

  auto capturePressClean = [&](const ui::Rect& r) -> bool {
    if (!canvas || r.w <= 0 || r.h <= 0) return false;
    uint16_t* fb = canvas->getFramebuffer();
    if (!fb) return false;
    const size_t needPx = (size_t)r.w * (size_t)r.h;
    if (needPx > pressCleanCap) {
      free(pressCleanBuf);
      pressCleanBuf = (uint16_t*)heap_caps_malloc(needPx * sizeof(uint16_t),
                                                  MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
      if (!pressCleanBuf) pressCleanBuf = (uint16_t*)malloc(needPx * sizeof(uint16_t));
      pressCleanCap = pressCleanBuf ? needPx : 0;
    }
    if (!pressCleanBuf) return false;
    for (int16_t row = 0; row < r.h; row++) {
      memcpy(pressCleanBuf + (size_t)row * r.w,
             fb + (size_t)(r.y + row) * UI_W + r.x,
             (size_t)r.w * sizeof(uint16_t));
    }
    return true;
  };

  auto restorePressClean = [&](const ui::Rect& r) {
    if (!canvas || !pressCleanBuf || r.w <= 0 || r.h <= 0) return;
    uint16_t* fb = canvas->getFramebuffer();
    if (!fb) return;
    for (int16_t row = 0; row < r.h; row++) {
      memcpy(fb + (size_t)(r.y + row) * UI_W + r.x,
             pressCleanBuf + (size_t)row * r.w,
             (size_t)r.w * sizeof(uint16_t));
    }
  };

  auto cancelPress = [&]() {
    pressPhase = PressPhase::NONE;
    pressAlpha = 0;
    pressFadeFrom = 0;
    pressNeedsPush = false;
  };

  auto startPressIn = [&](const ui::Rect& rawRect, uint32_t ms) {
    ui::Rect r = clipToScreen(rawRect);
    if (r.w <= 0 || r.h <= 0) return;
    // 若上一块按下高亮还在回落，先恢复其干净区域并推屏，避免残影被新快照吃进底色。
    if (pressPhase == PressPhase::FADE_OUT && pressAlpha > 0) {
      restorePressClean(pressedRect);
      hwDisplayPushRect(pressedRect.x, pressedRect.y, pressedRect.w, pressedRect.h);
    }
    if (!capturePressClean(r)) {
      cancelPress();
      return;
    }
    pressedRect = r;
    pressPhase = PressPhase::FADE_IN;
    pressStartMs = ms;
    pressAlpha = 0;
    pressFadeFrom = 0;
    pressNeedsPush = false;
  };

  auto startPressOut = [&](uint32_t ms) {
    if (pressPhase != PressPhase::FADE_IN && pressPhase != PressPhase::HELD) return;
    if (pressPhase == PressPhase::FADE_IN) {
      float p = ease::outCubic(ease::progress(ms, pressStartMs, kPressInMs));
      pressAlpha = (uint8_t)lroundf((float)kPressMaxAlpha * p);
    }
    if (pressAlpha == 0) {
      cancelPress();
      return;
    }
    pressPhase = PressPhase::FADE_OUT;
    pressFadeFrom = pressAlpha;
    pressStartMs = ms;
    pressNeedsPush = false;
  };

  auto syncPressAfterDraw = [&](const ui::Rect& drawnRect) {
    if (!rectsOverlap(pressedRect, drawnRect)) return;
    if (pressPhase == PressPhase::NONE) {
      pressNeedsPush = false;
      return;
    }
    if (capturePressClean(pressedRect) && pressAlpha > 0) {
      ui::drawPressedOverlay(*canvas, pressedRect, 12, pressAlpha);
    }
    pressNeedsPush = false;
  };

  for (;;) {
    esp_task_wdt_reset();
    uint32_t nowMs = millis();
    pollSerialCommands(nav, needFull, fpsFrames, fpsWindowStartUs, nextFrameAt);

    const NovaSettings& cfg = settingsGet();
    BusSnapshot snap = hwBusSnapshot();
    netSetPowerState(snap.battery.usbPresent);
    uint8_t burnStep = (uint8_t)((nowMs / 30000u) % 25u);

    // Update shared NovaState hardware fields.
    novaStateWithLock([&](NovaState& s) {
      // curFps 才是当前页的真实帧率；lastHomeFps 是主屏残留，
      // 在别的页读 stat 会被它骗（曾把 40ms/帧 报成 60fps）。
      s.fps        = curFps;
      s.pushUs     = lastPushUs;
      s.freeHeap   = esp_get_free_heap_size();
      s.freePsram  = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
      s.battMv     = snap.battery.mV;
      s.battPct    = snap.battery.pct;
      s.usbPresent = snap.battery.usbPresent;
      s.charging   = snap.battery.charging;
      s.battStage        = snap.battery.stage;
      s.battTempC        = (int8_t)snap.battery.tempC;
      s.chgMa            = snap.battery.chgMa;
      s.chargeLimited    = snap.battery.chargeLimited;
      s.chargeTempCapped = snap.battery.chargeTempCapped;
      s.gaugePct         = snap.battery.gaugePct;
      s.faceDown   = snap.faceDown;
      s.hour       = snap.time.H;
      s.minute     = snap.time.M;
      s.second     = snap.time.S;
      s.timeValid  = snap.timeValid;
      s.nowMs      = nowMs;
      s.cpuMhz     = (uint16_t)curCpuMhz;
      s.burnInStep = burnStep;

      // Auto-expire approval on device side after TTL.
      if (s.approvalActive && s.apTtlMs > 0 && (nowMs - s.apArrivedMs >= s.apTtlMs)) {
        s.approvalActive = false;
        s.apGen++;
      }
    });

    static NovaState st;
    novaStateRead(&st);

    const HwRecSnapshot recSnap = hwAudioRecSnapshot();
    if (recSnap.recording) {
      lastInteractMs = nowMs;
      novaStateWithLock([&](NovaState& s) {
        s.recState = 1;
        s.recLevel = recSnap.liveLevel;
        s.recDurMs = recSnap.durMs;
        s.recPeakDb = recSnap.peakDb;
        s.recRmsDb = recSnap.rmsDb;
        s.recClipPermille = recSnap.clipPermille;
      });
      st.recState = 1;
      st.recLevel = recSnap.liveLevel;
      st.recDurMs = recSnap.durMs;
      st.recPeakDb = recSnap.peakDb;
      st.recRmsDb = recSnap.rmsDb;
      st.recClipPermille = recSnap.clipPermille;
      const uint32_t durBucket = recSnap.durMs / 100u;
      if (!aodActive && !screenOff && !dimmedForNap && !st.approvalActive &&
          nav.currentPage() == UiPage::CHAT &&
          (uint32_t)(nowMs - lastRecMeterDrawMs) >= 83u &&
          (recSnap.liveLevel != lastRecLiveLevel || durBucket != lastRecLiveDurBucket)) {
        lastRecMeterDrawMs = nowMs;
        lastRecLiveLevel = recSnap.liveLevel;
        lastRecLiveDurBucket = durBucket;
        needFull = true;
      }
    } else if (recSnap.clipReady) {
      hwAudioRecConsumeReady();
      lastInteractMs = nowMs;
      novaStateWithLock([&](NovaState& s) {
        s.recHasClip = true;
        s.recClipId = recSnap.clipId;
        s.recDurMs = recSnap.durMs;
        s.recPeakDb = recSnap.peakDb;
        s.recRmsDb = recSnap.rmsDb;
        s.recClipPermille = recSnap.clipPermille;
        s.recState = 2;  // UPLOADING
        s.recUploadPct = 0;
        s.recWaitStartMs = 0;
        s.recErr[0] = '\0';
        s.recGen++;
      });
      novaStateRead(&st);
      if (!netStartMicUpload(recSnap.pcmData, recSnap.sampleCount, recSnap.clipId,
                             recSnap.gainDb, recSnap.durMs, recSnap.peakDb,
                             recSnap.rmsDb, recSnap.clipPermille)) {
        novaStateRead(&st);
      }
      playPetSfx(SfxKind::NAV_CONFIRM, cfg.soundPct);
      needFull = true;
    }

    auto setChatToast = [&](const char* msg) {
      novaStateWithLock([&](NovaState& s) {
        novaSafeUtf8Copy(s.boardToast, sizeof(s.boardToast), msg);
        s.boardToastStartMs = nowMs;
        s.boardGen++;
      });
    };

    auto confirmAndSendChatDraft = [&](const char* mode) {
      uint16_t did = 0;
      char dtext[NOVA_CHAT_TEXT_MAX + 1] = {};
      char targetId[48] = {};
      bool sent = false;
      bool tooLong = false;
      novaStateWithLock([&](NovaState& s) {
        if (!s.chatDraftActive) return;
        // 草稿在 ASR 阶段被截过就整条拒发：宁可让主人重说一句，也不把半句话送进会话。
        if (s.chatDraftTruncated) {
          tooLong = true;
          novaSafeUtf8Copy(s.boardToast, sizeof(s.boardToast), "超过 100 字，请重说");
          s.boardToastStartMs = nowMs;
          s.boardGen++;
          return;
        }
        const BoardSession* target = novaBoardFind(s, s.boardTargetId);
        if (!target || target->state == BoardSessState::WAIT) {
          target = novaBoardDefaultTarget(s);
        }
        if (!target) {
          novaSafeUtf8Copy(s.boardToast, sizeof(s.boardToast), "请先选可用会话");
          s.boardToastStartMs = nowMs;
          s.boardGen++;
          return;
        }
        did = s.chatDraftId;
        novaSafeUtf8Copy(dtext, sizeof(dtext), s.chatDraftText);
        novaSafeUtf8Copy(targetId, sizeof(targetId), target->id);
        novaSafeUtf8Copy(s.boardTargetId, sizeof(s.boardTargetId), target->id);
        if (dtext[0]) {
          s.chatWaitingReply = true;
          s.recErr[0] = '\0';
          if (s.recState == 5) s.recState = 0;
          s.chatDelivery.kind = ChatDelivKind::SENT;
          s.chatDelivery.id = did;
          s.chatDelivery.queuePos = 1;
          s.chatDelivery.secs = 0;
          s.chatDelivery.updatedMs = nowMs;
          novaSafeUtf8Copy(s.chatDelivery.targetId, sizeof(s.chatDelivery.targetId), target->id);
          novaSafeUtf8Copy(s.chatDelivery.targetName, sizeof(s.chatDelivery.targetName), target->name);
          s.chatDelivery.text[0] = '\0';
          s.boardExpandedId[0] = '\0';
          sent = true;
        }
        s.chatDraftActive = false;
        s.chatDraftText[0] = '\0';
        s.chatDraftTruncated = false;
        s.chatGen++;
        s.boardGen++;
      });
      if (tooLong) {
        playPetSfx(SfxKind::DENY, cfg.soundPct);
        novaStateRead(&st);
        needFull = true;
        return;
      }
      if (sent && dtext[0]) {
        netPublishChatSend(did, dtext, targetId, mode ? mode : "queue");
        playPetSfx(SfxKind::NAV_CONFIRM, cfg.soundPct);
      } else {
        playPetSfx(SfxKind::DENY, cfg.soundPct);
      }
      novaStateRead(&st);
      needFull = true;
    };

    const bool chatBusy = (st.recState == 1) || (st.recState == 2) ||
                          (st.recState == 3) || (st.recState == 4) ||
                          st.chatDraftActive || st.chatWaitingReply;
    if (chatBusy) {
      lastInteractMs = nowMs;
    }
    if (st.recState == 3 || st.recState == 4) {
      bool timedOut = false;
      novaStateWithLock([&](NovaState& s) {
        timedOut = novaRecCheckWaitTimeout(s, nowMs);
      });
      if (timedOut) {
        novaStateRead(&st);
        needFull = true;
      }
    }
    if (st.boardToast[0] && nowMs >= st.boardToastStartMs &&
        (uint32_t)(nowMs - st.boardToastStartMs) >= 1500u) {
      novaStateWithLock([](NovaState& s) {
        s.boardToast[0] = '\0';
        s.boardGen++;
      });
      novaStateRead(&st);
    }

    // ── AOD（熄屏待机）状态机 ────────────────────────────────────────
    // 闲置只看端侧输入（触摸/按键/PEK）。宿主的运行会话不参与判定：
    // 一个跑五六个小时的任务也该在 N 分钟后进表盘，不能亮一整天。
    // 进入阈值：电池常开时压到 batSleepSec，否则「30 秒先熄屏、120 秒才想进 AOD」永远轮不到。
    uint32_t aodThresholdMs = aod::idleMsFor(cfg.aodIdleSec);
    if (cfg.aodMode == aod::ALWAYS && !snap.battery.usbPresent) {
      const uint32_t sleepMs =
          (uint32_t)(cfg.batSleepSec >= 10 ? cfg.batSleepSec : 30) * 1000u;
      if (sleepMs < aodThresholdMs) aodThresholdMs = sleepMs;
    }
    auto currentBrightRaw = [&]() -> uint8_t {
      return (bright.appliedRaw <= 255u) ? (uint8_t)bright.appliedRaw
                                         : hwDisplayPctToRaw(cfg.brightPct);
    };
    auto beginAodEnter = [&]() {
      if (screenOff || dimmedForNap) {
        aodActive = true;
        aodEnterMs = nowMs;
        aodFade = AodFade::NONE;
        bright.invalidate();
        needFull = true;
      } else if (!aodActive && aodFade != AodFade::ENTER_DIM) {
        aodFade = AodFade::ENTER_DIM;
        aodFadeStartMs = nowMs;
        aodFadeFromRaw = currentBrightRaw();
      }
    };
    auto beginAodExit = [&](bool clearForced, bool urgent) {
      if (clearForced) aodForced = false;
      if (aodActive) {
        if (urgent || screenOff || dimmedForNap) {
          aodActive = false;
          aodPoseApplied = NvaAnimKey::COUNT;
          needFull = true;
          aodFade = (screenOff || dimmedForNap) ? AodFade::NONE : AodFade::EXIT_RISE;
          aodFadeStartMs = nowMs;
          aodFadeFromRaw = currentBrightRaw();
          if (aodFade == AodFade::NONE) bright.invalidate();
        } else if (aodFade != AodFade::EXIT_DIM) {
          aodFade = AodFade::EXIT_DIM;
          aodFadeStartMs = nowMs;
          aodFadeFromRaw = currentBrightRaw();
        }
      } else if (aodFade == AodFade::ENTER_DIM) {
        aodFade = (screenOff || dimmedForNap) ? AodFade::NONE : AodFade::EXIT_RISE;
        aodFadeStartMs = nowMs;
        aodFadeFromRaw = currentBrightRaw();
      }
    };

    if (s_aodForceReq >= 0) {
      aodForced = (s_aodForceReq == 1);
      s_aodForceReq = -1;
      if (aodForced) {
        beginAodEnter();
      } else {
        lastInteractMs = nowMs;
        beginAodExit(true, false);
      }
    }
    if (aodActive) {
      retire.reset();
      retireRes = aod::RetireStepResult{};
      const bool exitNow = !aodForced &&
          aod::shouldExit(cfg.aodMode, snap.battery.usbPresent, st.approvalActive,
                          st.wifiApMode, screenOff, st.battPct);
      if (exitNow) {
        const bool urgent = st.approvalActive || st.wifiApMode || screenOff;
        beginAodExit(false, urgent);
      }
    } else if (!aodForced) {
      const uint32_t idleSinceInput = aod::idleSince(nowMs, lastInteractMs);
      const bool aodEligible = aod::shouldEnter(
          cfg.aodMode, snap.battery.usbPresent, st.approvalActive, st.wifiApMode,
          screenOff, dimmedForNap, idleSinceInput, aodThresholdMs);
      const bool offUsbIdleEligible =
          (cfg.aodMode == aod::OFF && snap.battery.usbPresent && !st.approvalActive &&
           !st.wifiApMode && !screenOff && !dimmedForNap && idleSinceInput >= 300000u);
      const NvaAnimKey frontKey = nvaActiveState();
      aod::RetireInput ri{};
      ri.nowMs = nowMs;
      ri.canRetire = aodEligible || offUsbIdleEligible;
      ri.retireToAod = aodEligible;
      ri.onHomePage = (nav.currentPage() == UiPage::HOME);
      ri.nvaReady = nvaAvailable();
      ri.busyTask = (st.run > 0 || st.wait > 0 || st.approvalActive);
      ri.walking = pageHomeIsWalking();
      ri.animKey = (uint8_t)frontKey;
      ri.isYawnPose = (frontKey == NvaAnimKey::YAWN);
      ri.isSleepPose = (frontKey == NvaAnimKey::SLEEP);
      ri.isCalmPose = !nvaIsSwitching() &&
                      (frontKey == NvaAnimKey::IDLE || frontKey == NvaAnimKey::SLEEP);
      ri.oneShotActive = clickAnimActive || oneShotActive;
      ri.oneShotEnded = nvaIsEnded();
      ri.loopCycles = nvaLoopCycles();

      retireRes = retire.step(ri);
      if (retireRes.bookmarkAdvance) {
        pageHomeBookmarkAdvance(st, true);
        if (bgAutoKey != NvaAnimKey::IDLE) bgResumePending = true;
        s_rtcBgPoolCursor = bgPoolCursor;
      }
      if (retireRes.enterYawnNow) {
        clickAnimActive = false;
        oneShotActive = false;
        nvaSetState(NvaAnimKey::YAWN, true, true);
      }
      if (retireRes.enterAodNow) {
        beginAodEnter();
      }
    }
    if (aodFade == AodFade::ENTER_DIM && (st.approvalActive || st.wifiApMode)) {
      beginAodExit(false, true);
    }
    if (aodFade == AodFade::ENTER_DIM || aodFade == AodFade::EXIT_DIM) {
      if (screenOff || dimmedForNap) {
        if (aodFade == AodFade::ENTER_DIM) {
          aodActive = true;
          aodEnterMs = nowMs;
          needFull = true;
        } else {
          aodActive = false;
          aodPoseApplied = NvaAnimKey::COUNT;
          needFull = true;
        }
        aodFade = AodFade::NONE;
        bright.invalidate();
      } else if ((uint32_t)(nowMs - aodFadeStartMs) >= kAodDimMs) {
        applyBrightRaw(0, 0);
        if (aodFade == AodFade::ENTER_DIM) {
          aodActive = true;
          aodEnterMs = nowMs;
          aodFade = AodFade::ENTER_RISE;
        } else {
          aodActive = false;
          aodPoseApplied = NvaAnimKey::COUNT;
          aodFade = AodFade::EXIT_RISE;
        }
        aodFadeStartMs = nowMs;
        aodFadeFromRaw = 0;
        needFull = true;
      }
    }

    // AOD 定格/微动姿势：始终展示睡觉动画（运行态由底部状态栏体现）。
    // 换姿势时重开 0.9s 解码窗口，或持续按功耗策略缓慢循环呼吸。
    if (aodActive) {
      const NvaAnimKey want = NvaAnimKey::SLEEP;
      if (want != aodPoseApplied) {
        aodPoseApplied = want;
        aodEnterMs = nowMs;
        nvaSetState(want, false);
        needFull = true;
      }
    }
    if (!prevAodActive && aodActive) {
      if (st.nTokenDays > 0) {
        lastWakeTokenTotal = st.tokenDays[st.nTokenDays - 1].tokens;
      }
    } else if (prevAodActive && !aodActive) {
      if (!screenOff && !dimmedForNap && !st.approvalActive && st.run == 0 && st.wait == 0 &&
          nav.currentPage() == UiPage::HOME && nvaAvailable()) {
        const uint32_t napMs = (nowMs >= aodEnterMs) ? (nowMs - aodEnterMs) : 0u;
        oneShotKey = (napMs >= 300000u) ? NvaAnimKey::STRETCH : NvaAnimKey::WAKE_UP;
        oneShotActive = true;
        oneShotSafetyEndMs = nowMs + 11500u;
        nvaSetState(oneShotKey, true, true);
        pageHomeShowBubble((oneShotKey == NvaAnimKey::STRETCH) ? "睡饱伸个懒腰~" : "唔...醒啦主人!",
                           4500u, nowMs);
        bgResumePending = true;
      }
    }
    prevAodActive = aodActive;

    // 观测字段：探针从 stat 读这些，别让它们跟主状态错过一整轮。
    novaStateWithLock([&](NovaState& s) {
      s.month = snap.time.Mo;
      s.day = snap.time.D;
      s.dow = snap.time.dow;
      s.aodActive = aodActive;
      s.pwrProfile = (uint8_t)cfg.powerProfile;
      s.effBright = (bright.applied <= 100) ? bright.applied : cfg.brightPct;
      s.lcdOff = (screenOff || dimmedForNap);
      s.uiBusyPct = uiBusyPct;
      s.decBusyPct = decBusyPct;
      s.drawFps = drawFps;
      s.lastDrawMs = lastDrawMs;
      s.drawCount = drawCount;
      s.txPower = netTxPowerApplied();
    });

    hwPowerSetAodActive(aodActive);
    if (st.mqttConnected) {
      static uint32_t lastPwrDrainMs = 0;
      if ((uint32_t)(nowMs - lastPwrDrainMs) >= 100u) {
        PowerEvent pe;
        if (hwPowerPeekEvent(&pe) && netPublishPowerEvent(pe)) {
          hwPowerAckEvent();
          lastPwrDrainMs = nowMs;
          Serial.printf("[pwr] evt=%s seq=%lu pct=%u mv=%u vb=%u vs=%u mohm=%u\n",
                        battPwrEvtReasonStr(pe.reason), (unsigned long)pe.seq,
                        (unsigned)pe.pct, (unsigned)pe.mv,
                        (unsigned)pe.vbusMv, (unsigned)pe.vsysMv,
                        (unsigned)pe.chgMohm);
        }
      }
    }

    // CPU Dynamic Frequency Scaling (DFS via PLL 240/160/80 MHz, keeping APB >= 80 MHz).
    bool activeDemand = st.approvalActive || st.run > 0 || st.wait > 0 ||
                        chatBusy || ((nowMs - lastInteractMs) < 10000u);
    frame_policy::DfsInput dfsIn{};
    dfsIn.aodActive      = aodActive;
    dfsIn.screenOff      = screenOff;
    dfsIn.dimmedForNap   = dimmedForNap;
    dfsIn.approvalActive = st.approvalActive;
    dfsIn.usbPresent     = snap.battery.usbPresent;
    dfsIn.activeDemand   = activeDemand;
    dfsIn.powerProfile   = (uint8_t)cfg.powerProfile;
    applyCpuMhz(frame_policy::decideCpuMhz(dfsIn));

    // Process discrete input events from task_bus.
    auto wakeScreen = [&]() {
      lastInteractMs = nowMs;
      if (screenOff) {
        hwDisplaySleep(false);
        screenOff = false;
        bright.invalidate();   // 面板重开后必须重刷一次
        needFull = true;
      }
      if (dimmedForNap) {
        dimmedForNap = false;
        bright.invalidate();
        needFull = true;
      }
    };

    auto makeSlidePillOpts = [&](UiPage fromP, UiPage toP, TransPillOpts* out) -> const TransPillOpts* {
      const int fromDot = uiPageRingIndex(fromP);
      const int toDot   = uiPageRingIndex(toP);
      if (fromDot < 0 || fromDot >= 6 || toDot < 0 || toDot >= 6 || fromDot == toDot) {
        return nullptr;
      }
      *out = { (int8_t)fromDot, (int8_t)toDot, 6,
               ui::burnOffsetX(st.burnInStep), ui::burnOffsetY(st.burnInStep) };
      return out;
    };

    auto playTransition = [&](TransKind kind, uint32_t ms,
                              const TransPillOpts* pills = nullptr) {
      uint16_t* from = nullptr;
      uint16_t* to   = nullptr;
      uint16_t* fb   = canvas ? canvas->getFramebuffer() : nullptr;
      if (screenOff || dimmedForNap || !canvas || !fb || !transBuffers(&from, &to)) {
        if (canvas && !screenOff && !dimmedForNap) {
          nav.draw(*canvas, st, cfg, frame, nowMs);
        }
        needFull = true;
        return;
      }
      const size_t fbBytes = (size_t)UI_W * UI_H * sizeof(uint16_t);
      memcpy(from, fb, fbBytes);
      cancelPress();
      applyCpuMhz(240);
      nav.draw(*canvas, st, cfg, frame, nowMs);
      memcpy(to, fb, fbBytes);
      const int64_t transT0Us = esp_timer_get_time();
      uiAnimating = true;
      transRun(*canvas, from, to, kind, ms, pills);
      uiAnimating = false;
      if (s_flightRec.isRecording()) {
        const int64_t transEndUs = esp_timer_get_time();
        diag::FlightSample ts{};
        ts.drawPushUs = (uint32_t)(transEndUs - transT0Us);
        ts.dmgW       = UI_W;
        ts.dmgH       = UI_H;
        ts.branch     = (uint8_t)diag::FrameBranch::TRANSITION;
        ts.targetFps  = 60u;
        ts.dmgCnt     = 1u;
        ts.page       = (uint8_t)nav.currentPage();
        ts.nvaState   = (uint8_t)nvaActiveState();
        ts.cpuMhz     = (uint8_t)curCpuMhz;
        ts.brtRaw     = currentBrightRaw();
        ts.flags      = diag::FLIGHT_TRANS | diag::FLIGHT_ANIM;
        s_flightRec.record((uint64_t)transEndUs, ts);
      }
      needFull = false;
      frame++;
      fpsFrames++;
    };

    // Handle approval arrival / dismissal transitions (placed after playTransition).
    if (st.apGen != lastApGen) {
      lastApGen = st.apGen;
      cancelPress();
      if (settingsGrab) {
        settingsGrab = false;
        pageSettingsCancelDrag();
      }
      if (st.approvalActive) {
        if (!snap.faceDown && screenOff) {
          hwDisplaySleep(false);
          screenOff = false;
          bright.invalidate();
        }
        if (!snap.faceDown) {
          playPetSfx(SfxKind::APPROVAL_ARRIVE, cfg.soundPct);
          lastInteractMs = nowMs;
        }
        if (!wasApprovalActive) {
          wasApprovalActive = true;
          if (!screenOff && !dimmedForNap && !snap.faceDown) {
            playTransition(TransKind::POP_IN, 200);
          } else {
            needFull = true;
          }
        } else {
          needFull = true;
        }
      } else if (wasApprovalActive) {
        wasApprovalActive = false;
        playTransition(TransKind::POP_OUT, 170);
      } else {
        needFull = true;
      }
    }

    // Raise WiFi power mode during approval, mic recording/upload/chat, or active interaction.
    bool needLowLatencyNet = st.approvalActive || st.wifiApMode ||
                             chatBusy || ((nowMs - lastInteractMs) < 5000);
    netSetPowerSave(needLowLatencyNet ? NetPsMode::PERFORMANCE : NetPsMode::LOW_POWER);

    auto handleAction = [&](const UiAction& act, int slideDir = 0, int swipeOrigin = -1) {
      if (act.kind == UiAction::NONE) return;
      if (act.kind != UiAction::PET_TAP || act.value == 2) needFull = true;
      switch (act.kind) {
        case UiAction::GO_PAGE: {
          UiPage prevPage = (swipeOrigin >= 0) ? (UiPage)swipeOrigin : nav.currentPage();
          UiPage newPage  = (UiPage)act.value;
          nav.switchPage(newPage, nowMs);
          if (prevPage == UiPage::SETTINGS && newPage != UiPage::SETTINGS) {
            settingsGrab = false;
          }
          if (prevPage == UiPage::HOME && newPage != UiPage::HOME && st.dockExpanded) {
            novaStateWithLock([](NovaState& s) { s.dockExpanded = false; });
            st.dockExpanded = false;
          }
          playPetSfx(SfxKind::NAV_TICK, cfg.soundPct);
          if (prevPage != UiPage::SETTINGS && newPage == UiPage::SETTINGS) {
            playTransition(TransKind::SHEET_UP, 220);
          } else if (prevPage == UiPage::SETTINGS && newPage != UiPage::SETTINGS) {
            playTransition(TransKind::SHEET_DOWN, 220);
          } else if (slideDir != 0) {
            TransPillOpts pillOpts;
            playTransition(slideDir > 0 ? TransKind::SLIDE_LEFT : TransKind::SLIDE_RIGHT,
                           kSlideTransMs, makeSlidePillOpts(prevPage, newPage, &pillOpts));
          }
          break;
        }
        case UiAction::TEST_SOUND:
          needFull = false;
          if (activeAudioPet() == 1) {
            sfxPlayClawdEvent("done", cfg.soundPct, st.hour, st.timeValid, cfg.quietHours);
          } else if (!sfxSpeakFile("/audio/tap0.adp", cfg.soundPct, st.hour, st.timeValid, cfg.quietHours)) {
            playPetSfx(SfxKind::NEW_EVENT, cfg.soundPct);
          }
          break;
        case UiAction::SYNC_HOST:
          netPublishSync();
          playPetSfx(SfxKind::NAV_CONFIRM, cfg.soundPct);
          break;
        case UiAction::REPROVISION:
          settingsGrab = false;
          netRequestReprovision();
          nav.switchPage(UiPage::HOME, nowMs);
          playPetSfx(SfxKind::NEW_EVENT, cfg.soundPct);
          break;
        case UiAction::CANCEL_PORTAL:
          netRequestCancelPortal();
          playPetSfx(SfxKind::NAV_CONFIRM, cfg.soundPct);
          break;
        case UiAction::PET_TAP:
          if (act.value == 0) {
            // 老固件 LittleFS 里只有 tap0-2，换了 assets 但没重刷文件系统时回退到旧三条。
            static constexpr const char* kLegacyTapVoices[3] = {
              "/audio/tap0.adp", "/audio/tap1.adp", "/audio/tap2.adp"
            };
            const NvaAnimKey tapKey =
                (act.extra >= 0 && act.extra < (int)NvaAnimKey::COUNT)
                    ? (NvaAnimKey)act.extra
                    : NvaAnimKey::CLICK;
            clickAnimKey = tapKey;
            clickAnimActive = true;
            oneShotActive = false;
            clickSafetyEndMs = nowMs + 13500u;
            if (!aodActive) nvaSetState(clickAnimKey, true, true);
            // 闸门跟着「实际音效长度」走：
            //   Clawd 的点击回应是 100~140ms 电子音 → 上一声播完就能再响，连点跟手；
            //   Nova 是 3~4.6 秒语音条 → 语音条播完才放行，也不再自己打断自己。
            // 老的写死 (nowMs - lastTapVoiceMs) >= 800u 是给语音条设的，
            // 套在 Clawd 上就变成 1~2 秒才出一声。
            if (!hwAudioBusy()) {
              lastTapVoiceMs = nowMs;
              if (activeAudioPet() == 1) {
                sfxPlayClawdReaction((uint8_t)tapKey, cfg.soundPct, st.hour, st.timeValid, cfg.quietHours);
              } else {
                // 每条语音条与气泡台词同源：<variant>_<0|1>.adp（aux 来自 page_homeTap）。
                const char* voiceBase = "click_wave";
                switch (tapKey) {
                  case NvaAnimKey::CLICK_HAPPY:  voiceBase = "click_happy";  break;
                  case NvaAnimKey::CLICK_SHY:    voiceBase = "click_shy";    break;
                  case NvaAnimKey::CLICK_GIGGLE: voiceBase = "click_giggle"; break;
                  case NvaAnimKey::CLICK_ANGRY:  voiceBase = "click_angry";  break;
                  case NvaAnimKey::WAKE_UP:      voiceBase = "wake";         break;
                  default: break;
                }
                char voicePath[40];
                snprintf(voicePath, sizeof(voicePath), "/audio/%s_%d.adp", voiceBase, act.aux & 1);
                bool spoke = sfxSpeakFile(voicePath, cfg.soundPct, st.hour, st.timeValid, cfg.quietHours);
                if (!spoke) {
                  spoke = sfxSpeakFile(kLegacyTapVoices[tapVoiceIdx % 3], cfg.soundPct,
                                       st.hour, st.timeValid, cfg.quietHours);
                }
                if (!spoke) playPetSfx(SfxKind::NEW_EVENT, cfg.soundPct);
                tapVoiceIdx++;
              }
            }
          } else if (act.value == 1) {
            clickAnimActive = false;
            oneShotActive = false;
            if (!hwAudioBusy()) {   // 同上：按实际音效长度放行，别写死 800ms
              lastTapVoiceMs = nowMs;
              if (activeAudioPet() == 1) {
                sfxPlayPet(SfxKind::NAV_TICK, cfg.soundPct, 1);
              } else if (!sfxSpeakFile("/audio/run.adp", cfg.soundPct, st.hour, st.timeValid, cfg.quietHours)) {
                playPetSfx(SfxKind::NAV_TICK, cfg.soundPct);
              }
            }
          } else {
            playPetSfx(SfxKind::NAV_TICK, cfg.soundPct);
          }
          break;
        case UiAction::APPROVE:
          netPublishDecision(st.apId, true, false);
          novaStateWithLock([](NovaState& s) { s.approvalActive = false; s.apGen++; });
          novaStateRead(&st);
          lastApGen = st.apGen;
          wasApprovalActive = false;
          oneShotKey = NvaAnimKey::SUCCESS;
          oneShotActive = true;
          oneShotSafetyEndMs = nowMs + 13500u;
          nvaSetState(oneShotKey, true, true);
          pageHomeSetDecision("已批准执行 · 继续运行", 0, nowMs);
          playPetSfx(SfxKind::ACCEPT, cfg.soundPct);
          playTransition(TransKind::POP_OUT, 170);
          break;
        case UiAction::DENY:
          netPublishDecision(st.apId, false, false);
          novaStateWithLock([](NovaState& s) { s.approvalActive = false; s.apGen++; });
          novaStateRead(&st);
          lastApGen = st.apGen;
          wasApprovalActive = false;
          oneShotKey = NvaAnimKey::ERROR;
          oneShotActive = true;
          oneShotSafetyEndMs = nowMs + 8500u;
          nvaSetState(oneShotKey, true, true);
          pageHomeSetDecision("已拒绝拦截 · 已回报宿主", 1, nowMs);
          playPetSfx(SfxKind::DENY, cfg.soundPct);
          playTransition(TransKind::POP_OUT, 170);
          break;
        case UiAction::TO_PC:
          netPublishDecision(st.apId, false, true);
          novaStateWithLock([](NovaState& s) { s.approvalActive = false; s.apGen++; });
          novaStateRead(&st);
          lastApGen = st.apGen;
          wasApprovalActive = false;
          oneShotKey = NvaAnimKey::THINKING;
          oneShotActive = true;
          oneShotSafetyEndMs = nowMs + 13500u;
          nvaSetState(oneShotKey, true, true);
          pageHomeSetDecision("已转交电脑端确认", 2, nowMs);
          playPetSfx(SfxKind::NAV_CONFIRM, cfg.soundPct);
          playTransition(TransKind::POP_OUT, 170);
          break;
        case UiAction::RANK_REDRAW:
          playPetSfx(SfxKind::NAV_TICK, cfg.soundPct);
          playTransition(TransKind::FADE, 150);
          break;
        case UiAction::RESTORE_DEFAULTS:
          settingsRestoreDefaults();
          nav.applyTheme((ui::UiTheme)settingsGet().uiTheme, nowMs);
          {
            char nextRoot[64];
            resolveActivePetRoot(settingsGet().petKind, nextRoot, sizeof(nextRoot));
            nvaSwitchRoot(nextRoot);
            clickAnimActive = false;
            oneShotActive = false;
            workInterludeActive = false;
          }
          if (st.dockExpanded) {
            novaStateWithLock([](NovaState& s) { s.dockExpanded = false; });
            st.dockExpanded = false;
          }
          bright.invalidate();
          netPublishPrefs();
          needFull = true;
          playPetSfx(SfxKind::SETTING_OK, cfg.soundPct);
          break;
        case UiAction::SETTINGS_REDRAW:
          playPetSfx(SfxKind::NAV_TICK, cfg.soundPct);
          if (act.value == 0 || act.value == 1) {
            playTransition(TransKind::FADE, 150);
          } else {
            needFull = false;
            needSettingsList = true;
          }
          break;
        case UiAction::TOKENS_REDRAW:
          needFull = false;
          needTokensHud = true;
          needTokensSettle = true;
          playPetSfx(SfxKind::NAV_TICK, cfg.soundPct);
          break;
        case UiAction::DOCK_TOGGLE:
          novaStateWithLock([](NovaState& s) { s.dockExpanded = !s.dockExpanded; });
          playPetSfx(SfxKind::NAV_TICK, cfg.soundPct);
          needFull = true;
          break;
        case UiAction::CHAT_REC_TOGGLE:
          if (st.recState == 2) {
            needFull = false;
          } else if (st.recState == 1) {
            hwAudioRecStop();
          } else {
            uint8_t g = st.recGainDb ? st.recGainDb : 24;
            if (hwAudioRecStart(g)) {
              const HwRecSnapshot startedRec = hwAudioRecSnapshot();
              novaStateWithLock([&](NovaState& s) {
                s.recState = 1;
                s.recClipId = startedRec.clipId;
                s.recWaitStartMs = 0;
                s.recLevel = 0;
                s.recDurMs = 0;
                s.recErr[0] = '\0';
                s.chatDraftActive = false;
                s.chatDraftText[0] = '\0';
                s.chatDraftTruncated = false;
                s.recGen++;
                s.chatGen++;
              });
              novaStateRead(&st);
            }
          }
          break;
        case UiAction::CHAT_GAIN_CYCLE:
          if (st.recState != 1) {
            static constexpr uint8_t kGains[5] = { 18, 24, 30, 36, 42 };
            uint8_t cur = st.recGainDb ? st.recGainDb : 24;
            uint8_t next = 24;
            for (int i = 0; i < 5; i++) {
              if (kGains[i] == cur) { next = kGains[(i + 1) % 5]; break; }
            }
            novaStateWithLock([&](NovaState& s) {
              s.recGainDb = next;
              s.recGen++;
            });
            hwBusRequestMicGain(next);
            playPetSfx(SfxKind::SETTING_OK, cfg.soundPct);
          }
          break;
        case UiAction::CHAT_DRAFT_CANCEL:
          novaStateWithLock([](NovaState& s) {
            s.chatDraftActive = false;
            s.chatDraftText[0] = '\0';
            s.chatDraftTruncated = false;
            s.chatGen++;
            s.boardGen++;
          });
          novaStateRead(&st);
          playPetSfx(SfxKind::NAV_TICK, cfg.soundPct);
          needFull = true;
          break;
        case UiAction::CHAT_DRAFT_SEND:
          confirmAndSendChatDraft("queue");
          break;
        case UiAction::CHAT_DRAFT_SEND_MODE:
          confirmAndSendChatDraft(act.value == 1 ? "steer" : "queue");
          break;
        case UiAction::CHAT_DRAFT_CYCLE_TARGET:
          novaStateWithLock([](NovaState& s) {
            const BoardSession* next = novaBoardCycleTarget(s, s.boardTargetId);
            if (next) {
              novaSafeUtf8Copy(s.boardTargetId, sizeof(s.boardTargetId), next->id);
              s.boardGen++;
            }
          });
          novaStateRead(&st);
          playPetSfx(SfxKind::NAV_CONFIRM, cfg.soundPct);
          needFull = true;
          break;
        case UiAction::CHAT_SELECT_SESS: {
          bool waitClicked = false;
          novaStateWithLock([&](NovaState& s) {
            if (act.value < 0 || act.value >= (int)s.nBoardSessions || act.value >= MAX_BOARD_SESSIONS) {
              return;
            }
            const BoardSession& bs = s.boardSessions[act.value];
            if (bs.state == BoardSessState::WAIT) {
              waitClicked = true;
              novaSafeUtf8Copy(s.boardExpandedId, sizeof(s.boardExpandedId), bs.id);
              s.boardGen++;
              return;
            }
            if (strcmp(s.boardTargetId, bs.id) == 0 && strcmp(s.boardExpandedId, bs.id) == 0) {
              s.boardTargetId[0] = '\0';
              s.boardExpandedId[0] = '\0';
            } else {
              novaSafeUtf8Copy(s.boardTargetId, sizeof(s.boardTargetId), bs.id);
              novaSafeUtf8Copy(s.boardExpandedId, sizeof(s.boardExpandedId), bs.id);
              s.chatDelivery.kind = ChatDelivKind::NONE;
            }
            s.boardGen++;
          });
          if (waitClicked && !st.approvalActive) {
            setChatToast("请回电脑端确认此审批");
          }
          novaStateRead(&st);
          playPetSfx(SfxKind::NAV_CONFIRM, cfg.soundPct);
          needFull = true;
          break;
        }
        case UiAction::CHAT_DELIVERY_DISMISS:
          novaStateWithLock([](NovaState& s) {
            s.chatDelivery.kind = ChatDelivKind::NONE;
            s.boardGen++;
          });
          novaStateRead(&st);
          playPetSfx(SfxKind::NAV_CONFIRM, cfg.soundPct);
          needFull = true;
          break;
        case UiAction::CHAT_REPLAY_LAST:
          needFull = false;
          if (act.value == 0 && st.chatDelivery.kind == ChatDelivKind::REPLY && st.chatDelivery.text[0]) {
            netPublishChatTts(st.chatDelivery.text);
            setChatToast("播报中...");
            playPetSfx(SfxKind::NAV_CONFIRM, cfg.soundPct);
            needFull = true;
          } else if (st.lastSayText[0]) {
            netPublishChatTts(st.lastSayText);
            setChatToast("播报中...");
            playPetSfx(SfxKind::NAV_CONFIRM, cfg.soundPct);
            needFull = true;
          }
          break;
        case UiAction::CHAT_OPEN_APPROVAL:
          if (!st.approvalActive) {
            setChatToast("等待审批同步中...");
            needFull = true;
          }
          playPetSfx(SfxKind::NAV_CONFIRM, cfg.soundPct);
          break;
        case UiAction::CHAT_QUICK_SEND:
          break;
        default:
          if (settingsApplyAction(act.kind, act.value)) {
            switch (act.kind) {
              case UiAction::SET_SOUND:
                needFull = false;
                needSettingsList = true;
                netPublishPrefs();
                if (settingsGet().soundPct > 0) {
                  playPetSfx(SfxKind::SETTING_OK, settingsGet().soundPct);
                }
                break;
              case UiAction::SET_TTS:
              case UiAction::SET_QUIET:
              case UiAction::SET_CHOREO:
                needFull = false;
                needSettingsList = true;
                netPublishPrefs();
                playPetSfx(SfxKind::SETTING_OK, cfg.soundPct);
                break;
              case UiAction::SET_BRIGHT:
                needFull = false;
                needSettingsList = true;
                bright.invalidate();   // 交给统一亮度逻辑落地
                playPetSfx(SfxKind::SETTING_OK, cfg.soundPct);
                break;
              case UiAction::SET_THEME:
                // 换主题等于整屏换绘制，必须走整屏重绘并触发所有页面的主题钩子（清空旧缓存/旧动画覆盖）。
                nav.applyTheme((ui::UiTheme)settingsGet().uiTheme, nowMs);
                if (st.dockExpanded) {
                  novaStateWithLock([](NovaState& s) { s.dockExpanded = false; });
                  st.dockExpanded = false;
                }
                needFull = true;
                bright.invalidate();
                playPetSfx(SfxKind::SETTING_OK, cfg.soundPct);
                break;
              case UiAction::SET_PET: {
                char nextRoot[64];
                bool missingClawd = false;
                resolveActivePetRoot(settingsGet().petKind, nextRoot, sizeof(nextRoot), &missingClawd);
                nvaSwitchRoot(nextRoot);
                clickAnimActive = false;
                oneShotActive = false;
                workInterludeActive = false;
                netPublishPrefs();
                needFull = true;
                playPetSfx(SfxKind::SETTING_OK, cfg.soundPct);
                if (missingClawd) {
                  pageHomeShowBubble("请先插含 /pets/clawd 的 TF 卡", 5500u, nowMs);
                }
                break;
              }
              case UiAction::SET_AOD_MODE:
              case UiAction::SET_AOD_NIGHT:
                bright.invalidate();
                needFull = true;
                playPetSfx(SfxKind::SETTING_OK, cfg.soundPct);
                break;
              case UiAction::SET_MIC_GAIN:
                needFull = false;
                needSettingsList = true;
                novaStateWithLock([](NovaState& s) {
                  s.recGainDb = settingsGet().micGainDb;
                  s.recGen++;
                });
                hwBusRequestMicGain(settingsGet().micGainDb);
                playPetSfx(SfxKind::SETTING_OK, cfg.soundPct);
                break;
              default:
                playPetSfx(SfxKind::SETTING_OK, cfg.soundPct);
                break;
            }
          }
          break;
      }
    };

    // 串口注入的点击：复用 handleAction，与真实触屏同一条路径。
    if (s_pendingInteract) {
      s_pendingInteract = false;
      lastInteractMs = nowMs;   // 串口调试不该被 AOD 打断
    }

    if (s_pendingTap) {
      const int16_t tx = s_pendingTapX;
      const int16_t ty = s_pendingTapY;
      s_pendingTap = false;
      // 注入的点击也算一次交互：不刷新的话退出 AOD 后下一轮就立刻又判进去，
      // 串口调页面时屏幕会一直停在表盘上。
      lastInteractMs = nowMs;
      if (aodActive || aodFade == AodFade::ENTER_DIM) {
        beginAodExit(true, false);
      } else {
        UiAction act = nav.onTap(tx, ty, st, cfg);
        if (act.kind != UiAction::NONE) {
          handleAction(act);
        } else {
          needFull = true;  // 至少重绘一次，方便截图对比
        }
      }
    }

    if (s_pendingTransPage >= 0) {
      const UiPage targetP = (UiPage)s_pendingTransPage;
      const int slideDir = (int)s_pendingTransDir;
      s_pendingTransPage = -1;
      s_pendingTransDir = 0;
      lastInteractMs = nowMs;
      if (aodActive || aodFade == AodFade::ENTER_DIM) {
        beginAodExit(true, true);
      }
      wakeScreen();
      handleAction(UiAction{ UiAction::GO_PAGE, (int)targetP }, slideDir);
    }

    auto pollNextInput = [&](InputEvent* out) -> bool {
      if (hwBusPollInput(out)) return true;
      diag::InjTouchEvent inj{};
      if (s_gestureInj.poll(nowMs, &inj)) {
        out->type = (inj.type == diag::InjEvtType::TOUCH_DOWN)
                      ? InputEvtType::TOUCH_DOWN
                      : (inj.type == diag::InjEvtType::TOUCH_MOVE ? InputEvtType::TOUCH_MOVE
                                                                  : InputEvtType::TOUCH_UP);
        out->x = inj.x;
        out->y = inj.y;
        out->tsMs = inj.tsMs;
        return true;
      }
      return false;
    };

    InputEvent ev;
    while (pollNextInput(&ev)) {
      if (ev.type == InputEvtType::TOUCH_DOWN) {
        if (screenOff) {
          wakeScreen();
          tpActive = false;
          continue;
        }
        // 手指按下就预热功放：NS4150B 上电到出声约 150ms，这一下把建立时间
        // 藏进「按下→抬起」的间隙里，松手时音效才能零延迟出第一声。
        hwAudioPaPrime();
        if (aodActive || aodFade == AodFade::ENTER_DIM) {
          beginAodExit(true, false);
          swallowTap = true;
        }
        wakeScreen();
        tpActive = true;
        tpDraggedV = false;
        settingsGrab = false;
        tpStartX = ev.x;
        tpStartY = ev.y;
        tpLastY  = ev.y;
        if (!st.approvalActive && nav.currentPage() == UiPage::RANK) {
          pageRankTouchDown(ev.y, ev.tsMs);
        }
        if (!st.approvalActive && nav.currentPage() == UiPage::SETTINGS) {
          settingsGrab = pageSettingsTouchDown(ev.x, ev.y, ev.tsMs);
          if (settingsGrab) needSettingsList = true;
        }
        if (!st.approvalActive && nav.currentPage() == UiPage::CHAT &&
            !swallowTap && pageChatIsHoldBtn(ev.x, ev.y, st)) {
          cancelPress();
          if (pageChatCanStartHold(st)) {
            uint8_t g = settingsGet().micGainDb ? settingsGet().micGainDb : 24;
            if (hwAudioRecStart(g)) {
              chatHoldActive = true;
              const HwRecSnapshot startedRec = hwAudioRecSnapshot();
              novaStateWithLock([&](NovaState& s) {
                s.recState = 1;
                s.recClipId = startedRec.clipId;
                s.recWaitStartMs = 0;
                s.recLevel = 0;
                s.recDurMs = 0;
                s.recGainDb = g;
                s.recErr[0] = '\0';
                s.boardHoldCancel = false;
                s.chatDraftActive = false;
                s.chatDraftText[0] = '\0';
                s.chatDraftTruncated = false;
                s.recGen++;
                s.chatGen++;
              });
              novaStateRead(&st);
              needFull = true;
            }
          }
          continue;
        }
        ui::Rect hitRect{ 0, 0, 0, 0 };
        if (!swallowTap && !dimmedForNap && canvas &&
            nav.pressedRect(ev.x, ev.y, st, cfg, &hitRect)) {
          startPressIn(hitRect, nowMs);
        } else if (pressPhase == PressPhase::FADE_IN || pressPhase == PressPhase::HELD) {
          cancelPress();
        }
      } else if (ev.type == InputEvtType::TOUCH_MOVE && tpActive) {
        wakeScreen();
        if (chatHoldActive) {
          const bool wantCancel = (tpStartY - ev.y) > 55;
          if (wantCancel != st.boardHoldCancel) {
            novaStateWithLock([&](NovaState& s) { s.boardHoldCancel = wantCancel; });
            st.boardHoldCancel = wantCancel;
            needFull = true;
          }
          tpLastY = ev.y;
          continue;
        }
        int16_t adx = ev.x > tpStartX ? (ev.x - tpStartX) : (tpStartX - ev.x);
        int16_t ady = ev.y > tpStartY ? (ev.y - tpStartY) : (tpStartY - ev.y);
        if ((pressPhase == PressPhase::FADE_IN || pressPhase == PressPhase::HELD) &&
            (adx >= 12 || ady >= 12)) {
          startPressOut(nowMs);
        }
        if (!st.approvalActive && nav.currentPage() == UiPage::RANK) {
          if (!tpDraggedV && ady >= 12 && ady > adx) {
            tpDraggedV = true;
          }
          if (tpDraggedV) {
            if (pageRankTouchMove(ev.y, ev.tsMs, st.nRows)) {
              needRankList = true;
            }
          }
        }
        if (!st.approvalActive && nav.currentPage() == UiPage::SETTINGS) {
          if (settingsGrab) {
            if (pageSettingsTouchMove(ev.x, ev.y, ev.tsMs)) needSettingsList = true;
          } else {
            if (!tpDraggedV && ady >= 8 && ady > adx) {
              tpDraggedV = true;
              if (pressPhase != PressPhase::NONE) {
                cancelPress();
                needSettingsList = true;
              }
            }
            if (tpDraggedV && pageSettingsScrollTouchMove(ev.y, ev.tsMs)) needSettingsList = true;
          }
        }
        if (!st.approvalActive && nav.currentPage() == UiPage::CHAT &&
            tpStartY >= 90 && tpStartY < (st.chatDraftActive ? 200 : 332)) {
          if (!tpDraggedV && ady >= 10 && ady > adx) {
            tpDraggedV = true;
            cancelPress();
          }
          if (tpDraggedV && pageChatScrollTouchMove(ev.y, ev.tsMs, st)) {
            needFull = true;
          }
        }
        tpLastY = ev.y;
      } else if (ev.type == InputEvtType::TOUCH_UP && tpActive) {
        tpActive = false;
        wakeScreen();
        if (swallowTap) {
          swallowTap = false;
          cancelPress();
          continue;
        }
        if (chatHoldActive) {
          chatHoldActive = false;
          const HwRecSnapshot curRec = hwAudioRecSnapshot();
          const bool cancelled = st.boardHoldCancel;
          novaStateWithLock([](NovaState& s) { s.boardHoldCancel = false; });
          if (curRec.recording) {
            if (cancelled) {
              hwAudioRecCancel();
              novaStateWithLock([&](NovaState& s) {
                s.recState = 0;
                novaSafeUtf8Copy(s.boardToast, sizeof(s.boardToast), "已取消");
                s.boardToastStartMs = nowMs;
                s.recGen++;
                s.boardGen++;
              });
            } else if (curRec.durMs < 350u) {
              hwAudioRecCancel();
              novaStateWithLock([&](NovaState& s) {
                s.recState = 0;
                novaSafeUtf8Copy(s.boardToast, sizeof(s.boardToast), "说得太短了");
                s.boardToastStartMs = nowMs;
                s.recGen++;
                s.boardGen++;
              });
              playPetSfx(SfxKind::DENY, cfg.soundPct);
            } else {
              hwAudioRecStop();
            }
          }
          novaStateRead(&st);
          needFull = true;
          continue;
        }
        if (settingsGrab) {
          cancelPress();
          settingsGrab = false;
          if (!st.approvalActive && nav.currentPage() == UiPage::SETTINGS) {
            UiAction up = pageSettingsTouchUp(ev.tsMs);
            if (up.kind != UiAction::NONE) handleAction(up);
          } else {
            pageSettingsCancelDrag();
          }
          needSettingsList = true;
          continue;
        }
        if (tpDraggedV) {
          tpDraggedV = false;
          if (!st.approvalActive && nav.currentPage() == UiPage::SETTINGS) {
            cancelPress();
            pageSettingsScrollTouchUp(ev.tsMs);
            if (!pageSettingsIsAnimating()) {
              needSettingsList = true;
            }
          } else {
            startPressOut(nowMs);
          }
          if (!st.approvalActive && nav.currentPage() == UiPage::RANK) {
            pageRankTouchUp(ev.tsMs, st.nRows);
            if (!pageRankIsFlinging()) {
              needFull = true;
            }
          }
          if (!st.approvalActive && nav.currentPage() == UiPage::CHAT) {
            pageChatScrollTouchUp(ev.tsMs, st);
            if (!pageChatIsFlinging()) {
              needFull = true;
            }
          }
          continue;
        }
        if (!st.approvalActive && nav.currentPage() == UiPage::RANK) {
          pageRankTouchUp(ev.tsMs, st.nRows);
        }
        if (!st.approvalActive && nav.currentPage() == UiPage::SETTINGS) {
          pageSettingsScrollCancel();
        }
        if (!st.approvalActive && nav.currentPage() == UiPage::CHAT) {
          pageChatScrollCancel();
        }
        int16_t dx = ev.x - tpStartX;
        int16_t dy = ev.y - tpStartY;
        int16_t adx = dx < 0 ? -dx : dx;
        int16_t ady = dy < 0 ? -dy : dy;
        UiPage prevPage = nav.currentPage();
        const bool blockSwipe = st.approvalActive ||
                                (prevPage == UiPage::CHAT && st.recState == 1);
        UiAction act = blockSwipe ? UiAction{} : nav.onSwipe(dx, dy);
        if (act.kind != UiAction::NONE) {
          int slideDir = (prevPage == UiPage::SETTINGS && dy >= 60 && dy > adx)
                           ? 0
                           : (dx < 0 ? 1 : -1);
          handleAction(act, slideDir, (int)prevPage);
          if (needFull) cancelPress();
        } else if (!(prevPage == UiPage::SETTINGS && (adx >= 16 || ady >= 16))) {
          act = nav.onTap(ev.x, ev.y, st, cfg);
          handleAction(act);
          if (needFull || (nav.currentPage() == UiPage::SETTINGS && pageSettingsIsScrolling())) {
            cancelPress();
          } else {
            startPressOut(nowMs);
          }
        } else {
          startPressOut(nowMs);
        }
      } else if (ev.type == InputEvtType::KEY1_DOWN) {
        hwAudioPaPrime();
        if (aodActive || aodFade == AodFade::ENTER_DIM) {
          beginAodExit(true, false);
        }
        wakeScreen();
        key1DownAt = nowMs;
        key1LongFired = false;
      } else if (ev.type == InputEvtType::KEY1_UP) {
        if (!key1LongFired && key1DownAt != 0) {
          UiPage prev = nav.currentPage();
          nav.goHome(cfg.homePage, nowMs);
          UiPage next = nav.currentPage();
          if (prev == UiPage::SETTINGS && next != UiPage::SETTINGS) {
            settingsGrab = false;
          }
          if (prev == UiPage::HOME && next != UiPage::HOME && st.dockExpanded) {
            novaStateWithLock([](NovaState& s) { s.dockExpanded = false; });
            st.dockExpanded = false;
          }
          playPetSfx(SfxKind::NAV_CONFIRM, cfg.soundPct);
          if (next != prev) {
            TransKind kind = (uiPageRingIndex(next) > uiPageRingIndex(prev))
                               ? TransKind::SLIDE_LEFT
                               : TransKind::SLIDE_RIGHT;
            TransPillOpts pillOpts;
            playTransition(kind, kSlideTransMs, makeSlidePillOpts(prev, next, &pillOpts));
          }
        }
        key1DownAt = 0;
      } else if (ev.type == InputEvtType::AXP_SHORT) {
        if (aodActive || aodFade == AodFade::ENTER_DIM) {
          beginAodExit(true, false);
        } else if (screenOff) {
          wakeScreen();
        } else {
          hwDisplaySleep(true);
          screenOff = true;
          aodFade = AodFade::NONE;
        }
      }
    }

    if (snap.key1Down && key1DownAt != 0 && !key1LongFired && (nowMs - key1DownAt >= KEY1_LONG_MS)) {
      key1LongFired = true;
      if (nav.currentPage() != UiPage::SETTINGS) {
        const UiPage prev = nav.currentPage();
        nav.switchPage(UiPage::SETTINGS, nowMs);
        if (prev == UiPage::HOME && st.dockExpanded) {
          novaStateWithLock([](NovaState& s) { s.dockExpanded = false; });
          st.dockExpanded = false;
        }
        playPetSfx(SfxKind::NEW_EVENT, cfg.soundPct);
        playTransition(TransKind::SHEET_UP, 220);
      } else {
        playPetSfx(SfxKind::NEW_EVENT, cfg.soundPct);
      }
    }

    // Face-down nap dim/wake (skip during approval)。亮度统一在下面 applyBright。
    if (!st.approvalActive && !screenOff) {
      if (snap.faceDown && !dimmedForNap) {
        dimmedForNap = true;
        bright.invalidate();
      } else if (!snap.faceDown && dimmedForNap) {
        dimmedForNap = false;
        bright.invalidate();
        needFull = true;
      }
    }

    // 统一亮度：暗屏 0 / AOD 降档 / 平时用户档 + AOD 进出背光渐变；只在有效值变化时写 QSPI。
    if (!screenOff) {
      uint8_t wantPct = cfg.brightPct;
      if (dimmedForNap) {
        wantPct = 20;   // 老固件的 0 档 = 20%；翻扣时压到最暗而不是全黑
        aodFade = AodFade::NONE;
      } else if (aodActive) {
        wantPct = aod::brightnessPct(cfg.brightPct, cfg.aodNightCap, aod::isNight(st.hour));
      }
      const uint8_t targetRaw = hwDisplayPctToRaw(wantPct);
      if (aodFade == AodFade::ENTER_DIM || aodFade == AodFade::EXIT_DIM) {
        const float p = ease::outCubic(ease::progress(nowMs, aodFadeStartMs, kAodDimMs));
        const uint8_t raw = (uint8_t)lroundf(ease::lerp((float)aodFadeFromRaw, 0.0f, p));
        applyBrightRaw(raw, (uint8_t)((uint16_t)raw * 100u / 255u));
      } else if (aodFade == AodFade::ENTER_RISE || aodFade == AodFade::EXIT_RISE) {
        const uint32_t dur = (aodFade == AodFade::ENTER_RISE) ? kAodEnterRiseMs : kAodExitRiseMs;
        const uint32_t el = (uint32_t)(nowMs - aodFadeStartMs);
        if (el >= dur) {
          aodFade = AodFade::NONE;
          applyBrightRaw(targetRaw, wantPct);
        } else {
          const float p = ease::outCubic((float)el / (float)dur);
          const uint8_t raw = (uint8_t)lroundf(ease::lerp((float)aodFadeFromRaw, (float)targetRaw, p));
          applyBrightRaw(raw, (uint8_t)((uint16_t)raw * 100u / 255u));
        }
      } else {
        applyBrightRaw(targetRaw, wantPct);
      }
    }

    // Battery idle screen-off (USB never turns off)。
    // AOD 常开时由 AOD 接管主屏这块屏，但只在主屏、且电量还够的时候接管：
    // 低电自救 / 别的页 / 审批时仍然按 batSleepSec 熄屏，别把电池耗干。
    const bool aodCoversBattery = (cfg.aodMode == aod::ALWAYS) &&
                                  nav.currentPage() == UiPage::HOME &&
                                  st.battPct > aod::kLowBattPct;
    const uint32_t batOffMs = (uint32_t)(cfg.batSleepSec >= 10 ? cfg.batSleepSec : 30) * 1000u;
    if (!screenOff && !st.approvalActive && !snap.battery.usbPresent && !aodCoversBattery) {
      if (nowMs - lastInteractMs > batOffMs) {
        hwDisplaySleep(true);
        screenOff = true;
        aodFade = AodFade::NONE;
      }
    }

    // The charge governor lowers current while the panel is lit.
    hwPowerSetScreenOn(!(screenOff || dimmedForNap));

    // Detect task completion to celebrate cleanly or show error expression.
    if (lastRunCount > 0 && st.run == 0 && !st.approvalActive && !aodActive) {
      if (st.turnError) {
        oneShotKey = NvaAnimKey::ERROR;
        oneShotSafetyEndMs = nowMs + 8500u;
      } else {
        oneShotKey = NvaAnimKey::SUCCESS;
        oneShotSafetyEndMs = nowMs + 13500u;
      }
      oneShotActive = true;
      nvaSetState(oneShotKey, true, true);
      if (activeAudioPet() == 1) {
        sfxPlayClawdEvent(st.turnError ? "error" : "done", cfg.soundPct, st.hour, st.timeValid, cfg.quietHours);
      }
    }
    lastRunCount = st.run;

    bool isStale = (st.wifiConnected && st.mqttConnected && st.lastMqttRxMs > 0 &&
                    nowMs > st.lastMqttRxMs && (nowMs - st.lastMqttRxMs) > 45000);
    uint32_t staleBucket = isStale ? ((nowMs - st.lastMqttRxMs) / 5000) : 0;
    uint32_t quotaBucket = (nav.currentPage() == UiPage::QUOTA && st.quotaRxMs > 0 && nowMs > st.quotaRxMs)
                             ? ((nowMs - st.quotaRxMs) / 15000u)
                             : 0u;
    const NvaAnimKey curAnim = nvaActiveState();
    const uint8_t curRestPose = (curAnim == NvaAnimKey::SLEEP) ? 2u
                              : ((curAnim == NvaAnimKey::YAWN) ? 1u : 0u);

    // Battery percentage is smoothed and slewed by the estimator, so 1% moves
    // take >=10-25s; keep a 10s rate limit unless crossing color thresholds or
    // 5% buckets, and redraw immediately when USB/stage changes so icons never lag.
    const bool powerStateChanged = (st.usbPresent != lastUsbPresent) ||
                                   (st.battStage != lastBattStage);
    const bool battColorCrossed = ((st.battPct <= 10) != (lastBattPct <= 10)) ||
                                  ((st.battPct <= 20) != (lastBattPct <= 20));
    const bool battChanged = (st.battPct != lastBattPct) &&
                             (battColorCrossed ||
                              (st.battPct / 5u) != (lastBattPct / 5u) ||
                              (nowMs - lastBattDrawMs) >= 10000u);
    const int mvDelta = (st.battMv > lastDetailMv) ? (int)(st.battMv - lastDetailMv)
                                                   : (int)(lastDetailMv - st.battMv);
    const bool detailPowerChanged = (!aodActive && nav.currentPage() == UiPage::DETAIL) &&
                                    ((nowMs - lastDetailDrawMs) >= 2000u) &&
                                    (mvDelta >= 15 || st.chgMa != lastDetailChgMa ||
                                     st.chargeTempCapped != lastDetailTempCap);

    // Detect state / heartbeat / burn-in pixel shift changes requiring a full redraw.
    if (st.stateGen != lastStateGen || st.quotaGen != lastQuotaGen || st.rankGen != lastRankGen ||
        st.choreoGen != lastChoreoGen || st.tokenGen != lastTokenGen ||
        (nav.currentPage() == UiPage::CHAT &&
         (st.recGen != lastRecGen || st.chatGen != lastChatGen || st.boardGen != lastBoardGen)) ||
        st.wifiConnected != lastWifiUp || st.wifiApMode != lastApMode ||
        st.mqttConnected != lastMqttUp || st.minute != lastMinute ||
        battChanged || powerStateChanged || detailPowerChanged ||
        (!aodActive && st.lastMqttRxMs != lastMqttRxSeen) || isStale != lastStaleFlag ||
        staleBucket != lastStaleShownSec || quotaBucket != lastQuotaBucket ||
        burnStep != lastBurnStep || curRestPose != lastRestPose ||
        pageHomeTakeDecisionExpired(nowMs)) {
      lastStateGen      = st.stateGen;
      lastQuotaGen      = st.quotaGen;
      lastRankGen       = st.rankGen;
      lastChoreoGen     = st.choreoGen;
      lastTokenGen      = st.tokenGen;
      lastRecGen        = st.recGen;
      lastChatGen       = st.chatGen;
      lastBoardGen      = st.boardGen;
      lastWifiUp        = st.wifiConnected;
      lastApMode        = st.wifiApMode;
      lastMqttUp        = st.mqttConnected;
      lastMqttRxSeen    = st.lastMqttRxMs;
      lastStaleFlag     = isStale;
      lastStaleShownSec = staleBucket;
      lastQuotaBucket   = quotaBucket;
      lastMinute        = st.minute;
      lastBattPct       = st.battPct;
      lastBattDrawMs    = nowMs;
      lastUsbPresent    = st.usbPresent;
      lastBattStage     = st.battStage;
      lastDetailMv      = st.battMv;
      lastDetailChgMa   = st.chgMa;
      lastDetailTempCap = st.chargeTempCapped;
      lastDetailDrawMs  = nowMs;
      lastBurnStep      = burnStep;
      lastRestPose      = curRestPose;
      needFull          = true;
    }
    if (!aodActive && !screenOff && !dimmedForNap && !st.approvalActive &&
        nav.currentPage() == UiPage::CHAT && st.recState != 1 && !st.chatDraftActive) {
      bool hasRunning = (st.chatDelivery.kind == ChatDelivKind::RUN);
      for (uint8_t i = 0; !hasRunning && i < st.nBoardSessions && i < MAX_BOARD_SESSIONS; i++) {
        if (st.boardSessions[i].state == BoardSessState::RUN) hasRunning = true;
      }
      if (hasRunning && (uint32_t)(nowMs - lastChatSecDrawMs) >= 1000u) {
        lastChatSecDrawMs = nowMs;
        needFull = true;
      }
    }
    if (st.approvalActive && !screenOff && !dimmedForNap) {
      if (st.second != lastSecond) {
        lastSecond = st.second;
        needFull = true;
      }
      uint32_t apElapsed = (nowMs >= st.apArrivedMs) ? (nowMs - st.apArrivedMs) : 0;
      uint32_t apTtl = st.apTtlMs ? st.apTtlMs : 15000u;
      uint32_t apRem = (apElapsed >= apTtl) ? 0 : (apTtl - apElapsed);
      // Sample 4 phases of the 2Hz breathing border cleanly without AA border accumulation.
      if (apRem <= 3000u && (nowMs - lastUrgentBreathMs) >= 125u) {
        lastUrgentBreathMs = nowMs;
        needFull = true;
      }
    }
    if (st.dockExpanded && st.turnError && st.errMsg[0] && !screenOff) {
      needFull = true;  // 浮层期间锁全量重绘，压住宠物动画
    }
    if (!st.approvalActive && nav.currentPage() == UiPage::SETTINGS) {
      if (pageSettingsTick(nowMs)) {
        needSettingsList = true;
      }
      bool curSettingsAnim = pageSettingsIsAnimating();
      if (wasSettingsAnim && !curSettingsAnim) {
        needSettingsList = true;
      }
      wasSettingsAnim = curSettingsAnim;
    } else {
      if (pageSettingsIsAnimating()) pageSettingsTick(nowMs);
      wasSettingsAnim = false;
    }
    if (pageQuotaTick(nowMs) && nav.currentPage() == UiPage::QUOTA) {
      needFull = true;
    }

    // Drive all 24 Nova animation states cleanly: let current cycle drain before YAWN -> AOD,
    // keep choreo/pool bookmarks across AOD & sleep, and interleave work interludes during long runs.
    int demoIdx = pageHomeDemoOverride();
    const uint64_t todayTokens =
        (st.nTokenDays > 0) ? st.tokenDays[st.nTokenDays - 1].tokens : 0ULL;
    const bool drainHold = (!aodActive && retireRes.phase == aod::RetirePhase::DRAINING);
    const bool idleResting = (!aodActive && !st.approvalActive && st.wait == 0 &&
                              st.run == 0 && demoIdx < 0 &&
                              !clickAnimActive && !oneShotActive &&
                              (retireRes.phase == aod::RetirePhase::YAWN ||
                               retireRes.phase == aod::RetirePhase::SLEEPING));
    if (st.run == 0) {
      lastWorkSwitchMs = 0;
      toolFreshUntilMs = 0;
      lastSeenTool[0] = '\0';
      lastWorkStateGen = st.stateGen;
      workInterludeActive = false;
      nextInterludeMs = 0;
    } else {
      if (nextInterludeMs == 0) {
        nextInterludeMs = nowMs + 35000u;
        lastWorkTokenTotal = todayTokens;
      }
      if (st.stateGen != lastWorkStateGen || strcmp(st.lastTool, lastSeenTool) != 0) {
        lastWorkStateGen = st.stateGen;
        snprintf(lastSeenTool, sizeof(lastSeenTool), "%s", st.lastTool);
        const bool wrappingResult =
            (strncmp(st.msg, "整理 ", 7) == 0 || strcmp(st.msg, "思考中...") == 0);
        if (wrappingResult) toolFreshUntilMs = nowMs + 2500u;
        else if (st.lastTool[0]) toolFreshUntilMs = nowMs + 12000u;
        else toolFreshUntilMs = 0;
      }
      if (!aodActive && !st.approvalActive && st.wait == 0 && demoIdx < 0 &&
          !clickAnimActive && !oneShotActive && !drainHold) {
        if (workInterludeActive) {
          const bool cycleDone = (nvaActiveState() == workInterludeKey &&
                                  nvaLoopCycles() > workInterludeStartCycle);
          const bool timeUp = (int32_t)(nowMs - workInterludeEndMs) >= 0;
          if (cycleDone || timeUp) {
            workInterludeActive = false;
            lastInterludeKey = workInterludeKey;
            nextInterludeMs = nowMs + 42000u;
          }
        } else if (!pageHomeIsWalking() && (int32_t)(nowMs - nextInterludeMs) >= 0) {
          const char* bubbleTxt = nullptr;
          workInterludeKey = pickWorkInterlude(st, workInterludeCursor, lastInterludeKey,
                                               lastWorkTokenTotal, todayTokens,
                                               activeAudioPet(), &bubbleTxt);
          workInterludeActive = true;
          workInterludeStartCycle = nvaLoopCycles();
          workInterludeEndMs = nowMs + 10500u;
          if (bubbleTxt) pageHomeShowBubble(bubbleTxt, 4000u, nowMs);
        }
      } else if (aodActive || st.approvalActive || st.wait > 0 || clickAnimActive || oneShotActive) {
        workInterludeActive = false;
      }
    }

    uint8_t contMove = 0;
    if (demoIdx == (int)NvaAnimKey::CRAB_WALK) contMove = 1;
    else if (demoIdx == (int)NvaAnimKey::HAPPY_RUN) contMove = 2;
    else if (st.run > 0 && workInterludeActive) {
      if (workInterludeKey == NvaAnimKey::CRAB_WALK) contMove = 1;
      else if (workInterludeKey == NvaAnimKey::HAPPY_RUN) contMove = 2;
    }
    pageHomeSetContinuousMove(contMove);
    pageHomeSetDrainHold(drainHold);
    if (!aodActive && !screenOff && !dimmedForNap) {
      pageHomeTick(st, cfg, frame, idleResting);
    }
    int choreoAnim = pageHomeChoreoAnim();
    // 先处理点击/一次性动画的到期与工作态工具防抖，再交由纯逻辑仲裁器统一裁定。
    if (!aodActive && !st.approvalActive && st.wait == 0 &&
        !(demoIdx >= 0 && demoIdx < (int)NvaAnimKey::COUNT)) {
      if (clickAnimActive &&
          ((nvaActiveState() == clickAnimKey && nvaIsEnded()) ||
           (int32_t)(nowMs - clickSafetyEndMs) >= 0)) {
        clickAnimActive = false;
      }
      if (!clickAnimActive && oneShotActive &&
          ((nvaActiveState() == oneShotKey && nvaIsEnded()) ||
           (int32_t)(nowMs - oneShotSafetyEndMs) >= 0)) {
        oneShotActive = false;
      }
      if (!clickAnimActive && !oneShotActive && st.run > 0 && !workInterludeActive) {
        const char* activeTool = ((int32_t)(toolFreshUntilMs - nowMs) > 0) ? st.lastTool : "";
        NvaAnimKey wantWork = pageHomeWorkAnimForTool(activeTool);
        if (lastWorkSwitchMs == 0 || wantWork == heldWorkKey ||
            (heldWorkKey == NvaAnimKey::THINKING && wantWork != NvaAnimKey::THINKING) ||
            (uint32_t)(nowMs - lastWorkSwitchMs) >= 2500u) {
          if (wantWork != heldWorkKey || lastWorkSwitchMs == 0) {
            heldWorkKey = wantWork;
            lastWorkSwitchMs = nowMs;
          }
        }
      }
    }

    anim_arbiter::ArbiterInput ai{};
    ai.aodActive           = aodActive;
    ai.approvalActive      = st.approvalActive;
    ai.waitCount           = st.wait;
    ai.runCount            = st.run;
    ai.demoIdx             = demoIdx;
    ai.clickAnimActive     = clickAnimActive;
    ai.clickAnimKey        = clickAnimKey;
    ai.oneShotActive       = oneShotActive;
    ai.oneShotKey          = oneShotKey;
    ai.workInterludeActive = workInterludeActive;
    ai.workInterludeKey    = workInterludeKey;
    ai.heldWorkKey         = heldWorkKey;
    ai.isWalking           = pageHomeIsWalking();
    ai.isRunning           = pageHomeIsRunning();
    ai.retireYawn          = (retireRes.phase == aod::RetirePhase::YAWN);
    ai.retireSleep         = (retireRes.phase == aod::RetirePhase::SLEEPING);
    ai.choreoAnim          = choreoAnim;
    ai.bgAutoKey           = bgAutoKey;

    const anim_arbiter::ArbiterDecision animDec = anim_arbiter::decidePetAnim(ai);
    const uint8_t lastAnimReason = (uint8_t)animDec.reason;
    if (animDec.clearClick) clickAnimActive = false;
    if (animDec.clearOneShot) oneShotActive = false;

    const bool inBgPool = animDec.enteredBgPool;
    if (inBgPool) {
      uint32_t cyc = nvaLoopCycles();
      if (!wasInBgPool) {
        bgAutoKey = NvaAnimKey::IDLE;
        if (bgResumePending) {
          bgNextSwitchCycle = cyc;
          bgResumePending = false;
        } else {
          bgNextSwitchCycle = cyc + 1;
        }
      } else if (!drainHold && cyc >= bgNextSwitchCycle) {
        if (bgAutoKey == NvaAnimKey::IDLE) {
          NvaAnimKey pool[8];
          uint8_t nPool = 0;
          const bool quotaWorry = hasQuotaWorry(st);
          pool[nPool++] = NvaAnimKey::HUM;
          pool[nPool++] = NvaAnimKey::BUBBLE;
          pool[nPool++] = NvaAnimKey::STRETCH;
          pool[nPool++] = quotaWorry ? NvaAnimKey::QUOTA_WORRY : NvaAnimKey::QUOTA;
          if (todayTokens >= 1000000ULL ||
              (lastWakeTokenTotal > 0 && todayTokens > lastWakeTokenTotal)) {
            pool[nPool++] = NvaAnimKey::EAT_TOKEN;
          }
          if (st.sess > 0) {
            pool[nPool++] = NvaAnimKey::THINKING;
          }
          bgPoolCursor = (uint8_t)((bgPoolCursor + 1) % nPool);
          if (nPool > 1 && pool[bgPoolCursor] == bgLastNonIdle) {
            bgPoolCursor = (uint8_t)((bgPoolCursor + 1) % nPool);
          }
          NvaAnimKey next = pool[bgPoolCursor];
          bgAutoKey = next;
          bgLastNonIdle = next;
          s_rtcBgPoolCursor = bgPoolCursor;
          if (next == NvaAnimKey::EAT_TOKEN) lastWakeTokenTotal = todayTokens;
          bgNextSwitchCycle = cyc + 1;  // play 1 full ~10s cycle before switching back
        } else {
          bgAutoKey = NvaAnimKey::IDLE;
          bgNextSwitchCycle = cyc + 1;  // 1 cycle (~10s) breath before next pool action
        }
      }
      nvaSetState(bgAutoKey, false);
    } else if (animDec.apply) {
      nvaSetState(animDec.key, animDec.once);
    }
    wasInBgPool = inBgPool;
    // 屏幕不亮就不解码；AOD 期间插电走 5fps、电池>20% 走 2fps 局部呼吸，熄屏/低电冻结省电。
    const bool aodAnimate =
        aodActive && nvaAvailable() &&
        (snap.battery.usbPresent || st.battPct > 20u || (uint32_t)(nowMs - aodEnterMs) < 900u);
    const bool animNeeded = !screenOff && (!aodActive || aodAnimate);
    if (animNeeded) {
      nvaTick(nowMs);
    }
    {
      const uint32_t decTotal = nvaDecodeBusyUs();
      decBusyUs += decTotal - lastDecBusyUs;
      lastDecBusyUs = decTotal;
    }

    if (!st.approvalActive && nav.currentPage() == UiPage::RANK) {
      if (pageRankTick(nowMs)) {
        needRankList = true;
      }
      bool curFlinging = pageRankIsFlinging();
      if (wasRankFlinging && !curFlinging) {
        needFull = true;
      }
      wasRankFlinging = curFlinging;
    } else {
      if (pageRankIsFlinging()) pageRankTick(nowMs);
      wasRankFlinging = false;
    }

    if (!st.approvalActive && nav.currentPage() == UiPage::CHAT) {
      if (pageChatTick(nowMs, st)) {
        needFull = true;
      }
    } else if (pageChatIsFlinging()) {
      pageChatScrollCancel();
    }

    if (screenOff || dimmedForNap || aodActive) {
      cancelPress();
    } else if (pressPhase == PressPhase::FADE_IN) {
      float p = ease::outCubic(ease::progress(nowMs, pressStartMs, kPressInMs));
      uint8_t nextA = (uint8_t)lroundf((float)kPressMaxAlpha * p);
      if (nextA != pressAlpha) {
        pressAlpha = nextA;
        pressNeedsPush = true;
      }
      if ((uint32_t)(nowMs - pressStartMs) >= kPressInMs) {
        pressAlpha = kPressMaxAlpha;
        pressPhase = PressPhase::HELD;
      }
    } else if (pressPhase == PressPhase::FADE_OUT) {
      float p = ease::outCubic(ease::progress(nowMs, pressStartMs, kPressOutMs));
      uint8_t nextA = (uint8_t)lroundf((float)pressFadeFrom * (1.0f - p));
      if (nextA != pressAlpha) {
        pressAlpha = nextA;
        pressNeedsPush = true;
      }
      if ((uint32_t)(nowMs - pressStartMs) >= kPressOutMs) {
        pressAlpha = 0;
        pressNeedsPush = true;
        pressPhase = PressPhase::NONE;
      }
    }

    const UiPage p4PageNow = nav.currentPage();
    bool p4WantAnim = false;
    if (ui::isClaudeTheme()) {
      if (p4PageNow == UiPage::QUOTA) p4WantAnim = pageQuotaIsAnimating(st);
      else if (p4PageNow == UiPage::DETAIL) p4WantAnim = pageDetailIsAnimating(st);
      else if (p4PageNow == UiPage::CHAT) p4WantAnim = pageChatIsAnimating(st);
    }

    bool pressAnimating = (pressPhase == PressPhase::FADE_IN || pressPhase == PressPhase::FADE_OUT);
    bool interactive = tpActive || s_gestureInj.active() || pageRankIsFlinging() ||
                       pageSettingsIsAnimating() || pageChatIsFlinging() || pressAnimating ||
                       (aodFade != AodFade::NONE) || uiAnimating;

    frame_policy::FramePolicyInput fpIn{};
    fpIn.page               = (uint8_t)p4PageNow;
    fpIn.isClaudeTheme      = ui::isClaudeTheme();
    fpIn.aodActive          = aodActive;
    fpIn.aodFading          = (aodFade != AodFade::NONE);
    fpIn.aodAnimate         = aodAnimate;
    fpIn.approvalActive     = st.approvalActive;
    fpIn.wifiApMode         = st.wifiApMode;
    fpIn.screenOff          = screenOff;
    fpIn.dimmedForNap       = dimmedForNap;
    fpIn.homeDockErrOverlay = (st.dockExpanded && st.turnError && st.errMsg[0] != '\0');
    fpIn.tokensWantAnim     = (p4PageNow == UiPage::TOKENS) && pageTokensIsAnimating(st, cfg, nowMs);
    fpIn.p4WantAnim         = p4WantAnim;
    fpIn.interactive        = interactive;
    fpIn.usbPresent         = snap.battery.usbPresent;
    fpIn.nvaSwitching       = nvaIsSwitching();
    fpIn.baseFps            = settingsEffectiveFps(snap.battery.usbPresent);

    const frame_policy::FramePolicyResult fp = frame_policy::decideFramePolicy(fpIn);
    const bool animPage   = fp.animPage;
    const bool tokensPage = fp.tokensPage;
    const bool tokensAnim = fp.tokensAnim;
    const bool p4Anim     = fp.p4Anim;
    if (wasTokensAnim && !tokensAnim && tokensPage) {
      needTokensSettle = true;
    }
    wasTokensAnim = tokensAnim;

    const uint8_t targetFps = fp.targetFps;
    int64_t frameUs = 1000000LL / targetFps;

    const int64_t drawStartUs = esp_timer_get_time();
    const uint32_t framesBefore = fpsFrames;
    diag::FrameBranch frameBranch = diag::FrameBranch::NONE;
    int16_t frameDmgW = 0, frameDmgH = 0;
    uint8_t frameDmgCnt = 0;
    uint32_t frameDrawPushUs = 0;

    if (!screenOff && !dimmedForNap && canvas) {
      if (needFull) {
        int64_t t0 = esp_timer_get_time();
        if (aodActive) {
          pageHomeDrawAod(*canvas, st, nowMs);
          cancelPress();
        } else {
          nav.draw(*canvas, st, cfg, frame, nowMs);
          if (pressPhase == PressPhase::FADE_OUT || pressPhase == PressPhase::NONE) {
            cancelPress();
          } else {
            syncPressAfterDraw({ 0, 0, UI_W, UI_H });
          }
        }
        hwDisplayPush();
        lastPushUs = (uint32_t)(esp_timer_get_time() - t0);
        frameBranch = diag::FrameBranch::FULL;
        frameDmgW = UI_W; frameDmgH = UI_H; frameDmgCnt = 1; frameDrawPushUs = lastPushUs;
        needFull = false;
        needRankList = false;
        needSettingsList = false;
        needTokensSettle = false;
        needTokensHud = false;
        frame++;
        fpsFrames++;
      } else if (needSettingsList && !aodActive && !st.approvalActive && nav.currentPage() == UiPage::SETTINGS) {
        int64_t t0 = esp_timer_get_time();
        pageSettingsDrawList(*canvas, st, cfg);
        const ui::Rect sr = pageSettingsListRect();
        if (pageSettingsIsScrolling()) cancelPress();
        else syncPressAfterDraw(sr);
        hwDisplayPushRect(sr.x, sr.y, sr.w, sr.h);
        lastPushUs = (uint32_t)(esp_timer_get_time() - t0);
        frameBranch = diag::FrameBranch::SETTINGS_LIST;
        frameDmgW = sr.w; frameDmgH = sr.h; frameDmgCnt = 1; frameDrawPushUs = lastPushUs;
        needSettingsList = false;
        frame++;
        fpsFrames++;
      } else if (needRankList && !aodActive && !st.approvalActive && nav.currentPage() == UiPage::RANK) {
        int64_t t0 = esp_timer_get_time();
        pageRankDrawList(*canvas, st);
        const ui::Rect rr = pageRankListRect();
        syncPressAfterDraw(rr);
        hwDisplayPushRect(rr.x, rr.y, rr.w, rr.h);
        lastPushUs = (uint32_t)(esp_timer_get_time() - t0);
        frameBranch = diag::FrameBranch::RANK_LIST;
        frameDmgW = rr.w; frameDmgH = rr.h; frameDmgCnt = 1; frameDrawPushUs = lastPushUs;
        needRankList = false;
        frame++;
        fpsFrames++;
      } else if (animPage) {
        int16_t dx = 0, dy = 0, dw = 0, dh = 0;
        int64_t t0 = esp_timer_get_time();
        pageHomeDrawStage(*canvas, st, cfg, frame, &dx, &dy, &dw, &dh);
        syncPressAfterDraw({ dx, dy, dw, dh });
        hwDisplayPushRect(dx, dy, dw, dh);
        lastPushUs = (uint32_t)(esp_timer_get_time() - t0);
        frameBranch = diag::FrameBranch::HOME_STAGE;
        frameDmgW = dw; frameDmgH = dh; frameDmgCnt = 1; frameDrawPushUs = lastPushUs;
        frame++;
        fpsFrames++;
      } else if (aodActive && aodFade == AodFade::NONE && aodAnimate) {
        int16_t dx = 0, dy = 0, dw = 0, dh = 0;
        int64_t t0 = esp_timer_get_time();
        pageHomeDrawAodPet(*canvas, st, nowMs, &dx, &dy, &dw, &dh);
        if (dw > 0 && dh > 0) {
          hwDisplayPushRect(dx, dy, dw, dh);
          frameDmgCnt = 1;
        }
        lastPushUs = (uint32_t)(esp_timer_get_time() - t0);
        frameBranch = diag::FrameBranch::AOD_PET;
        frameDmgW = dw; frameDmgH = dh; frameDrawPushUs = lastPushUs;
        frame++;
        fpsFrames++;
      } else if (tokensAnim || (tokensPage && needTokensSettle)) {
        int64_t t0 = esp_timer_get_time();
        if (needTokensHud) {
          pageTokensDrawHud(*canvas, st);
          const ui::ThemeSpec& ts = ui::activeThemeSpec();
          hwDisplayPushRect(ts.tokensHudTopRect.x, ts.tokensHudTopRect.y,
                            ts.tokensHudTopRect.w, ts.tokensHudTopRect.h);
          hwDisplayPushRect(ts.tokensHudBotRect.x, ts.tokensHudBotRect.y,
                            ts.tokensHudBotRect.w, ts.tokensHudBotRect.h);
          frameDmgCnt = (uint8_t)(frameDmgCnt + 2);
          needTokensHud = false;
        }
        pageTokensDrawStage(*canvas, st, cfg, nowMs);
        const ui::Rect tr = pageTokensStageRect();
        // 值班簿有舞台增量表：逐块推真正变过的像素（整屏一次 25–40ms，30fps 撑不住）。
        ui::Rect dmg[8];
        const int nd = pageTokensStageDamage(st, dmg, 8);
        // 按下高亮按整块舞台补画（它只作用于 pressedRect，重叠才动），
        // 推屏仍按增量块走。
        syncPressAfterDraw(tr);
        if (nd > 0) {
          for (int i = 0; i < nd; i++) {
            hwDisplayPushRect(dmg[i].x, dmg[i].y, dmg[i].w, dmg[i].h);
            if (dmg[i].w > frameDmgW) frameDmgW = dmg[i].w;
            if (dmg[i].h > frameDmgH) frameDmgH = dmg[i].h;
          }
          frameDmgCnt = (uint8_t)(frameDmgCnt + nd);
        } else if (nd < 0) {
          hwDisplayPushRect(tr.x, tr.y, tr.w, tr.h);
          frameDmgW = tr.w; frameDmgH = tr.h; frameDmgCnt++;
        }
        lastPushUs = (uint32_t)(esp_timer_get_time() - t0);
        frameBranch = diag::FrameBranch::TOKENS_STAGE;
        frameDrawPushUs = lastPushUs;
        needTokensSettle = false;
        frame++;
        fpsFrames++;
      } else if (p4Anim) {
        int64_t t0 = esp_timer_get_time();
        nav.draw(*canvas, st, cfg, frame, nowMs);
        ui::Rect dmg[8];
        int nd = -1;
        if (p4PageNow == UiPage::QUOTA) nd = pageQuotaDamage(st, dmg, 8);
        else if (p4PageNow == UiPage::DETAIL) nd = pageDetailDamage(st, dmg, 8);
        else if (p4PageNow == UiPage::CHAT) nd = pageChatDamage(st, dmg, 8);
        if (nd > 0) {
          for (int i = 0; i < nd; i++) {
            hwDisplayPushRect(dmg[i].x, dmg[i].y, dmg[i].w, dmg[i].h);
            if (dmg[i].w > frameDmgW) frameDmgW = dmg[i].w;
            if (dmg[i].h > frameDmgH) frameDmgH = dmg[i].h;
          }
          frameDmgCnt = (uint8_t)nd;
        } else if (nd < 0) {
          hwDisplayPush();   // 没有增量表的主题照旧整帧推（保险，不指望走到）
          frameDmgW = UI_W; frameDmgH = UI_H; frameDmgCnt = 1;
        }
        lastPushUs = (uint32_t)(esp_timer_get_time() - t0);
        frameBranch = diag::FrameBranch::P4_DAMAGE;
        frameDrawPushUs = lastPushUs;
        if (nd != 0) {
          frame++;
          fpsFrames++;
        }
      } else if (st.approvalActive) {
        int64_t t0 = esp_timer_get_time();
        pageApprovalDrawBar(*canvas, st, nowMs);
        const ui::Rect ar = pageApprovalBarRect();
        syncPressAfterDraw(ar);
        hwDisplayPushRect(ar.x, ar.y, ar.w, ar.h);
        lastPushUs = (uint32_t)(esp_timer_get_time() - t0);
        frameBranch = diag::FrameBranch::APPROVAL_BAR;
        frameDmgW = ar.w; frameDmgH = ar.h; frameDmgCnt = 1; frameDrawPushUs = lastPushUs;
        frame++;
        fpsFrames++;
      }
      if (pressNeedsPush) {
        int64_t t0 = esp_timer_get_time();
        restorePressClean(pressedRect);
        if (pressAlpha > 0) {
          ui::drawPressedOverlay(*canvas, pressedRect, 12, pressAlpha);
        }
        hwDisplayPushRect(pressedRect.x, pressedRect.y, pressedRect.w, pressedRect.h);
        lastPushUs = (uint32_t)(esp_timer_get_time() - t0);
        frameDrawPushUs += lastPushUs;
        frameDmgCnt++;
        if (frameBranch == diag::FrameBranch::NONE) {
          frameBranch = diag::FrameBranch::PRESS_ONLY;
          frameDmgW = pressedRect.w; frameDmgH = pressedRect.h;
        }
        pressNeedsPush = false;
        if (fpsFrames == framesBefore) {
          frame++;
          fpsFrames++;
        }
      }
    }
    if (fpsFrames != framesBefore) {
      uiBusyUs += (uint32_t)(esp_timer_get_time() - drawStartUs);
      lastDrawMs = nowMs;
      drawCount++;
    }

    int64_t nowUs = esp_timer_get_time();
    if (s_flightRec.isRecording()) {
      diag::FlightSample fs{};
      fs.drawPushUs = frameDrawPushUs;
      fs.dmgW       = frameDmgW;
      fs.dmgH       = frameDmgH;
      fs.branch     = (uint8_t)frameBranch;
      fs.targetFps  = targetFps;
      fs.dmgCnt     = frameDmgCnt;
      fs.page       = (uint8_t)p4PageNow;
      fs.nvaState   = (uint8_t)nvaActiveState();
      fs.animReason = lastAnimReason;
      fs.cpuMhz     = (uint8_t)curCpuMhz;
      fs.brtRaw     = currentBrightRaw();
      fs.flags      = (aodActive ? diag::FLIGHT_AOD : 0u) |
                      ((screenOff || dimmedForNap) ? diag::FLIGHT_SCREENOFF : 0u) |
                      (st.approvalActive ? diag::FLIGHT_APPROVAL : 0u) |
                      (pressAnimating ? diag::FLIGHT_PRESS : 0u) |
                      ((animPage || tokensAnim || p4Anim || aodFade != AodFade::NONE) ? diag::FLIGHT_ANIM : 0u);
      s_flightRec.record((uint64_t)nowUs, fs);
    }
    if (s_flightRec.pollDone((uint64_t)nowUs)) {
      dumpFlightTrace();
    }
    int64_t elapsedUs = nowUs - fpsWindowStartUs;
    if (elapsedUs >= 1000000) {
      curFps = (float)fpsFrames * 1000000.0f / (float)elapsedUs;
      // 只有"真在动"的窗口才更新 drawFps；静帧保留上次值，别再显示 0fps。
      if (fpsFrames >= 8) drawFps = curFps;
      if (animPage && !screenOff && !dimmedForNap && curFps > 5.0f) {
        lastHomeFps = curFps;
      }
      if (elapsedUs > 0) {
        const uint64_t win = (uint64_t)elapsedUs;
        const uint32_t uiPct = (uint32_t)((uint64_t)uiBusyUs * 100u / win);
        const uint32_t decPct = (uint32_t)((uint64_t)decBusyUs * 100u / win);
        uiBusyPct = (uint8_t)(uiPct > 100 ? 100 : uiPct);
        decBusyPct = (uint8_t)(decPct > 100 ? 100 : decPct);
      }
      uiBusyUs = 0;
      decBusyUs = 0;
      fpsFrames = 0;
      fpsWindowStartUs = nowUs;
    }

    nextFrameAt += frameUs;
    if (nextFrameAt < nowUs - frameUs) nextFrameAt = nowUs;
    int64_t waitUs = nextFrameAt - nowUs;
    // 同核低优先级 task_decode 需要空闲时间片读取 LittleFS .nva 与做 zlib 解压：
    // 切换新动作期间至少让出 6ms 加速首帧落盘；动画页帧预算吃紧时至少让出 3ms 防饿死。
    const uint32_t minYieldMs = fp.minYieldMs;
    uint32_t delayMs = (waitUs > 1000) ? (uint32_t)(waitUs / 1000) : 1u;
    if (delayMs < minYieldMs) delayMs = minYieldMs;
    vTaskDelay(pdMS_TO_TICKS(delayMs));
  }
}

}  // namespace

void setup() {
  hwInit();
  settingsLoad();
  ui::setActiveTheme((ui::UiTheme)settingsGet().uiTheme);
  hwPowerTick(millis());
  hwDisplayBrightness(settingsGet().brightPct);

  uint8_t mac[6] = {0};
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  char devId[16];
  snprintf(devId, sizeof(devId), "%02X%02X%02X", mac[3], mac[4], mac[5]);
  novaStateInit(devId, NOVA_FW_VER);
  {
    const HwBattery bootBat = hwBattery();
    novaStateWithLock([&](NovaState& st) {
      st.pwrOnSrc  = bootBat.pwrOnSrc;
      st.pwrOffSrc = bootBat.pwrOffSrc;
    });
  }
  Serial.printf("nova: deviceId=%s\n", devId);

  char petRoot[64];
  bool missingClawd = false;
  resolveActivePetRoot(settingsGet().petKind, petRoot, sizeof(petRoot), &missingClawd);
  if (!nvaInit(petRoot)) {
    Serial.println("nvaInit: no .nva assets found, using fallback orb");
  }
  if (!hwBusStart()) {
    Serial.println("hwBusStart failed");
    while (1) delay(1000);
  }
  if (!netStart()) {
    Serial.println("netStart failed");
    while (1) delay(1000);
  }

  BusSnapshot initSnap = hwBusSnapshot();
  if (activeAudioPet() == 1) {
    sfxPlayClawdEvent("boot", settingsGet().soundPct, initSnap.time.H,
                      initSnap.timeValid, settingsGet().quietHours);
  } else if (!sfxSpeakFile("/audio/boot.adp", settingsGet().soundPct, initSnap.time.H,
                           initSnap.timeValid, settingsGet().quietHours)) {
    playPetSfx(SfxKind::NEW_EVENT, settingsGet().soundPct);
  }
  if (missingClawd) {
    pageHomeShowBubble("请先插含 /pets/clawd 的 TF 卡", 5500u, millis());
  }
  xTaskCreatePinnedToCore(uiTaskFn, "task_ui", 10240, nullptr, 5, nullptr, 1);
}

void loop() {
  vTaskDelay(portMAX_DELAY);
}
