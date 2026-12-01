#include "ui/themes/home_shared.h"
#include "ui/themes/theme_ops.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

namespace ui::themes {

using namespace ui::themes::home_shared;

namespace {

// ── 值班簿（CLAUDE）主屏 ──────────────────────────────────────────────
// 真值：design-preview/home.html（L 块 + drawHome / drawStage / drawLedger / drawSession）。
// 编排（漫游、点按池、挤压、nva）完全复用 OCEAN 那套，只换绘制与坐标：
// 舞台 76..296、账本 316/352、发丝线 364/416、会话 ❯ 行 384/406、页脚 433/440。
namespace hc = ui::claude;

struct HcDust {
  float    x, y, vx, vy;
  uint32_t t0;
  bool     live;
};

HcDust   s_hcDust[6];
bool     s_hcWasWalking = false;
uint32_t s_hcRng = 0x9E3779B9u;
uint32_t s_hcDecisionUntil = 0;   // 审批结论回执的显示截止
uint8_t  s_hcDecisionKind  = 0;   // 0=ok 1=warn 2=dim
const char* s_hcDecisionText = "";

inline uint16_t hcBlendOnBg(uint16_t col, float a) {
  if (a >= 1.0f) return col;
  if (a <= 0.0f) return hc::T().bg;
  return ui::blend565(hc::T().bg, col, (uint8_t)lroundf(a * 255.0f));
}

inline uint32_t hcNextRand() {
  uint32_t v = s_hcRng ? s_hcRng : 0x9E3779B9u;
  v ^= v << 13;
  v ^= v >> 17;
  v ^= v << 5;
  s_hcRng = v;
  return v;
}

inline float hcRand01() { return (float)(hcNextRand() & 0xFFFFu) / 65535.0f; }

void hcSpawnDust(float cx, float groundY, uint32_t nowMs) {
  for (int k = 0; k < 4; k++) {
    int slot = -1;
    for (int i = 0; i < 6; i++) {
      if (!s_hcDust[i].live) { slot = i; break; }
    }
    if (slot < 0) slot = k;
    HcDust& d = s_hcDust[slot];
    d.x  = cx + (hcRand01() * 26.0f - 13.0f);
    d.y  = groundY - 1.0f;
    d.vx = (hcRand01() - 0.5f) * 2.2f;
    d.vy = -hcRand01() * 1.4f - 0.5f;
    d.t0 = nowMs;
    d.live = true;
  }
}

// 眉标：状态词 + 中文 + 右侧备注（稿子里 standby/active/wait 三态；
// 固件多出的 error / local 两态沿用同一套排版）。
void hcDrawHead(NovaCanvas& c, const NovaState& st, uint32_t nowMs, int16_t ox, int16_t oy) {
  const hc::Palette& T = hc::T();
  const bool wait = (st.live.wait > 0);
  const bool run = (st.live.run > 0);
  const bool offline = !(st.net.wifiConnected && st.net.mqttConnected);

  const char* tag = "STANDBY";
  const char* zh = "待机陪伴中";
  const char* note = "本地";
  uint16_t col = T.accent;
  bool warnMark = false;
  if (wait) {
    tag = "WAIT"; zh = "等待确认"; note = ""; col = T.warn; warnMark = true;
  } else if (run) {
    tag = "ACTIVE"; zh = "敲码中"; note = st.live.activeModel; col = T.ok;
  } else if (st.live.turnError) {
    tag = "ERROR"; zh = "上轮异常"; note = ""; col = T.danger; warnMark = true;
  } else if (offline) {
    tag = "LOCAL"; zh = "本地陪伴中"; note = "离线"; col = T.accent; warnMark = true;
  }

  // 呼吸/心跳：active 缓慢呼吸、wait 心跳；都只在三角/星上，不闪文字。
  float alpha = 1.0f;
  if (warnMark) {
    alpha = 0.55f + 0.45f * fabsf(sinf((float)nowMs / 620.0f));
  } else if (run) {
    alpha = 0.72f + 0.28f * sinf((float)nowMs / 900.0f);
  }
  const uint16_t markCol = hcBlendOnBg(col, alpha);
  if (warnMark) {
    hc::warnTri(c, (int16_t)(hc::eyebrowStarX + ox), (int16_t)(hc::eyebrowStarY + oy),
                hc::eyebrowStarR, markCol);
  } else {
    hc::star(c, (int16_t)(hc::eyebrowStarX + ox), (int16_t)(hc::eyebrowStarY + oy),
             hc::eyebrowStarR, markCol);
  }
  int16_t x = (int16_t)(hc::eyebrowTextX + ox);
  ui::drawText(c, ui::fontAscii14(), x, (int16_t)(hc::eyebrowBase + oy), tag, col, T.bg);
  x = (int16_t)(x + ui::textAdvance(c, ui::fontAscii14(), tag) + hc::eyebrowSubGap);
  char zhBuf[48];
  snprintf(zhBuf, sizeof(zhBuf), "· %s", zh);
  ui::drawText(c, ui::fontCjk14(), x, (int16_t)(hc::eyebrowBase + oy), zhBuf, T.dim, T.bg);
  if (note && note[0]) {
    // 稿子是 din17：ASCII 走 Din、中文逐字回退到 Pf16，drawText 的 fallback 天然同义。
    // 备注必须按剩余宽度裁剪——真机模型名能长到 opencode-go/deepseek-v4.1-flash，
    // 不裁就会压在中文状态词上（真机截图抓到的）。
    const int16_t zhEnd = (int16_t)(x + ui::textAdvance(c, ui::fontCjk14(), zhBuf));
    const int16_t avail = (int16_t)(hc::X1 - (zhEnd + 8));
    if (avail > 24) {
      char nb[64];
      ui::fitUtf8Line(c, ui::fontAscii14(), note, avail, nb, sizeof(nb));
      hc::textRight(c, ui::fontAscii14(), (int16_t)(hc::X1 + ox), (int16_t)(hc::eyebrowBase + oy),
                    nb, T.muted, T.bg);
    }
  }
}

// 账本：运行 / 等待 / 会话 + 右侧 CTX 与 16 格 4px 砖条。
void hcDrawLedger(NovaCanvas& c, const NovaState& st, int16_t ox, int16_t oy) {
  const hc::Palette& T = hc::T();
  struct Col { int16_t x; const char* label; int val; uint16_t col; };
  const Col cols[3] = {
    { hc::X0,       "运行", st.live.run,  (st.live.run > 0)  ? T.ok   : T.muted },
    { (int16_t)(hc::X0 + 90),  "等待", st.live.wait, (st.live.wait > 0) ? T.warn : T.muted },
    { (int16_t)(hc::X0 + 180), "会话", st.live.sess, (st.live.sess > 0) ? T.ink  : T.muted },
  };
  for (int i = 0; i < 3; i++) {
    ui::drawText(c, ui::fontCjk14(), (int16_t)(cols[i].x + ox),
                 (int16_t)(hc::ledgerLabelBase + oy), cols[i].label, T.muted, T.bg);
    char num[8];
    snprintf(num, sizeof(num), "%d", cols[i].val);
    ui::drawText(c, ui::fontNum24(), (int16_t)(cols[i].x - 1 + ox),
                 (int16_t)(hc::ledgerNumBase + oy), num, cols[i].col, T.bg);
  }

  hc::textRight(c, ui::fontAscii14(), (int16_t)(hc::X1 + ox),
                (int16_t)(hc::ledgerLabelBase + oy), "CTX", T.muted, T.bg);
  const int ctx = (st.live.ctxPct < 0) ? 0 : (st.live.ctxPct > 100 ? 100 : st.live.ctxPct);
  char ctxNum[8];
  snprintf(ctxNum, sizeof(ctxNum), "%d", ctx);
  const uint16_t pctW = ui::textAdvance(c, ui::fontAscii14(), "%");
  hc::textRight(c, ui::fontAscii14(), (int16_t)(hc::X1 + ox),
                (int16_t)(hc::ledgerNumBase + oy), "%", T.muted, T.bg);
  hc::textRight(c, ui::fontNum24(), (int16_t)(hc::X1 - pctW - 2 + ox),
                (int16_t)(hc::ledgerNumBase + oy), ctxNum, T.ink, T.bg);

  // CTX 16 格：16×4 + 15×1 = 79px，贴 rule1 上方 5px。
  const uint16_t fill = (st.live.ctxPct >= 80) ? T.danger : (st.live.ctxPct >= 60 ? T.warn : T.ok);
  const int16_t barW = 16 * 4 + 15;
  const int16_t barX = (int16_t)(hc::X1 - barW + ox);
  const int16_t barY = (int16_t)(hc::rule1 - 5 + oy);
  const int on = (int)lroundf((float)ctx / 100.0f * 16.0f);
  for (int i = 0; i < 16; i++) {
    c.fillRect((int16_t)(barX + i * 5), barY, 4, 4, (i < on) ? fill : T.line2);
  }
}

// 会话条：标题 + ❯ 工具 + 当前动作。
void hcDrawSession(NovaCanvas& c, const NovaState& st, const NovaSettings& cfg,
                   uint32_t nowMs, int16_t ox, int16_t oy) {
  const hc::Palette& T = hc::T();

  char titleBuf[64];
  const char* title = st.live.sessTitle[0] ? st.live.sessTitle : "空闲中";
  ui::fitUtf8Line(c, ui::fontCjk14(), title, (int16_t)(hc::X1 - hc::X0), titleBuf, sizeof(titleBuf));
  ui::drawText(c, ui::fontCjk14(), (int16_t)(hc::X0 + ox), (int16_t)(hc::sessTitleBase + oy),
               titleBuf, T.ink, T.bg);

  // 回执优先：审批结论在会话行显示 1.6s（审批页会立刻关掉，回执只能落在这里）。
  const bool showDecision = (s_hcDecisionUntil != 0 && (int32_t)(s_hcDecisionUntil - nowMs) > 0);
  if (showDecision) {
    const uint16_t dcol = (s_hcDecisionKind == 0) ? T.ok : (s_hcDecisionKind == 1 ? T.warn : T.dim);
    hc::elbow(c, (int16_t)(hc::X0 + ox), (int16_t)(hc::sessMsgBase - 10 + oy), 9, dcol);
    char buf[64];
    ui::fitUtf8Line(c, ui::fontCjk14(), s_hcDecisionText, (int16_t)(hc::X1 - hc::X0 - 14),
                    buf, sizeof(buf));
    ui::drawText(c, ui::fontCjk14(), (int16_t)(hc::X0 + 12 + ox),
                 (int16_t)(hc::sessMsgBase + oy), buf, dcol, T.bg);
    return;
  }

  hc::caret(c, (int16_t)(hc::X0 + ox), (int16_t)(hc::sessMsgBase - 5 + oy), 4, T.accentInk);
  char tool[24] = "NOVA";
  if (st.live.lastTool[0]) {
    size_t k = 0;
    for (; st.live.lastTool[k] && k + 1 < sizeof(tool); k++) {
      const char ch = st.live.lastTool[k];
      tool[k] = (ch >= 'a' && ch <= 'z') ? (char)(ch - 32) : ch;
    }
    tool[k] = '\0';
  }
  int16_t x = (int16_t)(hc::X0 + 9 + ox);
  ui::drawText(c, ui::fontAscii14(), x, (int16_t)(hc::sessMsgBase + oy), tool, T.accentInk, T.bg);
  x = (int16_t)(x + ui::textAdvance(c, ui::fontAscii14(), tool) + 8);

  const char* msg = st.live.msg[0] ? st.live.msg : pet::profile(cfg.petKind).tapHint;
  const int16_t avail = (int16_t)(hc::X1 + ox - x);
  if (avail > 20) {
    char buf[96];
    ui::fitUtf8Line(c, ui::fontCjk14(), msg, avail, buf, sizeof(buf));
    ui::drawText(c, ui::fontCjk14(), x, (int16_t)(hc::sessMsgBase + oy), buf,
                 st.live.turnError ? T.danger : T.dim, T.bg);
  }
}

// 舞台：地面线 + 两端标尺 + 环绕粒子 + 微星 + 尘土 + 宠物本体。
// 只允许在返回的脏矩形里落笔（真机靠它局部推屏）。
void hcDrawStage(NovaCanvas& c, const NovaState& st, const NovaSettings& cfg, uint32_t frame,
                 int16_t* outDx, int16_t* outDy, int16_t* outDw, int16_t* outDh) {
  HomeState& hs = homeState();
  pageHomeTick(st, cfg, frame, hs.idleResting);

  const hc::Palette& T = hc::T();
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  const int16_t cx = (int16_t)(hs.petX + 0.5f) + ox;
  const int16_t groundY = (int16_t)(hc::ground + oy);

  const float diff = hs.targetX - hs.petX;
  const bool walking = (diff < -1.2f || diff > 1.2f);
  if (s_hcWasWalking && !walking) hcSpawnDust((float)(hs.petX + 0.5f), (float)groundY, st.tel.nowMs);
  s_hcWasWalking = walking;
  const int16_t hop = walking ? (int16_t)(fabsf(sinf(frame * 0.28f)) * 2.0f) : 0;
  const int16_t bob = waitBobPx(st, walking);
  const int16_t bottomY = (int16_t)(groundY - hop - bob);

  const int16_t sprW = nvaFrameWidth();
  const int16_t sprH = nvaFrameHeight();
  int16_t halfW = (int16_t)(sprW / 2 + 12);
  if (halfW < 88) halfW = 88;
  int16_t curX0 = (int16_t)(cx - halfW);
  int16_t curX1 = (int16_t)(cx + halfW);
  int16_t curY0 = (int16_t)(bottomY - sprH - 14);
  int16_t curY1 = groundY;   // 下沿开区间止于地平线：地平线归 chrome，局部重绘不许碰

  if (curX0 < 0) curX0 = 0;
  if (curX1 > UI_W) curX1 = UI_W;
  if (curY0 < hc::stageTop) curY0 = hc::stageTop;
  if (curY1 > groundY) curY1 = groundY;

  const int16_t uX0 = hs.hasPrevBox ? (curX0 < hs.prevX0 ? curX0 : hs.prevX0) : 0;
  const int16_t uY0 = hs.hasPrevBox ? (curY0 < hs.prevY0 ? curY0 : hs.prevY0) : hc::stageTop;
  const int16_t uX1 = hs.hasPrevBox ? (curX1 > hs.prevX1 ? curX1 : hs.prevX1) : UI_W;
  const int16_t uY1 = hs.hasPrevBox ? (curY1 > hs.prevY1 ? curY1 : hs.prevY1) : groundY;

  hs.prevX0 = curX0; hs.prevY0 = curY0; hs.prevX1 = curX1; hs.prevY1 = curY1;
  hs.hasPrevBox = true;

  c.fillRect(uX0, uY0, (int16_t)(uX1 - uX0), (int16_t)(uY1 - uY0), T.bg);

  const float tSec = (float)st.tel.nowMs * 0.001f;
  const bool busy = (st.live.run > 0 || st.live.wait > 0);
  const uint16_t sCol = (st.live.wait > 0) ? T.warn : (busy ? T.ok : T.accent);

  // 环绕粒子：3 颗，半径 76，纵幅 36（稿子 drawStage 的 aura）。
  for (int i = 0; i < 3; i++) {
    const float a = tSec * (busy ? 1.25f : 0.65f) + (float)i * 2.0944f;
    const int16_t px = (int16_t)((float)cx + cosf(a) * 76.0f);
    const int16_t py = (int16_t)((float)(groundY - 88) + sinf(a * 1.15f) * 36.0f);
    const float al = 0.24f + 0.28f * (0.5f + 0.5f * cosf(a * 1.7f + (float)i));
    if (px < curX0 + 2 || px > curX1 - 2 || py < curY0 + 2 || py > curY1 - 2) continue;
    ui::aaFillCircle(c, px, py, (i == 0) ? 2 : 1, hcBlendOnBg(sCol, al));
  }

  // 微星：点按本体时头顶闪一下（复用现有帧计数）。
  if (hs.sparkFrames > 0) {
    const float prog = 1.0f - (float)hs.sparkFrames / 24.0f;
    const int16_t sx = (int16_t)((float)cx + 48.0f);
    const int16_t sy = (int16_t)((float)(groundY - 104) - (1.0f - prog) * 8.0f);
    if (sx >= curX0 + 3 && sx <= curX1 - 3 && sy >= curY0 + 3 && sy <= curY1 - 3) {
      hc::star(c, sx, sy, 4, hcBlendOnBg(T.accent, prog > 0.35f ? 1.0f : prog / 0.35f));
    }
    hs.sparkFrames--;
  }

  // 宠物本体：nva 帧 + 挤压。
  const NvaAnimKey activeState = nvaActiveState();
  const bool flipX = hs.facingRight && spriteAllowsMirror(activeState, cfg.petKind);
  const float squashY = calcSquashScaleY(st.tel.nowMs);
  if (!nvaDraw(c, cx, bottomY, flipX, squashY)) {
    ui::aaFillCircle(c, cx, (int16_t)(bottomY - 76), 36, hcBlendOnBg(sCol, 0.5f));
  }

  // 熟睡：头顶 Zzz（严格包在脏框里）。
  if (activeState == NvaAnimKey::SLEEP) {
    const float dir = flipX ? -1.0f : 1.0f;
    for (int i = 0; i < 3; i++) {
      const float u = fmodf((float)frame * 0.022f + (float)i * 0.333f, 1.0f);
      float env = (u < 0.25f) ? (u / 0.25f) : (1.0f - (u - 0.25f) / 0.75f);
      if (env < 0.08f) continue;
      const uint8_t alpha = (uint8_t)(env * 210.0f);
      const uint16_t zCol = ui::blend565(T.bg, T.accent, alpha);
      const int16_t zx = (int16_t)((float)cx + dir * (28.0f + u * 24.0f + sinf(u * 6.283f) * 3.0f))
                         - (flipX ? 10 : 0);
      const int16_t zy = (int16_t)((float)(bottomY - 116) - u * 34.0f);
      if (zx < curX0 + 2 || zx + 14 > curX1 - 2) continue;
      if (zy - 16 < curY0 + 2 || zy + 2 > curY1 - 2) continue;
      ui::drawText(c, ui::fontAscii14(), zx, zy, (u > 0.55f) ? "Z" : "z", zCol, T.bg);
    }
  }

  // 落地尘土：2x2，340ms 淡出。
  for (int i = 0; i < 6; i++) {
    HcDust& d = s_hcDust[i];
    if (!d.live) continue;
    const uint32_t age = (uint32_t)(st.tel.nowMs - d.t0);
    if (age > 340u) { d.live = false; continue; }
    const float f = (float)age / 16.7f;
    const float a = 1.0f - (float)age / 340.0f;
    const int16_t px = (int16_t)lroundf(d.x + d.vx * f);
    const int16_t py = (int16_t)lroundf(d.y + d.vy * f + 0.08f * f * f);
    if (px < curX0 || px + 2 > curX1 || py < curY0 || py + 2 > curY1) continue;
    c.fillRect(px, py, 2, 2, hcBlendOnBg(T.accent, a));
  }

  if (outDx) *outDx = uX0;
  if (outDy) *outDy = uY0;
  if (outDw) *outDw = (int16_t)(uX1 - uX0);
  if (outDh) *outDh = (int16_t)(uY1 - uY0);
}

void drawHomeClaude(NovaCanvas& c, const NovaState& st, const NovaSettings& cfg, uint32_t frame) {
  HomeState& hs = homeState();
  const hc::Palette& T = hc::T();
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  c.fillRect(0, 0, UI_W, UI_H, T.bg);
  hc::topBar(c, st);
  hcDrawHead(c, st, st.tel.nowMs, ox, oy);

  // 地平线 + 两端 3px 标尺脚标：静态 chrome，局部重绘永远不碰它。
  hc::hline(c, (int16_t)(hc::X0 + ox), (int16_t)(hc::ground + oy),
            (int16_t)(hc::X1 - hc::X0), T.line2);
  hc::vline(c, (int16_t)(hc::X0 + ox), (int16_t)(hc::ground - 3 + oy), 4, T.line2);
  hc::vline(c, (int16_t)(hc::X1 - 1 + ox), (int16_t)(hc::ground - 3 + oy), 4, T.line2);

  hs.hasPrevBox = false;
  hcDrawStage(c, st, cfg, frame, nullptr, nullptr, nullptr, nullptr);

  hcDrawLedger(c, st, ox, oy);
  hc::hline(c, (int16_t)(hc::X0 + ox), (int16_t)(hc::rule1 + oy),
            (int16_t)(hc::X1 - hc::X0), T.line);
  hcDrawSession(c, st, cfg, st.tel.nowMs, ox, oy);
  hc::hline(c, (int16_t)(hc::X0 + ox), (int16_t)(hc::rule2 + oy),
            (int16_t)(hc::X1 - hc::X0), T.line);
  hc::footer(c, 1, 6, hc::sigForPet(cfg.petKind), ox, oy);

  // 异常详情浮层：码头会话列表在值班簿里不画（账本只留计数），但这张卡还能用。
  if (st.live.dockExpanded && st.live.turnError && st.live.errMsg[0]) {
    drawDockDetail(c, st);
  }
}

ui::Rect claudeDockHitRect(const NovaState& st) {
  return dockRect(st);
}

void claudeStageHitBounds(int16_t oy, int16_t* outTop, int16_t* outBot, int16_t* outPetTop) {
  *outTop = hc::stageTop;
  *outBot = hc::ground;
  *outPetTop = (int16_t)(hc::ground - nvaFrameHeight() - 4 + oy);
}

bool claudeTakeDecisionExpired(uint32_t nowMs) {
  if (s_hcDecisionUntil == 0 || (int32_t)(nowMs - s_hcDecisionUntil) < 0) return false;
  s_hcDecisionUntil = 0;
  s_hcDecisionText = "";
  return true;
}

void claudeSetDecision(const char* text, uint8_t kind, uint32_t nowMs) {
  s_hcDecisionText = text ? text : "";
  s_hcDecisionKind = kind;
  s_hcDecisionUntil = (text && text[0]) ? (nowMs + 2200u) : 0u;
}

void claudeOnThemeChange() {
  s_hcWasWalking = false;
  s_hcDecisionUntil = 0;
  for (int i = 0; i < 6; i++) s_hcDust[i].live = false;
}

const HomeOps kClaudeHomeOps = {
  drawHomeClaude,
  hcDrawStage,
  claudeDockHitRect,
  claudeStageHitBounds,
  claudeSetDecision,
  claudeTakeDecisionExpired,
  claudeOnThemeChange,
};

}  // namespace

const HomeOps& homeOpsClaude() { return kClaudeHomeOps; }

}  // namespace ui::themes
