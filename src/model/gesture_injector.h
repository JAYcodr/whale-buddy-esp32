#pragma once
// 虚拟触摸手势注入器：将串口 swipe / hold 命令按时间插值成标准 InputEvent 序列
// （TOUCH_DOWN -> 若干 TOUCH_MOVE -> TOUCH_UP），直接汇入 uiTaskFn 的真实触摸路由，
// 从而在真机上脚本化复现滑屏转场、列表惯性滚动、按住说话与上滑取消。

#include <stdint.h>

namespace diag {

enum class InjEvtType : uint8_t {
  TOUCH_DOWN = 0,
  TOUCH_MOVE = 1,
  TOUCH_UP   = 2,
};

struct InjTouchEvent {
  InjEvtType type;
  int16_t    x;
  int16_t    y;
  uint32_t   tsMs;
};

class GestureInjector {
public:
  static constexpr uint32_t kStepMs = 16u;  // 约 60Hz 采样，与触控拖拽同频

  bool active() const { return m_active; }

  void cancel() { m_active = false; }

  // 滑动手势：立即在 (x0,y0) 按下，在 durMs 内线性滑到 (x1,y1) 并抬起。
  void startSwipe(int16_t x0, int16_t y0, int16_t x1, int16_t y1,
                  uint32_t durMs, uint32_t nowMs) {
    if (durMs < 20u) durMs = 20u;
    if (durMs > 3000u) durMs = 3000u;
    m_active = true;
    m_downSent = false;
    m_x0 = x0;
    m_y0 = y0;
    m_x1 = x1;
    m_y1 = y1;
    m_startMs = nowMs;
    m_holdMs = 0u;
    m_moveMs = durMs;
    m_lastMoveMs = nowMs;
  }

  // 按住手势：在 (x0,y0) 停留 holdMs 后，若有位移则在 moveMs 内滑向 (endX,endY) 再抬起。
  // 典型用途：语音页按住说话（endY==y0）或按住上滑取消（endY < y0 - 40）。
  void startHold(int16_t x0, int16_t y0, uint32_t holdMs,
                 int16_t endX, int16_t endY, uint32_t moveMs, uint32_t nowMs) {
    if (holdMs < 20u) holdMs = 20u;
    if (holdMs > 8000u) holdMs = 8000u;
    if (endX == x0 && endY == y0) moveMs = 0u;
    else if (moveMs < 20u) moveMs = 120u;
    else if (moveMs > 2000u) moveMs = 2000u;

    m_active = true;
    m_downSent = false;
    m_x0 = x0;
    m_y0 = y0;
    m_x1 = endX;
    m_y1 = endY;
    m_startMs = nowMs;
    m_holdMs = holdMs;
    m_moveMs = moveMs;
    m_lastMoveMs = nowMs;
  }

  // 每帧循环调一次（可与 hwBusPollInput 串联），有就绪事件时返回 true。
  bool poll(uint32_t nowMs, InjTouchEvent* out) {
    if (!m_active || !out) return false;
    if (!m_downSent) {
      m_downSent = true;
      m_lastMoveMs = nowMs;
      *out = { InjEvtType::TOUCH_DOWN, m_x0, m_y0, nowMs };
      return true;
    }

    const uint32_t elapsed = (uint32_t)(nowMs - m_startMs);
    const uint32_t totalMs = m_holdMs + m_moveMs;
    if (elapsed >= totalMs) {
      m_active = false;
      *out = { InjEvtType::TOUCH_UP, m_x1, m_y1, nowMs };
      return true;
    }

    if ((uint32_t)(nowMs - m_lastMoveMs) < kStepMs) {
      return false;
    }
    m_lastMoveMs = nowMs;

    int16_t cx = m_x0;
    int16_t cy = m_y0;
    if (elapsed > m_holdMs && m_moveMs > 0u) {
      const uint32_t moveEl = elapsed - m_holdMs;
      const int32_t dx = (int32_t)m_x1 - (int32_t)m_x0;
      const int32_t dy = (int32_t)m_y1 - (int32_t)m_y0;
      cx = (int16_t)(m_x0 + (dx * (int32_t)moveEl) / (int32_t)m_moveMs);
      cy = (int16_t)(m_y0 + (dy * (int32_t)moveEl) / (int32_t)m_moveMs);
    }
    *out = { InjEvtType::TOUCH_MOVE, cx, cy, nowMs };
    return true;
  }

private:
  bool     m_active     = false;
  bool     m_downSent   = false;
  int16_t  m_x0         = 0;
  int16_t  m_y0         = 0;
  int16_t  m_x1         = 0;
  int16_t  m_y1         = 0;
  uint32_t m_startMs    = 0;
  uint32_t m_holdMs     = 0;
  uint32_t m_moveMs     = 0;
  uint32_t m_lastMoveMs = 0;
};

}  // namespace diag
