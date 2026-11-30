// 长截图拼接引擎（实施计划 T2.3d）：首帧全量 + 后续帧只追加新增行；
// 整帧重合计一次无变化，3 次提示到末尾；匹配失败中断但保留已拼部分。
// 纯 C++，禁止包含任何 Windows 头。
#pragma once

#include <filesystem>
#include <memory>
#include <vector>

#include "FrameBuffer.h"
#include "NccMatcher.h"
#include "PixelComposer.h"

namespace xcap {

struct StitchConfig {
  MatchConfig match;
  int noChangeLimit = 3;  // 连续无变化达到该值判定「已到内容末尾」
};

enum class StitchStatus {
  Appended = 0,  // 追加了新内容
  NoChange,      // 整帧重合（可能到末尾）
  Broken,        // 匹配失败：中断，已拼部分保留
};

class StitchEngine {
 public:
  // tempDir 为空表示只允许内存缓冲（超过 15000 行会失败）
  explicit StitchEngine(std::filesystem::path tempDir = {}, StitchConfig config = {});

  // 首帧整帧追加；失败（空帧/内存超限）返回 false
  bool Start(const Bitmap& firstFrame);
  // 追加下一帧：返回追加/无变化/中断
  StitchStatus AddFrame(const Bitmap& nextFrame);

  int totalHeight() const { return buffer_ ? buffer_->totalHeight() : 0; }
  int frameCount() const { return frameCount_; }
  int noChangeCount() const { return noChangeCount_; }
  bool broken() const { return broken_; }

  FrameBuffer* buffer() { return buffer_.get(); }
  const Bitmap& previous() const { return previous_; }
  const StitchConfig& config() const { return config_; }

  void Reset();

 private:
  std::filesystem::path tempDir_;
  StitchConfig config_;
  std::unique_ptr<FrameBuffer> buffer_;
  Bitmap previous_;
  int frameCount_ = 0;
  int noChangeCount_ = 0;
  bool broken_ = false;
};

}  // namespace xcap
