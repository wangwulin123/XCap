#include "ScrollPolicy.h"

#include <algorithm>

namespace xcap {

void NoteWheel(ScrollGate& gate, int delta, long long nowMs, const ScrollPolicy& policy) {
  gate.pendingDelta += delta;
  gate.lastWheelMs = nowMs;
  // 每次滚轮都重新给足补抓机会：目标重绘慢、或停手后仍有平滑滚动时，靠这几次补抓把最后一段补进长图
  gate.capturesLeft = std::max(gate.capturesLeft, std::max(1, policy.settleCaptures));
}

bool ShouldCapture(const ScrollGate& gate, long long nowMs, const ScrollPolicy& policy) {
  // 有待处理增量，或者本次滚动还有补抓机会（上一次抓可能抓在重绘之前）
  if (gate.pendingDelta == 0 && gate.capturesLeft <= 0) {
    return false;
  }
  // 每次滚轮后等 settleMs，让目标窗口把新内容重绘出来（不是等用户停手）
  if (gate.lastWheelMs >= 0 && nowMs - gate.lastWheelMs < policy.settleMs) {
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
  if (gate.capturesLeft > 0) {
    --gate.capturesLeft;
  }
  return delta;
}

void MarkCaptured(ScrollGate& gate, long long nowMs) {
  gate.lastCaptureMs = nowMs;
  gate.pendingDelta = 0;
  gate.capturesLeft = 0;
}

void ResetScrollGate(ScrollGate& gate) { gate = ScrollGate{}; }

}  // namespace xcap
