#pragma once
// 榜单纯数据视图：统一收拢排序（B·F·K / 审美）、最多 24 条榜单容量、
// 以及与主题无关的模型展示文本（序号 / 分数 / 副指标 / 活跃标记）。
// 各主题只负责按自己的版式与配色将 RankListView 渲染到画布上。

#include <stdint.h>
#include "model/state.h"

namespace rank_model {

struct RankItem {
  const RankRow* row;
  uint8_t        rank;
  float          score;
  bool           isActive;
  char           rankText[4];
  char           scoreText[12];
  char           subText[16];
};

struct RankListView {
  RankItem items[MAX_RANK_ROWS];
  uint8_t  count    = 0;
  uint8_t  total    = 0;
  uint8_t  viewMode = 0;
  float    maxScore = 0.0f;
  float    minScore = 0.0f;
};

// 构建最多 24 条统一榜单视图：
// - sortByMode=true：按当前维度（0=综合分 s，1=审美分 a）稳定降序重排；
// - sortByMode=false：保留宿主原始顺序与原始排名（供 OCEAN / TIDE 维持既有展示）。
RankListView buildRankListView(const NovaState& st, uint8_t viewMode, bool sortByMode = true);

}  // namespace rank_model
