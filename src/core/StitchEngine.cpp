#include "StitchEngine.h"

#include <algorithm>
#include <cstring>
#include <utility>

namespace xcap {

StitchEngine::StitchEngine(std::filesystem::path tempDir, StitchConfig config)
    : tempDir_(std::move(tempDir)), config_(config) {}

bool StitchEngine::Start(const Bitmap& firstFrame) {
  if (!firstFrame.Valid()) {
    return false;
  }
  Reset();
  width_ = firstFrame.width;
  frameHeight_ = firstFrame.height;
  buffer_ = std::make_unique<FrameBuffer>(width_, tempDir_);
  if (buffer_ == nullptr) {
    return false;
  }
  firstFrame_ = firstFrame;
  previous_ = firstFrame;
  frameCount_ = 1;
  noChangeCount_ = 0;
  broken_ = false;
  skippedFrames_ = 0;
  bandsLocked_ = false;
  topBandHeight_ = 0;
  bottomBandHeight_ = 0;
  lastContentRows_ = 0;
  topBand_ = Bitmap{};
  bottomBand_ = Bitmap{};
  return true;
}

StitchStatus StitchEngine::AddFrame(const Bitmap& nextFrame, bool countNoChange) {
  if (broken_ || buffer_ == nullptr || !nextFrame.Valid()) {
    return StitchStatus::Broken;
  }
  // 采集区尺寸变了（换屏/改选区）就不再是同一段内容，宁可中断也不拼错
  if (nextFrame.width != width_ || nextFrame.height != frameHeight_) {
    broken_ = true;
    return StitchStatus::Broken;
  }
  lastPrependRows_ = 0;
  lastAppendRows_ = 0;
  // 固定边带可能"滚动时隐藏、回滚时又出现"（知乎这类吸顶栏）：这一帧的内容窗起点
  // 由"顶带是否真的出现"决定，并且要分别告诉匹配器上一帧与本帧的窗口（C-78）
  const bool topVisible = topBandHeight_ <= 0 || TopBandVisibleIn(nextFrame);
  const bool bottomVisible = bottomBandHeight_ <= 0 || BottomBandVisibleIn(nextFrame);
  if (bandsLocked_) {
    config_.match.forcedPrevTopRows = prevTopVisible_ ? topBandHeight_ : 0;
    config_.match.forcedPrevBottomRows = prevBottomVisible_ ? bottomBandHeight_ : 0;
    config_.match.forcedTopRows = topVisible ? topBandHeight_ : 0;
    config_.match.forcedBottomRows = bottomVisible ? bottomBandHeight_ : 0;
  } else {
    // 还没锁定边带：让匹配器自己检测（首帧拆带那一步）
    config_.match.forcedPrevTopRows = -1;
    config_.match.forcedPrevBottomRows = -1;
    config_.match.forcedTopRows = -1;
    config_.match.forcedBottomRows = -1;
  }
  const MatchOutcome match = MatchVerticalShift(previous_, nextFrame, config_.match);
  prevTopVisible_ = topVisible;
  prevBottomVisible_ = bottomVisible;
  lastOffset_ = match.offset;
  lastScore_ = match.score;
  lastAgreeRatio_ = match.agreeRatio;
  if (!match.matched) {
    // 这一帧对不上（抓在半动画上 / 懒加载正在换内容 / 重复内容别名）：跳过它等下一帧。
    // 跳过的帧既不推进文档位置、也不计入"到末尾"，连续多帧都不行才判中断（C-78）
    if (skippedFrames_ < 3) {
      ++skippedFrames_;
      return StitchStatus::NoChange;
    }
    // 宁可中断提示「已保留前 N 屏」，也不静默拼错（技术方案 §7.2）
    broken_ = true;
    return StitchStatus::Broken;
  }
  skippedFrames_ = 0;
  if (!bandsLocked_) {
    if (match.offset == 0) {
      if (countNoChange) {
        ++noChangeCount_;
      }
      return StitchStatus::NoChange;
    }
    // 第一次真正滚动时才锁定固定边带：此时缓冲里只有首帧，拆带代价最小
    if (!LockBands(match.topBand, match.bottomBand)) {
      broken_ = true;
      return StitchStatus::Broken;
    }
  }
  // 固定边带可能"滚动时隐藏、回滚时又出现"（知乎这类吸顶栏）：按这一帧的实际内容窗取行，
  // 否则隐藏时会把顶栏那几行真实内容当成边带丢掉，长图里出现错位（C-78）
  const int extractTop = config_.match.forcedTopRows >= 0 ? config_.match.forcedTopRows : topBandHeight_;
  const int extractBottom =
      config_.match.forcedBottomRows >= 0 ? config_.match.forcedBottomRows : bottomBandHeight_;
  const int contentRows = frameHeight_ - extractTop - extractBottom;
  if (contentRows < config_.match.minOverlapRows) {
    broken_ = true;
    return StitchStatus::Broken;
  }
  lastContentRows_ = contentRows;
  // 用「文档行号」判断新帧带来多少新内容：只按位移符号加减会把已经拼过的行重复插入
  const int frameTop = previousFrameTop_ + match.offset;
  lastFrameTop_ = frameTop;
  const int frameBottom = frameTop + contentRows;
  const int bufferBottom = contentTop_ + buffer_->totalHeight();
  const int prependRows = std::max(0, contentTop_ - frameTop);
  const int appendRows = std::max(0, frameBottom - bufferBottom);
  if (prependRows == 0 && appendRows == 0) {
    // 滚回了已经拼过的区域：画面动了但没有新内容，不能当成「到末尾」
    previous_ = nextFrame;
    previousFrameTop_ = frameTop;
    if (match.offset == 0 && countNoChange) {
      ++noChangeCount_;
    }
    return StitchStatus::NoChange;
  }
  // 内容窗高度不变时两者不会同时为正；同时出现说明帧尺寸/匹配出了偏差，宁可中断
  if (prependRows > 0 && appendRows > 0) {
    broken_ = true;
    return StitchStatus::Broken;
  }
  if (prependRows >= contentRows || appendRows >= contentRows) {
    broken_ = true;
    return StitchStatus::Broken;
  }
  if (prependRows > 0) {
    lastPrependRows_ = prependRows;
    // 向上滚动：新帧内容窗的最前 prependRows 行是长图上方的新内容
    if (!buffer_->PrependFrame(
            nextFrame.pixels.data() + static_cast<size_t>(extractTop) * static_cast<size_t>(width_),
            prependRows)) {
      broken_ = true;
      return StitchStatus::Broken;
    }
    contentTop_ = frameTop;
  } else {
    // 向下滚动：新帧内容窗的最后 appendRows 行接在长图下方
    lastAppendRows_ = appendRows;
    const int firstRow = extractTop + contentRows - appendRows;
    if (!buffer_->AppendFrame(
            nextFrame.pixels.data() +
                static_cast<size_t>(firstRow) * static_cast<size_t>(width_),
            appendRows)) {
      broken_ = true;
      return StitchStatus::Broken;
    }
  }
  previous_ = nextFrame;
  previousFrameTop_ = frameTop;
  ++frameCount_;
  noChangeCount_ = 0;
  return StitchStatus::Appended;
}

bool StitchEngine::LockBands(int top, int bottom) {
  const int contentRows = frameHeight_ - top - bottom;
  if (contentRows < config_.match.minOverlapRows) {
    return false;
  }
  topBandHeight_ = top;
  bottomBandHeight_ = bottom;
  topBand_ = CropRows(previous_, 0, top);
  bottomBand_ = CropRows(previous_, frameHeight_ - bottom, bottom);
  const int contentTop = top;
  if (!buffer_->AppendFrame(previous_.pixels.data() +
                                static_cast<size_t>(contentTop) * static_cast<size_t>(width_),
                            contentRows)) {
    return false;
  }
  // 缓冲第 0 行＝首帧内容窗第 0 行；两个文档行号都从这里起算
  contentTop_ = 0;
  previousFrameTop_ = 0;
  bandsLocked_ = true;
  lastContentRows_ = contentRows;
  // 首帧内容已经进了缓冲，整帧副本不再需要（长图可能很长，别白占内存）
  firstFrame_ = Bitmap{};
  return true;
}

int StitchEngine::viewportTop() const {
  if (!bandsLocked_) {
    return 0;
  }
  // 当前帧内容窗顶部在长图里的行号＝顶带 +（当前帧文档行号 − 缓冲起始行号）
  return topBandHeight_ + (previousFrameTop_ - contentTop_);
}

int StitchEngine::viewportHeight() const {
  if (!bandsLocked_) {
    return totalHeight();
  }
  if (lastContentRows_ > 0) {
    return lastContentRows_;
  }
  return std::max(0, frameHeight_ - topBandHeight_ - bottomBandHeight_);
}

// 顶栏是否还在这一帧里：逐行比较帧顶部若干采样列与首帧顶带，几乎相同才算"还在"。
// 用采样比较而不是重新跑边带检测，是为了避免检测噪声让每帧的内容窗上下抖动（C-78）
bool StitchEngine::TopBandVisibleIn(const Bitmap& frame) const {
  if (topBandHeight_ <= 0 || !topBand_.Valid() || frame.height < topBandHeight_) {
    return false;
  }
  long long sum = 0;
  int count = 0;
  const int step = std::max(1, width_ / 64);
  for (int y = 0; y < topBandHeight_; y += 4) {
    for (int x = 0; x < width_; x += step) {
      const int a = static_cast<int>(frame.pixels[static_cast<size_t>(y) * width_ + x] & 0xFFu);
      const int b = static_cast<int>(topBand_.pixels[static_cast<size_t>(y) * width_ + x] & 0xFFu);
      sum += std::abs(a - b);
      ++count;
    }
  }
  return count > 0 && (static_cast<double>(sum) / count) <= 6.0;
}

bool StitchEngine::BottomBandVisibleIn(const Bitmap& frame) const {
  if (bottomBandHeight_ <= 0 || !bottomBand_.Valid() || frame.height < bottomBandHeight_) {
    return false;
  }
  long long sum = 0;
  int count = 0;
  const int step = std::max(1, width_ / 64);
  for (int y = 0; y < bottomBandHeight_; y += 4) {
    const int frameY = frame.height - bottomBandHeight_ + y;
    for (int x = 0; x < width_; x += step) {
      const int a = static_cast<int>(frame.pixels[static_cast<size_t>(frameY) * width_ + x] & 0xFFu);
      const int b = static_cast<int>(bottomBand_.pixels[static_cast<size_t>(y) * width_ + x] & 0xFFu);
      sum += std::abs(a - b);
      ++count;
    }
  }
  return count > 0 && (static_cast<double>(sum) / count) <= 6.0;
}

int StitchEngine::totalHeight() const {
  if (!bandsLocked_) {
    return firstFrame_.Valid() ? firstFrame_.height : 0;
  }
  return topBandHeight_ + contentHeight() + bottomBandHeight_;
}

bool StitchEngine::ReadRows(int y0, int rows, std::vector<uint32_t>* out) const {
  if (out == nullptr || width_ <= 0 || y0 < 0 || rows < 0 || y0 + rows > totalHeight()) {
    return false;
  }
  out->assign(static_cast<size_t>(width_) * static_cast<size_t>(rows), 0u);
  if (rows == 0) {
    return true;
  }
  if (!bandsLocked_) {
    if (!firstFrame_.Valid()) {
      return false;
    }
    const auto begin = firstFrame_.pixels.begin() +
                       static_cast<std::ptrdiff_t>(y0) * static_cast<std::ptrdiff_t>(width_);
    std::copy(begin, begin + static_cast<std::ptrdiff_t>(rows) * width_, out->begin());
    return true;
  }
  const int contentRows = contentHeight();
  int written = 0;
  while (written < rows) {
    const int y = y0 + written;
    uint32_t* dst = out->data() + static_cast<std::size_t>(written) * static_cast<size_t>(width_);
    if (y < topBandHeight_) {
      const int take = std::min(rows - written, topBandHeight_ - y);
      std::memcpy(dst,
                  topBand_.pixels.data() + static_cast<size_t>(y) * static_cast<size_t>(width_),
                  static_cast<size_t>(take) * static_cast<size_t>(width_) * sizeof(uint32_t));
      written += take;
      continue;
    }
    if (y < topBandHeight_ + contentRows) {
      const int contentY = y - topBandHeight_;
      const int take = std::min(rows - written, contentRows - contentY);
      std::vector<uint32_t> chunk;
      if (!buffer_->ReadRows(contentY, take, &chunk)) {
        return false;
      }
      std::copy(chunk.begin(), chunk.end(), dst);
      written += take;
      continue;
    }
    const int bandY = y - topBandHeight_ - contentRows;
    const int take = std::min(rows - written, bottomBandHeight_ - bandY);
    if (take <= 0) {
      return false;
    }
    std::memcpy(dst,
                bottomBand_.pixels.data() +
                    static_cast<size_t>(bandY) * static_cast<size_t>(width_),
                static_cast<size_t>(take) * static_cast<size_t>(width_) * sizeof(uint32_t));
    written += take;
  }
  return true;
}

std::vector<uint32_t> StitchEngine::Materialize() const {
  const int height = totalHeight();
  if (width_ <= 0 || height <= 0) {
    return {};
  }
  if (!bandsLocked_) {
    return firstFrame_.Valid() ? firstFrame_.pixels : std::vector<uint32_t>{};
  }
  std::vector<uint32_t> content = buffer_ != nullptr ? buffer_->Materialize()
                                                     : std::vector<uint32_t>{};
  const size_t expected = static_cast<size_t>(contentHeight()) * static_cast<size_t>(width_);
  if (content.size() != expected) {
    return {};
  }
  std::vector<uint32_t> image;
  image.reserve(static_cast<size_t>(width_) * static_cast<size_t>(height));
  image.insert(image.end(), topBand_.pixels.begin(), topBand_.pixels.end());
  image.insert(image.end(), content.begin(), content.end());
  image.insert(image.end(), bottomBand_.pixels.begin(), bottomBand_.pixels.end());
  return image;
}

Bitmap StitchEngine::CropRows(const Bitmap& source, int y0, int rows) {
  Bitmap out;
  if (!source.Valid() || y0 < 0 || rows < 0 || y0 + rows > source.height) {
    return out;
  }
  out.width = source.width;
  out.height = rows;
  out.pixels.resize(static_cast<size_t>(source.width) * static_cast<size_t>(rows));
  const auto begin = source.pixels.begin() +
                     static_cast<std::ptrdiff_t>(y0) * static_cast<std::ptrdiff_t>(source.width);
  std::copy(begin, begin + static_cast<std::ptrdiff_t>(rows) * source.width,
            out.pixels.begin());
  return out;
}

void StitchEngine::Reset() {
  if (buffer_ != nullptr) {
    buffer_->Clear();
  }
  buffer_.reset();
  previous_ = Bitmap{};
  firstFrame_ = Bitmap{};
  topBand_ = Bitmap{};
  bottomBand_ = Bitmap{};
  width_ = 0;
  frameHeight_ = 0;
  topBandHeight_ = 0;
  bottomBandHeight_ = 0;
  lastContentRows_ = 0;
  frameCount_ = 0;
  noChangeCount_ = 0;
  broken_ = false;
  bandsLocked_ = false;
  skippedFrames_ = 0;
  contentTop_ = 0;
  previousFrameTop_ = 0;
  lastPrependRows_ = 0;
  lastAppendRows_ = 0;
  lastFrameTop_ = 0;
}

}  // namespace xcap
