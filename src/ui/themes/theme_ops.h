#pragma once

#include <stdint.h>

#include "model/state.h"
#include "ui/canvas.h"
#include "ui/pages.h"
#include "ui/theme.h"

namespace ui::themes {

struct RankOps {
  void     (*draw)(NovaCanvas& c, const NovaState& st, float scrollY, bool hasScrolled, uint8_t viewMode);
  void     (*drawList)(NovaCanvas& c, const NovaState& st, float scrollY, bool hasScrolled, uint8_t viewMode);
  UiAction (*tap)(int16_t x, int16_t y, uint8_t& viewMode);
  bool     (*hitRect)(int16_t x, int16_t y, const NovaState& st, ui::Rect* out);
  void     (*onExit)();
};

const RankOps& rankOpsOcean();
const RankOps& rankOpsTide();
const RankOps& rankOpsClaude();

inline const RankOps& rankOps(UiTheme t) {
  switch (t) {
    case UiTheme::TIDE:   return rankOpsTide();
    case UiTheme::CLAUDE: return rankOpsClaude();
    default:              return rankOpsOcean();
  }
}

}  // namespace ui::themes
