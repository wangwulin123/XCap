#include "StitchWorker.h"

#include <utility>

namespace xcap {

StitchWorker::~StitchWorker() { Reset(); }

bool StitchWorker::Start(std::filesystem::path tempDir, StitchConfig config,
                         const Bitmap& firstFrame) {
  // 同选区续拼失败等情况下会重复 Start：先把旧线程停干净再换引擎
  Reset();
  auto engine = std::make_unique<StitchEngine>(tempDir, config);
  if (!engine->Start(firstFrame)) {
    return false;
  }
  {
    std::lock_guard<std::mutex> lock(mutex_);
    engine_ = std::move(engine);
    tempDir_ = std::move(tempDir);
    config_ = config;
    dropped_ = 0;
    lastContentOrigin_ = 0;
    {
      std::lock_guard<std::mutex> publishLock(publishMutex_);
      preview_ = StitchPreview{};
      publishedStats_ = StatsLocked();
    }
    UpdatePreviewLocked();
    running_ = true;
  }
  thread_ = std::thread([this]() { Run(); });
  return true;
}

bool StitchWorker::Resume() {
  std::lock_guard<std::mutex> lock(mutex_);
  if (engine_ == nullptr) {
    return false;
  }
  if (running_) {
    return true;
  }
  running_ = true;
  dropped_ = 0;
  thread_ = std::thread([this]() { Run(); });
  return true;
}

void StitchWorker::Pause() {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    running_ = false;
    queue_.clear();
  }
  frameCv_.notify_all();
  if (thread_.joinable()) {
    thread_.join();
  }
  idleCv_.notify_all();
}

void StitchWorker::Reset() {
  Pause();
  std::lock_guard<std::mutex> lock(mutex_);
  if (engine_ != nullptr) {
    // 释放分片文件；目录归属由会话层管理
    engine_->Reset();
    engine_.reset();
  }
  {
    std::lock_guard<std::mutex> publishLock(publishMutex_);
    preview_ = StitchPreview{};
    publishedStats_ = StitchStats{};
  }
  tempDir_.clear();
  dropped_ = 0;
}

bool StitchWorker::hasSession() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return engine_ != nullptr;
}

bool StitchWorker::running() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return running_;
}

bool StitchWorker::EnqueueFrame(Bitmap frame, bool countNoChange) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (!running_ || engine_ == nullptr) {
    return false;
  }
  while (queue_.size() >= kMaxQueuedFrames) {
    queue_.pop_front();
    ++dropped_;
  }
  queue_.push_back(QueuedFrame{std::move(frame), countNoChange});
  frameCv_.notify_one();
  return true;
}

void StitchWorker::SetPreferredDirection(int sign) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (engine_ != nullptr) {
    engine_->SetPreferredDirection(sign);
  }
}

void StitchWorker::SetResultCallback(ResultCallback callback) {
  std::lock_guard<std::mutex> lock(mutex_);
  callback_ = std::move(callback);
}

StitchStats StitchWorker::stats() const {
  // 只读发布快照：不去抢拼接线程手里的引擎锁，滚动时 UI 每帧取统计不再被单帧匹配卡住
  std::lock_guard<std::mutex> lock(publishMutex_);
  return publishedStats_;
}

int StitchWorker::droppedFrames() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return dropped_;
}

void StitchWorker::WaitIdle() {
  std::unique_lock<std::mutex> lock(mutex_);
  idleCv_.wait(lock, [this]() { return queue_.empty() && !busy_; });
}

bool StitchWorker::Materialize(std::vector<uint32_t>* pixels, int* width, int* height) {
  std::unique_lock<std::mutex> lock(mutex_);
  idleCv_.wait(lock, [this]() { return queue_.empty() && !busy_; });
  if (engine_ == nullptr) {
    return false;
  }
  // 导出的是「最终长图」：引擎负责把顶带、拼接内容、底带按行序合起来
  const int w = engine_->width();
  const int h = engine_->totalHeight();
  if (w <= 0 || h <= 0) {
    return false;
  }
  std::vector<uint32_t> image = engine_->Materialize();
  if (image.size() != static_cast<size_t>(w) * static_cast<size_t>(h)) {
    return false;
  }
  if (pixels != nullptr) {
    *pixels = std::move(image);
  }
  if (width != nullptr) {
    *width = w;
  }
  if (height != nullptr) {
    *height = h;
  }
  return true;
}

bool StitchWorker::ReadRows(int y0, int rows, std::vector<uint32_t>* out) {
  if (out == nullptr || rows <= 0 || y0 < 0) {
    return false;
  }
  std::unique_lock<std::mutex> lock(mutex_);
  idleCv_.wait(lock, [this] { return queue_.empty() && !busy_; });
  if (engine_ == nullptr) {
    return false;
  }
  return engine_->ReadRows(y0, rows, out);
}

void StitchWorker::Run() {
  for (;;) {
    QueuedFrame queued;
    {
      std::unique_lock<std::mutex> lock(mutex_);
      frameCv_.wait(lock, [this]() { return !running_ || !queue_.empty(); });
      if (!running_) {
        return;
      }
      queued = std::move(queue_.front());
      queue_.pop_front();
      busy_ = true;
    }
    const StitchFrameOutcome outcome = ProcessFrame(queued.frame, queued.countNoChange);
    ResultCallback callback;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      // 回调也要在锁外执行：UI 侧可能正在等 Materialize
      callback = callback_;
    }
    if (callback) {
      // 先交付结果再收尾：WaitIdle 返回时结果一定已经交给 UI
      callback(outcome);
    }
    {
      std::lock_guard<std::mutex> lock(mutex_);
      busy_ = false;
    }
    idleCv_.notify_all();
  }
}

StitchFrameOutcome StitchWorker::ProcessFrame(const Bitmap& frame, bool countNoChange) {
  StitchFrameOutcome outcome;
  std::lock_guard<std::mutex> lock(mutex_);
  if (engine_ == nullptr) {
    outcome.status = StitchStatus::Broken;
    return outcome;
  }
  outcome.status = engine_->AddFrame(frame, countNoChange);
  if (outcome.status == StitchStatus::Broken) {
    const MatchOutcome match =
        MatchVerticalShift(engine_->previous(), frame, engine_->config().match);
    outcome.debugOffset = match.offset;
    outcome.debugScore = match.score;
    outcome.debugMeanAbsDiff = match.meanAbsDiff;
  }
  outcome.stats = StatsLocked();
  {
    std::lock_guard<std::mutex> publishLock(publishMutex_);
    publishedStats_ = outcome.stats;
  }
  // 向上滚动会把新行插到内容头部，已有行整体下移：缩略图不能再按"尾部追加"增量生成
  const int origin = engine_->contentOrigin();
  const bool contentMovedDown = origin != lastContentOrigin_;
  lastContentOrigin_ = origin;
  UpdatePreviewLocked(contentMovedDown);
  return outcome;
}

bool StitchWorker::FetchPreview(StitchPreview* out) const {
  if (out == nullptr) {
    return false;
  }
  // 同 stats()：只碰发布快照锁
  std::lock_guard<std::mutex> lock(publishMutex_);
  if (preview_.width <= 0 || preview_.height <= 0 || preview_.pixels.empty()) {
    return false;
  }
  out->width = preview_.width;
  out->height = preview_.height;
  out->pixels = preview_.pixels;
  return true;
}

void StitchWorker::UpdatePreviewLocked(bool restart) {
  // 调用方已持有 mutex_（要读 engine_），这里再拿发布锁把新行写进 UI 可见的快照。
  // 锁顺序全局固定为 mutex_ → publishMutex_，UI 侧只拿 publishMutex_，不会反向嵌套
  std::lock_guard<std::mutex> publishLock(publishMutex_);
  if (engine_ == nullptr) {
    return;
  }
  if (restart) {
    // 内容原点变了（向上滚动）：整张预览重画，旧的像素行已经没有意义
    preview_ = StitchPreview{};
    previewValidRows_ = 0;
    previewGeneratedTotal_ = 0;
  }
  const int srcW = engine_->width();
  const int totalH = engine_->totalHeight();
  if (srcW <= 0 || totalH <= 0) {
    return;
  }
  if (preview_.width <= 0) {
    preview_.width = std::max(1, srcW / 3);
  }
  const double step = static_cast<double>(srcW) / static_cast<double>(preview_.width);
  // 固定底带在每次追加内容时整体下移：覆盖过它的预览行已经过期，
  // 不重算的话预览会在旧位置反复露出底带（验收反馈"预览里一格格重复底部工具栏"）
  const int bottomBand = engine_->bottomBandHeight();
  const int staleStart =
      std::min(previewValidRows_, std::max(0, previewGeneratedTotal_ - bottomBand));
  const int keepRows =
      std::max(0, static_cast<int>(std::floor(static_cast<double>(staleStart) / step)));
  if (preview_.height > keepRows) {
    preview_.height = keepRows;  // 像素数据保留在 buffer 里，后面按新内容覆盖
  }
  const int targetRows = std::max(1, static_cast<int>(std::ceil(totalH / step)));
  if (targetRows <= preview_.height) {
    return;
  }
  preview_.pixels.resize(static_cast<size_t>(preview_.width) * static_cast<size_t>(targetRows));
  std::vector<uint32_t> rows;
  for (int ty = preview_.height; ty < targetRows; ++ty) {
    const int y0 = std::min(totalH - 1, static_cast<int>(std::floor(ty * step)));
    const int y1 = std::min(totalH, std::max(y0 + 1, static_cast<int>(std::floor((ty + 1) * step))));
    if (!engine_->ReadRows(y0, y1 - y0, &rows)) {
      // 读失败就停在已生成部分，预览少一条也不影响拼接
      preview_.height = ty;
      return;
    }
    uint32_t* dst = preview_.pixels.data() + static_cast<size_t>(ty) * preview_.width;
    const int rowCount = y1 - y0;
    for (int tx = 0; tx < preview_.width; ++tx) {
      const int x0 = std::min(srcW - 1, static_cast<int>(std::floor(tx * step)));
      const int x1 = std::min(srcW, std::max(x0 + 1, static_cast<int>(std::floor((tx + 1) * step))));
      uint32_t r = 0;
      uint32_t g = 0;
      uint32_t b = 0;
      uint32_t count = 0;
      for (int sy = 0; sy < rowCount; ++sy) {
        const uint32_t* row = rows.data() + static_cast<size_t>(sy) * srcW;
        for (int sx = x0; sx < x1; ++sx) {
          const uint32_t px = row[sx];
          b += px & 0xFFu;
          g += (px >> 8) & 0xFFu;
          r += (px >> 16) & 0xFFu;
          ++count;
        }
      }
      if (count > 0) {
        dst[tx] = 0xFF000000u | ((r / count) << 16) | ((g / count) << 8) | (b / count);
      }
    }
  }
  preview_.height = targetRows;
  // 记下这次生成的可信范围：底带起点之后的行会在下次追加时整体下移
  previewGeneratedTotal_ = totalH;
  previewValidRows_ = std::max(0, totalH - bottomBand);
}

StitchStats StitchWorker::StatsLocked() const {
  StitchStats stats;
  if (engine_ == nullptr) {
    return stats;
  }
  stats.totalHeight = engine_->totalHeight();
  stats.contentHeight = engine_->contentHeight();
  stats.topBand = engine_->topBandHeight();
  stats.bottomBand = engine_->bottomBandHeight();
  stats.viewportTop = engine_->viewportTop();
  stats.viewportHeight = engine_->viewportHeight();
  stats.frameCount = engine_->frameCount();
  stats.noChangeCount = engine_->noChangeCount();
  stats.noChangeLimit = engine_->config().noChangeLimit;
  stats.lastOffset = engine_->lastOffset();
  stats.lastPrependRows = engine_->lastPrependRows();
  stats.lastAppendRows = engine_->lastAppendRows();
  stats.lastFrameTop = engine_->lastFrameTop();
  stats.contentTop = engine_->contentOrigin();
  stats.lastScore = engine_->lastScore();
  stats.lastAgreeRatio = engine_->lastAgreeRatio();
  stats.broken = engine_->broken();
  stats.width = engine_->width();
  return stats;
}

}  // namespace xcap
