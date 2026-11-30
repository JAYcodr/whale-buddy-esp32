#include "ui/pages.h"
#include "ui/theme.h"
#include <stdio.h>
#include <string.h>

namespace {

// 值班簿热区（实现在下面的 CLAUDE 段，这里是前置声明）：Draw / Tap / HitRect / BarRect 共用。
inline ui::Rect claudeDenyRect();
inline ui::Rect claudeAllowRect();
inline ui::Rect claudeAltRect();
inline ui::Rect claudeBarRect();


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
  const uint32_t elapsed = (nowMs >= st.apArrivedMs) ? (nowMs - st.apArrivedMs) : 0;
  const uint32_t ttl = st.apTtlMs ? st.apTtlMs : 15000u;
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
  const int16_t ox = ui::burnOffsetX(st.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.burnInStep);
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
  const int16_t ox = ui::burnOffsetX(st.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.burnInStep);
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
  claudeToolUpper(st.apTool, tool, sizeof(tool));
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

  const char* cmd = st.apReason[0] ? st.apReason : "DSH 请求执行该操作";
  const int lines = ui::drawWrappedUtf8(c, ui::fontNum24(), (int16_t)(blkX + 16),
                                        (int16_t)(ca::cmdLineBase[0] + oy),
                                        (int16_t)(blkW - 32), 34, 2, cmd, T.onBlock, T.block);
  const int16_t humanBase = (lines > 1) ? (int16_t)(ca::cmdHumanBase - 30 + oy)
                                        : (int16_t)(ca::cmdHumanBase + oy);
  if (st.sessTitle[0]) {
    ca::elbow(c, (int16_t)(blkX + 16), (int16_t)(humanBase - 10), 8, T.onBlockDim);
    char raw[96];
    char human[96];
    snprintf(raw, sizeof(raw), "会话 %s", st.sessTitle);
    ui::fitUtf8Line(c, ui::fontCjk14(), raw, (int16_t)(blkW - 44), human, sizeof(human));
    ui::drawText(c, ui::fontCjk14(), (int16_t)(blkX + 28), humanBase, human, T.onBlockDim, T.block);
  }

  drawClaudeApprovalBar(c, st, nowMs);

  // 双键重量差：拒绝 174 实心（ink 底），批准 142 描边。
  const ui::Rect denyR = claudeDenyRect();
  c.fillRect((int16_t)(denyR.x + ox), (int16_t)(denyR.y + oy), denyR.w, denyR.h, T.ink);
  ui::drawTextCenteredInRect(c, ui::fontCjk16(),
                             { (int16_t)(denyR.x + ox), (int16_t)(denyR.y + oy), denyR.w, denyR.h },
                             "拒绝拦截", T.bg, T.ink);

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
           (unsigned)st.run, (unsigned)st.wait, (unsigned)st.sess);
  ui::drawText(c, ui::fontCjk14(), blkX, (int16_t)(ca::foldBase + oy), fold, T.muted, T.bg);
  char ctxBuf[16];
  snprintf(ctxBuf, sizeof(ctxBuf), "CTX %d%%", (int)st.ctxPct);
  ca::textRight(c, ui::fontAscii14(), (int16_t)(ca::X1 + ox),
                (int16_t)(ca::foldBase + oy), ctxBuf, T.muted, T.bg);

  ca::footer(c, 1, 6, ca::sigForPet(settingsGet().petKind), ox, oy);
}
}  // namespace

void pageApprovalDrawBar(NovaCanvas& c, const NovaState& st, uint32_t nowMs) {
  drawClaudeApprovalBar(c, st, nowMs);
}

void pageApprovalDraw(NovaCanvas& c, const NovaState& st, uint32_t nowMs) {
  drawApprovalClaude(c, st, nowMs);
}

UiAction pageApprovalTap(int16_t x, int16_t y) {
  if (claudeAllowRect().contains(x, y)) return UiAction{ UiAction::APPROVE, 0 };
  if (claudeDenyRect().contains(x, y))  return UiAction{ UiAction::DENY, 0 };
  if (claudeAltRect().contains(x, y))   return UiAction{ UiAction::TO_PC, 0 };
  return UiAction{};
}

bool pageApprovalHitRect(int16_t x, int16_t y, const NovaState&, const NovaSettings&, ui::Rect* out) {
  if (!out) return false;
  const ui::Rect rAllow = claudeAllowRect();
  const ui::Rect rDeny = claudeDenyRect();
  const ui::Rect rPc = claudeAltRect();
  if (rAllow.contains(x, y)) { *out = rAllow; return true; }
  if (rDeny.contains(x, y))  { *out = rDeny;  return true; }
  if (rPc.contains(x, y))    { *out = rPc;    return true; }
  return false;
}

ui::Rect pageApprovalBarRect() {
  return claudeBarRect();
}
