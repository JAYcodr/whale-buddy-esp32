#include "ui/pages.h"
#include "ui/theme.h"
#include "ui/themes/theme_ops.h"

#include <math.h>
#include <stdio.h>

namespace ui::themes {
namespace {

constexpr int16_t kCardY      = 106;
constexpr int16_t kCardH      = 180;
constexpr int16_t kCardHdrY   = 26;
constexpr int16_t kCardRuleY  = 40;
constexpr int16_t kCardPadL   = 18;
constexpr int16_t kCardPadR   = 16;

constexpr int16_t kBtnY       = 302;
constexpr int16_t kBtnH       = 82;
constexpr int16_t kHintBase   = 412;

constexpr int16_t kWaveBars   = 21;
constexpr int16_t kWaveBarW   = 5;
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
  const uint8_t haloAlpha = (uint8_t)(42 + lroundf(90.0f * pulse));
  ui::aaFillCircle(c, cx, cy, 5, ui::blend565(bgCol, coreCol, haloAlpha));
  ui::aaFillCircle(c, cx, cy, 2, coreCol);
}

void drawMiniLevelMeter(NovaCanvas& c, int16_t rightX, int16_t cy, uint8_t level) {
  constexpr int16_t kSegs = 5;
  constexpr int16_t kSegW = 5;
  constexpr int16_t kSegH = 8;
  constexpr int16_t kSegGap = 3;
  const int16_t totalW = (int16_t)(kSegs * kSegW + (kSegs - 1) * kSegGap);
  const int16_t x0 = (int16_t)(rightX - totalW);
  const int16_t y0 = (int16_t)(cy - kSegH / 2);
  const uint8_t lvl = level > 100 ? 100 : level;
  const int lit = (lvl == 0) ? 0 : (1 + (int)lvl * (kSegs - 1) / 100);
  for (int i = 0; i < kSegs; i++) {
    uint16_t col = ui::COL_TRACK;
    if (i < lit) col = (i >= 3) ? ui::COL_MINT : ui::COL_ACCENT;
    c.fillRect((int16_t)(x0 + i * (kSegW + kSegGap)), y0, kSegW, kSegH, col);
  }
  ui::drawTextRight(c, ui::fontAscii14(), (int16_t)(x0 - 8), (int16_t)(cy + 5),
                    "MIC", ui::COL_DIM, ui::COL_CARD);
}

void drawWaveformStage(NovaCanvas& c, const NovaState& st, int16_t ix, int16_t iw,
                       int16_t cx, int16_t waveCy) {
  c.fillRect(ix, waveCy, iw, 1, ui::COL_BORDER);
  const uint8_t rawLvl = st.rec.level > 100 ? 100 : st.rec.level;
  const float amp = 0.24f + 0.76f * ((float)rawLvl / 100.0f);
  const float phase = (float)st.tel.nowMs * 0.0072f;
  const int16_t totalW = (int16_t)(kWaveBars * kWaveBarW + (kWaveBars - 1) * kWaveBarGap);
  const int16_t bx0 = (int16_t)(cx - totalW / 2);
  const float mid = (float)(kWaveBars - 1) * 0.5f;

  for (int i = 0; i < kWaveBars; i++) {
    const float u = ((float)i - mid) / mid;
    const float env = 0.22f + 0.78f * expf(-2.4f * u * u);
    const float w1 = fabsf(sinf((float)i * 0.54f + phase));
    const float w2 = fabsf(sinf((float)i * 1.18f - phase * 1.42f));
    const float wave = 0.24f + 0.76f * (0.62f * w1 + 0.38f * w2);

    int16_t h = (int16_t)(8 + lroundf(48.0f * amp * env * wave));
    if (h < 8) h = 8;
    if (h > 56) h = 56;
    if (h & 1) h++;

    const int16_t x = (int16_t)(bx0 + i * (kWaveBarW + kWaveBarGap));
    const int16_t y = (int16_t)(waveCy - h / 2);
    uint16_t col = ui::COL_ACCENT;
    if (h < 16) col = ui::blend565(ui::COL_CARD, ui::COL_ACCENT, 150);
    else if (h >= 34) col = ui::blend565(ui::COL_ACCENT, ui::COL_MINT, 90);
    ui::aaFillRoundRect(c, x, y, kWaveBarW, h, 2, col, col);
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

void drawOcean(NovaCanvas& c, const NovaState& st) {
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  const int16_t cx = (int16_t)(UI_W / 2 + ox);

  c.fillRect(0, 0, UI_W, UI_H, ui::COL_BG);
  ui::drawTopBar(c, st, uiPageRingIndex(UiPage::DICTATE), uiPageRingCount());

  const bool rec = (st.rec.state == 1);
  const bool uploading = (st.rec.state == 2);
  const bool processing = (st.rec.state == 3 || st.rec.state == 4);
  const bool hasErr = (st.rec.state == 5 || (st.rec.state == 0 && st.dictate.status == 2));
  const bool hasOk = (!rec && !uploading && !processing && !hasErr &&
                      st.dictate.status == 1 && st.dictate.text[0]);

  // ── 页面标题 + 右上角胶囊状态徽章 ──────────────────────────────────────
  ui::drawText(c, ui::fontCjk16(), (int16_t)(UI_SAFE_L + ox), (int16_t)(78 + oy),
               "语音听写", ui::COL_TEXT, ui::COL_BG);
  ui::drawText(c, ui::fontCjk14(), (int16_t)(UI_SAFE_L + ox), (int16_t)(98 + oy),
               "语音直写 · 电脑光标", ui::COL_DIM, ui::COL_BG);

  const char* pillTxt = "就绪";
  uint16_t pillCol = ui::COL_ACCENT;
  if (rec) {
    pillTxt = st.ui.holdCancel ? "取消" : "录音中";
    pillCol = st.ui.holdCancel ? ui::COL_RED : ui::COL_ACCENT;
  } else if (uploading) {
    pillTxt = "上传中";
    pillCol = ui::COL_ACCENT;
  } else if (processing) {
    pillTxt = "识别中";
    pillCol = ui::COL_AMBER;
  } else if (hasErr) {
    pillTxt = "失败";
    pillCol = ui::COL_RED;
  } else if (hasOk) {
    pillTxt = "已上屏";
    pillCol = ui::COL_MINT;
  }
  const ui::TextMetrics pm = ui::measureText(c, ui::fontCjk14(), pillTxt);
  const int16_t pillW = (int16_t)(pm.w + 22);
  const ui::Rect pill{ (int16_t)(UI_SAFE_R - pillW + ox), (int16_t)(66 + oy), pillW, 26 };
  const uint16_t pillBg = ui::blend565(ui::COL_BG, pillCol, 34);
  ui::aaFillRoundRect(c, pill.x, pill.y, pill.w, pill.h, 13, pillBg, pillCol);
  ui::drawTextCenteredInRect(c, ui::fontCjk14(), pill, pillTxt, pillCol, pillBg);

  // ── 主状态卡（圆角玻璃卡片 + 左侧语义色条 + 统一顶栏）─────────────────
  const ui::Rect card{ (int16_t)(UI_SAFE_L + ox), (int16_t)(kCardY + oy), UI_SAFE_W, kCardH };
  uint16_t border = ui::COL_BORDER;
  uint16_t spine = ui::COL_ACCENT;
  if (rec) {
    border = st.ui.holdCancel ? ui::COL_RED : ui::COL_ACCENT;
    spine = border;
  } else if (uploading || processing) {
    border = ui::COL_BORDER;
    spine = ui::COL_AMBER;
  } else if (hasErr) {
    border = ui::COL_RED;
    spine = ui::COL_RED;
  } else if (hasOk) {
    border = ui::COL_BORDER;
    spine = ui::COL_MINT;
  }
  ui::aaFillRoundRect(c, card.x, card.y, card.w, card.h, 16, ui::COL_CARD, border);
  c.fillRect((int16_t)(card.x + 2), (int16_t)(card.y + 14), 3, (int16_t)(card.h - 28), spine);

  const int16_t ix = (int16_t)(card.x + kCardPadL);
  const int16_t rx = (int16_t)(card.x + card.w - kCardPadR);
  const int16_t iw = (int16_t)(rx - ix);
  const int16_t hdrBase = (int16_t)(card.y + kCardHdrY);
  const int16_t ruleY = (int16_t)(card.y + kCardRuleY);

  if (rec) {
    if (st.ui.holdCancel) {
      ui::aaFillCircle(c, (int16_t)(ix + 3), (int16_t)(hdrBase - 5), 3, ui::COL_RED);
      ui::drawText(c, ui::fontCjk14(), (int16_t)(ix + 14), hdrBase, "取消录音",
                   ui::COL_RED, ui::COL_CARD);
      char durBuf[12];
      uint32_t durMs = st.rec.durMs > 60000u ? 60000u : st.rec.durMs;
      snprintf(durBuf, sizeof(durBuf), "%u.%us", (unsigned)(durMs / 1000u),
               (unsigned)((durMs % 1000u) / 100u));
      ui::drawTextRight(c, ui::fontAscii14(), rx, hdrBase, durBuf, ui::COL_RED, ui::COL_CARD);
      c.fillRect(ix, ruleY, iw, 1, ui::COL_BORDER);

      ui::drawTextCentered(c, ui::fontCjk16(), cx, (int16_t)(card.y + 104),
                           "松手即可放弃本次录音", ui::COL_RED, ui::COL_CARD);
      ui::drawTextCentered(c, ui::fontCjk14(), cx, (int16_t)(card.y + 136),
                           "音频不会被识别或发送", ui::COL_DIM, ui::COL_CARD);
    } else {
      drawPulseDot(c, (int16_t)(ix + 5), (int16_t)(hdrBase - 5), st.tel.nowMs,
                   ui::COL_ACCENT, ui::COL_CARD);
      ui::drawText(c, ui::fontCjk14(), (int16_t)(ix + 17), hdrBase, "正在录音",
                   ui::COL_ACCENT, ui::COL_CARD);
      drawMiniLevelMeter(c, rx, (int16_t)(hdrBase - 5), st.rec.level);
      c.fillRect(ix, ruleY, iw, 1, ui::COL_BORDER);

      drawWaveformStage(c, st, ix, iw, cx, (int16_t)(card.y + 96));
      drawCenteredDuration(c, st.rec.durMs, cx, (int16_t)(card.y + 158),
                           ui::COL_TEXT, ui::COL_ACCENT, ui::COL_CARD);
    }
  } else if (uploading) {
    ui::aaFillCircle(c, (int16_t)(ix + 3), (int16_t)(hdrBase - 5), 3, ui::COL_ACCENT);
    ui::drawText(c, ui::fontCjk14(), (int16_t)(ix + 14), hdrBase, "上传音频",
                 ui::COL_TEXT, ui::COL_CARD);
    char pctBuf[10];
    uint8_t pct = st.rec.uploadPct > 100 ? 100 : st.rec.uploadPct;
    snprintf(pctBuf, sizeof(pctBuf), "%u%%", (unsigned)pct);
    ui::drawTextRight(c, ui::fontAscii18(), rx, hdrBase, pctBuf, ui::COL_ACCENT, ui::COL_CARD);
    c.fillRect(ix, ruleY, iw, 1, ui::COL_BORDER);

    const int16_t barY = (int16_t)(card.y + 94);
    ui::aaFillRoundRect(c, ix, barY, iw, 12, 6, ui::COL_TRACK, ui::COL_TRACK);
    const int16_t fillW = (int16_t)(((int32_t)iw * pct) / 100);
    if (fillW >= 12) {
      ui::aaFillRoundRect(c, ix, barY, fillW, 12, 6, ui::COL_ACCENT, ui::COL_ACCENT);
    } else if (fillW > 0) {
      c.fillRect(ix, barY, fillW, 12, ui::COL_ACCENT);
    }
    ui::drawTextCentered(c, ui::fontCjk14(), cx, (int16_t)(card.y + 140),
                         "正在发送录音到电脑宿主", ui::COL_DIM, ui::COL_CARD);
  } else if (processing) {
    ui::aaFillCircle(c, (int16_t)(ix + 3), (int16_t)(hdrBase - 5), 3, ui::COL_AMBER);
    ui::drawText(c, ui::fontCjk14(), (int16_t)(ix + 14), hdrBase, "识别并上屏",
                 ui::COL_AMBER, ui::COL_CARD);
    ui::drawTextRight(c, ui::fontAscii14(), rx, hdrBase, "ASR", ui::COL_DIM, ui::COL_CARD);
    c.fillRect(ix, ruleY, iw, 1, ui::COL_BORDER);

    const uint32_t step = (st.tel.nowMs / 240u) % 3u;
    constexpr int16_t kDotGap = 20;
    const int16_t dx0 = (int16_t)(cx - kDotGap);
    for (uint32_t i = 0; i < 3; i++) {
      const uint16_t col = (i == step) ? ui::COL_ACCENT
                         : (((i + 2u) % 3u == step) ? ui::COL_MINT : ui::COL_TRACK);
      ui::aaFillCircle(c, (int16_t)(dx0 + (int16_t)i * kDotGap), (int16_t)(card.y + 84),
                       (i == step) ? 5 : 4, col);
    }
    ui::drawTextCentered(c, ui::fontCjk16(), cx, (int16_t)(card.y + 124),
                         "正在转写语音...", ui::COL_TEXT, ui::COL_CARD);
    ui::drawTextCentered(c, ui::fontCjk14(), cx, (int16_t)(card.y + 152),
                         "请保持电脑输入焦点窗口", ui::COL_DIM, ui::COL_CARD);
  } else if (hasErr) {
    const char* err = st.rec.err[0]
                          ? st.rec.err
                          : (st.dictate.err[0] ? st.dictate.err : "未知错误");
    ui::aaFillCircle(c, (int16_t)(ix + 3), (int16_t)(hdrBase - 5), 3, ui::COL_RED);
    ui::drawText(c, ui::fontCjk14(), (int16_t)(ix + 14), hdrBase, "上屏失败",
                 ui::COL_RED, ui::COL_CARD);
    ui::drawTextRight(c, ui::fontAscii14(), rx, hdrBase, "RETRY", ui::COL_DIM, ui::COL_CARD);
    c.fillRect(ix, ruleY, iw, 1, ui::COL_BORDER);

    ui::drawWrappedUtf8(c, ui::fontCjk16(), ix, (int16_t)(card.y + 72), iw, 26, 3, err,
                        ui::COL_TEXT, ui::COL_CARD);
    ui::drawText(c, ui::fontCjk14(), ix, (int16_t)(card.y + 162),
                 "按住下方按钮可重新尝试", ui::COL_DIM, ui::COL_CARD);
  } else if (hasOk) {
    ui::aaFillCircle(c, (int16_t)(ix + 3), (int16_t)(hdrBase - 5), 3, ui::COL_MINT);
    ui::drawText(c, ui::fontCjk14(), (int16_t)(ix + 14), hdrBase, "已上屏",
                 ui::COL_MINT, ui::COL_CARD);
    if (st.dictate.lastMs > 0) {
      char msBuf[20];
      snprintf(msBuf, sizeof(msBuf), "%lums", (unsigned long)st.dictate.lastMs);
      ui::drawTextRight(c, ui::fontAscii14(), rx, hdrBase, msBuf, ui::COL_DIM, ui::COL_CARD);
    }
    c.fillRect(ix, ruleY, iw, 1, ui::COL_BORDER);

    ui::drawWrappedUtf8(c, ui::fontCjk16(), ix, (int16_t)(card.y + 72), iw, 26, 3,
                        st.dictate.text, ui::COL_TEXT, ui::COL_CARD);
    ui::drawText(c, ui::fontCjk14(), ix, (int16_t)(card.y + 162),
                 "已写入电脑光标处", ui::COL_MUTED, ui::COL_CARD);
  } else {
    ui::aaFillCircle(c, (int16_t)(ix + 3), (int16_t)(hdrBase - 5), 3, ui::COL_ACCENT);
    ui::drawText(c, ui::fontCjk14(), (int16_t)(ix + 14), hdrBase, "待命就绪",
                 ui::COL_DIM, ui::COL_CARD);
    ui::drawTextRight(c, ui::fontAscii14(), rx, hdrBase, "CURSOR", ui::COL_MUTED, ui::COL_CARD);
    c.fillRect(ix, ruleY, iw, 1, ui::COL_BORDER);

    ui::drawText(c, ui::fontCjk16(), ix, (int16_t)(card.y + 82), "按住下方按钮说话",
                 ui::COL_TEXT, ui::COL_CARD);
    ui::drawText(c, ui::fontCjk14(), ix, (int16_t)(card.y + 116), "松手后自动识别语音",
                 ui::COL_DIM, ui::COL_CARD);
    ui::drawText(c, ui::fontCjk14(), ix, (int16_t)(card.y + 144), "结果直接写入电脑光标处",
                 ui::COL_MUTED, ui::COL_CARD);
  }

  // ── 主操作按钮（大圆角胶囊，与 dictateBtnRect 100% 重合）──────────────
  const ui::Rect btn{ (int16_t)(UI_SAFE_L + ox), (int16_t)(kBtnY + oy), UI_SAFE_W, kBtnH };
  const int16_t bcy = (int16_t)(btn.y + btn.h / 2);
  if (rec) {
    if (st.ui.holdCancel) {
      ui::aaFillRoundRect(c, btn.x, btn.y, btn.w, btn.h, 22, ui::COL_RED, ui::COL_RED);
      ui::drawTextCenteredInRect(c, ui::fontCjk16(), btn, "松手取消录音", ui::COL_BG, ui::COL_RED);
    } else {
      ui::aaFillRoundRect(c, btn.x, btn.y, btn.w, btn.h, 22, ui::COL_CARD_HI, ui::COL_ACCENT);
      ui::aaDrawRoundRect(c, (int16_t)(btn.x + 1), (int16_t)(btn.y + 1),
                          (int16_t)(btn.w - 2), (int16_t)(btn.h - 2), 21, ui::COL_ACCENT);
      const char* label = "松手完成听写";
      const ui::TextMetrics tm = ui::measureText(c, ui::fontCjk16(), label);
      constexpr int16_t kDotR = 5;
      constexpr int16_t kGap = 10;
      const int16_t totalW = (int16_t)(kDotR * 2 + kGap + (int16_t)tm.w);
      const int16_t sx = (int16_t)(cx - totalW / 2);
      const int16_t ty = (int16_t)(btn.y + (btn.h - (int16_t)tm.h) / 2 - tm.y1);
      drawPulseDot(c, (int16_t)(sx + kDotR), bcy, st.tel.nowMs, ui::COL_ACCENT, ui::COL_CARD_HI);
      ui::drawText(c, ui::fontCjk16(), (int16_t)(sx + kDotR * 2 + kGap - tm.x1), ty,
                   label, ui::COL_TEXT, ui::COL_CARD_HI);
    }
  } else if (uploading || processing) {
    ui::aaFillRoundRect(c, btn.x, btn.y, btn.w, btn.h, 22, ui::COL_CARD, ui::COL_BORDER);
    ui::drawTextCenteredInRect(c, ui::fontCjk16(), btn,
                               uploading ? "正在上传..." : "识别处理中...",
                               ui::COL_DIM, ui::COL_CARD);
  } else {
    ui::aaFillRoundRect(c, btn.x, btn.y, btn.w, btn.h, 22, ui::COL_CARD, ui::COL_ACCENT);
    const char* label = "按住说话";
    const ui::TextMetrics tm = ui::measureText(c, ui::fontCjk16(), label);
    constexpr int16_t kIconW = 14;
    constexpr int16_t kGap = 10;
    const int16_t totalW = (int16_t)(kIconW + kGap + (int16_t)tm.w);
    const int16_t sx = (int16_t)(cx - totalW / 2);
    const int16_t ty = (int16_t)(btn.y + (btn.h - (int16_t)tm.h) / 2 - tm.y1);
    drawMicIcon(c, (int16_t)(sx + kIconW / 2), bcy, ui::COL_ACCENT);
    ui::drawText(c, ui::fontCjk16(), (int16_t)(sx + kIconW + kGap - tm.x1), ty,
                 label, ui::COL_ACCENT, ui::COL_CARD);
  }

  // ── 底部辅助提示行 ─────────────────────────────────────────────────────
  const char* hint = "按住说话 · 上滑可随时取消";
  uint16_t hintCol = ui::COL_MUTED;
  if (rec) {
    hint = st.ui.holdCancel ? "向下滑回按钮可继续录音" : "松手立即上屏 · 向上滑动取消";
    hintCol = st.ui.holdCancel ? ui::COL_RED : ui::COL_DIM;
  } else if (uploading || processing) {
    hint = "请勿切换电脑输入焦点";
  } else if (hasErr) {
    hint = "请检查权限或网络后重试";
  } else if (hasOk) {
    hint = "继续按住可再次听写";
  }
  ui::drawTextCentered(c, ui::fontCjk14(), cx, (int16_t)(kHintBase + oy),
                       hint, hintCol, ui::COL_BG);
}

}  // namespace

const DictateOps& dictateOpsOcean() {
  static const DictateOps ops{ drawOcean };
  return ops;
}

}  // namespace ui::themes
