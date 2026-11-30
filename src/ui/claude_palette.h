#pragma once
#include "ui/canvas.h"
#include <stdint.h>

// 值班簿（CLAUDE）主题调色板：与设计稿 v2.1 的 THEMES 表逐值对应。
//
// 为什么在 888 空间算派生色再一次性量化：
// 浏览器稿是 8bit 混色（mixHex 里 Math.round），若在 565 空间直接混，
// 每档派生色会再丢一次精度，暗色主题上「muted 和 line2 分不开」的观感就是这么来的。
// 这里所有 mix 都在 constexpr 里按千分比做整数四舍五入，最后只 to565 一次。
//
// 千分比取自设计稿 home.html 的 THEMES 派生段：
//   dim 640 / muted 460 / line 110 / line2 240 / ghostInk 320，
//   ghost 640→accent 比例分主题：paper 540、carbon 450。
namespace ui {
namespace claude {

// 0xRRGGBB 混色，pm 为目标色千分比（0..1000），四舍五入。
constexpr uint32_t mix888(uint32_t a, uint32_t b, uint16_t pm) {
  const uint32_t ar = (a >> 16) & 0xFF, ag = (a >> 8) & 0xFF, ab = a & 0xFF;
  const uint32_t br = (b >> 16) & 0xFF, bg = (b >> 8) & 0xFF, bb = b & 0xFF;
  const uint32_t inv = 1000 - pm;
  const uint32_t r = (ar * inv + br * pm + 500) / 1000;
  const uint32_t g = (ag * inv + bg * pm + 500) / 1000;
  const uint32_t bl = (ab * inv + bb * pm + 500) / 1000;
  return (r << 16) | (g << 8) | bl;
}

constexpr uint16_t to565(uint32_t c) {
  return rgb565((uint8_t)((c >> 16) & 0xFF), (uint8_t)((c >> 8) & 0xFF), (uint8_t)(c & 0xFF));
}

// 语义色板：页面只认这些名字，不再碰具体色号。
struct Palette {
  uint16_t bg;           // 画布底
  uint16_t ink;          // 主文字
  uint16_t dim;          // 次级文字（正文下限）
  uint16_t muted;        // 三级：签名、单位、说明
  uint16_t line;         // 发丝线（46px 顶栏分割、区块线）
  uint16_t line2;        // 强调线：空槽、未选中圆点、电池边框
  uint16_t accent;       // 暖陶土：品牌 / Clawd 本体 / 选中
  uint16_t accentInk;    // 陶土上的文字 / 陶土文字（暗底要提亮）
  uint16_t warn;         // 等待、CTX 高位
  uint16_t danger;       // 只给破坏性动作与危险阈值
  uint16_t ok;           // 健康、充电、在线
  uint16_t block;        // 命令块底
  uint16_t onBlock;      // 命令块内文字
  uint16_t onBlockDim;   // 命令块内次级文字
  uint16_t blockLine;    // 命令块描边
  uint16_t groundShadow; // Clawd 地影
  uint16_t ghost;        // 幽灵描边（虚线轴、占位砖）
  uint16_t ghostInk;     // 幽灵文字
  uint16_t onAccent;     // accent 实心块上的字与孔洞（两套主题都近黑，Clawd 眼睛用它）
  uint16_t selBg;        // 选中/主操作实心块底（分段控件、实心按钮）
  uint16_t selInk;       // 选中块上的文字
};

constexpr Palette build(uint32_t bg, uint32_t ink, uint32_t accent, uint32_t accentInk,
                        uint32_t warn, uint32_t danger, uint32_t ok, uint32_t block,
                        uint32_t onBlock, uint32_t onBlockDim, uint32_t blockLine,
                        uint32_t groundShadow, uint16_t ghostPm, uint32_t onAccent,
                        uint32_t selBg, uint32_t selInk) {
  return Palette{
      to565(bg),          to565(ink),          to565(mix888(bg, ink, 640)),
      to565(mix888(bg, ink, 460)), to565(mix888(bg, ink, 110)), to565(mix888(bg, ink, 240)),
      to565(accent),      to565(accentInk),    to565(warn),
      to565(danger),      to565(ok),           to565(block),
      to565(onBlock),     to565(onBlockDim),   to565(blockLine),
      to565(groundShadow), to565(mix888(bg, accent, ghostPm)), to565(mix888(bg, ink, 320)),
      to565(onAccent),    to565(selBg),        to565(selInk),
  };
}

// 炭黑：默认（AMOLED 上几乎不耗电，且陶土色在 #141413 上最稳）
// 「深色底 + 亮块」是这套皮肤的语法：强调块用 ink 白，块内文字用 bg。
constexpr Palette kCarbon = build(0x141413, 0xF3EEE4, 0xD77757, 0xE58F6E, 0xE0A344, 0xE9745C,
                                  0x83B892, 0x1F1D1A, 0xF3EEE4, 0xB5AE9E, 0x35312B, 0x23211E, 450,
                                  0x141413, 0xF3EEE4, 0x141413);

// 暖纸：日间。浅色下不能照搬「把块刷黑」的语法——白纸上黑块太重，而且块内文字
// 一旦跟着用 ink 就会黑字压黑底。这里改成：面板块用暖灰（比纸深一档），块内文字
// 回到 ink；强调块用陶土（selBg），块内文字用近黑（onAccent），糖纸上的深字才是浅色该有的样子。
constexpr Palette kPaper = build(0xFAF9F5, 0x1C1B19, 0xD77757, 0xA84A27, 0xA9641A, 0xB33128,
                                 0x2E6B4E, 0xF0EDE6, 0x1C1B19, 0x6B665C, 0xDCD6C9, 0xE4DDD0, 540,
                                 0x1C1B19, 0xD77757, 0x1C1B19);

// 设备侧当前生效的色板：默认炭黑（kCarbon），开启浅色开关时切暖纸（kPaper）。
bool isLight();
void setLight(bool light);
inline const Palette& T() { return isLight() ? kPaper : kCarbon; }

}  // namespace claude
}  // namespace ui
