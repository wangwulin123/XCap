#include "WindowCandidates.h"

namespace xcap {
namespace {

// 硬排除：这些窗口在任何情况下都不该被悬停命中
bool IsBlocked(const WindowCandidate& window) {
  return window.rect.Empty() || !window.visible || window.minimized || window.cloaked ||
         window.ownWindow || window.noActivate || window.clickThrough;
}

}  // namespace

int PickWindowCandidate(const std::vector<WindowCandidate>& candidates, Point point) {
  int bestIndex = -1;
  int bestZOrder = 0;
  int toolIndex = -1;
  int toolHits = 0;

  for (size_t i = 0; i < candidates.size(); ++i) {
    const WindowCandidate& window = candidates[i];
    if (IsBlocked(window) || !window.rect.Contains(point)) {
      continue;
    }
    if (window.toolWindow) {
      // 工具窗只记下命中的最高层，是否兜底等普通窗口全部判完再定
      if (toolHits == 0 || window.zOrder > candidates[static_cast<size_t>(toolIndex)].zOrder) {
        toolIndex = static_cast<int>(i);
      }
      ++toolHits;
      continue;
    }
    if (bestIndex < 0 || window.zOrder > bestZOrder) {
      bestIndex = static_cast<int>(i);
      bestZOrder = window.zOrder;
    }
  }

  if (bestIndex >= 0) {
    return bestIndex;
  }
  // 没有普通窗口命中：唯一一个工具窗兜底，多个工具窗视为无法判定
  return toolHits == 1 ? toolIndex : -1;
}

}  // namespace xcap
