#pragma once
#include <stddef.h>
#include <stdint.h>

struct HwRecSnapshot {
  bool     recording;
  bool     hasClip;
  bool     clipReady;        // true once a recording finishes until consumed
  uint16_t clipId;
  uint8_t  gainDb;
  uint8_t  liveLevel;        // 0..100
  uint32_t durMs;
  float    peakDb;
  float    rmsDb;
  uint16_t clipPermille;
  const int16_t* pcmData;    // PSRAM buffer, valid until next hwAudioRecStart()
  size_t   sampleCount;
};

bool hwAudioInit();
void hwBeep(uint16_t freqHz, uint16_t durMs);
void hwTone(uint16_t f0Hz, uint16_t f1Hz, uint16_t durMs, uint8_t volPct = 100);
void hwPlayAdpcmFile(const char* path, uint8_t volPct = 100);
void hwPlayAdpcmOwned(uint8_t* data, size_t len, uint8_t volPct = 100);
uint32_t hwAudioQueueDropCount();   // 音频队列满导致的丢弃次数
uint32_t hwAudioFsFailCount();      // LittleFS 打开音频文件失败次数

// ── 音效链路诊断（排查「短音听不到」）────────────────────────────────────
// 用法：串口 {"cmd":"stat"} 看 aq/ap/al/sk 四项计数器；
//       {"cmd":"sfxdiag","pa":-1|0|1,"delayMs":N,"amp":N} 运行时改功放与振幅。
struct AudioDiag {
  uint32_t tonesQueued;    // hwTone() 成功入队
  uint32_t tonesPlayed;    // beepTask 走到 TONE 分支
  uint32_t tonesAborted;   // 播放途中被录音打断
  uint32_t tonesRecSkip;   // 出队时正赶上录音，直接丢弃
  bool     paOn;           // 功放引脚当前电平
  int8_t   paForce;        // -1=自动 0=强制关 1=强制开
  uint32_t paDelayMs;      // 功放上电到出声的等待
  uint16_t amp;            // 当前合成振幅（0 表示用默认 6000）
};
AudioDiag hwAudioDiag();
void hwAudioSetPaForce(int8_t mode);   // -1 自动 / 0 强制关 / 1 强制开
void hwAudioSetPaDelayMs(uint32_t ms);
void hwAudioSetAmp(uint16_t amp);      // 0 = 恢复默认

// 功放预热：UI 在触摸/按键当下调用，把 ~150ms 的建立时间藏进交互间隙。
// 之后紧跟的音效（<150ms 内）就完全不用等，短音才听得见。
void hwAudioPaPrime();
bool hwAudioPaReady();

// 音频是否正在发声（含排队）。给「点击反馈闸门」用：
// 闸门应该跟实际音效长度走，而不是写死 800ms —— 那个值是给 4.6 秒的语音条设的，
// 套在 Clawd 的 140ms 电子音上会把连点卡成 1~2 秒一次。
bool hwAudioBusy();

bool hwAudioRecStart(uint8_t gainDb);
void hwAudioRecStop();
void hwAudioRecCancel();
void hwAudioRecConsumeReady();
bool hwAudioRecPlayLast(uint8_t volPct);
HwRecSnapshot hwAudioRecSnapshot();
bool hwAudioApplyMicGainOnBus(uint8_t gainDb);  // ONLY call from task_bus (I2C owner)
