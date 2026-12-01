// 布局仲裁：把截图浮层（决策条 / 尺寸标签 / 长截图预览）摆进
// 锚定屏工作区（DIP 坐标，已扣任务栏）。纯函数、无 OS 头、无全局状态。
//
// 算法逐条对应产品原型 docs/XCap-原型-v2-2026-11-29.html（2026-12 修订）：
//   placeDecision   L2045-L2070  决策条 下方 8 → 上方 8 → 选区内右下内缩 10；
//                                预览占住上/下某一侧时，条只能去另一侧
//   paintMask       L1681-L1692  尺寸标签 选区上方 6 → 贴顶内移 → 整屏移入内部并左移
//   lfPlace         L2090-L2120  预览 右 → 左 → 上 → 下 → 全屏内嵌
//                                档位判定用「宽度缩到 1/3 的首帧尺寸」：左右看宽、上下看高
//   lfLayout        L2122-L2148  缩放比 = min(1/3, 可用高 / 已拼总高)，撞边锁高、等比收窄
//   内嵌档（C-60） 吸顶采集区右上角，初始宽 × 1/4，拼接高到采集区高 1/2 后等比缩小
//   P11 规格        L1613-L1615  预览宽 = 采集区 × 1/3 起；上方 8 / 下方 4，右对齐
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
  SizeD decisionBar;                      // 决策条实测尺寸（随「长截图」标识变化）
  SizeD sizeTag;                          // 尺寸标签实测宽度（高度固定 tok::kSizeTagH）
  int frameCount = 0;                     // 已拼接帧数（不含首帧）
  // 已拼内容总高（DIP）。长截图里真实累计高与「选区高×帧数」并不相等（重叠、粘性头都会少算），
  // 预览按它等比缩放；传 0 表示没有真实值，退回用 frameCount 估算
  double contentHeight = 0.0;
  bool longMode = false;                  // 是否处于长截图
  bool selectionIsFullScreen = false;     // 整屏选中（调用方按"选区≈整屏"判定后传入）
};

struct LayoutOutput {
  PointD decisionPos;
  enum class DBPlace { Below, Above, Inside };
  DBPlace dbPlace = DBPlace::Below;

  PointD previewPos;
  // 右 / 左 / 上 / 下 / 全屏内嵌
  enum class PVPlace { Right, Left, Top, Bottom, Inside };
  PVPlace pvPlace = PVPlace::Right;

  PointD sizeTagPos;

  double previewWidth = 0.0;   // 预览窗口宽（DIP）
  double previewHeight = 0.0;  // 预览窗口高（DIP）
  double previewScale = 0.0;   // 预览宽 / 采集区宽（画缩略图与蓝框用）
  double previewSelBox = 0.0;  // 蓝框高 = 采集区高 × previewScale
};

// 严格按降级顺序求解，不做任何 OS 查询；同一输入必然得到同一输出。
LayoutOutput Solve(const LayoutInput& in);

}  // namespace xcap
