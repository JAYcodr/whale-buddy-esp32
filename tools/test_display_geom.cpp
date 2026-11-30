// 主机单测：验证 hw_geom::planDisplayPushRect 的偶对齐、minW=18、零拷贝阈值与 64KB 条带切片不变量。
#include "hw/display_geom.h"

#include <cstdio>
#include <cstdint>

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

uint32_t xorshift32(uint32_t& s) {
  s ^= s << 13;
  s ^= s >> 17;
  s ^= s << 5;
  return s;
}

void verifyInvariants(int16_t x, int16_t y, int16_t w, int16_t h, int16_t sw, int16_t sh) {
  const auto p = hw_geom::planDisplayPushRect(x, y, w, h, sw, sh);
  const int32_t cx0 = x < 0 ? 0 : (int32_t)x;
  const int32_t cy0 = y < 0 ? 0 : (int32_t)y;
  const int32_t cx1 = (int32_t)x + (int32_t)w > sw ? sw : (int32_t)x + (int32_t)w;
  const int32_t cy1 = (int32_t)y + (int32_t)h > sh ? sh : (int32_t)y + (int32_t)h;
  const bool expectValid = (w > 0 && h > 0 && cx1 > cx0 && cy1 > cy0);
  check(p.valid == expectValid, "validity matches clipped overlap");
  if (!p.valid) return;

  // 1. 屏幕越界检查
  check(p.x0 >= 0 && p.y0 >= 0 && p.x0 + p.rw <= sw && p.y0 + p.rh <= sh,
        "planned rect strictly inside screen bounds");
  // 2. SH8601 偶对齐约束（x0, rw, y0, rh 均须为偶数）
  check((p.x0 & 1) == 0 && (p.rw & 1) == 0 && (p.y0 & 1) == 0 && (p.rh & 1) == 0,
        "SH8601 even col/row alignment");
  // 3. 最小宽度 >= 18（避免丢列）
  check(p.rw >= hw_geom::kMinPushWidth, "width >= 18 avoids SH8601 column drop");
  // 4. 覆盖原始裁剪区域（不可漏推任何有效像素）
  check(p.x0 <= cx0 && p.x0 + p.rw >= cx1 && p.y0 <= cy0 && p.y0 + p.rh >= cy1,
        "planned rect covers entire clipped input rect");
  // 5. 宽 >= 240 走整行带零拷贝；否则走 64KB 条带分片
  if (p.fullWidth) {
    check(p.x0 == 0 && p.rw == sw && p.stripCount == 1, "fullWidth uses full screen width zero-copy");
  } else {
    check(p.rw < hw_geom::kZeroCopyWidthFloor, "non-fullWidth strictly < 240");
    check(p.stripRows >= 2 && (p.stripRows & 1) == 0, "stripRows even and >= 2");
    check((size_t)p.rw * (size_t)p.stripRows * sizeof(uint16_t) <= hw_geom::kDefaultStripBytes,
          "each strip fits within 64KB internal SRAM buffer");
    int16_t covered = 0;
    int16_t strips = 0;
    for (int16_t sy = 0; sy < p.rh;) {
      int16_t s = hw_geom::stripHeightAt(p.rh, sy, p.stripRows);
      check(s > 0 && (s & 1) == 0, "every strip has positive even height");
      covered = (int16_t)(covered + s);
      sy = (int16_t)(sy + s);
      strips++;
    }
    check(covered == p.rh && strips == p.stripCount, "strips partition rh cleanly");
  }
}

}  // namespace

int main() {
  // 屏参用测试本地常量（避免 src/ 外也不写裸 368，保持一致）。
  constexpr int16_t kW = 368;
  constexpr int16_t kH = 448;

  // 无效/完全越界输入
  check(!hw_geom::planDisplayPushRect(0, 0, 0, 10, kW, kH).valid, "w=0 invalid");
  check(!hw_geom::planDisplayPushRect(0, 0, 10, 0, kW, kH).valid, "h=0 invalid");
  check(!hw_geom::planDisplayPushRect(-20, 0, 10, 10, kW, kH).valid, "off-left invalid");
  check(!hw_geom::planDisplayPushRect(kW, 0, 10, 10, kW, kH).valid, "off-right invalid");
  check(!hw_geom::planDisplayPushRect(0, -10, 10, 10, kW, kH).valid, "off-top invalid");
  check(!hw_geom::planDisplayPushRect(0, kH, 10, 10, kW, kH).valid, "off-bottom invalid");

  // 贴右边沿 1px 极窄矩形：必须向左退位补齐到宽 18 且不越界
  {
    const auto p = hw_geom::planDisplayPushRect(kW - 1, 101, 1, 3, kW, kH);
    check(p.valid && p.x0 == kW - 18 && p.rw == 18 && p.y0 == 100 && p.rh == 4 && !p.fullWidth,
          "right-edge 1px rect backs off to [W-18, W) even aligned");
  }

  // 贴左边沿奇数起点、宽 5px：扩展到 [0, 18)
  {
    const auto p = hw_geom::planDisplayPushRect(1, 1, 5, 5, kW, kH);
    check(p.valid && p.x0 == 0 && p.rw == 18 && p.y0 == 0 && p.rh == 6,
          "left-edge odd narrow rect aligns to [0, 18)");
  }

  // 238 vs 240 零拷贝门槛精确判定
  {
    const auto p238 = hw_geom::planDisplayPushRect(20, 50, 238, 100, kW, kH);
    check(p238.valid && !p238.fullWidth && p238.x0 == 20 && p238.rw == 238,
          "238px stays on strip path");
    const auto p239Odd = hw_geom::planDisplayPushRect(21, 50, 238, 100, kW, kH);
    // x0=20, x1=260 => rw=240 => 触发整行带零拷贝
    check(p239Odd.valid && p239Odd.fullWidth && p239Odd.x0 == 0 && p239Odd.rw == kW,
          "odd align expanding rw to 240 promotes to fullWidth zero-copy");
    const auto p240 = hw_geom::planDisplayPushRect(20, 50, 240, 100, kW, kH);
    check(p240.valid && p240.fullWidth && p240.x0 == 0 && p240.rw == kW,
          "240px triggers fullWidth zero-copy");
  }

  // 200x400 超 64KB（160KB）必须拆成多条带，每条 <= 64KB
  {
    const auto p = hw_geom::planDisplayPushRect(10, 10, 200, 400, kW, kH);
    check(p.valid && !p.fullWidth && p.stripCount == 3 && p.stripRows == 162,
          "200x400 splits into 3 strips of max 162 rows (<=64KB)");
  }

  // 2000 组随机矩形压力测试（含负坐标、超界、小矩形、宽矩形）
  uint32_t seed = 0xC0FFEE42u;
  for (int i = 0; i < 2000; i++) {
    int16_t x = (int16_t)((int32_t)(xorshift32(seed) % 440) - 36);
    int16_t y = (int16_t)((int32_t)(xorshift32(seed) % 520) - 36);
    int16_t w = (int16_t)(xorshift32(seed) % 420);
    int16_t h = (int16_t)(xorshift32(seed) % 500);
    verifyInvariants(x, y, w, h, kW, kH);
  }

  std::printf("%d checks, %d failed\n", g_checks, g_failed);
  return g_failed == 0 ? 0 : 1;
}
