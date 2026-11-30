#include "ui/pages.h"
#include "ui/theme.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
namespace {

bool     s_syncPending = false;
uint32_t s_syncStartMs = 0;
uint32_t s_syncGen = 0;
// 值班簿的扫光窗口：点卡后 650ms 内 22 格逐格扫一遍（稿子 brickBar 的 sweep）。
uint32_t s_sweepStartMs = 0;
float    s_dmgSweep = -10.0f;

// 宿主的 why 是机器可读原因码（host-plugin/lib/fetchers.js），不能原样上屏。
// 值班簿的卡只留一句人话（capsule 那套是旧主题的），所以这里直接给文案。
const char* whyDetail(const char* why) {
  if (!why || !why[0]) return "等待凭据";
  if (strcmp(why, "no-session") == 0) return "登录后自动同步";
  if (strcmp(why, "no-key") == 0) return "填入密钥后同步";
  if (strcmp(why, "reauth") == 0) return "重新登录后同步";
  if (strcmp(why, "fetch-err") == 0) return "同步失败 · 点卡重试";
  return "暂不可用";
}

// ── 值班簿（CLAUDE）额度页：账目 + 22 格等宽砖槽 ────────────────────────
// 设计真值：design-preview/pages.html 的 drawQuota / brickBar
// （cells 22 / cw 13 / gap 2，扫光 650ms、中心从 -1 走到 23）。
// 几何只算一遍（quoGeom），绘制和增量表共用，避免两边各算一套 y 之后悄悄漂开。
namespace cl = ui::claude;

constexpr uint32_t kQuoSweepMs = 650;

struct QuoCardGeom {
  int16_t top;        // 卡片上沿 = 分隔线 y
  int16_t nameBase;   // 名字 / 年龄基线
  int16_t end;        // 卡片下沿 = 下一张的分隔线 y
  uint8_t nBars;
  int16_t barY[2];
};

struct QuoGeom {
  uint8_t     n;
  QuoCardGeom card[3];
};

QuoGeom quoGeom(const NovaState& st) {
  QuoGeom g{};
  g.n = (st.nCards > 3) ? 3 : st.nCards;
  int16_t y = cl::quoCardTop;
  for (uint8_t i = 0; i < g.n; i++) {
    const QuotaCard& k = st.cards[i];
    QuoCardGeom& cg = g.card[i];
    cg.top = y;
    cg.nameBase = (int16_t)(y + cl::quoCardGap + cl::quoNameLift);
    if (strcmp(k.kind, "bal") == 0) {
      y = (int16_t)(y + cl::quoBalH);
    } else if (strcmp(k.kind, "win") == 0 && k.nBars > 0) {
      cg.nBars = (k.nBars > 2) ? 2 : k.nBars;
      for (uint8_t b = 0; b < cg.nBars; b++) {
        cg.barY[b] = (int16_t)(cg.top + cl::quoBarTop + (int16_t)b * cl::quoBarPitch);
      }
      y = (int16_t)(cg.top + ((cg.nBars > 1) ? cl::quoWinH : cl::quoWin1H));
    } else {
      y = (int16_t)(cg.top + cl::quoNaH);
    }
    cg.end = y;
  }
  return g;
}

// 稿子的窗口标签是 5h / 周 / 日 / 月，宿主发的是原始 tag（w / d / m / 5h）。
const char* quoTagText(const char* raw) {
  if (!raw || !raw[0]) return "--";
  if (strcmp(raw, "w") == 0) return "周";
  if (strcmp(raw, "d") == 0) return "日";
  if (strcmp(raw, "m") == 0) return "月";
  return raw;
}

// 稿子的年龄文案（「5 分钟前」），和 OCEAN 的 5m前 不是一套，别复用 formatAge。
void quoAgeText(uint32_t sec, char* out, size_t cap) {
  if (sec < 120) snprintf(out, cap, "%u 秒前", (unsigned)sec);
  else if (sec < 3600) snprintf(out, cap, "%u 分钟前", (unsigned)(sec / 60));
  else snprintf(out, cap, "%u 小时前", (unsigned)(sec / 3600));
}

uint32_t quoLocalElapsed(const NovaState& st) {
  return (st.quotaRxMs > 0 && st.nowMs > st.quotaRxMs) ? ((st.nowMs - st.quotaRxMs) / 1000u) : 0u;
}

// 扫光中心：-1 → 23，窗口外一律 -10（稿子同一公式）。
float quoSweep(uint32_t nowMs) {
  if (s_sweepStartMs == 0 || nowMs < s_sweepStartMs) return -10.0f;
  const uint32_t el = nowMs - s_sweepStartMs;
  if (el >= kQuoSweepMs) return -10.0f;
  return (float)el * 24.0f / (float)kQuoSweepMs - 1.0f;
}

void quoBrickBar(NovaCanvas& c, int16_t x, int16_t y, uint8_t pct, uint16_t col, float sweep) {
  const cl::Palette& T = cl::T();
  const int16_t startX = (int16_t)(x + cl::quoBarInset);
  int on = (int)(((int)pct * cl::quoCells + 50) / 100);
  if (on < 0) on = 0;
  if (on > cl::quoCells) on = cl::quoCells;
  // 稿子的 0.95 / 0.85 alpha 在 565 上直接混成实色（逐帧算 alpha 是浪费）。
  const uint16_t hiOff  = ui::blend565(T.bg, T.accent, 242);
  const uint16_t slotCol = ui::blend565(T.bg, T.line2, 217);
  for (int i = 0; i < cl::quoCells; i++) {
    const int16_t bx = (int16_t)(startX + i * (cl::quoCellW + cl::quoCellGap));
    const bool hi = (sweep >= 0.0f) && (fabsf((float)i - sweep) <= 1.2f);
    if (i < on) {
      c.fillRect(bx, y, cl::quoCellW, cl::quoCellH, hi ? T.ink : col);
    } else {
      cl::ghostBox(c, bx, y, cl::quoCellW, cl::quoCellH, hi ? hiOff : slotCol);
    }
  }
}

void quoDrawCard(NovaCanvas& c, const NovaState& st, const QuoGeom& g, uint8_t idx,
                 float sweep, int16_t ox, int16_t oy) {
  const cl::Palette& T = cl::T();
  const QuotaCard& k = st.cards[idx];
  const QuoCardGeom& cg = g.card[idx];
  const int16_t x0 = (int16_t)(cl::X0 + ox);
  const int16_t x1 = (int16_t)(cl::X1 + ox);
  const uint32_t age = k.ageSec + quoLocalElapsed(st);

  char ageBuf[24];
  if (s_syncPending) snprintf(ageBuf, sizeof(ageBuf), "同步中…");
  else quoAgeText(age, ageBuf, sizeof(ageBuf));

  char nameBuf[32];
  ui::fitUtf8Line(c, ui::fontCjk14(), k.name[0] ? k.name : "--",
                  (int16_t)(x1 - x0 - 96), nameBuf, sizeof(nameBuf));
  ui::drawText(c, ui::fontCjk14(), x0, (int16_t)(cg.nameBase + oy), nameBuf, T.ink, T.bg);
  cl::textRight(c, ui::fontCjk14(), x1, (int16_t)(cg.nameBase + oy), ageBuf,
                s_syncPending ? T.accentInk : T.muted, T.bg);

  if (strcmp(k.kind, "bal") == 0) {
    // 阈值取稿子的 5 / 20（和 OCEAN 的 2 / 10 不同，以稿为准）。
    const uint16_t col = (k.val < 5.0) ? T.danger : ((k.val < 20.0) ? T.warn : T.ok);
    char valBuf[24];
    snprintf(valBuf, sizeof(valBuf), "%.2f", k.val);
    ui::drawText(c, ui::fontNum46(), x0, (int16_t)(cg.top + cl::quoBalBase + oy), valBuf,
                 col, T.bg);
    const uint16_t vw = ui::textAdvance(c, ui::fontNum46(), valBuf);
    ui::drawText(c, ui::fontCjk14(), (int16_t)(x0 + vw + 7),
                 (int16_t)(cg.top + cl::quoBalBase - 4 + oy), k.cur[0] ? k.cur : "CNY",
                 T.dim, T.bg);
    return;
  }

  if (cg.nBars == 0) {
    // 没有可用窗口（未连接 / 未配置）：一句原因，不把宿主的原因码原样上屏。
    char whyBuf[64];
    ui::fitUtf8Line(c, ui::fontCjk14(), whyDetail(k.why), (int16_t)(x1 - x0), whyBuf,
                    sizeof(whyBuf));
    ui::drawText(c, ui::fontCjk14(), x0, (int16_t)(cg.top + 49 + oy), whyBuf, T.muted, T.bg);
    return;
  }

  const uint32_t localElapsed = quoLocalElapsed(st);
  for (uint8_t b = 0; b < cg.nBars; b++) {
    const QuotaBar& qb = k.bars[b];
    const uint16_t pctCol = (qb.pct >= 100) ? T.danger : ((qb.pct >= 85) ? T.warn : T.ok);
    const int16_t by = (int16_t)(cg.barY[b] + oy);

    char tagBuf[24];
    snprintf(tagBuf, sizeof(tagBuf), "%s 窗口", quoTagText(qb.tag));
    ui::drawText(c, ui::fontCjk14(), x0, (int16_t)(by - 8), tagBuf, T.dim, T.bg);

    char pctBuf[8];
    snprintf(pctBuf, sizeof(pctBuf), "%u%%", (unsigned)qb.pct);
    cl::textRight(c, ui::fontAscii18(), x1, (int16_t)(by - 6), pctBuf, pctCol, T.bg);

    quoBrickBar(c, x0, by, qb.pct, pctCol, sweep);

    const uint32_t liveReset = (qb.resetSec > localElapsed) ? (qb.resetSec - localElapsed) : 0u;
    char rstBuf[28];
    if (liveReset == 0) {
      snprintf(rstBuf, sizeof(rstBuf), "%s", qb.pct >= 100 ? "已用尽" : "--");
    } else if (liveReset >= 86400u && (liveReset % 86400u) == 0u) {
      // 整天就按天说：稿子写「1 天后重置」，fmtResetTime 会给 1d。
      if (qb.pct >= 100) snprintf(rstBuf, sizeof(rstBuf), "已用尽 · %u 天后重置",
                                  (unsigned)(liveReset / 86400u));
      else snprintf(rstBuf, sizeof(rstBuf), "%u 天后重置", (unsigned)(liveReset / 86400u));
    } else {
      char t[12];
      ui::fmtResetTime(liveReset, t, sizeof(t));
      if (qb.pct >= 100) snprintf(rstBuf, sizeof(rstBuf), "已用尽 · %s 后重置", t);
      else snprintf(rstBuf, sizeof(rstBuf), "%s 后重置", t);
    }
    ui::drawText(c, ui::fontCjk14(), x0, (int16_t)(by + 23), rstBuf,
                 (qb.pct >= 100) ? T.danger : T.muted, T.bg);
  }
}

void drawQuotaClaude(NovaCanvas& c, const NovaState& st) {
  const cl::Palette& T = cl::T();
  const int16_t ox = ui::burnOffsetX(st.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.burnInStep);
  c.fillRect(0, 0, UI_W, UI_H, T.bg);
  cl::topBar(c, st);

  const uint8_t n = (st.nCards > 3) ? 3 : st.nCards;
  char noteBuf[16];
  snprintf(noteBuf, sizeof(noteBuf), "%u 张卡", (unsigned)n);
  cl::eyebrow(c, "SPEND", "订阅额度", noteBuf, T.accent, false, ui::fontCjk14(), ox, oy);
  const int16_t x0 = (int16_t)(cl::X0 + ox);
  const int16_t x1 = (int16_t)(cl::X1 + ox);
  cl::hline(c, x0, (int16_t)(cl::quoRuleTop + oy), (int16_t)(cl::X1 - cl::X0), T.line);

  if (n == 0) {
    ui::drawTextCentered(c, ui::fontCjk16(), (int16_t)(cl::CX + ox), (int16_t)(200 + oy),
                         "暂未收到订阅数据", T.ink, T.bg);
    ui::drawTextCentered(c, ui::fontCjk14(), (int16_t)(cl::CX + ox), (int16_t)(232 + oy),
                         "请确认电脑端 DSH 插件已运行", T.muted, T.bg);
    cl::footer(c, 2, 6, cl::sigForPet(settingsGet().petKind), ox, oy);
    return;
  }

  const QuoGeom g = quoGeom(st);
  const float sweep = quoSweep(st.nowMs);
  for (uint8_t i = 0; i < g.n; i++) {
    if (i > 0) cl::hline(c, x0, (int16_t)(g.card[i].top + oy), (int16_t)(cl::X1 - cl::X0),
                         T.line);
    quoDrawCard(c, st, g, i, sweep, ox, oy);
  }

  cl::hline(c, x0, (int16_t)(cl::quoRuleBot + oy), (int16_t)(cl::X1 - cl::X0), T.line);
  cl::elbow(c, x0, (int16_t)(cl::quoFootBase - 10 + oy), 9, T.muted);
  ui::drawText(c, ui::fontCjk14(), (int16_t)(x0 + cl::quoFootIndent), (int16_t)(cl::quoFootBase + oy),
               "点卡刷新 · 余额低于 ￥5 转红", T.muted, T.bg);
  cl::textRight(c, ui::fontAscii14(), x1, (int16_t)(cl::quoFootBase + oy), "SYNC 90s", T.muted,
                T.bg);
  cl::footer(c, 2, 6, cl::sigForPet(settingsGet().petKind), ox, oy);
}

}  // namespace

void pageQuotaDraw(NovaCanvas& c, const NovaState& st) {
  drawQuotaClaude(c, st);
}


UiAction pageQuotaTap(int16_t, int16_t y, const NovaState& st) {
  if (y >= 60) {
    s_syncPending = true;
    s_syncStartMs = st.nowMs;
    s_syncGen = st.quotaGen;
    // 扫光从点按这一帧开始（稿子 syncAt = performance.now()）。
    s_sweepStartMs = st.nowMs;
    s_dmgSweep = -10.0f;
    return UiAction{ UiAction::SYNC_HOST, 0 };
  }
  return UiAction{};
}

bool pageQuotaTick(uint32_t nowMs) {
  bool dirty = false;
  if (s_sweepStartMs != 0 &&
      (nowMs < s_sweepStartMs || (nowMs - s_sweepStartMs) >= kQuoSweepMs)) {
    // 扫光收尾这一帧要整帧重画：最后一格高亮必须被抹掉，否则会留在屏上。
    s_sweepStartMs = 0;
    s_dmgSweep = -10.0f;
    dirty = true;
  }
  if (s_syncPending && (nowMs < s_syncStartMs || (nowMs - s_syncStartMs) >= 3000u)) {
    s_syncPending = false;
    dirty = true;
  }
  return dirty;
}

bool pageQuotaIsAnimating(const NovaState& st) {
  if (s_sweepStartMs == 0 || st.nowMs < s_sweepStartMs) return false;
  return (st.nowMs - s_sweepStartMs) < kQuoSweepMs;
}

// 增量表：扫光只改「命中格」的填充/描边，把上一帧与本帧两个命中窗口的并集按条报出来。
// 报得比实际宽一格是刻意的——每格 13px，多推 15px 比漏推一格便宜（漏推会留在屏上）。
int pageQuotaDamage(const NovaState& st, ui::Rect* out, int maxRects) {
  if (!out || maxRects <= 0) return 0;
  const float now = quoSweep(st.nowMs);
  const float prev = s_dmgSweep;
  s_dmgSweep = now;
  if (now < 0.0f && prev < 0.0f) return 0;

  float lo = (prev < now) ? prev : now;
  float hi = (prev < now) ? now : prev;
  if (lo < 0.0f) lo = 0.0f;
  int iLo = (int)floorf(lo - 1.2f);
  int iHi = (int)ceilf(hi + 1.2f);
  if (iLo < 0) iLo = 0;
  if (iHi < 0) iHi = 0;
  if (iLo > cl::quoCells - 1) iLo = cl::quoCells - 1;
  if (iHi > cl::quoCells - 1) iHi = cl::quoCells - 1;
  if (iLo > iHi) return 0;

  const QuoGeom g = quoGeom(st);
  const int16_t ox = ui::burnOffsetX(st.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.burnInStep);
  const int16_t x = (int16_t)(cl::X0 + ox + cl::quoBarInset +
                              iLo * (cl::quoCellW + cl::quoCellGap));
  const int16_t w = (int16_t)((iHi - iLo + 1) * (cl::quoCellW + cl::quoCellGap));
  int n = 0;
  for (uint8_t i = 0; i < g.n && n < maxRects; i++) {
    for (uint8_t b = 0; b < g.card[i].nBars && n < maxRects; b++) {
      out[n++] = ui::Rect{ x, (int16_t)(g.card[i].barY[b] + oy), w, cl::quoCellH };
    }
  }
  return n;
}

bool pageQuotaHitRect(int16_t x, int16_t y, const NovaState& st, const NovaSettings&,
                      ui::Rect* out) {
  if (!out) return false;
  // 值班簿的卡没有外框，命中就按几何表来（顶栏/页脚不算）。
  const QuoGeom g = quoGeom(st);
  const int16_t ox = ui::burnOffsetX(st.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.burnInStep);
  for (uint8_t i = 0; i < g.n; i++) {
    ui::Rect r{ (int16_t)(cl::X0 + ox), (int16_t)(g.card[i].top + oy),
                (int16_t)(cl::X1 - cl::X0), (int16_t)(g.card[i].end - g.card[i].top) };
    if (r.contains(x, y)) {
      *out = r;
      return true;
    }
  }
  return false;
}

void pageQuotaOnExit() {
  s_syncPending = false;
  s_sweepStartMs = 0;
  s_dmgSweep = -10.0f;
}
