#include "app/serial_cmd.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <esp_task_wdt.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <mbedtls/base64.h>
#include <string.h>

#include "anim/nva.h"
#include "app/perf_rec.h"
#include "app/pet_runtime.h"
#include "hw/audio.h"
#include "hw/bus.h"
#include "hw/hw.h"
#include "hw/sdcard.h"
#include "model/settings.h"
#include "model/state.h"
#include "net/net.h"
#include "ui/canvas.h"
#include "ui/nav.h"
#include "ui/pages.h"
#include "ui/theme.h"

namespace app {

volatile int8_t  g_aodForceReq = -1;
volatile bool    g_pendingTap  = false;
volatile bool    g_pendingInteract = false;
volatile int16_t g_pendingTapX = 0;
volatile int16_t g_pendingTapY = 0;
volatile int8_t  g_pendingTransPage = -1;
volatile int8_t  g_pendingTransDir  = 0;

diag::FlightRecorder<256> g_flightRec;
diag::GestureInjector     g_gestureInj;

namespace {

int8_t parseSerialPageId(const char* p) {
  if (!p) return -1;
  if (strcmp(p, "home") == 0)     return (int8_t)UiPage::HOME;
  if (strcmp(p, "quota") == 0)    return (int8_t)UiPage::QUOTA;
  if (strcmp(p, "rank") == 0)     return (int8_t)UiPage::RANK;
  if (strcmp(p, "detail") == 0)   return (int8_t)UiPage::DETAIL;
  if (strcmp(p, "settings") == 0) return (int8_t)UiPage::SETTINGS;
  if (strcmp(p, "tokens") == 0)   return (int8_t)UiPage::TOKENS;
  if (strcmp(p, "chat") == 0)     return (int8_t)UiPage::CHAT;
  if (strcmp(p, "dictate") == 0)  return (int8_t)UiPage::DICTATE;
  return -1;
}

void printStatCommand(const UiNav& nav) {
  static NovaState snap;
  novaStateRead(&snap);
  Serial.printf("STAT fps=%.1f drawFps=%.1f pushUs=%lu idle=%lu draws=%lu "
                "heap=%lu psram=%lu mhz=%u anim=%d pwr=%u brt=%u lcd=%u aod=%u "
                "pg=%u th=%u tfps=%u cpu=%u/%u bat=%u%% %umV stage=%u chg=%umA tmp=%dC usb=%d\n",
                snap.tel.fps, snap.tel.drawFps, (unsigned long)snap.tel.pushUs,
                (unsigned long)(snap.tel.nowMs > snap.tel.lastDrawMs ? snap.tel.nowMs - snap.tel.lastDrawMs : 0),
                (unsigned long)snap.tel.drawCount,
                (unsigned long)snap.tel.freeHeap, (unsigned long)snap.tel.freePsram,
                (unsigned)snap.tel.cpuMhz, (int)nvaActiveState(),
                (unsigned)snap.tel.pwrProfile, (unsigned)snap.tel.effBright,
                snap.tel.lcdOff ? 0u : 1u, snap.tel.aodActive ? 1u : 0u,
                (unsigned)nav.currentPage(), (unsigned)ui::activeTheme(),
                (unsigned)perfrec::lastTargetFps(),
                (unsigned)snap.tel.uiBusyPct, (unsigned)snap.tel.decBusyPct,
                (unsigned)snap.tel.battPct, (unsigned)snap.tel.battMv,
                (unsigned)snap.tel.battStage, (unsigned)snap.tel.chgMa,
                (int)snap.tel.battTempC, snap.tel.usbPresent ? 1 : 0);
  Serial.printf("fails=qin=%lu qaudio=%lu qnet=%lu fs=%lu nvs=%lu\n",
                (unsigned long)hwBusInputDropCount(),
                (unsigned long)hwAudioQueueDropCount(),
                (unsigned long)netPublishQueueDropCount(),
                (unsigned long)hwAudioFsFailCount(),
                (unsigned long)settingsNvsFailCount());
  const AudioDiag ad = hwAudioDiag();
  Serial.printf("audio=aq=%lu ap=%lu al=%lu sk=%lu pa=%d force=%d delay=%lu amp=%u\n",
                (unsigned long)ad.tonesQueued, (unsigned long)ad.tonesPlayed,
                (unsigned long)ad.tonesAborted, (unsigned long)ad.tonesRecSkip,
                ad.paOn ? 1 : 0, (int)ad.paForce,
                (unsigned long)ad.paDelayMs, (unsigned)ad.amp);
}

void printBatCommand() {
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
}

// ── 性能记录 / 设置读写（tools/perf_probe.py 用）────────────────────
void handleRecCommand(JsonDocument& doc, UiNav& nav, bool& needFull) {
  const char* op = doc["op"] | "status";
  if (strcmp(op, "start") == 0) {
    const char* modeS = doc["mode"] | "auto";
    const char* plan  = doc["plan"] | "full";
    const uint16_t cellMs  = (uint16_t)(doc["cellMs"] | 4000);
    const uint32_t delayMs = (uint32_t)(doc["delayMs"] | 0);
    if (strcmp(modeS, "live") == 0)        perfrec::startLive(cellMs);
    else if (strcmp(plan, "quick") == 0)   perfrec::startQuick(cellMs, delayMs);
    else if (strcmp(plan, "tail") == 0)    perfrec::startTail(cellMs);
    else if (strcmp(plan, "trans") == 0)   perfrec::startTrans(cellMs);
    else                                   perfrec::startAuto(cellMs, delayMs);
  } else if (strcmp(op, "stop") == 0) {
    perfrec::stop(millis());
  } else if (strcmp(op, "status") == 0) {
    perfrec::printStatus(millis());
  } else if (strcmp(op, "list") == 0) {
    perfrec::listFiles();
  } else if (strcmp(op, "dump") == 0) {
    perfrec::dumpFile(doc["file"] | "");
  } else if (strcmp(op, "clear") == 0) {
    perfrec::clearFiles((doc["confirm"] | 0) == 1);
  } else if (strcmp(op, "mark") == 0) {
    perfrec::mark(doc["note"] | "");
  } else {
    Serial.println("{\"rec\":{\"ok\":false,\"err\":\"unknown_op\"}}");
  }
  (void)nav;
  (void)needFull;
}

void printSettingsDump() {
  NovaSettings& cfg = settingsMut();
  Serial.print("SETTINGS {");
  bool first = true;
  for (const SettingDef& d : kSettings) {
    Serial.printf("%s\"%s\":%u", first ? "" : ",", d.key, (unsigned)settingsFieldGet(cfg, d));
    first = false;
  }
  Serial.println("}");
}

// 逐项写设置：崩溃/中断后用 get 的快照逐条 set 回去，比「恢复出厂」轻得多。
void applySettingFromSerial(JsonDocument& doc, UiNav& nav, bool& needFull) {
  const char* key = doc["k"] | "";
  if (!key[0] || !doc["v"].is<int>()) {
    Serial.println("{\"set\":{\"ok\":false,\"err\":\"need_k_v\"}}");
    return;
  }
  const int v = doc["v"] | 0;
  for (const SettingDef& d : kSettings) {
    if (strcmp(d.key, key) != 0) continue;
    const uint16_t val = settingsSanitize(d, (uint16_t)(v < 0 ? 0 : v));
    settingsFieldSet(settingsMut(), d, val);
    settingsSave();
    if (strcmp(key, "theme") == 0 || strcmp(key, "cl_light") == 0) {
      nav.applyTheme((ui::UiTheme)settingsGet().uiTheme, millis());
      needFull = true;
    }
    Serial.printf("{\"set\":{\"ok\":true,\"k\":\"%s\",\"v\":%u}}\n", key, (unsigned)val);
    return;
  }
  Serial.printf("{\"set\":{\"ok\":false,\"err\":\"unknown_key\",\"k\":\"%s\"}}\n", key);
}

void handlePageCommand(const char* p, UiNav& nav, bool& needFull) {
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
  else if (strcmp(p, "dictate") == 0)  { nav.switchPage(UiPage::DICTATE, serialNowMs); needFull = true; }
  g_pendingInteract = true;
}

}  // namespace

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

void dumpFlightTrace() {
  if (!g_flightRec.isReadyToDump()) return;
  Serial.printf("TRAC_BEGIN {\"count\":%u,\"dropped\":%lu,\"durMs\":%lu}\n",
                (unsigned)g_flightRec.count(),
                (unsigned long)g_flightRec.dropped(),
                (unsigned long)g_flightRec.durationMs());
  for (size_t i = 0; i < g_flightRec.count(); i++) {
    const diag::FlightSample& s = g_flightRec.at(i);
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
  g_flightRec.markDumped();
}

void pollSerialCommands(UiNav& nav, bool& needFull,
                        uint32_t& fpsFrames, int64_t& fpsWindowStartUs,
                        int64_t& nextFrameAt) {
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
            printStatCommand(nav);
          } else if (strcmp(cmd, "sfxdiag") == 0) {
            if (doc.containsKey("pa"))      hwAudioSetPaForce((int8_t)(doc["pa"] | -1));
            if (doc.containsKey("delayMs")) hwAudioSetPaDelayMs((uint32_t)(doc["delayMs"] | 150));
            if (doc.containsKey("amp"))     hwAudioSetAmp((uint16_t)(doc["amp"] | 0));
            const AudioDiag ad = hwAudioDiag();
            Serial.printf("{\"sfxdiag\":{\"pa\":%d,\"force\":%d,\"delay\":%lu,\"amp\":%u}}\n",
                          ad.paOn ? 1 : 0, (int)ad.paForce,
                          (unsigned long)ad.paDelayMs, (unsigned)ad.amp);
          } else if (strcmp(cmd, "tone") == 0) {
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
            printBatCommand();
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
            handlePageCommand(doc["page"] | "home", nav, needFull);
          } else if (strcmp(cmd, "theme") == 0) {
            const int tv = doc["v"] | settingsGet().uiTheme;
            if (tv >= 0 && tv <= 2) {
              settingsApplyAction(UiAction::SET_THEME, tv);
              nav.applyTheme((ui::UiTheme)tv, millis());
              needFull = true;
              g_pendingInteract = true;
            }
          } else if (strcmp(cmd, "rec") == 0) {
            handleRecCommand(doc, nav, needFull);
          } else if (strcmp(cmd, "get") == 0) {
            printSettingsDump();
          } else if (strcmp(cmd, "set") == 0) {
            applySettingFromSerial(doc, nav, needFull);
          } else if (strcmp(cmd, "tap") == 0) {
            g_pendingTapX = (int16_t)(doc["x"] | 0);
            g_pendingTapY = (int16_t)(doc["y"] | 0);
            g_pendingTap = true;
          } else if (strcmp(cmd, "demo") == 0) {
            pageHomeSetDemoOverride(doc["anim"] | -1);
            needFull = true;
          } else if (strcmp(cmd, "statrate") == 0) {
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
            g_aodForceReq = (doc["on"] | 0) ? 1 : 0;
          } else if (strcmp(cmd, "aodidle") == 0) {
            int sec = doc["sec"] | 30;
            if (sec < 10) sec = 10;
            if (sec > 600) sec = 600;
            settingsMut().batSleepSec = (uint16_t)sec;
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
            const int durMs = doc["ms"] | 1500;
            if (durMs <= 0) g_flightRec.stopNow();
            else g_flightRec.start((uint64_t)esp_timer_get_time(), (uint32_t)durMs);
          } else if (strcmp(cmd, "swipe") == 0) {
            const int16_t x0 = (int16_t)(doc["x0"] | (UI_W - 40));
            const int16_t y0 = (int16_t)(doc["y0"] | (UI_H / 2));
            const int16_t x1 = (int16_t)(doc["x1"] | 40);
            const int16_t y1 = (int16_t)(doc["y1"] | y0);
            const uint32_t durMs = (uint32_t)(doc["ms"] | 180);
            g_gestureInj.startSwipe(x0, y0, x1, y1, durMs, millis());
            g_pendingInteract = true;
          } else if (strcmp(cmd, "hold") == 0) {
            const int16_t x = (int16_t)(doc["x"] | (UI_W / 2));
            const int16_t y = (int16_t)(doc["y"] | (UI_H - 48));
            const int16_t endX = (int16_t)(doc["endX"] | x);
            const int16_t endY = (int16_t)(doc["endY"] | y);
            const uint32_t holdMs = (uint32_t)(doc["ms"] | 800);
            const uint32_t moveMs = (uint32_t)(doc["moveMs"] | 140);
            g_gestureInj.startHold(x, y, holdMs, endX, endY, moveMs, millis());
            g_pendingInteract = true;
          } else if (strcmp(cmd, "trans") == 0) {
            const int8_t pid = parseSerialPageId(doc["page"] | "quota");
            if (pid >= 0) {
              g_pendingTransPage = pid;
              g_pendingTransDir = (int8_t)(doc["dir"] | 1);
              g_pendingInteract = true;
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

}  // namespace app
