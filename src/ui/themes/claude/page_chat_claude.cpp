#include "ui/themes/chat_shared.h"
#include "ui/themes/theme_ops.h"
#include "model/settings.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

namespace ui::themes {

using namespace ui::themes::chat_shared;

namespace {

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
  uint32_t ageMs = (st.tel.nowMs > atMs) ? (st.tel.nowMs - atMs) : 0u;
  const uint32_t ageMin = ageMs / 60000u;
  if (ageMin >= 1440u) {
    snprintf(out, cap, "--:--");
    return;
  }
  int32_t nowMin = (int32_t)st.tel.hour * 60 + (int32_t)st.tel.minute;
  int32_t at = nowMin - (int32_t)ageMin;
  if (at < 0) at += 1440;
  snprintf(out, cap, "%02d:%02d", (int)(at / 60), (int)(at % 60));
}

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

int clTargetIndex(const NovaState& st, uint8_t show) {
  for (uint8_t i = 0; i < show; i++) {
    if (st.board.targetId[0] && strcmp(st.board.sessions[i].id, st.board.targetId) == 0) return (int)i;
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
  if (s.state == BoardSessState::RUN && st.board.rxMs > 0 && st.tel.nowMs >= st.board.rxMs) {
    elSec += (st.tel.nowMs - st.board.rxMs) / 1000u;
  }
  clElapsed(elSec, elBuf, sizeof(elBuf));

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
  const bool rec = (st.rec.state == 1);
  const bool cancel = rec && st.board.holdCancel;

  if (!rec) {
    c.fillRect(bx, by, bw, cl::chBtnH, T.accent);
    const char* label = "按住说话";
    const int16_t lw = (int16_t)ui::textAdvance(c, ui::fontCjk16(), label);
    const int16_t groupW = (int16_t)(10 + 9 + lw);
    const int16_t gx = (int16_t)(cl::CX + ox - groupW / 2);
    clMicIcon(c, (int16_t)(gx + 1), (int16_t)(by + cl::chBtnH / 2), T.onAccent);
    ui::drawText(c, ui::fontCjk16(), (int16_t)(gx + 19), (int16_t)(by + 30), label, T.onAccent,
                 T.accent);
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

  const float amp = 0.30f + 0.70f * ((float)(st.rec.level > 100 ? 100 : st.rec.level) / 100.0f);
  const float phase = (float)(st.tel.nowMs / 90u) * 0.65f;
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
  uint32_t durMs = st.rec.durMs;
  if (durMs > 10000u) durMs = 10000u;
  snprintf(durBuf, sizeof(durBuf), "%u.%us", (unsigned)(durMs / 1000u),
           (unsigned)((durMs % 1000u) / 100u));
  cl::textRight(c, ui::fontAscii18(), (int16_t)(x1 - 14), (int16_t)(by + 30), durBuf, T.accentInk,
                bgCol);
}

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
  clReceiptClock(st, st.chat.draftStartMs, clock, sizeof(clock));
  const BoardSession* tgt = novaBoardFind(st, st.board.targetId);
  char raw[72];
  if (tgt && tgt->name[0]) snprintf(raw, sizeof(raw), "草稿 · %s · 发往 %s", clock, tgt->name);
  else snprintf(raw, sizeof(raw), "草稿 · %s · 未选会话", clock);
  char line[72];
  ui::fitUtf8Line(c, ui::fontCjk14(), raw, (int16_t)(cl::X1 - cl::X0 - 24 - 60), line,
                  sizeof(line));
  ui::drawText(c, ui::fontCjk14(), (int16_t)(x0 + 12), (int16_t)(cl::chRecvBase + oy), line, T.dim,
               T.bg);
  const bool over = st.chat.draftTruncated;
  cl::textRight(c, ui::fontCjk14(), x1, (int16_t)(cl::chRecvBase + oy),
                over ? "超长" : "待确认", over ? T.accent : T.accentInk, T.bg);

  char textBuf[80];
  ui::fitUtf8Line(c, ui::fontCjk14(), st.chat.draftText,
                  (int16_t)(cl::X1 - cl::X0 - 24), textBuf, sizeof(textBuf));
  ui::drawText(c, ui::fontCjk14(), (int16_t)(x0 + 12), (int16_t)(cl::chRecvTextBase + oy), textBuf,
               T.ink, T.bg);

  const ui::Rect redo = clDraftRedoRect(ox, oy);
  cl::ghostBox(c, redo.x, redo.y, redo.w, redo.h, T.line2);
  ui::drawTextCenteredInRect(c, ui::fontCjk16(), redo, "重录", T.ink, T.bg);

  const ui::Rect send = clDraftSendRect(ox, oy);
  c.fillRect(send.x, send.y, send.w, send.h, over ? T.line2 : T.accent);
  ui::drawTextCenteredInRect(c, ui::fontCjk16(), send, "发送",
                             over ? T.dim : T.onAccent, over ? T.line2 : T.accent);
}

void drawChatClaude(NovaCanvas& c, const NovaState& st) {
  const cl::Palette& T = cl::T();
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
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
    clDrawSession(c, st, st.board.sessions[i], (int)i == targetIdx, &y, ox, oy);
  }
  if (show == 0) {
    ui::drawTextCentered(c, ui::fontCjk14(), (int16_t)(cl::CX + ox), (int16_t)(150 + oy),
                         "还没有会话", T.muted, T.bg);
  }

  if (st.chat.draftActive) {
    clDrawDraftCard(c, st, ox, oy);
    ui::drawText(c, ui::fontCjk14(), x0, (int16_t)(cl::chHintBase + oy),
                 st.chat.draftTruncated ? "超 100 字 · 点重录重说" : "点重录可重说 · 点发送交给会话",
                 T.muted, T.bg);
    cl::footer(c, 5, 6, cl::sigForPet(settingsGet().petKind), ox, oy);
    return;
  }

  cl::hline(c, x0, (int16_t)(cl::chRuleRecv + oy), (int16_t)(cl::X1 - cl::X0), T.line);
  uint16_t rcCol = T.muted;
  if (st.chat.delivery.kind != ChatDelivKind::NONE) {
    const char* title = clDelivTitle(st.chat.delivery.kind, &rcCol);
    cl::elbow(c, x0, (int16_t)(cl::chRecvBase - 10 + oy), 9, rcCol);
    char clock[8];
    clReceiptClock(st, st.chat.delivery.updatedMs, clock, sizeof(clock));
    char lineBuf[40];
    snprintf(lineBuf, sizeof(lineBuf), "回执 · %s · %s", clock, title);
    ui::drawText(c, ui::fontCjk14(), (int16_t)(x0 + 12), (int16_t)(cl::chRecvBase + oy), lineBuf,
                 T.dim, T.bg);
    if (st.chat.delivery.secs > 0) {
      char secBuf[16];
      clElapsed(st.chat.delivery.secs, secBuf, sizeof(secBuf));
      cl::textRight(c, ui::fontAscii14(), x1, (int16_t)(cl::chRecvBase + oy), secBuf, T.muted,
                    T.bg);
    }
    char textBuf[80];
    ui::fitUtf8Line(c, ui::fontCjk14(), st.chat.delivery.text,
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
               "松开发送 · 上滑取消 · 确认再发", st.board.holdCancel ? T.danger : T.muted, T.bg);
  cl::footer(c, 5, 6, cl::sigForPet(settingsGet().petKind), ox, oy);
}

int claudeChatRows(const NovaState& st, int16_t* top, int16_t* bot, int cap) {
  const uint8_t n = boardCount(st);
  const uint8_t show = (n > cl::chSessMax) ? (uint8_t)cl::chSessMax : n;
  int target = -1;
  for (uint8_t i = 0; i < show; i++) {
    if (st.board.targetId[0] && strcmp(st.board.sessions[i].id, st.board.targetId) == 0) {
      target = (int)i;
      break;
    }
  }
  if (target < 0 && show > 0) target = 0;
  int16_t y = cl::chListTop;
  int out = 0;
  for (uint8_t i = 0; i < show && out < cap; i++) {
    const BoardSession& s = st.board.sessions[i];
    if (top) top[out] = (int16_t)(y - 16);
    y = (int16_t)(y + cl::chNameStep);
    const uint8_t steps = (s.nSteps <= MAX_SESS_STEPS) ? s.nSteps : (uint8_t)MAX_SESS_STEPS;
    const bool isTarget = ((int)i == target);
    const uint8_t showSteps = isTarget ? ((steps > 2) ? 2 : steps) : ((steps > 0) ? 1 : 0);
    y = (int16_t)(y + (int16_t)showSteps * cl::chStepStep);
    if (s.state == BoardSessState::WAIT) y = (int16_t)(y + cl::chWaitStep);
    if (bot) bot[out] = (int16_t)(y + 4);
    y = (int16_t)(y + cl::chSessGap);
    out++;
  }
  return out;
}

bool claudeIsHoldBtn(int16_t x, int16_t y, const NovaState& st) {
  if (st.rec.state == 1 || st.chat.draftActive) return false;
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  return ui::Rect{ (int16_t)(cl::X0 + ox), (int16_t)(cl::chBtnY + oy),
                   (int16_t)(cl::X1 - cl::X0), cl::chBtnH }.contains(x, y);
}

bool claudeIsAnimating(const NovaState& st) {
  return st.rec.state == 1;
}

int claudeDamage(const NovaState& st, ui::Rect* out, int maxRects) {
  if (st.rec.state != 1 || !out || maxRects <= 0) return 0;
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  int n = 0;
  out[n++] = ui::Rect{ (int16_t)(cl::X0 + ox), (int16_t)(cl::chBtnY + oy),
                       (int16_t)(cl::X1 - cl::X0), cl::chBtnH };
  if (n < maxRects) {
    out[n++] = ui::Rect{ (int16_t)(cl::X0 + ox), (int16_t)(cl::chHintBase - 12 + oy),
                         (int16_t)(cl::X1 - cl::X0), 16 };
  }
  return n;
}

UiAction claudeTap(int16_t x, int16_t y, const NovaState& st) {
  if (st.rec.state == 1) return UiAction{};
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  if (st.chat.draftActive) {
    if (clDraftSendRect(ox, oy).contains(x, y)) {
      return UiAction{ UiAction::CHAT_DRAFT_SEND, 0 };
    }
    if (clDraftRedoRect(ox, oy).contains(x, y)) {
      return UiAction{ UiAction::CHAT_DRAFT_CANCEL, 0 };
    }
    return UiAction{};
  }
  int16_t top[3], bot[3];
  const int rows = claudeChatRows(st, top, bot, 3);
  for (int i = 0; i < rows; i++) {
    if (y >= (int16_t)(top[i] + oy) && y <= (int16_t)(bot[i] + oy)) {
      return UiAction{ UiAction::CHAT_SELECT_SESS, i };
    }
  }
  (void)ox;
  return UiAction{};
}

bool claudeHitRect(int16_t x, int16_t y, const NovaState& st, ui::Rect* out) {
  if (!out || st.rec.state == 1) return false;
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  if (st.chat.draftActive) {
    const ui::Rect send = clDraftSendRect(ox, oy);
    const ui::Rect redo = clDraftRedoRect(ox, oy);
    if (send.contains(x, y)) { *out = send; return true; }
    if (redo.contains(x, y)) { *out = redo; return true; }
    return false;
  }
  int16_t top[3], bot[3];
  const int rows = claudeChatRows(st, top, bot, 3);
  for (int i = 0; i < rows; i++) {
    if (y >= (int16_t)(top[i] + oy) && y <= (int16_t)(bot[i] + oy)) {
      *out = ui::Rect{ (int16_t)(cl::X0 + ox), (int16_t)(top[i] + oy),
                       (int16_t)(cl::X1 - cl::X0), (int16_t)(bot[i] - top[i]) };
      return true;
    }
  }
  return false;
}

const ChatOps kClaudeChatOps = {
  drawChatClaude,
  claudeIsHoldBtn,
  claudeIsAnimating,
  claudeDamage,
  claudeTap,
  claudeHitRect,
};

}  // namespace

const ChatOps& chatOpsClaude() { return kClaudeChatOps; }

}  // namespace ui::themes
