#pragma once
#include <stdint.h>

// 音效种类。前 7 项与 tools/assets/sfx_table.json 的 sfx_kind 字段一一对应，
// 顺序即查表下标 —— 新增必须追加在末尾，不能插队（否则老表全部错位）。
enum class SfxKind : uint8_t {
  NAV_TICK = 0,       // 纯导航：翻页 / 切 Tab / 展开 dock / 列表重绘
  NEW_EVENT,
  APPROVAL_ARRIVE,
  ACCEPT,
  DENY,
  LOW_BATT,
  SETTING_OK,
  NAV_CONFIRM,        // 做成了某件事：发消息 / 录音上传 / 播报 / 跳端 / 回主页
};

void sfxPlay(SfxKind kind, uint8_t volPct = 100);
void sfxPlayPet(SfxKind kind, uint8_t volPct, uint8_t petKind);
void sfxPlayClawdReaction(uint8_t animKey, uint8_t volPct, uint8_t hour, bool timeValid, bool respectQuiet = true);
void sfxPlayClawdEvent(const char* evt, uint8_t volPct, uint8_t hour, bool timeValid, bool respectQuiet = true);
bool sfxSpeakFile(const char* path, uint8_t volPct, uint8_t hour, bool timeValid, bool respectQuiet = true);
