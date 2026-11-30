#include "WindowCandidates.h"

namespace xcap {
namespace {

// 硬排除：这些窗口在任何情况下都不该被悬停命中
bool IsBlocked(const WindowCandidate& window) {
  return window.rect.Empty() || !window.visible || window.minimized || window.cloaked ||
         window.ownWindow || window.noActivate || window.clickThrough;
}

// a 是否压在 b 之上：先比层级（置顶层永远高于普通层），同层再比 Z 序。
// 任务栏按置顶层处理：遮罩显示期间系统会把它降到普通窗口之下，但它对用户仍是置顶可见的。
bool IsAbove(const WindowCandidate& a, const WindowCandidate& b) {
  const bool aTop = a.topmost || a.taskbar;
  const bool bTop = b.topmost || b.taskbar;
  if (aTop != bTop) {
    return aTop;
  }
  return a.zOrder > b.zOrder;
}

}  // namespace

int PickWindowCandidate(const std::vector<WindowCandidate>& candidates, Point point) {
  int bestIndex = -1;
  int toolIndex = -1;
  int toolHits = 0;

  for (size_t i = 0; i < candidates.size(); ++i) {
    const WindowCandidate& window = candidates[i];
    if (IsBlocked(window) || !window.rect.Contains(point)) {
      continue;
    }
    if (window.toolWindow && !window.taskbar) {
      // 工具窗只记下命中的最高层，是否兜底等普通窗口全部判完再定
      if (toolHits == 0 || window.zOrder > candidates[static_cast<size_t>(toolIndex)].zOrder) {
        toolIndex = static_cast<int>(i);
      }
      ++toolHits;
      continue;
    }
    if (bestIndex < 0 || IsAbove(window, candidates[static_cast<size_t>(bestIndex)])) {
      bestIndex = static_cast<int>(i);
    }
  }

  if (bestIndex >= 0) {
    return bestIndex;
  }
  // 没有普通窗口命中：唯一一个工具窗兜底，多个工具窗视为无法判定
  return toolHits == 1 ? toolIndex : -1;
}

}  // namespace xcap
