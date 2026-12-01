// 主机单测：perf_win.h（窗口统计/分位数/JSON 行）与 perf_plan.h（矩阵步骤表）。
// 这两块是「真机性能记录」的算术与跑单来源，算错了后面所有数字都不可信，
// 所以在上板之前先把边界（0 帧、溢出桶、单帧、满窗）和矩阵覆盖钉死。

#include "model/perf_plan.h"
#include "model/perf_win.h"
#include "ui/pages.h"  // 只用来断言 page 编号与 UiPage 对齐

#include <cstdio>
#include <cstring>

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

void checkEq(long got, long want, const char* msg) {
  g_checks++;
  if (got != want) {
    g_failed++;
    std::printf("FAIL: %s (got %ld want %ld)\n", msg, got, want);
  }
}

// ── 页面编号必须与 UiPage 同值：矩阵表用的是裸 uint8_t ──
void testPageIdsMatchUiPage() {
  checkEq(perf::PAGE_HOME, (long)UiPage::HOME, "PAGE_HOME == UiPage::HOME");
  checkEq(perf::PAGE_QUOTA, (long)UiPage::QUOTA, "PAGE_QUOTA == UiPage::QUOTA");
  checkEq(perf::PAGE_RANK, (long)UiPage::RANK, "PAGE_RANK == UiPage::RANK");
  checkEq(perf::PAGE_DETAIL, (long)UiPage::DETAIL, "PAGE_DETAIL == UiPage::DETAIL");
  checkEq(perf::PAGE_SETTINGS, (long)UiPage::SETTINGS, "PAGE_SETTINGS == UiPage::SETTINGS");
  checkEq(perf::PAGE_TOKENS, (long)UiPage::TOKENS, "PAGE_TOKENS == UiPage::TOKENS");
  checkEq(perf::PAGE_CHAT, (long)UiPage::CHAT, "PAGE_CHAT == UiPage::CHAT");
}

// ── 空窗口 ──
void testEmptyWindow() {
  perf::Window w;
  w.reset();
  char buf[1024];
  perf::RowMeta m;
  std::snprintf(m.label, sizeof(m.label), "%s", "empty");
  const int n = w.formatRow(buf, sizeof(buf), m, 3000000u);
  check(n > 0, "empty window still formats a row");
  check(std::strstr(buf, "\"f\":0") != nullptr, "empty window has 0 frames");
  check(std::strstr(buf, "\"fps\":0.0") != nullptr, "empty window fps is 0.0");
  check(std::strstr(buf, "\"p50\":0") != nullptr, "empty window p50 is 0");
}

// ── 60fps 满窗：60 帧 / 1 秒 ──
void testSixtyFps() {
  perf::Window w;
  w.reset();
  const uint32_t stepUs = 16667;
  uint32_t t = 0;
  for (int i = 0; i < 60; i++) {
    w.onTick(t, 60);
    w.onFrame(t, 10500, (uint8_t)diag::FrameBranch::HOME_STAGE, 60, 0, 0);
    t += stepUs;
  }
  checkEq((long)w.frames, 60, "60 frames counted");
  checkEq((long)w.rateX10(w.frames, 1000000u) / 10, 60, "60 frames in 1s -> 60fps");
  const uint32_t p50 = w.pctOf(w.ivHist, w.frames, 50, perf::kIvBucketUs);
  checkEq((long)(p50 / 1000u), 16, "p50 interval bucket is 16ms");
  const uint32_t p95 = w.pctOf(w.ivHist, w.frames, 95, perf::kIvBucketUs);
  const uint32_t p99 = w.pctOf(w.ivHist, w.frames, 99, perf::kIvBucketUs);
  check(p50 <= p95 && p95 <= p99, "percentiles are monotonic");
  checkEq((long)w.overBudget, 0, "16.7ms frames are within 60fps budget");
  checkEq((long)w.brHist[(uint8_t)diag::FrameBranch::HOME_STAGE], 60, "branch histogram");
  checkEq((long)w.dominantTarget(), 60, "dominant target fps");
  const uint32_t u95 = w.pctOf(w.pushHist, w.frames, 95, perf::kPushBucketUs);
  checkEq((long)(u95 / 1000u), 10, "push p95 bucket ~10ms (200us buckets)");
  checkEq((long)(w.pushSumUs / w.frames), 10500, "push mean is exact sum/count");
}

// ── 掉帧：目标 60fps 却 40ms 一帧 ──
void testOverBudget() {
  perf::Window w;
  w.reset();
  uint32_t t = 0;
  for (int i = 0; i < 10; i++) {
    w.onFrame(t, 12000, (uint8_t)diag::FrameBranch::FULL, 60, 3, 4);
    t += 40000;
  }
  // 首帧没有上一帧可比，所以超预算计数是 9
  checkEq((long)w.overBudget, 9, "40ms frames flagged as over budget at 60fps target");
  checkEq((long)(w.pctOf(w.ivHist, w.frames, 50, perf::kIvBucketUs) / 1000u), 40,
          "p50 interval 40ms");
}

// ── 溢出桶：AOD 200ms、熄屏/异常 300ms ──
void testOverflowBucket() {
  perf::Window w;
  w.reset();
  int i = 0;
  for (i = 0; i < 5; i++) w.onFrame((uint32_t)i * 200000u, 51800, 5, 5, 6, 0);
  checkEq((long)(w.pctOf(w.ivHist, w.frames, 50, perf::kIvBucketUs) / 1000u), 200,
          "200ms frames land in bucket 200");
  perf::Window w2;
  w2.reset();
  for (i = 0; i < 5; i++) w2.onFrame((uint32_t)i * 400000u, 1000, 5, 5, 6, 0);
  checkEq((long)(w2.pctOf(w2.ivHist, w2.frames, 99, perf::kIvBucketUs) / 1000u), 255,
          "400ms frames clamp into overflow bucket 255");
  checkEq((long)w2.ivMaxUs, 400000, "max interval keeps exact value");
}

// ── 单帧窗口：不能算出假分位 ──
void testSingleFrame() {
  perf::Window w;
  w.reset();
  w.onFrame(5000, 9000, (uint8_t)diag::FrameBranch::FULL, 60, 0, 0);
  checkEq((long)w.frames, 1, "single frame counted");
  checkEq((long)w.pctOf(w.ivHist, w.frames, 50, perf::kIvBucketUs), 0,
          "single frame has no interval (p50=0)");
  checkEq((long)w.overBudget, 0, "single frame cannot be over budget");
}

// ── 目标帧率分布：一格里目标从 60 掉到 10 能看出来 ──
void testTargetDistribution() {
  perf::Window w;
  w.reset();
  uint32_t t = 0;
  for (int i = 0; i < 30; i++) { w.onTick(t, 60); t += 16667u; }
  for (int i = 0; i < 10; i++) { w.onTick(t, 10); t += 100000u; }
  checkEq((long)w.dominantTarget(), 60, "dominant target picks the majority");
  checkEq((long)w.tfHist[0], 30, "60fps slot counted");
  checkEq((long)w.tfHist[3], 10, "10fps slot counted");
  checkEq((long)w.tfMin, 10, "min target fps");
  checkEq((long)w.tfMax, 60, "max target fps");
  checkEq((long)w.ticks, 40, "tick count");
}

// ── JSON 行：字段齐、能塞进缓冲、缓冲太小要报错而不是截断 ──
void testJsonRow() {
  perf::Window w;
  w.reset();
  uint32_t t = 0;
  for (int i = 0; i < 20; i++) {
    w.onFrame(t, 8300, (uint8_t)diag::FrameBranch::P4_DAMAGE, 30, 2, 3);
    t += 33333u;
  }
  perf::RowMeta m;
  m.index = 7;
  m.tMs = 12345;
  m.theme = 2;
  m.light = 1;
  m.page = perf::PAGE_QUOTA;
  m.tab = 0xFF;
  m.power = 1;
  m.bat = 66;
  m.mv = 3801;
  std::snprintf(m.label, sizeof(m.label), "%s", "claude_lt.quota.gesture");
  std::snprintf(m.note, sizeof(m.note), "%s", "sanity");

  char buf[1024];
  const int n = w.formatRow(buf, sizeof(buf), m, 1000000u);
  check(n > 0, "row formats");
  check(buf[0] == '{', "row starts with {");
  check(buf[n - 1] == '\n', "row ends with newline");
  const char* must[] = { "\"i\":7", "\"th\":2", "\"lt\":1", "\"pg\":1", "\"pwr\":1",
                         "\"lbl\":\"claude_lt.quota.gesture\"", "\"f\":20", "\"tf\":30",
                         "\"br\":{\"p4_dmg\":20}", "\"note\":\"sanity\"", "\"bat\":66", "\"nc\":0", "\"nr\":0", "\"ns\":0" };
  for (const char* key : must) check(std::strstr(buf, key) != nullptr, key);
  check(std::strstr(buf, "\"tab\"") == nullptr, "tab is omitted when not a settings page");

  // 括号平衡（粗检，正式解析在 perf_probe.py 的 --self-test）
  int depth = 0;
  bool balanced = true;
  for (int i = 0; i < n - 1; i++) {
    if (buf[i] == '{') depth++;
    else if (buf[i] == '}') { depth--; if (depth < 0) balanced = false; }
    else if (buf[i] == '"') {
      i++;
      while (i < n - 1 && buf[i] != '"') i++;
    }
  }
  check(balanced && depth == 0, "braces balanced");

  // 缓冲不够：必须返回 -1，不能写出边界
  char small[96];
  checkEq(w.formatRow(small, sizeof(small), m, 1000000u), -1, "tiny buffer returns -1");
}

// ── 矩阵：覆盖数、去重、字段合法 ──
void testPlan() {
  perf::PlanCfg cfg;
  perf::Step steps[perf::kMaxPlanSteps];
  const uint16_t n = perf::buildPlan(cfg, steps, perf::kMaxPlanSteps);

  // 主矩阵 4 主题 × 10 页变体 = 40 静止；其中 9 个变体有自带动画 = 36；
  // 转场 4×6=24；AOD 4×3=12；审批 4；宠物 24；电源代表 2 档 × 3 主题 × 3 页 = 18。
  checkEq(n, 154, "default plan step count");

  int idleN = 0, animN = 0, gestureN = 0, petN = 0, transN = 0, aodN = 0, apN = 0, repN = 0;
  int lightN = 0;
  bool bad = false;
  for (uint16_t i = 0; i < n; i++) {
    const perf::Step& s = steps[i];
    if (s.ms == 0 || s.ms > 8000) bad = true;
    if (s.theme > 2) bad = true;
    if (s.page != perf::PAGE_NONE && s.page > perf::PAGE_CHAT) bad = true;
    if (std::strlen(s.label) == 0 || std::strlen(s.label) >= sizeof(s.label)) bad = true;
    if (s.light) lightN++;
    if (s.power != 0) repN++;
    switch (s.scene) {
      case perf::SC_IDLE: idleN++; break;
      case perf::SC_ANIM: animN++; break;
      case perf::SC_GESTURE: gestureN++; break;
      case perf::SC_PET: petN++; break;
      case perf::SC_TRANS: transN++; break;
      case perf::SC_AOD_IN:
      case perf::SC_AOD:
      case perf::SC_AOD_OUT: aodN++; break;
      case perf::SC_APPROVAL: apN++; break;
      default: bad = true; break;
    }
    // 标签唯一：重复说明表项写重了，分析时会被合并
    for (uint16_t j = i + 1; j < n; j++) {
      if (std::strcmp(steps[i].label, steps[j].label) == 0) bad = true;
    }
  }
  check(!bad, "every step has sane fields and a unique label");
  checkEq(idleN, 40, "idle cells");
  checkEq(animN, 20, "anim cells (main matrix + power reps)");
  checkEq(gestureN, 30, "gesture cells (main matrix + power reps)");
  checkEq(petN, 24, "pet action cells");
  checkEq(transN, 24, "transition cells");
  checkEq(aodN, 12, "AOD cells");
  checkEq(apN, 4, "approval cells");
  checkEq(lightN, 28, "claude light coverage (main matrix + trans/aod/approval)");
  checkEq(repN, 18, "power profile rep cells");

  // 关掉所有可选项：只剩主矩阵
  perf::PlanCfg bare;
  bare.pets = bare.trans = bare.aod = bare.approval = bare.powerRep = false;
  const uint16_t n2 = perf::buildPlan(bare, steps, perf::kMaxPlanSteps);
  checkEq(n2, 72, "bare plan keeps only the theme x page matrix");

  // 只跑一个主题
  perf::PlanCfg one;
  one.themes = 0x04;  // 只 CLAUDE
  const uint16_t n3 = perf::buildPlan(one, steps, perf::kMaxPlanSteps);
  // 10 静止 + 9 动画 + 6 转场 + 3 AOD + 1 审批 + 24 宠物 + 6 电源代表
  checkEq(n3, 58, "single-theme plan");

  // 专项跑单：关掉主矩阵后只剩转场（4 主题 × 6 个目标页）
  perf::PlanCfg transOnly;
  transOnly.matrix = false;
  transOnly.pets = transOnly.aod = transOnly.approval = transOnly.powerRep = false;
  transOnly.trans = true;
  const uint16_t n4 = perf::buildPlan(transOnly, steps, perf::kMaxPlanSteps);
  checkEq(n4, 24, "trans-only plan");
  bool allTrans = true;
  for (uint16_t i = 0; i < n4; i++) {
    if (steps[i].scene != perf::SC_TRANS) allTrans = false;
  }
  check(allTrans, "trans-only plan contains only transitions");

  // 预设跑单：数字对得上固件里 start* 系列的口径
  checkEq(perf::buildQuickPlan(steps, perf::kMaxPlanSteps, 2000), 18, "quick preset (claude only)");
  checkEq(perf::buildTailPlan(steps, perf::kMaxPlanSteps, 4000), 52, "tail preset (trans/aod/approval/pets)");
  checkEq(perf::buildTransPlan(steps, perf::kMaxPlanSteps, 400), 24, "trans preset");
  checkEq(perf::buildFullPlan(steps, perf::kMaxPlanSteps, 4000), 154, "full preset");

  // 截断安全：容量不足时返回不超容量
  perf::Step tiny[5];
  checkEq(perf::buildPlan(cfg, tiny, 5), 5, "plan truncates at capacity");
}

}  // namespace

int main() {
  testPageIdsMatchUiPage();
  testEmptyWindow();
  testSixtyFps();
  testOverBudget();
  testOverflowBucket();
  testSingleFrame();
  testTargetDistribution();
  testJsonRow();
  testPlan();

  if (g_failed) {
    std::printf("FAILED %d/%d checks\n", g_failed, g_checks);
    return 1;
  }
  std::printf("PASS %d checks (perf_win + perf_plan)\n", g_checks);
  return 0;
}
