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

Rect Rect::Intersect(const Rect& other) const {
  if (Empty() || other.Empty()) {
    return Rect{};
  }
  const int left = std::max(x, other.x);
  const int top = std::max(y, other.y);
  const int right = std::min(Right(), other.Right());
  const int bottom = std::min(Bottom(), other.Bottom());
  if (right <= left || bottom <= top) {
    return Rect{};
  }
  return Rect{left, top, right - left, bottom - top};
}

Rect Rect::Union(const Rect& other) const {
  if (Empty()) {
    return other.Empty() ? Rect{} : other;
  }
  if (other.Empty()) {
    return *this;
  }
  const int left = std::min(x, other.x);
  const int top = std::min(y, other.y);
  const int right = std::max(Right(), other.Right());
  const int bottom = std::max(Bottom(), other.Bottom());
  return Rect{left, top, right - left, bottom - top};
}

bool Rect::Contains(Point p) const {
  if (Empty()) {
    return false;
  }
  return p.x >= x && p.y >= y && p.x < Right() && p.y < Bottom();
}

int64_t Rect::Area() const {
  if (Empty()) {
    return 0;
  }
  return static_cast<int64_t>(w) * static_cast<int64_t>(h);
}

}  // namespace xcap
