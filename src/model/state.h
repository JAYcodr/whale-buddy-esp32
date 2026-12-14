#pragma once
#include <stddef.h>
#include <stdint.h>

struct QuotaBar {
  uint8_t  pct;
  char     tag[4];
  uint32_t resetSec;
};

struct QuotaCard {
  char     id[8];
  char     name[24];
  char     kind[8];  // "bal" | "win" | "na"
  double   val;
  char     cur[8];
  char     why[24];
  uint32_t ageSec;
  QuotaBar bars[2];
  uint8_t  nBars;
};

constexpr int MAX_RANK_ROWS = 24;
constexpr int MAX_CHOREO_STEPS = 6;
constexpr int MAX_TOKEN_DAYS = 14;
constexpr int MAX_BOARD_SESSIONS = 4;
constexpr int MAX_SESS_STEPS = 3;

// 单条聊天正文上限 300 字节（≈100 汉字）。出站 JSON 还得塞进 NetTxMsg::payload[448]：
// 300B 正文 + 47B 会话 id + 协议字段仍有余量；超限一律拒绝发送，绝不静默截断。
constexpr size_t NOVA_CHAT_TEXT_MAX = 300;
// 回复卡 / 播报缓冲比出站上限宽 20 字节，入站长回复不会砍在半句上。
constexpr size_t NOVA_CHAT_REPLY_MAX = 320;

enum class BoardSessState : uint8_t {
  IDLE = 0,
  RUN  = 1,
  WAIT = 2,
  ERR  = 3,
};

struct BoardStep {
  char time[12];
  char tool[16];
  char arg[40];
};

struct BoardSession {
  char           id[48];
  char           name[44];
  char           cwd[28];
  BoardSessState state;
  uint32_t       elapsedSec;
  char           act[52];
  char           note[64];
  BoardStep      steps[MAX_SESS_STEPS];
  uint8_t        nSteps;
};

enum class ChatDelivKind : uint8_t {
  NONE  = 0,
  SENT  = 1,
  RUN   = 2,
  REPLY = 3,
  FAIL  = 4,
  MUTE  = 5,
};

struct ChatDelivery {
  ChatDelivKind kind;
  uint16_t      id;
  uint32_t      secs;
  uint32_t      updatedMs;
  char          targetId[48];
  char          targetName[44];
  char          text[NOVA_CHAT_REPLY_MAX + 1];
};

struct TokenDay {
  char     date[8];
  uint64_t tokens;
};

struct ChoreoStep {
  int16_t  x;
  bool     run;
  uint8_t  anim;   // NvaAnimKey index 0..23
  uint16_t durMs;
  char     say[64];
};

struct RankRow {
  uint8_t r;
  char    m[28];
  char    e[10];
  bool    isNew;
  float   s;
  uint8_t b;
  uint8_t f;
  uint8_t k;
  uint8_t a;
  uint8_t q;
  char    dur[10];
  char    cost[10];
};

struct NetState {
  char     deviceId[16];
  char     fwVer[16];
  char     ip[20];
  char     apSsid[24];
  int8_t   rssi;
  bool     wifiConnected;
  bool     wifiApMode;
  bool     mqttConnected;
  uint32_t lastMqttRxMs;
};

struct LiveState {
  uint16_t run;
  uint16_t wait;
  uint16_t sess;
  char     msg[112];
  bool     turnError;
  int8_t   ctxPct;
  char     activeModel[32];
  // 主屏码头的扩展信息（state 载荷平级字段，不塞进 err）
  char     sessTitle[40];   // 当前会话标题
  char     lastTool[24];    // 上一个工具名
  char     errMsg[136];     // 本轮异常原文，供展开查看
  uint32_t rxMs;
  uint32_t gen;
};

struct QuotaState {
  QuotaCard cards[3];
  uint8_t   nCards;
  uint32_t  rxMs;
  uint32_t  gen;
};

struct RankState {
  char     src[24];
  char     lic[16];
  uint32_t at;
  RankRow  rows[MAX_RANK_ROWS];
  uint8_t  nRows;
  uint32_t rxMs;
  uint32_t gen;
};

struct ApprovalState {
  bool     active;
  char     id[40];
  char     tool[32];
  char     reason[160];
  char     sessName[44];
  char     note[64];
  uint32_t ttlMs;
  uint32_t arrivedMs;
  uint32_t gen;
};

struct TelemetryState {
  float    fps;
  uint32_t pushUs;
  uint32_t droppedFps;
  uint32_t freeHeap;
  uint32_t freePsram;
  uint16_t battMv;
  uint8_t  battPct;
  bool     usbPresent;
  bool     charging;
  uint8_t  battStage;       // BattStage (model/battery_model.h)
  int8_t   battTempC;       // AXP2101 die temperature
  uint16_t chgMa;           // charge current requested by the governor
  bool     chargeLimited;   // paused by limit / temperature
  bool     chargeTempCapped;// paused specifically due to die temperature
  int8_t   gaugePct;        // AXP2101 gauge SOC, -1 when unavailable
  bool     faceDown;
  uint8_t  hour;
  uint8_t  minute;
  uint8_t  second;
  uint8_t  month;      // AOD 日期行
  uint8_t  day;
  uint8_t  dow;        // 0=周日
  bool     timeValid;
  uint32_t nowMs;
  uint16_t cpuMhz;
  uint8_t  burnInStep;

  // v0.5.0 观测 / AOD
  float    drawFps;      // 最近一次「有效绘制窗口」的帧率（静帧保持上次值）
  uint32_t lastDrawMs;   // 最近一次推送的时间戳
  uint32_t drawCount;    // 累计推送次数（探针算绘制/分钟）
  uint8_t  pwrProfile;   // PowerProfile 快照
  uint8_t  effBright;    // 当前生效的背光百分比 20..100
  bool     lcdOff;       // 熄屏 / 暗屏
  bool     aodActive;    // 正在显示 AOD
  uint8_t  uiBusyPct;    // UI 任务忙时占比（1s 窗口）
  uint8_t  decBusyPct;   // 解码任务忙时占比（1s 窗口）
  int8_t   txPower;      // 当前 WiFi 最大发射功率（0.25dBm 单位，80=20dBm）
  uint8_t  pwrOnSrc;     // AXP2101 PWRON_STATUS (0x20) 开机黑匣子
  uint8_t  pwrOffSrc;    // AXP2101 PWROFF_STATUS (0x21) 关机黑匣子
};

struct ChoreoState {
  char       mood[32];
  ChoreoStep steps[MAX_CHOREO_STEPS];
  uint8_t    nSteps;
  uint32_t   gen;
};

struct TokenState {
  TokenDay days[MAX_TOKEN_DAYS];
  uint8_t  nDays;
  uint64_t total;
  uint64_t avgOverride;
  uint16_t spanDays;
  float    cachePct;
  uint32_t rxMs;
  uint32_t gen;
};

struct VoiceRecState {
  uint8_t  state;         // 0=IDLE, 1=RECORDING, 2=UPLOADING, 3=SENT_WAIT_ACK, 4=SAVED, 5=ERR
  uint8_t  mode;          // 0=chat, 1=inject
  uint8_t  gainDb;        // 18 / 24 / 30 / 36 / 42
  uint8_t  level;         // 0..100 live input meter
  uint8_t  uploadPct;     // 0..100 MQTT chunk progress
  bool     hasClip;
  uint16_t clipId;
  uint16_t savedCount;
  uint32_t durMs;
  float    peakDb;
  float    rmsDb;
  uint16_t clipPermille;
  char     lastFile[40];
  char     err[32];
  uint32_t waitStartMs;
  uint32_t gen;
};

struct ChatState {
  bool         draftActive;
  uint16_t     draftId;
  uint32_t     draftStartMs;
  char         draftText[NOVA_CHAT_TEXT_MAX + 1];
  bool         draftTruncated;   // ASR 原串超上限被截过：屏上必须可见，发送时拒绝
  bool         waitingReply;
  uint16_t     pendingClipId;    // 当前等待回执的 clipId（防 mqtt.js 重复投递与跨 clip 乱序）
  uint32_t     gen;
  char         lastSayText[NOVA_CHAT_REPLY_MAX + 1];
  uint32_t     lastSayAgeSec;
  uint32_t     lastSayRxMs;
  ChatDelivery delivery;
};

struct DictateState {
  uint8_t  status;        // 0=IDLE, 1=OK(已上屏), 2=ERR(失败)
  uint16_t lastId;
  uint32_t lastMs;
  uint32_t updatedMs;
  char     text[NOVA_CHAT_TEXT_MAX + 1];
  char     err[64];
  uint32_t gen;
};

struct BoardState {
  BoardSession sessions[MAX_BOARD_SESSIONS];
  uint8_t      nSessions;
  uint32_t     rxMs;
  uint32_t     gen;
  char         targetId[48];
  char         expandedId[48];
};

// 纯本地 UI 瞬态：仅由 task_ui 单线程读写，novaStateSync 不会覆盖它，无需进跨任务锁。
struct UiLocalState {
  bool     synced;
  bool     dockExpanded;
  bool     holdCancel;
  char     toast[40];
  uint32_t toastStartMs;
};

struct NovaState {
  NetState       net;
  LiveState      live;
  QuotaState     quota;
  RankState      rank;
  ApprovalState  approval;
  TelemetryState tel;
  ChoreoState    choreo;
  TokenState     tokens;
  VoiceRecState  rec;
  ChatState      chat;
  DictateState   dictate;
  BoardState     board;
  UiLocalState   ui;
};

constexpr uint32_t NOVA_REC_ACK_TIMEOUT_MS    = 10000u;  // 等待宿主 mic_ack（本地 MQTT 往返）
constexpr uint32_t NOVA_REC_ASR_TIMEOUT_MS    = 20000u;  // 等待云端 ASR（高于宿主 15s 超时并留 5s 裕量）
constexpr uint32_t NOVA_CHAT_DELIV_TIMEOUT_MS = 180000u; // 等待宿主会话回执（与宿主 outbox TTL 对齐）

void novaStateInit(const char* devId, const char* fwVer);
void novaStateRead(NovaState* out);
// 按版本增量同步共享状态到 out（保留 out->ui 纯本地瞬态不被覆盖）。
void novaStateSync(NovaState* out);
// UTF-8 安全拷贝：按整字符截断，返回实际写入的字节数（不含结尾 NUL）。
size_t novaSafeUtf8Copy(char* dst, size_t cap, const char* src);
bool novaRecCheckWaitTimeout(NovaState& st, uint32_t nowMs);
bool novaChatCheckDelivTimeout(NovaState& st, uint32_t nowMs);
const BoardSession* novaBoardFind(const NovaState& st, const char* id);
const BoardSession* novaBoardDefaultTarget(const NovaState& st);
const BoardSession* novaBoardCycleTarget(const NovaState& st, const char* curId);

template <typename Fn>
void novaStateWithLock(Fn&& fn);

// Non-template lock helpers used by novaStateWithLock
void novaStateLock();
void novaStateUnlock();
NovaState& novaStateUnsafeRef();

template <typename Fn>
void novaStateWithLock(Fn&& fn) {
  novaStateLock();
  fn(novaStateUnsafeRef());
  novaStateUnlock();
}
