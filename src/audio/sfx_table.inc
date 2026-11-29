// 本文件由 tools/assets/gen_sfx_cues.py 自动生成，不要手改。
// 参数真源：tools/assets/sfx_table.json（本地试听 tools/assets/audio_preview.py 读同一份）。

struct SfxToneDef { uint16_t f0, f1, durMs; };
struct SfxCueDef { uint8_t n; SfxToneDef tones[4]; };

// 诺瓦（女声语音条 + 柔和滑音）
static constexpr SfxCueDef kSfxNova[8] = {
  /* SfxKind::NAV_TICK */ { 1, { { 980, 1280, 40 } } },  // 导航啁啾（柔和滑音上扬）
  /* SfxKind::NEW_EVENT */ { 2, { { 587, 587, 55 }, { 880, 880, 75 } } },  // 新事件通知
  /* SfxKind::APPROVAL_ARRIVE */ { 3, { { 659, 659, 60 }, { 784, 784, 60 }, { 1047, 1047, 90 } } },  // 审批到达
  /* SfxKind::ACCEPT */ { 1, { { 523, 1047, 110 } } },  // 通过 / 成功
  /* SfxKind::DENY */ { 1, { { 523, 294, 130 } } },  // 拒绝 / 失败
  /* SfxKind::LOW_BATT */ { 2, { { 440, 440, 70 }, { 330, 330, 110 } } },  // 低电量告警
  /* SfxKind::SETTING_OK */ { 2, { { 784, 784, 38 }, { 1175, 1175, 58 } } },  // 设置项确认
  /* SfxKind::NAV_CONFIRM */ { 2, { { 784, 784, 40 }, { 1047, 1175, 70 } } },  // 导航确认：发消息 / 录音上传 / 播报 / 跳端 / 回主页
};

// Clawd（8-bit 电子音，无女声）
static constexpr SfxCueDef kSfxClawd[8] = {
  /* SfxKind::NAV_TICK */ { 1, { { 1047, 1397, 28 } } },  // 导航啁啾
  /* SfxKind::NEW_EVENT */ { 2, { { 659, 659, 42 }, { 988, 988, 56 } } },  // 新事件通知
  /* SfxKind::APPROVAL_ARRIVE */ { 3, { { 880, 880, 50 }, { 1175, 1175, 50 }, { 1568, 1568, 78 } } },  // 审批到达
  /* SfxKind::ACCEPT */ { 4, { { 523, 523, 42 }, { 659, 659, 42 }, { 784, 784, 42 }, { 1047, 1047, 82 } } },  // 通过 / 做成
  /* SfxKind::DENY */ { 2, { { 370, 277, 70 }, { 277, 165, 105 } } },  // 拒绝 / 报错
  /* SfxKind::LOW_BATT */ { 2, { { 440, 392, 65 }, { 330, 220, 105 } } },  // 低电量告警
  /* SfxKind::SETTING_OK */ { 2, { { 784, 784, 34 }, { 1568, 1568, 54 } } },  // 设置项确认
  /* SfxKind::NAV_CONFIRM */ { 2, { { 1047, 1047, 36 }, { 1568, 1760, 64 } } },  // 导航确认：发消息 / 录音上传 / 播报 / 跳端 / 回主页
};

// Clawd 点击反应：按 NvaAnimKey 枚举索引，没配的动作落回 CLICK 那条。
struct SfxReactionDef { uint8_t anim; SfxCueDef cue; };
static constexpr SfxReactionDef kSfxClawdReactions[6] = {
  { (uint8_t)NvaAnimKey::CLICK, { 2, { { 988, 988, 44 }, { 1319, 1319, 78 } } } },  // 点按·普通（hello, world）
  { (uint8_t)NvaAnimKey::CLICK_HAPPY, { 3, { { 1047, 1047, 40 }, { 1568, 1568, 46 }, { 2093, 2093, 70 } } } },  // 点按·开心（LGTM）——更亮上扬，已与 tap_click 分开
  { (uint8_t)NvaAnimKey::CLICK_SHY, { 2, { { 587, 880, 44 }, { 784, 1175, 58 } } } },  // 点按·害羞 / 挠痒（小鸭调试）
  { (uint8_t)NvaAnimKey::CLICK_ANGRY, { 2, { { 440, 294, 52 }, { 330, 196, 75 } } } },  // 点按·生气（rm -rf）
  { (uint8_t)NvaAnimKey::WAKE_UP, { 2, { { 659, 659, 45 }, { 1319, 1319, 95 } } } },  // 点按·惊醒（Ctrl+C）
  { (uint8_t)NvaAnimKey::CLICK_GIGGLE, { 2, { { 587, 880, 44 }, { 784, 1175, 58 } } } },  // 点按·挠痒（小鸭调试）
};
