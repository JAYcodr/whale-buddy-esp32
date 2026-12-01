#include "ui/themes/home_shared.h"
#include "ui/themes/theme_ops.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

namespace ui::themes {

using namespace ui::themes::home_shared;

namespace {

void drawStageContent(NovaCanvas& c, const NovaState& st, const NovaSettings& cfg, uint32_t frame,
                      int16_t* outDx, int16_t* outDy, int16_t* outDw, int16_t* outDh) {
  HomeState& hs = homeState();
  pageHomeTick(st, cfg, frame, hs.idleResting);

  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  const int16_t cx = (int16_t)(hs.petX + 0.5f) + ox;

  float diff = hs.targetX - hs.petX;
  bool walking = (diff < -1.2f || diff > 1.2f);
  int16_t hop = walking ? (int16_t)(fabsf(sinf(frame * 0.28f)) * 2.0f) : 0;
  const int16_t bob = waitBobPx(st, walking);
  const int16_t bottomY = PET_BASE_Y + oy - hop - bob;

  const int16_t sprW = nvaFrameWidth();
  const int16_t sprH = nvaFrameHeight();
  int16_t halfW = (sprW / 2) + 12;
  if (halfW < 88) halfW = 88;
  int16_t curX0 = cx - halfW;
  int16_t curX1 = cx + halfW;
  int16_t curY0 = bottomY - sprH - 12;
  int16_t curY1 = PET_BASE_Y + oy + 6;

  bool showBubble = (hs.bubbleBuf[0] && hs.bubbleUntilMs != 0 && (int32_t)(hs.bubbleUntilMs - st.tel.nowMs) > 0);
  if (hs.bubbleBuf[0] && !showBubble && hs.bubbleUntilMs != 0) {
    hs.bubbleBuf[0] = '\0';
    hs.bubbleUntilMs = 0;
  }

  int16_t bx = 12, by = STAGE_TOP + 6, bw = 120;
  if (showBubble) {
    ui::TextMetrics bm = ui::measureText(c, ui::fontCjk14(), hs.bubbleBuf);
    bw = (int16_t)bm.w + 26;
    if (bw > UI_W - 24) bw = UI_W - 24;
    bx = cx - bw / 2;
    if (bx < 12) bx = 12;
    if (bx + bw > UI_W - 12) bx = UI_W - 12 - bw;

    by = bottomY - sprH - 36;
    if (by < STAGE_TOP + 2) by = STAGE_TOP + 2;
    if (by > STAGE_BOTTOM - 34) by = STAGE_BOTTOM - 34;

    if (bx - 2 < curX0) curX0 = bx - 2;
    if (bx + bw + 2 > curX1) curX1 = bx + bw + 2;
    if (by - 2 < curY0) curY0 = by - 2;
  }

  if (curX0 < 0) curX0 = 0;
  if (curX1 > UI_W) curX1 = UI_W;
  if (curY0 < STAGE_TOP) curY0 = STAGE_TOP;
  if (curY1 > STAGE_BOTTOM) curY1 = STAGE_BOTTOM;

  int16_t uX0 = hs.hasPrevBox ? (curX0 < hs.prevX0 ? curX0 : hs.prevX0) : 0;
  int16_t uY0 = hs.hasPrevBox ? (curY0 < hs.prevY0 ? curY0 : hs.prevY0) : STAGE_TOP;
  int16_t uX1 = hs.hasPrevBox ? (curX1 > hs.prevX1 ? curX1 : hs.prevX1) : UI_W;
  int16_t uY1 = hs.hasPrevBox ? (curY1 > hs.prevY1 ? curY1 : hs.prevY1) : STAGE_BOTTOM;

  hs.prevX0 = curX0; hs.prevY0 = curY0; hs.prevX1 = curX1; hs.prevY1 = curY1;
  hs.hasPrevBox = true;

  c.fillRect(uX0, uY0, uX1 - uX0, uY1 - uY0, ui::COL_BG);

  const float t = frame * 0.06f;
  const bool busy = (st.live.run > 0 || st.live.wait > 0);
  const uint16_t auraCol = st.live.wait > 0 ? ui::COL_AMBER : (busy ? ui::COL_MINT : ui::COL_ACCENT);

  for (int i = 0; i < 3; i++) {
    float a = t * (busy ? 1.25f : 0.65f) + i * 2.0944f;
    int16_t px = cx + (int16_t)(cosf(a) * 76.0f);
    int16_t py = (bottomY - 88) + (int16_t)(sinf(a * 1.15f) * 38.0f);
    if (px >= curX0 + 3 && px <= curX1 - 3 && py >= curY0 + 3 && py <= curY1 - 3) {
      ui::aaFillCircle(c, px, py, (i & 1) ? 2 : 3, (i & 1) ? ui::COL_MINT : ui::COL_ACCENT);
    }
  }

  if (hs.sparkFrames > 0) {
    float prog = 1.0f - (float)hs.sparkFrames / 24.0f;
    for (int i = 0; i < 6; i++) {
      float a = prog * 0.7f + i * 1.0472f;
      int d = 44 + (int)(prog * 38.0f);
      int16_t sx = cx + (int16_t)(cosf(a) * d);
      int16_t sy = (bottomY - 92) + (int16_t)(sinf(a) * d) - (int16_t)(prog * 12.0f);
      if (sx >= curX0 + 4 && sx <= curX1 - 4 && sy >= curY0 + 4 && sy <= curY1 - 4) {
        drawSpark(c, sx, sy, (i & 1) ? ui::COL_MINT : ui::COL_GOLD, (hs.sparkFrames > 12) ? 3 : 2);
      }
    }
    hs.sparkFrames--;
  }

  const NvaAnimKey activeState = nvaActiveState();
  const bool flipX = hs.facingRight && spriteAllowsMirror(activeState, cfg.petKind);
  float squashY = calcSquashScaleY(st.tel.nowMs);
  if (!nvaDraw(c, cx, bottomY, flipX, squashY)) {
    ui::aaFillCircle(c, cx, bottomY - 76, 36, auraCol);
    ui::aaFillCircle(c, cx - 10, bottomY - 86, 9, rgb565(224, 246, 255));
  }

  // 熟睡阶段在头顶斜上方画缓慢上浮淡出的 Zzz 微粒子，严格包在脏矩形 curX0..curY1 内。
  if (activeState == NvaAnimKey::SLEEP) {
    const float dir = flipX ? -1.0f : 1.0f;
    for (int i = 0; i < 3; i++) {
      float u = fmodf((float)frame * 0.022f + (float)i * 0.333f, 1.0f);
      float env = (u < 0.25f) ? (u / 0.25f) : (1.0f - (u - 0.25f) / 0.75f);
      if (env < 0.08f) continue;
      uint8_t alpha = (uint8_t)(env * 210.0f);
      uint16_t zCol = ui::blend565(ui::COL_BG, (i == 1) ? ui::COL_ACCENT : ui::COL_VIOLET, alpha);
      int16_t zx = (int16_t)(cx + dir * (28.0f + u * 24.0f + sinf(u * 6.283f) * 3.0f))
                   - (flipX ? 10 : 0);
      int16_t zy = (int16_t)(bottomY - 116 - u * 34.0f);
      if (zx < curX0 + 2 || zx + 14 > curX1 - 2) continue;
      if (zy - 16 < curY0 + 2 || zy + 2 > curY1 - 2) continue;
      if (showBubble && zy - 16 < by + 30 && zx + 14 > bx - 2 && zx < bx + bw + 2) continue;
      ui::drawText(c, ui::fontAscii14(), zx, zy, (u > 0.55f) ? "Z" : "z", zCol, ui::COL_BG);
    }
  }

  if (showBubble) {
    ui::aaFillRoundRect(c, bx, by, bw, 28, 14, ui::COL_CARD_HI, ui::COL_ACCENT);
    ui::drawTextCenteredInRect(c, ui::fontCjk14(), { bx, by, bw, 28 }, hs.bubbleBuf, ui::COL_TEXT, ui::COL_CARD_HI);
  }

  if (outDx) *outDx = uX0;
  if (outDy) *outDy = uY0;
  if (outDw) *outDw = uX1 - uX0;
  if (outDh) *outDh = uY1 - uY0;
}

void drawStatusPill(NovaCanvas& c, const NovaState& st, const NovaSettings& cfg) {
  HomeState& hs = homeState();
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);

  uint16_t dotCol = ui::COL_ACCENT;
  char tagBuf[48] = "待机陪伴中";
  if (hs.demoAnim >= 0) {
    dotCol = ui::COL_VIOLET;
    copyUtf8Safe(tagBuf, sizeof(tagBuf), demoTagLabel(hs.demoAnim));
  } else if (st.live.wait > 0) {
    dotCol = ui::COL_AMBER;
    copyUtf8Safe(tagBuf, sizeof(tagBuf), "等待确认");
  } else if (st.live.run > 0) {
    dotCol = ui::COL_MINT;
    const NvaAnimKey work = pageHomeWorkAnimForTool(st.live.lastTool);
    if (st.live.activeModel[0]) {
      const char* verb = (work == NvaAnimKey::CODING) ? "敲码"
                       : (work == NvaAnimKey::ARCHIVE ? "归档" : "执行");
      char raw[48];
      snprintf(raw, sizeof(raw), "%s · %s", verb, st.live.activeModel);
      ui::fitUtf8Line(c, ui::fontCjk14(), raw, 224, tagBuf, sizeof(tagBuf));
    } else {
      const char* label = (work == NvaAnimKey::CODING) ? "努力敲码中"
                        : (work == NvaAnimKey::ARCHIVE ? "清点归档中"
                        : (work == NvaAnimKey::WORKING ? "忙碌处理中" : "思考执行中"));
      copyUtf8Safe(tagBuf, sizeof(tagBuf), label);
    }
  } else if (st.live.turnError) {
    dotCol = ui::COL_RED;
    copyUtf8Safe(tagBuf, sizeof(tagBuf), "上轮执行异常");
  } else if (nvaActiveState() == NvaAnimKey::SLEEP) {
    dotCol = ui::COL_VIOLET;
    copyUtf8Safe(tagBuf, sizeof(tagBuf), "打盹小憩中");
  } else if (nvaActiveState() == NvaAnimKey::YAWN) {
    dotCol = ui::COL_VIOLET;
    copyUtf8Safe(tagBuf, sizeof(tagBuf), "犯困打哈欠...");
  } else if (cfg.choreoEnabled && st.choreo.nSteps > 0 && st.choreo.mood[0]) {
    dotCol = ui::COL_ACCENT;
    copyUtf8Safe(tagBuf, sizeof(tagBuf), st.choreo.mood);
  } else if (!st.net.wifiConnected || !st.net.mqttConnected) {
    dotCol = ui::COL_ACCENT;
    copyUtf8Safe(tagBuf, sizeof(tagBuf), "本地陪伴中");
  }

  ui::TextMetrics tm = ui::measureText(c, ui::fontCjk14(), tagBuf);
  int16_t pw = (int16_t)tm.w + 34;
  if (pw > 280) pw = 280;
  int16_t px = (int16_t)((UI_W - pw) / 2 + ox);
  int16_t py = (int16_t)(308 + oy);
  ui::drawCard(c, px, py, pw, 28, ui::COL_CARD, ui::COL_BORDER, 14);
  ui::aaFillCircle(c, px + 12, py + 14, 3, dotCol);
  ui::drawTextCenteredInRect(c, ui::fontCjk14(), { (int16_t)(px + 18), py, (int16_t)(pw - 22), 28 },
                             tagBuf, ui::COL_DIM, ui::COL_CARD);
}


void drawHomeOcean(NovaCanvas& c, const NovaState& st, const NovaSettings& cfg, uint32_t frame) {
  HomeState& hs = homeState();
  c.fillScreen(ui::COL_BG);
  ui::drawTopBar(c, st, 1);
  hs.hasPrevBox = false;
  drawStageContent(c, st, cfg, frame, nullptr, nullptr, nullptr, nullptr);
  drawStatusPill(c, st, cfg);

  // 异常详情浮层：点码头展开，铺在舞台区上。码头本身只有两行，
  // 完整原因（最多 errMsg 136 字节）靠这块看全，不挤占日常布局。
  if (st.live.dockExpanded && st.live.turnError && st.live.errMsg[0]) {
    drawDockDetail(c, st);
  }

  // 几何走 dockRect()：码头不能再往上涨（胶囊底边 336，顶边须 ≥340），
  // 所以有扩展信息时只长 8px，靠第二行前缀放会话名，不新开一行。
  const ui::Rect dock = dockRect(st);
  const bool hasDetail = (st.live.sessTitle[0] || st.live.lastTool[0]);
  const int16_t dockX = dock.x;
  const int16_t dockY = dock.y;
  const int16_t dockW = dock.w;
  const int16_t dockH = dock.h;
  uint16_t dockBd = st.live.turnError ? ui::COL_RED : (st.live.wait > 0 ? ui::COL_AMBER : ui::COL_BORDER);
  ui::drawCard(c, dockX, dockY, dockW, dockH, ui::COL_CARD, dockBd, 18);

  const bool hostLinked = (st.net.wifiConnected && st.net.mqttConnected && st.net.lastMqttRxMs > 0);
  if (hostLinked) {
    char statsLine[64];
    snprintf(statsLine, sizeof(statsLine), "运行 %u · 等待 %u · 会话 %u", st.live.run, st.live.wait, st.live.sess);
    const int16_t row1Y = (int16_t)(dockY + 30);
    const int16_t row2Y = (int16_t)(dockY + (hasDetail ? 60 : 66));
    ui::drawText(c, ui::fontCjk14(), dockX + 16, row1Y, statsLine, ui::COL_TEXT, ui::COL_CARD);

    if (st.live.ctxPct >= 0) {
      char ctxBuf[16];
      snprintf(ctxBuf, sizeof(ctxBuf), "CTX %d%%", st.live.ctxPct);
      uint16_t ctxCol = st.live.ctxPct >= 80 ? ui::COL_RED : (st.live.ctxPct >= 60 ? ui::COL_AMBER : ui::COL_MINT);
      ui::TextMetrics cm = ui::measureText(c, ui::fontAscii14(), ctxBuf);
      int16_t pw = (int16_t)cm.w + 18;
      int16_t px = (int16_t)(dockX + dockW - 14 - pw);
      int16_t py = (int16_t)(dockY + 12);
      ui::aaFillRoundRect(c, px, py, pw, 24, 12, rgb565(18, 30, 48), rgb565(18, 30, 48));
      ui::drawTextCenteredInRect(c, ui::fontAscii14(), { px, py, pw, 24 }, ctxBuf, ctxCol, rgb565(18, 30, 48));
    }

    // 第二行：异常时优先给原因原文，其余情况给当前消息。
    // 异常带「▾」角标：点码头展开全文（dockExpanded），否则这一行只能装一句话。
    char metaLine[160];
    uint16_t metaCol = ui::COL_DIM;
    int16_t metaMaxW = (int16_t)(dockX + dockW - 14 - (dockX + 16));

    // 会话名做第二行的前缀（灰色小字），而不是跟 CTX 抢第一行右端。
    // 宽度按可用空间分：给标题最多 55%，剩下的留给内容；
    // 以前写死 108px，实战里「issue 核查与复盘」被砍成「issue 核查与...」。
    int16_t metaX = (int16_t)(dockX + 16);
    if (st.live.sessTitle[0]) {
      int16_t avail = (int16_t)(dockX + dockW - 14 - metaX);
      if (st.live.turnError) avail = (int16_t)(avail - 62);  // 给「详情」角标让位
      int16_t titleMaxW = (int16_t)(avail * 55 / 100);
      if (titleMaxW < 90) titleMaxW = 90;

      char titleBuf[56];
      ui::fitUtf8Line(c, ui::fontCjk14(), st.live.sessTitle, titleMaxW, titleBuf, sizeof(titleBuf));
      ui::drawText(c, ui::fontCjk14(), metaX, row2Y, titleBuf, ui::COL_MUTED, ui::COL_CARD);
      ui::TextMetrics tm = ui::measureText(c, ui::fontCjk14(), titleBuf);
      metaX = (int16_t)(metaX + tm.w + 10);
      metaMaxW = (int16_t)(metaMaxW - (tm.w + 10));
    }

    // 异常时右侧有「详情」角标，正文得先把那 62px 让出来，
    // 否则正文会顶到角标底下糊成一团。
    if (st.live.turnError) {
      metaMaxW = (int16_t)(metaMaxW - 62);
    }

    if (st.live.turnError) {
      const char* errTxt = st.live.errMsg[0] ? st.live.errMsg : (st.live.msg[0] ? st.live.msg : "本轮异常结束，请检查主机");
      ui::fitUtf8Line(c, ui::fontCjk14(), errTxt, metaMaxW, metaLine, sizeof(metaLine));
      metaCol = ui::COL_RED;
    } else if ((st.live.run > 0 || st.live.wait > 0) && st.live.msg[0]) {
      ui::fitUtf8Line(c, ui::fontCjk14(), st.live.msg, metaMaxW, metaLine, sizeof(metaLine));
      metaCol = (st.live.wait > 0) ? ui::COL_AMBER : ui::COL_ACCENT;
    } else if (st.live.activeModel[0]) {
      char raw[80];
      snprintf(raw, sizeof(raw), "当前模型 · %s", st.live.activeModel);
      ui::fitUtf8Line(c, ui::fontCjk14(), raw, metaMaxW, metaLine, sizeof(metaLine));
    } else if (st.live.msg[0] && strcmp(st.live.msg, "待命中") != 0) {
      ui::fitUtf8Line(c, ui::fontCjk14(), st.live.msg, metaMaxW, metaLine, sizeof(metaLine));
    } else if (st.live.sessTitle[0]) {
      // 有会话名但没有活动消息时，第二行留给工具名，别重复标题。
      if (st.live.lastTool[0]) snprintf(metaLine, sizeof(metaLine), "工具 %s", st.live.lastTool);
      else metaLine[0] = '\0';
    } else {
      snprintf(metaLine, sizeof(metaLine), "%s",
               pet::profile(cfg.petKind).tapHint);
    }
    if (metaLine[0]) {
      ui::drawText(c, ui::fontCjk14(), metaX, row2Y, metaLine, metaCol, ui::COL_CARD);
    }
    if (st.live.turnError) {
      ui::drawTextRight(c, ui::fontCjk14(), dockX + dockW - 14, row2Y,
                        st.live.dockExpanded ? "收起" : "详情", ui::COL_RED, ui::COL_CARD);
    }

  } else {
    ui::drawText(c, ui::fontCjk14(), dockX + 16, dockY + 30, "离线陪伴模式 · 本地交互就绪", ui::COL_TEXT, ui::COL_CARD);
    ui::drawText(c, ui::fontCjk14(), dockX + 16, dockY + 62,
                 pet::profile(cfg.petKind).offlineHint,
                 ui::COL_DIM, ui::COL_CARD);
  }
}

ui::Rect oceanDockHitRect(const NovaState& st) {
  return dockRect(st);
}

void oceanStageHitBounds(int16_t oy, int16_t* outTop, int16_t* outBot, int16_t* outPetTop) {
  *outTop = STAGE_TOP;
  *outBot = STAGE_BOTTOM;
  *outPetTop = (int16_t)(104 + oy);
}

void oceanSetDecision(const char*, uint8_t, uint32_t) {}
bool oceanTakeDecisionExpired(uint32_t) { return false; }
void oceanOnThemeChange() {}

const HomeOps kOceanHomeOps = {
  drawHomeOcean,
  drawStageContent,
  oceanDockHitRect,
  oceanStageHitBounds,
  oceanSetDecision,
  oceanTakeDecisionExpired,
  oceanOnThemeChange,
};

}  // namespace

const HomeOps& homeOpsOcean() { return kOceanHomeOps; }

}  // namespace ui::themes
