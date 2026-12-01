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
  const size_t offset = memory_.size();
  memory_.resize(offset + static_cast<size_t>(width_) * height);
  std::copy(pixels, pixels + static_cast<size_t>(width_) * height, memory_.begin() + offset);
  totalHeight_ += height;
  // 超过内存上限后，把内存里的整块 2048 行滚到磁盘，RAM 里只留尾巴
  while (totalHeight_ > kMaxMemoryRows && static_cast<int>(memory_.size() / width_) > kChunkRows) {
    if (!SpillOnce()) {
      break;
    }
  }
  return true;
}

bool FrameBuffer::SpillOnce() {
  const size_t rows = static_cast<size_t>(kChunkRows);
  if (tempDir_.empty() || memory_.size() < rows * static_cast<size_t>(width_)) {
    return false;
  }
  const std::filesystem::path path = ChunkPath(chunkCount_);
  std::ofstream file(path, std::ios::binary | std::ios::trunc);
  if (!file) {
    return false;
  }
  file.write(reinterpret_cast<const char*>(memory_.data()),
             static_cast<std::streamsize>(rows * static_cast<size_t>(width_) * sizeof(uint32_t)));
  if (!file) {
    return false;
  }
  file.close();
  memory_.erase(memory_.begin(),
                memory_.begin() + static_cast<std::ptrdiff_t>(rows * static_cast<size_t>(width_)));
  ++chunkCount_;
  return true;
}

bool FrameBuffer::ReadRows(int y0, int rows, std::vector<uint32_t>* out) const {
  if (out == nullptr || width_ <= 0 || y0 < 0 || rows < 0 || y0 + rows > totalHeight_) {
    return false;
  }
  out->assign(static_cast<size_t>(width_) * static_cast<size_t>(rows), 0u);
  if (rows == 0) {
    return true;
  }
  const int spilledRows = chunkCount_ * kChunkRows;
  int srcRow = y0;
  int remaining = rows;
  size_t dstOffset = 0;
  while (remaining > 0) {
    if (srcRow < spilledRows) {
      const int chunk = srcRow / kChunkRows;
      const int inChunkRow = srcRow % kChunkRows;
      const int take = std::min(remaining, kChunkRows - inChunkRow);
      std::ifstream file(ChunkPath(chunk), std::ios::binary);
      if (!file) {
        return false;
      }
      file.seekg(static_cast<std::streamoff>(inChunkRow) * width_ * sizeof(uint32_t));
      const size_t count = static_cast<size_t>(take) * static_cast<size_t>(width_);
      file.read(reinterpret_cast<char*>(out->data() + dstOffset),
                static_cast<std::streamsize>(count * sizeof(uint32_t)));
      if (!file) {
        return false;
      }
      dstOffset += count;
      srcRow += take;
      remaining -= take;
    } else {
      const int inMemRow = srcRow - spilledRows;
      const size_t count = static_cast<size_t>(remaining) * static_cast<size_t>(width_);
      const auto begin = memory_.begin() + static_cast<std::ptrdiff_t>(inMemRow) * width_;
      std::copy(begin, begin + static_cast<std::ptrdiff_t>(count), out->data() + dstOffset);
      remaining = 0;
    }
  }
  return true;
}

std::filesystem::path FrameBuffer::ChunkPath(int index) const {
  return tempDir_ / (std::string(kChunkPrefix) + std::to_string(index) + kChunkSuffix);
}

std::vector<uint32_t> FrameBuffer::Materialize() const {
  std::vector<uint32_t> all;
  all.reserve(static_cast<size_t>(width_) * static_cast<size_t>(totalHeight_));
  for (int index = 0; index < chunkCount_; ++index) {
    std::ifstream file(ChunkPath(index), std::ios::binary);
    if (!file) {
      return {};
    }
    const size_t count = static_cast<size_t>(kChunkRows) * static_cast<size_t>(width_);
    const size_t offset = all.size();
    all.resize(offset + count);
    file.read(reinterpret_cast<char*>(all.data() + offset),
              static_cast<std::streamsize>(count * sizeof(uint32_t)));
    if (!file) {
      return {};
    }
  }
  all.insert(all.end(), memory_.begin(), memory_.end());
  return all;
}

void FrameBuffer::Clear() {
  memory_.clear();
  memory_.shrink_to_fit();
  for (int index = 0; index < chunkCount_; ++index) {
    std::error_code ec;
    std::filesystem::remove(ChunkPath(index), ec);
  }
  chunkCount_ = 0;
  totalHeight_ = 0;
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
