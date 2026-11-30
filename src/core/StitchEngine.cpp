#include "StitchEngine.h"

#include <algorithm>

namespace xcap {

StitchEngine::StitchEngine(std::filesystem::path tempDir, StitchConfig config)
    : tempDir_(std::move(tempDir)), config_(config) {}

bool StitchEngine::Start(const Bitmap& firstFrame) {
  if (!firstFrame.Valid()) {
    return false;
  }
  buffer_ = std::make_unique<FrameBuffer>(firstFrame.width, tempDir_);
  if (!buffer_->AppendFrame(firstFrame.pixels.data(), firstFrame.height)) {
    buffer_.reset();
    return false;
  }
  previous_ = firstFrame;
  frameCount_ = 1;
  noChangeCount_ = 0;
  broken_ = false;
  return true;
}

StitchStatus StitchEngine::AddFrame(const Bitmap& nextFrame) {
  if (broken_ || buffer_ == nullptr || !nextFrame.Valid()) {
    return StitchStatus::Broken;
  }
  if (nextFrame.width != previous_.width) {
    broken_ = true;
    return StitchStatus::Broken;
  }
  const MatchOutcome match = MatchVerticalShift(previous_, nextFrame, config_.match);
  if (!match.matched) {
    // 宁可中断提示「已保留前 N 屏」，也不静默拼错（技术方案 §7.2）
    broken_ = true;
    return StitchStatus::Broken;
  }
  if (match.offset == 0) {
    ++noChangeCount_;
    return StitchStatus::NoChange;
  }
  // 新增内容＝新帧底部 (offset + 高度差) 行
  const int newRows = match.offset + (nextFrame.height - previous_.height);
  if (newRows <= 0) {
    ++noChangeCount_;
    return StitchStatus::NoChange;
  }
  const int firstRow = nextFrame.height - newRows;
  const auto* rows = nextFrame.pixels.data() + static_cast<size_t>(firstRow) * nextFrame.width;
  if (!buffer_->AppendFrame(rows, newRows)) {
    broken_ = true;
    return StitchStatus::Broken;
  }
  previous_ = nextFrame;
  ++frameCount_;
  noChangeCount_ = 0;
  return StitchStatus::Appended;
}

void StitchEngine::Reset() {
  if (buffer_ != nullptr) {
    buffer_->Clear();
  }
  buffer_.reset();
  previous_ = Bitmap{};
  frameCount_ = 0;
  noChangeCount_ = 0;
  broken_ = false;
}

}  // namespace xcap
