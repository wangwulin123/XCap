#include "geometry.h"

#include <algorithm>

namespace xcap {

Rect Rect::FromPoints(Point a, Point b) {
  Rect rect;
  rect.x = std::min(a.x, b.x);
  rect.y = std::min(a.y, b.y);
  rect.w = std::max(a.x, b.x) - rect.x;
  rect.h = std::max(a.y, b.y) - rect.y;
  return rect;
}

}  // namespace xcap
