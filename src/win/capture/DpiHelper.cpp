#include "capture/DpiHelper.h"

namespace xcap {
namespace {

int RoundHalfAwayFromZero(float value) {
  return static_cast<int>(value >= 0.f ? value + 0.5f : value - 0.5f);
}

}  // namespace

PointF PhysicalToDip(Point physical, const MonitorInfo& monitor) {
  const float scale = monitor.scale > 0.f ? monitor.scale : 1.f;
  PointF dip;
  dip.x = static_cast<float>(physical.x - monitor.physicalBounds.x) / scale;
  dip.y = static_cast<float>(physical.y - monitor.physicalBounds.y) / scale;
  return dip;
}

Point DipToPhysical(PointF dip, const MonitorInfo& monitor) {
  const float scale = monitor.scale > 0.f ? monitor.scale : 1.f;
  Point physical;
  physical.x = monitor.physicalBounds.x + RoundHalfAwayFromZero(dip.x * scale);
  physical.y = monitor.physicalBounds.y + RoundHalfAwayFromZero(dip.y * scale);
  return physical;
}

RectF PhysicalToDip(const Rect& physical, const MonitorInfo& monitor) {
  const PointF topLeft = PhysicalToDip(Point{physical.x, physical.y}, monitor);
  const PointF bottomRight = PhysicalToDip(Point{physical.Right(), physical.Bottom()}, monitor);
  RectF dip;
  dip.x = topLeft.x;
  dip.y = topLeft.y;
  dip.w = bottomRight.x - topLeft.x;
  dip.h = bottomRight.y - topLeft.y;
  return dip;
}

Rect DipToPhysical(const RectF& dip, const MonitorInfo& monitor) {
  const Point topLeft = DipToPhysical(PointF{dip.x, dip.y}, monitor);
  const Point bottomRight = DipToPhysical(PointF{dip.x + dip.w, dip.y + dip.h}, monitor);
  Rect physical;
  physical.x = topLeft.x;
  physical.y = topLeft.y;
  physical.w = bottomRight.x - topLeft.x;
  physical.h = bottomRight.y - topLeft.y;
  return physical;
}

}  // namespace xcap
