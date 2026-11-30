#include "SelectionEditing.h"

#include <algorithm>

namespace xcap {
namespace {

int ClampTo(int value, int lo, int hi) { return value < lo ? lo : (value > hi ? hi : value); }

}  // namespace

SelectionZone SelectionZoneAt(const Rect& selection, Point position, int tolerancePx) {
  if (selection.Empty()) {
    return SelectionZone::Outside;
  }
  const int tol = std::max(0, tolerancePx);
  const int left = selection.x;
  const int top = selection.y;
  const int right = selection.Right();
  const int bottom = selection.Bottom();

  // 容差带以外既不可能是内部，也不可能是边框
  if (position.x < left - tol || position.x > right + tol || position.y < top - tol ||
      position.y > bottom + tol) {
    return SelectionZone::Outside;
  }

  const bool nearLeft = position.x <= left + tol;
  const bool nearRight = position.x >= right - tol;
  const bool nearTop = position.y <= top + tol;
  const bool nearBottom = position.y >= bottom - tol;

  // 角优先：两个方向同时进入容差带
  if (nearTop && nearLeft) {
    return SelectionZone::TopLeft;
  }
  if (nearTop && nearRight) {
    return SelectionZone::TopRight;
  }
  if (nearBottom && nearLeft) {
    return SelectionZone::BottomLeft;
  }
  if (nearBottom && nearRight) {
    return SelectionZone::BottomRight;
  }
  if (nearLeft) {
    return SelectionZone::Left;
  }
  if (nearRight) {
    return SelectionZone::Right;
  }
  if (nearTop) {
    return SelectionZone::Top;
  }
  if (nearBottom) {
    return SelectionZone::Bottom;
  }
  if (selection.Contains(position)) {
    return SelectionZone::Inside;
  }
  return SelectionZone::Outside;
}

Rect ResizeSelection(const Rect& original, SelectionZone zone, Point current, const Rect& bounds,
                     int minSizePx) {
  if (original.Empty()) {
    return original;
  }
  const int minSize = std::max(1, minSizePx);

  int left = original.x;
  int top = original.y;
  int right = original.Right();
  int bottom = original.Bottom();

  switch (zone) {
    case SelectionZone::Left:
    case SelectionZone::TopLeft:
    case SelectionZone::BottomLeft:
      left = current.x;
      break;
    default:
      break;
  }
  switch (zone) {
    case SelectionZone::Right:
    case SelectionZone::TopRight:
    case SelectionZone::BottomRight:
      right = current.x;
      break;
    default:
      break;
  }
  switch (zone) {
    case SelectionZone::Top:
    case SelectionZone::TopLeft:
    case SelectionZone::TopRight:
      top = current.y;
      break;
    default:
      break;
  }
  switch (zone) {
    case SelectionZone::Bottom:
    case SelectionZone::BottomLeft:
    case SelectionZone::BottomRight:
      bottom = current.y;
      break;
    default:
      break;
  }

  // 先夹屏内，再保证最小尺寸：顺序不能反，否则拖过对边时会出现反向矩形
  if (!bounds.Empty()) {
    left = ClampTo(left, bounds.x, right - minSize);
    top = ClampTo(top, bounds.y, bottom - minSize);
    right = ClampTo(right, left + minSize, bounds.Right());
    bottom = ClampTo(bottom, top + minSize, bounds.Bottom());
  } else {
    left = std::min(left, right - minSize);
    top = std::min(top, bottom - minSize);
    right = std::max(right, left + minSize);
    bottom = std::max(bottom, top + minSize);
  }

  return Rect{left, top, right - left, bottom - top};
}

}  // namespace xcap
