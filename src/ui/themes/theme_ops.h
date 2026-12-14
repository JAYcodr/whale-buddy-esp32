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
  void     (*draw)(NovaCanvas& c, const NovaState& st, float scrollY, bool hasScrolled, uint8_t viewMode, int8_t topLiftPx);
  void     (*drawList)(NovaCanvas& c, const NovaState& st, float scrollY, bool hasScrolled, uint8_t viewMode, int8_t topLiftPx);
  UiAction (*tap)(int16_t x, int16_t y, uint8_t& viewMode, float scrollY, const NovaState& st);
  bool     (*hitRect)(int16_t x, int16_t y, const NovaState& st, float scrollY, ui::Rect* out);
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

struct DictateOps {
  void (*draw)(NovaCanvas& c, const NovaState& st);
};

struct TokensOps {
  void     (*onEnter)(uint32_t nowMs);
  bool     (*isAnimating)(const NovaState& st, const NovaSettings& cfg, uint32_t nowMs);
  void     (*draw)(NovaCanvas& c, const NovaState& st, uint32_t nowMs);
  void     (*drawStage)(NovaCanvas& c, const NovaState& st, const NovaSettings& cfg, uint32_t nowMs);
  void     (*drawHud)(NovaCanvas& c, const NovaState& st);
  UiAction (*tap)(int16_t x, int16_t y, const NovaState& st, uint32_t nowMs);
  bool     (*hitRect)(int16_t x, int16_t y, const NovaState& st, ui::Rect* out);
  ui::Rect (*stageRect)();
  int      (*stageDamage)(const NovaState& st, ui::Rect* out, int maxRects);
  void     (*onExit)();
  void     (*onThemeChange)();
};

struct HomeOps {
  void     (*draw)(NovaCanvas& c, const NovaState& st, const NovaSettings& cfg, uint32_t frame);
  void     (*drawStage)(NovaCanvas& c, const NovaState& st, const NovaSettings& cfg, uint32_t frame,
                        int16_t* outX, int16_t* outY, int16_t* outW, int16_t* outH);
  ui::Rect (*dockHitRect)(const NovaState& st);
  void     (*stageHitBounds)(int16_t oy, int16_t* outTop, int16_t* outBot, int16_t* outPetTop);
  void     (*setDecision)(const char* text, uint8_t kind, uint32_t nowMs);
  bool     (*takeDecisionExpired)(uint32_t nowMs);
  void     (*onThemeChange)();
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

const DictateOps& dictateOpsOcean();
const DictateOps& dictateOpsTide();
const DictateOps& dictateOpsClaude();

const TokensOps& tokensOpsOcean();
const TokensOps& tokensOpsTide();
const TokensOps& tokensOpsClaude();

const HomeOps& homeOpsOcean();
const HomeOps& homeOpsTide();
const HomeOps& homeOpsClaude();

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

inline const DictateOps& dictateOps(UiTheme t) {
  switch (t) {
    case UiTheme::TIDE: return dictateOpsTide();
    case UiTheme::CLAUDE: return dictateOpsClaude();
    default: return dictateOpsOcean();
  }
}

inline const TokensOps& tokensOps(UiTheme t) {
  switch (t) {
    case UiTheme::TIDE:   return tokensOpsTide();
    case UiTheme::CLAUDE: return tokensOpsClaude();
    default:              return tokensOpsOcean();
  }
}

inline const HomeOps& homeOps(UiTheme t) {
  switch (t) {
    case UiTheme::TIDE:   return homeOpsTide();
    case UiTheme::CLAUDE: return homeOpsClaude();
    default:              return homeOpsOcean();
  }
}

}  // namespace ui::themes
