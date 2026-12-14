#include "model/state.h"
#include <stdio.h>
#include <string.h>

#ifndef NOVA_HOST_SIM
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#endif

namespace {
NovaState s_state;
#ifndef NOVA_HOST_SIM
SemaphoreHandle_t s_mtx = nullptr;
#endif
}  // namespace

void novaStateInit(const char* devId, const char* fwVer) {
#ifndef NOVA_HOST_SIM
  if (!s_mtx) s_mtx = xSemaphoreCreateMutex();
#endif
  novaStateLock();
  memset(&s_state, 0, sizeof(s_state));
  if (devId) strncpy(s_state.net.deviceId, devId, sizeof(s_state.net.deviceId) - 1);
  if (fwVer) strncpy(s_state.net.fwVer, fwVer, sizeof(s_state.net.fwVer) - 1);
  s_state.live.ctxPct = -1;
  s_state.rec.gainDb = 24;
  s_state.rec.peakDb = -96.0f;
  s_state.rec.rmsDb = -96.0f;
  strncpy(s_state.live.msg, "等待连接 DSH 宿主...", sizeof(s_state.live.msg) - 1);
  strncpy(s_state.rank.src, "ModelDial", sizeof(s_state.rank.src) - 1);
  strncpy(s_state.rank.lic, "CC BY 4.0", sizeof(s_state.rank.lic) - 1);
  novaStateUnlock();
}

void novaStateLock() {
#ifndef NOVA_HOST_SIM
  if (s_mtx) xSemaphoreTake(s_mtx, portMAX_DELAY);
#endif
}

void novaStateUnlock() {
#ifndef NOVA_HOST_SIM
  if (s_mtx) xSemaphoreGive(s_mtx);
#endif
}

NovaState& novaStateUnsafeRef() { return s_state; }

void novaStateRead(NovaState* out) {
  if (!out) return;
  novaStateLock();
  *out = s_state;
  novaStateUnlock();
}

void novaStateSync(NovaState* out) {
  if (!out) return;
  const bool first = !out->ui.synced;
  novaStateLock();
  out->net = s_state.net;
  out->tel = s_state.tel;
  out->rec = s_state.rec;
  if (first || out->live.gen     != s_state.live.gen)     out->live     = s_state.live;
  if (first || out->quota.gen    != s_state.quota.gen)    out->quota    = s_state.quota;
  if (first || out->rank.gen     != s_state.rank.gen)     out->rank     = s_state.rank;
  if (first || out->approval.gen != s_state.approval.gen) out->approval = s_state.approval;
  if (first || out->choreo.gen   != s_state.choreo.gen)   out->choreo   = s_state.choreo;
  if (first || out->tokens.gen   != s_state.tokens.gen)   out->tokens   = s_state.tokens;
  if (first || out->chat.gen     != s_state.chat.gen)     out->chat     = s_state.chat;
  if (first || out->dictate.gen  != s_state.dictate.gen)  out->dictate  = s_state.dictate;
  if (first || out->board.gen    != s_state.board.gen)    out->board    = s_state.board;
  novaStateUnlock();
  out->ui.synced = true;
}

size_t novaSafeUtf8Copy(char* dst, size_t cap, const char* src) {
  if (!dst || cap == 0) return 0;
  if (!src) { dst[0] = '\0'; return 0; }
  size_t i = 0;
  while (src[i]) {
    uint8_t b = (uint8_t)src[i];
    size_t len = 1;
    if ((b & 0xE0) == 0xC0) len = 2;
    else if ((b & 0xF0) == 0xE0) len = 3;
    else if ((b & 0xF8) == 0xF0) len = 4;
    if (i + len >= cap) break;
    bool valid = true;
    for (size_t k = 1; k < len; k++) {
      if (((uint8_t)src[i + k] & 0xC0) != 0x80) { valid = false; break; }
    }
    if (!valid) break;
    i += len;
  }
  memcpy(dst, src, i);
  dst[i] = '\0';
  return i;
}

bool novaRecCheckWaitTimeout(NovaState& st, uint32_t nowMs) {
  if ((st.rec.state != 3 && st.rec.state != 4) || st.rec.waitStartMs == 0) return false;
  const bool waitAck = (st.rec.state == 3);
  const uint32_t timeoutMs = waitAck ? NOVA_REC_ACK_TIMEOUT_MS : NOVA_REC_ASR_TIMEOUT_MS;
  if (nowMs < st.rec.waitStartMs || (uint32_t)(nowMs - st.rec.waitStartMs) < timeoutMs) return false;
  st.rec.state = 5;
  st.rec.waitStartMs = 0;
  snprintf(st.rec.err, sizeof(st.rec.err), "%s", waitAck ? "回执超时" : "识别超时");
  if (st.rec.mode == 1) {
    st.dictate.status = 2;
    st.dictate.lastId = st.rec.clipId;
    st.dictate.updatedMs = nowMs;
    snprintf(st.dictate.err, sizeof(st.dictate.err), "%s", st.rec.err);
    st.dictate.gen++;
  }
  st.rec.gen++;
  return true;
}

bool novaChatCheckDelivTimeout(NovaState& st, uint32_t nowMs) {
  if (!st.chat.waitingReply || st.chat.delivery.updatedMs == 0) return false;
  if (nowMs < st.chat.delivery.updatedMs ||
      (uint32_t)(nowMs - st.chat.delivery.updatedMs) < NOVA_CHAT_DELIV_TIMEOUT_MS) {
    return false;
  }
  st.chat.waitingReply = false;
  st.chat.pendingClipId = 0;
  st.chat.delivery.kind = ChatDelivKind::FAIL;
  novaSafeUtf8Copy(st.chat.delivery.text, sizeof(st.chat.delivery.text),
                   "回复超时，未收到宿主回执");
  st.chat.delivery.updatedMs = nowMs;
  st.chat.gen++;
  st.board.gen++;
  return true;
}

const BoardSession* novaBoardFind(const NovaState& st, const char* id) {
  if (!id || !id[0]) return nullptr;
  const uint8_t n = (st.board.nSessions <= MAX_BOARD_SESSIONS)
                      ? st.board.nSessions
                      : (uint8_t)MAX_BOARD_SESSIONS;
  for (uint8_t i = 0; i < n; i++) {
    if (strcmp(st.board.sessions[i].id, id) == 0) {
      return &st.board.sessions[i];
    }
  }
  return nullptr;
}

const BoardSession* novaBoardDefaultTarget(const NovaState& st) {
  const uint8_t n = (st.board.nSessions <= MAX_BOARD_SESSIONS)
                      ? st.board.nSessions
                      : (uint8_t)MAX_BOARD_SESSIONS;
  for (uint8_t i = 0; i < n; i++) {
    if (st.board.sessions[i].state == BoardSessState::IDLE) return &st.board.sessions[i];
  }
  for (uint8_t i = 0; i < n; i++) {
    if (st.board.sessions[i].state == BoardSessState::ERR) return &st.board.sessions[i];
  }
  for (uint8_t i = 0; i < n; i++) {
    if (st.board.sessions[i].state == BoardSessState::RUN) return &st.board.sessions[i];
  }
  return nullptr;
}

const BoardSession* novaBoardCycleTarget(const NovaState& st, const char* curId) {
  const uint8_t n = (st.board.nSessions <= MAX_BOARD_SESSIONS)
                      ? st.board.nSessions
                      : (uint8_t)MAX_BOARD_SESSIONS;
  int curIdx = -1;
  if (curId && curId[0]) {
    for (uint8_t i = 0; i < n; i++) {
      if (strcmp(st.board.sessions[i].id, curId) == 0) {
        curIdx = (int)i;
        break;
      }
    }
  }
  for (uint8_t step = 1; step <= n; step++) {
    const uint8_t idx = (uint8_t)((curIdx + (int)step) % (int)n);
    if (st.board.sessions[idx].state != BoardSessState::WAIT) {
      return &st.board.sessions[idx];
    }
  }
  return nullptr;
}
