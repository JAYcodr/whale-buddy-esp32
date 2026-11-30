#include "ui/pages.h"

#include <string.h>

#include "model/settings.h"

namespace {

struct ActionKeyMap {
  UiAction::Kind kind;
  const char*    key;
};

// 用 NVS key 字符串绑定 kSettings[]，增删设置项不再依赖手写下标。
constexpr ActionKeyMap kActionMap[] = {
  { UiAction::SET_HOME,      "home" },
  { UiAction::SET_POWER,     "pwr" },
  { UiAction::SET_SOUND,     "snd" },
  { UiAction::SET_BRIGHT,    "brt" },
  { UiAction::SET_TTS,       "tts" },
  { UiAction::SET_QUIET,     "quiet" },
  { UiAction::SET_CHOREO,    "choreo" },
  { UiAction::SET_BATSLEEP,  "sleep_s" },
  { UiAction::SET_CHGLIMIT,  "chg_lim" },
  { UiAction::SET_CHGSPEED,  "chg_spd" },
  { UiAction::SET_AOD_MODE,  "aod" },
  { UiAction::SET_AOD_NIGHT, "aod_night" },
  { UiAction::SET_MIC_GAIN,  "mic_gain" },
  { UiAction::SET_THEME,        "theme" },
  { UiAction::SET_CLAUDE_LIGHT, "cl_light" },
  { UiAction::SET_PET,          "pet" },
};

}  // namespace

bool settingsApplyAction(UiAction::Kind kind, int value) {
  for (const ActionKeyMap& m : kActionMap) {
    if (m.kind != kind) continue;
    for (const SettingDef& d : kSettings) {
      if (strcmp(d.key, m.key) != 0) continue;
      settingsFieldSet(settingsMut(), d, settingsSanitize(d, (value < 0) ? 0 : (uint16_t)value));
      settingsSave();
      return true;
    }
    return false;
  }
  return false;
}
