#include "ui/pages.h"
#include "ui/themes/theme_ops.h"
#include "ui/tide_palette.h"

#include <math.h>
#include <stdio.h>

namespace ui::themes {
namespace {

constexpr int16_t kRuleTop    = 96;
constexpr int16_t kCardY      = 106;
constexpr int16_t kCardH      = 180;
constexpr int16_t kCardHdrY   = 26;
constexpr int16_t kCardRuleY  = 40;
constexpr int16_t kCardSpineW = 4;
constexpr int16_t kCardPadL   = 18;
constexpr int16_t kCardPadR   = 16;

constexpr int16_t kBtnY       = 302;
constexpr int16_t kBtnH       = 82;
constexpr int16_t kHintBase   = 412;

constexpr int16_t kWaveBars   = 25;
constexpr int16_t kWaveBarW   = 4;
constexpr int16_t kWaveBarGap = 5;

void drawMicIcon(NovaCanvas& c, int16_t cx, int16_t cy, uint16_t col) {
  c.fillRect((int16_t)(cx - 2), (int16_t)(cy - 10), 4, 1, col);
  c.fillRect((int16_t)(cx - 3), (int16_t)(cy - 9), 6, 9, col);
  c.fillRect((int16_t)(cx - 2), (int16_t)(cy + 0), 4, 1, col);
  c.fillRect((int16_t)(cx - 6), (int16_t)(cy - 4), 2, 6, col);
  c.fillRect((int16_t)(cx + 4), (int16_t)(cy - 4), 2, 6, col);
  c.fillRect((int16_t)(cx - 5), (int16_t)(cy + 2), 10, 2, col);
  c.fillRect((int16_t)(cx - 3), (int16_t)(cy + 4), 6, 1, col);
  c.fillRect((int16_t)(cx - 1), (int16_t)(cy + 5), 2, 3, col);
  c.fillRect((int16_t)(cx - 5), (int16_t)(cy + 8), 10, 2, col);
}

void drawPulseDot(NovaCanvas& c, int16_t cx, int16_t cy, uint32_t nowMs,
                  uint16_t coreCol, uint16_t bgCol) {
  const float pulse = 0.5f + 0.5f * sinf((float)nowMs * 0.0085f);
  const uint8_t haloAlpha = (uint8_t)(48 + lroundf(90.0f * pulse));
  ui::aaFillCircle(c, cx, cy, 5, ui::blend565(bgCol, coreCol, haloAlpha));
  ui::aaFillCircle(c, cx, cy, 2, coreCol);
}

void drawMiniLevelMeter(NovaCanvas& c, int16_t rightX, int16_t cy, uint8_t level,
                        uint16_t cardBg) {
  constexpr int16_t kSegs = 5;
  constexpr int16_t kSegW = 5;
  constexpr int16_t kSegH = 8;
  constexpr int16_t kSegGap = 3;
  const int16_t totalW = (int16_t)(kSegs * kSegW + (kSegs - 1) * kSegGap);
  const int16_t x0 = (int16_t)(rightX - totalW);
  const int16_t y0 = (int16_t)(cy - kSegH / 2);
  const uint8_t lvl = level > 100 ? 100 : level;
  const int lit = (lvl == 0) ? 0 : (1 + (int)lvl * (kSegs - 1) / 100);
  const uint16_t offCol = ui::blend565(cardBg, ui::tide::WHITE, 55);
  for (int i = 0; i < kSegs; i++) {
    c.fillRect((int16_t)(x0 + i * (kSegW + kSegGap)), y0, kSegW, kSegH,
               (i < lit) ? ui::tide::WHITE : offCol);
  }
  ui::drawTextRight(c, ui::fontAscii14(), (int16_t)(x0 - 8), (int16_t)(cy + 5),
                    "MIC", ui::tide::dimOn(cardBg), cardBg);
}

void drawWaveformStage(NovaCanvas& c, const NovaState& st, int16_t ix, int16_t iw,
                       int16_t cx, int16_t waveCy, uint16_t cardBg) {
  c.fillRect(ix, waveCy, iw, 1, ui::tide::lineOn(cardBg));

  const uint8_t rawLvl = st.rec.level > 100 ? 100 : st.rec.level;
  const float amp = 0.24f + 0.76f * ((float)rawLvl / 100.0f);
  const float phase = (float)st.tel.nowMs * 0.0072f;
  const int16_t totalW = (int16_t)(kWaveBars * kWaveBarW + (kWaveBars - 1) * kWaveBarGap);
  const int16_t bx0 = (int16_t)(cx - totalW / 2);
  const float mid = (float)(kWaveBars - 1) * 0.5f;

  for (int i = 0; i < kWaveBars; i++) {
    const float u = ((float)i - mid) / mid;
    const float env = 0.22f + 0.78f * expf(-2.4f * u * u);
    const float w1 = fabsf(sinf((float)i * 0.52f + phase));
    const float w2 = fabsf(sinf((float)i * 1.15f - phase * 1.42f));
    const float wave = 0.24f + 0.76f * (0.62f * w1 + 0.38f * w2);

    int16_t h = (int16_t)(6 + lroundf(52.0f * amp * env * wave));
    if (h < 6) h = 6;
    if (h > 58) h = 58;
    if (h & 1) h++;

    const int16_t x = (int16_t)(bx0 + i * (kWaveBarW + kWaveBarGap));
    const int16_t y = (int16_t)(waveCy - h / 2);
    const uint16_t col = (h < 14) ? ui::blend565(cardBg, ui::tide::WHITE, 145)
                       : (h < 28) ? ui::blend565(cardBg, ui::tide::WHITE, 210)
                                  : ui::tide::WHITE;
    c.fillRect(x, y, kWaveBarW, h, col);
  }
}

void drawCenteredDuration(NovaCanvas& c, uint32_t durMs, int16_t cx, int16_t baseY,
                          uint16_t numCol, uint16_t unitCol, uint16_t bgCol) {
  if (durMs > 60000u) durMs = 60000u;
  char numBuf[12];
  snprintf(numBuf, sizeof(numBuf), "%u.%u", (unsigned)(durMs / 1000u),
           (unsigned)((durMs % 1000u) / 100u));
  const int16_t numW = (int16_t)ui::textAdvance(c, ui::fontNum24(), numBuf);
  const int16_t unitW = (int16_t)ui::textAdvance(c, ui::fontAscii14(), "s");
  constexpr int16_t kGap = 3;
  const int16_t x0 = (int16_t)(cx - (numW + kGap + unitW) / 2);
  ui::drawText(c, ui::fontNum24(), x0, baseY, numBuf, numCol, bgCol);
  ui::drawText(c, ui::fontAscii14(), (int16_t)(x0 + numW + kGap), baseY, "s", unitCol, bgCol);
}

void drawTide(NovaCanvas& c, const NovaState& st) {
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  const int16_t cx = (int16_t)(UI_W / 2 + ox);

  const bool rec = (st.rec.state == 1);
  const bool cancel = rec && st.ui.holdCancel;
  const bool uploading = (st.rec.state == 2);
  const bool processing = (st.rec.state == 3 || st.rec.state == 4);
  const bool hasErr = (st.rec.state == 5 || (st.rec.state == 0 && st.dictate.status == 2));
  const bool hasOk = (!rec && !uploading && !processing && !hasErr &&
                      st.dictate.status == 1 && st.dictate.text[0]);

  // 潮汐状态淹没底色：默认钴蓝 / 录音夜汐 / 取消或失败绯红
  uint16_t bg = ui::tide::BG_COBALT;
  uint16_t cardBg = ui::tide::SURF_DEEP;
  if (cancel || hasErr) {
    bg = ui::tide::BG_CRIMSON;
    cardBg = ui::blend565(ui::tide::BG_CRIMSON, ui::tide::SURF_DARK, 95);
  } else if (rec) {
    bg = ui::tide::BG_NIGHT;
    cardBg = ui::tide::SURF_DARK;
  }
  const uint16_t dimCol = ui::tide::dimOn(bg);
  const uint16_t lineCol = ui::tide::lineOn(bg);
  const uint16_t cardDim = ui::tide::dimOn(cardBg);
  const uint16_t cardLine = ui::tide::lineOn(cardBg);

  c.fillRect(0, 0, UI_W, UI_H, bg);
  ui::tide::drawTopStrip(c, st, uiPageRingIndex(UiPage::DICTATE), bg, uiPageRingCount());

  // ── 标题区 + 右上角零圆角状态块 ────────────────────────────────────────
  ui::drawText(c, ui::fontCjk16(), (int16_t)(UI_SAFE_L + ox), (int16_t)(66 + oy),
               "语音听写", ui::tide::WHITE, bg);
  ui::drawText(c, ui::fontAscii14(), (int16_t)(UI_SAFE_L + ox), (int16_t)(86 + oy),
               "VOICE // CURSOR", dimCol, bg);

  const char* badgeTxt = "就绪";
  if (cancel) badgeTxt = "取消";
  else if (rec) badgeTxt = "录音中";
  else if (uploading) badgeTxt = "上传中";
  else if (processing) badgeTxt = "识别中";
  else if (hasErr) badgeTxt = "失败";
  else if (hasOk) badgeTxt = "已上屏";
  const ui::TextMetrics bm = ui::measureText(c, ui::fontCjk14(), badgeTxt);
  const int16_t badgeW = (int16_t)(bm.w + 20);
  const ui::Rect badge{ (int16_t)(UI_SAFE_R - badgeW + ox), (int16_t)(54 + oy), badgeW, 26 };
  c.fillRect(badge.x, badge.y, badge.w, badge.h, cardBg);
  c.drawRect(badge.x, badge.y, badge.w, badge.h, ui::tide::WHITE);
  ui::drawTextCenteredInRect(c, ui::fontCjk14(), badge, badgeTxt, ui::tide::WHITE, cardBg);

  c.fillRect((int16_t)(UI_SAFE_L + ox), (int16_t)(kRuleTop + oy), UI_SAFE_W, 1, lineCol);

  // ── 主状态卡（零圆角深层块 + 4px 纯白左脊线）───────────────────────────
  const ui::Rect card{ (int16_t)(UI_SAFE_L + ox), (int16_t)(kCardY + oy), UI_SAFE_W, kCardH };
  c.fillRect(card.x, card.y, card.w, card.h, cardBg);
  c.drawRect(card.x, card.y, card.w, card.h, cardLine);
  c.fillRect(card.x, card.y, kCardSpineW, card.h, ui::tide::WHITE);

  const int16_t ix = (int16_t)(card.x + kCardPadL);
  const int16_t rx = (int16_t)(card.x + card.w - kCardPadR);
  const int16_t iw = (int16_t)(rx - ix);
  const int16_t hdrBase = (int16_t)(card.y + kCardHdrY);
  const int16_t ruleY = (int16_t)(card.y + kCardRuleY);

  if (rec) {
    if (cancel) {
      ui::drawText(c, ui::fontCjk14(), ix, hdrBase, "! 取消录音", ui::tide::WHITE, cardBg);
      char durBuf[12];
      uint32_t durMs = st.rec.durMs > 60000u ? 60000u : st.rec.durMs;
      snprintf(durBuf, sizeof(durBuf), "%u.%us", (unsigned)(durMs / 1000u),
               (unsigned)((durMs % 1000u) / 100u));
      ui::drawTextRight(c, ui::fontAscii14(), rx, hdrBase, durBuf, ui::tide::WHITE, cardBg);
      c.fillRect(ix, ruleY, iw, 1, cardLine);

      ui::drawTextCentered(c, ui::fontCjk16(), cx, (int16_t)(card.y + 104),
                           "松手即可放弃本次录音", ui::tide::WHITE, cardBg);
      ui::drawTextCentered(c, ui::fontCjk14(), cx, (int16_t)(card.y + 136),
                           "音频不会被识别或发送", cardDim, cardBg);
    } else {
      drawPulseDot(c, (int16_t)(ix + 5), (int16_t)(hdrBase - 5), st.tel.nowMs,
                   ui::tide::WHITE, cardBg);
      ui::drawText(c, ui::fontCjk14(), (int16_t)(ix + 17), hdrBase, "正在录音",
                   ui::tide::WHITE, cardBg);
      drawMiniLevelMeter(c, rx, (int16_t)(hdrBase - 5), st.rec.level, cardBg);
      c.fillRect(ix, ruleY, iw, 1, cardLine);

      drawWaveformStage(c, st, ix, iw, cx, (int16_t)(card.y + 96), cardBg);
      drawCenteredDuration(c, st.rec.durMs, cx, (int16_t)(card.y + 158),
                           ui::tide::WHITE, cardDim, cardBg);
    }
  } else if (uploading) {
    ui::drawText(c, ui::fontCjk14(), ix, hdrBase, "上传音频", ui::tide::WHITE, cardBg);
    char pctBuf[10];
    uint8_t pct = st.rec.uploadPct > 100 ? 100 : st.rec.uploadPct;
    snprintf(pctBuf, sizeof(pctBuf), "%u%%", (unsigned)pct);
    ui::drawTextRight(c, ui::fontAscii18(), rx, hdrBase, pctBuf, ui::tide::WHITE, cardBg);
    c.fillRect(ix, ruleY, iw, 1, cardLine);

    ui::tide::drawBlockBar(c, ix, (int16_t)(card.y + 94), iw, 12, pct, cardBg);
    ui::drawTextCentered(c, ui::fontCjk14(), cx, (int16_t)(card.y + 140),
                         "正在发送录音到电脑宿主", cardDim, cardBg);
  } else if (processing) {
    ui::drawText(c, ui::fontCjk14(), ix, hdrBase, "识别并上屏", ui::tide::WHITE, cardBg);
    ui::drawTextRight(c, ui::fontAscii14(), rx, hdrBase, "ASR", cardDim, cardBg);
    c.fillRect(ix, ruleY, iw, 1, cardLine);

    const uint32_t step = (st.tel.nowMs / 240u) % 3u;
    constexpr int16_t kBrickW = 16;
    constexpr int16_t kBrickH = 6;
    constexpr int16_t kBrickGap = 8;
    const int16_t bx0 = (int16_t)(cx - (3 * kBrickW + 2 * kBrickGap) / 2);
    const int16_t by = (int16_t)(card.y + 82);
    for (uint32_t i = 0; i < 3; i++) {
      const uint16_t col = (i == step) ? ui::tide::WHITE
                         : (((i + 2u) % 3u == step) ? cardDim : cardLine);
      c.fillRect((int16_t)(bx0 + (int16_t)i * (kBrickW + kBrickGap)), by, kBrickW, kBrickH, col);
    }
    ui::drawTextCentered(c, ui::fontCjk16(), cx, (int16_t)(card.y + 124),
                         "正在转写语音...", ui::tide::WHITE, cardBg);
    ui::drawTextCentered(c, ui::fontCjk14(), cx, (int16_t)(card.y + 152),
                         "请保持电脑输入焦点窗口", cardDim, cardBg);
  } else if (hasErr) {
    const char* err = st.rec.err[0]
                          ? st.rec.err
                          : (st.dictate.err[0] ? st.dictate.err : "未知错误");
    ui::drawText(c, ui::fontCjk14(), ix, hdrBase, "! 上屏失败", ui::tide::WHITE, cardBg);
    ui::drawTextRight(c, ui::fontAscii14(), rx, hdrBase, "RETRY", cardDim, cardBg);
    c.fillRect(ix, ruleY, iw, 1, cardLine);

    ui::drawWrappedUtf8(c, ui::fontCjk16(), ix, (int16_t)(card.y + 72), iw, 26, 3, err,
                        ui::tide::WHITE, cardBg);
    ui::drawText(c, ui::fontCjk14(), ix, (int16_t)(card.y + 162),
                 "按住下方按钮可重新尝试", cardDim, cardBg);
  } else if (hasOk) {
    ui::drawText(c, ui::fontCjk14(), ix, hdrBase, "已上屏", ui::tide::WHITE, cardBg);
    if (st.dictate.lastMs > 0) {
      char msBuf[20];
      snprintf(msBuf, sizeof(msBuf), "%lums", (unsigned long)st.dictate.lastMs);
      ui::drawTextRight(c, ui::fontAscii14(), rx, hdrBase, msBuf, cardDim, cardBg);
    }
    c.fillRect(ix, ruleY, iw, 1, cardLine);

    ui::drawWrappedUtf8(c, ui::fontCjk16(), ix, (int16_t)(card.y + 72), iw, 26, 3,
                        st.dictate.text, ui::tide::WHITE, cardBg);
    ui::drawText(c, ui::fontCjk14(), ix, (int16_t)(card.y + 162),
                 "已写入电脑光标处", cardDim, cardBg);
  } else {
    ui::drawText(c, ui::fontCjk14(), ix, hdrBase, "待命就绪", ui::tide::WHITE, cardBg);
    ui::drawTextRight(c, ui::fontAscii14(), rx, hdrBase, "CURSOR", cardDim, cardBg);
    c.fillRect(ix, ruleY, iw, 1, cardLine);

    ui::drawText(c, ui::fontCjk16(), ix, (int16_t)(card.y + 82), "按住下方按钮说话",
                 ui::tide::WHITE, cardBg);
    ui::drawText(c, ui::fontCjk14(), ix, (int16_t)(card.y + 116), "松手后自动识别语音",
                 cardDim, cardBg);
    ui::drawText(c, ui::fontCjk14(), ix, (int16_t)(card.y + 144), "结果直接写入电脑光标处",
                 cardDim, cardBg);
  }

  // ── 主操作按钮（零圆角高对比反白大键，与 dictateBtnRect 100% 重合）──────
  const ui::Rect btn{ (int16_t)(UI_SAFE_L + ox), (int16_t)(kBtnY + oy), UI_SAFE_W, kBtnH };
  const int16_t bcy = (int16_t)(btn.y + btn.h / 2);
  if (rec) {
    if (cancel) {
      c.fillRect(btn.x, btn.y, btn.w, btn.h, ui::tide::WHITE);
      ui::drawTextCenteredInRect(c, ui::fontCjk16(), btn, "松手取消录音",
                                 ui::tide::BG_CRIMSON, ui::tide::WHITE);
    } else {
      c.fillRect(btn.x, btn.y, btn.w, btn.h, ui::tide::SURF_DARK);
      c.drawRect(btn.x, btn.y, btn.w, btn.h, ui::tide::WHITE);
      c.drawRect((int16_t)(btn.x + 1), (int16_t)(btn.y + 1),
                 (int16_t)(btn.w - 2), (int16_t)(btn.h - 2), ui::tide::WHITE);
      const char* label = "松手完成听写";
      const ui::TextMetrics tm = ui::measureText(c, ui::fontCjk16(), label);
      constexpr int16_t kDotR = 5;
      constexpr int16_t kGap = 10;
      const int16_t totalW = (int16_t)(kDotR * 2 + kGap + (int16_t)tm.w);
      const int16_t sx = (int16_t)(cx - totalW / 2);
      const int16_t ty = (int16_t)(btn.y + (btn.h - (int16_t)tm.h) / 2 - tm.y1);
      drawPulseDot(c, (int16_t)(sx + kDotR), bcy, st.tel.nowMs,
                   ui::tide::WHITE, ui::tide::SURF_DARK);
      ui::drawText(c, ui::fontCjk16(), (int16_t)(sx + kDotR * 2 + kGap - tm.x1), ty,
                   label, ui::tide::WHITE, ui::tide::SURF_DARK);
    }
  } else if (uploading || processing) {
    c.fillRect(btn.x, btn.y, btn.w, btn.h, cardBg);
    c.drawRect(btn.x, btn.y, btn.w, btn.h, lineCol);
    ui::drawTextCenteredInRect(c, ui::fontCjk16(), btn,
                               uploading ? "正在上传..." : "识别处理中...",
                               cardDim, cardBg);
  } else {
    const uint16_t inkOnWhite = hasErr ? ui::tide::BG_CRIMSON : ui::tide::BG_COBALT;
    c.fillRect(btn.x, btn.y, btn.w, btn.h, ui::tide::WHITE);
    const char* label = "按住说话";
    const ui::TextMetrics tm = ui::measureText(c, ui::fontCjk16(), label);
    constexpr int16_t kIconW = 14;
    constexpr int16_t kGap = 10;
    const int16_t totalW = (int16_t)(kIconW + kGap + (int16_t)tm.w);
    const int16_t sx = (int16_t)(cx - totalW / 2);
    const int16_t ty = (int16_t)(btn.y + (btn.h - (int16_t)tm.h) / 2 - tm.y1);
    drawMicIcon(c, (int16_t)(sx + kIconW / 2), bcy, inkOnWhite);
    ui::drawText(c, ui::fontCjk16(), (int16_t)(sx + kIconW + kGap - tm.x1), ty,
                 label, inkOnWhite, ui::tide::WHITE);
  }

  // ── 底部辅助提示行 ─────────────────────────────────────────────────────
  const char* hint = "按住说话 · 上滑可随时取消";
  uint16_t hintCol = dimCol;
  if (rec) {
    hint = cancel ? "向下滑回按钮可继续录音" : "松手立即上屏 · 向上滑动取消";
    hintCol = ui::tide::WHITE;
  } else if (uploading || processing) {
    hint = "请勿切换电脑输入焦点";
  } else if (hasErr) {
    hint = "请检查权限或网络后重试";
    hintCol = ui::tide::WHITE;
  } else if (hasOk) {
    hint = "继续按住可再次听写";
  }
  ui::drawTextCentered(c, ui::fontCjk14(), cx, (int16_t)(kHintBase + oy), hint, hintCol, bg);
}

}  // namespace

const DictateOps& dictateOpsTide() {
  static const DictateOps ops{ drawTide };
  return ops;
}

}  // namespace ui::themes
