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

// 左右栏边距 18px：设计稿三份 HTML 都是 `const W = 368, H = 448, X0 = 18, X1 = 350`，
// 和平台的 UI_SAFE_L/R（16/352）差 2px。以稿子为准——砖柱、页脚点、签名右缘全靠它对齐，
// 差这 2px 在 14 列砖柱上会累积成整片差异。
constexpr int16_t X0 = 18;
constexpr int16_t X1 = UI_W - 18;          // 350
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
// 实体屏幕四角有大圆角，页脚圆点与签名往内收 16px、上提 2px，避免被硬件圆角裁切。
constexpr int16_t footInsetX    = 16;
constexpr int16_t footDotsY     = 431;
constexpr int16_t footDotH      = 2;
constexpr int16_t footActiveW   = 19;
constexpr int16_t footDotW      = 5;
constexpr int16_t footGap       = 4;
constexpr int16_t footBase      = 438;

// ── 值班主屏（home.html 的 L 块）────────────────────────────────────────
constexpr int16_t stageTop      = 76;
constexpr int16_t ground        = 296;     // Clawd 脚底线
constexpr int16_t ledgerLabelBase = 316;
constexpr int16_t ledgerNumBase   = 352;
constexpr int16_t rule1         = 364;
constexpr int16_t sessTitleBase = 384;
constexpr int16_t sessMsgBase   = 406;
constexpr int16_t rule2         = 416;

// 审批接管态：命令块 + 双键（拒绝比批准重 32px，重量差是刻意的）
constexpr int16_t cmdTop        = 80;
constexpr int16_t cmdBottom     = 292;
constexpr int16_t cmdLabelBase  = 102;
constexpr int16_t cmdInnerRule  = 112;
constexpr int16_t cmdLineBase[3] = { 148, 182, 216 };
constexpr int16_t cmdHumanBase  = 214;
constexpr int16_t cmdCountBase  = 262;
constexpr int16_t cmdBarY       = 277;
constexpr int16_t cmdBarH       = 5;
constexpr int16_t btnY          = 302;
constexpr int16_t btnH          = 48;
constexpr int16_t btnDenyW      = 174;
constexpr int16_t btnAllowW     = 142;
constexpr int16_t btnGap        = 16;
constexpr int16_t altBase       = 372;     // 「转电脑端处理」
constexpr int16_t foldRule      = 384;
constexpr int16_t foldBase      = 404;

// ── 额度页（pages.html 的 drawQuota / brickBar）──────────────────────────
// 22 格 × 13px + 21 × 2px 缝 = 328 = X1 - X0：整数像素，零抖动、零粘连。
// 卡片高度由内容撑开（余额 77 / 双条 132 / 单条 80），全部从 quoCardTop 累加。
//
// 稿子底部那条「点卡刷新 · 余额低于 ￥5 转红 / SYNC 90s」注脚（底线 398、字基线 418）
// 已整行删除：线上常见形态是「余额 + 两个双条卡」，82 + 77 + 132 + 132 = 423，
// 注脚必然压住最后一张卡的「…后重置」，而它只是功能说明，卡片才是数据。
// 现在卡片区一路铺到页脚圆点（431）上方；quoContentBot 是「最后一张卡不许越过」的硬墙。
constexpr int16_t quoRuleTop    = 78;
constexpr int16_t quoCardTop    = 82;      // 第一张卡上沿（也等于 78 线下的留白）
constexpr int16_t quoCardGap    = 11;      // 卡上沿 → 名字基线的垂直距离（再 -12 见 page 内）
constexpr int16_t quoNameLift   = 12;      // 名字基线 = cardTop + 11 + 12 = +23
constexpr int16_t quoBalBase    = 69;      // 余额数字基线（cardTop + 69）
constexpr int16_t quoBalH       = 77;      // 余额卡总高
constexpr int16_t quoBarTop     = 50;      // 第一条砖槽 y = cardTop + 50
constexpr int16_t quoBarPitch   = 52;      // 条间距（标签 42 / 砖 50 / 重置 73）
constexpr int16_t quoWinH       = 132;     // 双条卡总高（重置基线 125 + 7px 垫底）
constexpr int16_t quoWin1H      = 80;      // 单条卡总高（重置基线 73 + 7px 垫底）
constexpr int16_t quoNaH        = 60;      // 「无数据」卡（稿子没有这个状态，自定）
constexpr int16_t quoCells      = 22;
constexpr int16_t quoCellW      = 13;
constexpr int16_t quoCellGap    = 2;
constexpr int16_t quoCellH      = 7;
constexpr int16_t quoBarInset   = 2;       // 砖槽左缘相对 X0 的缩进
// 卡片区硬底：余额 + 两个双条卡 = 423，正好在页脚圆点（431）上留 8px。
constexpr int16_t quoContentBot = (int16_t)(footDotsY - 8);

// ── 榜单页（pages.html 的 drawRank）────────────────────────────────────
constexpr int16_t rkRuleTop     = 78;
constexpr int16_t rkFirstY      = 94;      // 第一行行基准（名基线 = +4，分数 = +5）
constexpr int16_t rkRowH        = 37;
constexpr int16_t rkRankX       = 37;      // 序号左缘
constexpr int16_t rkNameX       = 60;      // 模型名左缘（砖条同起点）
constexpr int16_t rkStarX       = 25;
constexpr int16_t rkCaretX      = 22;
constexpr int16_t rkMarkYOff    = -1;      // 星/尖角相对名基线的 y
constexpr int16_t rkBarYOff     = 12;      // 砖条相对名基线的 y
constexpr int16_t rkCells       = 14;
constexpr int16_t rkCellW       = 5;
constexpr int16_t rkCellGap     = 2;
constexpr int16_t rkCellH       = 4;
constexpr int16_t rkVendorX     = 172;
constexpr int16_t rkScoreLift   = 5;       // 分数基线 = 名基线 + 5
constexpr int16_t rkRowsMax     = 8;       // 稿子一屏 8 行（TOP 8/24）
constexpr int16_t rkRuleBot     = 398;
constexpr int16_t rkFootBase    = 418;
constexpr int16_t rkFootIndent  = 12;
constexpr int16_t rkNoteHitX    = 200;     // 右上角「维度」切换热区（眉标备注那一带）

// ── 设备心跳页（pages.html 的 drawDetail）──────────────────────────────
constexpr int16_t dtRuleTop     = 78;
constexpr int16_t dtLabelBase   = 100;
constexpr int16_t dtValBase     = 134;
constexpr int16_t dtMidX        = X0 + 116;
constexpr int16_t dtRuleA       = 152;
constexpr int16_t dtLogTop      = 176;
constexpr int16_t dtLogStep     = 26;
constexpr int16_t dtLogGuideX   = X0 + 48;
constexpr int16_t dtLogTimeX    = X0;
constexpr int16_t dtLogMsgX     = X0 + 60;
constexpr int16_t dtLogMax      = 7;       // 176..332 七行（稿子同）
// 稿子这条线在 y=368（= UI_H - 80）。绕开裸数字是「裸 368」门禁的要求，不是几何变了。
constexpr int16_t dtRuleB       = UI_H - 80;
constexpr int16_t dtClawdCX     = 310;     // 离线打盹的 Clawd 中心
constexpr int16_t dtClawdY      = 366;     // 它的脚底线（贴着 dtRuleB 那条细线上方）
constexpr int16_t dtNetBase     = 392;
constexpr int16_t dtMemBase     = 418;
constexpr int16_t dtFootBase    = 440;

// ── 语音页（pages.html 的 drawChat）────────────────────────────────────
constexpr int16_t chRuleTop     = 78;
constexpr int16_t chListTop     = 98;
constexpr int16_t chNameStep    = 22;      // 会话名 → 第一条 step
constexpr int16_t chStepStep    = 19;
constexpr int16_t chWaitStep    = 20;      // 「等你拍板」多占一行
constexpr int16_t chSessGap     = 12;
constexpr int16_t chSessMax     = 3;
constexpr int16_t chRuleRecv    = 286;
constexpr int16_t chRecvBase    = 308;
constexpr int16_t chRecvTextBase= 332;
constexpr int16_t chBtnY        = 350;
constexpr int16_t chBtnH        = 46;
constexpr int16_t chHintBase    = 418;
constexpr int16_t chBars        = 12;      // 录音态声波砖柱
constexpr int16_t chBarW        = 4;
constexpr int16_t chBarGap      = 3;

// ── Token 砖堆页（tokens.html 的 LD 块，注意已与 v2.1 打磨后的值对齐）──
// 顶部留 30px 空中走廊：heroBase 130 起，峰值标与站在砖顶的 Clawd 不许顶破发丝线。
constexpr int16_t tokHeroBase   = 130;
constexpr int16_t tokSubBase    = 158;
constexpr int16_t tokRuleA      = 168;
constexpr int16_t tokChartTop   = 198;
constexpr int16_t tokChartBot   = 350;
constexpr int16_t tokDateBase   = 371;
constexpr int16_t tokRuleB      = 384;
constexpr int16_t tokReadoutBase = 410;

}  // namespace claude
}  // namespace ui
