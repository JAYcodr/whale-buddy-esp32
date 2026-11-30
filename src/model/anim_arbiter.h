#pragma once
// 宠物 10 级动作优先级仲裁器：纯逻辑、无 Arduino 依赖。
// 对应 ARCHITECTURE.md §4.2 优先级表，并返回命中的 AnimReason 枚举，
// 既可直接主机单测全部互斥边界，又能写进 FlightRecorder 让 Agent 直接观测“为什么播了这个动作”。

#include "anim/nva.h"
#include <stdint.h>

namespace anim_arbiter {

enum class AnimReason : uint8_t {
  AOD_LOCKED       = 0,  // 1: AOD 生效期间严禁主状态机改姿势
  APPROVAL_OR_WAIT = 1,  // 2: 审批浮层 / wait>0 中断点击与一次性动画
  DEMO             = 2,  // 3: 串口 demo 预览
  CLICK            = 3,  // 4: 点按宠物动画
  ONESHOT          = 4,  // 5: 任务完成/异常一次性动画
  WORK_INTERLUDE   = 5,  // 6a: 长任务插曲动作
  WORK_TOOL        = 6,  // 6b: 工具感知工作动作
  WALK_RUN         = 7,  // 7: 舞台漫步/小跑
  RETIRE_YAWN      = 8,  // 8a: 闲置困倦哈欠
  RETIRE_SLEEP     = 9,  // 8b: 闲置入睡
  CHOREO           = 10, // 9: LLM 导演剧本
  BG_POOL          = 11, // 10: 空闲巡游池
};

struct ArbiterInput {
  bool       aodActive           = false;
  bool       approvalActive      = false;
  uint8_t    waitCount           = 0;
  uint8_t    runCount            = 0;
  int        demoIdx             = -1;
  bool       clickAnimActive     = false;
  NvaAnimKey clickAnimKey        = NvaAnimKey::CLICK;
  bool       oneShotActive       = false;
  NvaAnimKey oneShotKey          = NvaAnimKey::SUCCESS;
  bool       workInterludeActive = false;
  NvaAnimKey workInterludeKey    = NvaAnimKey::IDLE;
  NvaAnimKey heldWorkKey         = NvaAnimKey::WORKING;
  bool       isWalking           = false;
  bool       isRunning           = false;
  bool       retireYawn          = false;
  bool       retireSleep         = false;
  int        choreoAnim          = -1;
  NvaAnimKey bgAutoKey           = NvaAnimKey::IDLE;
};

struct ArbiterDecision {
  bool       apply          = true;   // false = AOD 锁定，严禁调 nvaSetState
  NvaAnimKey key            = NvaAnimKey::IDLE;
  bool       once           = false;
  bool       clearClick     = false;
  bool       clearOneShot   = false;
  bool       enteredBgPool  = false;
  AnimReason reason         = AnimReason::BG_POOL;
};

inline ArbiterDecision decidePetAnim(const ArbiterInput& in) {
  ArbiterDecision d{};

  // 1: AOD 期间由 AOD 姿势机独占，主状态机严禁碰 nvaSetState。
  if (in.aodActive) {
    d.apply = false;
    d.reason = AnimReason::AOD_LOCKED;
    return d;
  }

  // 2: 审批浮层或 wait>0：最高交互优先级，中断点击与一次性动画。
  if (in.approvalActive || in.waitCount > 0) {
    d.key = NvaAnimKey::WAITING;
    d.once = false;
    d.clearClick = true;
    d.clearOneShot = true;
    d.reason = AnimReason::APPROVAL_OR_WAIT;
    return d;
  }

  // 3: 串口 demo 预览
  if (in.demoIdx >= 0 && in.demoIdx < (int)NvaAnimKey::COUNT) {
    d.key = (NvaAnimKey)in.demoIdx;
    d.once = false;
    d.clearClick = true;
    d.clearOneShot = true;
    d.reason = AnimReason::DEMO;
    return d;
  }

  // 4: 点按宠物动画
  if (in.clickAnimActive) {
    d.key = in.clickAnimKey;
    d.once = true;
    d.reason = AnimReason::CLICK;
    return d;
  }

  // 5: 一次性任务完成/异常/醒来动画
  if (in.oneShotActive) {
    d.key = in.oneShotKey;
    d.once = true;
    d.reason = AnimReason::ONESHOT;
    return d;
  }

  // 6: 运行中任务（插曲优先于常规工具动作）
  if (in.runCount > 0) {
    if (in.workInterludeActive) {
      d.key = in.workInterludeKey;
      d.once = false;
      d.reason = AnimReason::WORK_INTERLUDE;
    } else {
      d.key = in.heldWorkKey;
      d.once = false;
      d.reason = AnimReason::WORK_TOOL;
    }
    return d;
  }

  // 7: 舞台行走 / 小跑
  if (in.isWalking) {
    d.key = in.isRunning ? NvaAnimKey::HAPPY_RUN : NvaAnimKey::CRAB_WALK;
    d.once = false;
    d.reason = AnimReason::WALK_RUN;
    return d;
  }

  // 8: 闲置困倦 / 入睡
  if (in.retireYawn) {
    d.key = NvaAnimKey::YAWN;
    d.once = true;
    d.reason = AnimReason::RETIRE_YAWN;
    return d;
  }
  if (in.retireSleep) {
    d.key = NvaAnimKey::SLEEP;
    d.once = false;
    d.reason = AnimReason::RETIRE_SLEEP;
    return d;
  }

  // 9: LLM 导演剧本
  if (in.choreoAnim >= 0 && in.choreoAnim < (int)NvaAnimKey::COUNT) {
    d.key = (NvaAnimKey)in.choreoAnim;
    d.once = false;
    d.reason = AnimReason::CHOREO;
    return d;
  }

  // 10: 空闲背景巡游池
  d.key = in.bgAutoKey;
  d.once = false;
  d.enteredBgPool = true;
  d.reason = AnimReason::BG_POOL;
  return d;
}

}  // namespace anim_arbiter
