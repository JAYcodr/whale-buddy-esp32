#pragma once
// 真机低侵入环形帧记录仪（Flight Recorder）：
// 录制窗口内严禁向串口打日志（避免干扰帧率），每帧仅往固定数组写入 24 字节 POD；
// 到时或录满后由主循环一次性吐出 JSONL，供 tools/trace_probe.py 计算 P50/P95/P99、
// 实际帧率、脏矩形推屏分布、背光渐变曲线（brtRaw）与动作仲裁跃迁。

#include <stddef.h>
#include <stdint.h>

namespace diag {

enum class FrameBranch : uint8_t {
  NONE          = 0,
  FULL          = 1,
  SETTINGS_LIST = 2,
  RANK_LIST     = 3,
  HOME_STAGE    = 4,
  AOD_PET       = 5,
  TOKENS_STAGE  = 6,
  P4_DAMAGE     = 7,
  APPROVAL_BAR  = 8,
  PRESS_ONLY    = 9,
  TRANSITION    = 10,
};

inline const char* frameBranchName(uint8_t b) {
  switch ((FrameBranch)b) {
    case FrameBranch::FULL:          return "full";
    case FrameBranch::SETTINGS_LIST: return "settings";
    case FrameBranch::RANK_LIST:     return "rank";
    case FrameBranch::HOME_STAGE:    return "home_stage";
    case FrameBranch::AOD_PET:       return "aod_pet";
    case FrameBranch::TOKENS_STAGE:  return "tokens";
    case FrameBranch::P4_DAMAGE:     return "p4_dmg";
    case FrameBranch::APPROVAL_BAR:  return "approval";
    case FrameBranch::PRESS_ONLY:    return "press";
    case FrameBranch::TRANSITION:    return "trans";
    case FrameBranch::NONE:
    default:                         return "idle";
  }
}

enum FlightFlag : uint8_t {
  FLIGHT_AOD       = 1u << 0,
  FLIGHT_SCREENOFF = 1u << 1,
  FLIGHT_APPROVAL  = 1u << 2,
  FLIGHT_PRESS     = 1u << 3,
  FLIGHT_TRANS     = 1u << 4,
  FLIGHT_ANIM      = 1u << 5,
};

struct FlightSample {
  uint32_t tUs;         // 相对录制起点的微秒数
  uint32_t drawPushUs;  // 本帧绘制 + 推屏耗时（us）
  int16_t  dmgW;        // 本帧最大/合集推屏宽
  int16_t  dmgH;        // 本帧最大/合集推屏高
  uint8_t  branch;      // FrameBranch
  uint8_t  targetFps;   // 本帧目标帧率
  uint8_t  dmgCnt;      // 本帧推屏次数
  uint8_t  page;        // UiPage
  uint8_t  nvaState;    // 当前 NvaAnimKey
  uint8_t  animReason;  // AnimReason（命中哪一级仲裁）
  uint8_t  cpuMhz;      // 当前 CPU 频率（80/160/240）
  uint8_t  brtRaw;      // 当前背光原始值 0..255（抓 AOD 渐暗/渐亮曲线）
  uint8_t  flags;       // FlightFlag 位掩码
  uint8_t  reserved[3]; // 保持 24 字节自然对齐
};

static_assert(sizeof(FlightSample) == 24, "FlightSample should stay compact at 24 bytes");

template <size_t Capacity = 256>
class FlightRecorder {
public:
  static constexpr uint32_t kMinDurMs = 100u;
  static constexpr uint32_t kMaxDurMs = 10000u;

  void start(uint64_t nowUs, uint32_t durMs) {
    if (durMs < kMinDurMs) durMs = kMinDurMs;
    if (durMs > kMaxDurMs) durMs = kMaxDurMs;
    m_startUs = nowUs;
    m_durUs = (uint64_t)durMs * 1000ull;
    m_count = 0;
    m_dropped = 0;
    m_recording = true;
    m_readyToDump = false;
  }

  void stopNow() {
    if (!m_recording) return;
    m_recording = false;
    m_readyToDump = true;
  }

  bool isRecording() const { return m_recording; }
  bool isReadyToDump() const { return m_readyToDump; }
  size_t count() const { return m_count; }
  uint32_t dropped() const { return m_dropped; }
  uint32_t durationMs() const { return (uint32_t)(m_durUs / 1000ull); }
  const FlightSample& at(size_t i) const { return m_buf[i]; }

  void record(uint64_t nowUs, FlightSample sample) {
    if (!m_recording) return;
    const uint64_t relUs = (nowUs >= m_startUs) ? (nowUs - m_startUs) : 0ull;
    if (relUs >= m_durUs) {
      m_recording = false;
      m_readyToDump = true;
      return;
    }
    sample.tUs = (uint32_t)relUs;
    if (m_count < Capacity) {
      m_buf[m_count++] = sample;
      if (m_count >= Capacity) {
        // 录满立即停录待吐出，保留起始关键窗口的完整逐帧样本。
        m_recording = false;
        m_readyToDump = true;
      }
    } else {
      m_dropped++;
    }
  }

  bool pollDone(uint64_t nowUs) {
    if (m_recording && nowUs >= m_startUs && (nowUs - m_startUs) >= m_durUs) {
      m_recording = false;
      m_readyToDump = true;
    }
    return m_readyToDump;
  }

  void markDumped() {
    m_readyToDump = false;
    m_count = 0;
    m_dropped = 0;
  }

private:
  FlightSample m_buf[Capacity] = {};
  uint64_t     m_startUs       = 0;
  uint64_t     m_durUs         = 0;
  size_t       m_count         = 0;
  uint32_t     m_dropped       = 0;
  bool         m_recording     = false;
  bool         m_readyToDump   = false;
};

}  // namespace diag
