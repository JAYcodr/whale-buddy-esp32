#include "ui/pages.h"
#include "ui/theme.h"
#include "ui/tide_palette.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

namespace {
constexpr double kBalWarn = 10.0;
constexpr double kBalCrit = 2.0;

bool     s_syncPending = false;
uint32_t s_syncStartMs = 0;
uint32_t s_syncGen = 0;
uint32_t s_seenQuotaGen = 0;
// 值班簿的扫光窗口：点卡或新数据推送后 650ms 内 22 格逐格扫一遍（稿子 brickBar 的 sweep）。
uint32_t s_sweepStartMs = 0;
float    s_dmgSweep = -10.0f;

uint16_t providerColor(const char* id) {
  if (strcmp(id, "ds") == 0) return ui::COL_ACCENT;
  if (strcmp(id, "oc") == 0) return ui::COL_MINT;
  if (strcmp(id, "od") == 0) return ui::COL_VIOLET;
  return ui::COL_ACCENT;
}

const char* formatBarLabel(const char* raw) {
  if (!raw || !raw[0]) return "--";
  if (strcmp(raw, "w") == 0)  return "周限";
  if (strcmp(raw, "m") == 0)  return "月限";
  if (strcmp(raw, "5h") == 0) return "5时";
  if (strcmp(raw, "d") == 0)  return "日限";
  return raw;
}

uint32_t windowTotalSec(const char* tag) {
  if (!tag || !tag[0]) return 0;
  if (strcmp(tag, "5h") == 0) return 18000u;
  if (strcmp(tag, "d") == 0)  return 86400u;
  if (strcmp(tag, "w") == 0)  return 604800u;
  if (strcmp(tag, "m") == 0)  return 2592000u;
  return 0;
}

uint16_t usageBarColor(uint8_t pct, uint16_t baseCol) {
  if (pct >= 90) return ui::COL_RED;
  if (pct >= 75) return ui::COL_AMBER;
  return baseCol;
}

// 宿主的 why 是机器可读原因码（host-plugin/lib/fetchers.js），不能原样上屏。
// 映射后每条控制在 6 汉字内：state.h 里 why 只有 char[24]，且卡片宽度有限。
struct WhyInfo {
  const char* label;   // 胶囊里的短标签
  const char* detail;  // 右侧一句说明
  uint16_t    fg;
  uint16_t    bg;
};

WhyInfo whyText(const char* why) {
  const uint16_t dimBg = rgb565(18, 28, 40);
  const uint16_t ambBg = rgb565(42, 28, 12);
  const uint16_t redBg = rgb565(46, 14, 22);
  if (!why || !why[0]) {
    return { "未配置", "等待凭据", ui::COL_AMBER, ambBg };
  }
  if (strcmp(why, "no-session") == 0) {
    // 没登录 / 没连上 —— 不是「配置错了」，不该用琥珀警告色。
    return { "未连接", "登录后自动同步", ui::COL_MUTED, dimBg };
  }
  if (strcmp(why, "no-key") == 0) {
    return { "未配置", "填入密钥后同步", ui::COL_AMBER, ambBg };
  }
  if (strcmp(why, "reauth") == 0) {
    return { "需授权", "重新登录后同步", ui::COL_AMBER, ambBg };
  }
  if (strcmp(why, "fetch-err") == 0) {
    return { "同步失败", "点本卡重试", ui::COL_RED, redBg };
  }
  return { "未配置", "暂不可用", ui::COL_MUTED, dimBg };
}

void formatAge(uint32_t ageSec, char* out, size_t cap) {
  if (ageSec < 60) snprintf(out, cap, "%us前", (unsigned)ageSec);
  else if (ageSec < 3600) snprintf(out, cap, "%um前", (unsigned)(ageSec / 60));
  else snprintf(out, cap, "%uh前", (unsigned)(ageSec / 3600));
}

int16_t cardY(int i, int nShow) {
  if (nShow >= 3) {
    return (int16_t)(66 + i * 122);
  }
  // Distribute 1 or 2 cards symmetrically across y in [66, 422).
  const int16_t gap = (int16_t)((356 - nShow * 112) / (nShow + 1));
  return (int16_t)(66 + gap + i * (112 + gap));
}
// ── 潮汐（TIDE）额度页 ────────────────────────────────────────────────
// 契约 §4③：钴海蓝淹没 + 顶部巨字余额 + 纯白大色块比例条。
// 硬规则：标签永远在条上方，绝不把字压在白块内部（撞色）。
constexpr int16_t TIDE_HERO_TOP    = 44;
constexpr int16_t TIDE_HERO_BOT    = 154;
constexpr int16_t TIDE_WIN_TOP     = 164;
constexpr int16_t TIDE_WIN_BOT     = 432;
constexpr int16_t TIDE_BAR_H       = 22;
constexpr int16_t TIDE_ROW_H       = 58;

void drawQuotaHeroTide(NovaCanvas& c, const NovaState& st, const QuotaCard& bal, uint16_t bg) {
  const uint16_t dim = ui::tide::dimOn(bg);
  c.fillRect(0, TIDE_HERO_TOP - 6, UI_W, TIDE_HERO_BOT - TIDE_HERO_TOP + 6, bg);

  ui::drawText(c, ui::fontAscii14(), UI_SAFE_L, 58, "DEEPSEEK BALANCE", dim, bg);

  const uint32_t localElapsed = (st.quota.rxMs > 0 && st.tel.nowMs > st.quota.rxMs)
                                  ? ((st.tel.nowMs - st.quota.rxMs) / 1000u) : 0u;
  char ageBuf[16];
  formatAge(bal.ageSec + localElapsed, ageBuf, sizeof(ageBuf));
  ui::drawTextRight(c, ui::fontCjk14(), UI_SAFE_R, 58,
                    s_syncPending ? "同步中…" : ageBuf, dim, bg);

  // 升级为 92px 巨数余额，视觉一眼穿透；左侧「￥」与基线对齐。
  const char* curSym = "￥";
  ui::TextMetrics symM = ui::measureText(c, ui::fontCjk16(), curSym);
  ui::drawText(c, ui::fontCjk16(), UI_SAFE_L, 134, curSym, dim, bg);

  char valBuf[32];
  snprintf(valBuf, sizeof(valBuf), "%.2f", bal.val);
  ui::drawText(c, ui::fontNum92(), (int16_t)(UI_SAFE_L + symM.w + 2), 138, valBuf,
               ui::tide::WHITE, bg);

  c.fillRect(0, TIDE_HERO_BOT - 2, UI_W, 2, ui::tide::WHITE);
}

// 一条 win 卡的全部 bars 渲染成「标签行 + 纯白大色块」两组，纵向舒展排开。
int16_t drawQuotaBarsTide(NovaCanvas& c, const QuotaCard& card, int16_t y,
                          uint32_t localElapsed, uint16_t bg) {
  const int bars = card.nBars > 2 ? 2 : card.nBars;
  for (int b = 0; b < bars; b++) {
    const QuotaBar& qb = card.bars[b];
    const uint32_t liveReset = (qb.resetSec > localElapsed) ? (qb.resetSec - localElapsed) : 0u;

    char left[48];
    snprintf(left, sizeof(left), "%s · %s", card.name, formatBarLabel(qb.tag));
    char leftBuf[48];
    ui::fitUtf8Line(c, ui::fontCjk14(), left, UI_SAFE_W - 116, leftBuf, sizeof(leftBuf));
    ui::drawText(c, ui::fontCjk14(), UI_SAFE_L, y, leftBuf, ui::tide::WHITE, bg);

    char right[32];
    char rstBuf[16];
    ui::fmtResetTime(liveReset, rstBuf, sizeof(rstBuf));
    snprintf(right, sizeof(right), "%u%% · %s", (unsigned)qb.pct, rstBuf);
    ui::drawTextRight(c, ui::fontCjk14(), UI_SAFE_R, y, right, ui::tide::WHITE, bg);

    ui::tide::drawBlockBar(c, UI_SAFE_L, (int16_t)(y + 9), UI_SAFE_W, TIDE_BAR_H, qb.pct, bg);
    y = (int16_t)(y + TIDE_ROW_H);
  }
  return y;
}

void drawQuotaTide(NovaCanvas& c, const NovaState& st) {
  const bool crit = (st.quota.nCards > 0 && strcmp(st.quota.cards[0].kind, "bal") == 0 &&
                     st.quota.cards[0].val < kBalCrit);
  const uint16_t bg = crit ? ui::tide::BG_CRIMSON : ui::tide::BG_COBALT;
  const uint16_t dim = ui::tide::dimOn(bg);

  c.fillScreen(bg);
  ui::tide::drawTopStrip(c, st, 2, bg);

  if (st.quota.nCards == 0) {
    ui::drawTextCentered(c, ui::fontCjk16(), UI_W / 2, 200, "暂未收到订阅数据",
                         ui::tide::WHITE, bg);
    ui::drawTextCentered(c, ui::fontCjk14(), UI_W / 2, 232, "请确认电脑端 DSH 插件已运行",
                         dim, bg);
    return;
  }

  const uint32_t localElapsed = (st.quota.rxMs > 0 && st.tel.nowMs > st.quota.rxMs)
                                  ? ((st.tel.nowMs - st.quota.rxMs) / 1000u) : 0u;
  const int nShow = st.quota.nCards > 3 ? 3 : st.quota.nCards;

  int firstWin = 0;
  if (strcmp(st.quota.cards[0].kind, "bal") == 0) {
    drawQuotaHeroTide(c, st, st.quota.cards[0], bg);
    firstWin = 1;
  } else {
    ui::drawText(c, ui::fontAscii14(), UI_SAFE_L, 96, "NO BALANCE CARD", dim, bg);
    c.fillRect(0, TIDE_HERO_BOT - 2, UI_W, 2, ui::tide::WHITE);
  }

  int16_t y = (int16_t)(TIDE_WIN_TOP + 20);
  for (int i = firstWin; i < nShow; i++) {
    const QuotaCard& card = st.quota.cards[i];
    if (y > TIDE_WIN_BOT - TIDE_ROW_H) break;

    if (strcmp(card.kind, "win") == 0) {
      y = drawQuotaBarsTide(c, card, y, localElapsed, bg);
      y = (int16_t)(y + 4);
    } else {
      const WhyInfo info = whyText(card.why);
      char nameBuf[32];
      ui::fitUtf8Line(c, ui::fontCjk14(), card.name, UI_SAFE_W - 110, nameBuf, sizeof(nameBuf));
      ui::drawText(c, ui::fontCjk14(), UI_SAFE_L, y, nameBuf, ui::tide::WHITE, bg);
      ui::drawTextRight(c, ui::fontCjk14(), UI_SAFE_R, y, info.label, ui::tide::WHITE, bg);

      const uint16_t boxBg = crit ? ui::tide::SURF_DARK : ui::tide::SURF_DEEP;
      c.fillRect(UI_SAFE_L, (int16_t)(y + 9), UI_SAFE_W, TIDE_BAR_H, boxBg);
      char whyBuf[48];
      ui::fitUtf8Line(c, ui::fontCjk14(), info.detail, UI_SAFE_W - 24, whyBuf, sizeof(whyBuf));
      ui::drawTextCenteredInRect(c, ui::fontCjk14(),
                                 { UI_SAFE_L, (int16_t)(y + 9), UI_SAFE_W, TIDE_BAR_H },
                                 whyBuf, ui::tide::WHITE, boxBg);
      y = (int16_t)(y + TIDE_ROW_H);
    }
  }

  ui::drawTextCentered(c, ui::fontCjk14(), UI_W / 2, 434, "轻点任意处立即刷新额度", dim, bg);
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
  g.n = (st.quota.nCards > 3) ? 3 : st.quota.nCards;
  int16_t y = cl::quoCardTop;
  for (uint8_t i = 0; i < g.n; i++) {
    const QuotaCard& k = st.quota.cards[i];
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
  return (st.quota.rxMs > 0 && st.tel.nowMs > st.quota.rxMs) ? ((st.tel.nowMs - st.quota.rxMs) / 1000u) : 0u;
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
      if (!hi && pct >= 85 && i == on - 1) {
        c.fillRect(bx, y, cl::quoCellW, 2, ui::blend565(col, T.ink, 140));
      }
    } else {
      cl::ghostBox(c, bx, y, cl::quoCellW, cl::quoCellH, hi ? hiOff : slotCol);
    }
  }
}

void quoDrawCard(NovaCanvas& c, const NovaState& st, const QuoGeom& g, uint8_t idx,
                 float sweep, int16_t ox, int16_t oy) {
  const cl::Palette& T = cl::T();
  const QuotaCard& k = st.quota.cards[idx];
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
    const WhyInfo info = whyText(k.why);
    char whyBuf[64];
    ui::fitUtf8Line(c, ui::fontCjk14(), info.detail, (int16_t)(x1 - x0), whyBuf,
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
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  c.fillRect(0, 0, UI_W, UI_H, T.bg);
  cl::topBar(c, st);

  const uint8_t n = (st.quota.nCards > 3) ? 3 : st.quota.nCards;
  char noteBuf[16];
  snprintf(noteBuf, sizeof(noteBuf), "%u 张卡", (unsigned)n);
  cl::eyebrow(c, "SPEND", "订阅额度", noteBuf, T.accent, false, ui::fontCjk14(), ox, oy);
  const int16_t x0 = (int16_t)(cl::X0 + ox);
  cl::hline(c, x0, (int16_t)(cl::quoRuleTop + oy), (int16_t)(cl::X1 - cl::X0), T.line);

  if (n == 0) {
    ui::drawTextCentered(c, ui::fontCjk16(), (int16_t)(cl::CX + ox), (int16_t)(200 + oy),
                         "暂未收到订阅数据", T.ink, T.bg);
    ui::drawTextCentered(c, ui::fontCjk14(), (int16_t)(cl::CX + ox), (int16_t)(232 + oy),
                         "请确认电脑端 DSH 插件已运行", T.muted, T.bg);
    cl::footer(c, 2, 6, cl::sigForPet(settingsGet().petKind), ox, oy);
    return;
  }

  if (n > 0 && st.quota.gen != 0) {
    if (s_seenQuotaGen != 0 && st.quota.gen != s_seenQuotaGen && s_sweepStartMs == 0) {
      s_sweepStartMs = st.tel.nowMs;
      s_dmgSweep = -10.0f;
    }
    s_seenQuotaGen = st.quota.gen;
  }

  const QuoGeom g = quoGeom(st);
  const float sweep = quoSweep(st.tel.nowMs);
  for (uint8_t i = 0; i < g.n; i++) {
    if (i > 0) cl::hline(c, x0, (int16_t)(g.card[i].top + oy), (int16_t)(cl::X1 - cl::X0),
                         T.line);
    quoDrawCard(c, st, g, i, sweep, ox, oy);
  }

  // 底部不再画「点卡刷新 / SYNC」注脚：卡片栈在线上形态下会一直铺到页脚圆点上方，
  // 注脚那一行必然与最后一张卡的「…后重置」重叠（见 claude_layout.h 的 quoContentBot）。
  cl::footer(c, 2, 6, cl::sigForPet(settingsGet().petKind), ox, oy);
}

}  // namespace

void pageQuotaDraw(NovaCanvas& c, const NovaState& st) {
  // 值班簿：22 格等宽砖槽 + 余额账目（P4）。
  if (ui::isClaudeTheme()) {
    drawQuotaClaude(c, st);
    return;
  }
  if (ui::isTideTheme()) {
    drawQuotaTide(c, st);
    return;
  }

  c.fillScreen(ui::COL_BG);
  ui::drawTopBar(c, st, 2);

  if (s_syncPending &&
      (st.quota.gen != s_syncGen || st.tel.nowMs < s_syncStartMs ||
       (st.tel.nowMs - s_syncStartMs) >= 3000u)) {
    s_syncPending = false;
  }

  if (st.quota.nCards == 0) {
    ui::drawCard(c, 24, 118, 320, 140, ui::COL_CARD, ui::COL_BORDER, 18);
    ui::drawTextCentered(c, ui::fontCjk16(), UI_W / 2, 178,
                         "暂未收到订阅数据", ui::COL_TEXT, ui::COL_CARD);
    ui::drawTextCentered(c, ui::fontCjk14(), UI_W / 2, 212,
                         "请确认电脑端 DSH 插件已运行", ui::COL_DIM, ui::COL_CARD);
    return;
  }

  const uint32_t localElapsed = (st.quota.rxMs > 0 && st.tel.nowMs > st.quota.rxMs)
                                  ? ((st.tel.nowMs - st.quota.rxMs) / 1000u)
                                  : 0u;
  const int nShow = st.quota.nCards > 3 ? 3 : st.quota.nCards;

  for (int i = 0; i < nShow; i++) {
    const QuotaCard& card = st.quota.cards[i];
    const int16_t cx = 20;
    const int16_t cy = cardY(i, nShow);
    const int16_t cw = 328;
    const int16_t ch = 112;
    const uint16_t accent = providerColor(card.id);

    ui::drawCard(c, cx, cy, cw, ch, ui::COL_CARD, ui::COL_BORDER, 18);
    ui::aaFillRoundRect(c, cx + 10, cy + 16, 4, ch - 32, 2, accent, accent);

    // Header: Provider name + sync feedback or live incrementing age badge
    char nameBuf[32];
    ui::fitUtf8Line(c, ui::fontCjk16(), card.name, cw - 96, nameBuf, sizeof(nameBuf));
    ui::drawText(c, ui::fontCjk16(), cx + 22, cy + 31, nameBuf, ui::COL_TEXT, ui::COL_CARD);
    if (s_syncPending) {
      ui::drawTextRight(c, ui::fontCjk14(), cx + cw - 14, cy + 30,
                        "同步中…", ui::COL_ACCENT, ui::COL_CARD);
    } else {
      char ageBuf[16];
      uint32_t liveAge = card.ageSec + localElapsed;
      formatAge(liveAge, ageBuf, sizeof(ageBuf));
      ui::drawTextRight(c, ui::fontCjk14(), cx + cw - 14, cy + 30, ageBuf,
                        (liveAge >= 600) ? ui::COL_AMBER : ui::COL_MUTED, ui::COL_CARD);
    }

    if (strcmp(card.kind, "bal") == 0) {
      char valBuf[24];
      snprintf(valBuf, sizeof(valBuf), "%.2f", card.val);
      ui::TextMetrics vm = ui::measureText(c, ui::fontNum24(), valBuf);
      const uint16_t balCol = (card.val < kBalCrit)
                                ? ui::COL_RED
                                : ((card.val < kBalWarn) ? ui::COL_AMBER : ui::COL_MINT);
      ui::drawText(c, ui::fontNum24(), cx + 22, cy + 75, valBuf, balCol, ui::COL_CARD);

      const char* cur = card.cur[0] ? card.cur : "CNY";
      int16_t tagX = (int16_t)(cx + 22 + (int16_t)vm.w + 12);
      int16_t tagY = (int16_t)(cy + 52);
      ui::aaFillRoundRect(c, tagX, tagY, 48, 24, 7, ui::COL_CARD_HI, ui::COL_CARD_HI);
      ui::drawTextCenteredInRect(c, ui::fontAscii14(), { tagX, tagY, 48, 24 },
                                 cur, ui::COL_DIM, ui::COL_CARD_HI);
      ui::drawText(c, ui::fontCjk14(), cx + 22, cy + 101,
                   "可用账户余额", ui::COL_DIM, ui::COL_CARD);
    } else if (strcmp(card.kind, "win") == 0) {
      int bars = card.nBars > 2 ? 2 : card.nBars;
      for (int b = 0; b < bars; b++) {
        const int16_t rowY = cy + 60 + b * 31;
        const QuotaBar& qb = card.bars[b];
        ui::drawText(c, ui::fontCjk14(), cx + 22, rowY + 4,
                     formatBarLabel(qb.tag), ui::COL_DIM, ui::COL_CARD);

        const int16_t barX = cx + 64;
        const int16_t barY = rowY - 6;
        // 152px bar + pct right-aligned at cx + 254 leaves clean breathing room before reset time.
        const int16_t barW = 152;
        const int16_t barH = 9;
        const uint16_t barCol = usageBarColor(qb.pct, accent);
        ui::drawProgressBar(c, barX, barY, barW, barH, qb.pct, barCol);

        const uint32_t liveReset = (qb.resetSec > localElapsed)
                                     ? (qb.resetSec - localElapsed)
                                     : 0u;
        const uint32_t totalSec = windowTotalSec(qb.tag);
        if (totalSec > 0 && liveReset > 0 && liveReset < totalSec) {
          float pace = (float)(totalSec - liveReset) / (float)totalSec;
          if (pace < 0.0f) pace = 0.0f;
          if (pace > 1.0f) pace = 1.0f;
          int16_t tickX = (int16_t)(barX + (int16_t)(barW * pace + 0.5f));
          if (tickX < barX + 2) tickX = barX + 2;
          if (tickX > barX + barW - 4) tickX = barX + barW - 4;
          int16_t fillW = (int16_t)((int32_t)barW * (qb.pct > 100 ? 100 : qb.pct) / 100);
          if (fillW > 0 && fillW < barH) fillW = barH;
          // Flush gauge notch inside the bar height so it never juts out like a stray artifact.
          uint16_t tickCol = (tickX < barX + fillW)
                               ? ui::blend565(barCol, ui::COL_CARD, 185)
                               : ui::COL_DIM;
          c.fillRect(tickX, barY + 1, 2, barH - 2, tickCol);
        }

        // Keep percentage color consistent with the progress bar (muted only when 0%).
        uint16_t pctCol = (qb.pct == 0) ? ui::COL_MUTED : barCol;

        char pctBuf[8];
        snprintf(pctBuf, sizeof(pctBuf), "%u%%", qb.pct);
        ui::drawTextRight(c, ui::fontAscii14(), cx + 254, rowY + 4, pctBuf, pctCol, ui::COL_CARD);

        char rstBuf[16];
        ui::fmtResetTime(liveReset, rstBuf, sizeof(rstBuf));
        ui::drawTextRight(c, ui::fontCjk14(), cx + cw - 14, rowY + 4,
                          rstBuf, ui::COL_MUTED, ui::COL_CARD);
      }
    } else {
      // 空态：不把宿主原因码原样上屏，走 whyText() 映射。
      const WhyInfo info = whyText(card.why);
      const int16_t bx = (int16_t)(cx + 22);
      const int16_t by = (int16_t)(cy + 54);
      const int16_t bh = 26;

      // 胶囊宽度跟标签走，避免「未连接」这类 3 字标签撑不满 74px 的空洞，
      // 也避免将来更长的标签被硬裁。
      ui::TextMetrics lm = ui::measureText(c, ui::fontCjk14(), info.label);
      int16_t pw = (int16_t)(lm.w + 20);
      if (pw < 74) pw = 74;
      const int16_t maxPw = (int16_t)(cw - 120);
      if (pw > maxPw) pw = maxPw;

      ui::aaFillRoundRect(c, bx, by, pw, bh, 8, info.bg, info.bg);
      ui::drawTextCenteredInRect(c, ui::fontCjk14(), { bx, by, pw, bh },
                                 info.label, info.fg, info.bg);

      char whyBuf[64];
      const int16_t detailX = (int16_t)(bx + pw + 10);
      const int16_t detailW = (int16_t)(cx + cw - 14 - detailX);
      ui::fitUtf8Line(c, ui::fontCjk14(), info.detail, detailW, whyBuf, sizeof(whyBuf));
      ui::drawText(c, ui::fontCjk14(), detailX, (int16_t)(cy + 72), whyBuf,
                   ui::COL_DIM, ui::COL_CARD);
    }
  }
}

UiAction pageQuotaTap(int16_t, int16_t y, const NovaState& st) {
  if (y >= 60) {
    s_syncPending = true;
    s_syncStartMs = st.tel.nowMs;
    s_syncGen = st.quota.gen;
    // 值班簿的扫光从点按这一帧开始（稿子 syncAt = performance.now()）。
    // 只有值班簿吃这条状态机，老主题别跟着每 650ms 多一次整帧重绘。
    if (ui::isClaudeTheme()) {
      s_sweepStartMs = st.tel.nowMs;
      s_dmgSweep = -10.0f;
    }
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
  if (s_sweepStartMs == 0 || st.tel.nowMs < s_sweepStartMs) return false;
  return (st.tel.nowMs - s_sweepStartMs) < kQuoSweepMs;
}

// 性能记录专用入口：把扫光重置到「现在」，让 650ms 的动画在测量窗口里重复出现。
// 只动本页的扫光起点，不产生 UiAction、不碰 MQTT、不改任何数据。
void pageQuotaDebugSweep(uint32_t nowMs) {
  if (!ui::isClaudeTheme()) return;
  s_sweepStartMs = nowMs;
  s_dmgSweep = -10.0f;
}

// 增量表：扫光只改「命中格」的填充/描边，把上一帧与本帧两个命中窗口的并集按条报出来。
// 报得比实际宽一格是刻意的——每格 13px，多推 15px 比漏推一格便宜（漏推会留在屏上）。
int pageQuotaDamage(const NovaState& st, ui::Rect* out, int maxRects) {
  if (!out || maxRects <= 0) return 0;
  const float now = quoSweep(st.tel.nowMs);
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
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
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
  if (ui::isClaudeTheme()) {
    // 值班簿的卡没有外框，命中就按几何表来（顶栏/页脚不算）。
    const QuoGeom g = quoGeom(st);
    const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
    const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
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
  const int nShow = st.quota.nCards > 3 ? 3 : st.quota.nCards;
  for (int i = 0; i < nShow; i++) {
    ui::Rect r{ 20, cardY(i, nShow), 328, 112 };
    if (r.contains(x, y)) {
      *out = r;
      return true;
    }
  }
  return false;
}

void pageQuotaOnExit() {
  s_syncPending = false;
  s_seenQuotaGen = 0;
  s_sweepStartMs = 0;
  s_dmgSweep = -10.0f;
}
