#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "anim/nva.h"
#include "model/pet_profile.h"

namespace app {

// 资产路径全部来自 model/pet_profile.h：TF 卡优先、内置 LittleFS 回退、都缺回落诺瓦。
inline void resolveActivePetRoot(uint8_t wantPet, char* out, size_t cap,
                                 bool* outMissing = nullptr) {
  if (outMissing) *outMissing = false;
  const pet::Profile& pf = pet::profile(wantPet);
  if (nvaPetHasAssets(pf.assetDirSd)) {
    snprintf(out, cap, "%s", pf.assetDirSd);
    return;
  }
  if (nvaPetHasAssets(pf.assetDirFs)) {
    snprintf(out, cap, "%s", pf.assetDirFs);
    return;
  }
  if (wantPet != 0 && outMissing) *outMissing = true;  // 非默认宠物缺资产才提示
  snprintf(out, cap, "%s", pet::profile(0).assetDirFs);
}

// 当前真正在跑的宠物：按 nva 根目录反查 profile，不再写死路径。
inline uint8_t activeAudioPet() {
  const char* root = nvaRootDir();
  for (uint8_t i = 1; i < pet::kCount; i++) {
    const pet::Profile& pf = pet::kProfiles[i];
    if (strcmp(root, pf.assetDirFs) == 0 || strcmp(root, pf.assetDirSd) == 0) {
      return i;
    }
  }
  return 0;
}

}  // namespace app
