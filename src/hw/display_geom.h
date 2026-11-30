#pragma once
// SH8601 / QSPI 局部推屏几何规划：纯算术、无 Arduino 依赖，供 hw/display.cpp 与主机单测共用。
// 硬件不变量（ARCHITECTURE.md §5 & §6-7）：
//   1. 行列窗口必须偶对齐；
//   2. 窗口宽度 >= 18（<=16 在 SH8601 QSPI 上会丢列）；
//   3. 宽 >= 240 时走整行带零拷贝（x0=0, rw=screenW），避免慢速 PSRAM 行拷贝；
//   4. 否则按 64KB 内部 SRAM 条带缓冲分片推送，每片偶数行且不超预算。

#include <stddef.h>
#include <stdint.h>

namespace hw_geom {

constexpr int16_t kMinPushWidth       = 18;
constexpr int16_t kZeroCopyWidthFloor = 240;
constexpr size_t  kDefaultStripBytes  = 65536u;

struct DisplayPushPlan {
  bool    valid      = false;
  int16_t x0         = 0;
  int16_t y0         = 0;
  int16_t rw         = 0;
  int16_t rh         = 0;
  bool    fullWidth  = false;
  int16_t stripRows  = 0;
  int16_t stripCount = 0;
};

inline int16_t stripHeightAt(int16_t rh, int16_t sy, int16_t stripRows) {
  int16_t sh = (int16_t)(rh - sy);
  if (sh > stripRows) sh = stripRows;
  if ((sh & 1) && (sy + sh < rh)) sh--;
  return sh;
}

inline DisplayPushPlan planDisplayPushRect(int16_t x, int16_t y, int16_t w, int16_t h,
                                           int16_t screenW, int16_t screenH,
                                           size_t stripBufBytes = kDefaultStripBytes) {
  DisplayPushPlan p;
  if (w <= 0 || h <= 0 || screenW <= 0 || screenH <= 0) return p;

  int32_t cx0 = x < 0 ? 0 : (int32_t)x;
  int32_t cy0 = y < 0 ? 0 : (int32_t)y;
  int32_t cx1 = (int32_t)x + (int32_t)w;
  int32_t cy1 = (int32_t)y + (int32_t)h;
  if (cx1 > screenW) cx1 = screenW;
  if (cy1 > screenH) cy1 = screenH;
  if (cx1 <= cx0 || cy1 <= cy0) return p;

  // SH8601 QSPI 偶对齐与最小宽度 18 约束
  cx0 &= ~1;
  cx1 = (cx1 + 1) & ~1;
  if (cx1 > screenW) cx1 = screenW;
  if (cx1 - cx0 < kMinPushWidth) {
    cx1 = cx0 + kMinPushWidth;
    if (cx1 > screenW) {
      cx1 = screenW;
      cx0 = (cx1 - kMinPushWidth) & ~1;
      if (cx0 < 0) cx0 = 0;
    }
  }
  cy0 &= ~1;
  cy1 = (cy1 + 1) & ~1;
  if (cy1 > screenH) cy1 = screenH;

  const int16_t rw = (int16_t)(cx1 - cx0);
  const int16_t rh = (int16_t)(cy1 - cy0);
  if (rw <= 0 || rh <= 0) return p;

  p.valid = true;
  p.y0 = (int16_t)cy0;
  p.rh = rh;
  if (rw >= kZeroCopyWidthFloor) {
    p.fullWidth = true;
    p.x0 = 0;
    p.rw = screenW;
    p.stripRows = rh;
    p.stripCount = 1;
  } else {
    p.fullWidth = false;
    p.x0 = (int16_t)cx0;
    p.rw = rw;
    int16_t srows = (int16_t)(stripBufBytes / ((size_t)rw * sizeof(uint16_t))) & ~1;
    if (srows < 2) srows = 2;
    p.stripRows = srows;
    int16_t cnt = 0;
    for (int16_t sy = 0; sy < rh;) {
      int16_t sh = stripHeightAt(rh, sy, srows);
      if (sh <= 0) break;
      sy = (int16_t)(sy + sh);
      cnt++;
    }
    p.stripCount = cnt;
  }
  return p;
}

}  // namespace hw_geom
