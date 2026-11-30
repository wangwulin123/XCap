#include "capture/CaptureRouter.h"

#include "capture/GdiCapture.h"

namespace xcap {

CaptureRouter::CaptureRouter() : capture_(std::make_unique<GdiCapture>()) {}

CaptureRouter::~CaptureRouter() = default;

IScreenCapture& CaptureRouter::capture() { return *capture_; }

const char* CaptureRouter::backendName() const { return "gdi"; }

}  // namespace xcap
