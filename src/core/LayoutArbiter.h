// 布局仲裁：把截图浮层（决策条 / 尺寸标签 / 长截图预览条 / 状态胶囊）摆进
// 锚定屏工作区（DIP 坐标，已扣任务栏）。纯函数、无 OS 头、无全局状态。
//
// 算法逐条对应产品原型 docs/XCap-原型-v2-2026-11-29.html：
//   placeDecision   L1899-L1926  决策条 下方 8 → 上方 8 → 选区内右下内缩 10
//   paintMask       L1681-L1692  尺寸标签 选区上方 6 → 贴顶内移 → 整屏移入内部并左移
//   lfBoxHeight     L1932-L1937  预览条高度 90 + 帧数 × 16，上限＝采集区高
//   placeLFPreview  L1938-L1960  预览条 右 8 → 左 8 → 采集区内右上内缩 8 → 迷你徽标
//   P11 降级与仲裁  L1494-L1498  优先级 决策条 > 状态胶囊 > 预览条
#pragma once

#include "DesignTokens.h"

namespace xcap {

// 布局几何一律用 double（DIP）：多级降级会连续做加减与夹紧，用整数会累积舍入误差；
// 只在渲染前一次性 RoundToPx 转到物理像素。
struct RectD {
  double x = 0.0;
  double y = 0.0;
  double w = 0.0;
  double h = 0.0;
};

struct SizeD {
  double w = 0.0;
  double h = 0.0;
};

struct PointD {
  double x = 0.0;
  double y = 0.0;
};

struct LayoutInput {
  RectD sel;                              // 锚定屏 DIP 内的选区矩形（长截图里即采集区）
  RectD workArea;                         // 锚定屏工作区（DIP，已扣任务栏）
  SizeD decisionBar;                      // 决策条实测尺寸（随"长截图中"标识变化）
  SizeD preview;                          // 预览条实测尺寸（高度另由帧数推导，见 previewHeight）
  SizeD sizeTag;                          // 尺寸标签实测宽度（高度固定 tok::kSizeTagH）
  SizeD statePill;                        // 状态胶囊实测尺寸
  int frameCount = 0;                      // 长截图帧数（决定预览条高度）
  bool longMode = false;                   // 是否处于长截图
  bool selectionIsFullScreen = false;      // 整屏选中（调用方按"选区≈整屏"判定后传入）
};

struct LayoutOutput {
  PointD decisionPos;
  enum class DBPlace { Below, Above, Inside };
  DBPlace dbPlace = DBPlace::Below;

  PointD previewPos;
  enum class PVPlace { Right, Left, Inside, Mini };
  PVPlace pvPlace = PVPlace::Right;

  PointD pillPos;
  PointD sizeTagPos;

  double previewHeight = 0.0;  // 预览条最终高度（含帧数与上限夹紧；迷你徽标态为 32）
};

// 严格按降级顺序求解，不做任何 OS 查询；同一输入必然得到同一输出。
LayoutOutput Solve(const LayoutInput& in);

}  // namespace xcap
