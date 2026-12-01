#include "ui/pages.h"
#include "ui/theme.h"
#include "ui/themes/theme_ops.h"

const char* pageChatQuickCmdText(int) {
  return "";
}

bool pageChatIsHoldBtn(int16_t x, int16_t y, const NovaState& st) {
  return ui::themes::chatOps(ui::activeTheme()).isHoldBtn(x, y, st);
}

bool pageChatCanStartHold(const NovaState& st) {
  return !st.chat.draftActive && st.rec.state != 1 && st.rec.state != 2;
}

bool pageChatIsAnimating(const NovaState& st) {
  return ui::themes::chatOps(ui::activeTheme()).isAnimating(st);
}

int pageChatDamage(const NovaState& st, ui::Rect* out, int maxRects) {
  return ui::themes::chatOps(ui::activeTheme()).damage(st, out, maxRects);
}

void pageChatDraw(NovaCanvas& c, const NovaState& st) {
  ui::themes::chatOps(ui::activeTheme()).draw(c, st);
}

UiAction pageChatTap(int16_t x, int16_t y, const NovaState& st) {
  return ui::themes::chatOps(ui::activeTheme()).tap(x, y, st);
}

bool pageChatHitRect(int16_t x, int16_t y, const NovaState& st, const NovaSettings&, ui::Rect* out) {
  return ui::themes::chatOps(ui::activeTheme()).hitRect(x, y, st, out);
}

void pageChatTouchDown(int16_t, uint32_t) {}
bool pageChatScrollTouchMove(int16_t, uint32_t, const NovaState&) { return false; }
void pageChatScrollTouchUp(uint32_t, const NovaState&) {}
bool pageChatTick(uint32_t, const NovaState&) { return false; }
bool pageChatIsFlinging() { return false; }
void pageChatScrollCancel() {}
void pageChatOnExit() { pageChatScrollCancel(); }
