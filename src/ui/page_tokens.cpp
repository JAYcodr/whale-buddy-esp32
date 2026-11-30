#include "ui/pages.h"
#include "ui/theme.h"
#include "ui/themes/theme_ops.h"
#include "ui/themes/tokens_shared.h"

void pageTokensOnEnter(uint32_t nowMs) {
  auto& ts = ui::themes::tokens_shared::tokensState();
  ts.enterMs = nowMs;
  ts.animAnchorMs = nowMs;
  ts.selIdx = -1;
  ts.pulseIdx = -1;
  ts.pulseActive = false;
  for (int i = 0; i < MAX_TOKEN_DAYS; i++) {
    ts.colActive[i] = false;
    ts.colFrom[i] = 0.0f;
  }
  ui::themes::tokensOps(ui::UiTheme::CLAUDE).onEnter(nowMs);
}

bool pageTokensIsAnimating(const NovaState& st, const NovaSettings& cfg, uint32_t nowMs) {
  return ui::themes::tokensOps(ui::activeTheme()).isAnimating(st, cfg, nowMs);
}

void pageTokensDrawStage(NovaCanvas& c, const NovaState& st, const NovaSettings& cfg,
                         uint32_t nowMs) {
  ui::themes::tokensOps(ui::activeTheme()).drawStage(c, st, cfg, nowMs);
}

void pageTokensDrawHud(NovaCanvas& c, const NovaState& st) {
  ui::themes::tokensOps(ui::activeTheme()).drawHud(c, st);
}

void pageTokensDraw(NovaCanvas& c, const NovaState& st, uint32_t nowMs) {
  ui::themes::tokensOps(ui::activeTheme()).draw(c, st, nowMs);
}

UiAction pageTokensTap(int16_t x, int16_t y, const NovaState& st, uint32_t nowMs) {
  return ui::themes::tokensOps(ui::activeTheme()).tap(x, y, st, nowMs);
}

bool pageTokensHitRect(int16_t x, int16_t y, const NovaState& st, const NovaSettings&,
                       ui::Rect* out) {
  return ui::themes::tokensOps(ui::activeTheme()).hitRect(x, y, st, out);
}

ui::Rect pageTokensStageRect() {
  return ui::themes::tokensOps(ui::activeTheme()).stageRect();
}

int pageTokensStageDamage(const NovaState& st, ui::Rect* out, int maxRects) {
  return ui::themes::tokensOps(ui::activeTheme()).stageDamage(st, out, maxRects);
}

void pageTokensOnExit() {
  auto& ts = ui::themes::tokens_shared::tokensState();
  ts.pulseActive = false;
  for (int i = 0; i < MAX_TOKEN_DAYS; i++) {
    ts.colActive[i] = false;
  }
  ui::themes::tokensOps(ui::activeTheme()).onExit();
}

void pageTokensOnThemeChange() {
  ui::themes::tokens_shared::tokensState().selIdx = -1;
  pageTokensOnExit();
  ui::themes::tokensOps(ui::UiTheme::CLAUDE).onThemeChange();
}
