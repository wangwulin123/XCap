// 抓屏路由：1.0 只有 GDI；保留抽象，若 T1.1 门禁不达标可在此加 DXGI（实施计划 D2/§9）
#pragma once

#include <memory>

#include "IScreenCapture.h"

namespace xcap {

class CaptureRouter {
 public:
  CaptureRouter();
  ~CaptureRouter();

  IScreenCapture& capture();
  const char* backendName() const;

 private:
  std::unique_ptr<IScreenCapture> capture_;
};

}  // namespace xcap

