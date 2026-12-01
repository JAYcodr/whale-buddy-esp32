#pragma once
// 纯交互式滑屏状态机与物理模型（零 Arduino / UI 依赖，可主机单测）。
// 负责：
//   1. 方向死区判定（小阈值 10px 启动横向拖拽）；
//   2. 1:1 跟手位移跟踪与换向检测；
//   3. 抬手速度估算（EMA 滤波 + 停顿衰减）与过半/轻甩目标判定；
//   4. 临界阻尼弹簧收尾步进（支持抬手后中途再次按下“接住”）。

#include <math.h>
#include <stdint.h>

namespace swipe_pager {

enum class State : uint8_t {
  IDLE     = 0,
  DRAGGING = 1,
  SETTLING = 2,
};

enum class SettleResult : uint8_t {
  NONE          = 0,
  MOVING        = 1,
  COMMIT_TARGET = 2,
  REVERT_ORIGIN = 3,
};

struct Config {
  int16_t pageW             = 0;       // 逻辑页宽（由调用方显式传入 UI_W）
  int16_t startThresholdPx  = 10;      // 启动横向拖拽的最小位移
  float   flingVelPxPerSec  = 340.0f;  // 轻甩切页速度阈值（px/s）
  float   maxVelPxPerSec    = 2400.0f; // 继承初速度上限（px/s）
  float   springOmega       = 22.0f;   // 临界阻尼弹簧角频率（rad/s，约 180-220ms 落位）
  uint32_t velStaleUs       = 80000u;  // 停顿超过此时间后松手，速度衰减归零
};

class Pager {
 public:
  void reset() {
    m_state = State::IDLE;
    m_offsetPx = 0.0f;
    m_velPxPerSec = 0.0f;
    m_goalPx = 0.0f;
    m_dragBaseOffset = 0.0f;
    m_dragStartX = 0;
    m_lastMoveX = 0;
    m_lastMoveUs = 0;
    m_lastStepUs = 0;
    m_originIdx = 0;
    m_targetDir = 0;
  }

  State state() const { return m_state; }
  bool isActive() const { return m_state != State::IDLE; }
  bool isDragging() const { return m_state == State::DRAGGING; }
  bool isSettling() const { return m_state == State::SETTLING; }

  int8_t originIdx() const { return m_originIdx; }
  // 当前正在露出的邻页方向：-1 表示手指向左滑（看右侧页 idx+1），+1 表示向右滑（看左侧页 idx-1），0 表示未定。
  int8_t targetDir() const { return m_targetDir; }
  float offsetPx() const { return m_offsetPx; }
  float velPxPerSec() const { return m_velPxPerSec; }
  float goalPx() const { return m_goalPx; }

  int8_t targetRingIdx(int ringCount = 6) const {
    if (ringCount <= 0) return m_originIdx;
    if (m_targetDir < 0) return (int8_t)((m_originIdx + 1) % ringCount);
    if (m_targetDir > 0) return (int8_t)((m_originIdx + ringCount - 1) % ringCount);
    return m_originIdx;
  }

  // 归一化线性进度 u ∈ [0, 1]，用于 transComposeFrame(..., linearProgress=true)。
  float progress01(const Config& cfg) const {
    if (cfg.pageW <= 0) return 0.0f;
    float a = fabsf(m_offsetPx) / (float)cfg.pageW;
    if (a < 0.0f) a = 0.0f;
    if (a > 1.0f) a = 1.0f;
    return a;
  }

  // 手指按下：若当前正在 SETTLING，直接“接住”切回 DRAGGING。
  // 返回 true 表示接住了正在进行的转场，调用方应抑制本次点击/按下高亮。
  bool onDown(int16_t x, uint64_t nowUs) {
    if (m_state != State::SETTLING) return false;
    m_state = State::DRAGGING;
    m_dragBaseOffset = m_offsetPx;
    m_dragStartX = x;
    m_lastMoveX = x;
    m_lastMoveUs = nowUs;
    m_velPxPerSec = 0.0f;
    return true;
  }

  // 手指移动：IDLE 时检测是否越过横向死区；DRAGGING 时 1:1 更新位移并估算速度。
  // 返回 true 表示当前处于 DRAGGING 且位移（或方向）已由本状态机接管。
  bool onMove(int16_t x, int16_t y, int16_t startX, int16_t startY,
              int8_t originRingIdx, uint64_t nowUs, const Config& cfg) {
    if (m_state == State::SETTLING) return false;

    if (m_state == State::IDLE) {
      const int16_t dx = x - startX;
      const int16_t dy = y - startY;
      const int16_t adx = dx < 0 ? -dx : dx;
      const int16_t ady = dy < 0 ? -dy : dy;
      if (adx < cfg.startThresholdPx || adx <= ady) {
        return false;
      }
      m_state = State::DRAGGING;
      m_originIdx = originRingIdx;
      m_dragBaseOffset = 0.0f;
      m_dragStartX = x;
      m_lastMoveX = x;
      m_lastMoveUs = nowUs;
      m_velPxPerSec = 0.0f;
      // 刚过死区时用当前 dx 起步，避免从 0 跳变或吞掉首段移动。
      m_offsetPx = clampOffset((float)dx, cfg.pageW);
      m_dragBaseOffset = m_offsetPx;
      updateDirFromOffset();
      return true;
    }

    // DRAGGING
    const float nextOffset = clampOffset(m_dragBaseOffset + (float)(x - m_dragStartX), cfg.pageW);
    if (nowUs > m_lastMoveUs) {
      const uint64_t dtUs = nowUs - m_lastMoveUs;
      if (dtUs >= 1000u && dtUs <= 150000u) {
        const float instV = (float)(x - m_lastMoveX) * 1000000.0f / (float)dtUs;
        m_velPxPerSec = m_velPxPerSec * 0.45f + instV * 0.55f;
      } else if (dtUs > 150000u) {
        m_velPxPerSec = 0.0f;
      }
    }
    m_lastMoveX = x;
    m_lastMoveUs = nowUs;
    m_offsetPx = nextOffset;
    updateDirFromOffset();
    return true;
  }

  // 手指抬起：决定目标（COMMIT 或 REVERT），进入 SETTLING。
  void onUp(uint64_t nowUs, const Config& cfg) {
    if (m_state != State::DRAGGING) return;
    // 若抬手前手指已在屏幕停顿较久，清空历史速度，避免慢拖停住松手却误触发 fling。
    if (nowUs > m_lastMoveUs && (nowUs - m_lastMoveUs) > cfg.velStaleUs) {
      m_velPxPerSec = 0.0f;
    }
    const float w = (float)cfg.pageW;
    if (m_velPxPerSec > cfg.maxVelPxPerSec) m_velPxPerSec = cfg.maxVelPxPerSec;
    if (m_velPxPerSec < -cfg.maxVelPxPerSec) m_velPxPerSec = -cfg.maxVelPxPerSec;

    bool commit = false;
    if (fabsf(m_velPxPerSec) >= cfg.flingVelPxPerSec) {
      // 仅当速度方向与当前露出方向一致时才顺势切页；反向甩动则回弹。
      if ((m_velPxPerSec < 0.0f && m_offsetPx <= 0.0f) ||
          (m_velPxPerSec > 0.0f && m_offsetPx >= 0.0f)) {
        commit = true;
      }
    } else if (fabsf(m_offsetPx) >= w * 0.5f) {
      commit = true;
    }

    if (commit) {
      if (m_targetDir == 0) {
        m_targetDir = (m_velPxPerSec < 0.0f) ? -1 : 1;
      }
      m_goalPx = (m_targetDir < 0) ? -w : w;
    } else {
      m_goalPx = 0.0f;
    }
    m_state = State::SETTLING;
    m_lastStepUs = nowUs;
  }

  // 推进一帧临界阻尼弹簧；返回 MOVING / COMMIT_TARGET / REVERT_ORIGIN。
  SettleResult stepSettle(uint64_t nowUs, const Config& cfg) {
    if (m_state != State::SETTLING) return SettleResult::NONE;

    uint64_t dtUs = (nowUs > m_lastStepUs) ? (nowUs - m_lastStepUs) : 0u;
    m_lastStepUs = nowUs;
    if (dtUs > 50000u) dtUs = 50000u;  // 防止单帧卡顿导致积分过大
    float dt = (float)dtUs / 1000000.0f;
    if (dt <= 0.0f) dt = 0.016f;

    const float omega = cfg.springOmega;
    const float omega2 = omega * omega;
    const float twoOmega = 2.0f * omega;

    // 拆成 <= 8ms 子步，保证不同帧率下弹簧稳定性。
    while (dt > 0.0f) {
      const float sub = (dt > 0.008f) ? 0.008f : dt;
      const float disp = m_offsetPx - m_goalPx;
      const float acc = -omega2 * disp - twoOmega * m_velPxPerSec;
      m_velPxPerSec += acc * sub;
      m_offsetPx += m_velPxPerSec * sub;
      dt -= sub;
    }

    // 夹紧不越过目标页边界
    const float w = (float)cfg.pageW;
    if (m_offsetPx > w) {
      m_offsetPx = w;
      if (m_velPxPerSec > 0.0f) m_velPxPerSec = 0.0f;
    } else if (m_offsetPx < -w) {
      m_offsetPx = -w;
      if (m_velPxPerSec < 0.0f) m_velPxPerSec = 0.0f;
    }

    const float rem = fabsf(m_offsetPx - m_goalPx);
    if (rem < 0.75f && fabsf(m_velPxPerSec) < 18.0f) {
      const bool committed = (fabsf(m_goalPx) > 0.5f);
      m_offsetPx = m_goalPx;
      m_velPxPerSec = 0.0f;
      m_state = State::IDLE;
      return committed ? SettleResult::COMMIT_TARGET : SettleResult::REVERT_ORIGIN;
    }
    return SettleResult::MOVING;
  }

 private:
  static float clampOffset(float v, int16_t pageW) {
    const float w = (float)pageW;
    if (v > w) return w;
    if (v < -w) return -w;
    return v;
  }

  void updateDirFromOffset() {
    if (m_offsetPx < -0.5f) {
      m_targetDir = -1;
    } else if (m_offsetPx > 0.5f) {
      m_targetDir = 1;
    }
  }

  State    m_state          = State::IDLE;
  float    m_offsetPx       = 0.0f;
  float    m_velPxPerSec    = 0.0f;
  float    m_goalPx         = 0.0f;
  float    m_dragBaseOffset = 0.0f;
  int16_t  m_dragStartX     = 0;
  int16_t  m_lastMoveX      = 0;
  uint64_t m_lastMoveUs     = 0;
  uint64_t m_lastStepUs     = 0;
  int8_t   m_originIdx      = 0;
  int8_t   m_targetDir      = 0;
};

}  // namespace swipe_pager
