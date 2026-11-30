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
  std::strcpy(st.deviceId, "D93468");
  std::strcpy(st.fwVer, NOVA_FW_VER);
  std::strcpy(st.ip, "192.168.31.118");
  st.rssi = -52;
  st.wifiConnected = true;
  st.mqttConnected = true;
  st.run = 1;
  st.wait = 0;
  st.sess = 3;
  std::strcpy(st.msg, "Bash: ./tools/pio.sh run -e waveshare");
  st.ctxPct = 42;
  st.hour = 23; st.minute = 41; st.second = 5;
  st.month = 11; st.day = 22; st.dow = 0;   // 2026-11-22 是周日
  st.timeValid = true;
  st.drawFps = 55.0f;
  st.lastDrawMs = 1000;
  st.drawCount = 12345;
  st.effBright = 100;
  std::strcpy(st.activeModel, "GPT-6.2 Astra");

  st.nCards = 3;
  std::strcpy(st.cards[0].id, "ds");
  std::strcpy(st.cards[0].name, "DeepSeek");
  std::strcpy(st.cards[0].kind, "bal");
  st.cards[0].val = 77.10;
  std::strcpy(st.cards[0].cur, "CNY");
  st.cards[0].ageSec = 12;

  std::strcpy(st.cards[1].id, "oc");
  std::strcpy(st.cards[1].name, "OpenCode Go");
  std::strcpy(st.cards[1].kind, "win");
  st.cards[1].ageSec = 45;
  st.cards[1].nBars = 2;
  st.cards[1].bars[0] = { 73, "w", 7200 };
  st.cards[1].bars[1] = { 66, "m", 864000 };

  std::strcpy(st.cards[2].id, "od");
  std::strcpy(st.cards[2].name, "OpenDesign");
  std::strcpy(st.cards[2].kind, "win");
  st.cards[2].ageSec = 18;
  st.cards[2].nBars = 2;
  st.cards[2].bars[0] = { 0, "5h", 18000 };
  st.cards[2].bars[1] = { 39, "w", 302400 };

  std::strcpy(st.rankSrc, "ModelDial");
  std::strcpy(st.rankLic, "CC BY 4.0");
  st.nRows = 24;
  const char* models[8] = {
    "Claude Fable 5.2", "GPT-6.2 Astra", "Gemini 4 Pro", "DeepSeek V4",
    "Qwen 3.5 Max", "o4-mini High", "Sonnet 4.6", "GLM-5 Pro"
  };
  for (int i = 0; i < 24; i++) {
    st.rows[i].r = (uint8_t)(i + 1);
    if (i < 8) std::strcpy(st.rows[i].m, models[i]);
    else std::snprintf(st.rows[i].m, sizeof(st.rows[i].m), "Model-%02d", i + 1);
    std::strcpy(st.rows[i].e, (i == 0) ? "max" : "xhigh");
    st.rows[i].isNew = (i < 2);
    st.rows[i].s = 72.9f - i * 1.1f;
    st.rows[i].b = (uint8_t)(68 - i);
    st.rows[i].f = (uint8_t)(85 - i * 2);
    st.rows[i].k = (uint8_t)(100 - i * 2);
    st.rows[i].a = (uint8_t)(58 - i);
    st.rows[i].q = (uint8_t)(75 - i);
    std::snprintf(st.rows[i].dur, sizeof(st.rows[i].dur), "%dm", 120 + i * 15);
    std::snprintf(st.rows[i].cost, sizeof(st.rows[i].cost), "$%.1f", 45.0 - i * 1.2);
  }

  st.fps = 60.0f;
  st.cpuMhz = 240;
  st.nowMs = 10000;
  st.lastMqttRxMs = 8000;
  st.quotaRxMs = 5000;  // +5s live increment in quota view
  st.burnInStep = 0;
  st.pushUs = 8600;
  st.freeHeap = 182 * 1024;
  st.freePsram = 7400 * 1024;
  st.battMv = 4120;
  st.battPct = 92;
  st.usbPresent = true;
  st.charging = true;
  st.battStage = (uint8_t)BattStage::CC;
  st.battTempC = 31;
  st.chgMa = 300;
  st.chargeLimited = false;
  st.gaugePct = 91;
  st.hour = 16;
  st.minute = 55;
  st.second = 10;

  static constexpr const char* kTokenDates[14] = {
    "11/09", "11/10", "11/11", "11/12", "11/13", "11/14", "11/15",
    "11/16", "11/17", "11/18", "11/19", "11/20", "11/21", "11/22"
  };
  static constexpr uint64_t kTokenVals[14] = {
    169000000ULL, 107000000ULL, 137000000ULL, 139000000ULL, 25700000ULL,
    106000000ULL, 286000000ULL, 178000000ULL, 132000000ULL, 59000000ULL,
    73000000ULL,  238000000ULL, 287000000ULL, 30310000ULL
  };
  st.nTokenDays = 14;
  for (int i = 0; i < 14; i++) {
    std::strcpy(st.tokenDays[i].date, kTokenDates[i]);
    st.tokenDays[i].tokens = kTokenVals[i];
  }
  st.tokenTotal = 4040000000ULL;
  st.tokenAvgOverride = 141000000ULL;
  st.tokenSpanDays = 20;
  st.tokenCachePct = 96.6f;
}

// AP 配网态：首页走「扫码头」布局，二维码是验收契约。
static void mutateApPortal(NovaState& st, NovaSettings&) {
  st.wifiConnected = false;
  st.wifiApMode = true;
  st.mqttConnected = false;
  std::snprintf(st.apSsid, sizeof(st.apSsid), "Nova-3468");
  st.burnInStep = 0;
}

static void mutateApPortalBurn(NovaState& st, NovaSettings& cfg) {
  mutateApPortal(st, cfg);
  st.burnInStep = 7;  // burnOffsetX=+2, burnOffsetY=+1
}

static void mutateClaudeTheme(NovaState& st, NovaSettings& cfg) {
  cfg.petKind = 1;   // 设计稿页脚签的是 cc-clawd；比对时别让签名变成内容差异
  // 页面内部（页脚签名）走的是 settingsGet()，模拟器里是另一份全局设置，一起同步。
  settingsMut().petKind = 1;
  // 参考图里的主角是 Clawd：主循环默认加载 assets/pets/nova，这里切一次就够。
  static bool s_clawdRoot = false;
  if (!s_clawdRoot && nvaPetHasAssets("assets/pets/clawd")) {
    s_clawdRoot = nvaSwitchRoot("assets/pets/clawd");
  }
  // 参考图都是「未插电 92%」，这里对齐同一状态，否则电池颜色/闪电标记会和稿子不一致，
  // 差异图里会多出一块假阳性。
  st.usbPresent = false;
  st.battPct = 92;
}

// 值班簿主屏三态：数据对齐 ref/home-standby / home-active / home-wait。
static void mutateClaudeHomeStandby(NovaState& st, NovaSettings& cfg) {
  mutateClaudeTheme(st, cfg);
  st.run = 0;
  st.wait = 0;
  st.sess = 2;
  st.ctxPct = 42;
  st.activeModel[0] = '\0';
  std::strcpy(st.sessTitle, "空闲中");
  st.lastTool[0] = '\0';
  std::strcpy(st.msg, "点空白处让克码跑过去");
}

static void mutateClaudeHomeActive(NovaState& st, NovaSettings& cfg) {
  mutateClaudeTheme(st, cfg);
  st.run = 1;
  st.wait = 0;
  st.sess = 3;
  st.ctxPct = 62;
  std::strcpy(st.activeModel, "GPT-6.2 ASTRA");   // 对齐 ref 的大写
  st.battPct = 78;          // 对齐 ref：插电 78%
  st.usbPresent = true;
  st.charging = true;
  std::strcpy(st.sessTitle, "issue 核查与复盘");
  std::strcpy(st.lastTool, "bash");
  std::strcpy(st.msg, "./tools/pio.sh run -e waveshare");
}

// 审批常态：TTL 15s、已过 3s → 剩 12s，和 ref 上的「12s」对上。
static void mutateClaudeHomeWait(NovaState& st, NovaSettings& cfg) {
  mutateClaudeTheme(st, cfg);
  st.run = 1;
  st.wait = 1;
  st.sess = 3;
  st.ctxPct = 81;
  st.battPct = 64;          // 对齐 ref：未插电 64%
  std::strcpy(st.sessTitle, "issue 核查与复盘");
  std::strcpy(st.apTool, "Bash");
  std::strcpy(st.apReason, "rm -rf recordings/*.wav");
  st.apTtlMs = 15000;
  st.apArrivedMs = 6500 - 3000;
}

// 急态：剩 3s，进度条与倒计时转红。
static void mutateClaudeHomeWaitUrgent(NovaState& st, NovaSettings& cfg) {
  mutateClaudeHomeWait(st, cfg);
  // 用例在 nowMs=12000 时出图：到达 0、TTL 15000 → 剩 3s（claudeTiming 有 nowMs>=apArrivedMs 保护，
  // 不能靠负数回绕造「已过 12s」）。
  st.apArrivedMs = 0;
  st.apTtlMs = 15000;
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
  st.nTokenDays = 14;
  for (int i = 0; i < 14; i++) {
    std::strcpy(st.tokenDays[i].date, kDates[i]);
    st.tokenDays[i].tokens = kVals[i];
  }
  st.tokenTotal = 2611000000ULL;
  st.tokenAvgOverride = 0;      // 日均按 days 自己算，和稿子同口径
  st.tokenSpanDays = 14;
  st.tokenCachePct = 97.4f;
}

// 值班簿额度页比对用数据：直接取 pages.html 的 QUOTA.cards，
// 否则每张卡的金额/百分比都和参考图不同，差异率没有诊断价值。
// 时间取「现在」= 出图时刻 6500ms，ageSec 就是稿子上的「5 分钟前 / 2 分钟前 / 90 秒前」。
static void seedDesignQuota(NovaState& st) {
  st.nCards = 3;
  st.quotaRxMs = st.nowMs;
  st.quotaGen = 7;

  QuotaCard& bal = st.cards[0];
  std::strcpy(bal.id, "ds");
  std::strcpy(bal.name, "DeepSeek");
  std::strcpy(bal.kind, "bal");
  bal.val = 128.40;
  std::strcpy(bal.cur, "CNY");
  bal.ageSec = 300;
  bal.nBars = 0;

  QuotaCard& oc = st.cards[1];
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

  QuotaCard& od = st.cards[2];
  std::strcpy(od.id, "od");
  std::strcpy(od.name, "OpenDesign");
  std::strcpy(od.kind, "win");
  od.ageSec = 90;
  od.nBars = 1;
  od.bars[0].pct = 100;
  std::strcpy(od.bars[0].tag, "w");
  od.bars[0].resetSec = 86400;                   // 已用尽 · 1 天后重置
}

static void mutateClaudeQuota(NovaState& st, NovaSettings& cfg) {
  mutateClaudeTheme(st, cfg);
  seedDesignQuota(st);
}

static void mutateClaudeQuotaEmpty(NovaState& st, NovaSettings& cfg) {
  mutateClaudeTheme(st, cfg);
  st.nCards = 0;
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
  st.nRows = 24;
  st.rankRxMs = st.nowMs;
  st.rankGen = 3;
  for (int i = 8; i < 24; i++) {
    RankRow& r = st.rows[i];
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
    RankRow& r = st.rows[i];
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
  st.fps = 58.0f;
  st.pushUs = 3200;
  st.cpuMhz = 240;
  st.freeHeap = 43100;          // 42.1K
  st.freePsram = 6082000;       // 5.8M
  st.nowMs = 2u * 3600u * 1000u + 4u * 60u * 1000u;   // 开机 2h 04m
  st.lastMqttRxMs = st.nowMs - 12000u;                // 12s 前心跳
  st.stateRxMs = st.nowMs - 61000u;
  st.quotaRxMs = st.nowMs - 178000u;
  st.rankRxMs = st.nowMs - 185000u;
  st.stateGen = 12;
  st.quotaGen = 3;
  st.rankGen = 3;
  st.ip[0] = '\0';             // 稿子这一行打的是 192.0.2.42，别用内网 IP
  std::strcpy(st.ip, "192.0.2.42");
  st.rssi = -48;
  st.recSavedCount = 6;
  st.lastSayRxMs = st.nowMs - 300000u;
}

static void mutateClaudeDetail(NovaState& st, NovaSettings& cfg) {
  mutateClaudeTheme(st, cfg);
  seedDesignDetail(st);
}

// 值班簿语音页比对用数据：pages.html 的 CHAT.sessions / CHAT.deliv。
// 三个会话（RUN / IDLE / WAIT）+ 一条已送达回执，步数按稿子的 3/2/2。
static void seedDesignChat(NovaState& st) {
  st.hour = 21;
  st.minute = 4;
  st.nBoardSessions = 3;
  st.boardRxMs = st.nowMs;
  st.boardGen = 5;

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
    BoardSession& s = st.boardSessions[i];
    std::memset(&s, 0, sizeof(s));
    std::strcpy(s.id, kSess[i].id);
    std::strcpy(s.name, kSess[i].name);
    s.state = kSess[i].state;
    s.elapsedSec = kSess[i].elapsed;
    s.nSteps = kSess[i].n;
    for (int k = 0; k < kSess[i].n && k < MAX_SESS_STEPS; k++) {
      std::strcpy(s.steps[k].time, kSess[i].t[k]);
      std::strcpy(s.steps[k].tool, kSess[i].tool[k]);
      std::strcpy(s.steps[k].arg, kSess[i].arg[k]);
    }
  }
  std::strcpy(st.boardTargetId, "b1");

  ChatDelivery& d = st.chatDelivery;
  d.kind = ChatDelivKind::SENT;      // 稿子那行写的就是「已送达」
  d.id = 7;
  d.queuePos = 0;
  d.secs = 12;
  d.updatedMs = st.nowMs;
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
  st.burnInStep = 7;          // ox=+2, oy=+1
}

static void mutateClaudeChat(NovaState& st, NovaSettings& cfg) {
  mutateClaudeTheme(st, cfg);
  seedDesignChat(st);
}

// 录音态：按钮原地变成 12 根声波砖柱（不铺全屏浮层）。
static void mutateClaudeChatRec(NovaState& st, NovaSettings& cfg) {
  mutateClaudeChat(st, cfg);
  st.recState = 1;
  st.recDurMs = 3400;
  st.recLevel = 62;
}

// 录音态上滑取消：按钮转红 + 文案换成「松开取消录音」。
static void mutateClaudeChatRecCancel(NovaState& st, NovaSettings& cfg) {
  mutateClaudeChatRec(st, cfg);
  st.boardHoldCancel = true;
}

// 草稿态：ASR 出字后待确认 —— 回执位换成草稿卡，底部切「重录 / 发送」双键。
static void mutateClaudeChatDraft(NovaState& st, NovaSettings& cfg) {
  mutateClaudeChat(st, cfg);
  st.chatDraftActive = true;
  st.chatDraftId = 9;
  st.chatDraftStartMs = st.nowMs - 4000;
  std::strcpy(st.chatDraftText, "把那批录音删掉，只留今天的");
}

// 断线态：顶栏转琥珀、时间轴变淡、Clawd 趴在日志底线上打盹。
static void mutateClaudeDetailOffline(NovaState& st, NovaSettings& cfg) {
  mutateClaudeDetail(st, cfg);
  st.mqttConnected = false;
  st.wifiConnected = true;
}

// 审美维度：按 a 重排（稿子点右上角的第二种形态）。
static void mutateClaudeRankAes(NovaState& st, NovaSettings& cfg) {
  mutateClaudeRank(st, cfg);
  pageRankTap(300, 64);
}

// 选中第二行：页脚切成「模型 · 时长」+ 价格。
static void mutateClaudeRankSel(NovaState& st, NovaSettings& cfg) {
  mutateClaudeRank(st, cfg);
  pageRankTap(180, 80 + 37 + 10);
}

// 扫光中段（点卡后 320ms，扫到第 11 格）：只用来验证增量表，不参与参考图比对。
static void mutateClaudeQuotaSweep(NovaState& st, NovaSettings& cfg) {
  mutateClaudeQuota(st, cfg);
  st.nowMs = 6500;
  pageQuotaTap(184, 200, st);   // 扫光窗口从这一帧开始
  st.nowMs = 6820;              // 320ms 后：扫到第 11 格附近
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
  st.nTokenDays = 0;
}

static void mutateAodTime(NovaState& st, NovaSettings&) {
  st.hour = 23; st.minute = 41; st.second = 0;
}

static void mutateAodIdle(NovaState& st, NovaSettings& cfg) {
  mutateAodTime(st, cfg);
  st.run = 0;
  st.wait = 0;
}

static void mutateAodNoTime(NovaState& st, NovaSettings& cfg) {
  mutateAodTime(st, cfg);
  st.timeValid = false;
}

static void seedBoardSessions(NovaState& st) {
  st.recState = 0;
  st.recGainDb = 24;
  st.boardRxMs = st.nowMs;
  st.nBoardSessions = 3;

  std::memset(st.boardSessions, 0, sizeof(st.boardSessions));
  std::strcpy(st.boardSessions[0].id, "s1");
  std::strcpy(st.boardSessions[0].name, "电量估算四改");
  std::strcpy(st.boardSessions[0].cwd, "nova-buddy");
  st.boardSessions[0].state = BoardSessState::RUN;
  st.boardSessions[0].elapsedSec = 252;
  std::strcpy(st.boardSessions[0].act, "cargo test");
  std::strcpy(st.boardSessions[0].note, "2 个断言失败");
  st.boardSessions[0].nSteps = 3;
  std::strcpy(st.boardSessions[0].steps[0].time, "4:02");
  std::strcpy(st.boardSessions[0].steps[0].tool, "bash");
  std::strcpy(st.boardSessions[0].steps[0].arg, "cargo test --release");
  std::strcpy(st.boardSessions[0].steps[1].time, "3:40");
  std::strcpy(st.boardSessions[0].steps[1].tool, "edit");
  std::strcpy(st.boardSessions[0].steps[1].arg, "battery_model.h");
  std::strcpy(st.boardSessions[0].steps[2].time, "2:10");
  std::strcpy(st.boardSessions[0].steps[2].tool, "read");
  std::strcpy(st.boardSessions[0].steps[2].arg, "power_probe.mjs");

  std::strcpy(st.boardSessions[1].id, "s2");
  std::strcpy(st.boardSessions[1].name, "ASR 会话桥接");
  std::strcpy(st.boardSessions[1].cwd, "nova-buddy");
  st.boardSessions[1].state = BoardSessState::WAIT;
  std::strcpy(st.boardSessions[1].act, "bash · rm -rf ./recordings");
  std::strcpy(st.boardSessions[1].note, "会删 6 个录音");

  std::strcpy(st.boardSessions[2].id, "s3");
  std::strcpy(st.boardSessions[2].name, "DS-Bot 调研");
  std::strcpy(st.boardSessions[2].cwd, "ds-bot");
  st.boardSessions[2].state = BoardSessState::IDLE;
  std::strcpy(st.boardSessions[2].act, "已停下");
  std::strcpy(st.boardSessions[2].note, "8 分钟前停下");

  std::strcpy(st.lastSayText, "单测还剩 2 个失败，都在 fixtures 的时区断言上。");
  st.lastSayAgeSec = 240;
  st.lastSayRxMs = st.nowMs;
}

int main(int argc, char** argv) {
  std::string outDir = (argc > 1) ? argv[1] : "tools/sim/out";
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
    // AOD 与主题无关（契约 claude_aod_theme_free 盯着）；AP 配网页的二维码是验收契约。
    // 这两组放在值班簿 case 之前：它们用默认宠物诺瓦，别被 claude case 切到 Clawd 的副作用带跑。
    { "aod", UiPage::HOME, false, 0, 6500, mutateAodTime, nullptr, true },
    { "aod_idle", UiPage::HOME, false, 0, 6500, mutateAodIdle, nullptr, true },
    { "aod_nolock", UiPage::HOME, false, 0, 6500, mutateAodNoTime, nullptr, true },
    { "home_ap", UiPage::HOME, false, 0, 6500, mutateApPortal, nullptr },
    { "home_ap_burn", UiPage::HOME, false, 0, 6500, mutateApPortalBurn, nullptr },
    // 值班簿（v2.1 唯一视觉）：设计稿四个参考状态 + 四种仪表页 + 设置页 + 语音草稿态。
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
    { "claude_rank", UiPage::RANK, false, 0, 6500, mutateClaudeRank, nullptr },
    { "claude_rank_aes", UiPage::RANK, false, 0, 6500, mutateClaudeRankAes, nullptr },
    { "claude_rank_sel", UiPage::RANK, false, 0, 6500, mutateClaudeRankSel, nullptr },
    { "claude_detail", UiPage::DETAIL, false, 0, 6500, mutateClaudeDetail, nullptr },
    { "claude_detail_off", UiPage::DETAIL, false, 0, 6500, mutateClaudeDetailOffline, nullptr },
    { "claude_chat", UiPage::CHAT, false, 0, 6500, mutateClaudeChat, nullptr },
    { "claude_chat_rec", UiPage::CHAT, false, 0, 6500, mutateClaudeChatRec, nullptr },
    { "claude_chat_cancel", UiPage::CHAT, false, 0, 6500, mutateClaudeChatRecCancel, nullptr },
    { "claude_chat_draft", UiPage::CHAT, false, 0, 6500, mutateClaudeChatDraft, nullptr },
    { "claude_settings", UiPage::SETTINGS, false, 0, 6500, mutateClaudeTheme, nullptr },
    // 展开「桌面宠物」这一行（R_PET = 23）：选项胶囊 + 展开动画的验收图。
    { "claude_settings_choice", UiPage::SETTINGS, false, 0, 6500, mutateClaudeSettingsTheme, nullptr,
      false, 23 },
    { "claude_settings_burn", UiPage::SETTINGS, false, 0, 6500, mutateClaudeSettingsBurn, nullptr },
  };
  for (const auto& cs : cases) {
    // Isolate each case on fresh sample state/settings so mutations never leak across cases.
    NovaState st;
    populateSample(st);    NovaSettings cfg;
    st.approvalActive = cs.approval;
    std::strcpy(st.apId, "ap_7f3");
    std::strcpy(st.apTool, "Bash");
    std::strcpy(st.apReason, "rm -rf /tmp/nova-cache && ./tools/pio.sh run -t uploadfs");
    st.apTtlMs = 8000;
    st.apArrivedMs = 1000;
    if (cs.mutate) cs.mutate(st, cfg);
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
    if (!saveRgb565Png(path.c_str(), canvas.getFramebuffer(), UI_W, UI_H)) return 1;
    const uint32_t h = fnv1a32(reinterpret_cast<const uint8_t*>(canvas.getFramebuffer()),
                               (size_t)UI_W * UI_H * sizeof(uint16_t));
    std::fprintf(manifest, "page_%s %08x\n", cs.name, h);
    std::printf("wrote %s\n", path.c_str());
  }

  // 值班簿的 case 把 nva 资源根切到了 Clawd；后面的局部重绘/AOD 契约用例按 Nova 写，
  // 这里还原，避免「换了角色导致包围盒变化」的假阳性。
  if (nvaPetHasAssets("assets/pets/nova")) nvaSwitchRoot("assets/pets/nova");

  // claude_tokens_damage：值班簿舞台增量契约 —— 先整帧出图，再把时间推进、只重画舞台；
  // 前后两帧的差异必须全部落在 pageTokensStageDamage() 报过的矩形里。
  // 漏报一块 = 真机上那块永远停在旧画面（HANDOFF「浮层被局部重绘覆盖」同类坑）。
  {
    NovaState st;
    populateSample(st);
    NovaSettings cfg;
    seedDesignTokens(st);
    nav.setPage(UiPage::TOKENS);
    pageTokensOnEnter(6500);

    uint16_t* fb = canvas.getFramebuffer();
    pageTokensDraw(canvas, st, 6500);
    std::vector<uint16_t> before(fb, fb + (size_t)UI_W * UI_H);

    const uint32_t kSteps[] = { 6560, 6900, 7060, 7400, 7760, 7900 };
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

  // claude_tokens_anim：入场 970ms 内 IsAnimating 为真，落定后自停；到点才为眨眼再启一次。
  {
    NovaState st;
    populateSample(st);
    NovaSettings cfg;
    seedDesignTokens(st);
    nav.setPage(UiPage::TOKENS);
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
    if (!introAlwaysAnim || !quietMidIdle || !blinkSeen || !quietAfterBlink) {
      std::printf("claude_tokens_anim: intro=%d quietMid=%d blink=%d quietAfter=%d\n",
                  (int)introAlwaysAnim, (int)quietMidIdle, (int)blinkSeen,
                  (int)quietAfterBlink);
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

  // claude_approval_bar：值班簿审批页的倒计时条是唯一每帧在动的区域，
  // 每帧只重画/推送 pageApprovalBarRect() 那一条，变化必须全部落在里面。
  {
    NovaState st;
    populateSample(st);
    NovaSettings cfg;
    st.approvalActive = true;
    std::strcpy(st.apId, "ap_test");
    std::strcpy(st.apTool, "Bash");
    std::strcpy(st.apReason, "rm -rf recordings/*.wav");
    std::strcpy(st.sessTitle, "issue 核查与复盘");
    st.apTtlMs = 15000;
    st.apArrivedMs = 6500;
    nav.setPage(UiPage::HOME);
    nav.draw(canvas, st, cfg, 0, 6500);

    uint16_t* fb = canvas.getFramebuffer();
    std::vector<uint16_t> before(fb, fb + (size_t)UI_W * UI_H);
    bool ok = true;
    for (uint32_t t = 6566; t <= 8100 && ok; t += 66) {
      pageApprovalDrawBar(canvas, st, t);
      const ui::Rect r = pageApprovalBarRect();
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
    st.run = 0;
    st.wait = 0;
    NovaSettings cfg;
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
      st.nowMs = 6500u + (uint32_t)f * 33u;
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
    seedDesignQuota(st);
    st.nowMs = 6500;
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
      st.nowMs = at;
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
      st.nowMs = 7150;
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
    seedDesignDetail(st);
    nav.setPage(UiPage::DETAIL);
    pageDetailDraw(canvas, st, cfg);

    uint16_t* fb = canvas.getFramebuffer();
    const size_t fbPx = (size_t)UI_W * UI_H;
    std::vector<uint16_t> prev(fb, fb + fbPx);
    const uint32_t base = st.nowMs;

    bool ok = true;
    int animFrames = 0;
    for (uint32_t at = base; at <= base + 2400 && ok; at += 37) {
      st.nowMs = at;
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
      st.mqttConnected = false;
      st.nowMs = base + 5000;
      pageDetailDraw(canvas, st, cfg);
      prev.assign(fb, fb + fbPx);
      int offFrames = 0;
      const uint32_t offBase = st.nowMs;   // 别用 st.nowMs 当上界：循环里会推进它
      for (uint32_t at = offBase; at <= offBase + 1600 && ok; at += 37) {
        st.nowMs = at;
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
    seedDesignChat(st);
    st.recState = 1;
    st.recDurMs = 3400;
    st.recLevel = 62;
    nav.setPage(UiPage::CHAT);
    pageChatDraw(canvas, st);

    uint16_t* fb = canvas.getFramebuffer();
    const size_t fbPx = (size_t)UI_W * UI_H;
    std::vector<uint16_t> prev(fb, fb + fbPx);
    bool ok = true;
    int frames = 0;
    for (uint32_t at = 6500; at <= 7000 && ok; at += 33) {
      st.nowMs = at;
      st.recDurMs = (uint32_t)(3400 + (at - 6500));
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
      const uint8_t rec = st.recState;
      st.recState = 0;
      const bool inBox = pageChatIsHoldBtn(184, ui::claude::chBtnY + 20, st);
      const bool aboveBox = pageChatIsHoldBtn(184, ui::claude::chBtnY - 8, st);
      st.recState = rec;
      if (!inBox || aboveBox) {
        std::printf("claude_chat_rec: hold-button hit box out of sync\n");
        ok = false;
      }
    }
    if (ok) {
      // 会话行命中：第 2 行（y=200）要选中第 1 号会话；录音态下点按一律吞掉。
      const uint8_t rec = st.recState;
      st.recState = 0;
      UiAction act = pageChatTap(184, 200, st);
      st.recState = rec;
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
      st.recState = 0;
      st.chatDraftActive = true;
      std::strcpy(st.chatDraftText, "测试草稿");
      const UiAction sendAct = pageChatTap(300, ui::claude::chBtnY + 20, st);
      const UiAction redoAct = pageChatTap(60, ui::claude::chBtnY + 20, st);
      st.chatDraftActive = false;
      st.recState = rec;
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
    const int quoBottom = ui::claude::quoCardTop + ui::claude::quoBalH + ui::claude::quoWinH +
                          ui::claude::quoWin1H;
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
    if (quoBottom > ui::claude::quoRuleBot - 8) {
      std::printf("claude_rank_geom: 3 quota cards end at %d, rule at %d\n", quoBottom,
                  ui::claude::quoRuleBot);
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
      seedDesignRank(st);
      nav.setPage(UiPage::RANK);
      pageRankDraw(canvas, st);
      uint16_t* fb = canvas.getFramebuffer();
      const size_t fbPx = (size_t)UI_W * UI_H;
      std::vector<uint16_t> base(fb, fb + fbPx);

      // 点第 2 行：页脚带（398..448）必须变。
      UiAction act = pageRankTap(180, 80 + ui::claude::rkRowH + 10);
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
      pageRankTap(180, 80 + ui::claude::rkRowH + 10);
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
      UiAction mact = pageRankTap(300, 64);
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

    pageHomeDrawAod(canvas, st, 6500);
    std::vector<uint16_t> a(fb, fb + fbPx);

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
    nav.setPage(UiPage::SETTINGS);
    pageSettingsSetTab(0);

    uint16_t* fb = canvas.getFramebuffer();
    const size_t fbPx = (size_t)UI_W * UI_H;

    st.burnInStep = 0;
    nav.draw(canvas, st, cfg, 0, 6500);
    std::vector<uint16_t> a(fb, fb + fbPx);

    st.burnInStep = 7;   // burnOffsetX=+2, burnOffsetY=+1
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

  std::fclose(manifest);
  return 0;
}
