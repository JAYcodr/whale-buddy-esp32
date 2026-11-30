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
void transComposeFrame(Arduino_Canvas& canvas, const uint16_t* from, const uint16_t* to,
                       TransKind kind, float u, const TransPillOpts* pills = nullptr,
                       bool copyFixedBand = true);
void transRun(Arduino_Canvas& canvas, const uint16_t* from, const uint16_t* to,
              TransKind kind, uint32_t ms, const TransPillOpts* pills = nullptr);
