#include "model/rank_view.h"

#include <stdio.h>
#include <string.h>

namespace rank_model {

namespace {

inline float scoreForMode(const RankRow& r, uint8_t viewMode) {
  return (viewMode == 0) ? r.s : (float)r.a;
}

}  // namespace

RankListView buildRankListView(const NovaState& st, uint8_t viewMode, bool sortByMode) {
  RankListView v{};
  const uint8_t n = (st.rank.nRows > MAX_RANK_ROWS) ? (uint8_t)MAX_RANK_ROWS : st.rank.nRows;
  v.count = n;
  v.total = st.rank.nRows;
  v.viewMode = viewMode;
  if (n == 0) return v;

  uint8_t idx[MAX_RANK_ROWS];
  for (uint8_t i = 0; i < n; i++) idx[i] = i;

  if (sortByMode) {
    // 稳定选择排序：并列时保留宿主顺序，与设计稿 Array.sort 语义一致。
    for (uint8_t i = 0; i < n; i++) {
      uint8_t best = i;
      for (uint8_t j = (uint8_t)(i + 1); j < n; j++) {
        if (scoreForMode(st.rank.rows[idx[j]], viewMode) >
            scoreForMode(st.rank.rows[idx[best]], viewMode)) {
          best = j;
        }
      }
      if (best != i) {
        const uint8_t tmp = idx[i];
        idx[i] = idx[best];
        idx[best] = tmp;
      }
    }
  }

  for (uint8_t i = 0; i < n; i++) {
    const RankRow& r = st.rank.rows[idx[i]];
    RankItem& item = v.items[i];
    item.row = &r;
    item.rank = sortByMode ? (uint8_t)(i + 1) : r.r;
    item.score = sortByMode ? scoreForMode(r, viewMode) : r.s;
    item.isActive = (st.live.activeModel[0] && strstr(st.live.activeModel, r.m) != nullptr);
    snprintf(item.rankText, sizeof(item.rankText), "%02u", (unsigned)item.rank);
    snprintf(item.scoreText, sizeof(item.scoreText), "%.1f", item.score);
    snprintf(item.subText, sizeof(item.subText), "%s", (viewMode == 0) ? r.cost : r.dur);
  }

  v.maxScore = v.items[0].score;
  v.minScore = v.items[0].score;
  for (uint8_t i = 1; i < n; i++) {
    if (v.items[i].score > v.maxScore) v.maxScore = v.items[i].score;
    if (v.items[i].score < v.minScore) v.minScore = v.items[i].score;
  }
  return v;
}

}  // namespace rank_model
