#include "NccMatcher.h"

#include <algorithm>
#include <cmath>

namespace xcap {
namespace {

// 判定「逐点相等」的灰度容差：网页纯色块受抗锯齿/亚像素影响会有 1~2 级抖动
constexpr double kAgreeTolerance = 8.0;

// 粗筛保留的候选数：真峰在降采样剖面上可能很窄，只留 3 个容易把真峰挤掉（C-80）
constexpr size_t kCoarseCandidates = 8;

// 候选位移：正数＝内容上移（向下滚动），负数＝内容下移（向上滚动）
struct Candidate {
  int offset = 0;
  double score = -2.0;
};

// 同分时的取舍：先取位移绝对值更小的（少丢真实内容），再取正向（与历史行为一致）。
// 周期内容（等距色块/重复行）会在多个位移上同分，必须固定规则，避免结果随排序抖动。
bool BetterCandidate(const Candidate& a, const Candidate& b) {
  if (std::abs(a.score - b.score) < 1e-9) {
    const int absA = std::abs(a.offset);
    const int absB = std::abs(b.offset);
    if (absA != absB) {
      return absA < absB;
    }
    return a.offset > b.offset;
  }
  return a.score > b.score;
}

// 二维采样统计：score、逐样本方差，以及「逐点几乎相等」的比例。
// 后者的用途：大面积纯色块 + 滚动条/网格线时 NCC 会被少量高对比离群点拉垮，
// 但绝大多数采样点其实逐点相同——用逐点一致率做兜底比行均值稳得多。
struct NccStats {
  double score = -2.0;
  double varianceA = 0.0;
  double varianceB = 0.0;
  double agreeRatio = 0.0;
  int count = 0;
};

// 行剖面：把每行中央采样列取均值，滚动位移估计只需一维序列（O(rows) 而不是 O(rows×cols)）
std::vector<float> RowProfile(const GrayImage& gray, int x0, int width, int columnStep) {
  std::vector<float> profile(static_cast<size_t>(gray.height), 0.f);
  const int step = std::max(1, columnStep);
  for (int y = 0; y < gray.height; ++y) {
    int sum = 0;
    int count = 0;
    for (int x = 0; x < width; x += step) {
      sum += gray.At(x0 + x, y);
      ++count;
    }
    profile[static_cast<size_t>(y)] = count > 0 ? static_cast<float>(sum) / count : 0.f;
  }
  return profile;
}

double ProfileNcc(const std::vector<float>& a, int ay0, const std::vector<float>& b, int by0,
                  int rows, int rowStep) {
  const int step = std::max(1, rowStep);
  int count = 0;
  double sumA = 0.0;
  double sumB = 0.0;
  double sumAA = 0.0;
  double sumBB = 0.0;
  double sumAB = 0.0;
  for (int y = 0; y < rows; y += step) {
    const int ay = ay0 + y;
    const int by = by0 + y;
    if (ay < 0 || ay >= static_cast<int>(a.size()) || by < 0 || by >= static_cast<int>(b.size())) {
      return -2.0;
    }
    const double va = a[static_cast<size_t>(ay)];
    const double vb = b[static_cast<size_t>(by)];
    sumA += va;
    sumB += vb;
    sumAA += va * va;
    sumBB += vb * vb;
    sumAB += va * vb;
    ++count;
  }
  if (count < 4) {
    return -2.0;
  }
  const double n = static_cast<double>(count);
  const double cov = n * sumAB - sumA * sumB;
  const double varA = n * sumAA - sumA * sumA;
  const double varB = n * sumBB - sumB * sumB;
  if (varA <= 1e-9 || varB <= 1e-9) {
    return (varA <= 1e-9 && varB <= 1e-9 && std::abs(sumA - sumB) < 1.0) ? 1.0 : 0.0;
  }
  return cov / std::sqrt(varA * varB);
}

// 二维采样统计：score 与两帧各自的逐样本方差（灰度级²）。
// 方差小＝画面近乎纯色，此时 NCC 分母趋零、没有判别力，需要另一条兜底口径。
NccStats NccSampleStats(const GrayImage& a, int ax0, int ay0, const GrayImage& b, int bx0, int by0,
                        int w, int rows, int rowStep, int colStep) {
  const int rs = std::max(1, rowStep);
  const int cs = std::max(1, colStep);
  NccStats stats;
  int count = 0;
  int agree = 0;
  double sumA = 0.0;
  double sumB = 0.0;
  double sumAA = 0.0;
  double sumBB = 0.0;
  double sumAB = 0.0;
  for (int y = 0; y < rows; y += rs) {
    const int ay = ay0 + y;
    const int by = by0 + y;
    if (ay < 0 || ay >= a.height || by < 0 || by >= b.height) {
      return NccStats{};
    }
    for (int x = 0; x < w; x += cs) {
      const int ax = ax0 + x;
      const int bx = bx0 + x;
      if (ax < 0 || ax >= a.width || bx < 0 || bx >= b.width) {
        return NccStats{};
      }
      const double va = a.At(ax, ay);
      const double vb = b.At(bx, by);
      sumA += va;
      sumB += vb;
      sumAA += va * va;
      sumBB += vb * vb;
      sumAB += va * vb;
      if (std::abs(va - vb) <= kAgreeTolerance) {
        ++agree;
      }
      ++count;
    }
  }
  if (count < 4) {
    return NccStats{};
  }
  const double n = static_cast<double>(count);
  const double cov = n * sumAB - sumA * sumB;
  const double varA = n * sumAA - sumA * sumA;
  const double varB = n * sumBB - sumB * sumB;
  stats.count = count;
  stats.agreeRatio = static_cast<double>(agree) / n;
  stats.varianceA = varA / (n * n);  // 逐样本方差
  stats.varianceB = varB / (n * n);
  if (varA <= 1e-9 || varB <= 1e-9) {
    // 各自几乎没有变化：两帧都近似纯色时视为完全相同
    stats.score = (varA <= 1e-9 && varB <= 1e-9 && std::abs(sumA - sumB) < 1.0) ? 1.0 : 0.0;
    return stats;
  }
  stats.score = cov / std::sqrt(varA * varB);
  return stats;
}

// 固定边带：选区里不随滚动移动的上下区域（页头/页脚/工具栏）。
struct StaticBands {
  int top = 0;
  int bottom = 0;
};

// 逐行比较两帧同一位置的行：整行几乎逐像素相同＝这一行没动。
// 只认贴着上下边缘的连续段：内容中间偶尔出现的相同行不能当边带。
StaticBands DetectStaticBands(const GrayImage& prev, const GrayImage& next,
                              const MatchConfig& config) {
  StaticBands bands;
  const int height = std::min(prev.height, next.height);
  const int width = std::min(prev.width, next.width);
  if (height <= 0 || width <= 0) {
    return bands;
  }
  const int columnStep = std::max(1, config.coarseColumnStep);
  const int minBand = std::max(1, config.minStaticBandPx);
  const int cap = height * std::clamp(config.maxStaticBandPercent, 0, 45) / 100;
  if (cap < minBand) {
    return bands;
  }
  const auto sameRow = [&](int y) {
    double sum = 0.0;
    int count = 0;
    for (int x = 0; x < width; x += columnStep) {
      sum += std::abs(static_cast<int>(prev.At(x, y)) - static_cast<int>(next.At(x, y)));
      ++count;
    }
    if (count == 0) {
      return false;
    }
    return sum / static_cast<double>(count) <= config.staticBandTolerance;
  };
  while (bands.top < cap && sameRow(bands.top)) {
    ++bands.top;
  }
  while (bands.bottom < cap && sameRow(height - 1 - bands.bottom)) {
    ++bands.bottom;
  }
  // 中间必须留够匹配区：两侧合计不超过「帧高 − 最小重叠行数」
  const int budget = std::max(0, height - config.minOverlapRows);
  while (bands.top + bands.bottom > budget) {
    if (bands.top >= bands.bottom) {
      --bands.top;
    } else {
      --bands.bottom;
    }
  }
  // 太短的一段（抗锯齿/滚动条抖动）不足以判定为固定区
  if (bands.top < minBand) {
    bands.top = 0;
  }
  if (bands.bottom < minBand) {
    bands.bottom = 0;
  }
  return bands;
}

// 1/2 降采样（金字塔第一层）：对已灰度化的整帧取 2×2 均值
GrayImage DownsampleGray(const GrayImage& gray) {
  GrayImage half;
  half.scale = 2;
  half.width = gray.width / 2;
  half.height = gray.height / 2;
  if (half.width <= 0 || half.height <= 0) {
    return half;
  }
  half.pixels.assign(static_cast<size_t>(half.width) * static_cast<size_t>(half.height), 0);
  for (int y = 0; y < half.height; ++y) {
    for (int x = 0; x < half.width; ++x) {
      uint32_t sum = 0;
      for (int dy = 0; dy < 2; ++dy) {
        for (int dx = 0; dx < 2; ++dx) {
          sum += gray.At(x * 2 + dx, y * 2 + dy);
        }
      }
      half.pixels[static_cast<size_t>(y) * static_cast<size_t>(half.width) +
                  static_cast<size_t>(x)] = static_cast<uint8_t>(sum / 4);
    }
  }
  return half;
}

// 在「上下边带之外的内容窗」里搜索有符号位移
struct ShiftSearch {
  bool found = false;  // 找到候选并通过接受判定
  int offset = 0;
  double score = -2.0;
  // 次优候选的分数：与最优相差很小时说明存在同分竞争（重复内容/空白区），
  // 单看最优分数没法区分真假，需要回原分辨率密扫复核（C-80）
  double runnerUpScore = -2.0;
  double meanAbsDiff = 255.0;
  double agreeRatio = 0.0;
};

// 两帧的内容窗起点可以不同：吸顶栏这一帧显示、下一帧隐藏时，prev/next 的顶带高度不一样（C-78）
ShiftSearch MatchContent(const GrayImage& grayPrev, const GrayImage& grayNext, int prevTop,
                         int prevBottom, int nextTop, int nextBottom,
                         const MatchConfig& config) {
  ShiftSearch result;
  const int height = std::min(grayPrev.height, grayNext.height);
  const int contentPrev = height - prevTop - prevBottom;
  const int contentNext = height - nextTop - nextBottom;
  if (contentPrev < config.minOverlapRows || contentNext < config.minOverlapRows ||
      grayPrev.width <= 0 || grayNext.width <= 0) {
    return result;
  }
  // 重叠下限按内容窗比例算：只有几十行重叠时 NCC 几乎必然虚高（空白行/重复周期），
  // 粗筛会因此把位移选成帧高的好几倍，长图随之重复或错位（C-80）
  const int overlapPercent = std::clamp(config.minOverlapPercent, 5, 80);
  const auto minOverlapOf = [overlapPercent](int prevRows, int nextRows) {
    return std::max(4, std::min(prevRows, nextRows) * overlapPercent / 100);
  };
  const int minOverlapRows = minOverlapOf(contentPrev, contentNext);
  const int maxShift = std::min(contentPrev, contentNext) - minOverlapRows;
  // maxShift 可以为 0（内容窗刚好只剩最小重叠行数）：此时只有「无位移」一个候选
  if (maxShift < 0) {
    return result;
  }
  const std::vector<float> profilePrev =
      RowProfile(grayPrev, 0, grayPrev.width, config.coarseColumnStep);
  const std::vector<float> profileNext =
      RowProfile(grayNext, 0, grayNext.width, config.coarseColumnStep);

  // 位移 s：next 内容窗第 i 行 == prev 内容窗第 i+s 行
  const auto overlapOf = [](int shift, int prevRows, int nextRows) {
    const int startNext = std::max(0, -shift);
    const int end = std::min(nextRows, prevRows - shift);
    return end - startNext;
  };
  const auto startOfNext = [](int shift) { return std::max(0, -shift); };

  const auto scoreAt = [&](const std::vector<float>& profileA, const std::vector<float>& profileB,
                           int prevTopRows, int nextTopRows, int prevRows, int nextRows, int shift,
                           int rowStep) {
    const int overlap = overlapOf(shift, prevRows, nextRows);
    if (overlap < minOverlapOf(prevRows, nextRows)) {
      return -2.0;
    }
    const int startNext = startOfNext(shift);
    const int startPrev = startNext + shift;
    return ProfileNcc(profileA, prevTopRows + startPrev, profileB, nextTopRows + startNext,
                      overlap, rowStep);
  };

  const auto coarseSearch = [&](const std::vector<float>& profileA,
                                const std::vector<float>& profileB, int prevTopRows,
                                int nextTopRows, int prevRows, int nextRows, int step) {
    std::vector<Candidate> coarse;
    const int limit = std::min(prevRows, nextRows) - minOverlapOf(prevRows, nextRows);
    if (limit < 0) {
      return coarse;
    }
    // 方向先验：只先扫「往前」或「往回」的那一半，重复内容的别名会落在反方向
    const int from = config.preferredSign > 0 ? 0 : -limit;
    const int to = config.preferredSign < 0 ? 0 : limit;
    for (int shift = from; shift <= to; shift += std::max(1, step)) {
      const double score = scoreAt(profileA, profileB, prevTopRows, nextTopRows, prevRows, nextRows,
                                   shift, config.coarseRowStep);
      if (score <= -2.0) {
        continue;
      }
      coarse.push_back(Candidate{shift, score});
    }
    std::sort(coarse.begin(), coarse.end(), BetterCandidate);
    // 粗筛只是"提示"，保留的候选要够多：文字类内容的相关峰只有 1~2 行宽，
    // 半分辨率粗筛按 4 行步长采样常常正好跨过真峰，只留 3 个会把真峰挤掉，
    // 最后选中"空白对空白"的伪峰（C-80）。多留几个交给精配核验，代价是几十次剖面相关
    if (coarse.size() > kCoarseCandidates) {
      coarse.resize(kCoarseCandidates);
    }
    return coarse;
  };

  const auto refine = [&](const std::vector<Candidate>& coarse, int radius) {
    std::vector<Candidate> refined;
    for (const Candidate& candidate : coarse) {
      // 候选分数来自粗筛（可能是半分辨率 + 粗行步长），不能直接拿来跟精配分数比：
      // 先把该位移在原分辨率剖面上重算一次，再在邻域里找更好的（C-80）
      Candidate best{candidate.offset, scoreAt(profilePrev, profileNext, prevTop, nextTop,
                                               contentPrev, contentNext, candidate.offset, 1)};
      const int from = std::max(-maxShift, candidate.offset - radius);
      const int to = std::min(maxShift, candidate.offset + radius);
      for (int shift = from; shift <= to; ++shift) {
        const double score = scoreAt(profilePrev, profileNext, prevTop, nextTop, contentPrev,
                                     contentNext, shift, 1);
        if (score > best.score + 1e-9) {
          best = Candidate{shift, score};
        }
      }
      refined.push_back(best);
    }
    std::sort(refined.begin(), refined.end(), BetterCandidate);
    return refined;
  };

  // 二维 NCC 核验：候选里取最好的一个，同时记下它的逐点一致率
  const auto verify = [&](const std::vector<Candidate>& refined) {
    std::vector<Candidate> scored;
    std::vector<double> agree;
    // 只核验剖面分数最高的 3 个：二维核验是整条链路里最贵的一步（1080p 单次要 10ms 量级），
    // 粗筛多留的候选只是为了让真峰进入精配，真峰在精配后一定排在最前，不必全部核验
    const size_t limit = std::min<size_t>(refined.size(), 3);
    for (size_t index = 0; index < limit; ++index) {
      const Candidate& candidate = refined[index];
      const int overlap = overlapOf(candidate.offset, contentPrev, contentNext);
      if (overlap < minOverlapRows) {
        continue;
      }
      const int startNext = startOfNext(candidate.offset);
      const int startPrev = startNext + candidate.offset;
      const NccStats stats =
          NccSampleStats(grayPrev, 0, prevTop + startPrev, grayNext, 0, nextTop + startNext,
                         grayPrev.width, overlap, config.fineRowStep, config.fineColumnStep);
      scored.push_back(Candidate{candidate.offset, stats.score});
      agree.push_back(stats.agreeRatio);
    }
    if (scored.empty()) {
      return result;
    }
    size_t bestIndex = 0;
    for (size_t i = 1; i < scored.size(); ++i) {
      if (BetterCandidate(scored[i], scored[bestIndex])) {
        bestIndex = i;
      }
    }
    result.found = true;
    result.offset = scored[bestIndex].offset;
    result.score = scored[bestIndex].score;
    result.agreeRatio = agree[bestIndex];
    for (size_t i = 0; i < scored.size(); ++i) {
      if (i != bestIndex && scored[i].score > result.runnerUpScore) {
        result.runnerUpScore = scored[i].score;
      }
    }
    // 用行剖面算平均差：纵向网格线/滚动条这类「横移」噪声会被列平均摊平，
    // 纯色页面（NCC 方差小）也能靠「逐行几乎相同」判定为匹配
    const int overlap = overlapOf(result.offset, contentPrev, contentNext);
    const int startNext = startOfNext(result.offset);
    const int startPrev = startNext + result.offset;
    double sum = 0.0;
    int count = 0;
    for (int y = 0; y < overlap; ++y) {
      const int ay = prevTop + startPrev + y;
      const int by = nextTop + startNext + y;
      if (ay < 0 || ay >= static_cast<int>(profilePrev.size()) || by < 0 ||
          by >= static_cast<int>(profileNext.size())) {
        break;
      }
      sum += std::abs(profilePrev[static_cast<size_t>(ay)] - profileNext[static_cast<size_t>(by)]);
      ++count;
    }
    result.meanAbsDiff = count > 0 ? sum / count : 255.0;
    return result;
  };

  const auto passes = [&](const ShiftSearch& search) {
    return search.found &&
           (search.score >= config.threshold ||
            (search.agreeRatio >= config.minAgreeRatio &&
             search.meanAbsDiff <= config.maxMeanAbsDiff));
  };

  // 步骤 1：1/2 金字塔粗筛（抗噪 + 候选搜索量降到 1/4）
  bool usedPyramid = false;
  std::vector<Candidate> coarse;
  if (config.usePyramid && grayPrev.width >= 16 && height >= 128) {
    const GrayImage halfPrev = DownsampleGray(grayPrev);
    const GrayImage halfNext = DownsampleGray(grayNext);
    if (halfPrev.width > 0 && halfNext.width > 0) {
      const int halfPrevTop = prevTop / 2;
      const int halfNextTop = nextTop / 2;
      const int halfHeight = std::min(halfPrev.height, halfNext.height);
      const int halfPrevRows = halfHeight - halfPrevTop - prevBottom / 2;
      const int halfNextRows = halfHeight - halfNextTop - nextBottom / 2;
      if (std::min(halfPrevRows, halfNextRows) >= minOverlapOf(halfPrevRows, halfNextRows)) {
        const std::vector<float> halfProfilePrev =
            RowProfile(halfPrev, 0, halfPrev.width, config.coarseColumnStep);
        const std::vector<float> halfProfileNext =
            RowProfile(halfNext, 0, halfNext.width, config.coarseColumnStep);
        const std::vector<Candidate> halfCoarse =
            coarseSearch(halfProfilePrev, halfProfileNext, halfPrevTop, halfNextTop, halfPrevRows,
                         halfNextRows, config.coarseStep);

        // 半分辨率位移换回原分辨率；量化误差由精配半径覆盖（2×粗筛步长）
        for (const Candidate& candidate : halfCoarse) {
          coarse.push_back(Candidate{candidate.offset * 2, candidate.score});
        }
        usedPyramid = !coarse.empty();
      }
    }
  }
  if (!usedPyramid) {
    coarse = coarseSearch(profilePrev, profileNext, prevTop, nextTop, contentPrev, contentNext,
                          config.coarseStep);
  }
  if (coarse.empty()) {
    return result;
  }

  const int radius = usedPyramid ? std::max(config.fineRadius, config.coarseStep * 2)
                                 : config.fineRadius;
  const std::vector<Candidate> refinedCandidates = refine(coarse, radius);
  ShiftSearch verified = verify(refinedCandidates);

  // 步骤 2：结果可疑时用原分辨率密扫一遍再核验（宁可多算一遍，也不要错拼）。
  // 可疑＝没通过接受判定，或分数不高且与次优几乎同分：半分辨率粗筛按 4 行步长采样，
  // 文字类内容的相关峰只有 1~2 行宽，真峰可能整个被跨过去，剩下几个"空白对空白"的伪峰
  // 分数又彼此咬得很紧。只看分数低于 0.98 就复核会把正常内容也拖慢一倍，加"分数接近"
  // 这个条件才既挡住伪峰、又不影响普通滚动（C-80）
  const bool ambiguous = verified.score - verified.runnerUpScore < config.ambiguousMargin;
  // 值得复核的是"一次跳掉四分之一屏以上、分数又不高"的结果：这正是把空白区/重复内容
  // 当成位移的形态。小位移（正常滚动）即使分数一般也不必回炉，否则每帧都要多算一遍
  const bool farShift = std::abs(verified.offset) * 4 > std::min(contentPrev, contentNext);
  if (!passes(verified) || (verified.score < config.confidentScore && ambiguous && farShift)) {
    const std::vector<Candidate> denseCoarse =
        coarseSearch(profilePrev, profileNext, prevTop, nextTop, contentPrev, contentNext, 2);
    const ShiftSearch dense = verify(refine(denseCoarse, config.fineRadius));
    if (dense.found && (!verified.found || dense.score > verified.score)) {
      verified = dense;
    }
  }
  return verified;
}

}  // namespace

uint8_t LumaOf(uint32_t bgra) {
  const uint32_t b = bgra & 0xFFu;
  const uint32_t g = (bgra >> 8) & 0xFFu;
  const uint32_t r = (bgra >> 16) & 0xFFu;
  return static_cast<uint8_t>((299u * r + 587u * g + 114u * b + 500u) / 1000u);
}

GrayImage ToGray(const Bitmap& bitmap, int scale) {
  GrayImage gray;
  if (!bitmap.Valid()) {
    return gray;
  }
  const int step = scale >= 2 ? 2 : 1;
  gray.scale = step;
  gray.width = bitmap.width / step;
  gray.height = bitmap.height / step;
  gray.pixels.assign(static_cast<size_t>(gray.width) * gray.height, 0);
  for (int y = 0; y < gray.height; ++y) {
    for (int x = 0; x < gray.width; ++x) {
      if (step == 1) {
        gray.pixels[static_cast<size_t>(y) * gray.width + x] =
            LumaOf(bitmap.pixels[static_cast<size_t>(y) * bitmap.width + x]);
        continue;
      }
      uint32_t sum = 0;
      for (int dy = 0; dy < 2; ++dy) {
        for (int dx = 0; dx < 2; ++dx) {
          sum += LumaOf(bitmap.pixels[static_cast<size_t>(y * 2 + dy) * bitmap.width +
                                      static_cast<size_t>(x * 2 + dx)]);
        }
      }
      gray.pixels[static_cast<size_t>(y) * gray.width + x] = static_cast<uint8_t>(sum / 4);
    }
  }
  return gray;
}

// 只转中央采样带：拼接从不看两侧 20%（滚动条/悬浮广告），整幅转灰度是纯浪费。
// 返回图的宽度即带内宽度，调用方用 x0=0 取采样
static GrayImage ToGrayBand(const Bitmap& bitmap, int x0, int width, int scale) {
  GrayImage gray;
  if (!bitmap.Valid() || width <= 0 || x0 < 0 || x0 + width > bitmap.width) {
    return gray;
  }
  const int step = scale >= 2 ? 2 : 1;
  gray.scale = step;
  gray.width = width / step;
  gray.height = bitmap.height / step;
  if (gray.width <= 0 || gray.height <= 0) {
    return gray;
  }
  gray.pixels.assign(static_cast<size_t>(gray.width) * gray.height, 0);
  for (int y = 0; y < gray.height; ++y) {
    for (int x = 0; x < gray.width; ++x) {
      if (step == 1) {
        gray.pixels[static_cast<size_t>(y) * gray.width + x] =
            LumaOf(bitmap.pixels[static_cast<size_t>(y) * bitmap.width + x0 + x]);
        continue;
      }
      uint32_t sum = 0;
      for (int dy = 0; dy < 2; ++dy) {
        for (int dx = 0; dx < 2; ++dx) {
          sum += LumaOf(bitmap.pixels[static_cast<size_t>(y * 2 + dy) * bitmap.width + x0 + x * 2 +
                                      dx]);
        }
      }
      gray.pixels[static_cast<size_t>(y) * gray.width + x] = static_cast<uint8_t>(sum / 4);
    }
  }
  return gray;
}

double NccScore(const GrayImage& a, int ax0, int ay0, const GrayImage& b, int bx0, int by0,
                int w, int rows, int rowStep, int colStep) {
  return NccSampleStats(a, ax0, ay0, b, bx0, by0, w, rows, rowStep, colStep).score;
}

MatchOutcome MatchVerticalShift(const Bitmap& prev, const Bitmap& next,
                                const MatchConfig& config) {
  MatchOutcome outcome;
  if (!prev.Valid() || !next.Valid() || prev.width != next.width) {
    return outcome;
  }
  const int width = prev.width;
  // 只用中央 60% 列：避开滚动条与右侧悬浮广告（技术方案 §7.2）。
  // 灰度也只转这一段，整幅转换在 1080p 下纯属浪费
  const int bandWidth = std::max(8, width * 6 / 10);
  const int bandX = (width - bandWidth) / 2;
  const GrayImage grayPrev = ToGrayBand(prev, bandX, bandWidth, 1);
  const GrayImage grayNext = ToGrayBand(next, bandX, bandWidth, 1);
  if (grayPrev.width <= 0 || grayNext.width <= 0) {
    return outcome;
  }

  // 固定上下边带：不参与位移投票，也不会被当成新内容拼进长图
  const StaticBands bands =
      config.detectStaticBands ? DetectStaticBands(grayPrev, grayNext, config) : StaticBands{};
  outcome.topBand = bands.top;
  outcome.bottomBand = bands.bottom;

  // 内容窗起点：调用方可以按"这一帧顶栏是否真的出现"分别指定两帧的窗口（C-78）
  const int prevTop = config.forcedPrevTopRows >= 0
                          ? config.forcedPrevTopRows
                          : (config.forcedTopRows >= 0 ? config.forcedTopRows : bands.top);
  const int prevBottom = config.forcedPrevBottomRows >= 0
                             ? config.forcedPrevBottomRows
                             : (config.forcedBottomRows >= 0 ? config.forcedBottomRows : bands.bottom);
  const int nextTop = config.forcedTopRows >= 0 ? config.forcedTopRows : bands.top;
  const int nextBottom = config.forcedBottomRows >= 0 ? config.forcedBottomRows : bands.bottom;
  ShiftSearch search = MatchContent(grayPrev, grayNext, prevTop, prevBottom, nextTop, nextBottom,
                                    config);
  const auto apply = [&](const ShiftSearch& result) {
    outcome.matched = result.found &&
                      (result.score >= config.threshold ||
                       (result.agreeRatio >= config.minAgreeRatio &&
                        result.meanAbsDiff <= config.maxMeanAbsDiff));
    outcome.offset = result.offset;
    outcome.score = result.score;
    outcome.agreeRatio = result.agreeRatio;
    outcome.meanAbsDiff = result.meanAbsDiff;
  };
  apply(search);
  if (outcome.matched) {
    return outcome;
  }
  // 带方向先验时不再退到反方向：反方向的"高分"多半是重复内容的周期别名，
  // 接受它会让预览视口往回跳。这里返回未匹配，由调用方跳过这一帧等下一帧（C-77）
  if (config.preferredSign != 0) {
    return outcome;
  }

  // 兜底：检测不到固定顶带、但页面确有粘性页头（页头像素在动，检测不出来）时，
  // 按 stickyHeaderPx 再排除一次重试。只接受向下滚动（offset ≥ 0）的结果：
  // 向上滚动的新内容正好来自被排除的顶部区域，硬拼会把页头像素当成正文拼进长图。
  if (config.detectStaticBands && bands.top < config.stickyHeaderPx) {
    const int stickyTop = std::min(config.stickyHeaderPx,
                                   std::max(0, std::min(grayPrev.height, grayNext.height) - bands.bottom -
                                                   config.minOverlapRows));
    if (stickyTop > bands.top) {
      const ShiftSearch retry = MatchContent(grayPrev, grayNext, stickyTop, bands.bottom, stickyTop,
                                             bands.bottom, config);
      const bool retryPasses =
          retry.found && (retry.score >= config.threshold ||
                          (retry.agreeRatio >= config.minAgreeRatio &&
                           retry.meanAbsDiff <= config.maxMeanAbsDiff));
      if (retryPasses && retry.offset >= 0) {
        apply(retry);
        return outcome;
      }
    }
  }
  return outcome;
}

}  // namespace xcap
