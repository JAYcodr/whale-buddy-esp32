#include "ui/pages.h"
#include "ui/icons.h"
#include "ui/theme.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

namespace {

// 会话数：宿主下发的 nBoardSessions 夹到静态数组容量内。
uint8_t boardCount(const NovaState& st) {
  return (st.nBoardSessions <= MAX_BOARD_SESSIONS)
           ? st.nBoardSessions
           : (uint8_t)MAX_BOARD_SESSIONS;
}

}  // namespace


// 设计真值：design-preview/pages.html 的 drawChat / ctxMic。
// 会话行直接来自宿主的 board 推送（名字/状态/步数都是真的），
// 录音态不再铺全屏浮层，而是把底部那颗按钮原地变成 12 根声波砖柱（稿子同）。
namespace claude_chat {

using namespace ui;
namespace cl = ui::claude;

uint16_t clSessColor(BoardSessState s) {
  const cl::Palette& T = cl::T();
  switch (s) {
    case BoardSessState::RUN:  return T.ok;
    case BoardSessState::WAIT: return T.warn;
    case BoardSessState::ERR:  return T.danger;
    case BoardSessState::IDLE:
    default:                   return T.muted;
  }
}

// 稿子的紧凑时长：2m14s / 12m / 1h04m（不是老主题那套「跑着 2:14」）。
void clElapsed(uint32_t sec, char* out, size_t cap) {
  if (sec >= 3600u) {
    snprintf(out, cap, "%uh%02um", (unsigned)(sec / 3600u), (unsigned)((sec % 3600u) / 60u));
  } else if (sec >= 60u) {
    const uint32_t m = sec / 60u;
    const uint32_t r = sec % 60u;
    if (r == 0u) snprintf(out, cap, "%um", (unsigned)m);
    else snprintf(out, cap, "%um%02us", (unsigned)m, (unsigned)r);
  } else {
    snprintf(out, cap, "%us", (unsigned)sec);
  }
}

const char* clDelivTitle(ChatDelivKind k, uint16_t* col) {
  const cl::Palette& T = cl::T();
  switch (k) {
    case ChatDelivKind::SENT:  *col = T.ok;     return "已送达";
    case ChatDelivKind::RUN:   *col = T.warn;   return "运行中";
    case ChatDelivKind::REPLY: *col = T.ok;     return "已回复";
    case ChatDelivKind::FAIL:  *col = T.danger; return "失败";
    case ChatDelivKind::MUTE:  *col = T.muted;  return "已静音";
    default:                   *col = T.muted;  return "";
  }
}

void clReceiptClock(const NovaState& st, uint32_t atMs, char* out, size_t cap) {
  uint32_t ageMs = (st.nowMs > atMs) ? (st.nowMs - atMs) : 0u;
  const uint32_t ageMin = ageMs / 60000u;
  if (ageMin >= 1440u) {
    snprintf(out, cap, "--:--");
    return;
  }
  int32_t nowMin = (int32_t)st.hour * 60 + (int32_t)st.minute;
  int32_t at = nowMin - (int32_t)ageMin;
  if (at < 0) at += 1440;
  snprintf(out, cap, "%02d:%02d", (int)(at / 60), (int)(at % 60));
}

// 稿子的 [mic]：一竖 + 两侧支架 + 底座，全部 1px 直角。
void clMicIcon(NovaCanvas& c, int16_t x, int16_t cy, uint16_t col) {
  c.fillRect((int16_t)(x + 1), (int16_t)(cy - 7), 4, 8, col);
  c.fillRect(x, (int16_t)(cy - 5), 1, 4, col);
  c.fillRect((int16_t)(x + 5), (int16_t)(cy - 5), 1, 4, col);
  c.fillRect(x, (int16_t)(cy + 1), 1, 2, col);
  c.fillRect((int16_t)(x + 5), (int16_t)(cy + 1), 1, 2, col);
  c.fillRect(x, (int16_t)(cy + 3), 6, 1, col);
  c.fillRect((int16_t)(x + 2), (int16_t)(cy + 4), 2, 2, col);
  c.fillRect((int16_t)(x - 1), (int16_t)(cy + 6), 8, 1, col);
}

// 目标会话下标：按 id 找（宿主下发的 boardTargetId），找不到就落到第一行。
int clTargetIndex(const NovaState& st, uint8_t show) {
  for (uint8_t i = 0; i < show; i++) {
    if (st.boardTargetId[0] && strcmp(st.boardSessions[i].id, st.boardTargetId) == 0) return (int)i;
  }
  return (show > 0) ? 0 : -1;
}

void clDrawSession(NovaCanvas& c, const NovaState& st, const BoardSession& s, bool isTarget,
                   int16_t* ioY, int16_t ox, int16_t oy) {
  const cl::Palette& T = cl::T();
  const int16_t x0 = (int16_t)(cl::X0 + ox);
  const int16_t x1 = (int16_t)(cl::X1 + ox);
  int16_t y = (int16_t)(*ioY + oy);
  const uint16_t col = clSessColor(s.state);

  char elBuf[16];
  uint32_t elSec = s.elapsedSec;
  if (s.state == BoardSessState::RUN && st.boardRxMs > 0 && st.nowMs >= st.boardRxMs) {
    elSec += (st.nowMs - st.boardRxMs) / 1000u;
  }
  clElapsed(elSec, elBuf, sizeof(elBuf));

  // 名字：给右侧时长留位（稿子 right 对齐）。
  const int16_t elW = (int16_t)ui::textAdvance(c, ui::fontAscii14(), elBuf);
  int16_t nameX = (int16_t)(x0 + (isTarget ? 20 : 14));
  int16_t nameMax = (int16_t)(x1 - elW - 8 - nameX);
  if (nameMax < 40) nameMax = 40;
  char nameBuf[48];
  ui::fitUtf8Line(c, ui::fontCjk14(), s.name, nameMax, nameBuf, sizeof(nameBuf));
  if (isTarget) {
    cl::caret(c, x0, (int16_t)(y - 5), 4, T.accent);
    cl::dot(c, (int16_t)(x0 + 11), (int16_t)(y - 5), 2, col);
  } else {
    cl::dot(c, (int16_t)(x0 + 3), (int16_t)(y - 5), 2, col);
  }
  ui::drawText(c, ui::fontCjk14(), nameX, y, nameBuf, isTarget ? T.ink : T.dim, T.bg);
  cl::textRight(c, ui::fontAscii14(), x1, y, elBuf, isTarget ? T.dim : T.muted, T.bg);
  y = (int16_t)(y + cl::chNameStep);

  const uint8_t steps = (s.nSteps <= MAX_SESS_STEPS) ? s.nSteps : (uint8_t)MAX_SESS_STEPS;
  const uint8_t showSteps = isTarget ? ((steps > 2) ? 2 : steps) : ((steps > 0) ? 1 : 0);
  for (uint8_t k = 0; k < showSteps; k++) {
    const BoardStep& step = s.steps[k];
    cl::elbow(c, (int16_t)(x0 + 18), (int16_t)(y - 7), 7, T.line2);
    ui::drawText(c, ui::fontAscii14(), (int16_t)(x0 + 29), y, step.time, T.muted, T.bg);

    // 稿子的语音页不转大写（主屏的会话行才转），工具名照宿主原样。
    char toolBuf[20];
    snprintf(toolBuf, sizeof(toolBuf), "%s", step.tool);
    const int16_t toolX = (int16_t)(x0 + 76);
    ui::drawText(c, ui::fontAscii14(), toolX, y, toolBuf, T.accentInk, T.bg);
    const int16_t argX = (int16_t)(toolX + (int16_t)ui::textAdvance(c, ui::fontAscii14(), toolBuf) + 7);
    int16_t argMax = (int16_t)(x1 - argX);
    if (argMax < 20) argMax = 20;
    char argBuf[48];
    ui::fitUtf8Line(c, ui::fontAscii14(), step.arg, argMax, argBuf, sizeof(argBuf));
    ui::drawText(c, ui::fontAscii14(), argX, y, argBuf, T.dim, T.bg);
    y = (int16_t)(y + cl::chStepStep);
  }

  if (s.state == BoardSessState::WAIT) {
    // 稿子写「等你拍板 · 20s 自拒」；设备的自动拒绝只发生在审批页，这里不编秒数。
    ui::drawText(c, ui::fontCjk14(), (int16_t)(x0 + 29), (int16_t)(y + 1), "等你拍板 · 点开处理",
                 T.warn, T.bg);
    y = (int16_t)(y + cl::chWaitStep);
  }
  *ioY = (int16_t)(y + cl::chSessGap - oy);
}

void clDrawButton(NovaCanvas& c, const NovaState& st, int16_t ox, int16_t oy) {
  const cl::Palette& T = cl::T();
  const int16_t bx = (int16_t)(cl::X0 + ox);
  const int16_t by = (int16_t)(cl::chBtnY + oy);
  const int16_t bw = (int16_t)(cl::X1 - cl::X0);
  const int16_t x1 = (int16_t)(cl::X1 + ox);
  const bool rec = (st.recState == 1);
  const bool cancel = rec && st.boardHoldCancel;

  if (!rec) {
    // 常态：陶土实心 + 反白 [mic] + 「按住说话」，整组居中。
    c.fillRect(bx, by, bw, cl::chBtnH, T.accent);
    const char* label = "按住说话";
    const int16_t lw = (int16_t)ui::textAdvance(c, ui::fontCjk16(), label);
    const int16_t groupW = (int16_t)(10 + 9 + lw);
    const int16_t gx = (int16_t)(cl::CX + ox - groupW / 2);
    clMicIcon(c, (int16_t)(gx + 1), (int16_t)(by + cl::chBtnH / 2), T.bg);
    ui::drawText(c, ui::fontCjk16(), (int16_t)(gx + 19), (int16_t)(by + 30), label, T.bg, T.accent);
    return;
  }

  const uint16_t bgCol = cancel ? T.danger : T.block;
  const uint16_t fgCol = cancel ? T.bg : T.onBlock;
  c.fillRect(bx, by, bw, cl::chBtnH, bgCol);
  if (!cancel) cl::ghostBox(c, bx, by, bw, cl::chBtnH, T.accent);

  if (cancel) {
    ui::drawTextCentered(c, ui::fontCjk16(), (int16_t)(cl::CX + ox), (int16_t)(by + 30),
                         "松开取消录音", fgCol, bgCol);
    return;
  }

  // 录音中：12 根声波砖柱（幅度跟真实输入电平走）+ 计时。
  const float amp = 0.30f + 0.70f * ((float)(st.recLevel > 100 ? 100 : st.recLevel) / 100.0f);
  const float phase = (float)(st.nowMs / 90u) * 0.65f;
  const int16_t cy = (int16_t)(by + cl::chBtnH / 2);
  for (int i = 0; i < cl::chBars; i++) {
    const float wave = 0.35f + 0.65f * fabsf(sinf((float)i * 0.9f + phase));
    int16_t h = (int16_t)(4 + lroundf(14.0f * amp * wave));
    if (h < 4) h = 4;
    if (h > 18) h = 18;
    c.fillRect((int16_t)(bx + 14 + i * (cl::chBarW + cl::chBarGap)), (int16_t)(cy - h / 2),
               cl::chBarW, h, T.accent);
  }
  ui::drawText(c, ui::fontCjk14(), (int16_t)(bx + 114), (int16_t)(by + 28), "正在录音…", fgCol,
               bgCol);
  char durBuf[12];
  uint32_t durMs = st.recDurMs;
  if (durMs > 10000u) durMs = 10000u;
  snprintf(durBuf, sizeof(durBuf), "%u.%us", (unsigned)(durMs / 1000u),
           (unsigned)((durMs % 1000u) / 100u));
  cl::textRight(c, ui::fontAscii18(), (int16_t)(x1 - 14), (int16_t)(by + 30), durBuf, T.accentInk,
                bgCol);
}

// 草稿态（ASR 出字后要人拍板）：回执位换成草稿卡，底部按钮切成「重录 / 发送」双键。
// 稿子的语音页没有这个状态（它的 mock 是直接回执），但设备的 ASR 流程必须有确认步，
// 所以按审批页那对「轻 / 重」键的语法补一套，几何与命中共用。
ui::Rect clDraftRedoRect(int16_t ox, int16_t oy) {
  return ui::Rect{ (int16_t)(cl::X0 + ox), (int16_t)(cl::chBtnY + oy), 142, cl::chBtnH };
}

ui::Rect clDraftSendRect(int16_t ox, int16_t oy) {
  return ui::Rect{ (int16_t)(cl::X1 - 174 + ox), (int16_t)(cl::chBtnY + oy), 174, cl::chBtnH };
}

void clDrawDraftCard(NovaCanvas& c, const NovaState& st, int16_t ox, int16_t oy) {
  const cl::Palette& T = cl::T();
  const int16_t x0 = (int16_t)(cl::X0 + ox);
  const int16_t x1 = (int16_t)(cl::X1 + ox);

  cl::hline(c, x0, (int16_t)(cl::chRuleRecv + oy), (int16_t)(cl::X1 - cl::X0), T.line);
  cl::elbow(c, x0, (int16_t)(cl::chRecvBase - 10 + oy), 9, T.accent);

  char clock[8];
  clReceiptClock(st, st.chatDraftStartMs, clock, sizeof(clock));
  const BoardSession* tgt = novaBoardFind(st, st.boardTargetId);
  char raw[72];
  if (tgt && tgt->name[0]) snprintf(raw, sizeof(raw), "草稿 · %s · 发往 %s", clock, tgt->name);
  else snprintf(raw, sizeof(raw), "草稿 · %s · 未选会话", clock);
  char line[72];
  ui::fitUtf8Line(c, ui::fontCjk14(), raw, (int16_t)(cl::X1 - cl::X0 - 24 - 60), line,
                  sizeof(line));
  ui::drawText(c, ui::fontCjk14(), (int16_t)(x0 + 12), (int16_t)(cl::chRecvBase + oy), line, T.dim,
               T.bg);
  cl::textRight(c, ui::fontCjk14(), x1, (int16_t)(cl::chRecvBase + oy), "待确认", T.accentInk,
                T.bg);

  char textBuf[80];
  ui::fitUtf8Line(c, ui::fontCjk14(), st.chatDraftText,
                  (int16_t)(cl::X1 - cl::X0 - 24), textBuf, sizeof(textBuf));
  ui::drawText(c, ui::fontCjk14(), (int16_t)(x0 + 12), (int16_t)(cl::chRecvTextBase + oy), textBuf,
               T.ink, T.bg);

  const ui::Rect redo = clDraftRedoRect(ox, oy);
  cl::ghostBox(c, redo.x, redo.y, redo.w, redo.h, T.line2);
  ui::drawTextCenteredInRect(c, ui::fontCjk16(), redo, "重录", T.ink, T.bg);

  const ui::Rect send = clDraftSendRect(ox, oy);
  c.fillRect(send.x, send.y, send.w, send.h, T.accent);
  ui::drawTextCenteredInRect(c, ui::fontCjk16(), send, "发送", T.bg, T.accent);
}

void drawChatClaude(NovaCanvas& c, const NovaState& st) {
  const cl::Palette& T = cl::T();
  const int16_t ox = ui::burnOffsetX(st.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.burnInStep);
  c.fillRect(0, 0, UI_W, UI_H, T.bg);
  cl::topBar(c, st);

  const uint8_t n = boardCount(st);
  char noteBuf[16];
  snprintf(noteBuf, sizeof(noteBuf), "%u 个会话", (unsigned)n);
  cl::eyebrow(c, "TALK", "语音看板", noteBuf, T.accent, false, ui::fontCjk14(), ox, oy);
  const int16_t x0 = (int16_t)(cl::X0 + ox);
  const int16_t x1 = (int16_t)(cl::X1 + ox);
  cl::hline(c, x0, (int16_t)(cl::chRuleTop + oy), (int16_t)(cl::X1 - cl::X0), T.line);

  const uint8_t show = (n > cl::chSessMax) ? (uint8_t)cl::chSessMax : n;
  int targetIdx = clTargetIndex(st, show);

  int16_t y = cl::chListTop;
  for (uint8_t i = 0; i < show; i++) {
    clDrawSession(c, st, st.boardSessions[i], (int)i == targetIdx, &y, ox, oy);
  }
  if (show == 0) {
    ui::drawTextCentered(c, ui::fontCjk14(), (int16_t)(cl::CX + ox), (int16_t)(150 + oy),
                         "还没有会话", T.muted, T.bg);
  }

  if (st.chatDraftActive) {
    clDrawDraftCard(c, st, ox, oy);
    ui::drawText(c, ui::fontCjk14(), x0, (int16_t)(cl::chHintBase + oy),
                 "点重录可重说 · 点发送交给会话", T.muted, T.bg);
    cl::footer(c, 5, 6, cl::sigForPet(settingsGet().petKind), ox, oy);
    return;
  }

  // 回执：⎿ 一条细线 + 「回执 · 时刻 · 状态」+ 时长 + 正文。
  cl::hline(c, x0, (int16_t)(cl::chRuleRecv + oy), (int16_t)(cl::X1 - cl::X0), T.line);
  uint16_t rcCol = T.muted;
  if (st.chatDelivery.kind != ChatDelivKind::NONE) {
    const char* title = clDelivTitle(st.chatDelivery.kind, &rcCol);
    cl::elbow(c, x0, (int16_t)(cl::chRecvBase - 10 + oy), 9, rcCol);
    char clock[8];
    clReceiptClock(st, st.chatDelivery.updatedMs, clock, sizeof(clock));
    char lineBuf[40];
    snprintf(lineBuf, sizeof(lineBuf), "回执 · %s · %s", clock, title);
    ui::drawText(c, ui::fontCjk14(), (int16_t)(x0 + 12), (int16_t)(cl::chRecvBase + oy), lineBuf,
                 T.dim, T.bg);
    if (st.chatDelivery.secs > 0) {
      char secBuf[16];
      clElapsed(st.chatDelivery.secs, secBuf, sizeof(secBuf));
      cl::textRight(c, ui::fontAscii14(), x1, (int16_t)(cl::chRecvBase + oy), secBuf, T.muted,
                    T.bg);
    }
    char textBuf[80];
    ui::fitUtf8Line(c, ui::fontCjk14(), st.chatDelivery.text,
                    (int16_t)(cl::X1 - cl::X0 - 24), textBuf, sizeof(textBuf));
    ui::drawText(c, ui::fontCjk14(), (int16_t)(x0 + 12), (int16_t)(cl::chRecvTextBase + oy),
                 textBuf, T.ink, T.bg);
  } else {
    cl::elbow(c, x0, (int16_t)(cl::chRecvBase - 10 + oy), 9, T.muted);
    ui::drawText(c, ui::fontCjk14(), (int16_t)(x0 + 12), (int16_t)(cl::chRecvBase + oy),
                 "还没有回执", T.muted, T.bg);
    ui::drawText(c, ui::fontCjk14(), (int16_t)(x0 + 12), (int16_t)(cl::chRecvTextBase + oy),
                 "按住下方按钮说话", T.dim, T.bg);
  }

  clDrawButton(c, st, ox, oy);

  ui::drawText(c, ui::fontCjk14(), x0, (int16_t)(cl::chHintBase + oy),
               "松开发送 · 上滑取消 · 确认再发", st.boardHoldCancel ? T.danger : T.muted, T.bg);
  cl::footer(c, 5, 6, cl::sigForPet(settingsGet().petKind), ox, oy);
}

}  // namespace claude_chat


const char* pageChatQuickCmdText(int) {
  return "";
}

bool pageChatIsHoldBtn(int16_t x, int16_t y, const NovaState& st) {
  if (st.recState == 1 || st.chatDraftActive) return false;
  const int16_t ox = ui::burnOffsetX(st.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.burnInStep);
  return ui::Rect{ (int16_t)(ui::claude::X0 + ox), (int16_t)(ui::claude::chBtnY + oy),
                   (int16_t)(ui::claude::X1 - ui::claude::X0),
                   ui::claude::chBtnH }.contains(x, y);
}

bool pageChatCanStartHold(const NovaState& st) {
  return !st.chatDraftActive && st.recState != 1 && st.recState != 2;
}

// 会话行的纵向占位：绘制与命中判定共用一套（步数/状态不同，行高不是常数）。
int claudeChatRows(const NovaState& st, int16_t* top, int16_t* bot, int cap) {
  const uint8_t n = boardCount(st);
  const uint8_t show = (n > ui::claude::chSessMax) ? (uint8_t)ui::claude::chSessMax : n;
  // 目标会话决定「展开两步」的那一行，必须和绘制同一个判定（按 id 找，不是按 0）。
  int target = -1;
  for (uint8_t i = 0; i < show; i++) {
    if (st.boardTargetId[0] && strcmp(st.boardSessions[i].id, st.boardTargetId) == 0) {
      target = (int)i;
      break;
    }
  }
  if (target < 0 && show > 0) target = 0;
  int16_t y = ui::claude::chListTop;
  int out = 0;
  for (uint8_t i = 0; i < show && out < cap; i++) {
    const BoardSession& s = st.boardSessions[i];
    if (top) top[out] = (int16_t)(y - 16);
    y = (int16_t)(y + ui::claude::chNameStep);
    const uint8_t steps = (s.nSteps <= MAX_SESS_STEPS) ? s.nSteps : (uint8_t)MAX_SESS_STEPS;
    const bool isTarget = ((int)i == target);
    const uint8_t showSteps = isTarget ? ((steps > 2) ? 2 : steps) : ((steps > 0) ? 1 : 0);
    y = (int16_t)(y + (int16_t)showSteps * ui::claude::chStepStep);
    if (s.state == BoardSessState::WAIT) y = (int16_t)(y + ui::claude::chWaitStep);
    if (bot) bot[out] = (int16_t)(y + 4);
    y = (int16_t)(y + ui::claude::chSessGap);
    out++;
  }
  return out;
}

bool pageChatIsAnimating(const NovaState& st) {
  return st.recState == 1;
}

int pageChatDamage(const NovaState& st, ui::Rect* out, int maxRects) {
  if (st.recState != 1 || !out || maxRects <= 0) return 0;
  const int16_t ox = ui::burnOffsetX(st.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.burnInStep);
  int n = 0;
  out[n++] = ui::Rect{ (int16_t)(ui::claude::X0 + ox), (int16_t)(ui::claude::chBtnY + oy),
                       (int16_t)(ui::claude::X1 - ui::claude::X0), ui::claude::chBtnH };
  if (n < maxRects) {
    out[n++] = ui::Rect{ (int16_t)(ui::claude::X0 + ox), (int16_t)(ui::claude::chHintBase - 12 + oy),
                         (int16_t)(ui::claude::X1 - ui::claude::X0), 16 };
  }
  return n;
}

void pageChatDraw(NovaCanvas& c, const NovaState& st) {
  claude_chat::drawChatClaude(c, st);
}

UiAction pageChatTap(int16_t x, int16_t y, const NovaState& st) {
  if (st.recState == 1) return UiAction{};
  const int16_t ox = ui::burnOffsetX(st.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.burnInStep);
  if (st.chatDraftActive) {
    if (claude_chat::clDraftSendRect(ox, oy).contains(x, y)) {
      return UiAction{ UiAction::CHAT_DRAFT_SEND, 0 };
    }
    if (claude_chat::clDraftRedoRect(ox, oy).contains(x, y)) {
      return UiAction{ UiAction::CHAT_DRAFT_CANCEL, 0 };
    }
    return UiAction{};
  }
  // 点会话行 = 切目标；按钮是「按住说话」，走 pageChatIsHoldBtn 那条路。
  int16_t top[3], bot[3];
  const int rows = claudeChatRows(st, top, bot, 3);
  for (int i = 0; i < rows; i++) {
    if (y >= (int16_t)(top[i] + oy) && y <= (int16_t)(bot[i] + oy)) {
      return UiAction{ UiAction::CHAT_SELECT_SESS, i };
    }
  }
  return UiAction{};
}

bool pageChatHitRect(int16_t x, int16_t y, const NovaState& st, const NovaSettings&, ui::Rect* out) {
  if (!out || st.recState == 1) return false;
  const int16_t ox = ui::burnOffsetX(st.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.burnInStep);
  if (st.chatDraftActive) {
    const ui::Rect send = claude_chat::clDraftSendRect(ox, oy);
    const ui::Rect redo = claude_chat::clDraftRedoRect(ox, oy);
    if (send.contains(x, y)) { *out = send; return true; }
    if (redo.contains(x, y)) { *out = redo; return true; }
    return false;
  }
  int16_t top[3], bot[3];
  const int rows = claudeChatRows(st, top, bot, 3);
  for (int i = 0; i < rows; i++) {
    if (y >= (int16_t)(top[i] + oy) && y <= (int16_t)(bot[i] + oy)) {
      *out = ui::Rect{ (int16_t)(ui::claude::X0 + ox), (int16_t)(top[i] + oy),
                       (int16_t)(ui::claude::X1 - ui::claude::X0), (int16_t)(bot[i] - top[i]) };
      return true;
    }
  }
  return false;
}

void pageChatTouchDown(int16_t, uint32_t) {}
bool pageChatScrollTouchMove(int16_t, uint32_t, const NovaState&) { return false; }
void pageChatScrollTouchUp(uint32_t, const NovaState&) {}
bool pageChatTick(uint32_t, const NovaState&) { return false; }
bool pageChatIsFlinging() { return false; }
void pageChatScrollCancel() {}
void pageChatOnExit() { pageChatScrollCancel(); }
