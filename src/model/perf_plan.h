#pragma once
// 性能记录：自动矩阵的步骤表生成器（纯逻辑，可上主机单测）。
//
// 一张「什么主题 × 哪个页面 × 什么场景 × 哪档电源」的跑单。矩阵是数据，不是代码分支：
// 想加页面/主题/场景只在这里加表项，perf_rec 只负责按表推进。
//
// 页面编号与 ui/pages.h:UiPage 一致（HOME=0 QUOTA=1 RANK=2 DETAIL=3 SETTINGS=4
// TOKENS=5 CHAT=6）；这里不 include pages.h 是为了守住 model/ 不依赖 UI 的分层规则，
// 数值由 tools/test_perf_win.sh 里的断言与 UiPage 对齐校验。

#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace perf {

// 页面编号（镜像 UiPage，改动需同步 pages.h —— 单测会盯住）
enum PageId : uint8_t {
  PAGE_HOME     = 0,
  PAGE_QUOTA    = 1,
  PAGE_RANK     = 2,
  PAGE_DETAIL   = 3,
  PAGE_SETTINGS = 4,
  PAGE_TOKENS   = 5,
  PAGE_CHAT     = 6,
  PAGE_NONE     = 0xFF,
};

enum Scene : uint8_t {
  SC_IDLE = 0,     // 不动：验证「静止页不空转」与轮询节拍
  SC_ANIM,         // 页面自带动画（主屏舞台 / 砖堆 / 扫光经 tap 走 SC_GESTURE）
  SC_GESTURE,      // 合成手势：滑动/惯性/滚动/按压
  SC_PET,          // 强制宠物动作（prompt = 0..23）
  SC_TRANS,        // 转场：从 HOME 滑到 prompt 指定的页面
  SC_AOD_IN,       // 进 AOD（背光渐变 + 表盘）
  SC_AOD,          // AOD 稳态
  SC_AOD_OUT,      // 出 AOD
  SC_APPROVAL,     // 审批浮层（倒计时环 + 呼吸）
  SC_COUNT,
};

constexpr uint8_t kTabNone = 0xFF;

struct Step {
  uint8_t  theme  = 0;      // 0=OCEAN 1=TIDE 2=CLAUDE
  uint8_t  light  = 0;      // 1 = 值班簿浅色
  uint8_t  page   = PAGE_NONE;
  uint8_t  tab    = kTabNone;
  uint8_t  power  = 0;      // PowerProfile
  uint8_t  scene  = SC_IDLE;
  uint8_t  prompt = 0;      // SC_PET 的动作序号 / SC_TRANS 的目标页
  uint16_t ms     = 3000;   // 测量窗口长度
  char     label[28] = { 0 };
};

struct PlanCfg {
  bool     matrix      = true;   // 主题 × 页面的主矩阵；专项跑单可以关掉
  uint8_t  themes      = 0x0F;  // bit0 ocean / bit1 tide / bit2 claude / bit3 claude+浅色
  uint16_t cellMs      = 4000;  // 动画/手势格窗口
  uint16_t idleMs      = 3000;  // 静止格窗口
  bool     pets        = true;  // 24 个宠物动作
  bool     trans       = true;  // 转场
  bool     aod         = true;  // AOD 进/稳/出
  bool     approval    = true;  // 审批浮层
  bool     powerRep    = true;  // 长续航/灵动档代表页
};

constexpr uint16_t kMaxPlanSteps = 320;

inline const char* sceneName(uint8_t scene) {
  switch (scene) {
    case SC_IDLE:     return "idle";
    case SC_ANIM:     return "anim";
    case SC_GESTURE:  return "gesture";
    case SC_PET:      return "pet";
    case SC_TRANS:    return "trans";
    case SC_AOD_IN:   return "aod_in";
    case SC_AOD:      return "aod";
    case SC_AOD_OUT:  return "aod_out";
    case SC_APPROVAL: return "approval";
    default:          return "?";
  }
}

inline const char* pageTag(uint8_t page, uint8_t tab) {
  switch (page) {
    case PAGE_HOME:     return "home";
    case PAGE_QUOTA:    return "quota";
    case PAGE_RANK:     return "rank";
    case PAGE_DETAIL:   return "detail";
    case PAGE_SETTINGS: return (tab == 0) ? "set_disp" : (tab == 1) ? "set_snd"
                            : (tab == 2) ? "set_pwr" : "set_adv";
    case PAGE_TOKENS:   return "tokens";
    case PAGE_CHAT:     return "chat";
    default:            return "none";
  }
}

inline const char* themeTag(uint8_t theme, uint8_t light) {
  switch (theme) {
    case 0:  return light ? "ocean_lt" : "ocean";
    case 1:  return light ? "tide_lt"  : "tide";
    case 2:  return light ? "claude_lt" : "claude";
    default: return "?";
  }
}

// 矩阵里要跑的页变体：页面 + tab + 该页自带的「动起来」场景（SC_IDLE 表示没有动画）。
struct PageVariant {
  uint8_t page;
  uint8_t tab;
  uint8_t animScene;  // SC_IDLE = 该页没有自带动画，只跑静止
};

inline constexpr PageVariant kPageVariants[] = {
  { PAGE_HOME,     kTabNone, SC_ANIM    },   // 舞台宠物常驻动画
  { PAGE_QUOTA,    kTabNone, SC_GESTURE },   // 扫光由点按触发（y>=60 那一栏）
  { PAGE_RANK,     kTabNone, SC_IDLE    },   // 值班簿一屏 8 行、不滚动：手势不产生动画
  { PAGE_DETAIL,   kTabNone, SC_IDLE    },   // 10fps 静态页，没有自带动画
  { PAGE_SETTINGS, 0,        SC_GESTURE },   // 列表滚动
  { PAGE_SETTINGS, 1,        SC_GESTURE },
  { PAGE_SETTINGS, 2,        SC_GESTURE },
  { PAGE_SETTINGS, 3,        SC_GESTURE },
  { PAGE_TOKENS,   kTabNone, SC_ANIM    },   // 砖堆入场上浮
  { PAGE_CHAT,     kTabNone, SC_GESTURE },   // 聊天区惯性滚动
};
inline constexpr uint8_t kPageVariantCount =
    (uint8_t)(sizeof(kPageVariants) / sizeof(kPageVariants[0]));

namespace detail {

struct Builder {
  Step*    out;
  uint16_t max;
  uint16_t n = 0;

  void add(uint8_t theme, uint8_t light, uint8_t page, uint8_t tab, uint8_t power,
           uint8_t scene, uint8_t prompt, uint16_t ms) {
    if (n >= max) return;
    Step& s = out[n];
    s = Step{};
    s.theme = theme;
    s.light = light;
    s.page = page;
    s.tab = tab;
    s.power = power;
    s.scene = scene;
    s.prompt = prompt;
    s.ms = ms;
    // 标签只放人眼要看的三个维度，工具再按字段分组。
    if (scene == SC_PET) {
      snprintf(s.label, sizeof(s.label), "%s.pet.%02u", themeTag(theme, light), (unsigned)prompt);
    } else if (scene == SC_TRANS) {
      snprintf(s.label, sizeof(s.label), "%s.trans.%s", themeTag(theme, light),
               pageTag(prompt, kTabNone));
    } else if (power != 0) {
      snprintf(s.label, sizeof(s.label), "%s.p%u.%s.%s", themeTag(theme, light),
               (unsigned)power, pageTag(page, tab), sceneName(scene));
    } else if (page == PAGE_NONE) {
      snprintf(s.label, sizeof(s.label), "%s.%s", themeTag(theme, light), sceneName(scene));
    } else {
      snprintf(s.label, sizeof(s.label), "%s.%s.%s", themeTag(theme, light),
               pageTag(page, tab), sceneName(scene));
    }
    n++;
  }
};

// 主题位 → (theme, light) 列表
struct ThemeSel {
  uint8_t theme;
  uint8_t light;
};
inline uint8_t expandThemes(uint8_t mask, ThemeSel* out, uint8_t max) {
  uint8_t n = 0;
  const bool has[4] = { (mask & 0x01) != 0, (mask & 0x02) != 0, (mask & 0x04) != 0,
                        (mask & 0x08) != 0 };
  if (has[0] && n < max) out[n++] = { 0, 0 };
  if (has[1] && n < max) out[n++] = { 1, 0 };
  if (has[2] && n < max) out[n++] = { 2, 0 };
  if (has[3] && n < max) out[n++] = { 2, 1 };
  return n;
}

}  // namespace detail

inline uint16_t buildPlan(const PlanCfg& cfg, Step* out, uint16_t maxSteps) {
  if (!out || maxSteps == 0) return 0;
  detail::Builder b{ out, maxSteps };
  detail::ThemeSel themes[4];
  const uint8_t nThemes = detail::expandThemes(cfg.themes, themes, 4);

  // ① 主矩阵：主题 × 页变体 × {静止, 页面自带动画}
  for (uint8_t t = 0; cfg.matrix && t < nThemes; t++) {
    const detail::ThemeSel sel = themes[t];
    for (uint8_t v = 0; v < kPageVariantCount; v++) {
      const PageVariant pv = kPageVariants[v];
      b.add(sel.theme, sel.light, pv.page, pv.tab, 0, SC_IDLE, 0, cfg.idleMs);
      if (pv.animScene != SC_IDLE) {
        const uint8_t prompt =
            (pv.animScene == SC_GESTURE) ? (uint8_t)(pv.page) : (uint8_t)0;
        b.add(sel.theme, sel.light, pv.page, pv.tab, 0, pv.animScene, prompt, cfg.cellMs);
      }
    }
  }

  // ② 转场：每个主题从 HOME 滑到其余 6 个页面（全屏合成，60fps 目标）
  if (cfg.trans) {
    static const uint8_t kTransTargets[] = { PAGE_QUOTA, PAGE_RANK, PAGE_DETAIL,
                                             PAGE_SETTINGS, PAGE_TOKENS, PAGE_CHAT };
    for (uint8_t t = 0; t < nThemes; t++) {
      for (uint8_t i = 0; i < (uint8_t)(sizeof(kTransTargets) / sizeof(kTransTargets[0])); i++) {
        b.add(themes[t].theme, themes[t].light, PAGE_HOME, kTabNone, 0, SC_TRANS,
              kTransTargets[i], 400);
      }
    }
  }

  // ③ AOD：进（渐变）→ 稳 → 出，验证 4/5/2fps 目标与全屏推屏耗时
  if (cfg.aod) {
    for (uint8_t t = 0; t < nThemes; t++) {
      b.add(themes[t].theme, themes[t].light, PAGE_HOME, kTabNone, 0, SC_AOD_IN, 0, 500);
      b.add(themes[t].theme, themes[t].light, PAGE_HOME, kTabNone, 0, SC_AOD, 0, 6000);
      b.add(themes[t].theme, themes[t].light, PAGE_HOME, kTabNone, 0, SC_AOD_OUT, 0, 1500);
    }
  }

  // ④ 审批浮层：30fps 倒计时环 + 呼吸边框（模态期间局部重绘必须被禁）
  if (cfg.approval) {
    for (uint8_t t = 0; t < nThemes; t++) {
      b.add(themes[t].theme, themes[t].light, PAGE_HOME, kTabNone, 0, SC_APPROVAL, 0, 5000);
    }
  }

  // ⑤ 宠物 24 个动作：只在一个主题上跑满，避免矩阵翻倍
  if (cfg.pets && nThemes > 0) {
    const detail::ThemeSel sel = themes[(nThemes > 2) ? 2 : 0];  // 优先 CLAUDE
    for (uint8_t a = 0; a < 24; a++) {
      b.add(sel.theme, sel.light, PAGE_HOME, kTabNone, 0, SC_PET, a, cfg.cellMs);
    }
  }

  // ⑥ 电源档代表页：长续航/灵动只改 baseFps 与 CPU 频率，静态页同构，
  //    所以只在「有动画」的三页上展开，避免整矩阵 ×3。
  if (cfg.powerRep) {
    for (uint8_t p = 1; p <= 2; p++) {
      for (uint8_t t = 0; t < nThemes; t++) {
        if (themes[t].light) continue;  // 浅色只在主矩阵里出现一次
        b.add(themes[t].theme, themes[t].light, PAGE_HOME, kTabNone, p, SC_ANIM, 0, cfg.cellMs);
        b.add(themes[t].theme, themes[t].light, PAGE_TOKENS, kTabNone, p, SC_ANIM, 0, cfg.cellMs);
        b.add(themes[t].theme, themes[t].light, PAGE_CHAT, kTabNone, p, SC_GESTURE, PAGE_CHAT,
              cfg.cellMs);
      }
    }
  }

  return b.n;
}


// ── 预设跑单：常用组合固化在这里，固件侧只挑名字 ──
// full   ：全量（主题 × 页面 × 场景 × 电源档代表页），约 10 分钟
// quick  ：只 CLAUDE + 主矩阵，约 1 分钟（自检落卡与取数链路）
// tail   ：只跑转场 / AOD / 审批 / 24 个宠物动作，约 1.5 分钟
// trans  ：只跑转场，约 20 秒
inline uint16_t buildFullPlan(Step* out, uint16_t max, uint16_t cellMs) {
  PlanCfg pc;
  pc.cellMs = cellMs;
  pc.idleMs = (cellMs > 1200u) ? (uint16_t)(cellMs * 3u / 4u) : cellMs;
  return buildPlan(pc, out, max);
}

inline uint16_t buildQuickPlan(Step* out, uint16_t max, uint16_t cellMs) {
  PlanCfg pc;
  pc.themes   = 0x04;   // 只 CLAUDE
  pc.cellMs   = cellMs;
  pc.idleMs   = cellMs;
  pc.pets     = false;
  pc.trans    = false;
  pc.aod      = false;
  pc.approval = false;
  pc.powerRep = false;
  return buildPlan(pc, out, max);
}

inline uint16_t buildTailPlan(Step* out, uint16_t max, uint16_t cellMs) {
  PlanCfg pc;
  pc.themes   = 0x04;
  pc.cellMs   = cellMs;
  pc.idleMs   = cellMs;
  pc.pets     = true;
  pc.trans    = true;
  pc.aod      = true;
  pc.approval = true;
  pc.powerRep = false;
  return buildPlan(pc, out, max);
}

inline uint16_t buildTransPlan(Step* out, uint16_t max, uint16_t cellMs) {
  PlanCfg pc;
  pc.matrix   = false;  // 只要转场，不带主矩阵
  pc.cellMs   = cellMs;
  pc.idleMs   = cellMs;
  pc.pets     = false;
  pc.aod      = false;
  pc.approval = false;
  pc.powerRep = false;
  pc.trans    = true;
  return buildPlan(pc, out, max);
}

}  // namespace perf
