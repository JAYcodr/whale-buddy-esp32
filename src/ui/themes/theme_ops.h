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

struct ChatOps {
  void     (*draw)(NovaCanvas& c, const NovaState& st);
  bool     (*isHoldBtn)(int16_t x, int16_t y, const NovaState& st);
  bool     (*isAnimating)(const NovaState& st);
  int      (*damage)(const NovaState& st, ui::Rect* out, int maxRects);
  UiAction (*tap)(int16_t x, int16_t y, const NovaState& st);
  bool     (*hitRect)(int16_t x, int16_t y, const NovaState& st, ui::Rect* out);
};

const RankOps& rankOpsOcean();
const RankOps& rankOpsTide();
const RankOps& rankOpsClaude();

const SettingsOps& settingsOpsOcean();
const SettingsOps& settingsOpsTide();
const SettingsOps& settingsOpsClaude();

const ChatOps& chatOpsOcean();
const ChatOps& chatOpsTide();
const ChatOps& chatOpsClaude();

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

inline const ChatOps& chatOps(UiTheme t) {
  switch (t) {
    case UiTheme::TIDE:   return chatOpsTide();
    case UiTheme::CLAUDE: return chatOpsClaude();
    default:              return chatOpsOcean();
  }
}

}  // namespace ui::themes
