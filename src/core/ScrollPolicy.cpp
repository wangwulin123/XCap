#include "ScrollPolicy.h"

namespace xcap {

void NoteWheel(ScrollGate& gate, int delta, long long nowMs) {
  gate.pendingDelta += delta;
  gate.lastWheelMs = nowMs;
}

bool ShouldCapture(const ScrollGate& gate, long long nowMs, const ScrollPolicy& policy) {
  if (gate.pendingDelta == 0) {
    return false;
  }
  // 去抖：滚动停止后等 debounceMs，避免抓到大半重绘的帧
  if (gate.lastWheelMs >= 0 && nowMs - gate.lastWheelMs < policy.debounceMs) {
    return false;
  }
  // 节流：两帧之间至少间隔 minFrameIntervalMs（默认 100ms → 10 帧/秒）
  if (gate.lastCaptureMs >= 0 && nowMs - gate.lastCaptureMs < policy.minFrameIntervalMs) {
    return false;
  }
  return true;
}

int TakeCapture(ScrollGate& gate, long long nowMs) {
  if (!ShouldCapture(gate, nowMs)) {
    return 0;
  }
  const int delta = gate.pendingDelta;
  gate.pendingDelta = 0;
  gate.capturedDelta += delta;
  gate.lastCaptureMs = nowMs;
  return delta;
}

void MarkCaptured(ScrollGate& gate, long long nowMs) {
  gate.lastCaptureMs = nowMs;
  gate.pendingDelta = 0;
}

void ResetScrollGate(ScrollGate& gate) { gate = ScrollGate{}; }

}  // namespace xcap
