// GDI 抓屏实现（实施计划 D2：主路径 GDI BitBlt(CAPTUREBLT)）
#pragma once

#include "IScreenCapture.h"

namespace xcap {

class GdiCapture : public IScreenCapture {
 public:
  GdiCapture() = default;
  ~GdiCapture() override = default;

  Result<CapturedScreen> CaptureRect(const Rect& physicalRect) override;
  Result<CapturedScreen> CaptureScreen(const Rect& monitorPhysicalBounds) override;
};

}  // namespace xcap

