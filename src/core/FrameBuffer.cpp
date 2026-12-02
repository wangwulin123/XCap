#include "FrameBuffer.h"

#include <algorithm>
#include <cstddef>
#include <fstream>
#include <string>

namespace xcap {
namespace {

constexpr const char* kChunkPrefix = "chunk_";
constexpr const char* kChunkSuffix = ".raw";

}  // namespace

FrameBuffer::FrameBuffer(int width, std::filesystem::path tempDir)
    : width_(width > 0 ? width : 0), tempDir_(std::move(tempDir)) {
  if (!tempDir_.empty()) {
    std::error_code ec;
    std::filesystem::create_directories(tempDir_, ec);
  }
}

bool FrameBuffer::AppendFrame(const uint32_t* pixels, int height) {
  if (width_ <= 0 || pixels == nullptr || height <= 0) {
    return false;
  }
  // 没有临时目录时不允许突破内存上限：宁可让会话层提前提示，也不吃爆内存
  if (tempDir_.empty() && totalHeight_ + height > kMaxMemoryRows) {
    return false;
  }
  int consumed = 0;
  while (consumed < height) {
    // 尾块不能继续接：不存在、已落盘（内存里没有像素）、或已满
    if (chunks_.empty() || !chunks_.back().file.empty() || chunks_.back().rows >= kChunkRows) {
      chunks_.push_back(Chunk{});
    }
    Chunk& tail = chunks_.back();
    const int take = std::min(height - consumed, kChunkRows - tail.rows);
    const size_t offset = tail.pixels.size();
    tail.pixels.resize(offset + static_cast<size_t>(width_) * static_cast<size_t>(take));
    std::copy(pixels + static_cast<size_t>(consumed) * static_cast<size_t>(width_),
              pixels + static_cast<size_t>(consumed + take) * static_cast<size_t>(width_),
              tail.pixels.begin() + static_cast<std::ptrdiff_t>(offset));
    tail.rows += take;
    consumed += take;
    memoryRows_ += take;
    totalHeight_ += take;
  }
  TrimMemory();
  return true;
}

bool FrameBuffer::PrependFrame(const uint32_t* pixels, int height) {
  if (width_ <= 0 || pixels == nullptr || height <= 0) {
    return false;
  }
  if (tempDir_.empty() && totalHeight_ + height > kMaxMemoryRows) {
    return false;
  }
  // remaining ＝ 待插入块中还没就位的前缀行数：块内靠后的行落在更靠前的块里
  int remaining = height;
  while (remaining > 0) {
    if (chunks_.empty() || !chunks_.front().file.empty() || chunks_.front().rows >= kChunkRows) {
      chunks_.push_front(Chunk{});
    }
    Chunk& head = chunks_.front();
    const int take = std::min(remaining, kChunkRows - head.rows);
    // 头块接在已有行之前：取待插入块的最后 take 行，保证「先插的在前」
    const int from = remaining - take;
    head.pixels.insert(head.pixels.begin(),
                       pixels + static_cast<size_t>(from) * static_cast<size_t>(width_),
                       pixels + static_cast<size_t>(from + take) * static_cast<size_t>(width_));
    head.rows += take;
    remaining -= take;
    memoryRows_ += take;
    totalHeight_ += take;
  }
  TrimMemory();
  return true;
}

void FrameBuffer::TrimMemory() {
  // 与旧实现同口径：总高还没超过上限时全部留内存；超了就把最旧的内存块滚到磁盘
  while (totalHeight_ > kMaxMemoryRows && memoryRows_ > kChunkRows && !tempDir_.empty()) {
    Chunk* oldest = nullptr;
    for (Chunk& chunk : chunks_) {
      if (chunk.file.empty() && chunk.rows > 0) {
        oldest = &chunk;
        break;
      }
    }
    if (oldest == nullptr) {
      return;
    }
    const std::filesystem::path path = ChunkPath(nextChunkIndex_);
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file) {
      return;
    }
    file.write(reinterpret_cast<const char*>(oldest->pixels.data()),
               static_cast<std::streamsize>(oldest->pixels.size() * sizeof(uint32_t)));
    if (!file) {
      return;
    }
    file.close();
    ++nextChunkIndex_;
    memoryRows_ -= oldest->rows;
    oldest->pixels.clear();
    oldest->pixels.shrink_to_fit();
    oldest->file = path;
    ++spilledChunks_;
  }
}

bool FrameBuffer::ReadRows(int y0, int rows, std::vector<uint32_t>* out) const {
  if (out == nullptr || width_ <= 0 || y0 < 0 || rows < 0 || y0 + rows > totalHeight_) {
    return false;
  }
  out->assign(static_cast<size_t>(width_) * static_cast<size_t>(rows), 0u);
  if (rows == 0) {
    return true;
  }
  int srcRow = y0;
  int remaining = rows;
  int dstRow = 0;
  int chunkStart = 0;
  for (const Chunk& chunk : chunks_) {
    if (remaining <= 0) {
      break;
    }
    const int chunkEnd = chunkStart + chunk.rows;
    if (srcRow >= chunkEnd) {
      chunkStart = chunkEnd;
      continue;
    }
    const int inChunk = srcRow - chunkStart;
    const int take = std::min(remaining, chunk.rows - inChunk);
    const size_t count = static_cast<size_t>(take) * static_cast<size_t>(width_);
    uint32_t* dst = out->data() + static_cast<std::size_t>(dstRow) * static_cast<size_t>(width_);
    if (chunk.file.empty()) {
      const auto begin = chunk.pixels.begin() + static_cast<std::ptrdiff_t>(inChunk) * width_;
      std::copy(begin, begin + static_cast<std::ptrdiff_t>(count), dst);
    } else {
      std::ifstream file(chunk.file, std::ios::binary);
      if (!file) {
        return false;
      }
      file.seekg(static_cast<std::streamoff>(inChunk) * width_ * sizeof(uint32_t));
      file.read(reinterpret_cast<char*>(dst),
                static_cast<std::streamsize>(count * sizeof(uint32_t)));
      if (!file) {
        return false;
      }
    }
    dstRow += take;
    srcRow += take;
    remaining -= take;
    chunkStart = chunkEnd;
  }
  return remaining == 0;
}

std::filesystem::path FrameBuffer::ChunkPath(int index) const {
  return tempDir_ / (std::string(kChunkPrefix) + std::to_string(index) + kChunkSuffix);
}

std::vector<uint32_t> FrameBuffer::Materialize() const {
  std::vector<uint32_t> all;
  all.reserve(static_cast<size_t>(width_) * static_cast<size_t>(totalHeight_));
  for (const Chunk& chunk : chunks_) {
    if (chunk.file.empty()) {
      all.insert(all.end(), chunk.pixels.begin(), chunk.pixels.end());
      continue;
    }
    std::ifstream file(chunk.file, std::ios::binary);
    if (!file) {
      return {};
    }
    const size_t count = static_cast<size_t>(chunk.rows) * static_cast<size_t>(width_);
    const size_t offset = all.size();
    all.resize(offset + count);
    file.read(reinterpret_cast<char*>(all.data() + offset),
              static_cast<std::streamsize>(count * sizeof(uint32_t)));
    if (!file) {
      return {};
    }
  }
  return all;
}

void FrameBuffer::Clear() {
  for (const Chunk& chunk : chunks_) {
    if (!chunk.file.empty()) {
      std::error_code ec;
      std::filesystem::remove(chunk.file, ec);
    }
  }
  chunks_.clear();
  totalHeight_ = 0;
  memoryRows_ = 0;
  spilledChunks_ = 0;
  nextChunkIndex_ = 0;
}

void SweepStaleFrameDirs(const std::filesystem::path& root) {
  std::error_code ec;
  if (!std::filesystem::exists(root, ec)) {
    return;
  }
  for (const auto& entry : std::filesystem::directory_iterator(root, ec)) {
    if (!entry.is_directory()) {
      continue;
    }
    const std::string name = entry.path().filename().string();
    if (name.rfind("cap_", 0) == 0) {
      std::filesystem::remove_all(entry.path(), ec);
    }
  }
}

}  // namespace xcap
