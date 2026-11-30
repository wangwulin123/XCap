// 布局仲裁实现：纯函数，逐条对应原型（行号见 LayoutArbiter.h 顶部索引）。
#include "LayoutArbiter.h"

#include <algorithm>

namespace xcap {
namespace {

double RectRight(const RectD& r) { return r.x + r.w; }
double RectBottom(const RectD& r) { return r.y + r.h; }

// 尺寸标签贴顶时改画在选区内部：距选区上边 8（原型 L1689 的 rect.y + 8 内缩值）
constexpr double kSizeTagInsideGap = tok::kPreviewSafe;

bool Overlaps(const RectD& a, const RectD& b) {
  // 半开区间：仅共边不算重叠
  return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
}

RectD MakeRect(PointD pos, SizeD size) { return RectD{pos.x, pos.y, size.w, size.h}; }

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
  // 决策条是最高优先级浮层：胶囊与预览条都以它为必须避让的障碍
  const RectD dbRect = MakeRect(out.decisionPos, SizeD{dbW, dbH});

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

  // ---------------- 状态胶囊（原型 .lf-tip L1450-L1452 + setLFState L1990-L1993）---------------
  // 高 28、距采集区顶 14、水平居中；位置冲突时改贴决策条的对侧（P11 L1496）。
  const double pillW = in.statePill.w > 0.0 ? in.statePill.w : 0.0;
  const double pillH = in.statePill.h > 0.0 ? in.statePill.h : tok::kPillH;
  const double pillX = FitStart(in.sel.x + in.sel.w / 2.0 - pillW / 2.0, workL, workR, pillW);
  const double pillTopInside = in.sel.y + tok::kPillTopOffset;
  const double pillTopOutside = in.sel.y - pillH - tok::kPillTopOffset;
  const double pillBottomInside = selBottom - pillH - tok::kPillTopOffset;
  const double pillBottomOutside = selBottom + tok::kPillTopOffset;
  // 决策条在选区上方 → 胶囊优先贴下侧（对侧）；否则优先贴上侧。
  // 同侧仍冲突时依次退到外侧、再退到对侧外侧，保证不压住决策条按钮。
  const double belowFirst[4] = {pillTopInside, pillTopOutside, pillBottomInside, pillBottomOutside};
  const double aboveFirst[4] = {pillBottomInside, pillBottomOutside, pillTopInside, pillTopOutside};
  const double* pillOrder = out.dbPlace == LayoutOutput::DBPlace::Above ? aboveFirst : belowFirst;

  double pillY = pillTopInside;
  bool pillPlaced = false;
  for (int i = 0; i < 4 && !pillPlaced; ++i) {
    const double candidate = FitStart(pillOrder[i], workT, workB, pillH);
    if (!Overlaps(MakeRect(PointD{pillX, candidate}, SizeD{pillW, pillH}), dbRect)) {
      pillY = candidate;
      pillPlaced = true;
    }
  }
  if (!pillPlaced) {
    pillY = FitStart(pillTopInside, workT, workB, pillH);
  }
  out.pillPos = PointD{pillX, pillY};
  const RectD pillRect = MakeRect(out.pillPos, SizeD{pillW, pillH});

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

  const double topLo = workT + tok::kPreviewSafe;
  const double topHi = workB - tok::kPreviewSafe;
  // 低优先级让位：候选位置只要压到决策条或胶囊，就继续往下一档降级
  const auto blocked = [&](const RectD& rect) {
    return Overlaps(rect, dbRect) || Overlaps(rect, pillRect);
  };

  double pvX = 0.0;
  double pvY = 0.0;
  bool placed = false;

  if (selRight + tok::kPreviewGap + pw <= workR - tok::kPreviewSafe) {
    // 档 1：选区右侧 8（原型 L1949）
    const double y = FitStart(in.sel.y, topLo, topHi, ph);
    const PointD pos{selRight + tok::kPreviewGap, y};
    if (!blocked(MakeRect(pos, SizeD{pw, ph}))) {
      out.pvPlace = LayoutOutput::PVPlace::Right;
      pvX = pos.x;
      pvY = pos.y;
      placed = true;
    }
  }

  if (!placed && in.sel.x - tok::kPreviewGap - pw >= workL + tok::kPreviewSafe) {
    // 档 2：选区左侧 8（原型 L1950）
    const double y = FitStart(in.sel.y, topLo, topHi, ph);
    const PointD pos{in.sel.x - tok::kPreviewGap - pw, y};
    if (!blocked(MakeRect(pos, SizeD{pw, ph}))) {
      out.pvPlace = LayoutOutput::PVPlace::Left;
      pvX = pos.x;
      pvY = pos.y;
      placed = true;
    }
  }

  if (!placed && in.sel.w >= pw + 2.0 * tok::kPreviewSafe && in.sel.h >= ph + tok::kPreviewSafe) {
    // 档 3：采集区内右上内缩 8（原型 L1952-L1954）
    const PointD pos{FitStart(selRight - pw - tok::kPreviewSafe, workL, workR, pw),
                     FitStart(in.sel.y + tok::kPreviewSafe, topLo, topHi, ph)};
    if (!blocked(MakeRect(pos, SizeD{pw, ph}))) {
      out.pvPlace = LayoutOutput::PVPlace::Inside;
      pvX = pos.x;
      pvY = pos.y;
      placed = true;
    }
  }

  if (!placed) {
    // 档 4：迷你徽标 32×32（P11 L1475）。按"采集区四角 → 工作区四角"顺序取第一个不冲突的位置。
    out.pvPlace = LayoutOutput::PVPlace::Mini;
    ph = tok::kPreviewMiniBadge;
    const double inset = tok::kPreviewSafe;
    const PointD corners[8] = {
        PointD{selRight - ph - inset, in.sel.y + inset},              // 采集区右上（默认降级位）
        PointD{in.sel.x + inset, in.sel.y + inset},                    // 采集区左上
        PointD{selRight - ph - inset, selBottom - ph - inset},         // 采集区右下
        PointD{in.sel.x + inset, selBottom - ph - inset},              // 采集区左下
        PointD{workR - ph - inset, workB - ph - inset},                // 工作区右下
        PointD{workR - ph - inset, workT + inset},                     // 工作区右上
        PointD{workL + inset, workB - ph - inset},                     // 工作区左下
        PointD{workL + inset, workT + inset},                          // 工作区左上
    };
    for (const PointD& corner : corners) {
      const PointD pos{FitStart(corner.x, workL, workR, ph), FitStart(corner.y, workT, workB, ph)};
      if (!blocked(MakeRect(pos, SizeD{ph, ph}))) {
        pvX = pos.x;
        pvY = pos.y;
        placed = true;
        break;
      }
    }
    if (!placed) {
      // 极端退化输入（浮层把工作区占满）下的兜底：贴工作区右下，仍保证不被裁切
      pvX = FitStart(workR - ph - inset, workL, workR, ph);
      pvY = FitStart(workB - ph - inset, workT, workB, ph);
    }
  }

  out.previewPos = PointD{pvX, pvY};
  out.previewHeight = ph;

  return out;
}

}  // namespace xcap
