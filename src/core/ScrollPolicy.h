// 长截图滚轮策略（实施计划 T2.1c）：去抖、delta 合并、抓帧节流（≤10 帧/秒）
// 纯 C++，时间由调用方注入，禁止包含任何 Windows 头。
#pragma once

#include <cstdint>

namespace xcap {

// 初始建议值（技术方案 §7.1）：滚动停止 100ms 后抓帧；两帧最小间隔 100ms＝10 帧/秒
struct ScrollPolicy {
  int debounceMs = 100;
  int minFrameIntervalMs = 100;
};

// 一次长截图会话内的滚轮状态。时间单位统一为毫秒（单调时钟）
struct ScrollGate {
  int pendingDelta = 0;        // 尚未抓帧的滚轮增量（合并值）
  int capturedDelta = 0;       // 已抓帧的增量累计（观测/上报用）
  long long lastWheelMs = -1;  // 最近一次滚轮时间
  long long lastCaptureMs = -1;  // 最近一次抓帧时间
};

void NoteWheel(ScrollGate& gate, int delta, long long nowMs);
bool ShouldCapture(const ScrollGate& gate, long long nowMs, const ScrollPolicy& policy = {});
// 满足条件时取出增量并记录抓帧时间；不满足返回 0 且状态不变
int TakeCapture(ScrollGate& gate, long long nowMs);
// 进入采集态立即抓的首帧：只记时间，不消耗增量
void MarkCaptured(ScrollGate& gate, long long nowMs);
void ResetScrollGate(ScrollGate& gate);

}  // namespace xcap
