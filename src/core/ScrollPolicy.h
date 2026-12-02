// 长截图滚轮策略（实施计划 T2.1c / C-75 / C-76）：抓帧节奏、delta 合并、抓帧节流（≤10 帧/秒）
// 纯 C++，时间由调用方注入，禁止包含任何 Windows 头。
#pragma once

#include <cstdint>

namespace xcap {

// 滚动策略（技术方案 §7.1）：
//   settleMs：每次滚轮后先等这么久，让目标窗口把新内容重绘出来再抓，避免抓到"半旧半新"的帧；
//   minFrameIntervalMs：两帧之间至少间隔这么久（100ms → 10 帧/秒上限）。
// 连续滚动时也必须按节流持续抓帧（否则预览/视口整个滚动过程都不更新，C-75）；
// 同时每次滚轮后要留几次"补抓"机会（C-76）：目标可能还没重绘完就抓到旧画面，
// 若这一下就把增量记成"已抓"，用户停手后最后一段滚动就再也不进长图了。
struct ScrollPolicy {
  // 每次滚轮后只需等一帧左右（≈16ms）让目标开始重绘；真正的"抓早了"靠下面的补抓机会兜底。
  // 这个值不能大：连续快速滚动时两次滚轮可能只隔 20~30ms，等太久就永远等不到安静点，
  // 又退化成"停手才抓"（C-75 的根因）
  int settleMs = 16;
  int minFrameIntervalMs = 100;
  // 每次滚轮后允许的连续抓帧次数：覆盖"目标重绘较慢"和"滚轮停手后惯性/平滑滚动还没结束"
  int settleCaptures = 5;
};

// 一次长截图会话内的滚轮状态。时间单位统一为毫秒（单调时钟）
struct ScrollGate {
  int pendingDelta = 0;        // 尚未抓帧的滚轮增量（合并值）
  int capturedDelta = 0;       // 已抓帧的增量累计（观测/上报用）
  long long lastWheelMs = -1;  // 最近一次滚轮时间
  long long lastCaptureMs = -1;  // 最近一次抓帧时间
  int capturesLeft = 0;        // 本次滚动还剩几次抓帧机会（含补抓）
};

void NoteWheel(ScrollGate& gate, int delta, long long nowMs, const ScrollPolicy& policy = {});
bool ShouldCapture(const ScrollGate& gate, long long nowMs, const ScrollPolicy& policy = {});
// 满足条件时取出增量并记录抓帧时间、消耗一次抓帧机会；不满足返回 0 且状态不变
int TakeCapture(ScrollGate& gate, long long nowMs);
// 进入采集态立即抓的首帧：只记时间，不消耗增量
void MarkCaptured(ScrollGate& gate, long long nowMs);
void ResetScrollGate(ScrollGate& gate);

}  // namespace xcap
