// DPI 换算：物理像素虚拟桌面坐标 ↔ 锚定屏内 DIP 坐标（实施计划 D5 / T1.1a）
#pragma once

#include "geometry.h"
#include "session.h"

namespace xcap {

struct PointF {
  float x = 0.f;
  float y = 0.f;
};

struct RectF {
  float x = 0.f;
  float y = 0.f;
  float w = 0.f;
  float h = 0.f;
};

// 物理像素 → 该显示器内的 DIP（原点为显示器左上角）
PointF PhysicalToDip(Point physical, const MonitorInfo& monitor);
// 该显示器内的 DIP → 物理像素（四舍五入，负值远离零）
Point DipToPhysical(PointF dip, const MonitorInfo& monitor);

RectF PhysicalToDip(const Rect& physical, const MonitorInfo& monitor);
Rect DipToPhysical(const RectF& dip, const MonitorInfo& monitor);

}  // namespace xcap
