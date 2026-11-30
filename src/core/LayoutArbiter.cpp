// 布局仲裁实现：纯函数，逐条对应原型（行号见 LayoutArbiter.h 顶部索引）。
#include "LayoutArbiter.h"

#include <algorithm>

namespace xcap {
namespace {

double RectRight(const RectD& r) { return r.x + r.w; }
double RectBottom(const RectD& r) { return r.y + r.h; }

// 尺寸标签贴顶时改画在选区内部：距选区上边 8（原型 L1689 的 rect.y + 8 内缩值）
constexpr double kSizeTagInsideGap = tok::kPreviewSafe;

double Clamp(double value, double lo, double hi) {
  return value < lo ? lo : (value > hi ? hi : value);
}

// 在 [lo, hi] 区间内放 size 大小的块：优先 prefer，越界则夹紧；
// 区间本身装不下时贴 lo（调用方保证浮层尺寸不超过工作区）。
double FitStart(double prefer, double lo, double hi, double size) {
  if (hi - lo < size) {
    return lo;
  }
  return Clamp(prefer, lo, hi - size);
}

}  // namespace

LayoutOutput Solve(const LayoutInput& in) {
  LayoutOutput out;

  const double workL = in.workArea.x;
  const double workT = in.workArea.y;
  const double workR = RectRight(in.workArea);
  const double workB = RectBottom(in.workArea);
  const double safe = tok::kSafe;

  // 尺寸一律由调用方实测传入；非正值按 0 处理，不做魔法兜底（宽度 0 时退化为贴右边缘）。
  const double dbW = in.decisionBar.w > 0.0 ? in.decisionBar.w : 0.0;
  const double dbH = in.decisionBar.h > 0.0 ? in.decisionBar.h : tok::kDecisionH;

  // 水平：右对齐选区右边缘，再夹进工作区（原型 L1906-L1908 的 minL / maxL）
  const double minL = workL + safe;
  const double maxL = workR - safe - dbW;
  const auto alignRight = [&](double rightEdge) {
    const double left = std::min(std::max(rightEdge - dbW, minL), std::max(minL, maxL));
    return Clamp(left, workL, std::max(workL, workR - dbW));
  };

  const double selRight = RectRight(in.sel);
  const double selBottom = RectBottom(in.sel);
  const double below = selBottom + tok::kDecisionGap;
  const double above = in.sel.y - tok::kDecisionGap - dbH;

  double left = alignRight(selRight);
  double top = below;

  if (below + dbH <= workB) {
    // 档 1：选区下方 8，恰好放下也算放下（原型 L1913）
    out.dbPlace = LayoutOutput::DBPlace::Below;
  } else if (above >= workT + safe) {
    // 档 2：选区上方 8，留出 kSafe 顶部安全边（原型 L1914）
    out.dbPlace = LayoutOutput::DBPlace::Above;
    top = above;
  } else {
    // 档 3：落入选区内部右下、内缩 10（原型 L1916-L1920）
    out.dbPlace = LayoutOutput::DBPlace::Inside;
    top = FitStart(std::max(in.sel.y + tok::kDecisionInset, selBottom - dbH - tok::kDecisionInset),
                   workT, workB, dbH);
    left = alignRight(selRight - tok::kDecisionInset);
    if (left + dbW > selRight) {
      left = std::max(in.sel.x, selRight - dbW);
    }
  }

  out.decisionPos = PointD{left, top};

  // ---------------- 尺寸标签（原型 L1681-L1692 + P11 L1467）----------------
  const double tagW = in.sizeTag.w > 0.0 ? in.sizeTag.w : 0.0;
  const double tagH = tok::kSizeTagH;
  double tagX = in.sel.x;
  double tagY = in.sel.y - tok::kSizeTagGap - tagH;
  if (in.selectionIsFullScreen) {
    // 整屏选中：移入内部并左移 76，避开左上桌面图标（原型 L1688）
    tagX = in.sel.x + tok::kSizeTagInsideShift;
    tagY = in.sel.y + tok::kDecisionInset;
  } else if (tagY < workT) {
    // 贴顶：改画在选区内部上方（原型 L1689）
    tagY = in.sel.y + kSizeTagInsideGap;
  }
  out.sizeTagPos = PointD{FitStart(tagX, workL, workR, tagW), FitStart(tagY, workT, workB, tagH)};

  // -------------- 长截图预览条（原型 L1932-L1960 + P11 L1468/L1475）--------------
  const double pw = in.preview.w > 0.0 ? in.preview.w : tok::kPreviewW;
  // 高度 = 90 + 帧数 × 16；上限＝采集区高（P11 L1468），同时不超过工作区可用高，保证不被裁切
  double ph = tok::kPreviewBase + static_cast<double>(std::max(0, in.frameCount)) * tok::kPreviewPerFrame;
  if (in.sel.h > 0.0) {
    ph = std::min(ph, in.sel.h);
  }
  const double availableH = workB - workT - 2.0 * tok::kPreviewSafe;
  if (availableH > 0.0) {
    ph = std::min(ph, availableH);
  }

  const double selR = RectRight(in.sel);
  const double topLo = workT + tok::kPreviewSafe;
  const double topHi = workB - tok::kPreviewSafe;
  double pvX = 0.0;
  double pvY = 0.0;

  if (selR + tok::kPreviewGap + pw <= workR - tok::kPreviewSafe) {
    // 档 1：选区右侧 8（原型 L1949）
    out.pvPlace = LayoutOutput::PVPlace::Right;
    pvX = selR + tok::kPreviewGap;
    pvY = FitStart(in.sel.y, topLo, topHi, ph);
  } else if (in.sel.x - tok::kPreviewGap - pw >= workL + tok::kPreviewSafe) {
    // 档 2：选区左侧 8（原型 L1950）
    out.pvPlace = LayoutOutput::PVPlace::Left;
    pvX = in.sel.x - tok::kPreviewGap - pw;
    pvY = FitStart(in.sel.y, topLo, topHi, ph);
  } else if (in.sel.w >= pw + 2.0 * tok::kPreviewSafe && in.sel.h >= ph + tok::kPreviewSafe) {
    // 档 3：采集区内右上内缩 8（原型 L1952-L1954）
    out.pvPlace = LayoutOutput::PVPlace::Inside;
    pvX = selR - pw - tok::kPreviewSafe;
    pvY = FitStart(in.sel.y + tok::kPreviewSafe, topLo, topHi, ph);
  } else {
    // 档 4：迷你徽标 32×32，贴在采集区内右上（P11 L1475）
    out.pvPlace = LayoutOutput::PVPlace::Mini;
    ph = tok::kPreviewMiniBadge;
    pvX = FitStart(selR - ph - tok::kPreviewSafe, workL, workR, ph);
    pvY = FitStart(in.sel.y + tok::kPreviewSafe, workT, workB, ph);
  }

  out.previewPos = PointD{pvX, pvY};
  out.previewHeight = ph;

  return out;
}

}  // namespace xcap
