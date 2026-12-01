#include "ui/pages.h"
#include "ui/theme.h"
#include "ui/tide_palette.h"
#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

namespace {
constexpr ui::Rect BTN_SETTINGS{ 20, 358, 328, 48 };

void drawKvRow(NovaCanvas& c, int16_t x, int16_t y, int16_t w,
               const char* k, const char* v, uint16_t valCol, bool divider) {
  ui::drawText(c, ui::fontCjk14(), x + 16, y, k, ui::COL_DIM, ui::COL_CARD);
  char valBuf[64];
  ui::fitUtf8Line(c, ui::fontCjk14(), v, w - 114, valBuf, sizeof(valBuf));
  ui::drawTextRight(c, ui::fontCjk14(), x + w - 16, y, valBuf, valCol, ui::COL_CARD);
  if (divider) {
    c.drawFastHLine(x + 16, y + 10, w - 32, rgb565(20, 32, 52));
  }
}
// ── 潮汐（TIDE）设备心跳 ──────────────────────────────────────────────
// 契约 §4⑤：在线钴蓝 / 断线信号红；顶部双列巨数遥测头；中部 5 行纯白细线清单；
// 底部主按钮复用 BTN_SETTINGS 热区画成纯白实心 0px 锐角大钮。
constexpr int16_t TIDE_HEAD_TOP  = 42;
constexpr int16_t TIDE_HEAD_BOT  = 152;
constexpr int16_t TIDE_LIST_TOP  = 160;
constexpr int16_t TIDE_ROW_H     = 37;

// 一行「左标签 / 右值」，中间一条 1px 自适应柔和分割线（无卡片、绝不串蓝）。
void drawTideKvRow(NovaCanvas& c, int16_t baseY, const char* k, const char* v,
                   uint16_t valCol, uint16_t bg, bool divider, const AaFont* valFont = nullptr) {
  const uint16_t dim = ui::tide::dimOn(bg);
  const uint16_t ln  = ui::tide::lineOn(bg);
  ui::drawText(c, ui::fontCjk14(), UI_SAFE_L, baseY, k, dim, bg);
  const AaFont* f = valFont ? valFont : ui::fontCjk14();
  char valBuf[64];
  ui::fitUtf8Line(c, f, v, UI_SAFE_W - 96, valBuf, sizeof(valBuf));
  ui::drawTextRight(c, f, UI_SAFE_R, baseY, valBuf, valCol, bg);
  if (divider) c.fillRect(UI_SAFE_L, (int16_t)(baseY + 12), UI_SAFE_W, 1, ln);
}

void drawDetailTide(NovaCanvas& c, const NovaState& st, const NovaSettings& cfg) {
  const bool off = (!st.net.wifiConnected || !st.net.mqttConnected);
  const uint16_t bg  = off ? ui::tide::BG_CRIMSON : ui::tide::BG_COBALT;
  const uint16_t dim = ui::tide::dimOn(bg);
  const uint16_t ln  = ui::tide::lineOn(bg);
  c.fillScreen(bg);
  ui::tide::drawTopStrip(c, st, 4, bg);

  // ── 顶部双列巨数遥测头 ──
  ui::drawText(c, ui::fontAscii14(), UI_SAFE_L, 53,
               off ? "LINK LOST" : "BATTERY", dim, bg);
  if (off) {
    // 断线态不再把 "OFF" 塞给纯数字字库导致萎缩成小字，改为高对比纯白实心大章。
    const ui::Rect offBox{ UI_SAFE_L, 68, 126, 48 };
    c.fillRect(offBox.x, offBox.y, offBox.w, offBox.h, ui::tide::WHITE);
    ui::drawTextCenteredInRect(c, ui::fontNum24(), offBox, "OFF", bg, ui::tide::WHITE);
  } else {
    char big[16];
    snprintf(big, sizeof(big), "%u", (unsigned)st.tel.battPct);
    ui::drawText(c, ui::fontNum92(), UI_SAFE_L, 126, big, ui::tide::WHITE, bg);
    ui::TextMetrics bm = ui::measureText(c, ui::fontNum92(), big);
    ui::drawText(c, ui::fontNum24(), (int16_t)(UI_SAFE_L + bm.w + 3), 124, "%", dim, bg);
  }

  char subL[40];
  if (off) snprintf(subL, sizeof(subL), "电池 %u%% · %.2fV", (unsigned)st.tel.battPct, st.tel.battMv / 1000.0f);
  else     snprintf(subL, sizeof(subL), "%.2fV · %umA", st.tel.battMv / 1000.0f, (unsigned)st.tel.chgMa);
  ui::drawText(c, ui::fontCjk14(), UI_SAFE_L, 145, subL, dim, bg);

  // 中间 1px 自适应竖线隔开右列
  const int16_t splitX = (int16_t)(UI_SAFE_L + UI_SAFE_W / 2 + 12);
  c.fillRect(splitX, TIDE_HEAD_TOP + 2, 1, (int16_t)(TIDE_HEAD_BOT - TIDE_HEAD_TOP - 10), ln);

  const int16_t colR = (int16_t)(splitX + 14);
  ui::drawText(c, ui::fontAscii14(), colR, 53, "RENDER", dim, bg);
  char fpsBuf[16];
  snprintf(fpsBuf, sizeof(fpsBuf), "%.0f", st.tel.fps);
  ui::drawText(c, ui::fontNum46(), colR, 114, fpsBuf, ui::tide::WHITE, bg);
  {
    ui::TextMetrics fm = ui::measureText(c, ui::fontNum46(), fpsBuf);
    ui::drawText(c, ui::fontCjk14(), (int16_t)(colR + fm.w + 4), 114, "fps", dim, bg);
  }
  char subR[40];
  snprintf(subR, sizeof(subR), "%.1fms · %uMHz", st.tel.pushUs / 1000.0f, (unsigned)st.tel.cpuMhz);
  ui::drawText(c, ui::fontCjk14(), colR, 144, subR, dim, bg);

  c.fillRect(0, (int16_t)(TIDE_HEAD_BOT - 2), UI_W, 2, ui::tide::WHITE);

  // ── 中部 5 行清单 ──
  int16_t y = (int16_t)(TIDE_LIST_TOP + 16);

  char devBuf[48];
  snprintf(devBuf, sizeof(devBuf), "Nova-%s v%s", st.net.deviceId, st.net.fwVer);
  drawTideKvRow(c, y, "设备标识", devBuf, ui::tide::WHITE, bg, true);
  y = (int16_t)(y + TIDE_ROW_H);

  char wifiBuf[48];
  if (st.net.wifiConnected) snprintf(wifiBuf, sizeof(wifiBuf), "%s (%ddBm)", st.net.ip, (int)st.net.rssi);
  else if (st.net.wifiApMode) snprintf(wifiBuf, sizeof(wifiBuf), "AP 配网模式");
  else snprintf(wifiBuf, sizeof(wifiBuf), "未连接");
  drawTideKvRow(c, y, "WiFi 网络", wifiBuf, ui::tide::WHITE, bg, true);
  y = (int16_t)(y + TIDE_ROW_H);

  // MQTT 行：值右侧带纯白反色状态章
  {
    ui::drawText(c, ui::fontCjk14(), UI_SAFE_L, y, "MQTT 服务", dim, bg);
    const char* stamp = st.net.mqttConnected ? "在线" : "断开";
    const uint16_t stampCol = st.net.mqttConnected ? ui::tide::BG_COBALT : ui::tide::BG_CRIMSON;
    ui::TextMetrics sm = ui::measureText(c, ui::fontCjk14(), stamp);
    const int16_t sw = (int16_t)(sm.w + 16);
    const int16_t sx = (int16_t)(UI_SAFE_R - sw);
    c.fillRect(sx, (int16_t)(y - 17), sw, 24, ui::tide::WHITE);
    ui::drawTextCenteredInRect(c, ui::fontCjk14(), { sx, (int16_t)(y - 17), sw, 24 },
                               stamp, stampCol, ui::tide::WHITE);

    char mqttBuf[64];
    snprintf(mqttBuf, sizeof(mqttBuf), "%s:%u", cfg.brokerHost, (unsigned)cfg.brokerPort);
    char mqttFit[64];
    ui::fitUtf8Line(c, ui::fontCjk14(), mqttBuf, UI_SAFE_W - sw - 110, mqttFit, sizeof(mqttFit));
    ui::drawTextRight(c, ui::fontCjk14(), (int16_t)(sx - 10), y, mqttFit, ui::tide::WHITE, bg);
    c.fillRect(UI_SAFE_L, (int16_t)(y + 12), UI_SAFE_W, 1, ln);
  }
  y = (int16_t)(y + TIDE_ROW_H);

  drawTideKvRow(c, y, "当前模型", st.live.activeModel[0] ? st.live.activeModel : "待同步",
                ui::tide::WHITE, bg, true);
  y = (int16_t)(y + TIDE_ROW_H);

  drawTideKvRow(c, y, "主题策略", "潮汐亮屏 · AOD 回纯黑", ui::tide::WHITE, bg, false);

  // ── 底部主按钮：复用 BTN_SETTINGS 热区，纯白实心 0px 锐角大钮 ──
  c.fillRect(BTN_SETTINGS.x, BTN_SETTINGS.y, BTN_SETTINGS.w, BTN_SETTINGS.h, ui::tide::WHITE);
  ui::drawTextCenteredInRect(c, ui::fontCjk16(), BTN_SETTINGS,
                             off ? "打开设置 / 重新配网" : "系统与偏好设置", bg, ui::tide::WHITE);
  ui::drawTextCentered(c, ui::fontCjk14(), UI_W / 2, 428, "Key1 短按回首页 · 长按打开设置",
                       dim, bg);
}

// ── 值班簿（CLAUDE）设备心跳页：三栏遥测 + 时间轴事件日志 ────────────────
// 设计真值：design-preview/pages.html 的 drawDetail / dormantClawd。
// 事件日志不是编的：每一行都是「设备真实收到过什么」——把 host 推下来的
// lastMqttRx / stateRx / quotaRx / rankRx / recSaved 的到达时刻倒推成时间。
// 所以行数随数据浮动（空着的行不画），时间轴长度跟着行数走，和稿子的固定 7 行不同。
namespace cl = ui::claude;

struct DtEvent {
  uint32_t    ageMs;
  const char* msg;
  char        val[12];
  uint8_t     kind;   // 0 = ok（最新一行用 ink），1 = muted，2 = warn
  uint8_t     sym;    // 0 = 圆点，1 = 星
};

bool dtOnline(const NovaState& st) { return st.net.wifiConnected && st.net.mqttConnected; }

int dtEvents(const NovaState& st, DtEvent* out, int cap) {
  int n = 0;
#define DT_PUSH(age, label, v, k, s)                                     \
  do {                                                                   \
    if (n < cap) {                                                       \
      out[n].ageMs = (age);                                              \
      out[n].msg = (label);                                              \
      snprintf(out[n].val, sizeof(out[n].val), "%s", (v));           \
      out[n].kind = (uint8_t)(k);                                        \
      out[n].sym = (uint8_t)(s);                                         \
      n++;                                                               \
    }                                                                    \
  } while (0)

  if (st.net.lastMqttRxMs > 0 && st.tel.nowMs >= st.net.lastMqttRxMs) {
    const uint32_t age = st.tel.nowMs - st.net.lastMqttRxMs;
    char buf[12];
    snprintf(buf, sizeof(buf), "%us", (unsigned)(age / 1000u));
    DT_PUSH(age, "MQTT 心跳", buf, age > 45000u ? 2 : 0, 1);
  }
  if (st.live.rxMs > 0 && st.tel.nowMs >= st.live.rxMs) {
    char buf[12];
    snprintf(buf, sizeof(buf), "#%u", (unsigned)st.live.gen);
    DT_PUSH(st.tel.nowMs - st.live.rxMs, "状态推送", buf, 0, 0);
  }
  if (st.quota.rxMs > 0 && st.tel.nowMs >= st.quota.rxMs) {
    char buf[12];
    snprintf(buf, sizeof(buf), "#%u", (unsigned)st.quota.gen);
    DT_PUSH(st.tel.nowMs - st.quota.rxMs, "额度同步", buf, 0, 0);
  }
  if (st.rank.rxMs > 0 && st.tel.nowMs >= st.rank.rxMs) {
    char buf[12];
    snprintf(buf, sizeof(buf), "#%u", (unsigned)st.rank.gen);
    DT_PUSH(st.tel.nowMs - st.rank.rxMs, "榜单同步", buf, 0, 0);
  }
  if (st.rec.savedCount > 0) {
    char buf[12];
    snprintf(buf, sizeof(buf), "#%u", (unsigned)st.rec.savedCount);
    DT_PUSH(st.tel.nowMs > st.chat.lastSayRxMs ? st.tel.nowMs - st.chat.lastSayRxMs : 0u, "语音上传", buf, 0, 0);
  }
  if (st.live.turnError) DT_PUSH(0u, "本轮异常", "ERR", 2, 1);
  if (st.tel.aodActive) DT_PUSH(0u, "AOD 显示", "", 1, 0);
#undef DT_PUSH

  // 新的在上面（稿子同一顺序）。插入排序：条数少，别引 std::sort。
  for (int i = 1; i < n; i++) {
    const DtEvent e = out[i];
    int j = i - 1;
    while (j >= 0 && out[j].ageMs > e.ageMs) {
      out[j + 1] = out[j];
      j--;
    }
    out[j + 1] = e;
  }
  return n;
}

// 事件的钟点 = 现在 - 年龄。跨零点回绕；超过一天就没有意义了，给 "--"。
void dtEventClock(const NovaState& st, uint32_t ageMs, char* out, size_t cap) {
  const uint32_t ageMin = ageMs / 60000u;
  if (ageMin >= 1440u) {
    snprintf(out, cap, "--");
    return;
  }
  const int32_t nowMin = (int32_t)st.tel.hour * 60 + (int32_t)st.tel.minute;
  int32_t at = nowMin - (int32_t)ageMin;
  if (at < 0) at += 1440;
  snprintf(out, cap, "%02d:%02d", (int)(at / 60), (int)(at % 60));
}

void dtFmtBytes(uint32_t bytes, char* out, size_t cap) {
  if (bytes >= 1024u * 1024u) snprintf(out, cap, "%.1fM", (double)bytes / 1048576.0);
  else snprintf(out, cap, "%.1fK", (double)bytes / 1024.0);
}

void dtFmtUptime(uint32_t nowMs, char* out, size_t cap) {
  const uint32_t sec = nowMs / 1000u;
  const uint32_t h = sec / 3600u;
  const uint32_t m = (sec % 3600u) / 60u;
  if (h > 0) snprintf(out, cap, "%uh %02um", (unsigned)h, (unsigned)m);
  else snprintf(out, cap, "%um", (unsigned)m);
}

// 呼吸级别：8 档量化。稿子是连续正弦（周期 ≈4s），真机按 187ms 一档推 11×11 小块，
// 每秒约 5 档——肉眼看是呼吸，省掉 30fps 整页重画的电。
uint8_t dtLevel(uint32_t nowMs, bool online) {
  return online ? (uint8_t)((nowMs / 187u) % 8u) : (uint8_t)((nowMs / 225u) % 8u);
}

uint8_t s_dtLevel = 0xFF;     // 上一帧画过的档位
uint8_t s_dtDmgLevel = 0xFF;  // 增量表上次报过的档位
char    s_dtSig[cl::dtLogMax][24];  // 上次报过的事件行签名（时刻|右值）
uint8_t s_dtSigN = 0;
char    s_dtFootSig[24];            // 底部「开机 2h 04m」签名：跨分钟才变一次

void dtDrawDormantClawd(NovaCanvas& c, int16_t cx, int16_t footY, uint8_t level,
                        int16_t ox, int16_t oy) {
  const cl::Palette& T = cl::T();
  const int16_t w = 18, bh = 8;
  const int16_t x = (int16_t)(cx + ox);
  const int16_t y = (int16_t)(footY + oy);
  const uint16_t body = ui::blend565(T.bg, T.accent, 166);   // 稿子 0.65 alpha
  static const int8_t kFeet[4] = { -6, -2, 2, 5 };
  for (int i = 0; i < 4; i++) c.fillRect((int16_t)(x + kFeet[i]), y, 2, 2, body);
  c.fillRect((int16_t)(x - w / 2), (int16_t)(y - bh), w, bh, body);
  c.fillRect((int16_t)(x - 6), (int16_t)(y - bh + 3), 3, 1, T.bg);
  c.fillRect((int16_t)(x + 2), (int16_t)(y - bh + 3), 3, 1, T.bg);

  const float ph = (float)level * 0.78539816f;   // 2π/8
  const int16_t bob1 = (int16_t)lroundf(sinf(ph) * 1.5f);
  const int16_t bob2 = (int16_t)lroundf(sinf(ph + 1.2f) * 1.5f);
  ui::drawText(c, ui::fontAscii14(), (int16_t)(x + 13), (int16_t)(y - bh - 2 + bob1), "z",
               T.muted, T.bg);
  ui::drawText(c, ui::fontAscii14(), (int16_t)(x + 21), (int16_t)(y - bh - 12 + bob2), "z",
               T.ghostInk, T.bg);
}

void drawDetailClaude(NovaCanvas& c, const NovaState& st) {
  const cl::Palette& T = cl::T();
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  const bool on = dtOnline(st);
  const uint8_t level = dtLevel(st.tel.nowMs, on);
  s_dtLevel = level;

  c.fillRect(0, 0, UI_W, UI_H, T.bg);
  cl::topBar(c, st);

  char noteBuf[12];
  if (on) snprintf(noteBuf, sizeof(noteBuf), "%.0f fps", (double)st.tel.fps);
  else snprintf(noteBuf, sizeof(noteBuf), "离线");
  cl::eyebrow(c, "BEAT", "设备心跳", noteBuf, on ? T.accent : T.warn, !on, ui::fontCjk14(), ox,
              oy, on ? T.muted : T.warn);

  const int16_t x0 = (int16_t)(cl::X0 + ox);
  const int16_t x1 = (int16_t)(cl::X1 + ox);
  cl::hline(c, x0, (int16_t)(cl::dtRuleTop + oy), (int16_t)(cl::X1 - cl::X0), T.line);

  const uint16_t valCol = on ? T.ink : T.ghostInk;

  // ── 三栏遥测（左对齐 / 中栏 / 右对齐）──
  ui::drawText(c, ui::fontAscii14(), x0, (int16_t)(cl::dtLabelBase + oy), "FPS", T.muted, T.bg);
  char fpsBuf[12];
  snprintf(fpsBuf, sizeof(fpsBuf), "%02u", (unsigned)(st.tel.fps + 0.5f));
  ui::drawText(c, ui::fontNum24(), (int16_t)(x0 - 1), (int16_t)(cl::dtValBase + oy), fpsBuf,
               valCol, T.bg);

  const int16_t midX = (int16_t)(cl::dtMidX + ox);
  ui::drawText(c, ui::fontAscii14(), midX, (int16_t)(cl::dtLabelBase + oy), "PUSH", T.muted,
               T.bg);
  char pushBuf[12];
  snprintf(pushBuf, sizeof(pushBuf), "%.1f", (double)st.tel.pushUs / 1000.0);
  ui::drawText(c, ui::fontNum24(), (int16_t)(midX - 1), (int16_t)(cl::dtValBase + oy), pushBuf,
               valCol, T.bg);
  ui::drawText(c, ui::fontCjk14(),
               (int16_t)(midX - 1 + (int16_t)ui::textAdvance(c, ui::fontNum24(), pushBuf) + 3),
               (int16_t)(cl::dtValBase - 2 + oy), "ms", T.muted, T.bg);

  cl::textRight(c, ui::fontAscii14(), x1, (int16_t)(cl::dtLabelBase + oy), "CPU", T.muted, T.bg);
  const int16_t mhzW = (int16_t)ui::textAdvance(c, ui::fontAscii14(), "MHz");
  cl::textRight(c, ui::fontAscii14(), x1, (int16_t)(cl::dtValBase - 2 + oy), "MHz", T.muted, T.bg);
  char cpuBuf[12];
  snprintf(cpuBuf, sizeof(cpuBuf), "%u", (unsigned)st.tel.cpuMhz);
  cl::textRight(c, ui::fontNum24(), (int16_t)(x1 - mhzW - 3), (int16_t)(cl::dtValBase + oy),
                cpuBuf, valCol, T.bg);

  cl::hline(c, x0, (int16_t)(cl::dtRuleA + oy), (int16_t)(cl::X1 - cl::X0), T.line);

  // ── 时间轴事件日志 ──
  DtEvent ev[8];
  const int n = dtEvents(st, ev, 8);
  const int shown = (n > cl::dtLogMax) ? cl::dtLogMax : n;
  const int16_t logStart = (int16_t)(cl::dtLogTop + oy);
  if (shown > 0) {
    const int16_t logEnd =
        (int16_t)(logStart + (int16_t)(shown - 1) * cl::dtLogStep);
    cl::vline(c, (int16_t)(cl::dtLogGuideX + ox), (int16_t)(logStart - 4),
              (int16_t)(logEnd - logStart + 4),
              on ? T.line : ui::blend565(T.bg, T.line, 115));
  }
  for (int i = 0; i < shown; i++) {
    const DtEvent& e = ev[i];
    const int16_t y = (int16_t)(logStart + (int16_t)i * cl::dtLogStep);
    const bool latest = (i == 0 && on);
    char clock[8];
    dtEventClock(st, e.ageMs, clock, sizeof(clock));
    ui::drawText(c, ui::fontAscii14(), x0, y, clock, on ? T.muted : T.ghostInk, T.bg);

    // 时间轴上的标记：稿子先铺一块 bg 把引导线擦断，再画星/点。
    c.fillRect((int16_t)(x0 + 43), (int16_t)(y - 9), 11, 11, T.bg);
    const uint16_t markBase = (e.kind == 2) ? T.warn : (e.sym ? T.accent : T.ghostInk);
    uint16_t markCol = markBase;
    if (!on) {
      markCol = ui::blend565(T.bg, markBase, 107);            // 稿子 offline 0.42
    } else if (latest) {
      const float a = 0.62f + 0.38f * sinf((float)level * 0.78539816f);
      markCol = ui::blend565(T.bg, markBase, (uint8_t)lroundf(a * 255.0f));
    }
    if (e.sym) cl::star(c, (int16_t)(cl::dtLogGuideX + ox), (int16_t)(y - 4), 4, markCol);
    else cl::dot(c, (int16_t)(cl::dtLogGuideX + ox), (int16_t)(y - 3), 2, markCol);

    uint16_t msgCol = (e.kind == 2) ? T.warn : ((e.kind == 1) ? T.muted : (i == 0 ? T.ink : T.dim));
    if (!on) msgCol = ui::blend565(T.bg, msgCol, 107);
    char msgBuf[28];
    ui::fitUtf8Line(c, ui::fontCjk14(), e.msg, (int16_t)(x1 - (cl::dtLogMsgX + cl::X0) - 44),
                    msgBuf, sizeof(msgBuf));
    ui::drawText(c, ui::fontCjk14(), (int16_t)(cl::dtLogMsgX + ox), y, msgBuf, msgCol, T.bg);
    if (e.val[0]) {
      cl::textRight(c, ui::fontAscii14(), x1, y, e.val, on ? T.muted : T.ghostInk, T.bg);
    }
  }

  // 设置入口放在日志区左下空白（dtRuleB 上方左侧），避开断线时右侧打盹的 Clawd（dtClawdCX=310）。
  const ui::Rect setBtn{ x0, (int16_t)(cl::dtRuleB - 38 + oy), 108, 30 };
  cl::ghostBox(c, setBtn.x, setBtn.y, setBtn.w, setBtn.h, T.line2);
  ui::drawTextCenteredInRect(c, ui::fontCjk14(), setBtn, "系统设置", T.accentInk, T.bg);

  // 断线时 Clawd 趴在日志底线（368）上方右半侧打盹，绝不撞下面两行。
  cl::hline(c, x0, (int16_t)(cl::dtRuleB + oy), (int16_t)(cl::X1 - cl::X0), T.line);
  if (!on) dtDrawDormantClawd(c, cl::dtClawdCX, cl::dtClawdY, level, ox, oy);

  char ipBuf[32];
  if (on) snprintf(ipBuf, sizeof(ipBuf), "%s", st.net.ip[0] ? st.net.ip : "--");
  else snprintf(ipBuf, sizeof(ipBuf), "未连接 · 重试中");
  ui::drawText(c, ui::fontCjk14(), x0, (int16_t)(cl::dtNetBase + oy), ipBuf,
               on ? T.dim : T.warn, T.bg);
  char rssiBuf[12];
  if (on) snprintf(rssiBuf, sizeof(rssiBuf), "%ddBm", (int)st.net.rssi);
  else snprintf(rssiBuf, sizeof(rssiBuf), "--");
  cl::textRight(c, ui::fontAscii14(), x1, (int16_t)(cl::dtNetBase + oy), rssiBuf,
                on ? T.muted : T.warn, T.bg);

  char memBuf[40];
  char heapBuf[12], psramBuf[12];
  dtFmtBytes(st.tel.freeHeap, heapBuf, sizeof(heapBuf));
  dtFmtBytes(st.tel.freePsram, psramBuf, sizeof(psramBuf));
  snprintf(memBuf, sizeof(memBuf), "堆 %s · PSRAM %s", heapBuf, psramBuf);
  ui::drawText(c, ui::fontCjk14(), x0, (int16_t)(cl::dtMemBase + oy), memBuf, T.muted, T.bg);
  char upBuf[24];
  char upText[32];
  dtFmtUptime(st.tel.nowMs, upBuf, sizeof(upBuf));
  snprintf(upText, sizeof(upText), "开机 %s", upBuf);
  cl::textRight(c, ui::fontCjk14(), x1, (int16_t)(cl::dtMemBase + oy), upText, T.muted, T.bg);

  cl::footer(c, 4, 6, cl::sigForPet(settingsGet().petKind), ox, oy);
}

}  // namespace

// 事件行签名：「时刻|右值」。呼吸标记之外，只有这一列会逐秒变。
void dtSigNow(const NovaState& st, char sig[][24], uint8_t* outN) {
  DtEvent ev[8];
  const int cnt = dtEvents(st, ev, 8);
  const int shown = (cnt > cl::dtLogMax) ? cl::dtLogMax : cnt;
  for (int i = 0; i < shown; i++) {
    char clock[8];
    dtEventClock(st, ev[i].ageMs, clock, sizeof(clock));
    snprintf(sig[i], sizeof(sig[i]), "%s|%s", clock, ev[i].val);
  }
  *outN = (uint8_t)shown;
}

// 增量刷新：稿子只有「最新一行的时间轴标记在呼吸」和「离线时两只 z 在飘」会动。
// 呼吸量化成 8 档，档位没变就返回 0（主循环不推屏）；变了只推那一小块。
bool pageDetailIsAnimating(const NovaState& st) {
  if (!ui::isClaudeTheme()) return false;
  if (s_dtSigN == 0xFF) {
    // 整帧刚画完：把当前文本签名记下来，当作增量比对的基线，别把首帧全报成脏。
    char sig[cl::dtLogMax][24];
    dtSigNow(st, sig, &s_dtSigN);
    for (int i = 0; i < (int)s_dtSigN; i++) {
      snprintf(s_dtSig[i], sizeof(s_dtSig[i]), "%s", sig[i]);
    }
    char upBuf[24], upText[32];
    dtFmtUptime(st.tel.nowMs, upBuf, sizeof(upBuf));
    snprintf(upText, sizeof(upText), "开机 %s", upBuf);
    snprintf(s_dtFootSig, sizeof(s_dtFootSig), "%s", upText);
  }
  return dtLevel(st.tel.nowMs, dtOnline(st)) != s_dtLevel;
}

int pageDetailDamage(const NovaState& st, ui::Rect* out, int maxRects) {
  if (!ui::isClaudeTheme() || !out || maxRects <= 0) return 0;
  const bool on = dtOnline(st);
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  int n = 0;

  // ① 事件行的「时刻 + 右值」每秒都在变（12s → 13s，跨分钟还会换时刻）。
  //    变了的行整行重画一条，别让旧数字留在屏上。
  char sig[cl::dtLogMax][24];
  uint8_t shownN = 0;
  dtSigNow(st, sig, &shownN);
  const int shown = (int)shownN;
  int lo = 99, hi = -1, changed = 0;
  for (int i = 0; i < shown; i++) {
    if (i < (int)s_dtSigN && strcmp(sig[i], s_dtSig[i]) == 0) continue;
    changed++;
    if (i < lo) lo = i;
    if (i > hi) hi = i;
  }
  // 行数变了（数据刚推下来）或同帧有好几行一起翻秒：合成一整条，别推四五块小条。
  if (shown != (int)s_dtSigN || changed > 2) {
    const int from = (lo < hi) ? lo : 0;
    const int to = (hi >= 0) ? hi : (cl::dtLogMax - 1);
    out[n++] = ui::Rect{ 0, (int16_t)(cl::dtLogTop + from * cl::dtLogStep - 14 + oy), UI_W,
                         (int16_t)((to - from) * cl::dtLogStep + 24) };
  } else {
    for (int i = lo; i <= hi && n < maxRects && hi >= 0; i++) {
      if (i < (int)s_dtSigN && strcmp(sig[i], s_dtSig[i]) == 0) continue;
      out[n++] = ui::Rect{ 0, (int16_t)(cl::dtLogTop + i * cl::dtLogStep - 14 + oy), UI_W, 24 };
    }
  }
  for (int i = 0; i < shown; i++) snprintf(s_dtSig[i], sizeof(s_dtSig[i]), "%s", sig[i]);
  s_dtSigN = shownN;

  // ② 底部「开机 h mm」跨分钟会变（一分钟一次），别让旧时长留在屏上。
  {
    char upBuf[24], upText[32];
    dtFmtUptime(st.tel.nowMs, upBuf, sizeof(upBuf));
    snprintf(upText, sizeof(upText), "开机 %s", upBuf);
    if (strcmp(upText, s_dtFootSig) != 0 && n < maxRects) {
      snprintf(s_dtFootSig, sizeof(s_dtFootSig), "%s", upText);
      out[n++] = ui::Rect{ 0, (int16_t)(cl::dtMemBase - 14 + oy), UI_W, 20 };
    }
  }

  // ③ 呼吸标记：这次跨了档才推。
  const uint8_t level = dtLevel(st.tel.nowMs, on);
  if (level != s_dtDmgLevel && n < maxRects) {
    s_dtDmgLevel = level;
    if (on) {
      out[n++] = ui::Rect{ (int16_t)(cl::dtLogGuideX - 5 + ox),
                           (int16_t)(cl::dtLogTop - 9 + oy), 12, 12 };
    } else {
      // 离线：Clawd 本体不动，只有两只 z 上下飘（稿子 ±1.5px，取整后 ±2）。
      // 两只 z 的墨迹范围：x = CX+9..CX+31，y = 基线 356+bob 与 346+bob 的字高 12。
      out[n++] = ui::Rect{ (int16_t)(cl::dtClawdCX + 8 + ox),
                           (int16_t)(cl::dtClawdY - 36 + oy), 26, 30 };
    }
  }
  return n;
}

void pageDetailDraw(NovaCanvas& c, const NovaState& st, const NovaSettings& cfg) {
  // 值班簿：三栏遥测 + 时间轴事件日志（P4）。
  if (ui::isClaudeTheme()) {
    drawDetailClaude(c, st);
    return;
  }
  if (ui::isTideTheme()) {
    drawDetailTide(c, st, cfg);
    return;
  }
  c.fillScreen(ui::COL_BG);
  ui::drawTopBar(c, st, 4);

  // Card 1: Hardware & Network
  ui::drawCard(c, 20, 66, 328, 136, ui::COL_CARD, ui::COL_BORDER, 18);
  ui::drawText(c, ui::fontCjk16(), 36, 93, "设备与连接", ui::COL_ACCENT, ui::COL_CARD);

  char devBuf[48];
  snprintf(devBuf, sizeof(devBuf), "Nova-%s v%s", st.net.deviceId, st.net.fwVer);
  drawKvRow(c, 20, 123, 328, "设备标识", devBuf, ui::COL_TEXT, true);

  char wifiBuf[48];
  if (st.net.wifiConnected) snprintf(wifiBuf, sizeof(wifiBuf), "%s (%ddBm)", st.net.ip, (int)st.net.rssi);
  else if (st.net.wifiApMode) snprintf(wifiBuf, sizeof(wifiBuf), "AP 配网模式");
  else snprintf(wifiBuf, sizeof(wifiBuf), "未连接");
  drawKvRow(c, 20, 155, 328, "WiFi 网络", wifiBuf, st.net.wifiConnected ? ui::COL_MINT : ui::COL_AMBER, true);

  char mqttBuf[64];
  snprintf(mqttBuf, sizeof(mqttBuf), "%s:%u %s",
           cfg.brokerHost, (unsigned)cfg.brokerPort, st.net.mqttConnected ? "在线" : "断开");
  drawKvRow(c, 20, 187, 328, "MQTT 服务", mqttBuf, st.net.mqttConnected ? ui::COL_MINT : ui::COL_RED, false);

  // Card 2: Runtime & Telemetry
  ui::drawCard(c, 20, 212, 328, 136, ui::COL_CARD, ui::COL_BORDER, 18);
  ui::drawText(c, ui::fontCjk16(), 36, 239, "运行与遥测", ui::COL_MINT, ui::COL_CARD);

  drawKvRow(c, 20, 269, 328, "当前模型", st.live.activeModel[0] ? st.live.activeModel : "待同步", ui::COL_TEXT, true);

  char pwrBuf[64];
  const BattStage bs = (BattStage)st.tel.battStage;
  const char* pwrLabel = "电池";
  char chgLabel[24];
  switch (bs) {
    case BattStage::PRE:      pwrLabel = "预充中"; break;
    case BattStage::CC:       snprintf(chgLabel, sizeof(chgLabel), "充电%umA", (unsigned)st.tel.chgMa); pwrLabel = chgLabel; break;
    case BattStage::CV:       pwrLabel = "恒压充电"; break;
    case BattStage::DONE:     pwrLabel = "已充满"; break;
    case BattStage::LIMITED: {
      const bool capPause = !st.tel.chargeTempCapped &&
                            (cfg.chargeLimitPct < 100) &&
                            (st.tel.battPct + 1 >= cfg.chargeLimitPct);
      pwrLabel = capPause ? "保养停充" : "高温停充";
      break;
    }
    case BattStage::USB_IDLE: pwrLabel = "USB供电"; break;
    case BattStage::DISCHARGE:pwrLabel = "电池"; break;
    default:                  pwrLabel = "未接电池"; break;
  }
  snprintf(pwrBuf, sizeof(pwrBuf), "%u%% · %.2fV · %s",
           (unsigned)st.tel.battPct, st.tel.battMv / 1000.0f, pwrLabel);
  drawKvRow(c, 20, 301, 328, "电源状态", pwrBuf, ui::COL_TEXT, true);

  // 静帧不报 0fps：活跃时报实测帧率 + 单帧 push 耗时，静帧时报静了多久。
  char perfBuf[64];
  const uint32_t idleMs = (st.tel.nowMs > st.tel.lastDrawMs) ? (st.tel.nowMs - st.tel.lastDrawMs) : 0;
  if (st.tel.aodActive) {
    snprintf(perfBuf, sizeof(perfBuf), "AOD · 亮%u%% · %uMHz",
             (unsigned)st.tel.effBright, (unsigned)st.tel.cpuMhz);
  } else if (st.tel.fps > 0.5f) {
    snprintf(perfBuf, sizeof(perfBuf), "%.0ffps · %.1fms · %uMHz",
             st.tel.fps, st.tel.pushUs / 1000.0f, (unsigned)st.tel.cpuMhz);
  } else if (idleMs >= 3000u) {
    snprintf(perfBuf, sizeof(perfBuf), "静帧 %lus · 亮%u%%",
             (unsigned long)(idleMs / 1000u), (unsigned)st.tel.effBright);
  } else {
    snprintf(perfBuf, sizeof(perfBuf), "就绪 · 亮%u%% · %uMHz",
             (unsigned)st.tel.effBright, (unsigned)st.tel.cpuMhz);
  }
  drawKvRow(c, 20, 333, 328, "系统性能", perfBuf, ui::COL_DIM, false);

  ui::drawButton(c, BTN_SETTINGS, "系统与偏好设置", false, ui::COL_ACCENT);
  ui::drawTextCentered(c, ui::fontCjk14(), UI_W / 2, 428, "Key1 短按回首页 · 长按打开设置", ui::COL_MUTED, ui::COL_BG);
}

UiAction pageDetailTap(int16_t x, int16_t y) {
  if (ui::isClaudeTheme()) {
    const ui::Rect r{ (int16_t)(cl::X0 - 4), (int16_t)(cl::dtRuleB - 42), 116, 38 };
    if (r.contains(x, y)) return UiAction{ UiAction::GO_PAGE, (int)UiPage::SETTINGS };
    return UiAction{};
  }
  if (BTN_SETTINGS.contains(x, y)) return UiAction{ UiAction::GO_PAGE, (int)UiPage::SETTINGS };
  return UiAction{};
}

bool pageDetailHitRect(int16_t x, int16_t y, const NovaState& st, const NovaSettings&, ui::Rect* out) {
  if (!out) return false;
  if (ui::isClaudeTheme()) {
    const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
    const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
    const ui::Rect r{ (int16_t)(cl::X0 + ox), (int16_t)(cl::dtRuleB - 38 + oy), 108, 30 };
    if (r.contains(x, y)) {
      *out = r;
      return true;
    }
    return false;
  }
  if (BTN_SETTINGS.contains(x, y)) {
    *out = BTN_SETTINGS;
    return true;
  }
  return false;
}
