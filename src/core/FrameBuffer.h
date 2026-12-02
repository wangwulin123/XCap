// 长截图帧缓冲（实施计划 T2.2 / C-70）：按行追加帧内容，超过 15000 行后分块落盘，
// 会话结束清理、进程启动清扫残留。向上滚动要在头部插行，因此按「块的双端队列」组织：
// 两端都能廉价生长，读回时按块顺序拼出整图。
// 纯 C++（std::filesystem），禁止包含任何 Windows 头。
#pragma once

#include <cstdint>
#include <deque>
#include <filesystem>
#include <vector>

namespace xcap {

class FrameBuffer {
 public:
  // 内存上限：1920 宽 × 15000 行 × 4 字节 ≈ 115MB（技术方案 §7.3 的切换点）
  static constexpr int kMaxMemoryRows = 15000;
  static constexpr int kChunkRows = 2048;

  // tempDir 为空表示只允许内存缓冲（缓冲满了 AppendFrame/PrependFrame 返回 false）
  explicit FrameBuffer(int width, std::filesystem::path tempDir = {});

  int width() const { return width_; }
  int totalHeight() const { return totalHeight_; }
  int chunkCount() const { return spilledChunks_; }
  bool spilled() const { return spilledChunks_ > 0; }
  const std::filesystem::path& tempDir() const { return tempDir_; }

  // 尾部追加一段内容（height 行 × width 像素，BGRA）；失败时缓冲不变
  bool AppendFrame(const uint32_t* pixels, int height);
  // 头部插入一段内容（长截图向上滚动：这 height 行成为新的第 0 行）；失败时缓冲不变
  bool PrependFrame(const uint32_t* pixels, int height);
  // 按全局行号读取一段（y0 从 0 起，可跨内存/分片）；缩略图增量降采样用
  bool ReadRows(int y0, int rows, std::vector<uint32_t>* out) const;
  // 按顺序读回整图（测试与内存内小图用；超长图输出走分片流式读取）
  std::vector<uint32_t> Materialize() const;
  // 删除分块文件并清空内存；目录保留（目录生命周期由会话层管理）
  void Clear();

 private:
  // 一块连续行：要么在内存里（pixels 非空、file 为空），要么已落盘（pixels 空、file 有值）
  struct Chunk {
    std::vector<uint32_t> pixels;
    int rows = 0;
    std::filesystem::path file;
  };

  // 超过内存上限后把最旧的内存块落盘，RAM 里只留尾巴
  void TrimMemory();
  std::filesystem::path ChunkPath(int index) const;

  int width_ = 0;
  std::filesystem::path tempDir_;
  std::deque<Chunk> chunks_;
  int totalHeight_ = 0;
  int memoryRows_ = 0;
  int spilledChunks_ = 0;
  int nextChunkIndex_ = 0;
};

// 启动时清扫上次异常退出留下的 cap_* 会话目录（技术方案 §7.3）
void SweepStaleFrameDirs(const std::filesystem::path& root);

}  // namespace xcap
