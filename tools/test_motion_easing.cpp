// 主机单测：覆盖 src/ui/easing.h 全部缓动曲线边界 + src/ui/transition.cpp 7 种转场的逐帧像素正确性。
#include "ui/canvas.h"
#include "ui/easing.h"
#include "ui/theme.h"
#include "ui/transition.h"
#include <canvas/Arduino_Canvas.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {

int g_checks = 0;
int g_failed = 0;

void check(bool cond, const char* msg) {
  g_checks++;
  if (!cond) {
    g_failed++;
    std::printf("FAIL: %s\n", msg);
  }
}

bool nearf(float a, float b, float eps = 1e-4f) {
  return std::fabs(a - b) <= eps;
}

void testEasing() {
  // clamp01 & lerp
  check(nearf(ease::clamp01(-0.5f), 0.0f), "clamp01 negative");
  check(nearf(ease::clamp01(0.25f), 0.25f), "clamp01 mid");
  check(nearf(ease::clamp01(1.8f), 1.0f), "clamp01 >1");
  check(nearf(ease::lerp(10.0f, 30.0f, 0.25f), 15.0f), "lerp 0.25");

  // progress 边界：dur=0 / 正常进度 / 超过时长 / uint32 回绕
  check(nearf(ease::progress(100, 100, 0), 1.0f), "progress dur=0 returns 1");
  check(nearf(ease::progress(100, 100, 200), 0.0f), "progress t=start returns 0");
  check(nearf(ease::progress(200, 100, 200), 0.5f), "progress mid returns 0.5");
  check(nearf(ease::progress(500, 100, 200), 1.0f), "progress past end clamps to 1");
  check(nearf(ease::progress(50u, 0xFFFFFFF0u, 100u), 0.66f, 0.01f),
        "progress handles uint32 wrap-around");

  // 单调曲线端点与单调性
  using CurveFn = float (*)(float);
  const CurveFn monotonic[] = { ease::outCubic, ease::outQuart, ease::outQuint, ease::inOutCubic };
  for (CurveFn fn : monotonic) {
    check(nearf(fn(0.0f), 0.0f), "curve(0)==0");
    check(nearf(fn(1.0f), 1.0f), "curve(1)==1");
    float prev = fn(0.0f);
    bool mono = true;
    for (int i = 1; i <= 100; i++) {
      float cur = fn((float)i / 100.0f);
      if (cur + 1e-6f < prev) mono = false;
      prev = cur;
    }
    check(mono, "curve is monotonically non-decreasing");
  }

  // outQuart 比 outCubic 收尾更柔（中段更靠前）
  check(ease::outQuart(0.5f) > ease::outCubic(0.5f), "outQuart(0.5) > outCubic(0.5)");
  check(ease::outQuint(0.5f) > ease::outQuart(0.5f), "outQuint(0.5) > outQuart(0.5)");
  check(nearf(ease::inOutCubic(0.5f), 0.5f), "inOutCubic symmetric midpoint");

  // outBack 必须有约 1.10 的过冲峰值且端点精确落到 0/1
  check(nearf(ease::outBack(0.0f), 0.0f), "outBack(0)==0");
  check(nearf(ease::outBack(1.0f), 1.0f), "outBack(1)==1");
  float peak = 0.0f;
  for (int i = 0; i <= 200; i++) {
    float v = ease::outBack((float)i / 200.0f);
    if (v > peak) peak = v;
  }
  check(peak > 1.08f && peak < 1.12f, "outBack overshoot peak within [1.08, 1.12]");

  // approachFactor 帧率无关性：2×16ms 组合必须等于 1×32ms
  {
    const float f16 = ease::approachFactor(16, 60.0f);
    const float f32 = ease::approachFactor(32, 60.0f);
    const float remTwoSteps = (1.0f - f16) * (1.0f - f16);
    const float remOneStep  = (1.0f - f32);
    check(nearf(remTwoSteps, remOneStep, 1e-4f), "approachFactor is frame-rate independent");
    check(nearf(ease::approachFactor(0, 60.0f), 0.0f), "approachFactor dt=0 returns 0");
    check(nearf(ease::approachFactor(16, 0.0f), 1.0f), "approachFactor tau=0 snaps to 1");
  }
}

void testTransitions() {
  Arduino_Canvas canvas(UI_W, UI_H, nullptr);
  canvas.begin();
  const size_t nPx = (size_t)UI_W * UI_H;

  // 构造对比鲜明且各行可区分的源帧与目标帧
  std::vector<uint16_t> from(nPx);
  std::vector<uint16_t> to(nPx);
  for (int y = 0; y < UI_H; y++) {
    for (int x = 0; x < UI_W; x++) {
      // 源帧偏亮青蓝，目标帧偏暖珊瑚红，且带上坐标纹理以便分辨偏移方向
      from[(size_t)y * UI_W + x] = (uint16_t)(0x07FFu ^ (uint16_t)((x & 3) | ((y & 3) << 5)));
      to[(size_t)y * UI_W + x]   = (uint16_t)(0xF800u ^ (uint16_t)((x & 3) | ((y & 3) << 11)));
    }
  }

  uint16_t* fb = canvas.getFramebuffer();
  const TransKind allKinds[] = {
    TransKind::SLIDE_LEFT, TransKind::SLIDE_RIGHT,
    TransKind::SHEET_UP,   TransKind::SHEET_DOWN,
    TransKind::FADE,       TransKind::POP_IN, TransKind::POP_OUT,
  };

  // 值班簿主题（slideSplitY=0）：所有转场在 u=0 等于 from，u=1 等于 to，u=0.5 与两端都不同
  ui::setActiveTheme(ui::UiTheme::CLAUDE);
  for (TransKind k : allKinds) {
    transComposeFrame(canvas, from.data(), to.data(), k, 0.0f);
    check(std::memcmp(fb, from.data(), nPx * sizeof(uint16_t)) == 0,
          "CLAUDE u=0 matches from buffer exactly");

    transComposeFrame(canvas, from.data(), to.data(), k, 1.0f);
    check(std::memcmp(fb, to.data(), nPx * sizeof(uint16_t)) == 0,
          "CLAUDE u=1 matches to buffer exactly");

    transComposeFrame(canvas, from.data(), to.data(), k, 0.4f);
    check(std::memcmp(fb, from.data(), nPx * sizeof(uint16_t)) != 0 &&
          std::memcmp(fb, to.data(), nPx * sizeof(uint16_t)) != 0,
          "u=0.4 produces distinct intermediate frame");
  }

  // SLIDE_LEFT 中间帧几何方向断言：左边是源帧右移切片，右边是目标帧左切片
  {
    const float u = 0.5f;
    const float e = ease::outCubic(u);
    const int offset = (int)(e * UI_W + 0.5f);
    const int keepFrom = UI_W - offset;
    transComposeFrame(canvas, from.data(), to.data(), TransKind::SLIDE_LEFT, u);
    const size_t row = 200u * UI_W;
    check(fb[row + 0] == from[row + offset], "SLIDE_LEFT left pixel comes from from[offset]");
    check(fb[row + keepFrom] == to[row + 0], "SLIDE_LEFT right seam starts with to[0]");
  }

  // SLIDE_RIGHT 方向断言：左边是目标帧右段，右边是源帧左段
  {
    const float u = 0.5f;
    const float e = ease::outCubic(u);
    const int offset = (int)(e * UI_W + 0.5f);
    const int keepFrom = UI_W - offset;
    transComposeFrame(canvas, from.data(), to.data(), TransKind::SLIDE_RIGHT, u);
    const size_t row = 200u * UI_W;
    check(fb[row + 0] == to[row + keepFrom], "SLIDE_RIGHT left pixel comes from to[keepFrom]");
    check(fb[row + offset] == from[row + 0], "SLIDE_RIGHT right seam starts with from[0]");
  }

  // SHEET_UP：上半屏压暗、下半屏从目标帧顶部滑入
  {
    std::vector<uint16_t> whiteFrom(nPx, 0xFFFFu);
    std::vector<uint16_t> blueTo(nPx, 0x001Fu);
    transComposeFrame(canvas, whiteFrom.data(), blueTo.data(), TransKind::SHEET_UP, 0.5f);
    // 顶部第 0 行应比 0xFFFF 暗（但大于 0），底部最后一行应是纯蓝目标帧
    check(fb[0] < 0xFFFFu && fb[0] > 0x0000u, "SHEET_UP dims upper background rows");
    check(fb[(size_t)(UI_H - 1) * UI_W] == 0x001Fu, "SHEET_UP copies destination sheet at bottom");
  }

  // FADE：纯黑 -> 纯白在中间帧应单调变亮
  {
    std::vector<uint16_t> black(nPx, 0x0000u);
    std::vector<uint16_t> white(nPx, 0xFFFFu);
    transComposeFrame(canvas, black.data(), white.data(), TransKind::FADE, 0.2f);
    uint16_t c1 = fb[1000];
    transComposeFrame(canvas, black.data(), white.data(), TransKind::FADE, 0.6f);
    uint16_t c2 = fb[1000];
    check(c1 > 0x0000u && c2 > c1 && c2 < 0xFFFFu, "FADE blends monotonically from black to white");
  }

  // OCEAN 主题顶栏冻结带（y<46）在 SLIDE_LEFT 期间必须固定等于目标帧
  {
    ui::setActiveTheme(ui::UiTheme::OCEAN);
    transComposeFrame(canvas, from.data(), to.data(), TransKind::SLIDE_LEFT, 0.3f);
    check(std::memcmp(fb, to.data(), (size_t)46 * UI_W * sizeof(uint16_t)) == 0,
          "OCEAN SLIDE_LEFT keeps top 46px band pinned to destination");
    ui::setActiveTheme(ui::UiTheme::CLAUDE);
  }
}

}  // namespace

int main() {
  testEasing();
  testTransitions();
  std::printf("%d checks, %d failed\n", g_checks, g_failed);
  return g_failed == 0 ? 0 : 1;
}
