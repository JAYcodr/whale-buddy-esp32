#include "ui/themes/chat_shared.h"
#include "ui/themes/theme_ops.h"
#include "ui/icons.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

namespace ui::themes {

using namespace ui::themes::chat_shared;

namespace {

void drawHeader(NovaCanvas& c, const NovaState& st, const BoardSession* target) {
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);

  c.fillRect(0, 60, UI_W, (int16_t)(VIEW_TOP_BASE + oy - 60), ui::COL_BG);
  ui::drawTopBar(c, st, 5);

  ui::drawText(c, ui::fontCjk16(), (int16_t)(UI_SAFE_L + 2 + ox), (int16_t)(81 + oy),
               "命令方块模式", ui::COL_TEXT, ui::COL_BG);

  char sub[72] = {};
  uint16_t subCol = ui::COL_DIM;
  if (st.chat.draftActive) {
    snprintf(sub, sizeof(sub), "说完了 · 确认一下");
  } else if (target) {
    char rawSub[72];
    snprintf(rawSub, sizeof(rawSub), "发往 · %s", target->name);
    ui::fitUtf8Line(c, ui::fontCjk14(), rawSub, (int16_t)(UI_SAFE_W - 114), sub, sizeof(sub));
    subCol = ui::COL_ACCENT;
  } else {
    snprintf(sub, sizeof(sub), "全局 · 只读巡检");
  }
  ui::drawText(c, ui::fontCjk14(), (int16_t)(UI_SAFE_L + 2 + ox), (int16_t)(100 + oy),
               sub, subCol, ui::COL_BG);

  char badgeTxt[24] = {};
  uint16_t bg = ui::COL_CARD, bd = ui::COL_BORDER, fg = ui::COL_DIM;
  bool hasWait = false;
  computeHeaderBadge(st, badgeTxt, sizeof(badgeTxt), &bg, &bd, &fg, &hasWait);
  (void)hasWait;
  const ui::Rect br = headerBadgeRect(st, badgeTxt);
  ui::aaFillRoundRect(c, br.x, br.y, br.w, br.h, 13, bg, bd);
  ui::drawTextCenteredInRect(c, ui::fontCjk14(), br, badgeTxt, fg, bg);
}

void drawSessionCard(NovaCanvas& c, const NovaState& st, const BoardSession& s,
                     ui::Rect r, bool selected, bool expanded, bool mini) {
  const bool waiting = (s.state == BoardSessState::WAIT);
  const uint16_t bg = selected ? COL_ACTIVE_BG : ui::COL_CARD;
  const uint16_t bd = selected ? ui::COL_ACCENT
                               : (waiting ? ui::COL_AMBER : ui::COL_BORDER);
  ui::aaFillRoundRect(c, r.x, r.y, r.w, r.h, 14, bg, bd);

  if (selected) {
    c.fillRect((int16_t)(r.x + 1), (int16_t)(r.y + 10), 4, (int16_t)(r.h - 20), ui::COL_ACCENT);
  } else if (waiting) {
    c.fillRect((int16_t)(r.x + 1), (int16_t)(r.y + 10), 3, (int16_t)(r.h - 20), ui::COL_AMBER);
  }

  char timeBuf[24];
  fmtSessTime(s, st.tel.nowMs, st.board.rxMs, timeBuf, sizeof(timeBuf));
  const uint16_t timeW = ui::measureText(c, ui::fontCjk14(), timeBuf).w;
  const int16_t rightReserve = (int16_t)(timeW + (selected ? 34 : 14));

  const int16_t row1BaseY = mini ? (int16_t)(r.y + 24) : (int16_t)(r.y + 23);
  const int16_t dotY = mini ? (int16_t)(r.y + r.h / 2) : (int16_t)(r.y + 18);
  ui::aaFillCircle(c, (int16_t)(r.x + 16), dotY, 4, sessDotColor(s.state));

  const int16_t nameX = (int16_t)(r.x + 28);
  const int16_t nameMaxW = (int16_t)(r.x + r.w - rightReserve - nameX - 6);
  char nameBuf[48];
  const AaFont* nameFont = mini ? ui::fontCjk14() : ui::fontCjk16();
  ui::fitUtf8Line(c, nameFont, s.name, nameMaxW > 40 ? nameMaxW : 40, nameBuf, sizeof(nameBuf));
  ui::drawText(c, nameFont, nameX, row1BaseY, nameBuf,
               mini ? ui::COL_DIM : ui::COL_TEXT, bg);

  const int16_t timeRightX = (int16_t)(r.x + r.w - (selected ? 34 : 12));
  const uint16_t timeCol = waiting ? ui::COL_AMBER : ui::COL_DIM;
  ui::drawTextRight(c, ui::fontCjk14(), timeRightX, (int16_t)(row1BaseY - 1),
                    timeBuf, timeCol, bg);

  if (selected) {
    const int16_t cx = (int16_t)(r.x + r.w - 18);
    const int16_t cy = (int16_t)(r.y + 18);
    ui::aaFillCircle(c, cx, cy, 9, ui::COL_ACCENT);
    ui::drawIcon(c, kIconCheck12, (int16_t)(cx - 6), (int16_t)(cy - 6), ui::COL_BG);
  }

  if (mini) return;

  // Compact / expanded line 2: compact shows act + note/cwd; expanded puts act alone on line 2 and cwd·note on line 3.
  char line2[96] = {};
  if (expanded) {
    snprintf(line2, sizeof(line2), "%s", s.act[0] ? s.act : (s.note[0] ? s.note : "待命中"));
  } else if (s.act[0] && s.note[0]) {
    snprintf(line2, sizeof(line2), "%s · %s", s.act, s.note);
  } else if (s.act[0]) {
    snprintf(line2, sizeof(line2), "%s", s.act);
  } else if (s.cwd[0] && s.note[0]) {
    snprintf(line2, sizeof(line2), "%s · %s", s.cwd, s.note);
  } else if (s.note[0]) {
    snprintf(line2, sizeof(line2), "%s", s.note);
  } else {
    snprintf(line2, sizeof(line2), "%s", s.cwd[0] ? s.cwd : "待命中");
  }
  char line2Fit[96];
  ui::fitUtf8Line(c, ui::fontCjk14(), line2, (int16_t)(r.w - 26), line2Fit, sizeof(line2Fit));
  ui::drawText(c, ui::fontCjk14(), (int16_t)(r.x + 14), (int16_t)(r.y + 47),
               line2Fit, waiting ? ui::COL_AMBER : ui::COL_DIM, bg);

  if (!expanded) return;

  // Expanded metadata line + recent steps box
  char meta[80] = {};
  if (s.cwd[0] && s.note[0]) snprintf(meta, sizeof(meta), "%s · %s", s.cwd, s.note);
  else if (s.cwd[0]) snprintf(meta, sizeof(meta), "%s", s.cwd);
  else snprintf(meta, sizeof(meta), "%s", s.note);
  char metaFit[80];
  ui::fitUtf8Line(c, ui::fontCjk14(), meta, (int16_t)(r.w - 26), metaFit, sizeof(metaFit));
  ui::drawText(c, ui::fontCjk14(), (int16_t)(r.x + 14), (int16_t)(r.y + 68),
               metaFit, ui::COL_MUTED, bg);

  const uint8_t ns = (s.nSteps <= MAX_SESS_STEPS) ? s.nSteps : (uint8_t)MAX_SESS_STEPS;
  if (ns == 0) return;

  const int16_t boxY = (int16_t)(r.y + 78);
  const int16_t boxH = (int16_t)(10 + ns * 20);
  ui::aaFillRoundRect(c, (int16_t)(r.x + 10), boxY, (int16_t)(r.w - 20), boxH, 10,
                      ui::COL_TRACK, ui::COL_TRACK);
  for (uint8_t i = 0; i < ns; i++) {
    const BoardStep& sp = s.steps[i];
    const int16_t sy = (int16_t)(boxY + 19 + i * 20);
    if (sp.time[0]) {
      ui::drawText(c, ui::fontAscii14(), (int16_t)(r.x + 18), sy,
                   sp.time, ui::COL_MUTED, ui::COL_TRACK);
    }
    char stepDesc[64];
    if (sp.tool[0] && sp.arg[0]) snprintf(stepDesc, sizeof(stepDesc), "%s  %s", sp.tool, sp.arg);
    else snprintf(stepDesc, sizeof(stepDesc), "%s", sp.arg[0] ? sp.arg : sp.tool);
    char stepFit[64];
    ui::fitUtf8Line(c, ui::fontCjk14(), stepDesc, (int16_t)(r.w - 86), stepFit, sizeof(stepFit));
    ui::drawText(c, ui::fontCjk14(), (int16_t)(r.x + 62), sy,
                 stepFit, ui::COL_DIM, ui::COL_TRACK);
  }
}

void drawDeliveryCard(NovaCanvas& c, const NovaState& st, const ui::Rect& dr) {
  const ChatDelivery& d = st.chat.delivery;
  uint16_t bd = ui::COL_BORDER;
  uint16_t icBg = COL_SENT_IC_BG;
  uint16_t icFg = ui::COL_ACCENT;
  const AaIcon* ic = &kIconCheck12;
  char title[40] = {};

  switch (d.kind) {
    case ChatDelivKind::SENT:
      bd = ui::COL_ACCENT;
      icBg = COL_SENT_IC_BG;
      icFg = ui::COL_ACCENT;
      ic = &kIconCheck12;
      snprintf(title, sizeof(title), "已送达");
      break;
    case ChatDelivKind::RUN: {
      bd = ui::COL_AMBER;
      icBg = COL_RUN_IC_BG;
      icFg = ui::COL_AMBER;
      ic = nullptr;
      uint32_t extra = (d.updatedMs > 0 && st.tel.nowMs >= d.updatedMs)
                         ? ((st.tel.nowMs - d.updatedMs) / 1000u) : 0u;
      snprintf(title, sizeof(title), "在跑 · %lu 秒", (unsigned long)(d.secs + extra));
      break;
    }
    case ChatDelivKind::REPLY:
      bd = ui::COL_ACCENT;
      icBg = COL_SENT_IC_BG;
      icFg = ui::COL_ACCENT;
      ic = &kIconCheck12;
      snprintf(title, sizeof(title), "已送达");
      break;
    case ChatDelivKind::FAIL:
      bd = ui::COL_RED;
      icBg = COL_ERR_BG;
      icFg = ui::COL_RED;
      ic = &kIconX12;
      snprintf(title, sizeof(title), "未送达");
      break;
    case ChatDelivKind::MUTE:
      bd = ui::COL_MUTED;
      icBg = COL_MUTE_IC_BG;
      icFg = ui::COL_DIM;
      ic = &kIconCircleDashed14;
      snprintf(title, sizeof(title), "它没说完");
      break;
    default:
      return;
  }

  ui::aaFillRoundRect(c, dr.x, dr.y, dr.w, dr.h, 14, ui::COL_CARD, bd);

  const int16_t icCx = (int16_t)(dr.x + 22);
  const int16_t icCy = (int16_t)(dr.y + 22);
  ui::aaFillCircle(c, icCx, icCy, 9, icBg);
  if (ic) {
    ui::drawIcon(c, *ic, (int16_t)(icCx - (int16_t)ic->w / 2),
                 (int16_t)(icCy - (int16_t)ic->h / 2), icFg);
  } else {
    ui::aaFillCircle(c, icCx, icCy, 4, icFg);
  }
  ui::drawText(c, ui::fontCjk14(), (int16_t)(dr.x + 38), (int16_t)(dr.y + 27),
               title, ui::COL_TEXT, ui::COL_CARD);

  if (d.kind == ChatDelivKind::REPLY) {
    char ago[20];
    fmtAgoText(d.secs, d.updatedMs, st.tel.nowMs, ago, sizeof(ago));
    ui::drawTextRight(c, ui::fontCjk14(), (int16_t)(dr.x + dr.w - 14), (int16_t)(dr.y + 27),
                      ago, ui::COL_MUTED, ui::COL_CARD);
  }

  const int16_t bodyW = (int16_t)(dr.w - 28);
  const int16_t bodyX = (int16_t)(dr.x + 14);
  if (d.kind == ChatDelivKind::REPLY) {
    const char* txt = d.text[0] ? d.text : "已完成";
    ui::drawWrappedUtf8(c, ui::fontCjk16(), bodyX, (int16_t)(dr.y + 60),
                        bodyW, 25, 3, txt, ui::COL_TEXT, ui::COL_CARD);
    const int16_t py = (int16_t)(dr.y + dr.h - 24);
    ui::drawIcon(c, kIconPlay12, bodyX, py, ui::COL_ACCENT);
    ui::drawText(c, ui::fontCjk14(), (int16_t)(bodyX + 16), (int16_t)(py + 11),
                 "播报", ui::COL_DIM, ui::COL_CARD);
  } else {
    char body[160] = {};
    if (d.kind == ChatDelivKind::SENT) {
      snprintf(body, sizeof(body), "已送入会话");
    } else if (d.kind == ChatDelivKind::RUN) {
      snprintf(body, sizeof(body), "它正在处理这句话，等它说完");
    } else if (d.kind == ChatDelivKind::FAIL) {
      snprintf(body, sizeof(body), "%s", d.text[0] ? d.text : "目标会话已换段，请重选");
    } else {
      snprintf(body, sizeof(body), "%s", d.text[0] ? d.text : "这轮没有可播报的内容，不是网络问题");
    }
    ui::drawWrappedUtf8(c, ui::fontCjk14(), bodyX, (int16_t)(dr.y + 60),
                        bodyW, 23, 3, body, ui::COL_DIM, ui::COL_CARD);
    ui::drawText(c, ui::fontCjk14(), bodyX, (int16_t)(dr.y + dr.h - 14),
                 "点按返回看板", ui::COL_MUTED, ui::COL_CARD);
  }
}

void drawLastSayBox(NovaCanvas& c, const NovaState& st, const ui::Rect& lr) {
  ui::aaFillRoundRect(c, lr.x, lr.y, lr.w, lr.h, 12, rgb565(8, 13, 22), ui::COL_BORDER);
  char ago[20];
  fmtAgoText(st.chat.lastSayAgeSec, st.chat.lastSayRxMs, st.tel.nowMs, ago, sizeof(ago));
  char hd[48];
  snprintf(hd, sizeof(hd), "上次播报 · %s · 点按重播", ago);
  ui::drawText(c, ui::fontCjk14(), (int16_t)(lr.x + 12), (int16_t)(lr.y + 21),
               hd, ui::COL_MUTED, rgb565(8, 13, 22));
  ui::drawIcon(c, kIconPlay12, (int16_t)(lr.x + lr.w - 22), (int16_t)(lr.y + 10), ui::COL_ACCENT);

  char line[128];
  ui::fitUtf8Line(c, ui::fontCjk14(), st.chat.lastSayText, (int16_t)(lr.w - 24), line, sizeof(line));
  ui::drawText(c, ui::fontCjk14(), (int16_t)(lr.x + 12), (int16_t)(lr.y + 44),
               line, ui::COL_DIM, rgb565(8, 13, 22));
}

void drawBoardView(NovaCanvas& c, const NovaState& st) {
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  const uint8_t n = boardCount(st);

  if (st.chat.delivery.kind != ChatDelivKind::NONE) {
    const int sIdx = deliverySessionIndex(st);
    if (sIdx >= 0) {
      const BoardSession& bs = st.board.sessions[sIdx];
      const bool sel = (strcmp(bs.id, st.board.targetId) == 0);
      drawSessionCard(c, st, bs, delivTargetRect(st), sel, false, false);
    }
    if (n > 1) {
      const ui::Rect fr = delivFoldRect(st);
      char fold[40];
      snprintf(fold, sizeof(fold), "另外 %u 个会话 · 点开", (unsigned)(n - 1));
      ui::drawTextCenteredInRect(c, ui::fontCjk14(), fr, fold, ui::COL_DIM, ui::COL_BG);
    }
    drawDeliveryCard(c, st, delivCardRect(st));
    return;
  }

  if (n == 0) {
    ui::aaFillRoundRect(c, (int16_t)(UI_SAFE_L + ox), (int16_t)(VIEW_TOP_BASE + 16 + oy),
                        (int16_t)UI_SAFE_W, 118, 14, ui::COL_CARD, ui::COL_BORDER);
    ui::drawTextCentered(c, ui::fontCjk16(), (int16_t)(UI_W / 2 + ox),
                         (int16_t)(VIEW_TOP_BASE + 64 + oy),
                         "命令方块就绪", ui::COL_TEXT, ui::COL_CARD);
    ui::drawTextCentered(c, ui::fontCjk14(), (int16_t)(UI_W / 2 + ox),
                         (int16_t)(VIEW_TOP_BASE + 94 + oy),
                         "暂无活跃 DSH 会话", ui::COL_DIM, ui::COL_CARD);
    if (st.chat.lastSayText[0]) {
      drawLastSayBox(c, st, lastSayRect(st, 0));
    }
    return;
  }

  const uint8_t showCount = (n <= 3) ? n : 3;
  const int expIdx = expandedIndex(st);
  for (uint8_t i = 0; i < showCount; i++) {
    const BoardSession& bs = st.board.sessions[i];
    const bool sel = (strcmp(bs.id, st.board.targetId) == 0);
    const bool exp = ((int)i == expIdx);
    const bool mini = (expIdx >= 0 && !exp);
    drawSessionCard(c, st, bs, boardCardRect(st, i, showCount, expIdx), sel, exp, mini);
  }

  if (expIdx < 0 && st.chat.lastSayText[0]) {
    drawLastSayBox(c, st, lastSayRect(st, showCount));
  }
}

void drawDraftView(NovaCanvas& c, const NovaState& st) {
  const ui::Rect dc = draftCardRect(st);
  ui::aaFillRoundRect(c, dc.x, dc.y, dc.w, dc.h, 16, COL_DRAFT_BG, ui::COL_ACCENT);

  ui::drawText(c, ui::fontCjk14(), (int16_t)(dc.x + 14), (int16_t)(dc.y + 24),
               "识别到", ui::COL_ACCENT, COL_DRAFT_BG);

  const char* dtxt = st.chat.draftText[0] ? st.chat.draftText : "...";
  ui::drawWrappedUtf8(c, ui::fontCjk16(), (int16_t)(dc.x + 14), (int16_t)(dc.y + 52),
                      (int16_t)(dc.w - 28), 24, 3, dtxt, ui::COL_TEXT, COL_DRAFT_BG);

  const BoardSession* target = novaBoardFind(st, st.board.targetId);
  if (target && target->state == BoardSessState::WAIT) target = nullptr;
  if (!target) target = novaBoardDefaultTarget(st);

  const ui::Rect tr = draftTargetRect(st);
  ui::aaFillRoundRect(c, tr.x, tr.y, tr.w, tr.h, 10, ui::COL_TRACK, ui::COL_BORDER);
  ui::drawText(c, ui::fontCjk14(), (int16_t)(tr.x + 10), (int16_t)(tr.y + 23),
               "发往", ui::COL_DIM, ui::COL_TRACK);

  if (target) {
    ui::aaFillCircle(c, (int16_t)(tr.x + 50), (int16_t)(tr.y + 18), 4, sessDotColor(target->state));
    char tname[48];
    ui::fitUtf8Line(c, ui::fontCjk14(), target->name, (int16_t)(tr.w - 134), tname, sizeof(tname));
    ui::drawText(c, ui::fontCjk14(), (int16_t)(tr.x + 60), (int16_t)(tr.y + 23),
                 tname, ui::COL_TEXT, ui::COL_TRACK);
  } else {
    ui::drawText(c, ui::fontCjk14(), (int16_t)(tr.x + 46), (int16_t)(tr.y + 23),
                 "暂无可用会话", ui::COL_MUTED, ui::COL_TRACK);
  }

  ui::drawTextRight(c, ui::fontCjk14(), (int16_t)(tr.x + tr.w - 22), (int16_t)(tr.y + 23),
                    "换一个", ui::COL_ACCENT, ui::COL_TRACK);
  ui::drawIcon(c, kIconChevronRight12, (int16_t)(tr.x + tr.w - 20), (int16_t)(tr.y + 12),
               ui::COL_ACCENT);

  ui::Rect rCancel{}, rPrimary{}, rSteer{};
  draftActionRects(st, target, &rCancel, &rPrimary, &rSteer);

  ui::aaFillRoundRect(c, rCancel.x, rCancel.y, rCancel.w, rCancel.h, 10,
                      ui::COL_CARD_HI, ui::COL_BORDER);
  ui::drawTextCenteredInRect(c, ui::fontCjk14(), rCancel,
                             (target && target->state == BoardSessState::RUN) ? "取消" : "取消重说",
                             ui::COL_DIM, ui::COL_CARD_HI);

  if (target && target->state == BoardSessState::RUN) {
    ui::aaFillRoundRect(c, rPrimary.x, rPrimary.y, rPrimary.w, rPrimary.h, 10,
                        ui::COL_CARD_HI, ui::COL_ACCENT);
    ui::drawTextCenteredInRect(c, ui::fontCjk14(), rPrimary, "排队", ui::COL_ACCENT, ui::COL_CARD_HI);

    ui::aaFillRoundRect(c, rSteer.x, rSteer.y, rSteer.w, rSteer.h, 10,
                        ui::COL_AMBER, ui::COL_AMBER);
    ui::drawTextCenteredInRect(c, ui::fontCjk14(), rSteer, "打断", ui::COL_BG, ui::COL_AMBER);

    ui::drawText(c, ui::fontCjk14(), (int16_t)(dc.x + 14), (int16_t)(dc.y + 232),
                 "目标在跑 · 排队等本轮，打断立即插话", ui::COL_MUTED, COL_DRAFT_BG);
  } else if (target) {
    const bool over = st.chat.draftTruncated;
    ui::aaFillRoundRect(c, rPrimary.x, rPrimary.y, rPrimary.w, rPrimary.h, 10,
                        over ? ui::COL_TRACK : ui::COL_ACCENT,
                        over ? ui::COL_BORDER : ui::COL_ACCENT);
    ui::drawTextCenteredInRect(c, ui::fontCjk14(), rPrimary, over ? "超长" : "发送",
                               over ? ui::COL_MUTED : ui::COL_BG,
                               over ? ui::COL_TRACK : ui::COL_ACCENT);

    ui::drawText(c, ui::fontCjk14(), (int16_t)(dc.x + 14), (int16_t)(dc.y + 232),
                 over ? "超过 100 字上限 · 请重说" : "确认无误后发送，永不自动倒计时",
                 over ? ui::COL_AMBER : ui::COL_MUTED, COL_DRAFT_BG);
  } else {
    ui::aaFillRoundRect(c, rPrimary.x, rPrimary.y, rPrimary.w, rPrimary.h, 10,
                        ui::COL_TRACK, ui::COL_BORDER);
    ui::drawTextCenteredInRect(c, ui::fontCjk14(), rPrimary, "暂无会话", ui::COL_MUTED, ui::COL_TRACK);

    ui::drawText(c, ui::fontCjk14(), (int16_t)(dc.x + 14), (int16_t)(dc.y + 232),
                 "请先在电脑端打开一个 DSH 会话", ui::COL_MUTED, COL_DRAFT_BG);
  }
}

void drawDock(NovaCanvas& c, const NovaState& st) {
  const ui::Rect r = dockBtnRect(st);
  if (st.rec.state == 2) {
    ui::aaFillRoundRect(c, r.x, r.y, r.w, r.h, 24, ui::COL_CARD, ui::COL_ACCENT);
    char upBuf[24];
    snprintf(upBuf, sizeof(upBuf), "上传中 %u%%", (unsigned)st.rec.uploadPct);
    ui::drawTextCentered(c, ui::fontCjk14(), (int16_t)(r.x + r.w / 2), (int16_t)(r.y + 22),
                         upBuf, ui::COL_ACCENT, ui::COL_CARD);
    ui::drawProgressBar(c, (int16_t)(r.x + 22), (int16_t)(r.y + 32),
                        (int16_t)(r.w - 44), 5, st.rec.uploadPct, ui::COL_ACCENT, ui::COL_TRACK);
  } else if (st.rec.state == 3) {
    ui::aaFillRoundRect(c, r.x, r.y, r.w, r.h, 24, ui::COL_CARD, ui::COL_AMBER);
    ui::drawTextCenteredInRect(c, ui::fontCjk16(), r, "等待回执...", ui::COL_AMBER, ui::COL_CARD);
  } else if (st.rec.state == 4) {
    ui::aaFillRoundRect(c, r.x, r.y, r.w, r.h, 24, ui::COL_CARD, ui::COL_AMBER);
    ui::drawTextCenteredInRect(c, ui::fontCjk16(), r, "识别中...", ui::COL_AMBER, ui::COL_CARD);
  } else if (st.chat.draftActive) {
    ui::aaFillRoundRect(c, r.x, r.y, r.w, r.h, 24, ui::COL_CARD, ui::COL_BORDER);
    ui::drawTextCenteredInRect(c, ui::fontCjk14(), r, "请先确认上方草稿", ui::COL_MUTED, ui::COL_CARD);
  } else if (st.rec.state == 5) {
    ui::aaFillRoundRect(c, r.x, r.y, r.w, r.h, 24, COL_ERR_BG, ui::COL_RED);
    char errRaw[48], errFit[48];
    snprintf(errRaw, sizeof(errRaw), "%s · 按住重试", st.rec.err[0] ? st.rec.err : "识别失败");
    ui::fitUtf8Line(c, ui::fontCjk14(), errRaw, (int16_t)(r.w - 28), errFit, sizeof(errFit));
    ui::drawTextCenteredInRect(c, ui::fontCjk14(), r, errFit, ui::COL_RED, COL_ERR_BG);
  } else {
    ui::aaFillRoundRect(c, r.x, r.y, r.w, r.h, 24, COL_HOLD_BG, ui::COL_ACCENT);
    const ui::TextMetrics tm = ui::measureText(c, ui::fontCjk16(), "按住说话");
    const int16_t gap = 8;
    const int16_t totalW = (int16_t)(kIconMic18.w + gap + tm.w);
    const int16_t startX = (int16_t)(r.x + (r.w - totalW) / 2);
    const int16_t micY = (int16_t)(r.y + (r.h - (int16_t)kIconMic18.h) / 2);
    ui::drawIcon(c, kIconMic18, startX, micY, ui::COL_ACCENT);
    ui::drawText(c, ui::fontCjk16(), (int16_t)(startX + kIconMic18.w + gap - tm.x1),
                 (int16_t)(r.y + (r.h - (int16_t)tm.h) / 2 - tm.y1),
                 "按住说话", ui::COL_ACCENT, COL_HOLD_BG);
  }
}

void drawRecordingOverlay(NovaCanvas& c, const NovaState& st) {
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  c.fillScreen(ui::COL_BG);

  constexpr int kBars = 15;
  constexpr int16_t barW = 4;
  constexpr int16_t barGap = 5;
  constexpr int16_t totalW = kBars * barW + (kBars - 1) * barGap;
  const int16_t x0 = (int16_t)(UI_W / 2 - totalW / 2 + ox);
  const int16_t cy = (int16_t)(164 + oy);
  const uint16_t barCol = st.board.holdCancel ? ui::COL_RED : ui::COL_ACCENT;
  const float phase = (float)(st.rec.durMs / 90u) * 0.65f;
  const float amp = 0.25f + 0.75f * ((float)(st.rec.level > 100 ? 100 : st.rec.level) / 100.0f);

  for (int i = 0; i < kBars; i++) {
    const float centerWeight = 1.0f - fabsf((float)i - 7.0f) / 8.5f;
    const float wave = 0.55f + 0.45f * fabsf(sinf((float)i * 0.85f + phase));
    int16_t h = (int16_t)(8 + lroundf(44.0f * amp * centerWeight * wave));
    if (h < 8) h = 8;
    if (h > 54) h = 54;
    ui::aaFillRoundRect(c, (int16_t)(x0 + i * (barW + barGap)), (int16_t)(cy - h / 2),
                        barW, h, 2, barCol, barCol);
  }

  uint32_t durMs = st.rec.durMs;
  if (durMs > 10000u) durMs = 10000u;
  char durBuf[16];
  snprintf(durBuf, sizeof(durBuf), "%u.%u", (unsigned)(durMs / 1000u),
           (unsigned)((durMs % 1000u) / 100u));
  ui::drawTextCentered(c, ui::fontNum46(), (int16_t)(UI_W / 2 + ox), (int16_t)(250 + oy),
                       durBuf, ui::COL_TEXT, ui::COL_BG);

  ui::drawTextCentered(c, ui::fontCjk16(), (int16_t)(UI_W / 2 + ox), (int16_t)(294 + oy),
                       st.board.holdCancel ? "松开取消" : "松开发送 · 上滑取消",
                       st.board.holdCancel ? ui::COL_RED : ui::COL_DIM, ui::COL_BG);

  ui::drawTextCentered(c, ui::fontCjk14(), (int16_t)(UI_W / 2 + ox), (int16_t)(322 + oy),
                       "最长 10 秒", ui::COL_MUTED, ui::COL_BG);
}

void drawToast(NovaCanvas& c, const NovaState& st) {
  if (!st.board.toast[0]) return;
  if (st.tel.nowMs < st.board.toastStartMs || (st.tel.nowMs - st.board.toastStartMs) >= 1500u) return;
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  const ui::TextMetrics tm = ui::measureText(c, ui::fontCjk14(), st.board.toast);
  int16_t tw = (int16_t)(tm.w + 28);
  if (tw < 96) tw = 96;
  if (tw > UI_SAFE_W) tw = UI_SAFE_W;
  const ui::Rect tr{ (int16_t)((UI_W - tw) / 2 + ox), (int16_t)(66 + oy), tw, 28 };
  ui::aaFillRoundRect(c, tr.x, tr.y, tr.w, tr.h, 14, ui::COL_CARD_HI, ui::COL_BORDER);
  ui::drawTextCenteredInRect(c, ui::fontCjk14(), tr, st.board.toast, ui::COL_TEXT, ui::COL_CARD_HI);
}

void drawChatOcean(NovaCanvas& c, const NovaState& st) {
  if (st.rec.state == 1) {
    drawRecordingOverlay(c, st);
    return;
  }
  c.fillScreen(ui::COL_BG);
  const BoardSession* target = novaBoardFind(st, st.board.targetId);
  drawHeader(c, st, target);

  if (st.chat.draftActive) {
    drawDraftView(c, st);
  } else {
    drawBoardView(c, st);
  }

  drawDock(c, st);
  drawToast(c, st);
}

const ChatOps kOceanChatOps = {
  drawChatOcean,
  boardIsHoldBtn,
  boardIsAnimating,
  boardDamage,
  boardTap,
  boardHitRect,
};

}  // namespace

const ChatOps& chatOpsOcean() { return kOceanChatOps; }

}  // namespace ui::themes
