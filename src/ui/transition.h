#pragma once
#include <Arduino_GFX_Library.h>
#include <stdint.h>

enum class TransKind : uint8_t {
  SLIDE_LEFT,
  SLIDE_RIGHT,
  SHEET_UP,
  SHEET_DOWN,
  FADE,
  POP_IN,   // 目标帧从下方 kPopRisePx 升起 + 淡入（模态出现）
  POP_OUT,  // 源帧向下沉 kPopSinkPx + 淡出（模态消失）
};

#ifdef NOVA_SLIDE_EASE_QUART
constexpr uint32_t kSlideTransMs = 200u;
#else
constexpr uint32_t kSlideTransMs = 180u;
#endif

struct TransPillOpts {
  int8_t  fromDot   = -1;
  int8_t  toDot     = -1;
  uint8_t totalDots = 6;
  int16_t ox        = 0;
  int16_t oy        = 0;
};

bool transBuffers(uint16_t** from, uint16_t** to);
// 合成单个归一化进度 u∈[0,1] 的转场帧到 canvas；真机循环与主机模拟器共用。
// linearProgress=true 时跳过时间缓动曲线，直接按线性 u 合成（供交互式跟手拖拽与弹簧物理使用）。
void transComposeFrame(Arduino_Canvas& canvas, const uint16_t* from, const uint16_t* to,
                       TransKind kind, float u, const TransPillOpts* pills = nullptr,
                       bool copyFixedBand = true, bool linearProgress = false);
// 返回水平滑屏时需要推送到屏幕的起始 Y 坐标（跳过固定不动的顶栏，保留圆点跟随带）。
int16_t transSlidePushY(TransKind kind, const TransPillOpts* pills = nullptr);
// 返回本次转场真的推了多少帧：转场是同步循环一口气推完，逐帧时间拿不到，
// 但「帧数 + 总耗时」可测——性能记录就靠这两个数算转场期间的实际帧率。
uint32_t transRun(Arduino_Canvas& canvas, const uint16_t* from, const uint16_t* to,
                  TransKind kind, uint32_t ms, const TransPillOpts* pills = nullptr);
