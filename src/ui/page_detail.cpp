#include "ui/pages.h"
#include "ui/theme.h"
#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

namespace {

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

bool dtOnline(const NovaState& st) { return st.wifiConnected && st.mqttConnected; }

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

  if (st.lastMqttRxMs > 0 && st.nowMs >= st.lastMqttRxMs) {
    const uint32_t age = st.nowMs - st.lastMqttRxMs;
    char buf[12];
    snprintf(buf, sizeof(buf), "%us", (unsigned)(age / 1000u));
    DT_PUSH(age, "MQTT 心跳", buf, age > 45000u ? 2 : 0, 1);
  }
  if (st.stateRxMs > 0 && st.nowMs >= st.stateRxMs) {
    char buf[12];
    snprintf(buf, sizeof(buf), "#%u", (unsigned)st.stateGen);
    DT_PUSH(st.nowMs - st.stateRxMs, "状态推送", buf, 0, 0);
  }
  if (st.quotaRxMs > 0 && st.nowMs >= st.quotaRxMs) {
    char buf[12];
    snprintf(buf, sizeof(buf), "#%u", (unsigned)st.quotaGen);
    DT_PUSH(st.nowMs - st.quotaRxMs, "额度同步", buf, 0, 0);
  }
  if (st.rankRxMs > 0 && st.nowMs >= st.rankRxMs) {
    char buf[12];
    snprintf(buf, sizeof(buf), "#%u", (unsigned)st.rankGen);
    DT_PUSH(st.nowMs - st.rankRxMs, "榜单同步", buf, 0, 0);
  }
  if (st.recSavedCount > 0) {
    char buf[12];
    snprintf(buf, sizeof(buf), "#%u", (unsigned)st.recSavedCount);
    DT_PUSH(st.nowMs > st.lastSayRxMs ? st.nowMs - st.lastSayRxMs : 0u, "语音上传", buf, 0, 0);
  }
  if (st.turnError) DT_PUSH(0u, "本轮异常", "ERR", 2, 1);
  if (st.aodActive) DT_PUSH(0u, "AOD 显示", "", 1, 0);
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
  const int32_t nowMin = (int32_t)st.hour * 60 + (int32_t)st.minute;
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
  const int16_t ox = ui::burnOffsetX(st.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.burnInStep);
  const bool on = dtOnline(st);
  const uint8_t level = dtLevel(st.nowMs, on);
  s_dtLevel = level;

  c.fillRect(0, 0, UI_W, UI_H, T.bg);
  cl::topBar(c, st);

  char noteBuf[12];
  if (on) snprintf(noteBuf, sizeof(noteBuf), "%.0f fps", (double)st.fps);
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
  snprintf(fpsBuf, sizeof(fpsBuf), "%02u", (unsigned)(st.fps + 0.5f));
  ui::drawText(c, ui::fontNum24(), (int16_t)(x0 - 1), (int16_t)(cl::dtValBase + oy), fpsBuf,
               valCol, T.bg);

  const int16_t midX = (int16_t)(cl::dtMidX + ox);
  ui::drawText(c, ui::fontAscii14(), midX, (int16_t)(cl::dtLabelBase + oy), "PUSH", T.muted,
               T.bg);
  char pushBuf[12];
  snprintf(pushBuf, sizeof(pushBuf), "%.1f", (double)st.pushUs / 1000.0);
  ui::drawText(c, ui::fontNum24(), (int16_t)(midX - 1), (int16_t)(cl::dtValBase + oy), pushBuf,
               valCol, T.bg);
  ui::drawText(c, ui::fontCjk14(),
               (int16_t)(midX - 1 + (int16_t)ui::textAdvance(c, ui::fontNum24(), pushBuf) + 3),
               (int16_t)(cl::dtValBase - 2 + oy), "ms", T.muted, T.bg);

  cl::textRight(c, ui::fontAscii14(), x1, (int16_t)(cl::dtLabelBase + oy), "CPU", T.muted, T.bg);
  const int16_t mhzW = (int16_t)ui::textAdvance(c, ui::fontAscii14(), "MHz");
  cl::textRight(c, ui::fontAscii14(), x1, (int16_t)(cl::dtValBase - 2 + oy), "MHz", T.muted, T.bg);
  char cpuBuf[12];
  snprintf(cpuBuf, sizeof(cpuBuf), "%u", (unsigned)st.cpuMhz);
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

  // 断线时 Clawd 趴在日志底线（368）上方右半侧打盹，绝不撞下面两行。
  cl::hline(c, x0, (int16_t)(cl::dtRuleB + oy), (int16_t)(cl::X1 - cl::X0), T.line);
  if (!on) dtDrawDormantClawd(c, cl::dtClawdCX, cl::dtClawdY, level, ox, oy);

  char ipBuf[32];
  if (on) snprintf(ipBuf, sizeof(ipBuf), "%s", st.ip[0] ? st.ip : "--");
  else snprintf(ipBuf, sizeof(ipBuf), "未连接 · 重试中");
  ui::drawText(c, ui::fontCjk14(), x0, (int16_t)(cl::dtNetBase + oy), ipBuf,
               on ? T.dim : T.warn, T.bg);
  char rssiBuf[12];
  if (on) snprintf(rssiBuf, sizeof(rssiBuf), "%ddBm", (int)st.rssi);
  else snprintf(rssiBuf, sizeof(rssiBuf), "--");
  cl::textRight(c, ui::fontAscii14(), x1, (int16_t)(cl::dtNetBase + oy), rssiBuf,
                on ? T.muted : T.warn, T.bg);

  char memBuf[40];
  char heapBuf[12], psramBuf[12];
  dtFmtBytes(st.freeHeap, heapBuf, sizeof(heapBuf));
  dtFmtBytes(st.freePsram, psramBuf, sizeof(psramBuf));
  snprintf(memBuf, sizeof(memBuf), "堆 %s · PSRAM %s", heapBuf, psramBuf);
  ui::drawText(c, ui::fontCjk14(), x0, (int16_t)(cl::dtMemBase + oy), memBuf, T.muted, T.bg);
  char upBuf[24];
  char upText[32];
  dtFmtUptime(st.nowMs, upBuf, sizeof(upBuf));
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
  if (s_dtSigN == 0xFF) {
    // 整帧刚画完：把当前文本签名记下来，当作增量比对的基线，别把首帧全报成脏。
    char sig[cl::dtLogMax][24];
    dtSigNow(st, sig, &s_dtSigN);
    for (int i = 0; i < (int)s_dtSigN; i++) {
      snprintf(s_dtSig[i], sizeof(s_dtSig[i]), "%s", sig[i]);
    }
    char upBuf[24], upText[32];
    dtFmtUptime(st.nowMs, upBuf, sizeof(upBuf));
    snprintf(upText, sizeof(upText), "开机 %s", upBuf);
    snprintf(s_dtFootSig, sizeof(s_dtFootSig), "%s", upText);
  }
  return dtLevel(st.nowMs, dtOnline(st)) != s_dtLevel;
}

int pageDetailDamage(const NovaState& st, ui::Rect* out, int maxRects) {
  if (!out || maxRects <= 0) return 0;
  const bool on = dtOnline(st);
  const int16_t ox = ui::burnOffsetX(st.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.burnInStep);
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
    dtFmtUptime(st.nowMs, upBuf, sizeof(upBuf));
    snprintf(upText, sizeof(upText), "开机 %s", upBuf);
    if (strcmp(upText, s_dtFootSig) != 0 && n < maxRects) {
      snprintf(s_dtFootSig, sizeof(s_dtFootSig), "%s", upText);
      out[n++] = ui::Rect{ 0, (int16_t)(cl::dtMemBase - 14 + oy), UI_W, 20 };
    }
  }

  // ③ 呼吸标记：这次跨了档才推。
  const uint8_t level = dtLevel(st.nowMs, on);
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

void pageDetailDraw(NovaCanvas& c, const NovaState& st, const NovaSettings&) {
  drawDetailClaude(c, st);
}

UiAction pageDetailTap(int16_t, int16_t) {
  // 心跳页按稿子没有设置按钮：设置入口是长按 Key1（全页通用）。
  return UiAction{};
}

bool pageDetailHitRect(int16_t, int16_t, const NovaState&, const NovaSettings&, ui::Rect*) {
  return false;
}
