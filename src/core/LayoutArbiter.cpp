// 布局仲裁实现：纯函数，逐条对应原型（行号见 LayoutArbiter.h 顶部索引）。
#include "LayoutArbiter.h"

#include <algorithm>
#include <cmath>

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

struct PreviewLayout {
  LayoutOutput::PVPlace place = LayoutOutput::PVPlace::Right;
  double x = 0.0;
  double y = 0.0;
  double w = 0.0;
  double h = 0.0;
  double scale = 0.0;
  double selBox = 0.0;
};

// 长截图预览（原型 lfPlace / lfLayout）：右 → 左 → 上 → 下 → 全屏内嵌。
// 左右档把整个工作区高度当额度，因此能顶到上下边缘；撞边后锁高、只等比收窄宽度。
PreviewLayout SolvePreview(const LayoutInput& in, double workL, double workT, double workR,
                           double workB, double dbH) {
  PreviewLayout out;
  if (in.sel.w <= 0.0 || in.sel.h <= 0.0) {
    return out;
  }
  const double selRight = RectRight(in.sel);
  const double selBottom = RectBottom(in.sel);
  const double edge = tok::kPreviewEdge;
  const double gap = tok::kPreviewGap;
  const double gapBottom = tok::kPreviewGapBottom;

  const double wantW = in.sel.w * tok::kPreviewRatio;
  // 档位判定只看「宽度缩到 1/3 时的首帧尺寸」：左右看宽度、上下看对应高度，
  // 不能用当前已拼总高，否则内容越长判定结果会变、预览会来回跳档
  const double wantH = in.sel.h * tok::kPreviewRatio;
  // 真实累计高优先：拼接会因重叠/粘性头而短于「选区高×帧数」，
  // 按帧数估算会把缩略图纵向拉长，蓝框比例也跟着失真
  const double contentH =
      in.contentHeight > 0.0 ? in.contentHeight
                             : in.sel.h * static_cast<double>(std::max(0, in.frameCount) + 1);
  const double fullH = (workB - edge) - (workT + edge);
  const double rightSpace = (workR - edge) - (selRight + gap);
  const double leftSpace = (in.sel.x - gap) - (workL + edge);
  const double aboveSpace = (in.sel.y - gap) - (workT + edge);
  const double belowSpace = (workB - edge) - (selBottom + gapBottom);

  double maxH = 0.0;
  double initialRatio = tok::kPreviewRatio;
  if (rightSpace >= wantW) {
    out.place = LayoutOutput::PVPlace::Right;
    maxH = fullH;
  } else if (leftSpace >= wantW) {
    out.place = LayoutOutput::PVPlace::Left;
    maxH = fullH;
  } else if (aboveSpace >= wantH) {
    out.place = LayoutOutput::PVPlace::Top;
    maxH = aboveSpace;
  } else if (belowSpace >= wantH) {
    // 决策条会被强制翻到选区上方，下方无需再给它留空，间隔只留 4
    out.place = LayoutOutput::PVPlace::Bottom;
    maxH = belowSpace;
  } else {
    // 四向都放不下：吸顶采集区右上角；初始宽更窄（× 1/4），
    // 拼接高到采集区高 1/2 后锁高、宽高等比缩小，避免压掉太多采集内容。
    // 内嵌决策条落在右下角，高度也不能越过它的上沿（PRD：浮层不得重叠）
    out.place = LayoutOutput::PVPlace::Inside;
    initialRatio = tok::kPreviewInsideRatio;
    const double aboveBar = in.sel.h - dbH - tok::kDecisionInset - tok::kPreviewGap;
    maxH = std::max(0.0, std::min(in.sel.h * tok::kPreviewInsideMaxHeightRatio, aboveBar));
  }

  // 缩放比：内容越长越先撞到可用高度，此时高度封顶、宽度等比收窄
  out.scale = std::min<double>(initialRatio, maxH / std::max(1.0, contentH));
  out.w = std::max<double>(tok::kPreviewMinW, std::round(in.sel.w * out.scale));
  out.h = std::max<double>(16.0, std::min<double>(std::round(contentH * out.scale), maxH));
  out.selBox = std::max<double>(tok::kSelBoxMinH, std::round(in.sel.h * out.scale));

  const double waist = in.sel.y + in.sel.h / 2.0;
  const double topLo = workT + edge;
  const double topHi = workB - edge;
  switch (out.place) {
    case LayoutOutput::PVPlace::Right:
      out.x = selRight + gap;
      out.y = std::round(Clamp(waist - out.h / 2.0, topLo, std::max(topLo, topHi - out.h)));
      break;
    case LayoutOutput::PVPlace::Left:
      out.x = in.sel.x - gap - out.w;
      out.y = std::round(Clamp(waist - out.h / 2.0, topLo, std::max(topLo, topHi - out.h)));
      break;
    case LayoutOutput::PVPlace::Top:
      out.x = selRight - out.w;
      out.y = in.sel.y - gap - out.h;
      break;
    case LayoutOutput::PVPlace::Bottom:
      out.x = selRight - out.w;
      out.y = selBottom + gapBottom;
      break;
    case LayoutOutput::PVPlace::Inside:
    default:
      out.x = selRight - out.w - gap;
      out.y = in.sel.y + gap;
      break;
  }
  return out;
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

  // ---------------- 长截图预览（先定位：决策条要跟着避让）----------------
  PreviewLayout preview;
  if (in.longMode) {
    preview = SolvePreview(in, workL, workT, workR, workB, dbH);
    out.previewPos = PointD{preview.x, preview.y};
    out.pvPlace = preview.place;
    out.previewWidth = preview.w;
    out.previewHeight = preview.h;
    out.previewScale = preview.scale;
    out.previewSelBox = preview.selBox;
  }

  // ---------------- 决策条（原型 L2045-L2070）----------------
  // 水平：右对齐选区右边缘，再夹进工作区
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
  const bool belowOK = below + dbH <= workB;
  const bool aboveOK = above >= workT + safe;

  // 预览占住采集区上方 → 条只能去下方；占住下方 → 条只能去上方；对侧放不下才落入选区内
  const bool previewOnTop = in.longMode && out.pvPlace == LayoutOutput::PVPlace::Top;
  const bool previewOnBottom = in.longMode && out.pvPlace == LayoutOutput::PVPlace::Bottom;

  double left = alignRight(selRight);
  double top = below;
  // 档 3：落入选区内部右下、内缩 10（原型 placeDecision 的 else 分支）
  const auto placeInside = [&]() {
    out.dbPlace = LayoutOutput::DBPlace::Inside;
    top = FitStart(std::max(in.sel.y + tok::kDecisionInset, selBottom - dbH - tok::kDecisionInset),
                   workT, workB, dbH);
    left = alignRight(selRight - tok::kDecisionInset);
    if (left + dbW > selRight) {
      left = std::max(in.sel.x, selRight - dbW);
    }
  };

  // 避让只看预览在上/下两档（原型 placeDecision 的 avoid 参数只有这两种取值）
  if (previewOnTop && belowOK) {
    out.dbPlace = LayoutOutput::DBPlace::Below;
  } else if (previewOnBottom && aboveOK) {
    out.dbPlace = LayoutOutput::DBPlace::Above;
    top = above;
  } else if (!previewOnTop && !previewOnBottom && belowOK) {
    // 档 1：选区下方 8，恰好放下也算放下
    out.dbPlace = LayoutOutput::DBPlace::Below;
  } else if (!previewOnTop && !previewOnBottom && aboveOK) {
    // 档 2：选区上方 8，留出 kSafe 顶部安全边
    out.dbPlace = LayoutOutput::DBPlace::Above;
    top = above;
  } else {
    placeInside();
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

  return out;
}

}  // namespace xcap
