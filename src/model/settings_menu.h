#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "model/settings.h"

namespace settings_menu {

enum RowKind : uint8_t { RK_GROUP, RK_CHOICE, RK_SLIDER, RK_TOGGLE, RK_ACT };

enum RowId : uint8_t {
  R_GRP_SCR = 0, R_BRIGHT, R_SLEEP,
  R_GRP_AOD,     R_AOD, R_AOD_NIGHT,
  R_GRP_SND,     R_VOLUME, R_TTS, R_QUIET, R_MIC_GAIN, R_TEST,
  R_GRP_BAT,     R_CHGLIM, R_CHGSPD,
  R_GRP_BEH,     R_HOME, R_PWR, R_CHOREO,
  R_GRP_DEV,     R_REPROV, R_RESET,
  R_THEME,       // 界面风格：放在屏幕组首位（见 kRows），枚举值追加在末尾以保持既有 id 稳定
  R_PET,         // 桌面宠物：诺瓦 / Clawd（见 kRows），追加在末尾保持既有 RowId 不变
  R_CL_LIGHT,    // 值班簿浅色模式开关（追加在末尾保持既有 RowId 不变）
  R_ROW_COUNT
};

struct ChoiceSet {
  const char* const* labels;
  const uint16_t*    values;
  uint8_t            n;
};

constexpr const char* kSleepLbl[]   = { "15 秒", "30 秒", "1 分钟", "2 分钟" };
constexpr uint16_t    kSleepVal[]   = { 15, 30, 60, 120 };
constexpr const char* kAodLbl[]     = { "关", "仅插电", "常开" };
constexpr uint16_t    kAodVal[]     = { 0, 1, 2 };
constexpr const char* kNightLbl[]   = { "暗一档", "暗两档", "跟随亮度" };
constexpr uint16_t    kNightVal[]   = { 0, 1, 2 };
constexpr const char* kLimLbl[]     = { "80%", "90%", "100%" };
constexpr uint16_t    kLimVal[]     = { 80, 90, 100 };
constexpr const char* kSpdLbl[]     = { "温和", "自动", "快速" };
constexpr uint16_t    kSpdVal[]     = { 0, 1, 2 };
constexpr const char* kHomeLbl[]    = { "宠物", "订阅", "榜单" };
constexpr uint16_t    kHomeVal[]    = { 0, 1, 2 };
constexpr const char* kPwrLbl[]     = { "自适应", "长续航", "灵动" };
constexpr uint16_t    kPwrVal[]     = { 0, 1, 2 };
constexpr const char* kMicGainLbl[] = { "18 dB", "24 dB", "30 dB", "36 dB", "42 dB" };
constexpr uint16_t    kMicGainVal[] = { 18, 24, 30, 36, 42 };
constexpr const char* kThemeLbl[]   = { "深海原版", "深蓝潮汐", "值班簿" };
constexpr uint16_t    kThemeVal[]   = { 0, 1, 2 };
constexpr const char* kPetLbl[]     = { "诺瓦", "Clawd" };
constexpr uint16_t    kPetVal[]     = { 0, 1 };

enum SetId : uint8_t {
  SET_SLEEP = 0,
  SET_AOD,
  SET_NIGHT,
  SET_CHGLIM,
  SET_CHGSPD,
  SET_HOME,
  SET_PWR,
  SET_MIC_GAIN,
  SET_THEME,
  SET_PET,
  SET_COUNT
};

constexpr ChoiceSet kSets[] = {
  { kSleepLbl,   kSleepVal,   4 },   // SET_SLEEP
  { kAodLbl,     kAodVal,     3 },   // SET_AOD
  { kNightLbl,   kNightVal,   3 },   // SET_NIGHT
  { kLimLbl,     kLimVal,     3 },   // SET_CHGLIM
  { kSpdLbl,     kSpdVal,     3 },   // SET_CHGSPD
  { kHomeLbl,    kHomeVal,    3 },   // SET_HOME
  { kPwrLbl,     kPwrVal,     3 },   // SET_PWR
  { kMicGainLbl, kMicGainVal, 5 },   // SET_MIC_GAIN
  { kThemeLbl,   kThemeVal,   3 },   // SET_THEME
  { kPetLbl,     kPetVal,     2 },   // SET_PET
};
static_assert(sizeof(kSets) / sizeof(kSets[0]) == SET_COUNT, "kSets 与 SetId 必须一一对应");

struct RowDef {
  uint8_t     kind;
  uint8_t     id;
  const char* label;
  uint8_t     set;     // RK_CHOICE 用 SetId
};

constexpr RowDef kRows[] = {
  { RK_GROUP,  R_GRP_SCR,   "外观与显示",     0 },
  { RK_CHOICE, R_THEME,     "界面风格",       SET_THEME },
  { RK_TOGGLE, R_CL_LIGHT,  "浅色模式",       0 },
  { RK_CHOICE, R_PET,       "桌面宠物",       SET_PET },
  { RK_CHOICE, R_HOME,      "默认首页",       SET_HOME },
  { RK_SLIDER, R_BRIGHT,    "亮度",           0 },
  { RK_CHOICE, R_SLEEP,     "亮屏时间",       SET_SLEEP },
  { RK_CHOICE, R_AOD,       "熄屏显示",       SET_AOD },
  { RK_CHOICE, R_AOD_NIGHT, "AOD 亮度保护",   SET_NIGHT },

  { RK_GROUP,  R_GRP_SND,   "声音与语音",     0 },
  { RK_SLIDER, R_VOLUME,    "音量",           0 },
  { RK_TOGGLE, R_TTS,       "语音播报",       0 },
  { RK_TOGGLE, R_QUIET,     "夜间静音 23-08", 0 },
  { RK_ACT,    R_TEST,      "试听语音",       0 },
  { RK_CHOICE, R_MIC_GAIN,  "收音增益",       SET_MIC_GAIN },

  { RK_GROUP,  R_GRP_BAT,   "电池与续航",     0 },
  { RK_CHOICE, R_PWR,       "功耗档",         SET_PWR },
  { RK_CHOICE, R_CHGLIM,    "充电上限",       SET_CHGLIM },
  { RK_CHOICE, R_CHGSPD,    "充电速度",       SET_CHGSPD },

  { RK_GROUP,  R_GRP_DEV,   "系统与设备",     0 },
  { RK_TOGGLE, R_CHOREO,    "AI 编排",        0 },
  { RK_ACT,    R_REPROV,    "重新配网",       0 },
  { RK_ACT,    R_RESET,     "恢复默认",       0 },
};
constexpr uint8_t kRowCount = (uint8_t)(sizeof(kRows) / sizeof(kRows[0]));

// 仅在当前上下文有效时显示：非值班簿隐藏浅色模式，AOD 关闭隐藏亮度保护，播报关闭隐藏夜间静音。
inline bool rowVisible(const NovaSettings& cfg, uint8_t id) {
  switch (id) {
    case R_CL_LIGHT:  return cfg.uiTheme == 2;
    case R_AOD_NIGHT: return cfg.aodMode != aod::OFF;
    case R_QUIET:     return cfg.ttsEnabled;
    default:          return true;
  }
}

inline int8_t findRowById(uint8_t id) {
  for (uint8_t i = 0; i < kRowCount; i++) {
    if (kRows[i].id == id) return (int8_t)i;
  }
  return -1;
}

inline uint16_t rowValue(const NovaSettings& cfg, uint8_t id) {
  switch (id) {
    case R_BRIGHT:    return cfg.brightPct;
    case R_SLEEP:     return cfg.batSleepSec;
    case R_AOD:       return cfg.aodMode;
    case R_AOD_NIGHT: return cfg.aodNightCap;
    case R_VOLUME:    return cfg.soundPct;
    case R_TTS:       return cfg.ttsEnabled ? 1 : 0;
    case R_QUIET:     return cfg.quietHours ? 1 : 0;
    case R_MIC_GAIN:  return cfg.micGainDb;
    case R_CHGLIM:    return cfg.chargeLimitPct;
    case R_CHGSPD:    return (uint16_t)cfg.chargeSpeed;
    case R_HOME:      return (uint16_t)cfg.homePage;
    case R_PWR:       return (uint16_t)cfg.powerProfile;
    case R_CHOREO:    return cfg.choreoEnabled ? 1 : 0;
    case R_THEME:     return cfg.uiTheme;
    case R_CL_LIGHT:  return cfg.claudeLight ? 1 : 0;
    case R_PET:       return cfg.petKind;
    default:          return 0;
  }
}

inline const char* choiceLabel(const ChoiceSet& cs, uint16_t v) {
  for (uint8_t i = 0; i < cs.n; i++) {
    if (cs.values[i] == v) return cs.labels[i];
  }
  return "--";
}

inline void valueText(const NovaSettings& cfg, uint8_t id, char* buf, size_t n) {
  buf[0] = '\0';
  if (id == R_BRIGHT) {
    snprintf(buf, n, "%u%%", (unsigned)cfg.brightPct);
    return;
  }
  if (id == R_VOLUME) {
    snprintf(buf, n, "%u%%", (unsigned)cfg.soundPct);
    return;
  }
  const int8_t idx = findRowById(id);
  const uint8_t setIdx = (idx >= 0 && kRows[idx].set < SET_COUNT) ? kRows[idx].set : 0;
  snprintf(buf, n, "%s", choiceLabel(kSets[setIdx], rowValue(cfg, id)));
}

inline uint8_t choiceCols(uint8_t n) { return (n >= 4) ? 2 : n; }

inline uint8_t choiceRows(uint8_t n) {
  const uint8_t cols = choiceCols(n);
  return (uint8_t)((n + cols - 1) / cols);
}

}  // namespace settings_menu
