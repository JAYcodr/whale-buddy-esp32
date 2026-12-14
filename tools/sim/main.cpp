#include "anim/nva.h"
#include "model/settings.h"
#include "model/state.h"
#include "ui/canvas.h"
#include "ui/nav.h"
#include "ui/theme.h"
#include <canvas/Arduino_Canvas.h>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <zlib.h>

static void writeBe32(std::vector<uint8_t>& out, uint32_t v) {
  out.push_back((uint8_t)(v >> 24));
  out.push_back((uint8_t)(v >> 16));
  out.push_back((uint8_t)(v >> 8));
  out.push_back((uint8_t)v);
}

static void writeChunk(std::vector<uint8_t>& out, const char tag[4], const uint8_t* data, size_t len) {
  writeBe32(out, (uint32_t)len);
  size_t tagPos = out.size();
  out.insert(out.end(), tag, tag + 4);
  if (len && data) out.insert(out.end(), data, data + len);
  uLong crc = crc32(0L, Z_NULL, 0);
  crc = crc32(crc, out.data() + tagPos, (uInt)(4 + len));
  writeBe32(out, (uint32_t)crc);
}

static bool saveRgb565Png(const char* path, const uint16_t* fb, int w, int h) {
  std::vector<uint8_t> raw((size_t)h * (1 + w * 3));
  for (int y = 0; y < h; y++) {
    uint8_t* row = raw.data() + (size_t)y * (1 + w * 3);
    row[0] = 0;
    for (int x = 0; x < w; x++) {
      uint16_t c = fb[y * w + x];
      row[1 + x * 3 + 0] = (uint8_t)(((c >> 11) & 0x1F) * 255 / 31);
      row[1 + x * 3 + 1] = (uint8_t)(((c >> 5) & 0x3F) * 255 / 63);
      row[1 + x * 3 + 2] = (uint8_t)((c & 0x1F) * 255 / 31);
    }
  }
  uLongf compLen = compressBound((uLong)raw.size());
  std::vector<uint8_t> comp(compLen);
  if (compress2(comp.data(), &compLen, raw.data(), (uLong)raw.size(), 6) != Z_OK) return false;

  std::vector<uint8_t> png = { 137, 80, 78, 71, 13, 10, 26, 10 };
  uint8_t ihdr[13] = {
    (uint8_t)(w >> 24), (uint8_t)(w >> 16), (uint8_t)(w >> 8), (uint8_t)w,
    (uint8_t)(h >> 24), (uint8_t)(h >> 16), (uint8_t)(h >> 8), (uint8_t)h,
    8, 2, 0, 0, 0
  };
  writeChunk(png, "IHDR", ihdr, sizeof(ihdr));
  writeChunk(png, "IDAT", comp.data(), (size_t)compLen);
  writeChunk(png, "IEND", nullptr, 0);

  FILE* f = std::fopen(path, "wb");
  if (!f) return false;
  std::fwrite(png.data(), 1, png.size(), f);
  std::fclose(f);
  return true;
}

static uint32_t fnv1a32(const uint8_t* data, size_t len) {
  uint32_t h = 2166136261u;
  for (size_t i = 0; i < len; i++) {
    h ^= data[i];
    h *= 16777619u;
  }
  return h;
}

static void populateSample(NovaState& st) {
  std::memset(&st, 0, sizeof(st));
  std::strcpy(st.net.deviceId, "D93468");
  std::strcpy(st.net.fwVer, NOVA_FW_VER);
  std::strcpy(st.net.ip, "192.168.31.118");
  st.net.rssi = -52;
  st.net.wifiConnected = true;
  st.net.mqttConnected = true;
  st.live.run = 1;
  st.live.wait = 0;
  st.live.sess = 3;
  std::strcpy(st.live.msg, "Bash: ./tools/pio.sh run -e waveshare");
  st.live.ctxPct = 42;
  st.tel.hour = 23; st.tel.minute = 41; st.tel.second = 5;
  st.tel.month = 11; st.tel.day = 22; st.tel.dow = 0;   // 2026-11-22 是周日
  st.tel.timeValid = true;
  st.tel.drawFps = 55.0f;
  st.tel.lastDrawMs = 1000;
  st.tel.drawCount = 12345;
  st.tel.effBright = 100;
  std::strcpy(st.live.activeModel, "GPT-6.2 Astra");

  st.quota.nCards = 3;
  std::strcpy(st.quota.cards[0].id, "ds");
  std::strcpy(st.quota.cards[0].name, "DeepSeek");
  std::strcpy(st.quota.cards[0].kind, "bal");
  st.quota.cards[0].val = 77.10;
  std::strcpy(st.quota.cards[0].cur, "CNY");
  st.quota.cards[0].ageSec = 12;

  std::strcpy(st.quota.cards[1].id, "oc");
  std::strcpy(st.quota.cards[1].name, "OpenCode Go");
  std::strcpy(st.quota.cards[1].kind, "win");
  st.quota.cards[1].ageSec = 45;
  st.quota.cards[1].nBars = 2;
  st.quota.cards[1].bars[0] = { 73, "w", 7200 };
  st.quota.cards[1].bars[1] = { 66, "m", 864000 };

  std::strcpy(st.quota.cards[2].id, "od");
  std::strcpy(st.quota.cards[2].name, "OpenDesign");
  std::strcpy(st.quota.cards[2].kind, "win");
  st.quota.cards[2].ageSec = 18;
  st.quota.cards[2].nBars = 2;
  st.quota.cards[2].bars[0] = { 0, "5h", 18000 };
  st.quota.cards[2].bars[1] = { 39, "w", 302400 };

  std::strcpy(st.rank.src, "ModelDial");
  std::strcpy(st.rank.lic, "CC BY 4.0");
  st.rank.nRows = 24;
  const char* models[8] = {
    "Claude Fable 5.2", "GPT-6.2 Astra", "Gemini 4 Pro", "DeepSeek V4",
    "Qwen 3.5 Max", "o4-mini High", "Sonnet 4.6", "GLM-5 Pro"
  };
  for (int i = 0; i < 24; i++) {
    st.rank.rows[i].r = (uint8_t)(i + 1);
    if (i < 8) std::strcpy(st.rank.rows[i].m, models[i]);
    else std::snprintf(st.rank.rows[i].m, sizeof(st.rank.rows[i].m), "Model-%02d", i + 1);
    std::strcpy(st.rank.rows[i].e, (i == 0) ? "max" : "xhigh");
    st.rank.rows[i].isNew = (i < 2);
    st.rank.rows[i].s = 72.9f - i * 1.1f;
    st.rank.rows[i].b = (uint8_t)(68 - i);
    st.rank.rows[i].f = (uint8_t)(85 - i * 2);
    st.rank.rows[i].k = (uint8_t)(100 - i * 2);
    st.rank.rows[i].a = (uint8_t)(58 - i);
    st.rank.rows[i].q = (uint8_t)(75 - i);
    std::snprintf(st.rank.rows[i].dur, sizeof(st.rank.rows[i].dur), "%dm", 120 + i * 15);
    std::snprintf(st.rank.rows[i].cost, sizeof(st.rank.rows[i].cost), "$%.1f", 45.0 - i * 1.2);
  }

  st.tel.fps = 60.0f;
  st.tel.cpuMhz = 240;
  st.tel.nowMs = 10000;
  st.net.lastMqttRxMs = 8000;
  st.quota.rxMs = 5000;  // +5s live increment in quota view
  st.tel.burnInStep = 0;
  st.tel.pushUs = 8600;
  st.tel.freeHeap = 182 * 1024;
  st.tel.freePsram = 7400 * 1024;
  st.tel.battMv = 4120;
  st.tel.battPct = 92;
  st.tel.usbPresent = true;
  st.tel.charging = true;
  st.tel.battStage = (uint8_t)BattStage::CC;
  st.tel.battTempC = 31;
  st.tel.chgMa = 300;
  st.tel.chargeLimited = false;
  st.tel.gaugePct = 91;
  st.tel.hour = 16;
  st.tel.minute = 55;
  st.tel.second = 10;

  static constexpr const char* kTokenDates[14] = {
    "11/09", "11/10", "11/11", "11/12", "11/13", "11/14", "11/15",
    "11/16", "11/17", "11/18", "11/19", "11/20", "11/21", "11/22"
  };
  static constexpr uint64_t kTokenVals[14] = {
    169000000ULL, 107000000ULL, 137000000ULL, 139000000ULL, 25700000ULL,
    106000000ULL, 286000000ULL, 178000000ULL, 132000000ULL, 59000000ULL,
    73000000ULL,  238000000ULL, 287000000ULL, 30310000ULL
  };
  st.tokens.nDays = 14;
  for (int i = 0; i < 14; i++) {
    std::strcpy(st.tokens.days[i].date, kTokenDates[i]);
    st.tokens.days[i].tokens = kTokenVals[i];
  }
  st.tokens.total = 4040000000ULL;
  st.tokens.avgOverride = 141000000ULL;
  st.tokens.spanDays = 20;
  st.tokens.cachePct = 96.6f;
}

static void mutateQuotaEmpty(NovaState& st, NovaSettings&) {
  st.quota.nCards = 0;
}

static void mutateQuotaWarn(NovaState& st, NovaSettings&) {
  st.quota.cards[0].val = 3.20;
  st.quota.cards[1].bars[0].pct = 92;
  st.quota.cards[1].bars[1].pct = 78;
}

// 空态用例必须喂宿主真实下发的原因码（fetchers.js 只发 no-session / no-key /
// reauth / fetch-err，kind 只会是 "na"）。以前这里是 "none" + 中文 "缺少 Cookie"，
// 走的是 whyText() 的未知兜底分支，真实路径一条都没覆盖到。
static void mutateQuotaUnconf(NovaState& st, NovaSettings&) {
  std::snprintf(st.quota.cards[2].kind, sizeof(st.quota.cards[2].kind), "na");
  std::snprintf(st.quota.cards[2].why, sizeof(st.quota.cards[2].why), "no-session");
}

static void mutateQuotaReauth(NovaState& st, NovaSettings&) {
  std::snprintf(st.quota.cards[2].kind, sizeof(st.quota.cards[2].kind), "na");
  std::snprintf(st.quota.cards[2].why, sizeof(st.quota.cards[2].why), "reauth");
}

static void mutateQuotaFetchErr(NovaState& st, NovaSettings&) {
  std::snprintf(st.quota.cards[2].kind, sizeof(st.quota.cards[2].kind), "na");
  std::snprintf(st.quota.cards[2].why, sizeof(st.quota.cards[2].why), "fetch-err");
}

static void mutateRankScrolled(NovaState& st, NovaSettings&) {
  const char* longModel = "Claude Fable 5.2 Ultra Long Context Preview";
  std::snprintf(st.rank.rows[0].m, sizeof(st.rank.rows[0].m), "%s", longModel);
  // Scroll down before draw so the simulator exercises clamped offset & scrollbar rendering.
  pageRankScrollPx(-600, 24);
}

static void cleanupRankScroll() {
  pageRankResetScroll();
}

static void mutateSettingsMuted(NovaState&, NovaSettings& cfg) {
  cfg.soundPct = 0;
  cfg.brightPct = 20;
  cfg.ttsEnabled = false;
  cfg.quietHours = false;
  cfg.choreoEnabled = false;
}

// 主屏码头扩展：会话名 + 工具名 + 异常详情浮层。
static void mutateDockDetail(NovaState& st, NovaSettings&) {
  std::snprintf(st.live.sessTitle, sizeof(st.live.sessTitle), "issue 核查与复盘");
  std::snprintf(st.live.lastTool, sizeof(st.live.lastTool), "bash");
}

static void mutateDockError(NovaState& st, NovaSettings& cfg) {
  mutateDockDetail(st, cfg);
  st.live.run = 0;
  st.live.turnError = true;
  std::snprintf(st.live.errMsg, sizeof(st.live.errMsg),
                "HTTP 429: rate limited (requestId=req_9f3a2c, status=429). "
                "Provider returned a long message that needs wrapping to show fully.");
  std::snprintf(st.live.msg, sizeof(st.live.msg), "本轮异常结束 · HTTP 429");
}

static void mutateDockErrorExpanded(NovaState& st, NovaSettings& cfg) {
  mutateDockError(st, cfg);
  st.ui.dockExpanded = true;
}

// AP 配网页（wifiApMode && !wifiConnected）：决定 #3 加二维码前后的基准图。
// burnStep 用来复现 issue #3 §5 说的烧屏 bug —— AP 卡片写死 24,80，不跟偏移。
static void mutateApPortal(NovaState& st, NovaSettings&) {
  st.net.wifiConnected = false;
  st.net.wifiApMode = true;
  st.net.mqttConnected = false;
  std::snprintf(st.net.apSsid, sizeof(st.net.apSsid), "Nova-3468");
  st.tel.burnInStep = 0;
}

static void mutateApPortalBurn(NovaState& st, NovaSettings& cfg) {
  mutateApPortal(st, cfg);
  st.tel.burnInStep = 7;  // burnOffsetX=+2, burnOffsetY=+1
}

// 电源状态用例：顶栏三态 + 详情页状态串 + 设置页电源 tab。
// 潮汐出图时把 cfg.uiTheme 同步成 1，否则设置页「界面风格」会显示深海原版，
// 与实际渲染的主题对不上（真机上 main 已保证两者一致）。
static void mutateTideSettings(NovaState&, NovaSettings& cfg) {
  cfg.uiTheme = 1;
  cfg.brightPct = 75;
}

static void mutateTideHomeClean(NovaState& st, NovaSettings&) {
  st.tel.nowMs = 20000;  // 避开前面局部测试残留的 13.5s 旧气泡
}

static void mutateTideHomeIdle(NovaState& st, NovaSettings&) {
  st.live.run = 0;
  st.live.wait = 0;
  st.live.activeModel[0] = '\0';
  st.live.msg[0] = '\0';
  st.tel.nowMs = 20000;
}

static void mutateTideHomeAlert(NovaState& st, NovaSettings& cfg) {
  mutateDockError(st, cfg);
  st.tel.nowMs = 20000;
}

// 潮汐 heart-beat 断线态：WiFi / MQTT 全断，页头切信号绯红。
static void mutateDetailOffline(NovaState& st, NovaSettings&) {
  st.net.wifiConnected = false;
  st.net.mqttConnected = false;
  st.net.lastMqttRxMs = 0;
}

// 主屏夜间摸鱼：run=0 + 凌晨时段 → 藏青 BG_NIGHT（白天同状态应是亮蓝 BG_COBALT）。
static void mutateTideHomeNightIdle(NovaState& st, NovaSettings&) {
  st.live.run = 0;
  st.live.wait = 0;
  st.live.activeModel[0] = '\0';
  st.live.msg[0] = '\0';
  st.tel.nowMs = 20000;
  st.tel.hour = 2; st.tel.minute = 10; st.tel.second = 0;
  st.tel.timeValid = true;
}

// 主屏夜间但仍有活跃会话：底色仍是亮蓝，只有熄屏/AOD 才转深。
static void mutateTideHomeNightWork(NovaState& st, NovaSettings&) {
  st.tel.hour = 2; st.tel.minute = 10; st.tel.second = 0;
  st.tel.timeValid = true;
  st.tel.nowMs = 20000;
}

static void mutateDetailCharging(NovaState& st, NovaSettings&) {
  st.tel.battPct = 64;
  st.tel.battMv = 4050;
  st.tel.usbPresent = true;
  st.tel.charging = true;
  st.tel.battStage = (uint8_t)BattStage::CC;
  st.tel.chgMa = 300;
  st.tel.battTempC = 33;
  st.tel.gaugePct = 61;
}

static void mutateDetailFull(NovaState& st, NovaSettings&) {
  st.tel.battPct = 100;
  st.tel.battMv = 4190;
  st.tel.usbPresent = true;
  st.tel.charging = false;
  st.tel.battStage = (uint8_t)BattStage::DONE;
  st.tel.chgMa = 0;
  st.tel.battTempC = 30;
  st.tel.gaugePct = 100;
}

static void mutateDetailLimited(NovaState& st, NovaSettings&) {
  st.tel.battPct = 90;
  st.tel.battMv = 4100;
  st.tel.usbPresent = true;
  st.tel.charging = false;
  st.tel.battStage = (uint8_t)BattStage::LIMITED;
  st.tel.chgMa = 0;
  st.tel.chargeLimited = true;
  st.tel.battTempC = 34;
  st.tel.gaugePct = 88;
}

static void mutateDetailLow(NovaState& st, NovaSettings&) {
  st.tel.battPct = 9;
  st.tel.battMv = 3550;
  st.tel.usbPresent = false;
  st.tel.charging = false;
  st.tel.battStage = (uint8_t)BattStage::DISCHARGE;
  st.tel.chgMa = 0;
  st.tel.battTempC = 29;
  st.tel.gaugePct = 7;
}

static void mutateHomeCharging(NovaState& st, NovaSettings&) {
  st.tel.battPct = 88;
  st.tel.battMv = 4180;
  st.tel.usbPresent = true;
  st.tel.charging = true;
  st.tel.battStage = (uint8_t)BattStage::CV;
  st.tel.chgMa = 300;
  st.tel.battTempC = 33;
  st.tel.gaugePct = 86;
}

static void mutateSettingsPower(NovaState& st, NovaSettings& cfg) {
  cfg.chargeLimitPct = 90;
  cfg.chargeSpeed = ChargeSpeed::AUTO;
  mutateDetailCharging(st, cfg);
}

static void mutateApprovalUrgent(NovaState& st, NovaSettings&) {  st.approval.ttlMs = 20000;
  st.tel.nowMs = 25000;
  st.approval.arrivedMs = st.tel.nowMs - 18000;
  std::snprintf(
      st.approval.reason, sizeof(st.approval.reason),
      "cd /Volumes/hamelin-ssd/workspace/nova-buddy && git status && "
      "./tools/pio.sh run -e waveshare-esp32s3-touch-amoled-1-8 -t upload && "
      "./tools/sim/run.sh /tmp/out");
}

static void mutateTokensSelected(NovaState& st, NovaSettings&) {
  // Tap the peak whale (index 12, "11/21") to exercise whale selection & exact token readout.
  pageTokensTap(315, 228, st, 6500);
}

static void cleanupTokensSelect() {
  pageTokensOnEnter(0);
}

static void mutateTokensEmpty(NovaState& st, NovaSettings&) {
  st.tokens.nDays = 0;
}

// 值班簿主题：把 cfg.uiTheme 设成 2，case 循环会在绘制前同步 activeTheme。
static void mutateClaudeTheme(NovaState& st, NovaSettings& cfg) {
  cfg.uiTheme = 2;
  cfg.petKind = 1;   // 设计稿页脚签的是 cc-clawd；比对时别让签名变成内容差异
  // 页面内部（页脚签名）走的是 settingsGet()，模拟器里是另一份全局设置，一起同步。
  settingsMut().uiTheme = 2;
  settingsMut().petKind = 1;
  // 参考图里的主角是 Clawd：主循环默认加载 assets/pets/nova，这里切一次就够。
  static bool s_clawdRoot = false;
  if (!s_clawdRoot && nvaPetHasAssets("assets/pets/clawd")) {
    s_clawdRoot = nvaSwitchRoot("assets/pets/clawd");
  }
  // 参考图都是「未插电 92%」，这里对齐同一状态，否则电池颜色/闪电标记会和稿子不一致，
  // 差异图里会多出一块假阳性。
  st.tel.usbPresent = false;
  st.tel.battPct = 92;
}

// 值班簿主屏三态：数据对齐 ref/home-standby / home-active / home-wait。
static void mutateClaudeHomeStandby(NovaState& st, NovaSettings& cfg) {
  mutateClaudeTheme(st, cfg);
  st.live.run = 0;
  st.live.wait = 0;
  st.live.sess = 2;
  st.live.ctxPct = 42;
  st.live.activeModel[0] = '\0';
  std::strcpy(st.live.sessTitle, "空闲中");
  st.live.lastTool[0] = '\0';
  std::strcpy(st.live.msg, "点空白处让克码跑过去");
}

static void mutateClaudeHomeActive(NovaState& st, NovaSettings& cfg) {
  mutateClaudeTheme(st, cfg);
  st.live.run = 1;
  st.live.wait = 0;
  st.live.sess = 3;
  st.live.ctxPct = 62;
  std::strcpy(st.live.activeModel, "GPT-6.2 ASTRA");   // 对齐 ref 的大写
  st.tel.battPct = 78;          // 对齐 ref：插电 78%
  st.tel.usbPresent = true;
  st.tel.charging = true;
  std::strcpy(st.live.sessTitle, "issue 核查与复盘");
  std::strcpy(st.live.lastTool, "bash");
  std::strcpy(st.live.msg, "./tools/pio.sh run -e waveshare");
}

// 审批常态：TTL 15s、已过 3s → 剩 12s，和 ref 上的「12s」对上。
static void mutateClaudeHomeWait(NovaState& st, NovaSettings& cfg) {
  mutateClaudeTheme(st, cfg);
  st.live.run = 1;
  st.live.wait = 1;
  st.live.sess = 3;
  st.live.ctxPct = 81;
  st.tel.battPct = 64;          // 对齐 ref：未插电 64%
  std::strcpy(st.live.sessTitle, "issue 核查与复盘");
  std::strcpy(st.approval.tool, "Bash");
  std::strcpy(st.approval.reason, "rm -rf recordings/*.wav");
  st.approval.ttlMs = 15000;
  st.approval.arrivedMs = 6500 - 3000;
}

// 急态：剩 3s，进度条与倒计时转红。
static void mutateClaudeHomeWaitUrgent(NovaState& st, NovaSettings& cfg) {
  mutateClaudeHomeWait(st, cfg);
  // 用例在 nowMs=12000 时出图：到达 0、TTL 15000 → 剩 3s（claudeTiming 有 nowMs>=apArrivedMs 保护，
  // 不能靠负数回绕造「已过 12s」）。
  st.approval.arrivedMs = 0;
  st.approval.ttlMs = 15000;
}

// 值班簿 Token 页比对用数据：直接取 design-preview/tokens.html 的 DATA.normal，
// 否则 ref_diff 里每一根柱子/每一个数字都不同，差异率没有诊断价值。
static void seedDesignTokens(NovaState& st) {
  static constexpr const char* kDates[14] = {
    "11-16", "11-17", "11-18", "11-19", "11-20", "11-21", "11-22",
    "11-23", "11-24", "11-25", "11-26", "11-27", "11-28", "11-29"
  };
  static constexpr uint64_t kVals[14] = {
    142000000ULL, 86000000ULL,  61000000ULL,  103000000ULL, 215000000ULL,
    661000000ULL, 328000000ULL, 94000000ULL,  72000000ULL,  186000000ULL,
    242000000ULL, 115000000ULL, 58000000ULL,  248000000ULL
  };
  st.tokens.nDays = 14;
  for (int i = 0; i < 14; i++) {
    std::strcpy(st.tokens.days[i].date, kDates[i]);
    st.tokens.days[i].tokens = kVals[i];
  }
  st.tokens.total = 2611000000ULL;
  st.tokens.avgOverride = 0;      // 日均按 days 自己算，和稿子同口径
  st.tokens.spanDays = 14;
  st.tokens.cachePct = 97.4f;
}

// 值班簿额度页比对用数据：直接取 pages.html 的 QUOTA.cards，
// 否则每张卡的金额/百分比都和参考图不同，差异率没有诊断价值。
// 时间取「现在」= 出图时刻 6500ms，ageSec 就是稿子上的「5 分钟前 / 2 分钟前 / 90 秒前」。
static void seedDesignQuota(NovaState& st) {
  st.quota.nCards = 3;
  st.quota.rxMs = st.tel.nowMs;
  st.quota.gen = 7;

  QuotaCard& bal = st.quota.cards[0];
  std::strcpy(bal.id, "ds");
  std::strcpy(bal.name, "DeepSeek");
  std::strcpy(bal.kind, "bal");
  bal.val = 128.40;
  std::strcpy(bal.cur, "CNY");
  bal.ageSec = 300;
  bal.nBars = 0;

  QuotaCard& oc = st.quota.cards[1];
  std::strcpy(oc.id, "oc");
  std::strcpy(oc.name, "OpenCode Go");
  std::strcpy(oc.kind, "win");
  oc.ageSec = 120;
  oc.nBars = 2;
  oc.bars[0].pct = 62;
  std::strcpy(oc.bars[0].tag, "5h");
  oc.bars[0].resetSec = 3 * 3600 + 12 * 60;      // 3h12m 后重置
  oc.bars[1].pct = 91;
  std::strcpy(oc.bars[1].tag, "w");
  oc.bars[1].resetSec = 3 * 86400 + 2 * 3600;    // 3d2h 后重置

  QuotaCard& od = st.quota.cards[2];
  std::strcpy(od.id, "od");
  std::strcpy(od.name, "OpenDesign");
  std::strcpy(od.kind, "win");
  od.ageSec = 90;
  od.nBars = 1;
  od.bars[0].pct = 100;
  std::strcpy(od.bars[0].tag, "w");
  od.bars[0].resetSec = 86400;                   // 已用尽 · 1 天后重置
}

// 线上常见形态：余额 + 两个双条卡（周/月、5h/周）。它比稿子的「双条 + 单条」高，
// 是页脚注脚压住「…后重置」的原始形态，专门留一张回归图钉住底部不再重叠。
static void seedLiveQuota(NovaState& st) {
  st.quota.nCards = 3;
  st.quota.rxMs = st.tel.nowMs;
  st.quota.gen = 0;   // 不触发扫光：这张图要的就是「平时」的样子


  QuotaCard& bal = st.quota.cards[0];
  std::strcpy(bal.id, "ds");
  std::strcpy(bal.name, "DeepSeek");
  std::strcpy(bal.kind, "bal");
  bal.val = 67.12;
  std::strcpy(bal.cur, "CNY");
  bal.ageSec = 0;
  bal.nBars = 0;

  QuotaCard& oc = st.quota.cards[1];
  std::strcpy(oc.id, "oc");
  std::strcpy(oc.name, "OpenCode Go");
  std::strcpy(oc.kind, "win");
  oc.ageSec = 0;
  oc.nBars = 2;
  oc.bars[0].pct = 5;
  std::strcpy(oc.bars[0].tag, "w");
  oc.bars[0].resetSec = 6 * 86400 + 9 * 3600;    // 6d9h 后重置
  oc.bars[1].pct = 92;
  std::strcpy(oc.bars[1].tag, "m");
  oc.bars[1].resetSec = 6 * 86400 + 10 * 3600;   // 6d10h 后重置

  QuotaCard& od = st.quota.cards[2];
  std::strcpy(od.id, "od");
  std::strcpy(od.name, "OpenDesign");
  std::strcpy(od.kind, "win");
  od.ageSec = 0;
  od.nBars = 2;
  od.bars[0].pct = 3;
  std::strcpy(od.bars[0].tag, "5h");
  od.bars[0].resetSec = 3 * 3600 + 36 * 60;      // 3h36m 后重置
  od.bars[1].pct = 44;
  std::strcpy(od.bars[1].tag, "w");
  od.bars[1].resetSec = 4 * 86400 + 9 * 3600;    // 4d9h 后重置
}

static void mutateClaudeQuotaLive(NovaState& st, NovaSettings& cfg) {
  mutateClaudeTheme(st, cfg);
  seedLiveQuota(st);
}

static void mutateClaudeQuota(NovaState& st, NovaSettings& cfg) {
  mutateClaudeTheme(st, cfg);
  seedDesignQuota(st);
}

static void mutateClaudeQuotaEmpty(NovaState& st, NovaSettings& cfg) {
  mutateClaudeTheme(st, cfg);
  st.quota.nCards = 0;
}

// 值班簿榜单页比对用数据：pages.html 的 RANK_BASE 前 8 行。
// e 只有 10 字节，'Anthropic'（9）刚好塞得下；a 是 0..100 的整型审美分（稿子是 89.5 这类小数）。
static void seedDesignRank(NovaState& st) {
  struct Row { const char* m; const char* e; float s; uint8_t a; const char* dur; const char* cost; bool isNew; };
  static const Row kRows[8] = {
    { "GPT-6.2 Astra",     "OpenAI",    92.4f, 90, "1h12m", "$18.40", false },
    { "Claude Sonnet 5",   "Anthropic", 90.8f, 94, "58m",   "$12.10", false },
    { "DeepSeek V4 Flash", "DeepSeek",  89.6f, 86, "41m",   "$1.90",  true  },
    { "Gemini 3 Pro",      "Google",    88.1f, 91, "1h04m", "$9.80",  false },
    { "Qwen 4 Max",        "Alibaba",   86.7f, 85, "47m",   "$4.20",  false },
    { "Kimi K3",           "Moonshot",  85.2f, 90, "39m",   "$2.60",  true  },
    { "GLM-5",             "Zhipu",     83.9f, 82, "44m",   "$2.10",  false },
    { "MiniMax M3",        "MiniMax",   82.5f, 85, "36m",   "$1.70",  false },
  };
  // 稿子页脚写 TOP 8/24：一屏 8 行、总榜 24 行。后 16 行给低于第 8 名的填充数据，
  // 两个维度都不会挤进前八，纯粹为了让页脚的 24 是真的。
  st.rank.nRows = 24;
  st.rank.rxMs = st.tel.nowMs;
  st.rank.gen = 3;
  for (int i = 8; i < 24; i++) {
    RankRow& r = st.rank.rows[i];
    std::memset(&r, 0, sizeof(r));
    r.r = (uint8_t)(i + 1);
    std::snprintf(r.m, sizeof(r.m), "Model-%02d", i + 1);
    std::strcpy(r.e, "xhigh");
    r.s = 82.5f - (float)(i - 7) * 0.7f;
    r.a = (uint8_t)(81 - (i - 8));
    r.b = (uint8_t)(80 - i);
    r.f = (uint8_t)(80 - i);
    r.k = (uint8_t)(88 - i);
    r.q = (uint8_t)(70 - i);
    std::snprintf(r.dur, sizeof(r.dur), "%dm", 30 + i);
    std::snprintf(r.cost, sizeof(r.cost), "$%.1f", 1.5f - (float)i * 0.05f);
  }
  for (int i = 0; i < 8; i++) {
    RankRow& r = st.rank.rows[i];
    std::memset(&r, 0, sizeof(r));
    r.r = (uint8_t)(i + 1);
    std::strcpy(r.m, kRows[i].m);
    std::strcpy(r.e, kRows[i].e);
    r.s = kRows[i].s;
    r.a = kRows[i].a;
    r.b = (uint8_t)(92 - i);
    r.f = (uint8_t)(88 - i);
    r.k = (uint8_t)(95 - i);
    r.q = (uint8_t)(80 - i);
    std::strcpy(r.dur, kRows[i].dur);
    std::strcpy(r.cost, kRows[i].cost);
    r.isNew = kRows[i].isNew;
  }
}

static void mutateClaudeRank(NovaState& st, NovaSettings& cfg) {
  mutateClaudeTheme(st, cfg);
  seedDesignRank(st);
}

// 值班簿心跳页比对用数据：pages.html 的 DETAIL（在线、58fps、3.2ms、240MHz、42.1K/5.8M、2h04m）。
// 事件时间倒推到 now - age，所以时钟标签会和稿子的 21:0x 不同——那是数据差，不是排版差。
static void seedDesignDetail(NovaState& st) {
  st.tel.fps = 58.0f;
  st.tel.pushUs = 3200;
  st.tel.cpuMhz = 240;
  st.tel.freeHeap = 43100;          // 42.1K
  st.tel.freePsram = 6082000;       // 5.8M
  st.tel.nowMs = 2u * 3600u * 1000u + 4u * 60u * 1000u;   // 开机 2h 04m
  st.net.lastMqttRxMs = st.tel.nowMs - 12000u;                // 12s 前心跳
  st.live.rxMs = st.tel.nowMs - 61000u;
  st.quota.rxMs = st.tel.nowMs - 178000u;
  st.rank.rxMs = st.tel.nowMs - 185000u;
  st.live.gen = 12;
  st.quota.gen = 3;
  st.rank.gen = 3;
  st.net.ip[0] = '\0';             // 稿子这一行打的是 192.0.2.42，别用内网 IP
  std::strcpy(st.net.ip, "192.0.2.42");
  st.net.rssi = -48;
  st.rec.savedCount = 6;
  st.chat.lastSayRxMs = st.tel.nowMs - 300000u;
}

static void mutateClaudeDetail(NovaState& st, NovaSettings& cfg) {
  mutateClaudeTheme(st, cfg);
  seedDesignDetail(st);
}

// 值班簿语音页比对用数据：pages.html 的 CHAT.sessions / CHAT.deliv。
// 三个会话（RUN / IDLE / WAIT）+ 一条已送达回执，步数按稿子的 3/2/2。
static void seedDesignChat(NovaState& st) {
  st.tel.hour = 21;
  st.tel.minute = 4;
  st.board.nSessions = 3;
  st.board.rxMs = st.tel.nowMs;
  st.board.gen = 5;

  struct Sess {
    const char* id; const char* name; BoardSessState state; uint32_t elapsed;
    uint8_t n; const char* t[2]; const char* tool[2]; const char* arg[2];
  };
  static const Sess kSess[3] = {
    { "b1", "issue 核查与复盘", BoardSessState::RUN, 134, 3,
      { "21:10", "21:09" }, { "Bash", "Read" },
      { "pio run -e waveshare", "src/ui/page_tokens.cpp" } },
    { "b2", "周报整理", BoardSessState::IDLE, 720, 2,
      { "20:52", "20:49" }, { "Write", "Read" },
      { "report.md", "weekly-notes.md" } },
    { "b3", "素材归档", BoardSessState::WAIT, 180, 2,
      { "21:02", "21:01" }, { "Bash", "Glob" },
      { "mv recordings/*", "recordings/*.wav" } },
  };
  for (int i = 0; i < 3; i++) {
    BoardSession& s = st.board.sessions[i];
    std::memset(&s, 0, sizeof(s));
    std::strcpy(s.id, kSess[i].id);
    std::strcpy(s.name, kSess[i].name);
    s.state = kSess[i].state;
    s.elapsedSec = kSess[i].elapsed;
    s.nSteps = kSess[i].n;
    // 静态样例只提供前 2 条步骤文本，上限必须夹紧到 2（kSess[0].n=3 仅用于展示步数角标，防越界读）。
    for (int k = 0; k < kSess[i].n && k < 2 && k < MAX_SESS_STEPS; k++) {
      std::strcpy(s.steps[k].time, kSess[i].t[k]);
      std::strcpy(s.steps[k].tool, kSess[i].tool[k]);
      std::strcpy(s.steps[k].arg, kSess[i].arg[k]);
    }
  }
  std::strcpy(st.board.targetId, "b1");

  ChatDelivery& d = st.chat.delivery;
  d.kind = ChatDelivKind::SENT;      // 稿子那行写的就是「已送达」
  d.id = 7;
  d.secs = 12;
  d.updatedMs = st.tel.nowMs;
  std::strcpy(d.targetId, "b1");
  std::strcpy(d.targetName, "issue 核查与复盘");
  std::strcpy(d.text, "那批录音删完了，6 个文件");
}

// 设置页（稿子没有这一页）：默认形态 + 界面风格行展开 + 烧屏偏移态。
static void mutateClaudeSettingsTheme(NovaState& st, NovaSettings& cfg) {
  // 展开哪一行交给 case 的 openId（23 = R_THEME）：case 循环会在 mutate 之后
  // 调 pageSettingsSetTab，那一步会把这里打开的行走一遍 resetTransientState。
  mutateClaudeTheme(st, cfg);
}

static void mutateClaudeSettingsBurn(NovaState& st, NovaSettings& cfg) {
  mutateClaudeTheme(st, cfg);
  st.tel.burnInStep = 7;          // ox=+2, oy=+1
}

static void mutateClaudeHomeLight(NovaState& st, NovaSettings& cfg) {
  mutateClaudeTheme(st, cfg);
  cfg.claudeLight = true;
  settingsMut().claudeLight = true;
}

static void mutateClaudeChat(NovaState& st, NovaSettings& cfg) {
  mutateClaudeTheme(st, cfg);
  seedDesignChat(st);
}

// 录音态：按钮原地变成 12 根声波砖柱（不铺全屏浮层）。
static void mutateClaudeChatRec(NovaState& st, NovaSettings& cfg) {
  mutateClaudeChat(st, cfg);
  st.rec.state = 1;
  st.rec.durMs = 3400;
  st.rec.level = 62;
}

// 录音态上滑取消：按钮转红 + 文案换成「松开取消录音」。
static void mutateClaudeChatRecCancel(NovaState& st, NovaSettings& cfg) {
  mutateClaudeChatRec(st, cfg);
  st.ui.holdCancel = true;
}

// 草稿态：ASR 出字后待确认 —— 回执位换成草稿卡，底部切「重录 / 发送」双键。
static void mutateClaudeChatDraft(NovaState& st, NovaSettings& cfg) {
  mutateClaudeChat(st, cfg);
  st.chat.draftActive = true;
  st.chat.draftId = 9;
  st.chat.draftStartMs = st.tel.nowMs - 4000;
  std::strcpy(st.chat.draftText, "把那批录音删掉，只留今天的");
}

static void mutateOceanDictateRec(NovaState& st, NovaSettings& cfg) {
  (void)cfg;
  st.rec.state = 1;
  st.rec.mode = 1;
  st.rec.durMs = 2300;
  st.rec.level = 68;
}

static void mutateTideDictateIdle(NovaState& st, NovaSettings& cfg) {
  cfg.uiTheme = (uint8_t)ui::UiTheme::TIDE;
  ui::setActiveTheme(ui::UiTheme::TIDE);
  (void)st;
}

static void mutateTideDictateRec(NovaState& st, NovaSettings& cfg) {
  mutateTideDictateIdle(st, cfg);
  st.rec.state = 1;
  st.rec.mode = 1;
  st.rec.durMs = 2300;
  st.rec.level = 68;
}

static void mutateTideDictateCancel(NovaState& st, NovaSettings& cfg) {
  mutateTideDictateRec(st, cfg);
  st.ui.holdCancel = true;
}

static void mutateClaudeDictateRec(NovaState& st, NovaSettings& cfg) {
  mutateClaudeTheme(st, cfg);
  st.rec.state = 1;
  st.rec.mode = 1;
  st.rec.durMs = 2300;
  st.rec.level = 68;
}

static void mutateClaudeDictateCancel(NovaState& st, NovaSettings& cfg) {
  mutateClaudeDictateRec(st, cfg);
  st.ui.holdCancel = true;
}

static void mutateClaudeDictateUpload(NovaState& st, NovaSettings& cfg) {
  mutateClaudeTheme(st, cfg);
  st.rec.state = 2;
  st.rec.mode = 1;
  st.rec.uploadPct = 68;
}

static void mutateClaudeDictateProc(NovaState& st, NovaSettings& cfg) {
  mutateClaudeTheme(st, cfg);
  st.rec.state = 3;
  st.rec.mode = 1;
}

static void mutateClaudeDictateLight(NovaState& st, NovaSettings& cfg) {
  mutateClaudeTheme(st, cfg);
  cfg.claudeLight = 1;
  ui::claude::setLight(true);
}

static void mutateClaudeDictateRecLight(NovaState& st, NovaSettings& cfg) {
  mutateClaudeDictateRec(st, cfg);
  cfg.claudeLight = 1;
  ui::claude::setLight(true);
}

static void mutateClaudeDictateOk(NovaState& st, NovaSettings& cfg) {
  mutateClaudeTheme(st, cfg);
  st.dictate.status = 1;
  st.dictate.lastId = 12;
  st.dictate.lastMs = 780;
  std::strcpy(st.dictate.text, "帮我打开终端并运行全量回归测试，看看有没有遗漏。");
}

static void mutateClaudeDictateErr(NovaState& st, NovaSettings& cfg) {
  mutateClaudeTheme(st, cfg);
  st.rec.state = 5;
  st.dictate.status = 2;
  std::strcpy(st.rec.err, "未授权辅助功能");
  std::strcpy(st.dictate.err, "未授权辅助功能");
}

// 断线态：顶栏转琥珀、时间轴变淡、Clawd 趴在日志底线上打盹。
static void mutateClaudeDetailOffline(NovaState& st, NovaSettings& cfg) {
  mutateClaudeDetail(st, cfg);
  st.net.mqttConnected = false;
  st.net.wifiConnected = true;
}

// 审美维度：按 a 重排（稿子点右上角的第二种形态）。
static void mutateClaudeRankAes(NovaState& st, NovaSettings& cfg) {
  mutateClaudeRank(st, cfg);
  pageRankTap(300, 64, st);
}

// 选中第二行：页脚切成「模型 · 时长」+ 价格。
static void mutateClaudeRankSel(NovaState& st, NovaSettings& cfg) {
  mutateClaudeRank(st, cfg);
  pageRankTap(180, 80 + 37 + 10, st);
}

// 扫光中段（点卡后 320ms，扫到第 11 格）：只用来验证增量表，不参与参考图比对。
static void mutateClaudeQuotaSweep(NovaState& st, NovaSettings& cfg) {
  mutateClaudeQuota(st, cfg);
  st.tel.nowMs = 6500;
  pageQuotaTap(184, 200, st);   // 扫光窗口从这一帧开始
  st.tel.nowMs = 6820;              // 320ms 后：扫到第 11 格附近
}

// 入场已结束（t=3000）：画的是常态砖堆 + 站在今日砖顶的 Clawd。
static void mutateClaudeTokensIdle(NovaState& st, NovaSettings& cfg) {
  mutateClaudeTheme(st, cfg);
  seedDesignTokens(st);
  pageTokensOnEnter(6500 - 3000);
}

// 入场中途（t=520）：几列还在长、Clawd 从右上落下，对应 ref/tokens-intro.png。
static void mutateClaudeTokensIntro(NovaState& st, NovaSettings& cfg) {
  mutateClaudeTheme(st, cfg);
  seedDesignTokens(st);
  pageTokensOnEnter(6500 - 520);   // 与 ref/tokens-intro.png 同一帧（试射 480..540 取差异最小）
}

// 选中 11-18（6100 万）：对照 ref/tokens-selected.png，跳跃已落地。
static void mutateClaudeTokensSelected(NovaState& st, NovaSettings& cfg) {
  mutateClaudeTheme(st, cfg);
  seedDesignTokens(st);
  pageTokensOnEnter(6500 - 3000);
  pageTokensTap(78, 300, st, 6500 - 1500);
}

static void cleanupClaudeTokensSelect() { pageTokensOnEnter(0); }

static void mutateClaudeTokensEmpty(NovaState& st, NovaSettings& cfg) {
  mutateClaudeTheme(st, cfg);
  st.tokens.nDays = 0;
}

static void mutateAodTime(NovaState& st, NovaSettings&) {
  st.tel.hour = 23; st.tel.minute = 41; st.tel.second = 0;
}

static void mutateAodIdle(NovaState& st, NovaSettings& cfg) {
  mutateAodTime(st, cfg);
  st.live.run = 0;
  st.live.wait = 0;
}

static void mutateAodNoTime(NovaState& st, NovaSettings& cfg) {
  mutateAodTime(st, cfg);
  st.tel.timeValid = false;
}

static void seedBoardSessions(NovaState& st) {
  st.rec.state = 0;
  st.rec.gainDb = 24;
  st.board.rxMs = st.tel.nowMs;
  st.board.nSessions = 3;

  std::memset(st.board.sessions, 0, sizeof(st.board.sessions));
  std::strcpy(st.board.sessions[0].id, "s1");
  std::strcpy(st.board.sessions[0].name, "电量估算四改");
  std::strcpy(st.board.sessions[0].cwd, "nova-buddy");
  st.board.sessions[0].state = BoardSessState::RUN;
  st.board.sessions[0].elapsedSec = 252;
  std::strcpy(st.board.sessions[0].act, "cargo test");
  std::strcpy(st.board.sessions[0].note, "2 个断言失败");
  st.board.sessions[0].nSteps = 3;
  std::strcpy(st.board.sessions[0].steps[0].time, "4:02");
  std::strcpy(st.board.sessions[0].steps[0].tool, "bash");
  std::strcpy(st.board.sessions[0].steps[0].arg, "cargo test --release");
  std::strcpy(st.board.sessions[0].steps[1].time, "3:40");
  std::strcpy(st.board.sessions[0].steps[1].tool, "edit");
  std::strcpy(st.board.sessions[0].steps[1].arg, "battery_model.h");
  std::strcpy(st.board.sessions[0].steps[2].time, "2:10");
  std::strcpy(st.board.sessions[0].steps[2].tool, "read");
  std::strcpy(st.board.sessions[0].steps[2].arg, "power_probe.mjs");

  std::strcpy(st.board.sessions[1].id, "s2");
  std::strcpy(st.board.sessions[1].name, "ASR 会话桥接");
  std::strcpy(st.board.sessions[1].cwd, "nova-buddy");
  st.board.sessions[1].state = BoardSessState::WAIT;
  std::strcpy(st.board.sessions[1].act, "bash · rm -rf ./recordings");
  std::strcpy(st.board.sessions[1].note, "会删 6 个录音");

  std::strcpy(st.board.sessions[2].id, "s3");
  std::strcpy(st.board.sessions[2].name, "DS-Bot 调研");
  std::strcpy(st.board.sessions[2].cwd, "ds-bot");
  st.board.sessions[2].state = BoardSessState::IDLE;
  std::strcpy(st.board.sessions[2].act, "已停下");
  std::strcpy(st.board.sessions[2].note, "8 分钟前停下");

  std::strcpy(st.chat.lastSayText, "单测还剩 2 个失败，都在 fixtures 的时区断言上。");
  st.chat.lastSayAgeSec = 240;
  st.chat.lastSayRxMs = st.tel.nowMs;
}

static void mutateChatThread(NovaState& st, NovaSettings&) {
  seedBoardSessions(st);
  st.board.gen = 1;
}

static void mutateChatSelected(NovaState& st, NovaSettings&) {
  seedBoardSessions(st);
  std::strcpy(st.board.targetId, "s1");
  std::strcpy(st.board.expandedId, "s1");
  st.board.gen = 2;
}

static void mutateChatRec(NovaState& st, NovaSettings& cfg) {
  mutateChatThread(st, cfg);
  st.rec.state = 1;
  st.rec.gainDb = 24;
  st.rec.level = 72;
  st.rec.durMs = 4200;
  st.ui.holdCancel = false;
  st.chat.gen = 2;
}

static void mutateChatRecCancel(NovaState& st, NovaSettings& cfg) {
  mutateChatRec(st, cfg);
  st.ui.holdCancel = true;
}

static void mutateChatDraft(NovaState& st, NovaSettings& cfg) {
  mutateChatThread(st, cfg);
  st.rec.state = 0;
  std::strcpy(st.board.targetId, "s3");
  st.chat.draftActive = true;
  st.chat.draftId = 13;
  st.chat.draftStartMs = st.tel.nowMs - 550u;
  std::snprintf(st.chat.draftText, sizeof(st.chat.draftText), "总结一下刚才查到的认证流程");
  st.chat.gen = 3;
}

static void mutateChatDraftRun(NovaState& st, NovaSettings& cfg) {
  mutateChatThread(st, cfg);
  st.rec.state = 0;
  std::strcpy(st.board.targetId, "s1");
  st.chat.draftActive = true;
  st.chat.draftId = 14;
  st.chat.draftStartMs = st.tel.nowMs - 550u;
  std::snprintf(st.chat.draftText, sizeof(st.chat.draftText), "接着弄电量那个，把测试跑完");
  st.chat.gen = 4;
}

static void mutateChatRun(NovaState& st, NovaSettings& cfg) {
  mutateChatThread(st, cfg);
  std::strcpy(st.board.targetId, "s1");
  st.chat.delivery.kind = ChatDelivKind::RUN;
  st.chat.delivery.id = 14;
  st.chat.delivery.secs = 4;
  st.chat.delivery.updatedMs = st.tel.nowMs;
  std::strcpy(st.chat.delivery.targetId, "s1");
  std::strcpy(st.chat.delivery.targetName, "电量估算四改");
}

static void mutateChatReply(NovaState& st, NovaSettings& cfg) {
  mutateChatThread(st, cfg);
  std::strcpy(st.board.targetId, "s1");
  st.chat.delivery.kind = ChatDelivKind::REPLY;
  st.chat.delivery.id = 14;
  st.chat.delivery.secs = 4;
  st.chat.delivery.updatedMs = st.tel.nowMs;
  std::strcpy(st.chat.delivery.targetId, "s1");
  std::strcpy(st.chat.delivery.targetName, "电量估算四改");
  std::strcpy(st.chat.delivery.text, "单测还剩 2 个失败，都在 fixtures 的时区断言上。");
}

static void mutateChatFail(NovaState& st, NovaSettings& cfg) {
  mutateChatThread(st, cfg);
  std::strcpy(st.board.targetId, "s1");
  st.chat.delivery.kind = ChatDelivKind::FAIL;
  st.chat.delivery.id = 15;
  st.chat.delivery.updatedMs = st.tel.nowMs;
  std::strcpy(st.chat.delivery.targetId, "s1");
  std::strcpy(st.chat.delivery.text, "目标会话已换段，需要重选");
}

static void mutateChatMute(NovaState& st, NovaSettings& cfg) {
  mutateChatThread(st, cfg);
  std::strcpy(st.board.targetId, "s1");
  st.chat.delivery.kind = ChatDelivKind::MUTE;
  st.chat.delivery.id = 16;
  st.chat.delivery.updatedMs = st.tel.nowMs;
  std::strcpy(st.chat.delivery.targetId, "s1");
}

static void mutateHomeCoding(NovaState& st, NovaSettings&) {
  st.live.run = 1;
  st.live.wait = 0;
  std::snprintf(st.live.lastTool, sizeof(st.live.lastTool), "edit");
  std::snprintf(st.live.sessTitle, sizeof(st.live.sessTitle), "表现力状态机");
  std::snprintf(st.live.msg, sizeof(st.live.msg), "edit: src/ui/page_home.cpp");
}

static void mutateHomeYawn(NovaState& st, NovaSettings&) {
  st.live.run = 0;
  st.live.wait = 0;
  st.live.activeModel[0] = '\0';
  st.live.msg[0] = '\0';
}

static void mutateHomeSleepZzz(NovaState& st, NovaSettings&) {
  st.live.run = 0;
  st.live.wait = 0;
  st.live.activeModel[0] = '\0';
  st.live.msg[0] = '\0';
}

static void forceLight(NovaSettings& cfg) {
  cfg.claudeLight = true;
  settingsMut().claudeLight = true;
}

static void mutateClaudeTokensLight(NovaState& st, NovaSettings& cfg) {
  mutateClaudeTokensIdle(st, cfg);
  forceLight(cfg);
}

static void mutateClaudeQuotaLight(NovaState& st, NovaSettings& cfg) {
  mutateClaudeQuota(st, cfg);
  forceLight(cfg);
}

static void mutateClaudeRankLight(NovaState& st, NovaSettings& cfg) {
  mutateClaudeRank(st, cfg);
  forceLight(cfg);
}

static void mutateClaudeDetailLight(NovaState& st, NovaSettings& cfg) {
  mutateClaudeDetail(st, cfg);
  forceLight(cfg);
}

static void mutateClaudeChatLight(NovaState& st, NovaSettings& cfg) {
  mutateClaudeChat(st, cfg);
  forceLight(cfg);
}

static void mutateClaudeChatRecLight(NovaState& st, NovaSettings& cfg) {
  mutateClaudeChatRec(st, cfg);
  forceLight(cfg);
}

static void mutateClaudeTokensSelectedLight(NovaState& st, NovaSettings& cfg) {
  mutateClaudeTokensSelected(st, cfg);
  forceLight(cfg);
}

static void mutateClaudeSettingsLight(NovaState& st, NovaSettings& cfg) {
  mutateClaudeTheme(st, cfg);
  forceLight(cfg);
}

static void mutateClaudeHomeWaitLight(NovaState& st, NovaSettings& cfg) {
  mutateClaudeHomeWait(st, cfg);
  forceLight(cfg);
}

int main(int argc, char** argv) {
  std::string outDir = "tools/sim/out";
  std::string onlyFilter;
  bool writePng = true;
  bool gotOutDir = false;
  for (int i = 1; i < argc; i++) {
    std::string arg = argv[i];
    if (arg == "--no-png") {
      writePng = false;
    } else if (arg == "--only" && i + 1 < argc) {
      onlyFilter = argv[++i];
    } else if (arg == "-h" || arg == "--help") {
      std::printf("Usage: nova_sim [outDir] [--no-png] [--only SUBSTR]\n");
      return 0;
    } else if (!gotOutDir && !arg.empty() && arg[0] != '-') {
      outDir = arg;
      gotOutDir = true;
    } else {
      std::fprintf(stderr, "Unknown argument: %s\n", arg.c_str());
      return 2;
    }
  }
  const bool filtered = !onlyFilter.empty();
  Arduino_Canvas canvas(UI_W, UI_H, nullptr);
  if (!canvas.begin(GFX_SKIP_OUTPUT_BEGIN)) return 1;
  canvas.setUTF8Print(true);
  nvaInit("assets/pets/nova");

  FILE* manifest = std::fopen((outDir + "/manifest.txt").c_str(), "w");
  if (!manifest) {
    std::printf("cannot write %s/manifest.txt\n", outDir.c_str());
    return 1;
  }

  UiNav nav;


  struct Case {
    const char* name;
    UiPage page;
    bool approval;
    uint8_t settingsTab;
    uint32_t drawNowMs;
    void (*mutate)(NovaState&, NovaSettings&);
    void (*afterDraw)();
    bool aod = false;
    uint8_t openId = 0;     // 设置页：展开哪一行（RowId，0 = 不展开）
    uint8_t confirmId = 0;  // 设置页：哪一行进二次确认
    int8_t anim = -1;       // 非 AOD 首页展示指定 NvaAnimKey
    uint8_t animTicks = 0;
  };
  Case cases[] = {
    { "home", UiPage::HOME, false, 0, 6500, nullptr, nullptr },
    { "quota", UiPage::QUOTA, false, 0, 6500, nullptr, nullptr },
    { "rank", UiPage::RANK, false, 0, 6500, nullptr, nullptr },
    { "detail", UiPage::DETAIL, false, 0, 6500, nullptr, nullptr },
    { "settings", UiPage::SETTINGS, false, 0, 6500, nullptr, nullptr },
    { "settings_aod", UiPage::SETTINGS, false, 1, 6500, nullptr, nullptr },
    { "settings_sound", UiPage::SETTINGS, false, 2, 6500, nullptr, nullptr },
    { "settings_open", UiPage::SETTINGS, false, 0, 6500, nullptr, nullptr, false, 1 },   // 1 = R_BRIGHT
    { "settings_opts", UiPage::SETTINGS, false, 0, 6500, nullptr, nullptr, false, 2 },   // 2 = R_SLEEP
    { "settings_confirm", UiPage::SETTINGS, false, 0, 6500, nullptr, nullptr, false, 0, 22 },  // 22 = R_RESET
    { "approval", UiPage::HOME, true, 0, 6500, nullptr, nullptr },
    { "home_dock", UiPage::HOME, false, 0, 6500, mutateDockDetail, nullptr },
    { "home_dock_err", UiPage::HOME, false, 0, 6500, mutateDockError, nullptr },
    { "home_dock_detail", UiPage::HOME, false, 0, 6500, mutateDockErrorExpanded, nullptr },
    { "home_ap", UiPage::HOME, false, 0, 6500, mutateApPortal, nullptr },
    { "home_ap_burn", UiPage::HOME, false, 0, 6500, mutateApPortalBurn, nullptr },
    { "quota_empty", UiPage::QUOTA, false, 0, 6500, mutateQuotaEmpty, nullptr },
    { "quota_warn", UiPage::QUOTA, false, 0, 6500, mutateQuotaWarn, nullptr },
    { "quota_unconf", UiPage::QUOTA, false, 0, 6500, mutateQuotaUnconf, nullptr },
    { "quota_reauth", UiPage::QUOTA, false, 0, 6500, mutateQuotaReauth, nullptr },
    { "quota_fetcherr", UiPage::QUOTA, false, 0, 6500, mutateQuotaFetchErr, nullptr },
    { "rank_scrolled", UiPage::RANK, false, 0, 6500, mutateRankScrolled, cleanupRankScroll },
    { "settings_muted", UiPage::SETTINGS, false, 0, 6500, mutateSettingsMuted, nullptr },
    { "home_charging", UiPage::HOME, false, 0, 6500, mutateHomeCharging, nullptr },
    { "detail_charging", UiPage::DETAIL, false, 0, 6500, mutateDetailCharging, nullptr },
    { "detail_full", UiPage::DETAIL, false, 0, 6500, mutateDetailFull, nullptr },
    { "detail_limited", UiPage::DETAIL, false, 0, 6500, mutateDetailLimited, nullptr },
    { "detail_low", UiPage::DETAIL, false, 0, 6500, mutateDetailLow, nullptr },
    { "settings_batt", UiPage::SETTINGS, false, 3, 6500, mutateSettingsPower, nullptr },
    { "approval_urgent", UiPage::HOME, true, 0, 25000, mutateApprovalUrgent, nullptr },
    { "tokens", UiPage::TOKENS, false, 0, 6500, nullptr, nullptr },
    { "tokens_selected", UiPage::TOKENS, false, 0, 6500, mutateTokensSelected, cleanupTokensSelect },
    { "tokens_empty", UiPage::TOKENS, false, 0, 6500, mutateTokensEmpty, nullptr },
    { "aod", UiPage::HOME, false, 0, 6500, mutateAodTime, nullptr, true },
    { "aod_idle", UiPage::HOME, false, 0, 6500, mutateAodIdle, nullptr, true },
    { "aod_nolock", UiPage::HOME, false, 0, 6500, mutateAodNoTime, nullptr, true },
    { "chat", UiPage::CHAT, false, 0, 6500, mutateChatThread, nullptr },
    { "chat_selected", UiPage::CHAT, false, 0, 6500, mutateChatSelected, nullptr },
    { "chat_rec", UiPage::CHAT, false, 0, 6500, mutateChatRec, nullptr },
    { "chat_rec_cancel", UiPage::CHAT, false, 0, 6500, mutateChatRecCancel, nullptr },
    { "chat_draft", UiPage::CHAT, false, 0, 6500, mutateChatDraft, nullptr },
    { "chat_draft_run", UiPage::CHAT, false, 0, 6500, mutateChatDraftRun, nullptr },
    { "chat_run", UiPage::CHAT, false, 0, 6500, mutateChatRun, nullptr },
    { "chat_reply", UiPage::CHAT, false, 0, 6500, mutateChatReply, nullptr },
    { "chat_fail", UiPage::CHAT, false, 0, 6500, mutateChatFail, nullptr },
    { "chat_mute", UiPage::CHAT, false, 0, 6500, mutateChatMute, nullptr },
    { "home_coding", UiPage::HOME, false, 0, 6500, mutateHomeCoding, nullptr, false, 0, 0, (int8_t)NvaAnimKey::CODING, 16 },
    { "home_yawn", UiPage::HOME, false, 0, 6500, mutateHomeYawn, nullptr, false, 0, 0, (int8_t)NvaAnimKey::YAWN, 22 },
    { "home_sleep_zzz", UiPage::HOME, false, 0, 6500, mutateHomeSleepZzz, nullptr, false, 0, 0, (int8_t)NvaAnimKey::SLEEP, 18 },
    // 值班簿（CLAUDE）底盘：P1 只验顶栏/眉标/页脚三件套与翻页零跳动。
    { "claude_home", UiPage::HOME, false, 0, 6500, mutateClaudeHomeActive, nullptr, false, 0, 0,
      (int8_t)NvaAnimKey::CODING, 6 },
    { "claude_home_standby", UiPage::HOME, false, 0, 6500, mutateClaudeHomeStandby, nullptr, false, 0,
      0, (int8_t)NvaAnimKey::IDLE, 4 },
    { "claude_approval", UiPage::HOME, true, 0, 6500, mutateClaudeHomeWait, nullptr },
    { "claude_approval_urgent", UiPage::HOME, true, 0, 12000, mutateClaudeHomeWaitUrgent, nullptr },
    { "claude_tokens", UiPage::TOKENS, false, 0, 6500, mutateClaudeTokensIdle, nullptr },
    { "claude_tokens_intro", UiPage::TOKENS, false, 0, 6500, mutateClaudeTokensIntro, nullptr },
    { "claude_tokens_selected", UiPage::TOKENS, false, 0, 6500, mutateClaudeTokensSelected,
      cleanupClaudeTokensSelect },
    { "claude_tokens_empty", UiPage::TOKENS, false, 0, 6500, mutateClaudeTokensEmpty, nullptr },
    { "claude_quota", UiPage::QUOTA, false, 0, 6500, mutateClaudeQuota, nullptr },
    { "claude_quota_empty", UiPage::QUOTA, false, 0, 6500, mutateClaudeQuotaEmpty, nullptr },
    { "claude_quota_sync", UiPage::QUOTA, false, 0, 6500, mutateClaudeQuotaSweep, nullptr },
    { "claude_quota_live", UiPage::QUOTA, false, 0, 6500, mutateClaudeQuotaLive, nullptr },
    { "claude_rank", UiPage::RANK, false, 0, 6500, mutateClaudeRank, nullptr },
    { "claude_rank_aes", UiPage::RANK, false, 0, 6500, mutateClaudeRankAes, nullptr },
    { "claude_rank_sel", UiPage::RANK, false, 0, 6500, mutateClaudeRankSel, nullptr },
    { "claude_detail", UiPage::DETAIL, false, 0, 6500, mutateClaudeDetail, nullptr },
    { "claude_detail_off", UiPage::DETAIL, false, 0, 6500, mutateClaudeDetailOffline, nullptr },
    { "claude_chat", UiPage::CHAT, false, 0, 6500, mutateClaudeChat, nullptr },
    { "claude_chat_rec", UiPage::CHAT, false, 0, 6500, mutateClaudeChatRec, nullptr },
    { "claude_chat_cancel", UiPage::CHAT, false, 0, 6500, mutateClaudeChatRecCancel, nullptr },
    { "claude_chat_draft", UiPage::CHAT, false, 0, 6500, mutateClaudeChatDraft, nullptr },
    { "dictate_idle", UiPage::DICTATE, false, 0, 6500, nullptr, nullptr },
    { "dictate_rec", UiPage::DICTATE, false, 0, 6500, mutateOceanDictateRec, nullptr },
    { "tide_dictate_idle", UiPage::DICTATE, false, 0, 6500, mutateTideDictateIdle, nullptr },
    { "tide_dictate_rec", UiPage::DICTATE, false, 0, 6500, mutateTideDictateRec, nullptr },
    { "tide_dictate_cancel", UiPage::DICTATE, false, 0, 6500, mutateTideDictateCancel, nullptr },
    { "claude_dictate_idle", UiPage::DICTATE, false, 0, 6500, mutateClaudeTheme, nullptr },
    { "claude_dictate_rec", UiPage::DICTATE, false, 0, 6500, mutateClaudeDictateRec, nullptr },
    { "claude_dictate_cancel", UiPage::DICTATE, false, 0, 6500, mutateClaudeDictateCancel, nullptr },
    { "claude_dictate_upload", UiPage::DICTATE, false, 0, 6500, mutateClaudeDictateUpload, nullptr },
    { "claude_dictate_proc", UiPage::DICTATE, false, 0, 6500, mutateClaudeDictateProc, nullptr },
    { "claude_dictate_ok", UiPage::DICTATE, false, 0, 6500, mutateClaudeDictateOk, nullptr },
    { "claude_dictate_err", UiPage::DICTATE, false, 0, 6500, mutateClaudeDictateErr, nullptr },
    { "claude_dictate_light", UiPage::DICTATE, false, 0, 6500, mutateClaudeDictateLight, nullptr },
    { "claude_dictate_rec_light", UiPage::DICTATE, false, 0, 6500, mutateClaudeDictateRecLight, nullptr },
    { "claude_settings", UiPage::SETTINGS, false, 0, 6500, mutateClaudeTheme, nullptr },
    { "claude_settings_theme", UiPage::SETTINGS, false, 0, 6500, mutateClaudeSettingsTheme, nullptr,
      false, 23 },
    { "claude_settings_burn", UiPage::SETTINGS, false, 0, 6500, mutateClaudeSettingsBurn, nullptr },
    { "claude_home_light", UiPage::HOME, false, 0, 6500, mutateClaudeHomeLight, nullptr },
    // 浅色（暖纸）覆盖：设置 / 用量 / 额度 / 榜单 / 心跳 / 语音每页一张，专抓
    // 「浅色下把块底刷黑、字也黑」这类对比度事故。
    { "claude_tokens_light", UiPage::TOKENS, false, 0, 6500, mutateClaudeTokensLight, nullptr },
    { "claude_quota_light", UiPage::QUOTA, false, 0, 6500, mutateClaudeQuotaLight, nullptr },
    { "claude_rank_light", UiPage::RANK, false, 0, 6500, mutateClaudeRankLight, nullptr },
    { "claude_detail_light", UiPage::DETAIL, false, 0, 6500, mutateClaudeDetailLight, nullptr },
    { "claude_chat_light", UiPage::CHAT, false, 0, 6500, mutateClaudeChatLight, nullptr },
    { "claude_chat_rec_light", UiPage::CHAT, false, 0, 6500, mutateClaudeChatRecLight, nullptr },
    { "claude_tokens_selected_light", UiPage::TOKENS, false, 0, 6500,
      mutateClaudeTokensSelectedLight, cleanupClaudeTokensSelect },
    { "claude_settings_light", UiPage::SETTINGS, false, 0, 6500, mutateClaudeSettingsLight, nullptr },
    { "claude_settings_light_theme", UiPage::SETTINGS, false, 0, 6500, mutateClaudeSettingsLight,
      nullptr, false, 23 },
    { "claude_settings_light_open", UiPage::SETTINGS, false, 0, 6500, mutateClaudeSettingsLight,
      nullptr, false, 1 },
    { "claude_settings_light_confirm", UiPage::SETTINGS, false, 0, 6500, mutateClaudeSettingsLight,
      nullptr, false, 0, 22 },
    { "claude_approval_light", UiPage::HOME, true, 0, 6500, mutateClaudeHomeWaitLight, nullptr },
  };

  for (const auto& cs : cases) {
    if (filtered && std::strstr(cs.name, onlyFilter.c_str()) == nullptr) continue;
    // Isolate each case on fresh sample state/settings so mutations never leak across cases.
    NovaState st;
    populateSample(st);    NovaSettings cfg;
    cfg.uiTheme = 0;   // 老主题 case 固定 OCEAN；默认主题从 v2.1 起是 2，别让它漂
    st.approval.active = cs.approval;
    std::strcpy(st.approval.id, "ap_7f3");
    std::strcpy(st.approval.tool, "Bash");
    std::strcpy(st.approval.reason, "rm -rf /tmp/nova-cache && ./tools/pio.sh run -t uploadfs");
    st.approval.ttlMs = 8000;
    st.approval.arrivedMs = 1000;
    if (cs.mutate) cs.mutate(st, cfg);
    ui::claude::setLight(cfg.claudeLight);
    ui::setActiveTheme((ui::UiTheme)cfg.uiTheme);
    pageSettingsSetTab(cs.settingsTab);
    if (cs.openId)    pageSettingsDebugOpen(cs.openId);
    if (cs.confirmId) pageSettingsDebugConfirm(cs.confirmId);
    nav.setPage(cs.page);
    if (cs.aod) {
      // 真机 AOD 统一以睡觉姿势缓慢循环呼吸；模拟器同样先播三帧睡觉姿势。
      nvaSetState(NvaAnimKey::SLEEP, false);
      for (int i = 0; i < 3; i++) nvaTick(cs.drawNowMs + (uint32_t)i * 120u);
      pageHomeDrawAod(canvas, st, cs.drawNowMs);
    } else {
      if (cs.anim >= 0) {
        nvaSetState((NvaAnimKey)cs.anim, false, true);
        for (uint8_t i = 0; i < cs.animTicks; i++) {
          nvaTick(cs.drawNowMs + (uint32_t)i * 120u);
        }
      }
      nav.draw(canvas, st, cfg, 24, cs.drawNowMs);
    }
    if (cs.afterDraw) cs.afterDraw();
    std::string path = outDir + "/page_" + cs.name + ".png";
    if (writePng) {
      if (!saveRgb565Png(path.c_str(), canvas.getFramebuffer(), UI_W, UI_H)) return 1;
      std::printf("wrote %s\n", path.c_str());
    }
    const uint32_t h = fnv1a32(reinterpret_cast<const uint8_t*>(canvas.getFramebuffer()),
                               (size_t)UI_W * UI_H * sizeof(uint16_t));
    std::fprintf(manifest, "page_%s %08x\n", cs.name, h);
  }

  if (filtered) {
    std::fclose(manifest);
    return 0;
  }

  // 值班簿的 case 把 nva 资源根切到了 Clawd；后面的局部重绘/AOD 契约用例按 Nova 写，
  // 这里还原，避免「换了角色导致包围盒变化」的假阳性。
  if (nvaPetHasAssets("assets/pets/nova")) nvaSwitchRoot("assets/pets/nova");

  // page_tokens_local：局部重绘契约 —— pageTokensDrawStage() 不许碰
  // pageTokensStageRect() 之外的像素。做法：整屏填哨兵，再局部重绘；
  // rect 外必须还是哨兵，rect 内必须真的被写过。哈希行固定为 "page_tokens_local ok"。
  {
    NovaState st;
    populateSample(st);
    NovaSettings cfg;
    cfg.uiTheme = 0;
    ui::setActiveTheme(ui::UiTheme::OCEAN);
    nav.setPage(UiPage::TOKENS);
    pageTokensOnEnter(6500);

    constexpr uint16_t kSentinel = 0xA55A;
    uint16_t* fb = canvas.getFramebuffer();
    for (size_t i = 0; i < (size_t)UI_W * UI_H; i++) fb[i] = kSentinel;

    pageTokensDrawStage(canvas, st, cfg, 7000);

    const ui::Rect r = pageTokensStageRect();
    size_t outside = 0, inside = 0;
    int firstX = -1, firstY = -1;
    for (int y = 0; y < UI_H; y++) {
      for (int x = 0; x < UI_W; x++) {
        const bool in = (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h);
        const size_t idx = (size_t)y * UI_W + x;
        if (in) {
          if (fb[idx] != kSentinel) inside++;
        } else if (fb[idx] != kSentinel) {
          if (outside == 0) { firstX = x; firstY = y; }
          outside++;
        }
      }
    }
    if (outside != 0) {
      std::printf("page_tokens_local: %zu pixels written outside stage rect "
                  "(first at %d,%d; rect=%d,%d %dx%d)\n",
                  outside, firstX, firstY, r.x, r.y, r.w, r.h);
      std::fclose(manifest);
      return 1;
    }
    if (inside == 0) {
      std::printf("page_tokens_local: stage drew nothing (rect=%d,%d %dx%d)\n",
                  r.x, r.y, r.w, r.h);
      std::fclose(manifest);
      return 1;
    }
    std::fprintf(manifest, "page_tokens_local ok\n");
  }

  // claude_tokens_damage：值班簿舞台增量契约 —— 先整帧出图，再把时间推进、只重画舞台；
  // 前后两帧的差异必须全部落在 pageTokensStageDamage() 报过的矩形里。
  // 漏报一块 = 真机上那块永远停在旧画面（HANDOFF「浮层被局部重绘覆盖」同类坑）。
  {
    NovaState st;
    populateSample(st);
    NovaSettings cfg;
    cfg.uiTheme = 2;
    ui::setActiveTheme(ui::UiTheme::CLAUDE);
    seedDesignTokens(st);
    nav.setPage(UiPage::TOKENS);
    pageTokensOnEnter(6500);

    uint16_t* fb = canvas.getFramebuffer();
    pageTokensDraw(canvas, st, 6500);
    std::vector<uint16_t> before(fb, fb + (size_t)UI_W * UI_H);

    const uint32_t kSteps[] = { 6560, 6900, 7060, 7400, 7760, 7900, 8200, 8800, 9600, 10200, 10800 };
    bool ok = true;
    for (uint32_t atMs : kSteps) {
      pageTokensDrawStage(canvas, st, cfg, atMs);
      ui::Rect dmg[8];
      const int nd = pageTokensStageDamage(st, dmg, 8);
      size_t outside = 0;
      int firstX = -1, firstY = -1;
      for (int y = 0; y < UI_H && ok; y++) {
        for (int x = 0; x < UI_W; x++) {
          const size_t idx = (size_t)y * UI_W + x;
          if (fb[idx] == before[idx]) continue;
          bool in = false;
          for (int k = 0; k < nd; k++) {
            if (x >= dmg[k].x && x < dmg[k].x + dmg[k].w &&
                y >= dmg[k].y && y < dmg[k].y + dmg[k].h) {
              in = true;
              break;
            }
          }
          if (!in) {
            if (outside == 0) { firstX = x; firstY = y; }
            outside++;
          }
        }
      }
      if (outside != 0) {
        std::printf("claude_tokens_damage: %zu pixels changed outside damage rects at %ums "
                    "(first %d,%d; rects=%d)\n", outside, (unsigned)atMs, firstX, firstY, nd);
        ok = false;
        break;
      }
      before.assign(fb, fb + (size_t)UI_W * UI_H);
    }
    if (!ok) {
      std::fclose(manifest);
      return 1;
    }
    std::fprintf(manifest, "claude_tokens_damage ok\n");
  }

  // claude_tokens_anim：默认档（非 LONG_BATT）入场后持续循环音频波 + 眨眼/跳跃动画；
  // LONG_BATT 省电档则保持入场 970ms 后自停、到点才为眨眼再启一次。
  {
    NovaState st;
    populateSample(st);
    NovaSettings cfg;
    cfg.uiTheme = 2;
    cfg.powerProfile = PowerProfile::ADAPTIVE;
    ui::setActiveTheme(ui::UiTheme::CLAUDE);
    seedDesignTokens(st);
    nav.setPage(UiPage::TOKENS);
    pageTokensOnEnter(6500);
    pageTokensDraw(canvas, st, 6500);
    bool adaptiveAlwaysAnim = true;
    for (uint32_t at = 6530; at <= 9000; at += 33) {
      pageTokensDrawStage(canvas, st, cfg, at);
      if (!pageTokensIsAnimating(st, cfg, at)) adaptiveAlwaysAnim = false;
    }

    cfg.powerProfile = PowerProfile::LONG_BATT;
    pageTokensOnEnter(6500);
    pageTokensDraw(canvas, st, 6500);
    bool introAlwaysAnim = true;
    bool quietMidIdle = true;
    bool blinkSeen = false;
    bool quietAfterBlink = true;
    for (uint32_t at = 6530; at <= 9000; at += 33) {
      pageTokensDrawStage(canvas, st, cfg, at);
      const bool anim = pageTokensIsAnimating(st, cfg, at);
      const uint32_t t = at - 6500;
      if (t < 900 && !anim) introAlwaysAnim = false;
      if (t >= 1200 && t < 1500 && anim) quietMidIdle = false;
      if (t >= 1550 && t < 1850 && anim) blinkSeen = true;
      if (t >= 2200 && t < 2400 && anim) quietAfterBlink = false;
    }
    if (!adaptiveAlwaysAnim || !introAlwaysAnim || !quietMidIdle || !blinkSeen || !quietAfterBlink) {
      std::printf("claude_tokens_anim: adaptive=%d intro=%d quietMid=%d blink=%d quietAfter=%d\n",
                  (int)adaptiveAlwaysAnim, (int)introAlwaysAnim, (int)quietMidIdle,
                  (int)blinkSeen, (int)quietAfterBlink);
      std::fclose(manifest);
      return 1;
    }
    std::fprintf(manifest, "claude_tokens_anim ok\n");
  }

  // claude_tokens_damage_tap：点选后的增量路径 —— 按设备顺序（HUD → 舞台）重画的结果
  // 必须和「重新整帧画一遍」逐像素一致；相邻两帧的差异也必须落在推屏矩形里。
  {
    NovaState st;
    populateSample(st);
    NovaSettings cfg;
    cfg.uiTheme = 2;
    ui::setActiveTheme(ui::UiTheme::CLAUDE);
    seedDesignTokens(st);
    nav.setPage(UiPage::TOKENS);
    pageTokensOnEnter(6500);
    pageTokensDraw(canvas, st, 6500);

    uint16_t* fb = canvas.getFramebuffer();
    for (uint32_t at = 6530; at <= 7900; at += 33) pageTokensDrawStage(canvas, st, cfg, at);

    const size_t fbPx = (size_t)UI_W * UI_H;
    std::vector<uint16_t> prev(fb, fb + fbPx);
    std::vector<uint16_t> partial(fbPx);
    const ui::ThemeSpec& ts = ui::activeThemeSpec();
    bool ok = true;
    pageTokensTap(140, 300, st, 7900);   // 点峰值列（11-21）——顺便验峰值标消失的那块

    for (uint32_t at = 7930; at <= 8600 && ok; at += 33) {
      pageTokensDrawHud(canvas, st);          // 设备顺序：先 HUD
      pageTokensDrawStage(canvas, st, cfg, at);
      ui::Rect dmg[8];
      const int nd = pageTokensStageDamage(st, dmg, 8);
      partial.assign(fb, fb + fbPx);

      // 1) 增量路径 == 整帧重画
      pageTokensDraw(canvas, st, at);
      for (size_t i = 0; i < fbPx; i++) {
        if (partial[i] == fb[i]) continue;
        std::printf("claude_tokens_damage_tap: partial != full at %ums pixel (%zu,%zu) "
                    "%04x vs %04x\n", (unsigned)at, i % UI_W, i / UI_W, partial[i], fb[i]);
        ok = false;
        break;
      }
      if (!ok) break;

      // 2) 帧间差异 ⊆ 舞台增量 ∪ HUD 两条带
      for (size_t i = 0; i < fbPx && ok; i++) {
        if (partial[i] == prev[i]) continue;
        const int16_t x = (int16_t)(i % UI_W);
        const int16_t y = (int16_t)(i / UI_W);
        bool in = ts.tokensHudTopRect.contains(x, y) || ts.tokensHudBotRect.contains(x, y);
        for (int k = 0; k < nd && !in; k++) {
          if (x >= dmg[k].x && x < dmg[k].x + dmg[k].w &&
              y >= dmg[k].y && y < dmg[k].y + dmg[k].h) {
            in = true;
          }
        }
        if (!in) {
          std::printf("claude_tokens_damage_tap: %ums pixel (%d,%d) changed outside "
                      "damage/hud\n", (unsigned)at, x, y);
          ok = false;
        }
      }
      prev.swap(partial);
    }
    if (!ok) {
      std::fclose(manifest);
      return 1;
    }
    std::fprintf(manifest, "claude_tokens_damage_tap ok\n");
    pageTokensOnEnter(0);
  }

  // page_home_stage_local：主屏舞台局部重绘契约 —— Zzz / 火花 / 气泡 / 防烧屏偏移
  // 必须严格落在返回的脏矩形内，且脏矩形不许越过舞台边界 [0..UI_W, 62..304]。
  {
    NovaState st;
    populateSample(st);
    st.live.run = 0;
    st.live.wait = 0;
    st.live.activeModel[0] = '\0';
    st.live.msg[0] = '\0';
    NovaSettings cfg;
    cfg.uiTheme = 0;                      // 这个用例按 OCEAN 写，别继承上一个 case 的主题
    ui::setActiveTheme(ui::UiTheme::OCEAN);
    nav.setPage(UiPage::HOME);
    nvaSetState(NvaAnimKey::SLEEP, false, true);
    for (int i = 0; i < 6; i++) nvaTick(6500u + (uint32_t)i * 120u);
    nav.draw(canvas, st, cfg, 24, 6500);

    // 触发火花与气泡后再切回 SLEEP，同时在最不利防烧屏偏移下验证两帧局部重绘。
    pageHomeTap(184, 220, st);
    nvaSetState(NvaAnimKey::SLEEP, false, true);
    for (int i = 0; i < 4; i++) nvaTick(7300u + (uint32_t)i * 120u);

    constexpr uint16_t kSentinel = 0xA55A;
    uint16_t* fb = canvas.getFramebuffer();
    const uint8_t burnSteps[2] = { 0, 7 };
    for (int step = 0; step < 2; step++) {
      st.tel.burnInStep = burnSteps[step];
      st.tel.nowMs = 10100u + (uint32_t)step * 100u;
      for (size_t i = 0; i < (size_t)UI_W * UI_H; i++) fb[i] = kSentinel;

      int16_t dx = 0, dy = 0, dw = 0, dh = 0;
      pageHomeDrawStage(canvas, st, cfg, (uint32_t)(25 + step), &dx, &dy, &dw, &dh);
      if (dw <= 0 || dh <= 0 || dx < 0 || dy < 62 || dx + dw > UI_W || dy + dh > 304) {
        std::printf("page_home_stage_local: dirty rect out of stage bounds (%d,%d %dx%d)\n",
                    dx, dy, dw, dh);
        std::fclose(manifest);
        return 1;
      }
      size_t outside = 0, inside = 0;
      int firstX = -1, firstY = -1;
      for (int y = 0; y < UI_H; y++) {
        for (int x = 0; x < UI_W; x++) {
          const bool in = (x >= dx && x < dx + dw && y >= dy && y < dy + dh);
          const size_t idx = (size_t)y * UI_W + x;
          if (in) {
            if (fb[idx] != kSentinel) inside++;
          } else if (fb[idx] != kSentinel) {
            if (outside == 0) { firstX = x; firstY = y; }
            outside++;
          }
        }
      }
      if (outside != 0) {
        std::printf("page_home_stage_local: %zu pixels written outside rect at step %d "
                    "(first at %d,%d; rect=%d,%d %dx%d)\n",
                    outside, step, firstX, firstY, dx, dy, dw, dh);
        std::fclose(manifest);
        return 1;
      }
      if (inside == 0) {
        std::printf("page_home_stage_local: stage drew nothing at step %d\n", step);
        std::fclose(manifest);
        return 1;
      }
    }
    std::fprintf(manifest, "page_home_stage_local ok\n");
  }

  // ── 潮汐（TIDE）主题出图：15 张独立 PNG，只写文件、不写 manifest ─────────
  // 基线（51 项）必须零变更，所以这里刻意不 fprintf 任何哈希行；
  // check.sh 只比对 manifest，这些图仅供人工 / Carbon 逐张终审。
  {
    struct TideCase {
      const char* name;
      UiPage page;
      bool approval;
      uint8_t settingsTab;
      uint32_t drawNowMs;
      void (*mutate)(NovaState&, NovaSettings&);
      void (*afterDraw)();
      bool aod;
      uint8_t openId;
      uint8_t confirmId;
      int8_t anim;
      uint8_t animTicks;
    };
    TideCase tides[] = {
      { "home_work",      UiPage::HOME,     false, 0, 20000, mutateTideHomeClean, nullptr, false, 0, 0, (int8_t)NvaAnimKey::CODING, 3 },
      { "home_idle",      UiPage::HOME,     false, 0, 20000, mutateTideHomeIdle,  nullptr, false, 0, 0, (int8_t)NvaAnimKey::IDLE,   2 },
      { "home_night_idle",UiPage::HOME,     false, 0, 20000, mutateTideHomeNightIdle, nullptr, false, 0, 0, (int8_t)NvaAnimKey::SLEEP, 2 },
      { "home_night_work",UiPage::HOME,     false, 0, 20000, mutateTideHomeNightWork, nullptr, false, 0, 0, (int8_t)NvaAnimKey::CODING, 3 },
      { "home_alert",     UiPage::HOME,     false, 0, 20000, mutateTideHomeAlert, nullptr, false, 0, 0, (int8_t)NvaAnimKey::ERROR,  3 },
      { "tokens",         UiPage::TOKENS,   false, 0, 6500, nullptr,              nullptr, false, 0, 0, -1 },
      { "quota",          UiPage::QUOTA,    false, 0, 6500, nullptr,              nullptr, false, 0, 0, -1 },
      { "approval",       UiPage::HOME,     true,  0, 6500, nullptr,              nullptr, false, 0, 0, -1 },
      { "chat_list",      UiPage::CHAT,     false, 0, 6500, mutateChatThread,     nullptr, false, 0, 0, -1 },
      { "chat_expand",    UiPage::CHAT,     false, 0, 6500, mutateChatSelected,   nullptr, false, 0, 0, -1 },
      { "chat_rec",       UiPage::CHAT,     false, 0, 6500, mutateChatRec,        nullptr, false, 0, 0, -1 },
      { "chat_draft",     UiPage::CHAT,     false, 0, 6500, mutateChatDraft,      nullptr, false, 0, 0, -1 },
      // 展开「亮度」行：一张图里同时给出「界面风格」行与 38px 液位滑块。
      { "settings",       UiPage::SETTINGS, false, 0, 6500, mutateTideSettings,   nullptr, false, 1, 0, -1 },
      { "rank",           UiPage::RANK,     false, 0, 6500, nullptr,              nullptr, false, 0, 0, -1 },
      { "detail_online",  UiPage::DETAIL,   false, 0, 6500, nullptr,              nullptr, false, 0, 0, -1 },
      { "detail_offline", UiPage::DETAIL,   false, 0, 6500, mutateDetailOffline,  nullptr, false, 0, 0, -1 },
      { "aod",            UiPage::HOME,     false, 0, 6500, mutateAodTime,        nullptr, true,  0, 0, -1 },
    };

    const ui::UiTheme savedTheme = ui::activeTheme();
    ui::setActiveTheme(ui::UiTheme::TIDE);

    for (const auto& tc : tides) {
      NovaState st;
      populateSample(st);
      NovaSettings cfg;
      cfg.uiTheme = 0;
      st.approval.active = tc.approval;
      std::strcpy(st.approval.id, "ap_7f3");
      std::strcpy(st.approval.tool, "Bash");
      std::strcpy(st.approval.reason, "rm -rf /tmp/nova-cache && ./tools/pio.sh run -t uploadfs");
      st.approval.ttlMs = 8000;
      st.approval.arrivedMs = 1000;
      if (tc.mutate) tc.mutate(st, cfg);
      cfg.uiTheme = 1;
      pageSettingsSetTab(tc.settingsTab);
      if (tc.openId)    pageSettingsDebugOpen(tc.openId);
      if (tc.confirmId) pageSettingsDebugConfirm(tc.confirmId);
      // 前面 page_tokens_local 把 s_enterMs 设成 6500，鲸鱼群会以为刚入场而全员 alpha=0。
      // 这里回到 0，让 6500ms 时游动动画已经结束、全部落位（与基线 tokens 用例同帧）。
      if (tc.page == UiPage::TOKENS) pageTokensOnEnter(0);
      nav.setPage(tc.page);
      if (tc.aod) {
        // AOD 走原版 pageHomeDrawAod()：潮汐开关不该污染熄屏表盘（纯黑省电防烧屏）。
        const NvaAnimKey pose = (st.live.run > 0) ? NvaAnimKey::WORKING
                              : (st.live.wait > 0 ? NvaAnimKey::WAITING : NvaAnimKey::SLEEP);
        nvaSetState(pose, false);
        for (int i = 0; i < 3; i++) nvaTick(tc.drawNowMs + (uint32_t)i * 120u);
        pageHomeDrawAod(canvas, st, tc.drawNowMs);
      } else {
        if (tc.anim >= 0) {
          nvaSetState((NvaAnimKey)tc.anim, false, true);
          for (uint8_t i = 0; i < tc.animTicks; i++) nvaTick(tc.drawNowMs + (uint32_t)i * 120u);
        }
        nav.draw(canvas, st, cfg, 24, tc.drawNowMs);
      }
      if (tc.afterDraw) tc.afterDraw();
      if (writePng) {
        std::string path = outDir + "/tide_" + tc.name + ".png";
        if (!saveRgb565Png(path.c_str(), canvas.getFramebuffer(), UI_W, UI_H)) return 1;
        std::printf("wrote %s\n", path.c_str());
      }
    }

    ui::setActiveTheme(savedTheme);
    nav.setPage(UiPage::HOME);
    pageSettingsOnEnter();
    pageRankResetScroll();
    pageTokensOnEnter(0);
  }

  // tide_home_stage_local：潮汐主屏舞台局部重绘契约 —— 哨兵法验证脏矩形之外
  // 一个像素都不许写，且脏矩形不许越过舞台边界 [0..UI_W, 38..332]。
  // 巨字时间背景一旦与脏矩形相交就必须整块重画，否则会留下被清成底色的黑洞。
  {
    ui::setActiveTheme(ui::UiTheme::TIDE);
    NovaState st;
    populateSample(st);
    st.live.run = 0; st.live.wait = 0;
    st.live.activeModel[0] = '\0'; st.live.msg[0] = '\0';
    NovaSettings cfg;
    cfg.uiTheme = 0;
    nav.setPage(UiPage::HOME);
    nvaSetState(NvaAnimKey::SLEEP, false, true);
    for (int i = 0; i < 6; i++) nvaTick(6500u + (uint32_t)i * 120u);
    nav.draw(canvas, st, cfg, 24, 6500);
    pageHomeTap(184, 220, st);
    nvaSetState(NvaAnimKey::SLEEP, false, true);
    for (int i = 0; i < 4; i++) nvaTick(7300u + (uint32_t)i * 120u);

    constexpr uint16_t kSentinel = 0xA55A;
    uint16_t* fb = canvas.getFramebuffer();
    const uint8_t burnSteps[4] = { 0, 7, 13, 21 };
    for (int step = 0; step < 4; step++) {
      st.tel.burnInStep = burnSteps[step];
      st.tel.nowMs = 10100u + (uint32_t)step * 100u;
      for (size_t i = 0; i < (size_t)UI_W * UI_H; i++) fb[i] = kSentinel;
      int16_t dx = 0, dy = 0, dw = 0, dh = 0;
      pageHomeDrawStage(canvas, st, cfg, (uint32_t)(25 + step), &dx, &dy, &dw, &dh);
      size_t outside = 0, inside = 0;
      int fx = -1, fy = -1;
      for (int y = 0; y < UI_H; y++) {
        for (int x = 0; x < UI_W; x++) {
          const bool in = (x >= dx && x < dx + dw && y >= dy && y < dy + dh);
          const size_t idx = (size_t)y * UI_W + x;
          if (in) { if (fb[idx] != kSentinel) inside++; }
          else if (fb[idx] != kSentinel) { if (outside == 0) { fx = x; fy = y; } outside++; }
        }
      }
      if (outside != 0 || inside == 0 || dx < 0 || dy < 38 || dx + dw > UI_W || dy + dh > 338) {
        std::printf("tide_home_stage_local: FAIL step=%d outside=%zu inside=%zu rect=%d,%d %dx%d first=%d,%d\n",
                    step, outside, inside, dx, dy, dw, dh, fx, fy);
        ui::setActiveTheme(ui::UiTheme::OCEAN);
        std::fclose(manifest);
        return 1;
      }
      std::printf("tide_home_stage_local: ok step=%d inside=%zu rect=%d,%d %dx%d\n",
                  step, inside, dx, dy, dw, dh);
    }
    ui::setActiveTheme(ui::UiTheme::OCEAN);
    nav.setPage(UiPage::HOME);
    nvaSetState(NvaAnimKey::IDLE, false, true);
  }

  // 主屏交互与状态映射自检：覆盖工作姿势分类、睡醒惊醒、4 动作轮换、8 秒连戳傲娇与胶囊烧屏偏移。
  {
    auto failIf = [&](bool ok, const char* msg) -> bool {
      if (!ok) {
        std::printf("home_logic check failed: %s\n", msg);
        return true;
      }
      return false;
    };
    if (failIf(pageHomeWorkAnimForTool("") == NvaAnimKey::THINKING, "empty tool -> THINKING") ||
        failIf(pageHomeWorkAnimForTool("edit_file") == NvaAnimKey::CODING, "edit_file -> CODING") ||
        failIf(pageHomeWorkAnimForTool("BASH") == NvaAnimKey::CODING, "BASH -> CODING") ||
        failIf(pageHomeWorkAnimForTool("Write") == NvaAnimKey::CODING, "Write -> CODING") ||
        failIf(pageHomeWorkAnimForTool("grep_search") == NvaAnimKey::ARCHIVE, "grep_search -> ARCHIVE") ||
        failIf(pageHomeWorkAnimForTool("ReadFile") == NvaAnimKey::ARCHIVE, "ReadFile -> ARCHIVE") ||
        failIf(pageHomeWorkAnimForTool("run_command") == NvaAnimKey::CODING, "run_command -> CODING") ||
        failIf(pageHomeWorkAnimForTool("replace_file_content") == NvaAnimKey::CODING, "replace_file_content -> CODING") ||
        failIf(pageHomeWorkAnimForTool("view_file") == NvaAnimKey::ARCHIVE, "view_file -> ARCHIVE") ||
        failIf(pageHomeWorkAnimForTool("list_dir") == NvaAnimKey::ARCHIVE, "list_dir -> ARCHIVE") ||
        failIf(pageHomeWorkAnimForTool("browser") == NvaAnimKey::WORKING, "browser -> WORKING")) {
      std::fclose(manifest);
      return 1;
    }

    NovaState st;
    populateSample(st);
    st.live.run = 0;
    st.live.wait = 0;
    st.tel.nowMs = 20000;

    // 睡眠 / 哈欠态点按宠物 -> WAKE_UP
    nvaSetState(NvaAnimKey::SLEEP, false, true);
    if (failIf(pageHomeTap(184, 220, st).extra == (int)NvaAnimKey::WAKE_UP, "SLEEP -> WAKE_UP")) {
      std::fclose(manifest);
      return 1;
    }
    st.tel.nowMs = 30000;
    nvaSetState(NvaAnimKey::YAWN, false, true);
    if (failIf(pageHomeTap(184, 220, st).extra == (int)NvaAnimKey::WAKE_UP, "YAWN -> WAKE_UP")) {
      std::fclose(manifest);
      return 1;
    }

    // 清醒态间隔 >8s 连续点按：4 动作轮换且不连播同一个
    nvaSetState(NvaAnimKey::IDLE, false, true);
    int seenMask = 0;
    int prevTap = -1;
    for (int i = 0; i < 4; i++) {
      st.tel.nowMs = 50000u + (uint32_t)i * 9000u;
      UiAction act = pageHomeTap(184, 220, st);
      bool inPool = (act.extra == (int)NvaAnimKey::CLICK ||
                     act.extra == (int)NvaAnimKey::CLICK_HAPPY ||
                     act.extra == (int)NvaAnimKey::CLICK_SHY ||
                     act.extra == (int)NvaAnimKey::CLICK_GIGGLE);
      if (failIf(act.kind == UiAction::PET_TAP && act.value == 0 && inPool && act.extra != prevTap,
                 "awake 4-tap rotation without repeat")) {
        std::fclose(manifest);
        return 1;
      }
      prevTap = act.extra;
      if (act.extra == (int)NvaAnimKey::CLICK) seenMask |= 1;
      else if (act.extra == (int)NvaAnimKey::CLICK_HAPPY) seenMask |= 2;
      else if (act.extra == (int)NvaAnimKey::CLICK_SHY) seenMask |= 4;
      else if (act.extra == (int)NvaAnimKey::CLICK_GIGGLE) seenMask |= 8;
    }
    if (failIf(seenMask == 0x0F, "all 4 click animations visited")) {
      std::fclose(manifest);
      return 1;
    }

    // 8 秒内连续戳 3 次 -> CLICK_ANGRY，并清零连击计数
    st.tel.nowMs = 100000u;
    UiAction t1 = pageHomeTap(184, 220, st);
    st.tel.nowMs = 102000u;
    UiAction t2 = pageHomeTap(184, 220, st);
    st.tel.nowMs = 104000u;
    UiAction t3 = pageHomeTap(184, 220, st);
    st.tel.nowMs = 105000u;
    UiAction t4 = pageHomeTap(184, 220, st);
    if (failIf(t1.extra != (int)NvaAnimKey::CLICK_ANGRY &&
               t2.extra != (int)NvaAnimKey::CLICK_ANGRY &&
               t3.extra == (int)NvaAnimKey::CLICK_ANGRY &&
               t4.extra != (int)NvaAnimKey::CLICK_ANGRY,
               "8s 3-hit combo triggers CLICK_ANGRY and resets")) {
      std::fclose(manifest);
      return 1;
    }

    // Demo 动作预览仅通过串口命令设置，日常点击状态胶囊 / TIDE 眉标不误触进入 Demo
    pageHomeSetDemoOverride(23);
    if (failIf(pageHomeDemoOverride() == 23, "demo override 23")) {
      std::fclose(manifest);
      return 1;
    }
    pageHomeSetDemoOverride(-1);
    st.tel.burnInStep = 7;  // ox=+2, oy=+1
    UiAction pillTap = pageHomeTap(86 + 2, 308 + 1, st);
    if (failIf(pillTap.kind == UiAction::NONE && pageHomeDemoOverride() == -1,
               "OCEAN status pill tap does not enter demo")) {
      std::fclose(manifest);
      return 1;
    }

    // 睡眠 / 哈欠期间新到或进行中的 LLM 剧本不得拉起梦游走动
    NovaSettings choreoCfg;
    st.choreo.nSteps = 1;
    st.choreo.gen = 99;
    st.choreo.steps[0].x = 268;
    st.choreo.steps[0].run = false;
    st.choreo.steps[0].anim = (uint8_t)NvaAnimKey::HUM;
    st.choreo.steps[0].durMs = 12000;
    std::strcpy(st.choreo.steps[0].say, "摸鱼哼歌~");
    nvaSetState(NvaAnimKey::SLEEP, false, true);
    st.tel.nowMs = 110000u;
    pageHomeTick(st, choreoCfg, 100, true);
    if (failIf(!pageHomeIsWalking() && pageHomeChoreoAnim() == -1,
               "SLEEP blocks choreo sleepwalking")) {
      std::fclose(manifest);
      return 1;
    }

    // 清醒期导演剧本若编排了 sleep/yawn 提醒休息，应原地播完而不被判定为 resting 自毁重进
    st.choreo.gen = 100;
    st.choreo.steps[0].x = 268;
    st.choreo.steps[0].run = true;
    st.choreo.steps[0].anim = (uint8_t)NvaAnimKey::SLEEP;
    st.choreo.steps[0].durMs = 12000;
    std::strcpy(st.choreo.steps[0].say, "夜深啦快去睡~");
    nvaSetState(NvaAnimKey::IDLE, false, true);
    st.tel.nowMs = 112000u;
    pageHomeTick(st, choreoCfg, 101, false);
    nvaSetState((NvaAnimKey)pageHomeChoreoAnim(), false, true);
    nvaTick(112100u);
    st.tel.nowMs = 112200u;
    pageHomeTick(st, choreoCfg, 102, false);
    if (failIf(!pageHomeIsWalking() &&
               pageHomeChoreoAnim() == (int)NvaAnimKey::SLEEP &&
               nvaActiveState() == NvaAnimKey::SLEEP,
               "choreo SLEEP plays in place without fighting resting")) {
      std::fclose(manifest);
      return 1;
    }

    // 空地点击触发快速小跑
    UiAction runAct = pageHomeTap(92, 200, st);
    if (failIf(runAct.kind == UiAction::PET_TAP && runAct.value == 1 &&
               pageHomeIsWalking() && pageHomeIsRunning(), "empty stage tap -> running")) {
      std::fclose(manifest);
      return 1;
    }

    // 导演剧本断点书签：播完当前步推进到下一步；断线重推同内容剧本时保持书签不回零
    pageHomeBookmarkAdvance(st, false);
    st.choreo.nSteps = 2;
    st.choreo.gen = 101;
    st.choreo.steps[0].x = 184;
    st.choreo.steps[0].run = false;
    st.choreo.steps[0].anim = (uint8_t)NvaAnimKey::HUM;
    st.choreo.steps[0].durMs = 10000;
    std::strcpy(st.choreo.steps[0].say, "第一步哼歌");
    st.choreo.steps[1].x = 184;
    st.choreo.steps[1].run = false;
    st.choreo.steps[1].anim = (uint8_t)NvaAnimKey::BUBBLE;
    st.choreo.steps[1].durMs = 10000;
    std::strcpy(st.choreo.steps[1].say, "第二步冒泡");
    st.tel.nowMs = 113000u;
    pageHomeSetDrainHold(false);
    pageHomeTick(st, choreoCfg, 103, false);
    if (failIf(pageHomeChoreoIdx() == 0 && pageHomeChoreoAnim() == (int)NvaAnimKey::HUM,
               "choreo starts at step 0")) {
      std::fclose(manifest);
      return 1;
    }
    pageHomeBookmarkAdvance(st, true);
    st.choreo.gen = 102;  // 模拟重连重推同一份剧本
    st.tel.nowMs = 113500u;
    pageHomeTick(st, choreoCfg, 104, false);
    if (failIf(pageHomeChoreoIdx() == 1 && pageHomeChoreoAnim() == (int)NvaAnimKey::BUBBLE,
               "identical choreo reconnect preserves bookmark step 1")) {
      std::fclose(manifest);
      return 1;
    }
    pageHomeBookmarkAdvance(st, false);

    // TIDE 主题左上眉标不误触进入 Demo，轻戳舞台仍走正常互动，不锁死演示模式
    ui::setActiveTheme(ui::UiTheme::TIDE);
    st.tel.burnInStep = 0;
    UiAction tideTap = pageHomeTap(24, 160, st);
    if (failIf(tideTap.kind == UiAction::PET_TAP && tideTap.value == 1 &&
               pageHomeDemoOverride() == -1, "TIDE eyebrow tap stays out of demo")) {
      std::fclose(manifest);
      return 1;
    }
    pageHomeBookmarkAdvance(st, false);
    pageHomeSetDemoOverride(-1);
    ui::setActiveTheme(ui::UiTheme::OCEAN);

    // 跑步 / 螃蟹步到达屏幕边缘时自动折返换向，不原地贴墙空跑
    st.choreo.nSteps = 1;
    st.choreo.gen = 105;
    st.choreo.steps[0].x = 288;  // 右边界 PET_MAX_X
    st.choreo.steps[0].run = true;
    st.choreo.steps[0].anim = (uint8_t)NvaAnimKey::HAPPY_RUN;
    st.choreo.steps[0].durMs = 15000;
    st.choreo.steps[0].say[0] = '\0';
    st.tel.nowMs = 120000u;
    pageHomeTick(st, choreoCfg, 105, false);
    for (int f = 0; f < 60; f++) {
      st.tel.nowMs = 120050u + (uint32_t)f * 50u;
      pageHomeTick(st, choreoCfg, (uint32_t)(106 + f), false);
    }
    if (failIf(pageHomeIsWalking() && pageHomeIsRunning(),
               "HAPPY_RUN bounces back at right wall instead of stopping/stuck")) {
      std::fclose(manifest);
      return 1;
    }
    pageHomeBookmarkAdvance(st, false);

    // AOD 局部熟睡脏矩形契约：只写包围盒内像素且严格保持 <= 64KB DMA 快传预算
    {
      constexpr uint16_t kSentinel = 0x5A3C;
      uint16_t* fb = canvas.getFramebuffer();
      nvaSetState(NvaAnimKey::SLEEP, false, true);
      for (int i = 0; i < 4; i++) nvaTick(150000u + (uint32_t)i * 120u);
      pageHomeDrawAod(canvas, st, 150500u);
      for (size_t i = 0; i < (size_t)UI_W * UI_H; i++) fb[i] = kSentinel;
      int16_t adx = 0, ady = 0, adw = 0, adh = 0;
      pageHomeDrawAodPet(canvas, st, 150700u, &adx, &ady, &adw, &adh);
      size_t outCnt = 0, inCnt = 0;
      for (int y = 0; y < UI_H; y++) {
        for (int x = 0; x < UI_W; x++) {
          const bool in = (x >= adx && x < adx + adw && y >= ady && y < ady + adh);
          const size_t idx = (size_t)y * UI_W + x;
          if (in) { if (fb[idx] != kSentinel) inCnt++; }
          else if (fb[idx] != kSentinel) outCnt++;
        }
      }
      if (failIf(outCnt == 0 && inCnt > 0 && adw > 0 && adh > 0 &&
                 (size_t)adw * (size_t)adh * 2u <= 65536u,
                 "AOD partial pet rect strict bounds and <=64KB DMA")) {
        std::fclose(manifest);
        return 1;
      }
    }

    // TIDE 白底气泡过期后下一帧必须完整清除气泡区域，不留残缺白块
    {
      ui::setActiveTheme(ui::UiTheme::TIDE);
      NovaState tst;
      populateSample(tst);
      tst.live.run = 0; tst.live.wait = 0;
      tst.tel.burnInStep = 0;
      tst.tel.nowMs = 160000u;
      NovaSettings tcfg;
      nav.setPage(UiPage::HOME);
      nvaSetState(NvaAnimKey::IDLE, false, true);
      nvaTick(160050u);
      pageHomeShowBubble("测试超长气泡不要残缺", 2000u, tst.tel.nowMs);
      nav.draw(canvas, tst, tcfg, 1, tst.tel.nowMs);
      tst.tel.nowMs = 160500u;
      pageHomeDrawStage(canvas, tst, tcfg, 2, nullptr, nullptr, nullptr, nullptr);
      // 过期后画一帧：气泡区域右侧 (x=280..350, y=150..176) 不许残留任何纯白 (0xFFFF) 像素
      tst.tel.nowMs = 163000u;
      pageHomeDrawStage(canvas, tst, tcfg, 3, nullptr, nullptr, nullptr, nullptr);
      uint16_t* fb = canvas.getFramebuffer();
      size_t strayWhite = 0;
      for (int y = 148; y < 180; y++) {
        for (int x = 270; x < 354; x++) {
          if (fb[(size_t)y * UI_W + x] == 0xFFFFu) strayWhite++;
        }
      }
      ui::setActiveTheme(ui::UiTheme::OCEAN);
      if (failIf(strayWhite == 0, "TIDE expired bubble leaves zero stray white pixels")) {
        std::fclose(manifest);
        return 1;
      }
    }
  }

  // ── Clawd 视觉出图与双宠切换契约：不进 51 项基线哈希，生成独立 PNG 供逐张验收 ─────
  {
    auto failIf = [&](bool ok, const char* msg) -> bool {
      if (!ok) {
        std::printf("clawd sim check failed: %s\n", msg);
        return true;
      }
      return false;
    };
    if (failIf(nvaPetHasAssets("assets/pets/clawd") && nvaSwitchRoot("assets/pets/clawd"),
               "nvaSwitchRoot assets/pets/clawd succeeds")) {
      std::fclose(manifest);
      return 1;
    }

    struct ClawdCase {
      const char* name;
      UiPage page;
      ui::UiTheme theme;
      bool aod;
      int8_t anim;
      uint8_t animTicks;
      uint8_t settingsTab;
      uint8_t openId;
      bool simulateTap;
    };
    ClawdCase ccases[] = {
      { "clawd_home_idle",    UiPage::HOME,     ui::UiTheme::OCEAN, false, (int8_t)NvaAnimKey::IDLE,    4, 0, 0,  false },
      { "clawd_home_click",   UiPage::HOME,     ui::UiTheme::OCEAN, false, (int8_t)NvaAnimKey::CLICK,   5, 0, 0,  true  },
      { "clawd_home_work",    UiPage::HOME,     ui::UiTheme::OCEAN, false, (int8_t)NvaAnimKey::WORKING, 5, 0, 0,  false },
      { "clawd_aod",          UiPage::HOME,     ui::UiTheme::OCEAN, true,  (int8_t)NvaAnimKey::SLEEP,   4, 0, 0,  false },
      { "clawd_tide_home",    UiPage::HOME,     ui::UiTheme::TIDE,  false, (int8_t)NvaAnimKey::CODING,  5, 0, 0,  false },
      { "clawd_settings_beh", UiPage::SETTINGS, ui::UiTheme::OCEAN, false, -1,                          0, 3, 24, false },
    };

    const ui::UiTheme prevTheme = ui::activeTheme();
    for (const auto& cc : ccases) {
      ui::setActiveTheme(cc.theme);
      NovaState st;
      populateSample(st);
      st.tel.nowMs = 20000u;
      if (cc.anim == (int8_t)NvaAnimKey::IDLE) {
        st.live.run = 0; st.live.wait = 0; st.live.activeModel[0] = '\0'; st.live.msg[0] = '\0';
      }
      NovaSettings& cfg = settingsMut();
      cfg = NovaSettings{};
      cfg.petKind = 1;
      cfg.uiTheme = (cc.theme == ui::UiTheme::TIDE) ? 1 : 0;

      pageSettingsSetTab(cc.settingsTab);
      if (cc.openId) pageSettingsDebugOpen(cc.openId);
      nav.setPage(cc.page);

      if (cc.aod) {
        nvaSetState(NvaAnimKey::SLEEP, false, true);
        for (int i = 0; i < cc.animTicks; i++) nvaTick(st.tel.nowMs + (uint32_t)i * 120u);
        pageHomeDrawAod(canvas, st, st.tel.nowMs);
      } else {
        if (cc.simulateTap) {
          pageHomeShowBubble("hello, world!", 4000u, st.tel.nowMs);
        }
        if (cc.anim >= 0) {
          nvaSetState((NvaAnimKey)cc.anim, false, true);
          for (uint8_t i = 0; i < cc.animTicks; i++) nvaTick(st.tel.nowMs + (uint32_t)i * 120u);
        }
        nav.draw(canvas, st, cfg, 24, st.tel.nowMs);
      }
      if (writePng) {
        std::string path = outDir + "/" + cc.name + ".png";
        if (!saveRgb565Png(path.c_str(), canvas.getFramebuffer(), UI_W, UI_H)) return 1;
        std::printf("wrote %s\n", path.c_str());
      }
    }

    settingsMut() = NovaSettings{};
    ui::setActiveTheme(prevTheme);
    if (failIf(nvaSwitchRoot("assets/pets/nova"), "switch back to assets/pets/nova")) {
      std::fclose(manifest);
      return 1;
    }
  }

  // claude_approval_bar：值班簿审批页的倒计时条是唯一每帧在动的区域，
  // 每帧只重画/推送 pageApprovalBarRect() 那一条，变化必须全部落在里面。
  {
    NovaState st;
    populateSample(st);
    NovaSettings cfg;
    cfg.uiTheme = 2;
    ui::setActiveTheme(ui::UiTheme::CLAUDE);
    st.approval.active = true;
    std::strcpy(st.approval.id, "ap_test");
    std::strcpy(st.approval.tool, "Bash");
    std::strcpy(st.approval.reason, "rm -rf recordings/*.wav");
    std::strcpy(st.live.sessTitle, "issue 核查与复盘");
    st.approval.ttlMs = 15000;
    st.approval.arrivedMs = 6500;
    nav.setPage(UiPage::HOME);
    nav.draw(canvas, st, cfg, 0, 6500);

    uint16_t* fb = canvas.getFramebuffer();
    std::vector<uint16_t> before(fb, fb + (size_t)UI_W * UI_H);
    bool ok = true;
    for (uint32_t t = 6566; t <= 8100 && ok; t += 66) {
      pageApprovalDrawBar(canvas, st, t);
      const ui::Rect r = pageApprovalBarRect(st);
      for (int y = 0; y < UI_H && ok; y++) {
        for (int x = 0; x < UI_W; x++) {
          const size_t idx = (size_t)y * UI_W + x;
          if (fb[idx] == before[idx]) continue;
          if (x < r.x || x >= r.x + r.w || y < r.y || y >= r.y + r.h) {
            std::printf("claude_approval_bar: (%d,%d) changed outside bar rect at %ums\n",
                        x, y, (unsigned)t);
            ok = false;
            break;
          }
        }
      }
      before.assign(fb, fb + (size_t)UI_W * UI_H);
    }
    if (!ok) {
      std::fclose(manifest);
      return 1;
    }
    std::fprintf(manifest, "claude_approval_bar ok\n");
  }

  // claude_home_stage_local：值班簿主屏舞台增量契约 —— 跑动/尘土期间，舞台每帧重画的
  // 变化必须全部落在它返回的脏矩形里（漏报 = 真机残留）。地平线归 chrome，不许被舞台碰。
  {
    NovaState st;
    populateSample(st);
    st.live.run = 0;
    st.live.wait = 0;
    NovaSettings cfg;
    cfg.uiTheme = 2;
    ui::setActiveTheme(ui::UiTheme::CLAUDE);
    nav.setPage(UiPage::HOME);
    pageHomeOnEnter(0);
    nvaSetState(NvaAnimKey::IDLE, false, true);
    for (int i = 0; i < 4; i++) nvaTick(6500u + (uint32_t)i * 120u);

    uint16_t* fb = canvas.getFramebuffer();
    nav.draw(canvas, st, cfg, 0, 6500);
    std::vector<uint16_t> before(fb, fb + (size_t)UI_W * UI_H);

    pageHomeTap(300, 200, st);            // 点舞台空白 → 碎步跑过去 + 落地尘土
    std::vector<ui::Rect> seen;
    bool ok = true;
    for (int f = 1; f <= 40 && ok; f++) {
      st.tel.nowMs = 6500u + (uint32_t)f * 33u;
      int16_t dx = 0, dy = 0, dw = 0, dh = 0;
      pageHomeDrawStage(canvas, st, cfg, (uint32_t)f, &dx, &dy, &dw, &dh);
      if (dw <= 0 || dh <= 0) {
        std::printf("claude_home_stage_local: empty dirty rect at frame %d\n", f);
        ok = false;
        break;
      }
      if (dy < 76 || dy + dh > 297) {
        std::printf("claude_home_stage_local: dirty rect out of stage bounds (%d,%d %dx%d)\n",
                    dx, dy, dw, dh);
        ok = false;
        break;
      }
      seen.push_back({ dx, dy, dw, dh });
      for (int y = 0; y < UI_H && ok; y++) {
        for (int x = 0; x < UI_W; x++) {
          const size_t idx = (size_t)y * UI_W + x;
          if (fb[idx] == before[idx]) continue;
          bool in = false;
          for (const ui::Rect& r : seen) {
            if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h) { in = true; break; }
          }
          if (!in) {
            std::printf("claude_home_stage_local: (%d,%d) changed outside dirty rects at frame %d\n",
                        x, y, f);
            ok = false;
            break;
          }
        }
      }
      before.assign(fb, fb + (size_t)UI_W * UI_H);
      if (seen.size() > 64) seen.erase(seen.begin());
    }
    if (!ok) {
      std::fclose(manifest);
      return 1;
    }
    std::fprintf(manifest, "claude_home_stage_local ok\n");
  }

  // claude_quota_sweep：点卡后的 650ms 扫光里，每一帧的变化必须全部落在
  // pageQuotaDamage() 报的砖槽行里；到点必须自停，并由一次整帧重画把高亮抹干净。
  {
    NovaState st;
    populateSample(st);
    NovaSettings cfg;
    cfg.uiTheme = 2;
    ui::setActiveTheme(ui::UiTheme::CLAUDE);
    seedDesignQuota(st);
    st.tel.nowMs = 6500;
    nav.setPage(UiPage::QUOTA);
    pageQuotaDraw(canvas, st);

    uint16_t* fb = canvas.getFramebuffer();
    const size_t fbPx = (size_t)UI_W * UI_H;
    std::vector<uint16_t> prev(fb, fb + fbPx);

    pageQuotaTap(184, 200, st);      // 扫光从这一刻开始
    pageQuotaDraw(canvas, st);       // 点按那一帧是整帧重画（「同步中…」在这一帧换字）
    prev.assign(fb, fb + fbPx);

    bool ok = true;
    int sweptFrames = 0;
    for (uint32_t at = 6566; at <= 7145 && ok; at += 33) {
      st.tel.nowMs = at;
      pageQuotaDraw(canvas, st);
      ui::Rect dmg[6];
      const int nd = pageQuotaDamage(st, dmg, 6);
      size_t outside = 0, changed = 0;
      int firstX = -1, firstY = -1;
      for (int y = 0; y < UI_H && ok; y++) {
        for (int x = 0; x < UI_W; x++) {
          const size_t idx = (size_t)y * UI_W + x;
          if (fb[idx] == prev[idx]) continue;
          changed++;
          bool in = false;
          for (int k = 0; k < nd && !in; k++) {
            if (x >= dmg[k].x && x < dmg[k].x + dmg[k].w &&
                y >= dmg[k].y && y < dmg[k].y + dmg[k].h) {
              in = true;
            }
          }
          if (!in) {
            if (outside == 0) { firstX = x; firstY = y; }
            outside++;
          }
        }
      }
      if (outside != 0) {
        std::printf("claude_quota_sweep: %zu px outside damage at %ums (first %d,%d; rects=%d)\n",
                    outside, (unsigned)at, firstX, firstY, nd);
        ok = false;
        break;
      }
      const bool anim = pageQuotaIsAnimating(st);
      if (at < 7150) {
        if (!anim) {
          std::printf("claude_quota_sweep: IsAnimating=false inside sweep window at %ums\n",
                      (unsigned)at);
          ok = false;
        } else if (changed > 0) {
          sweptFrames++;
        }
      } else if (anim) {
        std::printf("claude_quota_sweep: IsAnimating=true after window at %ums\n", (unsigned)at);
        ok = false;
      }
      prev.assign(fb, fb + fbPx);
    }
    if (ok && sweptFrames < 10) {
      std::printf("claude_quota_sweep: only %d frames actually changed\n", sweptFrames);
      ok = false;
    }
    if (ok) {
      // 落定：tick 必须回报一次整帧重绘，重画后和扫光最后一帧必须不同（高亮被抹掉）。
      st.tel.nowMs = 7150;
      if (!pageQuotaTick(7150)) {
        std::printf("claude_quota_sweep: tick did not request a settle redraw\n");
        ok = false;
      }
      pageQuotaDraw(canvas, st);
      size_t stillLit = 0;
      for (size_t i = 0; i < fbPx; i++) {
        if (fb[i] != prev[i]) stillLit++;
      }
      if (stillLit == 0) {
        std::printf("claude_quota_sweep: settle frame identical to sweep frame\n");
        ok = false;
      }
    }
    if (!ok) {
      pageQuotaOnExit();
      std::fclose(manifest);
      return 1;
    }
    pageQuotaOnExit();
    std::fprintf(manifest, "claude_quota_sweep ok\n");
  }

  // claude_detail_pulse：心跳页只有「最新一行标记的呼吸」和「离线时两只 z」会动。
  // 每档只推 1 块，且必须落在日志带内；档位没变时不许报脏框。
  {
    NovaState st;
    populateSample(st);
    NovaSettings cfg;
    cfg.uiTheme = 2;
    ui::setActiveTheme(ui::UiTheme::CLAUDE);
    seedDesignDetail(st);
    nav.setPage(UiPage::DETAIL);
    pageDetailDraw(canvas, st, cfg);

    uint16_t* fb = canvas.getFramebuffer();
    const size_t fbPx = (size_t)UI_W * UI_H;
    std::vector<uint16_t> prev(fb, fb + fbPx);
    const uint32_t base = st.tel.nowMs;

    bool ok = true;
    int animFrames = 0;
    for (uint32_t at = base; at <= base + 2400 && ok; at += 37) {
      st.tel.nowMs = at;
      if (!pageDetailIsAnimating(st)) continue;
      pageDetailDraw(canvas, st, cfg);
      ui::Rect dmg[4];
      const int nd = pageDetailDamage(st, dmg, 4);
      // 文本行最多同时翻两行（1 条/行）+ 呼吸标记，3 条封顶；三行以上实现会合成一整条。
      if (nd < 1 || nd > 3) {
        std::printf("claude_detail_pulse: %d rects (expected 1..3) at +%ums\n", nd,
                    (unsigned)(at - base));
        ok = false;
        break;
      }
      // 允许两条带：事件日志带（155..350）和底部「开机/内存」行（390..430）。
      for (int k = 0; k < nd; k++) {
        const bool logBand = (dmg[k].y >= 155 && dmg[k].y + dmg[k].h <= 350);
        const bool footBand = (dmg[k].y >= 390 && dmg[k].y + dmg[k].h <= 430);
        if ((!logBand && !footBand) || dmg[k].x < 0 || dmg[k].x + dmg[k].w > UI_W) {
          std::printf("claude_detail_pulse: rect out of band (%d,%d %dx%d)\n", dmg[k].x,
                      dmg[k].y, dmg[k].w, dmg[k].h);
          ok = false;
        }
      }
      if (!ok) break;
      for (int y = 0; y < UI_H && ok; y++) {
        for (int x = 0; x < UI_W; x++) {
          const size_t idx = (size_t)y * UI_W + x;
          if (fb[idx] == prev[idx]) continue;
          bool in = false;
          for (int k = 0; k < nd && !in; k++) {
            if (x >= dmg[k].x && x < dmg[k].x + dmg[k].w && y >= dmg[k].y &&
                y < dmg[k].y + dmg[k].h) {
              in = true;
            }
          }
          if (!in) {
            std::printf("claude_detail_pulse: (%d,%d) changed outside rect at +%ums\n", x, y,
                        (unsigned)(at - base));
            ok = false;
            break;
          }
        }
      }
      prev.assign(fb, fb + fbPx);
      animFrames++;
    }
    if (ok && animFrames < 8) {
      std::printf("claude_detail_pulse: only %d animated frames in 2.4s\n", animFrames);
      ok = false;
    }
    if (ok) {
      // 档位没变 → 不许报脏框（主循环据此不推屏）。
      if (pageDetailDamage(st, nullptr, 0) != 0) {
        std::printf("claude_detail_pulse: damage with null buffer did not return 0\n");
        ok = false;
      }
    }
    // 离线：z 的上下飘也要落在 Clawd 那块小窗里。
    if (ok) {
      st.net.mqttConnected = false;
      st.tel.nowMs = base + 5000;
      pageDetailDraw(canvas, st, cfg);
      prev.assign(fb, fb + fbPx);
      int offFrames = 0;
      const uint32_t offBase = st.tel.nowMs;   // 别用 st.tel.nowMs 当上界：循环里会推进它
      for (uint32_t at = offBase; at <= offBase + 1600 && ok; at += 37) {
        st.tel.nowMs = at;
        if (!pageDetailIsAnimating(st)) continue;
        pageDetailDraw(canvas, st, cfg);
        ui::Rect dmg[4];
        const int nd = pageDetailDamage(st, dmg, 4);
        int zIdx = -1;
        for (int k = 0; k < nd; k++) {
          if (dmg[k].y >= 318) zIdx = k;
        }
        if (zIdx < 0 || dmg[zIdx].y < 320 || dmg[zIdx].y + dmg[zIdx].h > 372) {
          std::printf("claude_detail_pulse: offline z rect missing/bad (nd=%d)\n", nd);
          ok = false;
          break;
        }
        for (int y = 0; y < UI_H && ok; y++) {
          for (int x = 0; x < UI_W; x++) {
            const size_t idx = (size_t)y * UI_W + x;
            if (fb[idx] == prev[idx]) continue;
            bool in = false;
            for (int k = 0; k < nd && !in; k++) {
              if (x >= dmg[k].x && x < dmg[k].x + dmg[k].w && y >= dmg[k].y &&
                  y < dmg[k].y + dmg[k].h) {
                in = true;
              }
            }
            if (!in) {
              std::printf("claude_detail_pulse: offline (%d,%d) outside rect (prev=%04x now=%04x)\n",
                          x, y, prev[idx], fb[idx]);
              ok = false;
              break;
            }
          }
        }
        prev.assign(fb, fb + fbPx);
        offFrames++;
      }
      if (ok && offFrames < 4) {
        std::printf("claude_detail_pulse: offline only %d frames\n", offFrames);
        ok = false;
      }
    }
    if (!ok) {
      std::fclose(manifest);
      return 1;
    }
    std::fprintf(manifest, "claude_detail_pulse ok\n");
  }

  // claude_chat_rec：录音态下声波砖柱每帧在动，推屏只许覆盖「按钮带 + 页脚提示带」。
  {
    NovaState st;
    populateSample(st);
    NovaSettings cfg;
    cfg.uiTheme = 2;
    ui::setActiveTheme(ui::UiTheme::CLAUDE);
    seedDesignChat(st);
    st.rec.state = 1;
    st.rec.durMs = 3400;
    st.rec.level = 62;
    nav.setPage(UiPage::CHAT);
    pageChatDraw(canvas, st);

    uint16_t* fb = canvas.getFramebuffer();
    const size_t fbPx = (size_t)UI_W * UI_H;
    std::vector<uint16_t> prev(fb, fb + fbPx);
    bool ok = true;
    int frames = 0;
    for (uint32_t at = 6500; at <= 7000 && ok; at += 33) {
      st.tel.nowMs = at;
      st.rec.durMs = (uint32_t)(3400 + (at - 6500));
      pageChatDraw(canvas, st);
      ui::Rect dmg[4];
      const int nd = pageChatDamage(st, dmg, 4);
      if (nd < 1) {
        std::printf("claude_chat_rec: no damage rect at %ums\n", (unsigned)at);
        ok = false;
        break;
      }
      for (int y = 0; y < UI_H && ok; y++) {
        for (int x = 0; x < UI_W; x++) {
          const size_t idx = (size_t)y * UI_W + x;
          if (fb[idx] == prev[idx]) continue;
          bool in = false;
          for (int k = 0; k < nd && !in; k++) {
            if (x >= dmg[k].x && x < dmg[k].x + dmg[k].w &&
                y >= dmg[k].y && y < dmg[k].y + dmg[k].h) {
              in = true;
            }
          }
          if (!in) {
            std::printf("claude_chat_rec: (%d,%d) changed outside damage at %ums\n", x, y,
                        (unsigned)at);
            ok = false;
            break;
          }
        }
      }
      prev.assign(fb, fb + fbPx);
      frames++;
    }
    if (ok && frames < 10) {
      std::printf("claude_chat_rec: only %d frames\n", frames);
      ok = false;
    }
    if (ok) {
      // 按钮热区必须和绘制同一条矩形（按住说话靠它）。录音态本身不该再被当成按下起点。
      const uint8_t rec = st.rec.state;
      st.rec.state = 0;
      const bool inBox = pageChatIsHoldBtn(184, ui::claude::chBtnY + 20, st);
      const bool aboveBox = pageChatIsHoldBtn(184, ui::claude::chBtnY - 8, st);
      st.rec.state = rec;
      if (!inBox || aboveBox) {
        std::printf("claude_chat_rec: hold-button hit box out of sync\n");
        ok = false;
      }
    }
    if (ok) {
      // 会话行命中：第 2 行（y=200）要选中第 1 号会话；录音态下点按一律吞掉。
      const uint8_t rec = st.rec.state;
      st.rec.state = 0;
      UiAction act = pageChatTap(184, 200, st);
      st.rec.state = rec;
      if (act.kind != UiAction::CHAT_SELECT_SESS || act.value != 1) {
        std::printf("claude_chat_rec: row tap -> kind=%d value=%d\n", (int)act.kind, act.value);
        ok = false;
      }
      UiAction blocked = pageChatTap(184, 200, st);   // recState 仍是 1
      if (blocked.kind != UiAction::NONE) {
        std::printf("claude_chat_rec: tap leaked through while recording\n");
        ok = false;
      }
      // 草稿态：双键各自命中，别让「发送」和「重录」互相抢。
      st.rec.state = 0;
      st.chat.draftActive = true;
      std::strcpy(st.chat.draftText, "测试草稿");
      const UiAction sendAct = pageChatTap(300, ui::claude::chBtnY + 20, st);
      const UiAction redoAct = pageChatTap(60, ui::claude::chBtnY + 20, st);
      st.chat.draftActive = false;
      st.rec.state = rec;
      if (sendAct.kind != UiAction::CHAT_DRAFT_SEND || redoAct.kind != UiAction::CHAT_DRAFT_CANCEL) {
        std::printf("claude_chat_rec: draft buttons mismatch (send=%d redo=%d)\n",
                    (int)sendAct.kind, (int)redoAct.kind);
        ok = false;
      }
    }
    if (!ok) {
      std::fclose(manifest);
      return 1;
    }
    std::fprintf(manifest, "claude_chat_rec ok\n");
  }

  // claude_rank_geom：一屏 8 行的几何常量 + 两个交互（点行 / 切维度）都能改画面。
  {
    // 零撞字的硬约束：砖条右缘不碰厂商列、最后一行砖条不越页脚线、回执正文不压按钮。
    const int barRight = ui::claude::rkNameX + ui::claude::rkCells * ui::claude::rkCellW +
                         (ui::claude::rkCells - 1) * ui::claude::rkCellGap;
    const int lastBarBottom = ui::claude::rkFirstY + (ui::claude::rkRowsMax - 1) * ui::claude::rkRowH +
                              ui::claude::rkBarYOff + ui::claude::rkCellH;
    // 稿子形态（余额 + 双条 + 单条）与线上形态（余额 + 两个双条）都不能越过页脚圆点上沿。
    const int quoMockBottom = ui::claude::quoCardTop + ui::claude::quoBalH + ui::claude::quoWinH +
                              ui::claude::quoWin1H;
    const int quoLiveBottom = ui::claude::quoCardTop + ui::claude::quoBalH +
                              ui::claude::quoWinH + ui::claude::quoWinH;
    const int dtLastRow = ui::claude::dtLogTop + (ui::claude::dtLogMax - 1) * ui::claude::dtLogStep;
    bool ok = true;
    if (barRight + 8 > ui::claude::rkVendorX) {
      std::printf("claude_rank_geom: bar right %d collides vendor %d\n", barRight,
                  ui::claude::rkVendorX);
      ok = false;
    }
    if (lastBarBottom + 8 > ui::claude::rkRuleBot) {
      std::printf("claude_rank_geom: last row %d overflows rule %d\n", lastBarBottom,
                  ui::claude::rkRuleBot);
      ok = false;
    }
    if (quoMockBottom > ui::claude::quoContentBot) {
      std::printf("claude_rank_geom: quota mock stack ends at %d, wall at %d\n", quoMockBottom,
                  ui::claude::quoContentBot);
      ok = false;
    }
    if (quoLiveBottom > ui::claude::quoContentBot) {
      std::printf("claude_rank_geom: quota live stack (bal + 2x win2) ends at %d, wall at %d\n",
                  quoLiveBottom, ui::claude::quoContentBot);
      ok = false;
    }
    if (dtLastRow + 6 > ui::claude::dtRuleB - 8) {
      std::printf("claude_rank_geom: last log row %d hits rule %d\n", dtLastRow,
                  ui::claude::dtRuleB);
      ok = false;
    }
    if (ui::claude::chRecvTextBase + 12 > ui::claude::chBtnY) {
      std::printf("claude_rank_geom: receipt text overlaps button\n");
      ok = false;
    }

    if (ok) {
      NovaState st;
      populateSample(st);
      NovaSettings cfg;
      cfg.uiTheme = 2;
      ui::setActiveTheme(ui::UiTheme::CLAUDE);
      seedDesignRank(st);
      nav.setPage(UiPage::RANK);
      pageRankDraw(canvas, st);
      uint16_t* fb = canvas.getFramebuffer();
      const size_t fbPx = (size_t)UI_W * UI_H;
      std::vector<uint16_t> base(fb, fb + fbPx);

      // 点第 2 行：页脚带（398..448）必须变。
      UiAction act = pageRankTap(180, 80 + ui::claude::rkRowH + 10, st);
      if (act.kind != UiAction::RANK_REDRAW) {
        std::printf("claude_rank_geom: row tap did not request redraw\n");
        ok = false;
      }
      pageRankDraw(canvas, st);
      size_t footerChanged = 0;
      for (int y = ui::claude::rkRuleBot; y < UI_H; y++) {
        for (int x = 0; x < UI_W; x++) {
          const size_t idx = (size_t)y * UI_W + x;
          if (fb[idx] != base[idx]) footerChanged++;
        }
      }
      if (ok && footerChanged < 40) {
        std::printf("claude_rank_geom: footer barely changed on row select (%zu)\n",
                    footerChanged);
        ok = false;
      }

      // 再点同一行：取消选中，页脚回到「点右上切维度」。
      const std::vector<uint16_t> selFrame(fb, fb + fbPx);
      pageRankTap(180, 80 + ui::claude::rkRowH + 10, st);
      pageRankDraw(canvas, st);
      size_t backChanged = 0;
      for (size_t i = 0; i < fbPx; i++) {
        if (fb[i] != selFrame[i]) backChanged++;
      }
      if (ok && backChanged < 40) {
        std::printf("claude_rank_geom: deselect did not restore footer (%zu)\n", backChanged);
        ok = false;
      }

      // 切到审美维度：列表带（88..390）必须重排。
      const std::vector<uint16_t> bfkFrame(fb, fb + fbPx);
      UiAction mact = pageRankTap(300, 64, st);
      if (mact.kind != UiAction::RANK_REDRAW) {
        std::printf("claude_rank_geom: mode tap did not request redraw\n");
        ok = false;
      }
      pageRankDraw(canvas, st);
      size_t listChanged = 0;
      for (int y = 88; y < 390; y++) {
        for (int x = 0; x < UI_W; x++) {
          const size_t idx = (size_t)y * UI_W + x;
          if (fb[idx] != bfkFrame[idx]) listChanged++;
        }
      }
      if (ok && listChanged < 200) {
        std::printf("claude_rank_geom: mode switch barely reordered list (%zu)\n", listChanged);
        ok = false;
      }
    }
    if (!ok) {
      std::fclose(manifest);
      return 1;
    }
    std::fprintf(manifest, "claude_rank_geom ok\n");
  }

  // claude_light_plates：浅色（暖纸）主题下不许出现「大块近黑底」。
  // 深色皮肤靠「亮块 / 黑块反相」分强调层级，直接搬到白纸上就成了黑压压的高亮框；
  // 更糟的是块内文字若继续用 ink，黑字压黑底直接消失（2026-11-30 设置页的展开区就这么翻车）。
  // 做法：三个最容易出现块底的状态各画一遍，任何 16×16 窗口里 ≥98% 是近黑像素就判失败。
  {
    struct LightPlateCase {
      const char* name;
      UiPage page;
      bool approval;
      uint8_t openId;
      void (*mutate)(NovaState&, NovaSettings&);
    };
    const LightPlateCase cases[] = {
        { "settings_expanded", UiPage::SETTINGS, false, 23, mutateClaudeSettingsLight },
        { "approval", UiPage::HOME, true, 0, mutateClaudeHomeWaitLight },
        { "chat_rec", UiPage::CHAT, false, 0, mutateClaudeChatRecLight },
    };
    bool ok = true;
    for (const auto& lc : cases) {
      NovaState st;
      populateSample(st);
      NovaSettings cfg;
      cfg.uiTheme = 2;
      st.approval.active = lc.approval;
      std::strcpy(st.approval.id, "ap_7f3");
      std::strcpy(st.approval.tool, "Bash");
      std::strcpy(st.approval.reason, "rm -rf /tmp/nova-cache && ./tools/pio.sh run -t uploadfs");
      st.approval.ttlMs = 8000;
      st.approval.arrivedMs = 1000;
      lc.mutate(st, cfg);
      ui::claude::setLight(true);
      ui::setActiveTheme(ui::UiTheme::CLAUDE);
      pageSettingsSetTab(0);
      if (lc.openId) pageSettingsDebugOpen(lc.openId);
      nav.setPage(lc.page);
      nav.draw(canvas, st, cfg, 24, 6500);
      const uint16_t* fb = canvas.getFramebuffer();
      int badX = -1, badY = -1;
      for (int wy = 0; wy + 16 <= UI_H && badX < 0; wy += 8) {
        for (int wx = 0; wx + 16 <= UI_W && badX < 0; wx += 8) {
          int darkPx = 0;
          for (int dy = 0; dy < 16; dy++) {
            for (int dx = 0; dx < 16; dx++) {
              const uint16_t v = fb[(size_t)(wy + dy) * UI_W + (wx + dx)];
              const int r = ((v >> 11) & 0x1F) * 8;
              const int g = ((v >> 5) & 0x3F) * 4;
              const int b = (v & 0x1F) * 8;
              const int luma = (299 * r + 587 * g + 114 * b) / 1000;
              if (luma < 60) darkPx++;
            }
          }
          if (darkPx >= 250) {
            badX = wx;
            badY = wy;
          }
        }
      }
      if (badX >= 0) {
        std::printf("claude_light_plates: %s has a near-black plate at (%d,%d)\n", lc.name, badX,
                    badY);
        ok = false;
      }
    }
    ui::claude::setLight(false);
    if (!ok) {
      std::fclose(manifest);
      return 1;
    }
    std::fprintf(manifest, "claude_light_plates ok\n");
  }

  // claude_aod_theme_free：AOD 恒纯黑、与主题无关（交接 §3.7 的硬规矩）——
  // 值班簿主题下画一遍 AOD，必须和深海原版逐像素相同；不同就说明有主题色漏进了表盘。
  {
    NovaState st;
    populateSample(st);
    NovaSettings cfg;
    mutateAodTime(st, cfg);
    nvaSetState(NvaAnimKey::SLEEP, false, true);
    for (int i = 0; i < 3; i++) nvaTick(6500u + (uint32_t)i * 120u);

    uint16_t* fb = canvas.getFramebuffer();
    const size_t fbPx = (size_t)UI_W * UI_H;

    cfg.uiTheme = 0;
    ui::setActiveTheme(ui::UiTheme::OCEAN);
    pageHomeDrawAod(canvas, st, 6500);
    std::vector<uint16_t> a(fb, fb + fbPx);

    cfg.uiTheme = 2;
    ui::setActiveTheme(ui::UiTheme::CLAUDE);
    pageHomeDrawAod(canvas, st, 6500);
    std::vector<uint16_t> b(fb, fb + fbPx);

    size_t diff = 0;
    int fx = -1, fy = -1;
    for (size_t i = 0; i < fbPx; i++) {
      if (a[i] == b[i]) continue;
      if (diff == 0) { fx = (int)(i % UI_W); fy = (int)(i / UI_W); }
      diff++;
    }
    if (diff != 0) {
      std::printf("claude_aod_theme_free: %zu px differ between themes (first %d,%d)\n", diff, fx,
                  fy);
      std::fclose(manifest);
      return 1;
    }
    std::fprintf(manifest, "claude_aod_theme_free ok\n");
  }

  // claude_settings_burn：设置页整页吃烧屏偏移 —— 偏移态必须就是常态平移 (ox,oy)，
  // 逐像素相等（含标题带、发丝线、滚动条、尾巴版本号）。漏一处 = 那块会先烧出印子。
  {
    NovaState st;
    populateSample(st);
    NovaSettings cfg;
    cfg.uiTheme = 2;
    ui::setActiveTheme(ui::UiTheme::CLAUDE);
    nav.setPage(UiPage::SETTINGS);
    pageSettingsSetTab(0);

    uint16_t* fb = canvas.getFramebuffer();
    const size_t fbPx = (size_t)UI_W * UI_H;

    st.tel.burnInStep = 0;
    nav.draw(canvas, st, cfg, 0, 6500);
    std::vector<uint16_t> a(fb, fb + fbPx);

    st.tel.burnInStep = 7;   // burnOffsetX=+2, burnOffsetY=+1
    nav.draw(canvas, st, cfg, 0, 6500);
    std::vector<uint16_t> b(fb, fb + fbPx);

    const int16_t ox = ui::burnOffsetX(7);
    const int16_t oy = ui::burnOffsetY(7);
    bool ok = true;
    size_t bad = 0;
    int fx = -1, fy = -1;
    for (int y = 0; y < UI_H - oy && ok; y++) {
      for (int x = 0; x < UI_W - ox; x++) {
        if (a[(size_t)y * UI_W + x] == b[(size_t)(y + oy) * UI_W + (x + ox)]) continue;
        if (bad == 0) { fx = x; fy = y; }
        bad++;
        if (bad > 40) {
          std::printf("claude_settings_burn: %zu px not shifted by (%d,%d) (first %d,%d)\n", bad,
                      ox, oy, fx, fy);
          ok = false;
        }
      }
    }
    if (!ok) {
      std::fclose(manifest);
      return 1;
    }
    std::fprintf(manifest, "claude_settings_burn ok\n");
  }

  // issue_37_home_wait：三主题等待态连拍 3 帧只见宠物块变化（零残影），且 Tide 等待/审批/异常三句文案不同。
  {
    const ui::UiTheme themes[3] = { ui::UiTheme::OCEAN, ui::UiTheme::TIDE, ui::UiTheme::CLAUDE };
    uint16_t* fb = canvas.getFramebuffer();
    const size_t fbPx = (size_t)UI_W * UI_H;

    for (ui::UiTheme th : themes) {
      ui::setActiveTheme(th);
      NovaState st;
      populateSample(st);
      st.live.run = 0;
      st.live.wait = 1;
      st.live.turnError = false;
      st.approval.active = false;
      st.tel.burnInStep = 0;
      st.tel.nowMs = 10000u;
      NovaSettings cfg;
      cfg.uiTheme = (uint8_t)th;
      nav.setPage(UiPage::HOME);
      nvaSetState(NvaAnimKey::WAITING, false, true);
      nvaTick(10000u);
      nav.draw(canvas, st, cfg, 1, st.tel.nowMs);

      const std::vector<uint16_t> base(fb, fb + fbPx);
      int16_t dx = 0, dy = 0, dw = 0, dh = 0;

      // 第 2 帧（+600ms，bob=2px）：只允许宠物脏矩形内变化，矩形外零变化。
      st.tel.nowMs = 10600u;
      pageHomeDrawStage(canvas, st, cfg, 2, &dx, &dy, &dw, &dh);
      size_t inDiff = 0, outDiff = 0;
      for (int y = 0; y < UI_H; y++) {
        for (int x = 0; x < UI_W; x++) {
          const size_t idx = (size_t)y * UI_W + x;
          if (fb[idx] == base[idx]) continue;
          if (x >= dx && x < dx + dw && y >= dy && y < dy + dh) inDiff++;
          else outDiff++;
        }
      }
      if (inDiff == 0 || outDiff != 0) {
        std::printf("issue_37_home_wait: theme=%d frame2 in=%zu out=%zu\n",
                    (int)th, inDiff, outDiff);
        std::fclose(manifest);
        return 1;
      }

      // 第 3 帧（+1200ms，bob 回到 0px）：矩形外仍零变化（不留 2px 残影）。
      st.tel.nowMs = 11200u;
      pageHomeDrawStage(canvas, st, cfg, 3, &dx, &dy, &dw, &dh);
      size_t outDiff3 = 0;
      for (int y = 0; y < UI_H; y++) {
        for (int x = 0; x < UI_W; x++) {
          const size_t idx = (size_t)y * UI_W + x;
          if (fb[idx] == base[idx]) continue;
          if (!(x >= dx && x < dx + dw && y >= dy && y < dy + dh)) outDiff3++;
        }
      }
      if (outDiff3 != 0) {
        std::printf("issue_37_home_wait: theme=%d frame3 out=%zu\n", (int)th, outDiff3);
        std::fclose(manifest);
        return 1;
      }
    }

    // Tide 首页横幅拆开 等待 / 审批 / 出错 三句文案
    ui::setActiveTheme(ui::UiTheme::TIDE);
    NovaSettings tcfg;
    tcfg.uiTheme = (uint8_t)ui::UiTheme::TIDE;
    nav.setPage(UiPage::HOME);
    auto captureTideEyebrow = [&](bool wait, bool approval, bool err) {
      NovaState st;
      populateSample(st);
      st.live.run = 0;
      st.live.wait = wait ? 1 : 0;
      st.approval.active = approval;
      st.live.turnError = err;
      st.tel.nowMs = 20000u;
      nav.draw(canvas, st, tcfg, 1, st.tel.nowMs);
      std::vector<uint16_t> roi;
      for (int y = 148; y < 178; y++) {
        for (int x = 16; x < 200; x++) roi.push_back(fb[(size_t)y * UI_W + x]);
      }
      return roi;
    };
    const auto roiWait = captureTideEyebrow(true, false, false);
    const auto roiErr  = captureTideEyebrow(false, false, true);
    const auto roiApp  = captureTideEyebrow(false, true, false);
    if (roiWait == roiErr || roiWait == roiApp || roiErr == roiApp) {
      std::printf("issue_37_home_wait: Tide eyebrow texts did not differ across wait/err/approval\n");
      std::fclose(manifest);
      return 1;
    }
    ui::setActiveTheme(ui::UiTheme::OCEAN);
  }

  // issue_38_rank_nudge：page_claude_rank_light 连拍 3 帧只有第 1 名卡矩形变化，AOD 与省电档不触发。
  {
    NovaState st;
    populateSample(st);
    NovaSettings cfg;
    mutateClaudeRankLight(st, cfg);
    ui::setActiveTheme(ui::UiTheme::CLAUDE);
    ui::claude::setLight(true);
    settingsMut().powerProfile = PowerProfile::ADAPTIVE;
    nav.setPage(UiPage::RANK);
    pageRankResetScroll();
    pageRankDraw(canvas, st);

    uint16_t* fb = canvas.getFramebuffer();
    const size_t fbPx = (size_t)UI_W * UI_H;
    const std::vector<uint16_t> f0(fb, fb + fbPx);

    // 5 秒内不触发（以 1000ms 为锚点，6000ms 前不触发）
    if (pageRankTick(1000u, true) || pageRankTick(5999u, true)) {
      std::printf("issue_38_rank_nudge: triggered before 5000ms\n");
      std::fclose(manifest);
      return 1;
    }
    // 6090ms 中段帧：第 1 名卡上顶 1px，仅第 1 名卡矩形内像素变化
    if (!pageRankTick(6090u, true)) {
      std::printf("issue_38_rank_nudge: did not trigger at 6090ms\n");
      std::fclose(manifest);
      return 1;
    }
    pageRankDrawList(canvas, st);
    size_t row1Diff = 0, outsideDiff = 0;
    const int16_t row1Top = ui::claude::rkRuleTop + 3;
    const int16_t row1Bot = ui::claude::rkFirstY + ui::claude::rkRowH + 2;
    for (int y = 0; y < UI_H; y++) {
      for (int x = 0; x < UI_W; x++) {
        const size_t idx = (size_t)y * UI_W + x;
        if (fb[idx] == f0[idx]) continue;
        if (y >= row1Top && y < row1Bot) row1Diff++;
        else outsideDiff++;
      }
    }
    if (row1Diff == 0 || outsideDiff != 0) {
      std::printf("issue_38_rank_nudge: mid-frame row1Diff=%zu outsideDiff=%zu\n",
                  row1Diff, outsideDiff);
      std::fclose(manifest);
      return 1;
    }

    // 6200ms 落回帧：逐像素还原
    if (!pageRankTick(6200u, true)) {
      std::printf("issue_38_rank_nudge: did not settle at 6200ms\n");
      std::fclose(manifest);
      return 1;
    }
    pageRankDrawList(canvas, st);
    size_t backDiff = 0;
    for (size_t i = 0; i < fbPx; i++) {
      if (fb[i] != f0[i]) backDiff++;
    }
    if (backDiff != 0) {
      std::printf("issue_38_rank_nudge: settle frame backDiff=%zu\n", backDiff);
      std::fclose(manifest);
      return 1;
    }

    // AOD（allowIdleNudge=false）与省电档（LONG_BATT）不触发
    if (pageRankTick(11090u, false)) {
      std::printf("issue_38_rank_nudge: triggered during AOD\n");
      std::fclose(manifest);
      return 1;
    }
    settingsMut().powerProfile = PowerProfile::LONG_BATT;
    if (pageRankTick(16090u, true)) {
      std::printf("issue_38_rank_nudge: triggered during LONG_BATT\n");
      std::fclose(manifest);
      return 1;
    }
    settingsMut().powerProfile = PowerProfile::ADAPTIVE;
    ui::claude::setLight(false);
    ui::setActiveTheme(ui::UiTheme::OCEAN);
  }

  // claude_rank_scroll_24：值班簿支持 24 条数据与上下滑动，不污染眉标/页脚且命中随滚动对齐。
  {
    NovaState st;
    populateSample(st);
    NovaSettings cfg;
    mutateClaudeTheme(st, cfg);
    seedDesignRank(st);
    ui::setActiveTheme(ui::UiTheme::CLAUDE);
    nav.setPage(UiPage::RANK);
    pageRankResetScroll();
    pageRankDraw(canvas, st);

    uint16_t* fb = canvas.getFramebuffer();
    const size_t fbPx = (size_t)UI_W * UI_H;
    const std::vector<uint16_t> topFrame(fb, fb + fbPx);

    // 向下滑到底（24 条可滑 592px）：页脚和列表必须变化，眉标(y<68)和底部页脚点(y>=426)保持不变。
    const bool scrolled = pageRankScrollPx(-600, st.rank.nRows);
    if (!scrolled) {
      std::printf("claude_rank_scroll_24: pageRankScrollPx did not scroll\n");
      std::fclose(manifest);
      return 1;
    }
    pageRankDrawList(canvas, st);
    size_t listChanged = 0, headerChanged = 0;
    for (int y = 0; y < UI_H; y++) {
      for (int x = 0; x < UI_W; x++) {
        const size_t idx = (size_t)y * UI_W + x;
        if (fb[idx] == topFrame[idx]) continue;
        if (y >= ui::claude::rkRuleTop + 3 && y < ui::claude::rkRuleBot - 3) listChanged++;
        else if (y < 68 || y >= 426) headerChanged++;
      }
    }
    if (listChanged < 500 || headerChanged != 0) {
      std::printf("claude_rank_scroll_24: listChanged=%zu headerChanged=%zu\n",
                  listChanged, headerChanged);
      std::fclose(manifest);
      return 1;
    }

    // 滚动后点第 1 可见行（实际为第 17 名）必须命中且 hitRect 在可视列表带内。
    ui::Rect hr{};
    if (!pageRankHitRect(180, ui::claude::rkFirstY + 6, st, cfg, &hr) ||
        hr.y < ui::claude::rkRuleTop + 3 || hr.y + hr.h > ui::claude::rkRuleBot - 3) {
      std::printf("claude_rank_scroll_24: hitRect out of bounds (%d,%d %dx%d)\n",
                  hr.x, hr.y, hr.w, hr.h);
      std::fclose(manifest);
      return 1;
    }
    const UiAction act = pageRankTap(180, ui::claude::rkFirstY + 6, st);
    if (act.kind != UiAction::RANK_REDRAW) {
      std::printf("claude_rank_scroll_24: tap after scroll did not request redraw\n");
      std::fclose(manifest);
      return 1;
    }
    pageRankOnExit();
    pageRankResetScroll();
    ui::setActiveTheme(ui::UiTheme::OCEAN);
  }

  std::fclose(manifest);
  return 0;
}
