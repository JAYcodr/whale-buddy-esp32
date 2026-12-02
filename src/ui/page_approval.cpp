#include "ui/pages.h"
#include "ui/theme.h"
#include "ui/tide_palette.h"
#include <stdio.h>
#include <string.h>

namespace {
// ── 原版（OCEAN）矩形 ────────────────────────────────────────────────
constexpr ui::Rect BTN_DENY { 36, 302, 140, 52 };
constexpr ui::Rect BTN_ALLOW{ 192, 302, 140, 52 };
constexpr ui::Rect BTN_TO_PC{ 36, 366, 296, 44 };

constexpr int16_t kBarX   = 36;
constexpr int16_t kBarY   = 92;
constexpr int16_t kBarW   = 296;
constexpr int16_t kBarH   = 8;
constexpr int16_t kBarRad = kBarH / 2;

struct ApprovalTiming {
  uint32_t rem;
  uint32_t ttl;
  bool     urgent;
  uint16_t frameCol;
};

ApprovalTiming computeTiming(const NovaState& st, uint32_t nowMs) {
  uint32_t elapsed = (nowMs >= st.approval.arrivedMs) ? (nowMs - st.approval.arrivedMs) : 0;
  uint32_t ttl = st.approval.ttlMs ? st.approval.ttlMs : 15000u;
  uint32_t rem = (elapsed >= ttl) ? 0 : (ttl - elapsed);
  bool urgent = (rem <= 3000u);
  uint16_t frameCol = ui::COL_AMBER;
  if (urgent) {
    // 2Hz breathing (500ms period) between COL_RED and a muted card-blended red.
    uint32_t ph = nowMs % 500u;
    uint8_t t = (ph < 250u) ? (uint8_t)(ph * 255u / 250u)
                            : (uint8_t)((500u - ph) * 255u / 250u);
    frameCol = ui::blend565(ui::COL_RED, ui::blend565(ui::COL_RED, ui::COL_CARD, 128), t);
  }
  return ApprovalTiming{ rem, ttl, urgent, frameCol };
}

// 值班簿热区（实现在文件末尾的 CLAUDE 段，这里是前置声明）
inline ui::Rect claudeDenyRect();
inline ui::Rect claudeAllowRect();
inline ui::Rect claudeAltRect();
inline ui::Rect claudeBarRect();

// ── 主题感知热区：Draw / Tap / HitRect / BarRect 四处共用同一组 helper ──
inline ui::Rect btnDenyRect() {
  if (ui::isClaudeTheme()) return claudeDenyRect();
  return ui::isTideTheme() ? ui::Rect{ 18, 366, 184, 54 }
                           : BTN_DENY;
}
inline ui::Rect btnAllowRect() {
  if (ui::isClaudeTheme()) return claudeAllowRect();
  return ui::isTideTheme() ? ui::Rect{ 212, 366, 138, 54 }
                           : BTN_ALLOW;
}
inline ui::Rect btnToPcRect() {
  if (ui::isClaudeTheme()) return claudeAltRect();
  return ui::isTideTheme() ? ui::Rect{ 18, 318, 332, 38 }
                           : BTN_TO_PC;
}
inline ui::Rect barRectActive() {
  if (ui::isClaudeTheme()) return claudeBarRect();
  return ui::isTideTheme() ? ui::Rect{ 18, 12, UI_W - 36, 5 }
                           : ui::Rect{ kBarX, kBarY, kBarW, kBarH };
}

// 潮汐版整页绘制（Carbon 终审打磨版）；逻辑坐标 + burnOffset（§6.2-4）。
void drawApprovalTide(NovaCanvas& c, const NovaState& st, uint32_t nowMs) {
  using namespace ui::tide;
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  c.fillScreen(BG_CRIMSON);
  pageApprovalDrawBar(c, st, nowMs);

  // 顶行提示（避开 AMOLED 硬件圆角）
  ui::drawText(c, ui::fontAscii14(), (int16_t)(18 + ox), (int16_t)(36 + oy),
               "STOP // INTERCEPT", WHITE, BG_CRIMSON);
  ui::drawTextRight(c, ui::fontCjk14(), (int16_t)(UI_W - 18 + ox), (int16_t)(36 + oy),
                    "超时自动拒", dimOn(BG_CRIMSON), BG_CRIMSON);

  // 超大倒计时数字（fontNum92 压迫感）+ 右侧工具名与提示
  ApprovalTiming t = computeTiming(st, nowMs);
  char secNum[12];
  snprintf(secNum, sizeof(secNum), "%u", (unsigned)((t.rem + 999) / 1000));
  ui::drawText(c, ui::fontNum92(), (int16_t)(18 + ox), (int16_t)(114 + oy),
               secNum, WHITE, BG_CRIMSON);
  {
    ui::TextMetrics sm = ui::measureText(c, ui::fontNum92(), secNum);
    ui::drawText(c, ui::fontAscii18(), (int16_t)(18 + ox + sm.w + 4), (int16_t)(112 + oy), "s",
                 dimOn(BG_CRIMSON), BG_CRIMSON);
  }

  char toolLine[40];
  snprintf(toolLine, sizeof(toolLine), "工具 · %s", st.approval.tool[0] ? st.approval.tool : "Tool");
  ui::drawTextRight(c, ui::fontCjk16(), (int16_t)(UI_W - 18 + ox), (int16_t)(80 + oy),
                    toolLine, WHITE, BG_CRIMSON);
  ui::drawTextRight(c, ui::fontCjk14(), (int16_t)(UI_W - 18 + ox), (int16_t)(106 + oy),
                    "危险操作待确认", dimOn(BG_CRIMSON), BG_CRIMSON);

  // 中部纯黑高对比命令盒（0px 圆角，左 4px 纯白竖标 + 内部分割线）
  c.fillRect((int16_t)(18 + ox), (int16_t)(130 + oy), UI_W - 36, 176, SURF_DARK);
  c.fillRect((int16_t)(18 + ox), (int16_t)(130 + oy), 4, 176, WHITE);
  ui::drawText(c, ui::fontAscii14(), (int16_t)(34 + ox), (int16_t)(155 + oy),
               "TOOL // COMMAND", rgb565(255, 118, 132), SURF_DARK);
  c.fillRect((int16_t)(34 + ox), (int16_t)(165 + oy), UI_W - 68, 1, rgb565(56, 26, 32));
  const char* reason = st.approval.reason[0] ? st.approval.reason : "DSH 请求执行该操作";
  ui::drawWrappedUtf8(c, ui::fontCjk16(), (int16_t)(34 + ox), (int16_t)(194 + oy),
                      UI_W - 68, 28, 4, reason, WHITE, SURF_DARK);

  // 次要操作：转电脑端处理（细白框）
  const ui::Rect basePc = btnToPcRect();
  const ui::Rect rPc{ (int16_t)(basePc.x + ox), (int16_t)(basePc.y + oy), basePc.w, basePc.h };
  c.drawRect(rPc.x, rPc.y, rPc.w, rPc.h, CRIM_LINE);
  ui::drawTextCenteredInRect(c, ui::fontCjk14(), rPc, "转电脑端处理", WHITE, BG_CRIMSON);

  // 主操作：左纯白实心「拒绝拦截」（面积更大最防误触），右 2px 白描边「批准执行」
  const ui::Rect baseDeny = btnDenyRect();
  const ui::Rect rDeny{ (int16_t)(baseDeny.x + ox), (int16_t)(baseDeny.y + oy), baseDeny.w, baseDeny.h };
  c.fillRect(rDeny.x, rDeny.y, rDeny.w, rDeny.h, WHITE);
  ui::drawTextCenteredInRect(c, ui::fontCjk16(), rDeny, "拒绝拦截", BG_CRIMSON, WHITE);

  const ui::Rect baseAllow = btnAllowRect();
  const ui::Rect rAllow{ (int16_t)(baseAllow.x + ox), (int16_t)(baseAllow.y + oy), baseAllow.w, baseAllow.h };
  c.drawRect(rAllow.x, rAllow.y, rAllow.w, rAllow.h, WHITE);
  c.drawRect(rAllow.x + 1, rAllow.y + 1, rAllow.w - 2, rAllow.h - 2, WHITE);
  ui::drawTextCenteredInRect(c, ui::fontCjk16(), rAllow, "批准执行", WHITE, BG_CRIMSON);
}

// ── 值班簿（CLAUDE）审批接管态 ────────────────────────────────────────
// 真值：design-preview/home.html 的 drawApproval（cmdTop 80 / cmdBottom 292 /
// btnY 302 / altBase 372 / foldRule 384）。常态琥珀，最后 5s 转红 + 2Hz 心跳。
// 稿子里的「人话摘要」宿主没下发，这行改成会话上下文，不编造后果。
namespace ca = ui::claude;

constexpr uint32_t kClaudeUrgentMs = 5000u;

struct ClaudeTiming {
  uint32_t rem;
  uint32_t ttl;
  bool     urgent;
};

ClaudeTiming claudeTiming(const NovaState& st, uint32_t nowMs) {
  const uint32_t elapsed = (nowMs >= st.approval.arrivedMs) ? (nowMs - st.approval.arrivedMs) : 0;
  const uint32_t ttl = st.approval.ttlMs ? st.approval.ttlMs : 15000u;
  const uint32_t rem = (elapsed >= ttl) ? 0 : (ttl - elapsed);
  return ClaudeTiming{ rem, ttl, rem <= kClaudeUrgentMs };
}

// 倒计时 + 消耗条这一条带：它是审批页唯一每帧都在动的区域，
// pageApprovalDrawBar 每帧整带重画并只推这一块。
inline ui::Rect claudeBarRect() {
  return { (int16_t)(ca::X0 + 16), (int16_t)(ca::cmdCountBase - 22),
           (int16_t)(ca::X1 - ca::X0 - 32), 44 };
}

inline ui::Rect claudeDenyRect() {
  return { ca::X0, ca::btnY, ca::btnDenyW, ca::btnH };
}

inline ui::Rect claudeAllowRect() {
  return { (int16_t)(ca::X0 + ca::btnDenyW + ca::btnGap), ca::btnY, ca::btnAllowW, ca::btnH };
}

inline ui::Rect claudeAltRect() {
  return { ca::X0, (int16_t)(ca::altBase - 18), (int16_t)(ca::X1 - ca::X0), 28 };
}

// 工具名统一转大写再上屏（稿子里是 BASH / NOVA，宿主下发的是小写）。
void claudeToolUpper(const char* src, char* out, size_t cap) {
  if (!out || cap == 0) return;
  size_t k = 0;
  const char* s = (src && src[0]) ? src : "TOOL";
  for (; s[k] && k + 1 < cap; k++) {
    const char ch = s[k];
    out[k] = (ch >= 'a' && ch <= 'z') ? (char)(ch - 32) : ch;
  }
  out[k] = '\0';
}

void drawClaudeApprovalBar(NovaCanvas& c, const NovaState& st, uint32_t nowMs) {
  const ca::Palette& T = ca::T();
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  const ClaudeTiming t = claudeTiming(st, nowMs);
  const ui::Rect r = claudeBarRect();

  c.fillRect((int16_t)(r.x + ox), (int16_t)(r.y + oy), r.w, r.h, T.block);

  const uint16_t hintCol = t.urgent ? T.danger : T.onBlockDim;
  ui::drawText(c, ui::fontCjk14(), (int16_t)(ca::X0 + 16 + ox),
               (int16_t)(ca::cmdCountBase - 4 + oy),
               t.urgent ? "即将自动拒绝" : "超时自动拒绝", hintCol, T.block);

  const uint32_t sec = (t.rem + 999u) / 1000u;
  char secStr[8];
  snprintf(secStr, sizeof(secStr), "%u", (unsigned)sec);
  const uint16_t sw = ui::textAdvance(c, ui::fontAscii14(), "s");
  ca::textRight(c, ui::fontAscii14(), (int16_t)(ca::X1 - 16 + ox),
                (int16_t)(ca::cmdCountBase + oy), "s", hintCol, T.block);
  uint16_t numCol = t.urgent ? T.danger : T.onBlock;
  if (t.urgent) {
    const float pulse = 0.65f + 0.35f * fabsf(sinf((float)nowMs / 280.0f));
    numCol = ui::blend565(T.block, T.danger, (uint8_t)lroundf(pulse * 255.0f));
  }
  ca::textRight(c, ui::fontNum24(), (int16_t)(ca::X1 - 18 - sw + ox),
                (int16_t)(ca::cmdCountBase + oy), secStr, numCol, T.block);

  const int16_t barX = (int16_t)(ca::X0 + 16 + ox);
  const int16_t barY = (int16_t)(ca::cmdBarY + oy);
  const int16_t barW = (int16_t)(ca::X1 - ca::X0 - 32);
  c.fillRect(barX, barY, barW, ca::cmdBarH, T.blockLine);
  int16_t fw = (int16_t)(((uint64_t)barW * t.rem + t.ttl / 2) / t.ttl);
  if (fw > 0) c.fillRect(barX, barY, fw, ca::cmdBarH, t.urgent ? T.danger : T.warn);
}

void drawApprovalClaude(NovaCanvas& c, const NovaState& st, uint32_t nowMs) {
  const ca::Palette& T = ca::T();
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  const ClaudeTiming t = claudeTiming(st, nowMs);

  c.fillRect(0, 0, UI_W, UI_H, T.bg);
  ca::topBar(c, st);

  // 眉标：▲ WAIT · 等待确认 + 右侧「工具 BASH」
  const uint16_t sc = t.urgent ? T.danger : T.warn;
  const float pulse = 0.55f + 0.45f * fabsf(sinf((float)nowMs / (t.urgent ? 320.0f : 620.0f)));
  ca::warnTri(c, (int16_t)(ca::eyebrowStarX + ox), (int16_t)(ca::eyebrowStarY + oy),
              ca::eyebrowStarR, ui::blend565(T.bg, sc, (uint8_t)lroundf(pulse * 255.0f)));
  int16_t x = (int16_t)(ca::eyebrowTextX + ox);
  ui::drawText(c, ui::fontAscii14(), x, (int16_t)(ca::eyebrowBase + oy), "WAIT", sc, T.bg);
  x = (int16_t)(x + ui::textAdvance(c, ui::fontAscii14(), "WAIT") + ca::eyebrowSubGap);
  ui::drawText(c, ui::fontCjk14(), x, (int16_t)(ca::eyebrowBase + oy), "· 等待确认", T.dim, T.bg);

  char tool[24];
  claudeToolUpper(st.approval.tool, tool, sizeof(tool));
  const uint16_t tw = ui::textAdvance(c, ui::fontAscii14(), tool);
  ca::textRight(c, ui::fontAscii14(), (int16_t)(ca::X1 + ox),
                (int16_t)(ca::eyebrowBase + oy), tool, T.dim, T.bg);
  ca::textRight(c, ui::fontCjk14(), (int16_t)(ca::X1 - tw - 6 + ox),
                (int16_t)(ca::eyebrowBase + oy), "工具", T.muted, T.bg);

  // 命令块：3px 危险色左栏 + TOOL // 工具名 + 高危命令 + 发丝线 + 命令 + 上下文
  const int16_t blkX = (int16_t)(ca::X0 + ox);
  const int16_t blkY = (int16_t)(ca::cmdTop + oy);
  const int16_t blkW = (int16_t)(ca::X1 - ca::X0);
  const int16_t blkH = (int16_t)(ca::cmdBottom - ca::cmdTop);
  c.fillRect(blkX, blkY, blkW, blkH, T.block);
  c.fillRect(blkX, blkY, 3, blkH, T.danger);

  char label[48];
  snprintf(label, sizeof(label), "TOOL // %s", tool);
  ui::drawText(c, ui::fontAscii14(), (int16_t)(blkX + 16), (int16_t)(ca::cmdLabelBase + oy),
               label, T.danger, T.block);
  ca::textRight(c, ui::fontCjk14(), (int16_t)(ca::X1 - 16 + ox),
                (int16_t)(ca::cmdLabelBase + oy), "高危命令", T.danger, T.block);
  ca::hline(c, (int16_t)(blkX + 16), (int16_t)(ca::cmdInnerRule + oy),
            (int16_t)(blkW - 32), T.blockLine);

  const char* cmd = st.approval.reason[0] ? st.approval.reason : "DSH 请求执行该操作";
  const int lines = ui::drawWrappedUtf8(c, ui::fontNum24(), (int16_t)(blkX + 16),
                                        (int16_t)(ca::cmdLineBase[0] + oy),
                                        (int16_t)(blkW - 32), 34, 2, cmd, T.onBlock, T.block);
  const int16_t humanBase = (lines > 1) ? (int16_t)(ca::cmdHumanBase - 30 + oy)
                                        : (int16_t)(ca::cmdHumanBase + oy);
  if (st.live.sessTitle[0]) {
    ca::elbow(c, (int16_t)(blkX + 16), (int16_t)(humanBase - 10), 8, T.onBlockDim);
    char raw[96];
    char human[96];
    snprintf(raw, sizeof(raw), "会话 %s", st.live.sessTitle);
    ui::fitUtf8Line(c, ui::fontCjk14(), raw, (int16_t)(blkW - 44), human, sizeof(human));
    ui::drawText(c, ui::fontCjk14(), (int16_t)(blkX + 28), humanBase, human, T.onBlockDim, T.block);
  }

  drawClaudeApprovalBar(c, st, nowMs);

  // 双键重量差：拒绝 174 实心（selBg 底），批准 142 描边。浅色下 selBg 是陶土不是黑块。
  const ui::Rect denyR = claudeDenyRect();
  c.fillRect((int16_t)(denyR.x + ox), (int16_t)(denyR.y + oy), denyR.w, denyR.h, T.selBg);
  ui::drawTextCenteredInRect(c, ui::fontCjk16(),
                             { (int16_t)(denyR.x + ox), (int16_t)(denyR.y + oy), denyR.w, denyR.h },
                             "拒绝拦截", T.selInk, T.selBg);

  const ui::Rect allowR = claudeAllowRect();
  ca::ghostBox(c, (int16_t)(allowR.x + ox), (int16_t)(allowR.y + oy), allowR.w, allowR.h, T.ink);
  ui::drawTextCenteredInRect(c, ui::fontCjk16(),
                             { (int16_t)(allowR.x + ox), (int16_t)(allowR.y + oy), allowR.w, allowR.h },
                             "批准执行", T.ink, T.bg);

  // 转电脑端处理：次级文字 + 极克制下划线
  const char* alt = "转电脑端处理";
  ui::drawTextCentered(c, ui::fontCjk14(), (int16_t)(ca::CX + ox),
                       (int16_t)(ca::altBase + oy), alt, T.dim, T.bg);
  const uint16_t aw = ui::textAdvance(c, ui::fontCjk14(), alt);
  ca::hline(c, (int16_t)(ca::CX - aw / 2 + ox), (int16_t)(ca::altBase + 4 + oy),
            (int16_t)aw, T.line2);

  // 折叠账本：一行注释，别抢决策区
  ca::hline(c, blkX, (int16_t)(ca::foldRule + oy), blkW, T.line);
  char fold[64];
  snprintf(fold, sizeof(fold), "运行 %u · 等待 %u · 会话 %u",
           (unsigned)st.live.run, (unsigned)st.live.wait, (unsigned)st.live.sess);
  ui::drawText(c, ui::fontCjk14(), blkX, (int16_t)(ca::foldBase + oy), fold, T.muted, T.bg);
  char ctxBuf[16];
  snprintf(ctxBuf, sizeof(ctxBuf), "CTX %d%%", (int)st.live.ctxPct);
  ca::textRight(c, ui::fontAscii14(), (int16_t)(ca::X1 + ox),
                (int16_t)(ca::foldBase + oy), ctxBuf, T.muted, T.bg);

  ca::footer(c, 1, 6, ca::sigForPet(settingsGet().petKind), ox, oy);
}


}  // namespace

void pageApprovalDrawBar(NovaCanvas& c, const NovaState& st, uint32_t nowMs) {
  if (ui::isClaudeTheme()) {
    drawClaudeApprovalBar(c, st, nowMs);
    return;
  }
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  ApprovalTiming t = computeTiming(st, nowMs);
  if (ui::isTideTheme()) {
    const ui::Rect base = barRectActive();
    const ui::Rect br{ (int16_t)(base.x + ox), (int16_t)(base.y + oy), base.w, base.h };
    const uint16_t track = ui::blend565(ui::tide::BG_CRIMSON, ui::tide::WHITE, 64);
    c.fillRect(br.x, br.y, br.w, br.h, track);
    int16_t fw = (int16_t)(((uint64_t)br.w * t.rem + t.ttl / 2) / t.ttl);
    if (fw > 0) c.fillRect(br.x, br.y, fw, br.h, ui::tide::WHITE);
    return;
  }

  // OCEAN：逻辑坐标 + burnOffset。
  const int16_t bx = (int16_t)(kBarX + ox);
  const int16_t by = (int16_t)(kBarY + oy);
  // Reset bar rect to card background before AA track/fill to avoid corner alpha buildup.
  c.fillRect(bx, by, kBarW, kBarH, ui::COL_CARD);
  ui::aaFillRoundRect(c, bx, by, kBarW, kBarH, kBarRad, ui::COL_TRACK, ui::COL_TRACK);

  int16_t fw = (int16_t)(((uint64_t)kBarW * t.rem + t.ttl / 2) / t.ttl);
  if (fw > 0) {
    if (fw < kBarH) fw = kBarH;
    if (fw > kBarW) fw = kBarW;
    ui::aaFillRoundRect(c, bx, by, fw, kBarH, kBarRad, t.frameCol, t.frameCol);
  }
}

void pageApprovalDraw(NovaCanvas& c, const NovaState& st, uint32_t nowMs) {
  if (ui::isClaudeTheme()) {
    drawApprovalClaude(c, st, nowMs);
    return;
  }
  if (ui::isTideTheme()) {
    drawApprovalTide(c, st, nowMs);
    return;
  }

  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  c.fillScreen(ui::COL_BG);

  ApprovalTiming t = computeTiming(st, nowMs);

  ui::drawCard(c, (int16_t)(20 + ox), (int16_t)(32 + oy), 328, 394, ui::COL_CARD, t.frameCol, 22);

  // Alert indicator & large numeric countdown
  ui::aaFillCircle(c, (int16_t)(42 + ox), (int16_t)(62 + oy), 5, t.frameCol);
  ui::drawText(c, ui::fontCjk16(), (int16_t)(56 + ox), (int16_t)(69 + oy),
               "请求工具确认", ui::COL_TEXT, ui::COL_CARD);

  char secStr[16];
  snprintf(secStr, sizeof(secStr), "%us", (unsigned)((t.rem + 999) / 1000));
  ui::drawTextRight(c, ui::fontNum24(), (int16_t)(330 + ox), (int16_t)(74 + oy),
                    secStr, t.frameCol, ui::COL_CARD);

  // Smooth countdown progress bar
  pageApprovalDrawBar(c, st, nowMs);

  // Tool header card
  ui::drawCard(c, (int16_t)(36 + ox), (int16_t)(112 + oy), 296, 46, ui::COL_CARD_HI, ui::COL_BORDER, 12);
  ui::aaFillRoundRect(c, (int16_t)(46 + ox), (int16_t)(122 + oy), 48, 26, 7,
                      rgb565(18, 44, 68), rgb565(18, 44, 68));
  ui::drawTextCenteredInRect(c, ui::fontCjk14(),
                             { (int16_t)(46 + ox), (int16_t)(122 + oy), 48, 26 },
                             "工具", ui::COL_ACCENT, rgb565(18, 44, 68));

  char toolBuf[48];
  ui::fitUtf8Line(c, ui::fontAscii18(), st.approval.tool[0] ? st.approval.tool : "Tool", 216, toolBuf, sizeof(toolBuf));
  ui::drawText(c, ui::fontAscii18(), (int16_t)(104 + ox), (int16_t)(143 + oy),
               toolBuf, ui::COL_TEXT, ui::COL_CARD_HI);

  // Multi-line reason box (UTF-8 safe wrap)
  ui::drawCard(c, (int16_t)(36 + ox), (int16_t)(168 + oy), 296, 122, rgb565(8, 12, 20), ui::COL_BORDER, 12);
  const char* reason = st.approval.reason[0] ? st.approval.reason : "DSH 请求执行该操作";
  ui::drawWrappedUtf8(c, ui::fontCjk14(), (int16_t)(48 + ox), (int16_t)(195 + oy),
                      272, 24, 4, reason, ui::COL_TEXT, rgb565(8, 12, 20));

  // Deny / Allow primary buttons
  const uint16_t denyBg = rgb565(46, 14, 22);
  const ui::Rect rDeny{ (int16_t)(BTN_DENY.x + ox), (int16_t)(BTN_DENY.y + oy), BTN_DENY.w, BTN_DENY.h };
  const ui::Rect rAllow{ (int16_t)(BTN_ALLOW.x + ox), (int16_t)(BTN_ALLOW.y + oy), BTN_ALLOW.w, BTN_ALLOW.h };
  const ui::Rect rPc{ (int16_t)(BTN_TO_PC.x + ox), (int16_t)(BTN_TO_PC.y + oy), BTN_TO_PC.w, BTN_TO_PC.h };
  ui::aaFillRoundRect(c, rDeny.x, rDeny.y, rDeny.w, rDeny.h, 14, denyBg, ui::COL_RED);
  ui::drawTextCenteredInRect(c, ui::fontCjk16(), rDeny, "拒绝", ui::COL_RED, denyBg);

  ui::drawButton(c, rAllow, "批准执行", true, ui::COL_MINT, ui::fontCjk16());

  // Secondary action: handle on desktop
  ui::drawButton(c, rPc, "转电脑端处理", false, ui::COL_DIM, ui::fontCjk14());
}

// Draw / Tap / HitRect / BarRect 共用 burnOffset（§6.2-4）。
static void approvalBurn(const NovaState& st, int16_t* ox, int16_t* oy) {
  *ox = ui::burnOffsetX(st.tel.burnInStep);
  *oy = ui::burnOffsetY(st.tel.burnInStep);
}

static ui::Rect approvalShift(ui::Rect r, int16_t ox, int16_t oy) {
  return { (int16_t)(r.x + ox), (int16_t)(r.y + oy), r.w, r.h };
}

UiAction pageApprovalTap(int16_t x, int16_t y, const NovaState& st) {
  int16_t ox = 0, oy = 0;
  approvalBurn(st, &ox, &oy);
  x = (int16_t)(x - ox);
  y = (int16_t)(y - oy);
  const ui::Rect rAllow = btnAllowRect();
  const ui::Rect rDeny  = btnDenyRect();
  const ui::Rect rPc    = btnToPcRect();
  if (rAllow.contains(x, y)) return UiAction{ UiAction::APPROVE, 0 };
  if (rDeny.contains(x, y))  return UiAction{ UiAction::DENY, 0 };
  if (rPc.contains(x, y))    return UiAction{ UiAction::TO_PC, 0 };
  return UiAction{};
}

bool pageApprovalHitRect(int16_t x, int16_t y, const NovaState& st, const NovaSettings&, ui::Rect* out) {
  if (!out) return false;
  int16_t ox = 0, oy = 0;
  approvalBurn(st, &ox, &oy);
  const int16_t lx = (int16_t)(x - ox);
  const int16_t ly = (int16_t)(y - oy);
  const ui::Rect rAllow = btnAllowRect();
  const ui::Rect rDeny  = btnDenyRect();
  const ui::Rect rPc    = btnToPcRect();
  if (rAllow.contains(lx, ly)) { *out = approvalShift(rAllow, ox, oy); return true; }
  if (rDeny.contains(lx, ly))  { *out = approvalShift(rDeny, ox, oy);  return true; }
  if (rPc.contains(lx, ly))    { *out = approvalShift(rPc, ox, oy);    return true; }
  return false;
}

ui::Rect pageApprovalBarRect(const NovaState& st) {
  int16_t ox = 0, oy = 0;
  approvalBurn(st, &ox, &oy);
  return approvalShift(barRectActive(), ox, oy);
}
