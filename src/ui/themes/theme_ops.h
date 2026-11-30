#pragma once

#include <stdint.h>

#include "model/settings.h"
#include "model/state.h"
#include "ui/canvas.h"
#include "ui/pages.h"
#include "ui/theme.h"

namespace ui::themes {

struct SettingsDrawCtx;

struct RankOps {
  void     (*draw)(NovaCanvas& c, const NovaState& st, float scrollY, bool hasScrolled, uint8_t viewMode);
  void     (*drawList)(NovaCanvas& c, const NovaState& st, float scrollY, bool hasScrolled, uint8_t viewMode);
  UiAction (*tap)(int16_t x, int16_t y, uint8_t& viewMode);
  bool     (*hitRect)(int16_t x, int16_t y, const NovaState& st, ui::Rect* out);
  void     (*onExit)();
};

struct SettingsOps {
  void (*draw)(NovaCanvas& c, const NovaState& st, const NovaSettings& cfg, const SettingsDrawCtx& ctx);
  void (*drawList)(NovaCanvas& c, const NovaState& st, const NovaSettings& cfg, const SettingsDrawCtx& ctx);
};

const RankOps& rankOpsOcean();
const RankOps& rankOpsTide();
const RankOps& rankOpsClaude();

const SettingsOps& settingsOpsOcean();
const SettingsOps& settingsOpsTide();
const SettingsOps& settingsOpsClaude();

inline const RankOps& rankOps(UiTheme t) {
  switch (t) {
    case UiTheme::TIDE:   return rankOpsTide();
    case UiTheme::CLAUDE: return rankOpsClaude();
    default:              return rankOpsOcean();
  }
}

inline const SettingsOps& settingsOps(UiTheme t) {
  switch (t) {
    case UiTheme::TIDE:   return settingsOpsTide();
    case UiTheme::CLAUDE: return settingsOpsClaude();
    default:              return settingsOpsOcean();
  }
}

}  // namespace ui::themes
