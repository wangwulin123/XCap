// 长截图拼接第一步（实施计划 T2.3a-c）：灰度化、降采样、行采样粗筛与 NCC 精配。
// 输入是物理像素 BGRA 帧，输出是「新帧相对上一帧向上滚动的像素数 d」。
// 纯 C++，禁止包含任何 Windows 头。
#pragma once

#include <cstdint>
#include <vector>

#include "PixelComposer.h"

namespace xcap {

struct GrayImage {
  int width = 0;
  int height = 0;
  int scale = 1;  // 1＝原分辨率，2＝1/2 降采样
  std::vector<uint8_t> pixels;

  uint8_t At(int x, int y) const {
    return pixels[static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)];
  }
};

// BGRA（内存序 B,G,R,A）→ 标准亮度 0.299R + 0.587G + 0.114B
uint8_t LumaOf(uint32_t bgra);
// scale=1 逐像素；scale=2 取 2×2 块均值（金字塔第一层，抗噪且提速）
GrayImage ToGray(const Bitmap& bitmap, int scale = 1);

struct MatchConfig {
  int coarseStep = 4;        // 粗筛位移步长（原分辨率像素）
  int coarseRowStep = 8;     // 粗筛行采样步长
  int coarseColumnStep = 8;  // 粗筛列采样步长
  int fineRadius = 4;        // 精配在粗筛最优值附近 ±4px 搜索（1px 步长）
  int fineRowStep = 2;
  int fineColumnStep = 4;
  double threshold = 0.92;   // NCC 接受阈值（技术方案 §7.2）
  // 平均灰度绝对差兜底阈值：纯色页面 NCC 方差太小，逐像素几乎相同也应当接受
  double maxMeanAbsDiff = 6.0;
  // 兜底还必须满足「逐点几乎相同」的比例下限：网格线/滚动条这类高对比离群点会把 NCC
  // 从 0.99 拉到 0.2，但画面其实只有 8% 的采样点不一致；反过来"行均值相同、画面完全不同"
  // 的一致率接近 0，靠这条挡在门外（技术方案 §7.2 判定）
  double minAgreeRatio = 0.9;
  int stickyHeaderPx = 64;   // 新帧顶部不参与位移投票的粘性区
  int maxSearchPermille = 900;  // 搜索范围上限＝上一帧高度的 90%
  int minOverlapRows = 32;      // 重叠区不足 32 行不做匹配
  // 金字塔粗筛：先在 1/2 分辨率上找候选位移，再回原分辨率精配/核验（技术方案 §7.2 步骤 1）
  bool usePyramid = true;
};

struct MatchOutcome {
  bool matched = false;
  int offset = 0;      // 垂直位移（原分辨率像素）；0＝整帧重合
  double score = 0.0;  // 最佳 NCC
  // 对齐区域的平均灰度绝对差：大面积纯色（网页色块/空白）时 NCC 方差太小，
  // 用「几乎逐像素相同」来兜底，避免把纯色页面误判成拼接失败
  double meanAbsDiff = 255.0;
};

// 两帧同宽时求垂直位移；不可匹配（宽度不同/重叠不足/相关度低）返回 matched=false
MatchOutcome MatchVerticalShift(const Bitmap& prev, const Bitmap& next,
                                const MatchConfig& config = {});

// 归一化互相关：比较 a 与 b 各取 (w × rows) 的区域，按 rowStep/colStep 采样
double NccScore(const GrayImage& a, int ax0, int ay0, const GrayImage& b, int bx0, int by0,
                int w, int rows, int rowStep, int colStep);

}  // namespace xcap
