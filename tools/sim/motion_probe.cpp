// 动效时间轴观测与不变量探针（主机模拟器）：
// 逐帧推进虚拟时钟，记录每帧像素变化、脏矩形覆盖率、估算推屏耗时、变化质心轨迹，
// 并可选导出关键帧 PNG 供 render_motion_report.py 合成胶片图与洋葱皮轨迹图。
//
// 独立于 tools/sim/main.cpp，避免与静态像素基线互相牵制。

#include "anim/nva.h"
#include "model/settings.h"
#include "model/state.h"
#include "ui/canvas.h"
#include "ui/nav.h"
#include "ui/pages.h"
#include "ui/theme.h"
#include "ui/transition.h"
#include <canvas/Arduino_Canvas.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>
#include <zlib.h>

namespace fs = std::filesystem;

namespace {

// 实测 QSPI 有效吞吐（ARCHITECTURE.md §5：63KB ≈ 23ms → ~2.7 MB/s）。
constexpr double kQspiBytesPerMs = 2700.0;

void writeBe32(std::vector<uint8_t>& out, uint32_t v) {
  out.push_back((uint8_t)(v >> 24));
  out.push_back((uint8_t)(v >> 16));
  out.push_back((uint8_t)(v >> 8));
  out.push_back((uint8_t)v);
}

void writeChunk(std::vector<uint8_t>& out, const char tag[4], const uint8_t* data, size_t len) {
  writeBe32(out, (uint32_t)len);
  size_t tagPos = out.size();
  out.insert(out.end(), tag, tag + 4);
  if (len && data) out.insert(out.end(), data, data + len);
  uLong crc = crc32(0L, Z_NULL, 0);
  crc = crc32(crc, out.data() + tagPos, (uInt)(4 + len));
  writeBe32(out, (uint32_t)crc);
}

bool saveRgb565Png(const std::string& path, const uint16_t* fb, int w, int h) {
  std::vector<uint8_t> raw((size_t)h * (1 + w * 3));
  for (int y = 0; y < h; y++) {
    uint8_t* row = raw.data() + (size_t)y * (1 + w * 3);
    row[0] = 0;
    for (int x = 0; x < w; x++) {
      uint16_t c = fb[y * w + x];
      row[1 + x * 3 + 0] = (uint8_t)(((c >> 11) & 0x1F) * 255 / 31);
      row[1 + x * 3 + 1] = (uint8_t)(((c >> 5) & 0x3F) * 255 / 63);
      row[1 + x * 3 + 2] = (uint8_t)((c & 0x1F) * 255 / 31);
    }
  }
  uLongf compLen = compressBound((uLong)raw.size());
  std::vector<uint8_t> comp(compLen);
  if (compress2(comp.data(), &compLen, raw.data(), (uLong)raw.size(), 6) != Z_OK) return false;

  std::vector<uint8_t> png = { 137, 80, 78, 71, 13, 10, 26, 10 };
  uint8_t ihdr[13] = {
    (uint8_t)(w >> 24), (uint8_t)(w >> 16), (uint8_t)(w >> 8), (uint8_t)w,
    (uint8_t)(h >> 24), (uint8_t)(h >> 16), (uint8_t)(h >> 8), (uint8_t)h,
    8, 2, 0, 0, 0
  };
  writeChunk(png, "IHDR", ihdr, sizeof(ihdr));
  writeChunk(png, "IDAT", comp.data(), (size_t)compLen);
  writeChunk(png, "IEND", nullptr, 0);

  FILE* f = std::fopen(path.c_str(), "wb");
  if (!f) return false;
  std::fwrite(png.data(), 1, png.size(), f);
  std::fclose(f);
  return true;
}

double rgb565Luma(uint16_t c) {
  const double r = (double)(((c >> 11) & 0x1F) * 255 / 31);
  const double g = (double)(((c >> 5) & 0x3F) * 255 / 63);
  const double b = (double)((c & 0x1F) * 255 / 31);
  return 0.299 * r + 0.587 * g + 0.114 * b;
}

struct FrameMetrics {
  int frameIdx = 0;
  uint32_t tMs = 0;
  bool anim = false;
  std::vector<ui::Rect> dmg;
  size_t dmgPx = 0;
  size_t changedPx = 0;
  size_t outsideDmgPx = 0;
  double estPushMs = 0.0;
  double dmgEfficiency = 0.0;
  double centroidX = -1.0;
  double centroidY = -1.0;
  double lumaDelta = 0.0;
  int minX = -1, minY = -1, maxX = -1, maxY = -1;
  int nvaState = -1;
  std::string pngName;
};

struct ScenarioResult {
  std::string name;
  std::string desc;
  bool ok = true;
  std::string failReason;
  std::vector<FrameMetrics> frames;
  double maxPushMs = 0.0;
  size_t maxChangedPx = 0;
  size_t totalOutsidePx = 0;
  int activeFrames = 0;
  bool settled = true;
};

struct ProbeOpts {
  std::string outDir = "tools/sim/out/motion";
  std::vector<std::string> filter;
  bool noImages = false;
  bool allFrames = false;
  bool listOnly = false;
};

FrameMetrics analyzeStep(int frameIdx, uint32_t tMs, bool anim,
                         const uint16_t* prev, const uint16_t* curr,
                         const std::vector<ui::Rect>& dmg) {
  FrameMetrics m;
  m.frameIdx = frameIdx;
  m.tMs = tMs;
  m.anim = anim;
  m.dmg = dmg;
  m.nvaState = (int)nvaActiveState();

  const size_t nPx = (size_t)UI_W * UI_H;
  // 用位图精确统计多个脏矩形的并集面积，避免重叠矩形被重复计入带宽预算。
  std::vector<uint8_t> dmgMask(nPx, 0);
  for (const ui::Rect& r : dmg) {
    int x0 = std::max<int>(0, r.x);
    int y0 = std::max<int>(0, r.y);
    int x1 = std::min<int>(UI_W, r.x + r.w);
    int y1 = std::min<int>(UI_H, r.y + r.h);
    for (int y = y0; y < y1; y++) {
      uint8_t* row = dmgMask.data() + (size_t)y * UI_W;
      for (int x = x0; x < x1; x++) {
        if (!row[x]) {
          row[x] = 1;
          m.dmgPx++;
        }
      }
    }
  }
  m.estPushMs = (double)(m.dmgPx * 2u) / kQspiBytesPerMs;

  double sumX = 0.0, sumY = 0.0, sumLuma = 0.0;
  for (int y = 0; y < UI_H; y++) {
    for (int x = 0; x < UI_W; x++) {
      const size_t idx = (size_t)y * UI_W + x;
      if (curr[idx] == prev[idx]) continue;
      m.changedPx++;
      if (!dmgMask[idx]) m.outsideDmgPx++;
      sumX += x;
      sumY += y;
      sumLuma += std::fabs(rgb565Luma(curr[idx]) - rgb565Luma(prev[idx]));
      if (m.minX < 0 || x < m.minX) m.minX = x;
      if (m.minY < 0 || y < m.minY) m.minY = y;
      if (x > m.maxX) m.maxX = x;
      if (y > m.maxY) m.maxY = y;
    }
  }
  if (m.changedPx > 0) {
    m.centroidX = sumX / (double)m.changedPx;
    m.centroidY = sumY / (double)m.changedPx;
    m.lumaDelta = sumLuma / (double)m.changedPx;
  }
  if (m.dmgPx > 0) {
    m.dmgEfficiency = (double)m.changedPx / (double)m.dmgPx;
  }
  return m;
}

void writeTraceJsonl(const std::string& path, const ScenarioResult& res) {
  FILE* f = std::fopen(path.c_str(), "wb");
  if (!f) return;
  for (const auto& m : res.frames) {
    std::fprintf(f,
                 "{\"frame\":%d,\"t_ms\":%u,\"anim\":%s,\"dmg\":[",
                 m.frameIdx, (unsigned)m.tMs, m.anim ? "true" : "false");
    for (size_t i = 0; i < m.dmg.size(); i++) {
      const auto& r = m.dmg[i];
      std::fprintf(f, "%s[%d,%d,%d,%d]", i ? "," : "", r.x, r.y, r.w, r.h);
    }
    std::fprintf(f,
                 "],\"dmg_px\":%zu,\"dmg_bytes\":%zu,\"est_push_ms\":%.2f,"
                 "\"changed_px\":%zu,\"outside_dmg_px\":%zu,\"dmg_eff\":%.3f,"
                 "\"centroid\":[%.1f,%.1f],\"luma_delta\":%.2f,"
                 "\"bbox\":[%d,%d,%d,%d],\"nva_state\":%d,\"png\":\"%s\"}\n",
                 m.dmgPx, m.dmgPx * 2u, m.estPushMs,
                 m.changedPx, m.outsideDmgPx, m.dmgEfficiency,
                 m.centroidX, m.centroidY, m.lumaDelta,
                 m.minX, m.minY, m.maxX, m.maxY, m.nvaState,
                 m.pngName.c_str());
  }
  std::fclose(f);
}

void populateBaseClaudeState(NovaState& st, NovaSettings& cfg) {
  std::memset(&st, 0, sizeof(st));
  cfg = NovaSettings{};
  cfg.uiTheme = 2;
  cfg.petKind = 1;
  settingsMut() = cfg;
  ui::setActiveTheme(ui::UiTheme::CLAUDE);

  std::strcpy(st.net.deviceId, "D93468");
  std::strcpy(st.net.fwVer, NOVA_FW_VER);
  std::strcpy(st.net.ip, "192.0.2.42");
  st.net.rssi = -48;
  st.net.wifiConnected = true;
  st.net.mqttConnected = true;
  st.live.run = 1;
  st.live.wait = 0;
  st.live.sess = 3;
  st.live.ctxPct = 62;
  std::strcpy(st.live.activeModel, "GPT-6.2 ASTRA");
  std::strcpy(st.live.sessTitle, "issue 核查与复盘");
  std::strcpy(st.live.lastTool, "bash");
  std::strcpy(st.live.msg, "./tools/pio.sh run -e waveshare");
  st.tel.hour = 21;
  st.tel.minute = 4;
  st.tel.second = 10;
  st.tel.month = 11;
  st.tel.day = 29;
  st.tel.dow = 0;
  st.tel.timeValid = true;
  st.tel.fps = 58.0f;
  st.tel.drawFps = 58.0f;
  st.tel.cpuMhz = 240;
  st.tel.pushUs = 3200;
  st.tel.freeHeap = 43100;
  st.tel.freePsram = 6082000;
  st.tel.battPct = 78;
  st.tel.battMv = 4120;
  st.tel.usbPresent = true;
  st.tel.charging = true;
  st.tel.nowMs = 6500;
  st.net.lastMqttRxMs = 6000;
  st.live.rxMs = 5500;
  st.quota.rxMs = 6500;
  st.rank.rxMs = 6500;
  st.live.gen = 12;
  st.quota.gen = 7;
  st.rank.gen = 3;

  // Quota cards
  st.quota.nCards = 3;
  std::strcpy(st.quota.cards[0].id, "ds");
  std::strcpy(st.quota.cards[0].name, "DeepSeek");
  std::strcpy(st.quota.cards[0].kind, "bal");
  st.quota.cards[0].val = 128.40;
  std::strcpy(st.quota.cards[0].cur, "CNY");
  st.quota.cards[0].ageSec = 300;

  std::strcpy(st.quota.cards[1].id, "oc");
  std::strcpy(st.quota.cards[1].name, "OpenCode Go");
  std::strcpy(st.quota.cards[1].kind, "win");
  st.quota.cards[1].ageSec = 120;
  st.quota.cards[1].nBars = 2;
  st.quota.cards[1].bars[0] = { 62, "5h", 11520 };
  st.quota.cards[1].bars[1] = { 91, "w", 266400 };

  std::strcpy(st.quota.cards[2].id, "od");
  std::strcpy(st.quota.cards[2].name, "OpenDesign");
  std::strcpy(st.quota.cards[2].kind, "win");
  st.quota.cards[2].ageSec = 90;
  st.quota.cards[2].nBars = 1;
  st.quota.cards[2].bars[0] = { 100, "w", 86400 };

  // Token 14-day series
  static constexpr const char* kDates[14] = {
    "11-16", "11-17", "11-18", "11-19", "11-20", "11-21", "11-22",
    "11-23", "11-24", "11-25", "11-26", "11-27", "11-28", "11-29"
  };
  static constexpr uint64_t kVals[14] = {
    142000000ULL, 86000000ULL,  61000000ULL,  103000000ULL, 215000000ULL,
    661000000ULL, 328000000ULL, 94000000ULL,  72000000ULL,  186000000ULL,
    242000000ULL, 115000000ULL, 58000000ULL,  248000000ULL
  };
  st.tokens.nDays = 14;
  for (int i = 0; i < 14; i++) {
    std::strcpy(st.tokens.days[i].date, kDates[i]);
    st.tokens.days[i].tokens = kVals[i];
  }
  st.tokens.total = 2611000000ULL;
  st.tokens.avgOverride = 0;
  st.tokens.spanDays = 14;
  st.tokens.cachePct = 97.4f;

  // Approval sample
  std::strcpy(st.approval.id, "ap_probe");
  std::strcpy(st.approval.tool, "Bash");
  std::strcpy(st.approval.reason, "rm -rf recordings/*.wav");
  st.approval.ttlMs = 15000;
  st.approval.arrivedMs = 6500;
}

class ScenarioRecorder {
public:
  ScenarioRecorder(const std::string& name, const std::string& desc,
                   const ProbeOpts& opts, int totalExpectedSteps)
      : m_opts(opts), m_totalSteps(std::max(1, totalExpectedSteps)) {
    m_res.name = name;
    m_res.desc = desc;
    m_dir = opts.outDir + "/" + name;
    m_frameDir = m_dir + "/frames";
    fs::create_directories(m_dir);
    if (!opts.noImages) fs::create_directories(m_frameDir);
  }

  void setBaselineFrame(const uint16_t* fb) {
    m_prev.assign(fb, fb + (size_t)UI_W * UI_H);
    if (!m_opts.noImages) {
      saveRgb565Png(m_frameDir + "/base.png", fb, UI_W, UI_H);
    }
  }

  bool shouldSavePng(int stepIdx, bool forceKey = false) const {
    if (m_opts.noImages) return false;
    if (m_opts.allFrames || forceKey) return true;
    if (stepIdx == 0 || stepIdx == m_totalSteps - 1) return true;
    const int stride = std::max(1, m_totalSteps / 8);
    return (stepIdx % stride) == 0;
  }

  const FrameMetrics& record(int stepIdx, uint32_t tMs, bool anim,
                             const uint16_t* fb, const std::vector<ui::Rect>& dmg,
                             bool forceKey = false) {
    FrameMetrics m = analyzeStep(stepIdx, tMs, anim, m_prev.data(), fb, dmg);
    if (shouldSavePng(stepIdx, forceKey)) {
      char buf[32];
      std::snprintf(buf, sizeof(buf), "f%03d_t%04u.png", stepIdx, (unsigned)tMs);
      m.pngName = buf;
      saveRgb565Png(m_frameDir + "/" + buf, fb, UI_W, UI_H);
    }
    m_res.maxPushMs = std::max(m_res.maxPushMs, m.estPushMs);
    m_res.maxChangedPx = std::max(m_res.maxChangedPx, m.changedPx);
    m_res.totalOutsidePx += m.outsideDmgPx;
    if (m.changedPx > 0) m_res.activeFrames++;
    m_prev.assign(fb, fb + (size_t)UI_W * UI_H);
    m_res.frames.push_back(std::move(m));
    return m_res.frames.back();
  }

  void fail(const std::string& reason) {
    if (m_res.ok) {
      m_res.ok = false;
      m_res.failReason = reason;
    }
  }

  ScenarioResult finish() {
    writeTraceJsonl(m_dir + "/trace.jsonl", m_res);
    return m_res;
  }

private:
  ProbeOpts m_opts;
  int m_totalSteps;
  std::string m_dir;
  std::string m_frameDir;
  std::vector<uint16_t> m_prev;
  ScenarioResult m_res;
};

ScenarioResult runTransitionScenario(const std::string& name, const std::string& desc,
                                     TransKind kind, uint32_t durMs,
                                     UiPage fromPage, UiPage toPage,
                                     bool toApproval, const ProbeOpts& opts) {
  Arduino_Canvas canvas(UI_W, UI_H, nullptr);
  canvas.begin();
  UiNav nav;
  NovaState st;
  NovaSettings cfg;
  populateBaseClaudeState(st, cfg);

  nvaSetState(NvaAnimKey::IDLE, false, true);
  for (int i = 0; i < 4; i++) nvaTick(6500u + (uint32_t)i * 120u);

  const size_t fbPx = (size_t)UI_W * UI_H;
  st.approval.active = false;
  nav.setPage(fromPage);
  nav.draw(canvas, st, cfg, 0, 6500);
  std::vector<uint16_t> fromBuf(canvas.getFramebuffer(), canvas.getFramebuffer() + fbPx);

  st.approval.active = toApproval;
  if (toPage == UiPage::SETTINGS) pageSettingsSetTab(0);
  nav.setPage(toPage);
  nav.draw(canvas, st, cfg, 0, 6500);
  std::vector<uint16_t> toBuf(canvas.getFramebuffer(), canvas.getFramebuffer() + fbPx);

  const int steps = 12;
  ScenarioRecorder rec(name, desc, opts, steps + 1);
  rec.setBaselineFrame(fromBuf.data());

  const std::vector<ui::Rect> fullDmg = { { 0, 0, UI_W, UI_H } };
  for (int i = 0; i <= steps; i++) {
    const float u = (float)i / (float)steps;
    const uint32_t t = (uint32_t)std::lround(u * (float)durMs);
    transComposeFrame(canvas, fromBuf.data(), toBuf.data(), kind, u, nullptr, true);
    rec.record(i, t, i < steps, canvas.getFramebuffer(), fullDmg, true);
  }

  // 终帧必须逐像素等于目标页。
  const uint16_t* finalFb = canvas.getFramebuffer();
  for (size_t i = 0; i < fbPx; i++) {
    if (finalFb[i] != toBuf[i]) {
      rec.fail("final frame does not match target buffer");
      break;
    }
  }
  ScenarioResult res = rec.finish();
  if (res.ok && res.activeFrames < 6) {
    res.ok = false;
    res.failReason = "too few active transition frames";
  }
  return res;
}

ScenarioResult runTokensIntro(const ProbeOpts& opts) {
  Arduino_Canvas canvas(UI_W, UI_H, nullptr);
  canvas.begin();
  UiNav nav;
  NovaState st;
  NovaSettings cfg;
  populateBaseClaudeState(st, cfg);

  nav.setPage(UiPage::TOKENS);
  pageTokensOnEnter(6500);
  pageTokensDraw(canvas, st, 6500);

  const int totalSteps = 55;  // 0..1815ms @ 33ms
  ScenarioRecorder rec("tokens_intro", "值班簿 Token 砖堆 970ms 入场 + 音频波循环 + 眨眼", opts, totalSteps);
  rec.setBaselineFrame(canvas.getFramebuffer());

  bool waveActive = true;
  for (int s = 0; s < totalSteps; s++) {
    const uint32_t dt = (uint32_t)(s + 1) * 33u;
    const uint32_t at = 6500u + dt;
    pageTokensDrawStage(canvas, st, cfg, at);
    ui::Rect dmg[8];
    const int nd = pageTokensStageDamage(st, dmg, 8);
    std::vector<ui::Rect> rects;
    if (nd > 0) rects.assign(dmg, dmg + nd);
    else if (nd < 0) rects.push_back(pageTokensStageRect());

    const bool anim = pageTokensIsAnimating(st, cfg, at);
    if (!anim) waveActive = false;

    const bool key = (dt == 33 || dt == 165 || dt == 330 || dt == 528 ||
                      dt == 726 || dt == 990 || dt == 1254 || dt == 1650);
    const auto& fm = rec.record(s, dt, anim, canvas.getFramebuffer(), rects, key);
    if (fm.outsideDmgPx > 0) {
      rec.fail("pixel changed outside stage damage rect");
    }
  }
  pageTokensOnExit();
  if (!waveActive) rec.fail("expected continuous wave animation in default power profile");

  // 省电档（LONG_BATT）仍应在 970ms 入场后自停，并在眨眼窗口唤醒。
  cfg.powerProfile = PowerProfile::LONG_BATT;
  pageTokensOnEnter(6500);
  pageTokensDraw(canvas, st, 6500);
  bool settledMid = false;
  bool blinkSeen = false;
  for (int s = 0; s < totalSteps; s++) {
    const uint32_t dt = (uint32_t)(s + 1) * 33u;
    const uint32_t at = 6500u + dt;
    pageTokensDrawStage(canvas, st, cfg, at);
    const bool anim = pageTokensIsAnimating(st, cfg, at);
    if (dt >= 1150 && dt <= 1450 && !anim) settledMid = true;
    if (dt >= 1550 && dt <= 1850 && anim) blinkSeen = true;
  }
  pageTokensOnExit();
  if (!settledMid) rec.fail("LONG_BATT failed to auto-settle after 970ms intro");
  if (!blinkSeen) rec.fail("LONG_BATT expected idle blink window was not triggered");
  ScenarioResult res = rec.finish();
  res.settled = settledMid;
  if (res.ok && res.activeFrames < 15) {
    res.ok = false;
    res.failReason = "too few active intro frames";
  }
  return res;
}

ScenarioResult runTokensTapJump(const ProbeOpts& opts) {
  Arduino_Canvas canvas(UI_W, UI_H, nullptr);
  canvas.begin();
  UiNav nav;
  NovaState st;
  NovaSettings cfg;
  populateBaseClaudeState(st, cfg);

  nav.setPage(UiPage::TOKENS);
  pageTokensOnEnter(6500);
  pageTokensDraw(canvas, st, 6500);
  for (uint32_t at = 6533; at <= 7900; at += 33) {
    pageTokensDrawStage(canvas, st, cfg, at);
  }

  const int totalSteps = 22;  // 726ms @ 33ms
  ScenarioRecorder rec("tokens_tap_jump", "值班簿 Token 点选峰值列 → Clawd 跳跃 + HUD 同步", opts, totalSteps);
  rec.setBaselineFrame(canvas.getFramebuffer());

  pageTokensTap(140, 300, st, 7900);
  const ui::ThemeSpec& ts = ui::activeThemeSpec();

  for (int s = 0; s < totalSteps; s++) {
    const uint32_t dt = (uint32_t)(s + 1) * 33u;
    const uint32_t at = 7900u + dt;
    std::vector<ui::Rect> rects;
    // 与 src/main.cpp 一致：HUD 只在点按后的首帧（needTokensHud）重画并推屏一次。
    if (s == 0) {
      pageTokensDrawHud(canvas, st);
      rects.push_back(ts.tokensHudTopRect);
      rects.push_back(ts.tokensHudBotRect);
    }
    pageTokensDrawStage(canvas, st, cfg, at);
    ui::Rect dmg[8];
    const int nd = pageTokensStageDamage(st, dmg, 8);
    if (nd > 0) rects.insert(rects.end(), dmg, dmg + nd);
    else if (nd < 0) rects.push_back(pageTokensStageRect());

    const bool anim = pageTokensIsAnimating(st, cfg, at);
    const bool key = (s == 0 || s == 2 || s == 4 || s == 7 || s == 10 || s == 14 || s == totalSteps - 1);
    const auto& fm = rec.record(s, dt, anim, canvas.getFramebuffer(), rects, key);
    if (fm.outsideDmgPx > 0) {
      rec.fail("tap jump pixel changed outside damage/hud rects");
    }
  }
  pageTokensOnExit();
  ScenarioResult res = rec.finish();
  if (res.ok && res.activeFrames < 6) {
    res.ok = false;
    res.failReason = "too few active tap-jump frames";
  }
  return res;
}

ScenarioResult runQuotaSweep(const ProbeOpts& opts) {
  Arduino_Canvas canvas(UI_W, UI_H, nullptr);
  canvas.begin();
  UiNav nav;
  NovaState st;
  NovaSettings cfg;
  populateBaseClaudeState(st, cfg);

  nav.setPage(UiPage::QUOTA);
  st.tel.nowMs = 6500;
  pageQuotaDraw(canvas, st);
  pageQuotaTap(184, 200, st);
  pageQuotaDraw(canvas, st);

  const int totalSteps = 21;  // 0..693ms @ 33ms
  ScenarioRecorder rec("quota_sweep", "值班簿额度页点卡 650ms 扫光 + 落定清场", opts, totalSteps);
  rec.setBaselineFrame(canvas.getFramebuffer());

  bool settled = false;
  for (int s = 0; s < totalSteps; s++) {
    const uint32_t dt = (uint32_t)(s + 1) * 33u;
    st.tel.nowMs = 6500u + dt;
    const bool tickSettle = pageQuotaTick(st.tel.nowMs);
    pageQuotaDraw(canvas, st);
    ui::Rect dmg[6];
    const int nd = pageQuotaDamage(st, dmg, 6);
    std::vector<ui::Rect> rects;
    if (tickSettle) {
      rects.push_back({ 0, 0, UI_W, UI_H });
    } else if (nd > 0) {
      rects.assign(dmg, dmg + nd);
    }
    const bool anim = pageQuotaIsAnimating(st);
    if (dt >= 660 && !anim) settled = true;
    const bool key = (s == 0 || s == 3 || s == 6 || s == 9 || s == 13 || s == 17 || s == totalSteps - 1);
    const auto& fm = rec.record(s, dt, anim, canvas.getFramebuffer(), rects, key);
    if (fm.outsideDmgPx > 0) {
      rec.fail("quota sweep pixel leaked outside damage rects");
    }
  }
  pageQuotaOnExit();
  if (!settled) rec.fail("quota sweep did not settle after 650ms");
  ScenarioResult res = rec.finish();
  res.settled = settled;
  if (res.ok && res.activeFrames < 10) {
    res.ok = false;
    res.failReason = "too few active sweep frames";
  }
  return res;
}

ScenarioResult runHomeRunDust(const ProbeOpts& opts) {
  Arduino_Canvas canvas(UI_W, UI_H, nullptr);
  canvas.begin();
  UiNav nav;
  NovaState st;
  NovaSettings cfg;
  populateBaseClaudeState(st, cfg);
  st.live.run = 0;
  st.live.wait = 0;

  nav.setPage(UiPage::HOME);
  pageHomeOnEnter(0);
  nvaSetState(NvaAnimKey::IDLE, false, true);
  for (int i = 0; i < 4; i++) nvaTick(6500u + (uint32_t)i * 120u);
  nav.draw(canvas, st, cfg, 0, 6500);

  const int totalSteps = 36;  // ~1.2s @ 33ms
  ScenarioRecorder rec("home_run_dust", "值班簿主屏点空地跑动 + 落地尘土 + 舞台脏矩形", opts, totalSteps);
  rec.setBaselineFrame(canvas.getFramebuffer());

  pageHomeTap(300, 200, st);
  for (int s = 0; s < totalSteps; s++) {
    const uint32_t dt = (uint32_t)(s + 1) * 33u;
    st.tel.nowMs = 6500u + dt;
    pageHomeTick(st, cfg, (uint32_t)(s + 1), false);
    if (pageHomeIsWalking()) {
      nvaSetState(pageHomeIsRunning() ? NvaAnimKey::HAPPY_RUN : NvaAnimKey::CRAB_WALK, false);
    } else {
      nvaSetState(NvaAnimKey::IDLE, false);
    }
    nvaTick(st.tel.nowMs);
    int16_t dx = 0, dy = 0, dw = 0, dh = 0;
    pageHomeDrawStage(canvas, st, cfg, (uint32_t)(s + 1), &dx, &dy, &dw, &dh);
    std::vector<ui::Rect> rects;
    if (dw > 0 && dh > 0) rects.push_back({ dx, dy, dw, dh });

    const bool key = (s == 0 || s == 4 || s == 9 || s == 14 || s == 20 || s == 28 || s == totalSteps - 1);
    const auto& fm = rec.record(s, dt, pageHomeIsWalking(), canvas.getFramebuffer(), rects, key);
    if (fm.outsideDmgPx > 0) {
      rec.fail("home stage changed pixel outside returned dirty rect");
    }
    if (dw > 0 && (dy < 76 || dy + dh > 297)) {
      rec.fail("home stage dirty rect crossed horizon / top bar");
    }
  }
  pageHomeOnExit();
  ScenarioResult res = rec.finish();
  if (res.ok && res.activeFrames < 12) {
    res.ok = false;
    res.failReason = "too few active home-run frames";
  }
  return res;
}

ScenarioResult runApprovalBar(const ProbeOpts& opts) {
  Arduino_Canvas canvas(UI_W, UI_H, nullptr);
  canvas.begin();
  UiNav nav;
  NovaState st;
  NovaSettings cfg;
  populateBaseClaudeState(st, cfg);
  st.approval.active = true;
  st.approval.ttlMs = 15000;
  st.approval.arrivedMs = 6500;

  nav.setPage(UiPage::HOME);
  nav.draw(canvas, st, cfg, 0, 6500);

  const int totalSteps = 20;  // 0..14s 模拟倒计时压缩观察（步长 700ms，跨过急态 3s 门槛）
  ScenarioRecorder rec("approval_bar", "值班簿审批倒计时条 + 急态转红", opts, totalSteps);
  rec.setBaselineFrame(canvas.getFramebuffer());

  for (int s = 0; s < totalSteps; s++) {
    const uint32_t dt = (uint32_t)(s + 1) * 700u;
    const uint32_t at = 6500u + dt;
    pageApprovalDrawBar(canvas, st, at);
    const std::vector<ui::Rect> rects = { pageApprovalBarRect(st) };
    const bool key = (s == 0 || s == 4 || s == 8 || s == 12 || s == 16 || s == 18 || s == totalSteps - 1);
    const auto& fm = rec.record(s, dt, true, canvas.getFramebuffer(), rects, key);
    if (fm.outsideDmgPx > 0) {
      rec.fail("approval bar leaked outside pageApprovalBarRect");
    }
  }
  ScenarioResult res = rec.finish();
  if (res.ok && res.activeFrames < 10) {
    res.ok = false;
    res.failReason = "approval bar barely changed";
  }
  return res;
}

ScenarioResult runDetailPulse(const ProbeOpts& opts) {
  Arduino_Canvas canvas(UI_W, UI_H, nullptr);
  canvas.begin();
  UiNav nav;
  NovaState st;
  NovaSettings cfg;
  populateBaseClaudeState(st, cfg);
  st.tel.nowMs = 2u * 3600u * 1000u + 4u * 60u * 1000u;
  st.net.lastMqttRxMs = st.tel.nowMs - 12000u;
  st.live.rxMs = st.tel.nowMs - 61000u;
  st.quota.rxMs = st.tel.nowMs - 178000u;
  st.rank.rxMs = st.tel.nowMs - 185000u;
  st.net.mqttConnected = false;  // 同时覆盖日志呼吸与离线打盹 zzz

  nav.setPage(UiPage::DETAIL);
  pageDetailDraw(canvas, st, cfg);

  const uint32_t baseMs = st.tel.nowMs;
  const int totalSteps = 24;  // 2.4s @ 100ms (10fps)
  ScenarioRecorder rec("detail_pulse", "值班簿心跳页呼吸标记 + 离线打盹 zzz 漂浮", opts, totalSteps);
  rec.setBaselineFrame(canvas.getFramebuffer());

  for (int s = 0; s < totalSteps; s++) {
    const uint32_t dt = (uint32_t)(s + 1) * 100u;
    st.tel.nowMs = baseMs + dt;
    const bool anim = pageDetailIsAnimating(st);
    std::vector<ui::Rect> rects;
    if (anim) {
      pageDetailDraw(canvas, st, cfg);
      ui::Rect dmg[4];
      const int nd = pageDetailDamage(st, dmg, 4);
      if (nd > 0) rects.assign(dmg, dmg + nd);
    }
    const bool key = (s == 0 || s == 4 || s == 8 || s == 12 || s == 16 || s == 20 || s == totalSteps - 1);
    const auto& fm = rec.record(s, dt, anim, canvas.getFramebuffer(), rects, key);
    if (fm.outsideDmgPx > 0) {
      rec.fail("detail pulse pixel changed outside damage rects");
    }
  }
  ScenarioResult res = rec.finish();
  if (res.ok && res.activeFrames < 4) {
    res.ok = false;
    res.failReason = "too few active detail pulse frames";
  }
  return res;
}

struct ScenarioEntry {
  const char* name;
  const char* desc;
  ScenarioResult (*fn)(const ProbeOpts&);
};

ScenarioResult runSlideLeft(const ProbeOpts& o) {
  return runTransitionScenario("trans_slide_left", "HOME → QUOTA 180ms 横向滑屏",
                               TransKind::SLIDE_LEFT, kSlideTransMs,
                               UiPage::HOME, UiPage::QUOTA, false, o);
}
ScenarioResult runSheetUp(const ProbeOpts& o) {
  return runTransitionScenario("trans_sheet_up", "DETAIL → SETTINGS 220ms 浮层升起 + 上半压暗",
                               TransKind::SHEET_UP, 220,
                               UiPage::DETAIL, UiPage::SETTINGS, false, o);
}
ScenarioResult runPopIn(const ProbeOpts& o) {
  return runTransitionScenario("trans_pop_in", "HOME → APPROVAL 200ms 升起淡入",
                               TransKind::POP_IN, 200,
                               UiPage::HOME, UiPage::HOME, true, o);
}

const ScenarioEntry kScenarios[] = {
  { "trans_slide_left", "HOME → QUOTA 180ms 横向滑屏（真像素合成）", runSlideLeft },
  { "trans_sheet_up",   "DETAIL → SETTINGS 220ms 浮层升起 + 压暗",  runSheetUp },
  { "trans_pop_in",     "HOME → APPROVAL 200ms 升起 + 淡入",        runPopIn },
  { "tokens_intro",     "值班簿 Token 砖堆 970ms 入场 + 自停 + 眨眼", runTokensIntro },
  { "tokens_tap_jump",  "值班簿 Token 点选跳跃 + HUD 同步",         runTokensTapJump },
  { "quota_sweep",      "值班簿额度页 650ms 扫光 + 落定清场",       runQuotaSweep },
  { "home_run_dust",    "值班簿主屏空地跑动 + 落地尘土 + 脏矩形",    runHomeRunDust },
  { "approval_bar",     "值班簿审批倒计时条 + 急态红条",            runApprovalBar },
  { "detail_pulse",     "值班簿心跳页呼吸标记 + 离线 zzz 漂浮",      runDetailPulse },
};

bool wantScenario(const ProbeOpts& opts, const char* name) {
  if (opts.filter.empty()) return true;
  for (const auto& f : opts.filter) {
    if (f == name) return true;
  }
  return false;
}

}  // namespace

int main(int argc, char** argv) {
  ProbeOpts opts;
  for (int i = 1; i < argc; i++) {
    std::string arg = argv[i];
    if (arg == "--list") {
      opts.listOnly = true;
    } else if (arg == "--no-images") {
      opts.noImages = true;
    } else if (arg == "--all-frames") {
      opts.allFrames = true;
    } else if (arg == "--out" && i + 1 < argc) {
      opts.outDir = argv[++i];
    } else if (arg == "--scenario" && i + 1 < argc) {
      opts.filter.push_back(argv[++i]);
    } else if (arg == "-h" || arg == "--help") {
      std::printf("Usage: motion_probe [--out DIR] [--scenario NAME]... [--no-images] [--all-frames] [--list]\n");
      return 0;
    } else {
      std::fprintf(stderr, "Unknown argument: %s\n", arg.c_str());
      return 2;
    }
  }

  if (opts.listOnly) {
    for (const auto& s : kScenarios) {
      std::printf("%-18s %s\n", s.name, s.desc);
    }
    return 0;
  }

  // 值班簿角色优先用 Clawd 资产，缺时回落 Nova。
  if (nvaPetHasAssets("assets/pets/clawd")) {
    nvaInit("assets/pets/clawd");
  } else {
    nvaInit("assets/pets/nova");
  }

  fs::create_directories(opts.outDir);

  int ran = 0;
  int failed = 0;
  std::vector<ScenarioResult> all;
  for (const auto& s : kScenarios) {
    if (!wantScenario(opts, s.name)) continue;
    ran++;
    ScenarioResult res = s.fn(opts);
    std::printf("%-4s %-18s frames=%2zu active=%2d maxPush=%5.1fms leak=%zu%s%s\n",
                res.ok ? "PASS" : "FAIL",
                res.name.c_str(),
                res.frames.size(),
                res.activeFrames,
                res.maxPushMs,
                res.totalOutsidePx,
                res.ok ? "" : " :: ",
                res.ok ? "" : res.failReason.c_str());
    if (!res.ok) failed++;
    all.push_back(std::move(res));
  }

  if (ran == 0) {
    std::fprintf(stderr, "No matching scenarios.\n");
    return 2;
  }

  // 汇总 manifest 供 Python 报告脚本直接读取。
  FILE* mf = std::fopen((opts.outDir + "/summary.json").c_str(), "wb");
  if (mf) {
    std::fprintf(mf, "[\n");
    for (size_t i = 0; i < all.size(); i++) {
      const auto& r = all[i];
      std::fprintf(mf,
                   "  {\"name\":\"%s\",\"desc\":\"%s\",\"ok\":%s,\"frames\":%zu,"
                   "\"active_frames\":%d,\"max_push_ms\":%.2f,\"outside_px\":%zu,"
                   "\"settled\":%s,\"fail\":\"%s\"}%s\n",
                   r.name.c_str(), r.desc.c_str(), r.ok ? "true" : "false",
                   r.frames.size(), r.activeFrames, r.maxPushMs, r.totalOutsidePx,
                   r.settled ? "true" : "false", r.failReason.c_str(),
                   (i + 1 < all.size()) ? "," : "");
    }
    std::fprintf(mf, "]\n");
    std::fclose(mf);
  }

  std::printf("motion_probe: %d scenarios (%d checks), %d failed\n", ran, ran, failed);
  return failed == 0 ? 0 : 1;
}
