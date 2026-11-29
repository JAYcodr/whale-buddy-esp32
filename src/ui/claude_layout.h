#pragma once
#include "ui/canvas.h"

// 值班簿布局常量：唯一真值，逐条对应设计稿 home.html 的 L / tokens.html 的 LD。
//
// 规矩：页面里不许再出现裸坐标数字（除页面私有的块内几何），跨页共用的都放这里。
// 也不许出现裸 368——tools/check_all.sh 有「裸 368」门禁，一律走 UI_W / UI_*。
//
// 这几个数不是随手取的：
//   topRule 46     发丝线压在 46，正好让 din30 时钟（基线 38）不顶到线
//   eyebrowBase 68 眉标基线，和顶栏留 22px 呼吸
//   footDotsY 433  页脚圆点；footBase 440 是签名基线，三页同位置才能翻页零跳动
namespace ui {
namespace claude {

constexpr int16_t X0 = UI_SAFE_L;          // 16
constexpr int16_t X1 = UI_SAFE_R;          // 352
constexpr int16_t CX = UI_W / 2;           // 184

// ── 顶栏 ────────────────────────────────────────────────────────────────
constexpr int16_t topRule       = 46;      // 通栏发丝线 y
constexpr int16_t clockBase     = 38;      // din30 时钟基线
constexpr int16_t netCy         = 31;      // 网络状态行光学中线（稿里 31.5）
constexpr int16_t netDotR       = 2;       // 稿里 r2.5，565 上按 2 画更干净
constexpr int16_t netGap        = 6;       // 圆点右缘到文字的间距
constexpr int16_t netTextBase   = 36;      // 网络文字基线
constexpr int16_t battW         = 22;
constexpr int16_t battH         = 9;
constexpr int16_t battY         = 27;
constexpr int16_t battCapW      = 2;
constexpr int16_t battCapH      = 3;
constexpr int16_t battCapOffY   = 3;
constexpr int16_t battPctGap    = 6;       // 百分比右缘离电池左缘
constexpr int16_t battPctBase   = 36;

// ── 眉标 ────────────────────────────────────────────────────────────────
constexpr int16_t eyebrowBase   = 68;
constexpr int16_t eyebrowStarX  = 25;
constexpr int16_t eyebrowStarY  = 62;      // 稿里 eyebrowBase-6
constexpr int16_t eyebrowStarR  = 6;       // 稿里 r6.5
constexpr int16_t eyebrowTextX  = 38;
constexpr int16_t eyebrowSubGap = 7;       // tag 右缘 → 「· 中文」

// ── 页脚 ────────────────────────────────────────────────────────────────
constexpr int16_t footDotsY     = 433;
constexpr int16_t footDotH      = 2;
constexpr int16_t footActiveW   = 19;
constexpr int16_t footDotW      = 5;
constexpr int16_t footGap       = 4;
constexpr int16_t footBase      = 440;

// ── 值班主屏 ────────────────────────────────────────────────────────────
constexpr int16_t stageTop      = 76;
constexpr int16_t ground        = 296;     // Clawd 脚底线
constexpr int16_t ledgerLabelBase = 316;
constexpr int16_t ledgerNumBase   = 354;
constexpr int16_t rule1         = 364;
constexpr int16_t sessTitleBase = 384;
constexpr int16_t sessMsgBase   = 406;
constexpr int16_t rule2         = 416;

// ── Token 砖堆页 ────────────────────────────────────────────────────────
constexpr int16_t tokHeroBase   = 138;
constexpr int16_t tokSubBase    = 172;
constexpr int16_t tokRuleA      = 178;
constexpr int16_t tokChartTop   = 184;
constexpr int16_t tokChartBot   = 352;
constexpr int16_t tokDateBase   = 374;
constexpr int16_t tokRuleB      = 380;
constexpr int16_t tokReadoutBase = 406;

}  // namespace claude
}  // namespace ui
