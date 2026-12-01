#pragma once

#include <stdio.h>
#include <string.h>

#include "model/state.h"
#include "ui/pages.h"
#include "ui/theme.h"

namespace ui::themes::chat_shared {

constexpr int16_t HDR_TOP_BASE     = 62;
constexpr int16_t VIEW_TOP_BASE    = 108;
constexpr int16_t VIEW_BOT_BASE    = 374;
constexpr int16_t DOCK_BTN_Y_BASE  = UI_H - 64;  // 384..432 = UI_SAFE_B
constexpr int16_t DOCK_BTN_H       = 48;

constexpr int16_t CARD_PAD_X       = 12;
constexpr int16_t CARD_GAP         = 6;
constexpr int16_t COMPACT_CARD_H   = 62;
constexpr int16_t MINI_CARD_H      = 38;
constexpr int16_t LAST_SAY_H       = 56;
constexpr int16_t DELIV_SESS_H     = 62;
constexpr int16_t DELIV_FOLD_H     = 22;
constexpr int16_t DELIV_CARD_H     = 164;

constexpr int16_t DRAFT_CARD_Y     = 114;
constexpr int16_t DRAFT_CARD_H     = 248;

constexpr uint16_t COL_ACTIVE_BG   = rgb565(26, 42, 68);
constexpr uint16_t COL_DRAFT_BG    = rgb565(16, 28, 46);
constexpr uint16_t COL_HOLD_BG     = rgb565(8, 28, 44);
constexpr uint16_t COL_WAIT_BG     = rgb565(24, 20, 10);
constexpr uint16_t COL_ERR_BG      = rgb565(46, 14, 22);
constexpr uint16_t COL_SENT_IC_BG  = rgb565(16, 44, 62);
constexpr uint16_t COL_RUN_IC_BG   = rgb565(48, 38, 12);
constexpr uint16_t COL_MUTE_IC_BG  = rgb565(24, 32, 46);

inline uint8_t boardCount(const NovaState& st) {
  return (st.board.nSessions <= MAX_BOARD_SESSIONS)
           ? st.board.nSessions
           : (uint8_t)MAX_BOARD_SESSIONS;
}

inline uint16_t sessDotColor(BoardSessState s) {
  switch (s) {
    case BoardSessState::RUN:  return ui::COL_ACCENT;
    case BoardSessState::WAIT: return ui::COL_AMBER;
    case BoardSessState::ERR:  return ui::COL_RED;
    case BoardSessState::IDLE:
    default:                   return ui::COL_MUTED;
  }
}

inline void fmtSessTime(const BoardSession& s, uint32_t nowMs, uint32_t boardRxMs,
                        char* out, size_t cap) {
  if (s.state == BoardSessState::RUN) {
    uint32_t extra = (boardRxMs > 0 && nowMs >= boardRxMs) ? ((nowMs - boardRxMs) / 1000u) : 0u;
    uint32_t sec = s.elapsedSec + extra;
    uint32_t m = sec / 60u;
    uint32_t r = sec % 60u;
    snprintf(out, cap, "跑着 %lu:%02lu", (unsigned long)m, (unsigned long)r);
  } else if (s.state == BoardSessState::WAIT) {
    snprintf(out, cap, "等审批");
  } else if (s.state == BoardSessState::ERR) {
    snprintf(out, cap, "异常");
  } else {
    snprintf(out, cap, "停着");
  }
}

inline void fmtAgoText(uint32_t baseSec, uint32_t rxMs, uint32_t nowMs, char* out, size_t cap) {
  uint32_t extra = (rxMs > 0 && nowMs >= rxMs) ? ((nowMs - rxMs) / 1000u) : 0u;
  uint32_t sec = baseSec + extra;
  if (sec < 10u) {
    snprintf(out, cap, "刚刚");
  } else if (sec < 60u) {
    snprintf(out, cap, "%lu 秒前", (unsigned long)sec);
  } else {
    snprintf(out, cap, "%lu 分钟前", (unsigned long)(sec / 60u));
  }
}

inline int expandedIndex(const NovaState& st) {
  if (!st.board.expandedId[0]) return -1;
  const uint8_t n = boardCount(st);
  for (uint8_t i = 0; i < n; i++) {
    if (strcmp(st.board.sessions[i].id, st.board.expandedId) == 0) return (int)i;
  }
  return -1;
}

inline int16_t expandedCardHeight(const BoardSession& s) {
  uint8_t steps = (s.nSteps <= MAX_SESS_STEPS) ? s.nSteps : (uint8_t)MAX_SESS_STEPS;
  if (steps == 0) return 86;
  return (int16_t)(86 + 10 + (int16_t)steps * 20 + 6);
}

inline int deliverySessionIndex(const NovaState& st) {
  const uint8_t n = boardCount(st);
  if (n == 0) return -1;
  const char* id = st.chat.delivery.targetId[0] ? st.chat.delivery.targetId : st.board.targetId;
  if (id && id[0]) {
    for (uint8_t i = 0; i < n; i++) {
      if (strcmp(st.board.sessions[i].id, id) == 0) return (int)i;
    }
  }
  return 0;
}

inline ui::Rect dockBtnRect(const NovaState& st) {
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  return ui::Rect{
    (int16_t)(UI_SAFE_L + ox),
    (int16_t)(DOCK_BTN_Y_BASE + oy),
    (int16_t)UI_SAFE_W,
    DOCK_BTN_H,
  };
}

inline ui::Rect headerBadgeRect(const NovaState& st, const char* txt) {
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  int16_t w = 52;
  if (txt && txt[0]) {
    size_t len = strlen(txt);
    w = (int16_t)(len * 8 + 20);
    if (w < 50) w = 50;
    if (w > 110) w = 110;
  }
  return ui::Rect{
    (int16_t)(UI_SAFE_R + ox - w),
    (int16_t)(HDR_TOP_BASE + 5 + oy),
    w,
    26,
  };
}

inline void computeHeaderBadge(const NovaState& st, char* outTxt, size_t cap,
                               uint16_t* outBg, uint16_t* outBd, uint16_t* outFg,
                               bool* outHasWait) {
  const uint8_t n = boardCount(st);
  uint8_t waits = 0;
  uint8_t runs = 0;
  for (uint8_t i = 0; i < n; i++) {
    if (st.board.sessions[i].state == BoardSessState::WAIT) waits++;
    else if (st.board.sessions[i].state == BoardSessState::RUN) runs++;
  }
  if (outHasWait) *outHasWait = (waits > 0);
  if (waits > 0) {
    snprintf(outTxt, cap, "%u 项待批", (unsigned)waits);
    *outBg = COL_WAIT_BG;
    *outBd = ui::COL_AMBER;
    *outFg = ui::COL_AMBER;
  } else if (runs > 0) {
    snprintf(outTxt, cap, "%u 个在跑", (unsigned)runs);
    *outBg = ui::COL_CARD;
    *outBd = ui::COL_BORDER;
    *outFg = ui::COL_ACCENT;
  } else {
    snprintf(outTxt, cap, "空闲");
    *outBg = ui::COL_CARD;
    *outBd = ui::COL_BORDER;
    *outFg = ui::COL_DIM;
  }
}

inline ui::Rect boardCardRect(const NovaState& st, uint8_t idx, uint8_t showCount, int expIdx) {
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  int16_t y = (int16_t)(VIEW_TOP_BASE + oy);
  for (uint8_t i = 0; i < showCount; i++) {
    int16_t h = COMPACT_CARD_H;
    if (expIdx >= 0) {
      h = ((int)i == expIdx) ? expandedCardHeight(st.board.sessions[i]) : MINI_CARD_H;
    }
    if (i == idx) {
      return ui::Rect{ (int16_t)(UI_SAFE_L + ox), y, (int16_t)UI_SAFE_W, h };
    }
    y = (int16_t)(y + h + CARD_GAP);
  }
  return ui::Rect{ 0, 0, 0, 0 };
}

inline ui::Rect lastSayRect(const NovaState& st, uint8_t showCount) {
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  int16_t y = (int16_t)(VIEW_TOP_BASE + oy);
  if (showCount > 0) {
    y = (int16_t)(y + showCount * COMPACT_CARD_H + (showCount - 1) * CARD_GAP + 8);
  }
  if (y + LAST_SAY_H > VIEW_BOT_BASE + oy) {
    y = (int16_t)(VIEW_BOT_BASE + oy - LAST_SAY_H);
  }
  return ui::Rect{ (int16_t)(UI_SAFE_L + ox), y, (int16_t)UI_SAFE_W, LAST_SAY_H };
}

inline ui::Rect delivTargetRect(const NovaState& st) {
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  return ui::Rect{
    (int16_t)(UI_SAFE_L + ox),
    (int16_t)(VIEW_TOP_BASE + oy),
    (int16_t)UI_SAFE_W,
    DELIV_SESS_H,
  };
}

inline ui::Rect delivFoldRect(const NovaState& st) {
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  return ui::Rect{
    (int16_t)(UI_SAFE_L + ox),
    (int16_t)(VIEW_TOP_BASE + DELIV_SESS_H + 4 + oy),
    (int16_t)UI_SAFE_W,
    DELIV_FOLD_H,
  };
}

inline ui::Rect delivCardRect(const NovaState& st) {
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  const bool hasSess = (boardCount(st) > 0);
  const bool hasFold = (boardCount(st) > 1);
  int16_t y = (int16_t)(VIEW_TOP_BASE + oy);
  if (hasSess) y = (int16_t)(y + DELIV_SESS_H + 4);
  if (hasFold) y = (int16_t)(y + DELIV_FOLD_H + 4);
  int16_t h = (int16_t)(VIEW_BOT_BASE + oy - y - 4);
  if (h > DELIV_CARD_H) h = DELIV_CARD_H;
  if (h < 120) h = 120;
  return ui::Rect{ (int16_t)(UI_SAFE_L + ox), y, (int16_t)UI_SAFE_W, h };
}

inline ui::Rect draftCardRect(const NovaState& st) {
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  return ui::Rect{
    (int16_t)(UI_SAFE_L + ox),
    (int16_t)(DRAFT_CARD_Y + oy),
    (int16_t)UI_SAFE_W,
    DRAFT_CARD_H,
  };
}

inline ui::Rect draftTargetRect(const NovaState& st) {
  const ui::Rect dc = draftCardRect(st);
  return ui::Rect{ (int16_t)(dc.x + 14), (int16_t)(dc.y + 122), (int16_t)(dc.w - 28), 36 };
}

inline void draftActionRects(const NovaState& st, const BoardSession* target,
                             ui::Rect* outCancel, ui::Rect* outPrimary, ui::Rect* outSteer) {
  const ui::Rect dc = draftCardRect(st);
  const int16_t bx = (int16_t)(dc.x + 14);
  const int16_t bw = (int16_t)(dc.w - 28);
  const int16_t by = (int16_t)(dc.y + 170);
  const int16_t bh = 40;
  if (target && target->state == BoardSessState::RUN) {
    const int16_t gap = 8;
    const int16_t w3 = (int16_t)((bw - 2 * gap) / 3);
    if (outCancel)  *outCancel  = ui::Rect{ bx, by, w3, bh };
    if (outPrimary) *outPrimary = ui::Rect{ (int16_t)(bx + w3 + gap), by, w3, bh };
    if (outSteer)   *outSteer   = ui::Rect{ (int16_t)(bx + 2 * (w3 + gap)), by, (int16_t)(bw - 2 * (w3 + gap)), bh };
  } else {
    const int16_t gap = 10;
    const int16_t w2 = (int16_t)((bw - gap) / 2);
    if (outCancel)  *outCancel  = ui::Rect{ bx, by, w2, bh };
    if (outPrimary) *outPrimary = ui::Rect{ (int16_t)(bx + w2 + gap), by, (int16_t)(bw - w2 - gap), bh };
    if (outSteer)   *outSteer   = ui::Rect{ 0, 0, 0, 0 };
  }
}

inline bool boardIsHoldBtn(int16_t x, int16_t y, const NovaState& st) {
  if (st.rec.state == 1 || st.chat.draftActive) return false;
  return dockBtnRect(st).contains(x, y);
}

inline bool boardIsAnimating(const NovaState&) { return false; }

inline int boardDamage(const NovaState&, ui::Rect*, int) { return 0; }

inline UiAction boardTap(int16_t x, int16_t y, const NovaState& st) {
  if (st.rec.state == 1) return UiAction{};

  if (st.chat.draftActive) {
    if (draftTargetRect(st).contains(x, y)) {
      return UiAction{ UiAction::CHAT_DRAFT_CYCLE_TARGET, 0 };
    }
    const BoardSession* target = novaBoardFind(st, st.board.targetId);
    if (target && target->state == BoardSessState::WAIT) target = nullptr;
    if (!target) target = novaBoardDefaultTarget(st);

    ui::Rect rCancel{}, rPrimary{}, rSteer{};
    draftActionRects(st, target, &rCancel, &rPrimary, &rSteer);
    if (rCancel.contains(x, y)) return UiAction{ UiAction::CHAT_DRAFT_CANCEL, 0 };
    if (target && rPrimary.contains(x, y)) return UiAction{ UiAction::CHAT_DRAFT_SEND_MODE, 0 };
    if (target && target->state == BoardSessState::RUN && rSteer.contains(x, y)) {
      return UiAction{ UiAction::CHAT_DRAFT_SEND_MODE, 1 };
    }
    return UiAction{};
  }

  char badgeTxt[24] = {};
  uint16_t bg = 0, bd = 0, fg = 0;
  bool hasWait = false;
  computeHeaderBadge(st, badgeTxt, sizeof(badgeTxt), &bg, &bd, &fg, &hasWait);
  if (hasWait && headerBadgeRect(st, badgeTxt).contains(x, y)) {
    return UiAction{ UiAction::CHAT_OPEN_APPROVAL, 0 };
  }

  if (st.chat.delivery.kind != ChatDelivKind::NONE) {
    if (boardCount(st) > 0 && delivTargetRect(st).contains(x, y)) {
      return UiAction{ UiAction::CHAT_DELIVERY_DISMISS, 0 };
    }
    if (boardCount(st) > 1 && delivFoldRect(st).contains(x, y)) {
      return UiAction{ UiAction::CHAT_DELIVERY_DISMISS, 0 };
    }
    if (delivCardRect(st).contains(x, y)) {
      if (st.chat.delivery.kind == ChatDelivKind::REPLY) {
        return UiAction{ UiAction::CHAT_REPLAY_LAST, 0 };
      }
      return UiAction{ UiAction::CHAT_DELIVERY_DISMISS, 0 };
    }
    return UiAction{};
  }

  const uint8_t n = boardCount(st);
  const uint8_t showCount = (n <= 3) ? n : 3;
  const int expIdx = expandedIndex(st);
  for (uint8_t i = 0; i < showCount; i++) {
    if (boardCardRect(st, i, showCount, expIdx).contains(x, y)) {
      return UiAction{ UiAction::CHAT_SELECT_SESS, (int)i };
    }
  }
  if (expIdx < 0 && st.chat.lastSayText[0] && lastSayRect(st, showCount).contains(x, y)) {
    return UiAction{ UiAction::CHAT_REPLAY_LAST, 1 };
  }
  return UiAction{};
}

inline bool boardHitRect(int16_t x, int16_t y, const NovaState& st, ui::Rect* out) {
  if (!out || st.rec.state == 1) return false;

  if (st.chat.draftActive) {
    if (draftTargetRect(st).contains(x, y)) { *out = draftTargetRect(st); return true; }
    const BoardSession* target = novaBoardFind(st, st.board.targetId);
    if (target && target->state == BoardSessState::WAIT) target = nullptr;
    if (!target) target = novaBoardDefaultTarget(st);
    ui::Rect rCancel{}, rPrimary{}, rSteer{};
    draftActionRects(st, target, &rCancel, &rPrimary, &rSteer);
    if (rCancel.contains(x, y)) { *out = rCancel; return true; }
    if (target && rPrimary.contains(x, y)) { *out = rPrimary; return true; }
    if (target && target->state == BoardSessState::RUN && rSteer.contains(x, y)) { *out = rSteer; return true; }
    return false;
  }

  char badgeTxt[24] = {};
  uint16_t bg = 0, bd = 0, fg = 0;
  bool hasWait = false;
  computeHeaderBadge(st, badgeTxt, sizeof(badgeTxt), &bg, &bd, &fg, &hasWait);
  if (hasWait && headerBadgeRect(st, badgeTxt).contains(x, y)) {
    *out = headerBadgeRect(st, badgeTxt);
    return true;
  }

  if (st.chat.delivery.kind != ChatDelivKind::NONE) {
    if (boardCount(st) > 0 && delivTargetRect(st).contains(x, y)) {
      *out = delivTargetRect(st);
      return true;
    }
    if (boardCount(st) > 1 && delivFoldRect(st).contains(x, y)) {
      *out = delivFoldRect(st);
      return true;
    }
    if (delivCardRect(st).contains(x, y)) {
      *out = delivCardRect(st);
      return true;
    }
    return false;
  }

  const uint8_t n = boardCount(st);
  const uint8_t showCount = (n <= 3) ? n : 3;
  const int expIdx = expandedIndex(st);
  for (uint8_t i = 0; i < showCount; i++) {
    const ui::Rect cr = boardCardRect(st, i, showCount, expIdx);
    if (cr.contains(x, y)) {
      *out = cr;
      return true;
    }
  }
  if (expIdx < 0 && st.chat.lastSayText[0] && lastSayRect(st, showCount).contains(x, y)) {
    *out = lastSayRect(st, showCount);
    return true;
  }
  return false;
}

}  // namespace ui::themes::chat_shared
