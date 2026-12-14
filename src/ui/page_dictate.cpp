#include "ui/pages.h"
#include "model/settings.h"
#include "ui/claude_layout.h"
#include "ui/claude_palette.h"
#include "ui/theme.h"
#include "ui/themes/theme_ops.h"

#include <math.h>
#include <stdio.h>

namespace {

namespace cl = ui::claude;

// 值班簿听写页几何（与审批页 cmdBottom/btnY、语音页 chRuleRecv 对齐）：
//   y=78       眉标下发丝线
//   y=90..286  主状态卡（196px，承载待命/实时波形与计时/进度/上屏结果）
//   y=302..384 主操作键（82px，单手盲按舒适区，不喧宾夺主）
//   y=408      居中辅助提示行（基线）
//   y=431/438  统一页脚圆点与签名
constexpr int16_t kRuleTop    = 78;
constexpr int16_t kCardY      = 90;
constexpr int16_t kCardH      = 196;
constexpr int16_t kCardHdrY   = 28;
constexpr int16_t kCardRuleY  = 42;
constexpr int16_t kCardSpineW = 3;
constexpr int16_t kCardPadL   = 18;
constexpr int16_t kCardPadR   = 16;

constexpr int16_t kBtnY       = 302;
constexpr int16_t kBtnH       = 82;
constexpr int16_t kHintBase   = 412;

// 录音波形（25 根严格左右对称的砖柱，总宽 25*4 + 24*5 = 220px）
constexpr int16_t kWaveBars   = 25;
constexpr int16_t kWaveBarW   = 4;
constexpr int16_t kWaveBarGap = 5;

// 精致像素麦克风图标（宽 14px，高 20px，居中绘制于 (cx, cy)）
void drawMicIcon(NovaCanvas& c, int16_t cx, int16_t cy, uint16_t col) {
  // 胶囊麦头（6x10，上下缩 1px 形成圆润收口）
  c.fillRect((int16_t)(cx - 2), (int16_t)(cy - 10), 4, 1, col);
  c.fillRect((int16_t)(cx - 3), (int16_t)(cy - 9), 6, 9, col);
  c.fillRect((int16_t)(cx - 2), (int16_t)(cy + 0), 4, 1, col);
  // U 形托架
  c.fillRect((int16_t)(cx - 6), (int16_t)(cy - 4), 2, 6, col);
  c.fillRect((int16_t)(cx + 4), (int16_t)(cy - 4), 2, 6, col);
  c.fillRect((int16_t)(cx - 5), (int16_t)(cy + 2), 10, 2, col);
  c.fillRect((int16_t)(cx - 3), (int16_t)(cy + 4), 6, 1, col);
  // 立柱与底座
  c.fillRect((int16_t)(cx - 1), (int16_t)(cy + 5), 2, 3, col);
  c.fillRect((int16_t)(cx - 5), (int16_t)(cy + 8), 10, 2, col);
}

void drawPulseDot(NovaCanvas& c, int16_t cx, int16_t cy, uint32_t nowMs,
                  uint16_t coreCol, uint16_t bgCol) {
  const float pulse = 0.5f + 0.5f * sinf((float)nowMs * 0.0085f);
  const uint8_t haloAlpha = (uint8_t)(42 + lroundf(88.0f * pulse));
  const uint16_t haloCol = ui::blend565(bgCol, coreCol, haloAlpha);
  ui::aaFillCircle(c, cx, cy, 5, haloCol);
  ui::aaFillCircle(c, cx, cy, 2, coreCol);
}

void drawMiniLevelMeter(NovaCanvas& c, int16_t rightX, int16_t cy, uint8_t level,
                        const cl::Palette& T) {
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
    uint16_t col = T.line2;
    if (i < lit) {
      col = (i >= 3) ? T.accentInk : T.accent;
    }
    c.fillRect((int16_t)(x0 + i * (kSegW + kSegGap)), y0, kSegW, kSegH, col);
  }
  cl::textRight(c, ui::fontAscii14(), (int16_t)(x0 - 8), (int16_t)(cy + 5), "MIC", T.muted, T.block);
}

void drawWaveformStage(NovaCanvas& c, const NovaState& st, int16_t ix, int16_t iw,
                       int16_t cx, int16_t waveCy, const cl::Palette& T) {
  // 水平基准发丝线，给声波提供仪器参考轴
  cl::hline(c, ix, waveCy, iw, T.line);

  const uint8_t rawLvl = st.rec.level > 100 ? 100 : st.rec.level;
  const float amp = 0.24f + 0.76f * ((float)rawLvl / 100.0f);
  const float phase = (float)st.tel.nowMs * 0.0072f;
  const int16_t totalW = (int16_t)(kWaveBars * kWaveBarW + (kWaveBars - 1) * kWaveBarGap);
  const int16_t bx0 = (int16_t)(cx - totalW / 2);
  const float mid = (float)(kWaveBars - 1) * 0.5f;

  for (int i = 0; i < kWaveBars; i++) {
    // 高斯钟形窗：中心高饱满、边缘自然收敛
    const float u = ((float)i - mid) / mid;
    const float env = 0.22f + 0.78f * expf(-2.4f * u * u);
    // 双频反向行波叠加，避免单一正弦的机械感
    const float w1 = fabsf(sinf((float)i * 0.52f + phase));
    const float w2 = fabsf(sinf((float)i * 1.15f - phase * 1.42f));
    const float wave = 0.24f + 0.76f * (0.62f * w1 + 0.38f * w2);

    int16_t h = (int16_t)(6 + lroundf(58.0f * amp * env * wave));
    if (h < 6) h = 6;
    if (h > 64) h = 64;
    if (h & 1) h++;  // 偶数化保证相对基准线上下严格对称

    const int16_t x = (int16_t)(bx0 + i * (kWaveBarW + kWaveBarGap));
    const int16_t y = (int16_t)(waveCy - h / 2);

    uint16_t barCol = T.accent;
    if (h < 14) {
      barCol = ui::blend565(T.block, T.accent, 145);
    } else if (h < 28) {
      barCol = ui::blend565(T.block, T.accent, 210);
    }
    c.fillRect(x, y, kWaveBarW, h, barCol);

    // 高能量柱叠加中心亮芯与顶端 2px 峰值帽，增强动态层次
    if (h >= 24) {
      int16_t coreH = (int16_t)(h / 3);
      if (coreH < 6) coreH = 6;
      if (coreH & 1) coreH++;
      c.fillRect(x, (int16_t)(waveCy - coreH / 2), kWaveBarW, coreH, T.accentInk);
      c.fillRect(x, y, kWaveBarW, 2, T.accentInk);
      c.fillRect(x, (int16_t)(y + h - 2), kWaveBarW, 2, T.accentInk);
    }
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

ui::Rect dictateBtnRect(int16_t ox, int16_t oy) {
  return ui::Rect{ (int16_t)(cl::X0 + ox), (int16_t)(kBtnY + oy),
                   (int16_t)(cl::X1 - cl::X0), kBtnH };
}

ui::Rect dictateCardRect(int16_t ox, int16_t oy) {
  return ui::Rect{ (int16_t)(cl::X0 + ox), (int16_t)(kCardY + oy),
                   (int16_t)(cl::X1 - cl::X0), kCardH };
}

void drawStatusCard(NovaCanvas& c, const NovaState& st, int16_t ox, int16_t oy) {
  const cl::Palette& T = cl::T();
  const ui::Rect card = dictateCardRect(ox, oy);
  const int16_t ix = (int16_t)(card.x + kCardPadL);
  const int16_t rx = (int16_t)(card.x + card.w - kCardPadR);
  const int16_t iw = (int16_t)(rx - ix);
  const int16_t cx = (int16_t)(cl::CX + ox);
  const int16_t hdrBase = (int16_t)(card.y + kCardHdrY);
  const int16_t ruleY = (int16_t)(card.y + kCardRuleY);

  const bool rec = (st.rec.state == 1);
  const bool uploading = (st.rec.state == 2);
  const bool processing = (st.rec.state == 3 || st.rec.state == 4);
  const bool hasErr = (st.rec.state == 5 || (st.rec.state == 0 && st.dictate.status == 2));
  const bool hasOk = (!rec && !uploading && !processing && !hasErr &&
                      st.dictate.status == 1 && st.dictate.text[0]);

  uint16_t border = T.blockLine;
  uint16_t spine = T.accent;
  if (rec) {
    border = st.ui.holdCancel ? T.danger : T.accent;
    spine = border;
  } else if (uploading || processing) {
    border = T.blockLine;
    spine = T.accentInk;
  } else if (hasErr) {
    border = T.danger;
    spine = T.danger;
  } else if (hasOk) {
    border = T.blockLine;
    spine = T.ok;
  }

  c.fillRect(card.x, card.y, card.w, card.h, T.block);
  cl::ghostBox(c, card.x, card.y, card.w, card.h, border);
  c.fillRect(card.x, card.y, kCardSpineW, card.h, spine);

  // ── 录音态 ─────────────────────────────────────────────────────────────
  if (rec) {
    if (st.ui.holdCancel) {
      cl::warnTri(c, (int16_t)(ix + 5), (int16_t)(hdrBase - 5), 5, T.danger);
      ui::drawText(c, ui::fontCjk14(), (int16_t)(ix + 16), hdrBase, "取消录音", T.danger, T.block);
      char durBuf[12];
      uint32_t durMs = st.rec.durMs > 60000u ? 60000u : st.rec.durMs;
      snprintf(durBuf, sizeof(durBuf), "%u.%us", (unsigned)(durMs / 1000u),
               (unsigned)((durMs % 1000u) / 100u));
      cl::textRight(c, ui::fontAscii14(), rx, hdrBase, durBuf, T.danger, T.block);
      cl::hline(c, ix, ruleY, iw, T.line);

      ui::drawTextCentered(c, ui::fontCjk16(), cx, (int16_t)(card.y + 112),
                           "松手即可放弃本次录音", T.danger, T.block);
      ui::drawTextCentered(c, ui::fontCjk14(), cx, (int16_t)(card.y + 144),
                           "音频不会被识别或发送", T.onBlockDim, T.block);
      return;
    }

    drawPulseDot(c, (int16_t)(ix + 5), (int16_t)(hdrBase - 5), st.tel.nowMs, T.accent, T.block);
    ui::drawText(c, ui::fontCjk14(), (int16_t)(ix + 17), hdrBase, "正在录音", T.accentInk, T.block);
    drawMiniLevelMeter(c, rx, (int16_t)(hdrBase - 5), st.rec.level, T);
    cl::hline(c, ix, ruleY, iw, T.line);

    drawWaveformStage(c, st, ix, iw, cx, (int16_t)(card.y + 102), T);
    drawCenteredDuration(c, st.rec.durMs, cx, (int16_t)(card.y + 172),
                         T.onBlock, T.accentInk, T.block);
    return;
  }

  // ── 上传中 ─────────────────────────────────────────────────────────────
  if (uploading) {
    cl::dot(c, (int16_t)(ix + 3), (int16_t)(hdrBase - 5), 2, T.accentInk);
    ui::drawText(c, ui::fontCjk14(), (int16_t)(ix + 13), hdrBase, "上传音频", T.onBlock, T.block);
    char pctBuf[10];
    uint8_t pct = st.rec.uploadPct > 100 ? 100 : st.rec.uploadPct;
    snprintf(pctBuf, sizeof(pctBuf), "%u%%", (unsigned)pct);
    cl::textRight(c, ui::fontAscii18(), rx, hdrBase, pctBuf, T.accentInk, T.block);
    cl::hline(c, ix, ruleY, iw, T.line);

    // 20 格分段砖条（20*12 + 19*3 = 297px，与 iw=298px 严丝合缝）
    constexpr int16_t kCells = 20;
    constexpr int16_t kCellW = 12;
    constexpr int16_t kCellGap = 3;
    constexpr int16_t kCellH = 12;
    const int16_t barY = (int16_t)(card.y + 98);
    const int lit = ((int)pct * kCells + 50) / 100;
    for (int i = 0; i < kCells; i++) {
      uint16_t col = T.line2;
      if (i < lit) col = (i == lit - 1) ? T.accentInk : T.accent;
      c.fillRect((int16_t)(ix + i * (kCellW + kCellGap)), barY, kCellW, kCellH, col);
    }
    ui::drawTextCentered(c, ui::fontCjk14(), cx, (int16_t)(card.y + 148),
                         "正在发送录音到电脑宿主", T.onBlockDim, T.block);
    return;
  }

  // ── 识别并上屏中 ───────────────────────────────────────────────────────
  if (processing) {
    cl::dot(c, (int16_t)(ix + 3), (int16_t)(hdrBase - 5), 2, T.accentInk);
    ui::drawText(c, ui::fontCjk14(), (int16_t)(ix + 13), hdrBase, "识别并上屏",
                 T.accentInk, T.block);
    cl::textRight(c, ui::fontAscii14(), rx, hdrBase, "ASR", T.muted, T.block);
    cl::hline(c, ix, ruleY, iw, T.line);

    // 三砖波浪进度指示
    const uint32_t step = (st.tel.nowMs / 240u) % 3u;
    constexpr int16_t kBrickW = 16;
    constexpr int16_t kBrickH = 6;
    constexpr int16_t kBrickGap = 8;
    const int16_t bx0 = (int16_t)(cx - (3 * kBrickW + 2 * kBrickGap) / 2);
    const int16_t by = (int16_t)(card.y + 88);
    for (uint32_t i = 0; i < 3; i++) {
      const uint16_t col = (i == step) ? T.accent
                         : (((i + 2u) % 3u == step) ? T.accentInk : T.line2);
      c.fillRect((int16_t)(bx0 + (int16_t)i * (kBrickW + kBrickGap)), by, kBrickW, kBrickH, col);
    }
    ui::drawTextCentered(c, ui::fontCjk16(), cx, (int16_t)(card.y + 132),
                         "正在转写语音...", T.onBlock, T.block);
    ui::drawTextCentered(c, ui::fontCjk14(), cx, (int16_t)(card.y + 162),
                         "请保持电脑输入焦点窗口", T.onBlockDim, T.block);
    return;
  }

  // ── 失败态 ─────────────────────────────────────────────────────────────
  if (hasErr) {
    const char* err = st.rec.err[0]
                          ? st.rec.err
                          : (st.dictate.err[0] ? st.dictate.err : "未知错误");
    cl::warnTri(c, (int16_t)(ix + 5), (int16_t)(hdrBase - 5), 5, T.danger);
    ui::drawText(c, ui::fontCjk14(), (int16_t)(ix + 16), hdrBase, "上屏失败", T.danger, T.block);
    cl::textRight(c, ui::fontAscii14(), rx, hdrBase, "RETRY", T.muted, T.block);
    cl::hline(c, ix, ruleY, iw, T.line);

    ui::drawWrappedUtf8(c, ui::fontCjk16(), ix, (int16_t)(card.y + 76), iw, 28, 3, err,
                        T.onBlock, T.block);
    cl::elbow(c, ix, (int16_t)(card.y + 166), 8, T.danger);
    ui::drawText(c, ui::fontCjk14(), (int16_t)(ix + 12), (int16_t)(card.y + 176),
                 "按住下方按钮可重新尝试", T.onBlockDim, T.block);
    return;
  }

  // ── 已上屏 ─────────────────────────────────────────────────────────────
  if (hasOk) {
    cl::dot(c, (int16_t)(ix + 3), (int16_t)(hdrBase - 5), 2, T.ok);
    ui::drawText(c, ui::fontCjk14(), (int16_t)(ix + 13), hdrBase, "已上屏", T.ok, T.block);
    if (st.dictate.lastMs > 0) {
      char msBuf[20];
      snprintf(msBuf, sizeof(msBuf), "%lums", (unsigned long)st.dictate.lastMs);
      cl::textRight(c, ui::fontAscii14(), rx, hdrBase, msBuf, T.muted, T.block);
    }
    cl::hline(c, ix, ruleY, iw, T.line);

    ui::drawWrappedUtf8(c, ui::fontCjk16(), ix, (int16_t)(card.y + 76), iw, 28, 3,
                        st.dictate.text, T.onBlock, T.block);
    cl::elbow(c, ix, (int16_t)(card.y + 166), 8, T.ok);
    ui::drawText(c, ui::fontCjk14(), (int16_t)(ix + 12), (int16_t)(card.y + 176),
                 "已写入电脑光标处", T.muted, T.block);
    return;
  }

  // ── 空闲待命态 ─────────────────────────────────────────────────────────
  cl::dot(c, (int16_t)(ix + 3), (int16_t)(hdrBase - 5), 2, T.accent);
  ui::drawText(c, ui::fontCjk14(), (int16_t)(ix + 13), hdrBase, "待命就绪", T.onBlockDim, T.block);
  cl::textRight(c, ui::fontAscii14(), rx, hdrBase, "CURSOR", T.muted, T.block);
  cl::hline(c, ix, ruleY, iw, T.line);

  ui::drawText(c, ui::fontCjk16(), ix, (int16_t)(card.y + 88), "按住下方按钮说话",
               T.onBlock, T.block);
  cl::elbow(c, ix, (int16_t)(card.y + 114), 8, T.accent);
  ui::drawText(c, ui::fontCjk14(), (int16_t)(ix + 12), (int16_t)(card.y + 124),
               "松手后自动识别语音", T.onBlockDim, T.block);
  cl::elbow(c, ix, (int16_t)(card.y + 144), 8, T.line2);
  ui::drawText(c, ui::fontCjk14(), (int16_t)(ix + 12), (int16_t)(card.y + 154),
               "结果直接写入电脑光标处", T.muted, T.block);
}

void drawHoldButton(NovaCanvas& c, const NovaState& st, int16_t ox, int16_t oy) {
  const cl::Palette& T = cl::T();
  const ui::Rect btn = dictateBtnRect(ox, oy);
  const int16_t cx = (int16_t)(btn.x + btn.w / 2);
  const int16_t cy = (int16_t)(btn.y + btn.h / 2);

  if (st.rec.state == 1) {
    if (st.ui.holdCancel) {
      c.fillRect(btn.x, btn.y, btn.w, btn.h, T.danger);
      ui::drawTextCenteredInRect(c, ui::fontCjk16(), btn, "松手取消录音", T.bg, T.danger);
      return;
    }

    // 录音按压态：深色凹槽 + 2px 陶土边框，波形与计时在上方卡片舞台，避免被手指遮挡
    c.fillRect(btn.x, btn.y, btn.w, btn.h, T.block);
    cl::ghostBox(c, btn.x, btn.y, btn.w, btn.h, T.accent);
    cl::ghostBox(c, (int16_t)(btn.x + 1), (int16_t)(btn.y + 1),
                 (int16_t)(btn.w - 2), (int16_t)(btn.h - 2), T.accent);

    const char* label = "松手完成听写";
    const ui::TextMetrics tm = ui::measureText(c, ui::fontCjk16(), label);
    constexpr int16_t kDotR = 5;
    constexpr int16_t kGap = 10;
    const int16_t totalW = (int16_t)(kDotR * 2 + kGap + (int16_t)tm.w);
    const int16_t sx = (int16_t)(cx - totalW / 2);
    const int16_t ty = (int16_t)(btn.y + (btn.h - (int16_t)tm.h) / 2 - tm.y1);
    drawPulseDot(c, (int16_t)(sx + kDotR), cy, st.tel.nowMs, T.accent, T.block);
    ui::drawText(c, ui::fontCjk16(), (int16_t)(sx + kDotR * 2 + kGap - tm.x1), ty,
                 label, T.onBlock, T.block);
    return;
  }

  if (st.rec.state == 2 || st.rec.state == 3 || st.rec.state == 4) {
    c.fillRect(btn.x, btn.y, btn.w, btn.h, T.block);
    cl::ghostBox(c, btn.x, btn.y, btn.w, btn.h, T.line2);
    ui::drawTextCenteredInRect(c, ui::fontCjk16(), btn,
                               (st.rec.state == 2) ? "正在上传..." : "识别处理中...",
                               T.muted, T.block);
    return;
  }

  // 空闲 / 已上屏 / 失败态：暖陶土实心主操作键，图标 + 文字横向光学居中
  c.fillRect(btn.x, btn.y, btn.w, btn.h, T.accent);
  const char* label = "按住说话";
  const ui::TextMetrics tm = ui::measureText(c, ui::fontCjk16(), label);
  constexpr int16_t kIconW = 14;
  constexpr int16_t kGap = 10;
  const int16_t totalW = (int16_t)(kIconW + kGap + (int16_t)tm.w);
  const int16_t sx = (int16_t)(cx - totalW / 2);
  const int16_t ty = (int16_t)(btn.y + (btn.h - (int16_t)tm.h) / 2 - tm.y1);
  drawMicIcon(c, (int16_t)(sx + kIconW / 2), cy, T.onAccent);
  ui::drawText(c, ui::fontCjk16(), (int16_t)(sx + kIconW + kGap - tm.x1), ty,
               label, T.onAccent, T.accent);
}

void drawHintLine(NovaCanvas& c, const NovaState& st, int16_t ox, int16_t oy) {
  const cl::Palette& T = cl::T();
  const char* hint = "按住说话 · 上滑可随时取消";
  uint16_t col = T.muted;
  if (st.rec.state == 1) {
    if (st.ui.holdCancel) {
      hint = "向下滑回按钮可继续录音";
      col = T.danger;
    } else {
      hint = "松手立即上屏 · 向上滑动取消";
      col = T.dim;
    }
  } else if (st.rec.state == 2 || st.rec.state == 3 || st.rec.state == 4) {
    hint = "请勿切换电脑输入焦点";
    col = T.muted;
  } else if (st.rec.state == 5 || (st.rec.state == 0 && st.dictate.status == 2)) {
    hint = "请检查权限或网络后重试";
    col = T.muted;
  } else if (st.dictate.status == 1 && st.dictate.text[0]) {
    hint = "继续按住可再次听写";
    col = T.muted;
  }
  ui::drawTextCentered(c, ui::fontCjk14(), (int16_t)(cl::CX + ox),
                       (int16_t)(kHintBase + oy), hint, col, T.bg);
}

}  // namespace

void pageDictateDrawClaude(NovaCanvas& c, const NovaState& st) {
  const cl::Palette& T = cl::T();
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  c.fillRect(0, 0, UI_W, UI_H, T.bg);
  cl::topBar(c, st);

  const char* note = "就绪";
  uint16_t markCol = T.accent;
  uint16_t noteCol = T.muted;
  bool warnMark = false;
  if (st.rec.state == 1) {
    note = st.ui.holdCancel ? "取消" : "录音中";
    markCol = st.ui.holdCancel ? T.danger : T.accent;
    noteCol = markCol;
    warnMark = st.ui.holdCancel;
  } else if (st.rec.state == 2) {
    note = "上传中";
    noteCol = T.accentInk;
  } else if (st.rec.state == 3 || st.rec.state == 4) {
    note = "识别中";
    noteCol = T.accentInk;
  } else if (st.rec.state == 5 || (st.rec.state == 0 && st.dictate.status == 2)) {
    note = "失败";
    markCol = T.danger;
    noteCol = T.danger;
    warnMark = true;
  } else if (st.dictate.status == 1) {
    note = "已上屏";
    noteCol = T.ok;
  }

  cl::eyebrow(c, "MIC", "语音听写", note, markCol, warnMark, ui::fontCjk14(), ox, oy, noteCol);
  cl::hline(c, (int16_t)(cl::X0 + ox), (int16_t)(kRuleTop + oy), (int16_t)(cl::X1 - cl::X0), T.line);

  drawStatusCard(c, st, ox, oy);
  drawHoldButton(c, st, ox, oy);
  drawHintLine(c, st, ox, oy);

  cl::footer(c, uiPageRingIndex(UiPage::DICTATE), uiPageRingCount(),
             cl::sigForPet(settingsGet().petKind), ox, oy);
}

void pageDictateDraw(NovaCanvas& c, const NovaState& st) {
  ui::themes::dictateOps(ui::activeTheme()).draw(c, st);
}

bool pageDictateIsHoldBtn(int16_t x, int16_t y, const NovaState& st) {
  // 上传/识别期间按钮虽然仍占据同一块区域，但不能吞掉触摸，
  // 否则用户连续按压会得到一个看似无响应的死区。
  if (st.rec.state != 0 && st.rec.state != 5) return false;
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  return dictateBtnRect(ox, oy).contains(x, y);
}

bool pageDictateCanStartHold(const NovaState& st) {
  return st.rec.state == 0 || st.rec.state == 5;
}

bool pageDictateIsAnimating(const NovaState& st) {
  return st.rec.state == 1 || st.rec.state == 3 || st.rec.state == 4;
}

int pageDictateDamage(const NovaState& st, ui::Rect* out, int maxRects) {
  if (!out || maxRects <= 0) return 0;
  if (st.rec.state != 1 && st.rec.state != 3 && st.rec.state != 4) return 0;
  const int16_t ox = ui::burnOffsetX(st.tel.burnInStep);
  const int16_t oy = ui::burnOffsetY(st.tel.burnInStep);
  int n = 0;
  out[n++] = ui::Rect{ (int16_t)(UI_SAFE_L + ox), (int16_t)(kCardY + oy), UI_SAFE_W, kCardH };
  if (st.rec.state == 1 && n < maxRects) {
    out[n++] = ui::Rect{ (int16_t)(UI_SAFE_L + ox), (int16_t)(kBtnY + oy), UI_SAFE_W, kBtnH };
  }
  return n;
}

UiAction pageDictateTap(int16_t, int16_t, const NovaState&) {
  return UiAction{};
}

bool pageDictateHitRect(int16_t, int16_t, const NovaState&, const NovaSettings&, ui::Rect*) {
  return false;
}
